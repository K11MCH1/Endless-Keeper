"""Exercise the supervisor without starting a game or connecting to a service."""
from __future__ import annotations

from argparse import Namespace
from contextlib import redirect_stdout
import hashlib
import io
import json
import os
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "host"))
import host


class HostTest(unittest.TestCase):
    def setUp(self):
        work = TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.root = Path(work.name)
        self.exe = self.root / "game.exe"
        self.exe.write_bytes(b"MZ" + bytes(58) + (64).to_bytes(4, "little") + b"PE\0\0\x4c\x01")
        self.out = io.StringIO()
        capture = redirect_stdout(self.out)
        capture.__enter__()
        self.addCleanup(capture.__exit__, None, None, None)

    def slot(self, kind="arena", port=5601):
        path = self.root / f"{kind}.json"
        args = Namespace(game=self.exe, config=path, id=kind, name=kind.capitalize(), kind=kind,
                         url="https://games.example.org", host="slot.example.org", port=port,
                         build="ek1-test", seed=77)
        host.provision(args)
        return path, path.with_suffix(".registry.json")

    def test_registry_includes_verifiers_only(self):
        a, ar = self.slot()
        b, br = self.slot("world", 5602)
        output = self.root / "servers.json"
        host.registry(Namespace(output=output, entries=[ar, br]))
        entries = json.loads(output.read_text(encoding="utf-8"))
        self.assertEqual(len(entries), 2)
        for path, entry in zip((a, b), entries):
            cfg = host.read_json(path)
            self.assertTrue(entry["hash"] == hashlib.sha256(cfg["token"].encode()).hexdigest())
            self.assertFalse(cfg["token"] in self.out.getvalue() + json.dumps(entries))
            if os.name != "nt":
                self.assertEqual(path.stat().st_mode & 0o077, 0)
        with self.assertRaises(FileExistsError):
            host.registry(Namespace(output=output, entries=[ar]))
        with self.assertRaises(host.Failure):
            self.slot()

    def test_registry_refuses_private_or_duplicate_entries(self):
        a, ar = self.slot()
        output = self.root / "servers.json"
        for paths in [[a], [ar, ar]]:
            with self.assertRaises(host.Failure):
                host.registry(Namespace(output=output, entries=paths))
            self.assertFalse(output.exists())
        entry = host.read_json(ar)
        entry["server"]["token"] = "unwanted"
        ar.write_text(json.dumps(entry), encoding="utf-8")
        with self.assertRaises(host.Failure):
            host.registry(Namespace(output=output, entries=[ar]))
        self.assertFalse(output.exists())

    def test_isolated_child(self):
        config, _ = self.slot("world")
        cfg = host.read_json(config)
        cfg["world_dir"] = str(self.root / "keep")
        with patch.dict(os.environ, {"EK_SERVERS": "unused", "KFX_RULETEST": "unused",
                                     "CLOUDFLARE_API_TOKEN": "unused"}), patch.object(host.subprocess, "Popen") as proc:
            host.launch(cfg, self.root)
        args, kwargs = proc.call_args
        env = kwargs["env"]
        self.assertFalse(cfg["token"] in str(proc.call_args))
        self.assertNotIn("EK_SERVERS", env)
        self.assertNotIn("CLOUDFLARE_API_TOKEN", env)
        self.assertNotIn("KFX_RULETEST", env)
        self.assertNotIn("KFX_TEST_LOOPBACK", env)
        self.assertIn("-nohub", args[0])
        self.assertIn("-loadseed", args[0])
        self.assertEqual(env["KFX_PORTFORWARD_DRYRUN"], "1")
        self.assertEqual(host.read_json(self.root / "assignment.json"), {"kind": "world", "port": 5601})

    def test_origin_and_renderer(self):
        for url in ["https://games.example.org", "http://127.0.0.1:5581"]:
            self.assertEqual(host.endpoint(url + "/"), url)
        for url in ["http://games.example.org", "http://127.0.0.1.example.org", "https://host/path",
                    "https://host?x", "https://name@host", "https://host:99999"]:
            with self.assertRaises((host.Failure, ValueError)):
                host.endpoint(url)
        with patch.object(host.sys, "platform", "win32"):
            self.assertEqual(host.check_game(self.exe), self.exe.resolve())
            self.exe.write_bytes(self.exe.read_bytes()[:-2] + b"\x64\x86")
            with self.assertRaises(host.Failure):
                host.check_game(self.exe)


if __name__ == "__main__":
    unittest.main()
