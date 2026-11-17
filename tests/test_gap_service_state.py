"""Compile and run the pure host correlation tests; never loads a Bluetooth or DSI library."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class GapServiceStateTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.temp.cleanup)
        cls.binary = Path(cls.temp.name) / "gap-service-state"
        subprocess.run([
            "g++", "-std=c++98", "-Wall", "-Wextra", "-Werror",
            str(ROOT / "tests/test_gap_service_state.cpp"), "-o", str(cls.binary)
        ], check=True)

    def test_fail_closed_correlation(self):
        subprocess.run([str(self.binary)], check=True, timeout=10)


if __name__ == "__main__":
    unittest.main()
