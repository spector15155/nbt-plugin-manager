"""Synthetic firmware fixtures for the NBT Evo HMI layout check."""
import struct
import subprocess
import tempfile
import unittest
from pathlib import Path


def image(kind, marker=0):
    data = bytearray(256)
    data[:7] = b"\x7fELF\x01\x01\x01"
    struct.pack_into("<HHI", data, 16, kind, 40, 1)
    struct.pack_into("<I", data, 28, 52)
    struct.pack_into("<HHH", data, 40, 52, 32, 2)
    struct.pack_into("<8I", data, 52, 1, 128, 0, 0, 64, 64, 5, 4)
    struct.pack_into("<8I", data, 84, 2, 192, 0, 0, 16, 16, 4, 4)
    data[128] = marker
    return data


class ProfileTest(unittest.TestCase):
    def test_layout(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            exe = root / "check"
            subprocess.run(["g++", "-std=c++98", "-I", str(Path(__file__).resolve().parents[1]),
                            "-x", "c++", "-", "-o", str(exe)], check=True, text=True, input='''
#include "hmi/approved_profiles.hpp"
int main(int argc, char** argv) { return npmprofile::layout(argv[1]) ? 0 : 1; }
''')
            def check(ok):
                self.assertEqual(subprocess.run([exe, root]).returncode, 0 if ok else 1)
            base = root / "fs/sda0/opt/hmi/ID5"
            main = base / "bin/HmiMain3D"
            main.parent.mkdir(parents=True)
            (base / "lib").mkdir()
            main.write_bytes(image(2))
            check(False)
            for lib in ("App", "Core"):
                (base / f"lib/lib{lib}Framework.A.so").write_bytes(image(3))
            check(True)
            main.write_bytes(image(3, 42))
            check(True)
            for offset, value in [(0, 0), (4, 2), (5, 2), (18, 62), (37, 4),
                                  (44, 1), (76, 4), (88, 255)]:
                bad = image(2)
                bad[offset] = value
                main.write_bytes(bad)
                check(False)
            main.write_bytes(image(2)[:120])
            check(False)


if __name__ == "__main__":
    unittest.main()
