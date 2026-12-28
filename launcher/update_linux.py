"""Linux launcher helper. Invoked with python3 -I, no third-party packages."""
import contextlib
import fcntl
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import signal
import subprocess
import sys
import tarfile
import tempfile
import urllib.request
import zipfile


REPO = "K11MCH1/Endless-Keeper"
RELEASES = f"https://api.github.com/repos/{REPO}/releases"
DOWNLOAD = f"https://github.com/{REPO}/releases/download/"
PIECES = Path("levels/endless_cfgs/setpieces/official")
# Same pinned base and original assets as the Windows installer.
BASE_URL = "https://github.com/dkfans/keeperfx/releases/download/v1.4.0/keeperfx_1_4_0_complete.7z"
BASE_DIGEST = "sha256:82d9d5634e8ea6cabb8f62fbd4830b758919893863cd313517af256a3040a279"
ORIGINALS = Path(__file__).with_name("linux-originals.txt")
CHUNK = 512 * 1024


class HTTPSRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        if not newurl.startswith("https://"):
            raise ValueError("Insecure download redirect")
        return super().redirect_request(req, fp, code, msg, headers, newurl)


def request(url):
    req = urllib.request.Request(url, headers={"User-Agent": "Endless-Keeper-launcher"})
    return urllib.request.build_opener(HTTPSRedirect).open(req, timeout=20)


def fetch(url, digest, archive):
    if not url.startswith(DOWNLOAD) or not re.fullmatch(r"sha256:[a-fA-F0-9]{64}", digest):
        raise ValueError("Missing trusted release URL or SHA-256 digest")
    download_verified(url, digest, archive)


def download_verified(url, digest, archive):
    sha = hashlib.sha256()
    print("Downloading 0")
    with request(url) as src, archive.open("xb") as dst:
        total = int(src.headers.get("Content-Length", 0))
        while block := src.read(CHUNK):
            sha.update(block)
            dst.write(block)
            if total:
                print("Downloading", min(1, dst.tell() / total))
    print("Checking 1")
    if "sha256:" + sha.hexdigest() != digest.lower():
        raise ValueError("Download checksum mismatch")


def relative(name):
    path = PurePosixPath(name)
    if path.is_absolute() or ".." in path.parts or "\\" in name:
        raise ValueError("Unsafe path in download")
    return Path(path)


def unpack(archive, root, pieces):
    # Only regular files and the runtime's local library aliases are expected.
    # Create aliases last so an archive can never write through one.
    print("Unpacking 1")
    aliases = []
    with (zipfile.ZipFile(archive) if pieces else tarfile.open(archive, "r:gz")) as src:
        for item in (src.infolist() if pieces else src):
            rel = relative(item.filename if pieces else item.name)
            dest = root / rel
            is_directory = item.is_dir() if pieces else item.isdir()
            if is_directory:
                dest.mkdir(parents=True, exist_ok=True)
                continue
            dest.parent.mkdir(parents=True, exist_ok=True)
            if not pieces and item.issym():
                target = relative(item.linkname)
                if rel.parent != Path("lib") or len(target.parts) != 1:
                    raise ValueError("Unexpected symbolic link in update")
                aliases.append((dest, target))
                continue
            if not pieces and not item.isfile():
                raise ValueError("Unexpected entry in update")
            with (src.open(item) if pieces else src.extractfile(item)) as data, dest.open("xb") as out:
                shutil.copyfileobj(data, out, CHUNK)
            if not pieces and item.mode & 0o111:
                dest.chmod(0o755)
    for dest, target in aliases:
        dest.symlink_to(target)
    for dest, _ in aliases:
        if not dest.is_file():
            raise ValueError("Broken library link in update")


def safe_parent(root, rel):
    folder = root
    for part in rel.parent.parts:
        folder /= part
        if folder.is_symlink():
            raise ValueError(f"Refusing to write through a linked folder ({part})")
        folder.mkdir(exist_ok=True)


def replace_files(game, work, files):
    # Stage on the same filesystem. Atomic renames work even for the executing
    # launcher. Keep previous files until the last replacement succeeds.
    backup = work / "backup"
    backup.mkdir()
    changes = []
    try:
        for source, rel in files:
            safe_parent(game, rel)
            dest = game / rel
            saved = None
            if dest.is_symlink() or dest.exists():
                if not dest.is_symlink() and dest.is_dir() != source.is_dir():
                    raise ValueError(f"Conflicting file or directory ({rel})")
                saved = backup / rel
                saved.parent.mkdir(parents=True, exist_ok=True)
                dest.rename(saved)
            changes.append((dest, saved, source))
            source.rename(dest)
    except BaseException:
        for dest, saved, source in reversed(changes):
            if dest.is_symlink() or dest.exists():
                dest.rename(source)
            if saved is not None:
                saved.rename(dest)
        raise
    shutil.rmtree(backup)


def piece_count(folder):
    return sum((d / "setpiece.cfg").is_file() for d in folder.iterdir() if d.is_dir())


def find_file(root, rel):
    # CD and digital editions may use upper-case names on a case-sensitive disk.
    for part in rel.parts:
        if not root.is_dir():
            return None
        exact = root / part
        if exact.exists():
            root = exact
        else:
            root = next((p for p in root.iterdir() if p.name.lower() == part.lower()), None)
            if root is None:
                return None
    return root if root.is_file() and root.stat().st_size else None


def extract_base(work, root):
    archive = work / "base.7z"
    for tool, args in (("7zz", ["x", "-y"]), ("7z", ["x", "-y"]),
                       ("bsdtar", ["-xf"]), ("cmake", ["-E", "tar", "xf"])):
        exe = shutil.which(tool, path="/usr/bin:/bin")
        if exe:
            break
    else:
        raise ValueError("Install 7-Zip (7zz or 7z) or bsdtar to unpack KeeperFX, then try again.")
    download_verified(BASE_URL, BASE_DIGEST, archive)
    print("Unpacking 0")
    # Only this exact, hash-verified archive goes to the external extractor.
    with subprocess.Popen([exe, *args, archive], cwd=root, stdout=subprocess.DEVNULL) as proc:
        try:
            if proc.wait():
                raise ValueError("Could not unpack KeeperFX. Check free space and your 7-Zip installation.")
        except BaseException:
            proc.kill()
            raise
    if not (root / "sound/sound.dat").is_file():
        raise ValueError("KeeperFX sound files were not extracted")


def setup_files(game, work, root, folder, need_base):
    source = Path(folder).expanduser() if folder else game
    if not source.is_dir():
        raise ValueError("Choose the folder containing Dungeon Keeper's DATA and SOUND folders.")
    imports = {}
    for name in ORIGINALS.read_text().splitlines():
        rel = relative(name)
        if not find_file(game, rel):
            original = find_file(source, rel)
            if not original:
                raise ValueError(f"Missing {name}. Choose a Dungeon Keeper or KeeperFX folder containing DATA and SOUND.")
            imports[rel] = original
    for i in range(2, 8):
        name = Path(f"keeper{i:02}.ogg")
        rel = Path("music") / name
        track = find_file(source, name) or find_file(source, rel)
        if track and not find_file(game, rel):
            imports[rel] = track
    # Validate the player's files before starting a large download. The Linux
    # archive is already overlaid, so fill gaps only and leave its newer data intact.
    if need_base:
        extract_base(work, root)
    for rel, original in imports.items():
        dest = root / rel
        dest.parent.mkdir(exist_ok=True)
        shutil.copyfile(original, dest)
    files = []
    for directory in ("campgns", "creatrs", "data", "fxdata", "ldata", "levels", "mods", "multiplayer", "music", "sound"):
        for file in (root / directory).rglob("*"):
            rel = file.relative_to(root)
            dest = game / rel
            if not file.is_file() or dest.is_symlink():
                continue
            # An empty original or sound bank failed preflight. Repair that
            # placeholder, but never overwrite existing patch data or saves.
            repair = rel in imports or rel.as_posix() in {"sound/sound.dat", "ldata/front.pal", "data/loading64.pal"}
            if not dest.exists() or (repair and dest.is_file() and not dest.stat().st_size):
                files.append((file, rel))
    return files


@contextlib.contextmanager
def transaction(game):
    work = Path(tempfile.mkdtemp(dir=game, prefix=".ek-update-"))
    try:
        files = []
        yield work, files
        # Do not interrupt the swap or rollback, including on launcher exit.
        signal.signal(signal.SIGTERM, signal.SIG_IGN)
        print("Installing 1")
        replace_files(game, work, files)
    finally:
        # Preserve recovery files if rollback itself failed.
        backup = work / "backup"
        if backup.exists() and any(p.is_file() or p.is_symlink() for p in backup.rglob("*")):
            print("error Recovery files kept in", work)
        else:
            shutil.rmtree(work)


def setup(game, source, need_base):
    with transaction(game) as (work, files):
        root = work / "files"
        root.mkdir()
        files.extend(setup_files(game, work, root, source, need_base))


def piece_manifest(root):
    # Cover the complete official pack, including supporting assets. Ignore
    # the two metadata files created by this installer.
    files = {}
    for path in sorted(root.rglob("*")):
        if path.is_symlink():
            return None
        if not path.is_file() or path in (root / "release.sha256", root / "release.files"):
            continue
        files[path.relative_to(root).as_posix()] = hashlib.sha256(path.read_bytes()).hexdigest()
    return json.dumps(files, sort_keys=True)


def install(game, url, digest, pieces, keep_launcher=False):
    official = game / PIECES
    stamp = official / "release.sha256"
    manifest = official / "release.files"
    if pieces and digest and stamp.is_file() and manifest.is_file():
        try:
            if (stamp.read_text().strip() == digest and piece_count(official) and
                    manifest.read_text() == piece_manifest(official)):
                print("result", piece_count(official), "current")
                return
        except (OSError, UnicodeError):
            pass  # Missing or damaged data will be replaced from the verified archive.
    with transaction(game) as (work, files):
        archive = work / "archive"
        root = work / "files"
        root.mkdir()
        fetch(url, digest, archive)
        unpack(archive, root, pieces)
        count = 0
        if pieces:
            entries = list(root.iterdir())
            if len(entries) == 1 and entries[0].is_dir() and not (entries[0] / "setpiece.cfg").exists():
                root = entries[0]
            count = piece_count(root)
            if not count:
                raise ValueError("No set pieces in the download")
            (root / "release.files").write_text(piece_manifest(root))
            (root / "release.sha256").write_text(digest)
            files.append((root, PIECES))
        else:
            # Through 18.1 Linux also shipped the game under its old name.
            if not (root / "endlesskeeper").exists() and (root / "keeperfx").is_file():
                (root / "keeperfx").rename(root / "endlesskeeper")
                if (root / "keeperfx_hvlog").is_file():
                    (root / "keeperfx_hvlog").rename(root / "endlesskeeper_hvlog")
            if not (root / "endlesskeeper").is_file() or not os.access(root / "endlesskeeper", os.X_OK):
                raise ValueError("Missing Linux game executable")
            # Bootstrapping from a release predating Linux setup must not
            # replace the launcher before it can import the player's files.
            data = Path("ek-launcher-data/linux-originals.txt")
            keep_setup = (game / data).is_file() and not (root / data).is_file() and not (game / "endlesskeeper").exists()
            for file in root.rglob("*"):
                if file.is_dir():
                    continue
                rel = file.relative_to(root)
                if (keep_launcher or keep_setup) and rel.parts[0] in {"ek-launcher", "ek-launcher-data", "ek-header.png"}:
                    continue
                if rel.parts[0].lower() == "save" or rel.name.lower() in {
                    "endlesskeeper-launcher.cfg", "ek-launcher.cfg", "endless-keeper.ini"
                }:
                    continue
                if rel.name.lower() == "keeperfx.cfg" and ((game / rel).exists() or (game / rel).is_symlink()):
                    continue
                if rel.is_relative_to(PIECES):
                    continue
                files.append((file, rel))
    print("result", count)


def cancelled(*_):
    raise RuntimeError("Download cancelled")


def main(args):
    signal.signal(signal.SIGTERM, cancelled)
    if len(args) == 2 and args[0] == "list" and re.fullmatch(
        re.escape(RELEASES) + r"(?:/[1-9][0-9]*/assets)?\?per_page=100&page=[1-9][0-9]*", args[1]
    ):
        with request(args[1]) as response:
            data = response.read(16 * 1024 * 1024 + 1)
            if len(data) > 16 * 1024 * 1024:
                raise ValueError("Release list too large")
            sys.stdout.buffer.write(data)
        return
    mode, first, second, folder = args
    if mode not in ("game", "switch", "pieces", "setup"):
        raise ValueError("Unknown update action")
    game = Path(folder).resolve(strict=True)
    with contextlib.ExitStack() as stack:
        lock = os.open(game, os.O_RDONLY | os.O_DIRECTORY)
        stack.callback(os.close, lock)
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        if mode == "setup":
            setup(game, first, second == "base")
        else:
            install(game, first, second, mode == "pieces", mode == "switch")


if __name__ == "__main__":
    try:
        main(sys.argv[1:])
    except Exception as error:
        print("error", str(error).replace("\n", " "))
        sys.exit(1)
