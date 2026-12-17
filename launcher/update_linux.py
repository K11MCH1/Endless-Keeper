"""Linux launcher helper. Invoked with python3 -I, no third-party packages."""
import contextlib
import fcntl
import hashlib
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import signal
import sys
import tarfile
import tempfile
import urllib.request
import zipfile


REPO = "K11MCH1/Endless-Keeper"
RELEASES = f"https://api.github.com/repos/{REPO}/releases?per_page=30"
DOWNLOAD = f"https://github.com/{REPO}/releases/download/"
PIECES = Path("levels/endless_cfgs/setpieces/official")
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


def install(game, url, digest, pieces):
    official = game / PIECES
    stamp = official / "release.sha256"
    if pieces and digest and stamp.is_file() and stamp.read_text().strip() == digest:
        print("result", piece_count(official), "current")
        return
    work = Path(tempfile.mkdtemp(dir=game, prefix=".ek-update-"))
    try:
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
            (root / "release.sha256").write_text(digest)
            files = [(root, PIECES)]
        else:
            if not (root / "endlesskeeper").is_file() or not os.access(root / "endlesskeeper", os.X_OK):
                raise ValueError("Missing Linux game executable")
            files = []
            for file in root.rglob("*"):
                if file.is_dir():
                    continue
                rel = file.relative_to(root)
                if rel.parts[0].lower() == "save" or rel.name.lower() in {
                    "endlesskeeper-launcher.cfg", "ek-launcher.cfg", "endless-keeper.ini", "keeperfx.cfg"
                }:
                    continue
                if rel.is_relative_to(PIECES):
                    continue
                files.append((file, rel))
        # Do not interrupt the swap or rollback, including on launcher exit.
        signal.signal(signal.SIGTERM, signal.SIG_IGN)
        print("Installing 1")
        replace_files(game, work, files)
        print("result", count)
    finally:
        # Preserve recovery files if rollback itself failed.
        backup = work / "backup"
        if backup.exists() and any(p.is_file() or p.is_symlink() for p in backup.rglob("*")):
            print("error Recovery files kept in", work)
        else:
            shutil.rmtree(work)


def cancelled(*_):
    raise RuntimeError("Download cancelled")


def main(args):
    signal.signal(signal.SIGTERM, cancelled)
    if args == ["list", RELEASES]:
        with request(RELEASES) as response:
            data = response.read(16 * 1024 * 1024 + 1)
            if len(data) > 16 * 1024 * 1024:
                raise ValueError("Release list too large")
            sys.stdout.buffer.write(data)
        return
    mode, url, digest, folder = args
    if mode not in ("game", "pieces"):
        raise ValueError("Unknown update action")
    game = Path(folder).resolve(strict=True)
    with contextlib.ExitStack() as stack:
        lock = os.open(game, os.O_RDONLY | os.O_DIRECTORY)
        stack.callback(os.close, lock)
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        install(game, url, digest, mode == "pieces")


if __name__ == "__main__":
    try:
        main(sys.argv[1:])
    except Exception as error:
        print("error", str(error).replace("\n", " "))
        sys.exit(1)
