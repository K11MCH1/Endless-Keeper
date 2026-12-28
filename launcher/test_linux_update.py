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

    def archive(self, *names, binary="endlesskeeper"):
        data = io.BytesIO()
        with tarfile.open(fileobj=data, mode="w:gz") as tar:
            for name in (binary, *names):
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

    def apply(self, data, pieces=False, digest=None, keep_launcher=False):
        response = io.BytesIO(data)
        response.headers = {"Content-Length": str(len(data))}
        digest = digest or "sha256:" + hashlib.sha256(data).hexdigest()
        with patch.object(updater, "request", return_value=response) as request, patch.object(updater.signal, "signal"):
            updater.install(self.game, updater.DOWNLOAD + "tag/file", digest, pieces, keep_launcher)
            return request.call_count

    def test_game(self):
        self.apply(self.archive("save/world", "keeperfx.cfg", "endlesskeeper-launcher.cfg", "ek-launcher"))
        for name in ("save/world", "keeperfx.cfg", "endlesskeeper-launcher.cfg"):
            self.assertEqual((self.game / name).read_text(), "old")
        self.assertEqual((self.game / "endlesskeeper").read_text(), "new")
        self.assertTrue((self.game / "ek-launcher").stat().st_mode & 0o111)
        self.assertTrue((self.game / "lib/libtest.so").is_file())

    def test_switch_keeps_launcher_and_player_files(self):
        names = ("ek-launcher", "ek-launcher-data/update_linux.py", "ek-header.png",
                 "save/world", "endlesskeeper-launcher.cfg", "keeperfx.cfg")
        for name in names:
            file = self.game / name
            file.parent.mkdir(exist_ok=True)
            file.write_text("old")
        self.apply(self.archive(*names), keep_launcher=True)
        for name in names:
            self.assertEqual((self.game / name).read_text(), "old")
        self.assertEqual((self.game / "endlesskeeper").read_text(), "new")

    def test_legacy_game(self):
        self.apply(self.archive("keeperfx_hvlog", binary="keeperfx"), keep_launcher=True)
        for name in ("endlesskeeper", "endlesskeeper_hvlog"):
            self.assertEqual((self.game / name).read_text(), "new")
        self.assertFalse((self.game / "keeperfx").exists())

    def test_first_install_includes_defaults(self):
        (self.game / "keeperfx.cfg").unlink()
        self.apply(self.archive("keeperfx.cfg"))
        self.assertEqual((self.game / "keeperfx.cfg").read_text(), "new")

    def test_bootstrap_preserves_setup_on_older_archive(self):
        (self.game / "endlesskeeper").unlink()
        (self.game / "ek-launcher").write_text("setup")
        (self.game / "ek-launcher-data").mkdir()
        (self.game / "ek-launcher-data/linux-originals.txt").touch()
        helper = self.game / "ek-launcher-data/update_linux.py"
        helper.write_text("setup")
        self.apply(self.archive("ek-launcher", "ek-launcher-data/update_linux.py"))
        self.assertEqual((self.game / "endlesskeeper").read_text(), "new")
        self.assertEqual((self.game / "ek-launcher").read_text(), "setup")
        self.assertEqual(helper.read_text(), "setup")

    def originals(self):
        source = self.game / "Dungeon Keeper"
        for name in updater.ORIGINALS.read_text().splitlines():
            file = source / name.upper()
            file.parent.mkdir(exist_ok=True, parents=True)
            file.write_text(name)
        (source / "KEEPER02.OGG").write_text("track")
        return source

    def test_setup(self):
        def extract(work, root):
            for name in ("sound/sound.dat", "data/loading64.pal", "ldata/front.pal", "fxdata/creature.cfg",
                         "save/world", "keeperfx.cfg", "keeperfx.exe", "keeperfx-launcher-qt.exe"):
                file = root / name
                file.parent.mkdir(exist_ok=True)
                file.write_text("base")

        source = self.originals()
        (self.game / "sound").mkdir()
        (self.game / "sound/sound.dat").touch()
        (self.game / "fxdata").mkdir()
        (self.game / "fxdata/creature.cfg").write_text("patch")
        with patch.object(updater, "extract_base", side_effect=extract), patch.object(updater.signal, "signal"):
            updater.setup(self.game, source, True)
        for name in updater.ORIGINALS.read_text().splitlines():
            self.assertEqual((self.game / name).read_text(), name)
            self.assertEqual((source / name.upper()).read_text(), name)
        for name in ("sound/sound.dat", "data/loading64.pal", "ldata/front.pal"):
            self.assertEqual((self.game / name).read_text(), "base")
        self.assertEqual((self.game / "music/keeper02.ogg").read_text(), "track")
        self.assertEqual((self.game / "fxdata/creature.cfg").read_text(), "patch")
        for name in ("save/world", "keeperfx.cfg", "endlesskeeper-launcher.cfg", "endlesskeeper"):
            self.assertEqual((self.game / name).read_text(), "old")
        self.assertFalse(any(self.game.glob("*.exe")))

    def test_no_download_for_incomplete_source(self):
        with patch.object(updater, "request") as request, self.assertRaisesRegex(ValueError, "bluepal.dat"):
            updater.setup(self.game, self.game, True)
        request.assert_not_called()
        self.assertFalse(list(self.game.glob(".ek-update-*")))

    def test_import_only(self):
        with patch.object(updater, "request") as request, patch.object(updater.signal, "signal"):
            updater.setup(self.game, self.originals(), False)
        request.assert_not_called()
        self.assertTrue((self.game / "sound/atmos1.sbk").exists())

    def test_base_digest_before_extraction(self):
        response = io.BytesIO(b"wrong file")
        response.headers = {}
        with patch.object(updater, "request", return_value=response), patch.object(updater.shutil, "which", return_value="/usr/bin/7z"), \
             patch.object(updater.subprocess, "Popen") as process, self.assertRaisesRegex(ValueError, "checksum"):
            updater.setup(self.game, self.originals(), True)
        process.assert_not_called()
        self.assertFalse((self.game / "data").exists())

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

    def test_repair_incomplete_pack(self):
        data = io.BytesIO()
        with zipfile.ZipFile(data, "w") as archive:
            for name in ("a/setpiece.cfg", "b/setpiece.cfg", "b/map.dat"):
                archive.writestr("setpieces/" + name, "original")
        self.apply(data.getvalue(), True)
        official = self.game / updater.PIECES
        (official / "a/setpiece.cfg").unlink()
        self.assertEqual(self.apply(data.getvalue(), True), 1)
        self.assertEqual((official / "a/setpiece.cfg").read_text(), "original")
        (official / "b/map.dat").write_text("damaged")
        self.assertEqual(self.apply(data.getvalue(), True), 1)
        self.assertEqual((official / "b/map.dat").read_text(), "original")
        self.assertEqual(self.apply(data.getvalue(), True), 0)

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
