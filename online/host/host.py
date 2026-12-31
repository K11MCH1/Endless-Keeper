"""Run one private dedicated game slot against the Online coordinator.

The game receives a private per-process directory and short-lived seat tickets.
The long-lived server credential never leaves this supervisor except over TLS.
Requires Python 3.10+ and a standalone game installation for each active slot.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import secrets
import signal
import subprocess
import sys
from tempfile import TemporaryDirectory
import time
from urllib import error, parse, request


class Failure(Exception):
    """A safe error message. Never emit a request, response or command line."""


class NoRedirect(request.HTTPRedirectHandler):
    def redirect_request(self, *args):
        raise Failure("Coordinator redirects are not allowed")


def endpoint(url: str) -> str:
    url = url.rstrip("/")
    parts = parse.urlsplit(url)
    if (parts.path or parts.query or parts.fragment or parts.username is not None or parts.port == 0 or
            not parts.hostname or not re.fullmatch(r"[A-Za-z0-9.-]+(:[0-9]{1,5})?", parts.netloc) or
            not (parts.scheme == "https" or (parts.scheme == "http" and parts.hostname == "127.0.0.1"))):
        raise Failure("Use an HTTPS origin or an explicit loopback fixture")
    return url


def read_json(file: Path) -> dict:
    if file.stat().st_size > 65536:
        raise Failure("File too large")
    with file.open(encoding="utf-8") as f:
        value = json.load(f)
    if not isinstance(value, dict):
        raise Failure("Invalid configuration or event")
    return value


def create_json(file: Path, data: dict | list):
    with os.fdopen(os.open(file, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), "w", encoding="utf-8") as f:
        json.dump(data, f, separators=(",", ":"))


def publish(file: Path, data: dict):
    tmp = file.with_suffix(".new")
    create_json(tmp, data)
    for attempt in range(10):
        try:
            tmp.replace(file)
            return
        except PermissionError:
            if attempt == 9:
                raise
            time.sleep(0.03)


def check_game(path: Path) -> Path:
    exe = path.resolve(strict=True)
    if not exe.is_file():
        raise Failure("Expected a game executable")
    if sys.platform == "win32":
        # Dedicated Windows games use the headless software renderer.
        with exe.open("rb") as game:
            if game.read(2) != b"MZ":
                raise Failure("Expected a Windows game executable")
            game.seek(60)
            game.seek(int.from_bytes(game.read(4), "little"))
            if game.read(6) != b"PE\0\0\x4c\x01":
                raise Failure("Use the 32-bit Windows game for the software renderer")
    return exe


def check_slot(entry):
    keys = {"id", "name", "host", "port", "kind", "hash"}
    if not isinstance(entry, dict) or set(entry) != keys:
        raise Failure("Expected a server registry entry")
    if not re.fullmatch(r"[A-Za-z0-9_-]{1,32}", entry["id"]) or not re.fullmatch(
            r"[A-Za-z0-9][A-Za-z0-9 _.-]{0,18}", entry["name"]):
        raise Failure("Choose a short server ID and name")
    if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9.-]{0,65}", entry["host"]):
        raise Failure("Use a DNS name or IPv4 address")
    if type(entry["port"]) is not int or not 1 <= entry["port"] <= 65535:
        raise Failure("Invalid port")
    if entry["kind"] not in ("arena", "world") or not re.fullmatch("[0-9a-f]{64}", entry["hash"]):
        raise Failure("Invalid server registry entry")


def registry(args):
    """Combine only registry entries. Never accept the supervisor configs."""
    servers = []
    if len(args.entries) > 512:
        raise Failure("Too many servers")
    for file in args.entries:
        doc = read_json(file)
        if set(doc) != {"server"}:
            raise Failure("Use the separate registry entries only")
        entry = doc["server"]
        check_slot(entry)
        if any(other["id"] == entry["id"] or other["hash"] == entry["hash"] for other in servers):
            raise Failure("Duplicate server")
        servers.append(entry)
    create_json(args.output, servers)
    print(f"Prepared EK_SERVERS with {len(servers)} slots")


def provision(args):
    path = args.config.resolve()
    game = check_game(args.game)
    if not 1 <= args.seed <= 99999999:
        raise Failure("Check the world seed")
    if not re.fullmatch(r"[A-Za-z0-9.-]{1,40}", args.build):
        raise Failure("Invalid build")
    registry = path.with_suffix(".registry.json")
    if path.exists() or registry.exists():
        raise Failure("Choose unused configuration and registry paths")
    path.parent.mkdir(parents=True, exist_ok=True, mode=0o700)
    token = secrets.token_hex(32)
    config = dict(kind=args.kind, url=endpoint(args.url), game=str(game), build=args.build,
                  port=args.port, seed=args.seed, token=token)
    public = dict(id=args.id, kind=args.kind, host=args.host, port=args.port, name=args.name,
                  hash=hashlib.sha256(token.encode()).hexdigest())
    check_slot(public)
    create_json(path, config)
    create_json(registry, {"server": public})
    print("Created a private configuration and a separate registry entry. Keep both outside the game and repository.")


class Coordinator:
    def __init__(self, cfg):
        self.url = endpoint(cfg["url"])
        self.token = cfg["token"]
        self.opener = request.build_opener(NoRedirect)
        if not re.fullmatch("[0-9a-f]{64}", self.token):
            raise Failure("Invalid host configuration")

    def post(self, op, data, timeout=45):
        req = request.Request(self.url + "/v1/" + op,
                              json.dumps(data, separators=(",", ":")).encode(),
                              {"Content-Type": "application/json", "Authorization": "Bearer " + self.token})
        start = time.monotonic()
        delay = 1
        while True:
            try:
                with self.opener.open(req, timeout=6) as res:
                    raw = res.read(98305)
                    if len(raw) > 98304:
                        raise Failure("Unexpected coordinator reply")
                    result = json.loads(raw)
                    if not isinstance(result, dict) or result.get("ok") != 1:
                        raise Failure("Invalid coordinator reply")
                    return result
            except error.HTTPError as e:
                if e.code < 500 and e.code != 429:
                    raise Failure(f"Coordinator rejected {op} (HTTP {e.code})") from None
            except (OSError, ValueError):
                pass
            if time.monotonic() - start + delay >= timeout:
                raise Failure("Coordinator unavailable") from None
            time.sleep(delay)
            delay = min(6, delay * 2)


def launch(cfg, directory: Path, job=None):
    exe = check_game(Path(cfg["game"]))
    port = cfg["port"]
    assignment = {"port": port, "kind": cfg["kind"]}
    if job:
        if job["port"] != port or len(job["seats"]) != 2 or job["phase"] != "loading":
            raise Failure("Mismatched arena assignment")
        assignment.update(seed=job["seed"], session=job["id"][:16], seats=job["seats"])
        seed = ["-seed", str(job["seed"])]
    else:
        seed = ["-loadseed", str(cfg["seed"])]
    create_json(directory / "assignment.json", assignment)
    # A fresh arena never shares campaign saves with a persistent world.
    saves = directory / "save" if job else Path(cfg["world_dir"])
    saves.mkdir(parents=True, exist_ok=True, mode=0o700)
    cmd = [str(exe), "-dedicated", str(port), "-nohub", "-nosound", "-nointro", "-savedir", str(saves),
           "-worldlist", "ws://127.0.0.1:5580/hub", "-cfg", "MATCHMAKING_SERVER=OFF",
           "-cfg", "RENDERER=SOFTWARE", "-cfg", "API_ENABLED=FALSE", "-cfg", "AUTOMATIC_REPLAYS=FALSE",
           "-cfg", "FREEZE_GAME_ON_FOCUS_LOST=FALSE", *seed]
    env = {key: value for key, value in os.environ.items()
           if not key.startswith(("KFX_", "EK_ONLINE_", "CLOUDFLARE_", "CF_")) and key != "EK_SERVERS"}
    env.update(EK_ONLINE_HOST_DIR=str(directory), KFX_PORTFORWARD_DRYRUN="1", KFX_CRASH_QUIET="1",
               SDL_VIDEO_DRIVER="dummy", SDL_VIDEODRIVER="dummy", SDL_AUDIO_DRIVER="dummy",
               SDL_AUDIODRIVER="dummy", ALSOFT_DRIVERS="null")
    if endpoint(cfg["url"]).startswith("http://127.0.0.1:"):
        env.update(KFX_TEST_LOOPBACK="1", KFX_NET_TESTJOIN="1")
    flags = 0
    if sys.platform == "win32":
        flags = subprocess.CREATE_NO_WINDOW | subprocess.BELOW_NORMAL_PRIORITY_CLASS
    return subprocess.Popen(cmd, env=env, cwd=exe.parent, creationflags=flags,
                            stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def stop_process(child):
    if child.poll() is None:
        child.terminate()
        try:
            child.wait(8)
        except subprocess.TimeoutExpired:
            child.kill()
            child.wait()


def supervise(cfg, service, run, directory: Path, job=None):
    start = time.monotonic()
    heartbeat = start
    serial = 0
    cards = {}
    ready = started = finished = False
    identity = {"run": run, "id": job["id"]} if job else {}
    child = None
    try:
        child = launch(cfg, directory, job)
        while True:
            now = time.monotonic()
            if not ready and (directory / "ready.json").exists():
                details = read_json(directory / "ready.json")
                if details["port"] != cfg["port"] or details["build"] != cfg["build"]:
                    raise Failure("Dedicated game port or version does not match configuration")
                if job:
                    service.post("arena/ready", identity)
                ready = True
                print("Dedicated game ready", flush=True)
            if not ready and now > start + 120:
                raise Failure("Game did not start")
            if job:
                if ready and not started and (directory / "start.json").exists():
                    service.post("arena/start", identity)
                    started = True
                    print("Both players loaded", flush=True)
                if started and (directory / "result.json").exists():
                    result = read_json(directory / "result.json")
                    payload = {key: result[key] for key in ("winner", "reason", "drop0", "drop1")}
                    service.post("arena/result", {**identity, **payload})
                    finished = True
                    print("Result recorded", flush=True)
                    try:
                        child.wait(12)
                    except subprocess.TimeoutExpired:
                        pass
                    return
                if now - heartbeat >= 12:
                    service.post("arena/heartbeat", identity)
                    heartbeat = now
            elif ready and (directory / "world.json").exists():
                sample = read_json(directory / "world.json")
                if sample["serial"] > serial:
                    result = service.post("world/sync", {**sample, "run": run, "build": cfg["build"]})
                    if result["port"] != cfg["port"]:
                        raise Failure("World port does not match the registry")
                    # The server shares coordinator snapshots, never an offline
                    # card sent by a client. Fetch once per admission, separately
                    # from the much smaller heartbeat and seating handshake.
                    seats = result["seats"]
                    publish(directory / "roster.json", {"seats": seats})
                    current = {s["player"] for s in seats}
                    for player in set(cards) - current:
                        (directory / f"card-{player}.json").unlink(missing_ok=True)
                        cards.pop(player)
                    budget = 4
                    for seat in seats:
                        player = seat["player"]
                        if not re.fullmatch("[0-9A-F]{8}", player):
                            raise Failure("Invalid player ID")
                        if not budget or cards.get(player) == seat["ticket"]:
                            continue
                        budget -= 1
                        try:
                            reply = service.post("world/card", {"ticket": seat["ticket"]}, timeout=4)
                        except Failure:
                            break  # Retry this optional portrait on the next heartbeat.
                        if reply.get("card", {}).get("id") == player:
                            publish(directory / f"card-{player}.json", reply["card"])
                            cards[player] = seat["ticket"]
                    serial = sample["serial"]
            if child.poll() is not None:
                raise Failure("Dedicated game closed without a result" if job else "World closed")
            if ready:
                marker = directory / ("alive.json" if job else "world.json")
                if now > start + 30 and (not marker.exists() or time.time() - marker.stat().st_mtime > 30):
                    raise Failure("No response from dedicated game")
            time.sleep(0.5 if job else 3)
    finally:
        if child is not None:
            stop_process(child)
        if job and not finished:
            try:
                service.post("arena/abort", identity, timeout=8)
            except Failure:
                pass  # Lost host leases are voided on the coordinator too.


def run_host(args):
    path = args.config.resolve(strict=True)
    if os.name != "nt" and path.stat().st_mode & 0o077:
        raise Failure("Host configuration must be readable by its owner only")
    cfg = read_json(path)
    check_game(Path(cfg["game"]))
    cfg["world_dir"] = str(path.with_suffix(".world"))
    service = Coordinator(cfg)
    if cfg["kind"] not in ("arena", "world"):
        raise Failure("Unknown server kind")
    print("Waiting for the Online service", flush=True)
    while True:
        run = secrets.token_hex(16)
        job = None
        if cfg["kind"] == "arena":
            while True:
                job = service.post("arena/claim", {"run": run, "build": cfg["build"]})
                if job["phase"] != "idle":
                    break
                time.sleep(3)
        with TemporaryDirectory(prefix="ek-slot-", dir=path.parent) as tmp:
            try:
                supervise(cfg, service, run, Path(tmp), job)
            except Failure as e:
                if args.once or not job:
                    raise
                print(str(e), flush=True)
                time.sleep(4)
        if args.once or not job:
            return


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    cmd = parser.add_subparsers(dest="action", required=True)
    init = cmd.add_parser("init")
    init.add_argument("config", type=Path)
    for flag in ["url", "id", "name", "build", "host"]:
        init.add_argument("--" + flag, required=True)
    init.add_argument("--kind", choices=["arena", "world"], required=True)
    init.add_argument("--game", type=Path, required=True)
    init.add_argument("--port", type=int, required=True)
    init.add_argument("--seed", type=int, default=73041926)
    combine = cmd.add_parser("registry")
    combine.add_argument("output", type=Path)
    combine.add_argument("entries", nargs="+", type=Path)
    start = cmd.add_parser("run")
    start.add_argument("config", type=Path)
    start.add_argument("--once", action="store_true")
    args = parser.parse_args()
    signal.signal(signal.SIGTERM, signal.default_int_handler)
    try:
        {"init": provision, "registry": registry, "run": run_host}[args.action](args)
    except KeyboardInterrupt:
        print("Stopped")
    except Failure as exc:
        sys.exit(str(exc))
    except (OSError, ValueError, TypeError, KeyError, AttributeError):
        sys.exit("Check the private configuration, game files and host directory")


if __name__ == "__main__":
    main()
