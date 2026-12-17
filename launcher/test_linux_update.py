"""Offline regression tests. Run with python3 -B launcher/test_linux_update.py."""
import hashlib
import io
from pathlib import Path
import tarfile
import tempfile
import unittest
from unittest.mock import patch
import zipfile

import update_linux as updater


class LinuxUpdate(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.game = Path(temp.name)
        for name in ("save/world", "keeperfx.cfg", "endlesskeeper-launcher.cfg", "endlesskeeper"):
            file = self.game / name
            file.parent.mkdir(exist_ok=True)
            file.write_text("old")

    def archive(self, *names):
        data = io.BytesIO()
        with tarfile.open(fileobj=data, mode="w:gz") as tar:
            for name in ("endlesskeeper", *names):
                entry = tarfile.TarInfo(name)
                entry.size = 3
                entry.mode = 0o755
                tar.addfile(entry, io.BytesIO(b"new"))
            alias = tarfile.TarInfo("lib/libtest.so")
            alias.type = tarfile.SYMTYPE
            alias.linkname = "libtest.so.1"
            tar.addfile(alias)
            library = tarfile.TarInfo("lib/libtest.so.1")
            tar.addfile(library)
        return data.getvalue()

    def apply(self, data, pieces=False, digest=None):
        response = io.BytesIO(data)
        response.headers = {"Content-Length": str(len(data))}
        digest = digest or "sha256:" + hashlib.sha256(data).hexdigest()
        with patch.object(updater, "request", return_value=response) as request, patch.object(updater.signal, "signal"):
            updater.install(self.game, updater.DOWNLOAD + "tag/file", digest, pieces)
            return request.call_count

    def test_game(self):
        self.apply(self.archive("save/world", "keeperfx.cfg", "endlesskeeper-launcher.cfg", "ek-launcher"))
        for name in ("save/world", "keeperfx.cfg", "endlesskeeper-launcher.cfg"):
            self.assertEqual((self.game / name).read_text(), "old")
        self.assertEqual((self.game / "endlesskeeper").read_text(), "new")
        self.assertTrue((self.game / "ek-launcher").stat().st_mode & 0o111)
        self.assertTrue((self.game / "lib/libtest.so").is_file())

    def test_corrupt(self):
        with self.assertRaisesRegex(ValueError, "checksum"):
            self.apply(self.archive(), digest="sha256:" + "0" * 64)
        self.assertEqual((self.game / "endlesskeeper").read_text(), "old")

    def test_paths(self):
        with self.assertRaisesRegex(ValueError, "Unsafe"):
            self.apply(self.archive("../unwanted"))
        (self.game / "redirect").symlink_to(self.game / "save")
        with self.assertRaisesRegex(ValueError, "linked folder"):
            self.apply(self.archive("redirect/world"))
        self.assertEqual((self.game / "save/world").read_text(), "old")

    def test_rollback(self):
        with tempfile.TemporaryDirectory(dir=self.game) as temp:
            work = Path(temp)
            (work / "new").write_text("new")
            with self.assertRaises(FileNotFoundError):
                updater.replace_files(self.game, work, [(work / "new", Path("endlesskeeper")),
                                                        (work / "missing", Path("other"))])
            self.assertEqual((self.game / "endlesskeeper").read_text(), "old")

    def test_pieces(self):
        data = io.BytesIO()
        with zipfile.ZipFile(data, "w") as archive:
            archive.writestr("setpieces/one/setpiece.cfg", "test")
        official = self.game / updater.PIECES
        official.mkdir(parents=True)
        (official / "obsolete").touch()
        own = official.parent / "mine"
        own.touch()
        self.assertEqual(self.apply(data.getvalue(), True), 1)
        self.assertTrue(own.exists())
        self.assertFalse((official / "obsolete").exists())
        self.assertTrue((official / "one/setpiece.cfg").exists())
        self.assertEqual(self.apply(data.getvalue(), True), 0)


if __name__ == "__main__":
    unittest.main()
