#!/usr/bin/env python3
"""Host-only checks for read-only inspector protocol and mount diagnostics."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]


class InspectReadOnlyTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = tempfile.TemporaryDirectory(prefix="npm-inspect-build-")
        cls.binary = Path(cls.build.name) / "inspect"
        subprocess.run(["g++", "-std=c++11", "-Wno-deprecated-declarations", "-DNBTPM_HOST",
                        str(ROOT / "src/inspect.cpp"), "-lcrypto", "-o", str(cls.binary)], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.build.cleanup()

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="npm-inspect-")
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        (self.root / "fs/sda0").mkdir(parents=True)

    def run_inspector(self, command):
        return subprocess.run([str(self.binary), "--root", str(self.root), command],
                              text=True, capture_output=True)

    def snapshot(self):
        return sorted((str(path.relative_to(self.root)), path.stat().st_mtime_ns)
                      for path in self.root.rglob("*"))

    def test_capabilities_exact_line_and_no_mutations(self):
        before = self.snapshot()
        result = self.run_inspector("capabilities")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout, "NBTPM-INSPECT-2 fingerprint readonly\n")
        self.assertEqual(self.snapshot(), before)

    def test_readonly_rejects_real_writable_fixture_mount(self):
        result = self.run_inspector("readonly")
        self.assertEqual(result.returncode, 1)
        self.assertIn("not read-only", result.stderr)
        self.assertFalse(result.stdout)


if __name__ == "__main__":
    unittest.main()
