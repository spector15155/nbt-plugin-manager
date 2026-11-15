"""Synthetic ARM ELF fixtures: never execute the guard or any firmware."""
import importlib.util
from pathlib import Path
import struct
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("check_guard", ROOT / "tools/check_guard_binary.py")
guard = importlib.util.module_from_spec(spec)
spec.loader.exec_module(guard)


def binary(extra=None):
    raw = bytearray(512)
    raw[:7] = b"\x7fELF\x01\x01\x01"
    struct.pack_into("<HH", raw, 16, 2, 40)
    struct.pack_into("<II", raw, 24, 0x1000, 52)
    struct.pack_into("<HH", raw, 42, 32, 1 if extra is None else 2)
    struct.pack_into("<8I", raw, 52, 1, 256, 0x1000, 0, 64, 64, 5, 4096)
    if extra is not None: struct.pack_into("<8I", raw, 84, extra, 0, 0, 0, 0, 0, 0, 0)
    return raw


class GuardBinaryTests(unittest.TestCase):
    def test_static_arm_executable_is_accepted(self):
        guard.verify(binary())

    def test_dynamic_section_and_interpreter_are_refused(self):
        for kind in (2, 3):
            with self.assertRaisesRegex(ValueError, "PT_DYNAMIC/PT_INTERP"):
                guard.verify(binary(kind))

    def test_wrong_kind_architecture_and_format_are_refused(self):
        for offset, value in ((4, 2), (5, 2), (16, 3), (18, 3)):
            raw = binary();raw[offset] = value
            with self.assertRaises(ValueError): guard.verify(raw)

    def test_header_bounds_and_entry_point_are_checked(self):
        for offset, value, fmt in ((28, 500, "I"), (42, 31, "H"), (44, 65, "H"), (24, 0x2000, "I")):
            raw = binary();struct.pack_into("<" + fmt, raw, offset, value)
            with self.assertRaises(ValueError): guard.verify(raw)
        with self.assertRaises(ValueError): guard.verify(binary()[:51])

    def test_segment_extent_is_checked(self):
        raw = binary();struct.pack_into("<I", raw, 52+16, 400)
        with self.assertRaises(ValueError): guard.verify(raw)


if __name__ == "__main__":
    unittest.main()
