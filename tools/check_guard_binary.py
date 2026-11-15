#!/usr/bin/env python3
"""Reject dynamic/interpreted guard binaries; this does not qualify execution or boot ordering."""
import argparse
from pathlib import Path
import struct


def verify(raw):
    def require(ok, reason):
        if not ok:
            raise ValueError(reason)
    require(52 <= len(raw) <= 32 * 1024 * 1024, "Guard ELF size refused")
    require(raw[:7] == b"\x7fELF\x01\x01\x01", "Guard must be ELF32 LE")
    require(struct.unpack_from("<HH", raw, 16) == (2, 40), "Guard must be an ARM executable")
    entry, phoff = struct.unpack_from("<II", raw, 24)
    size, count = struct.unpack_from("<HH", raw, 42)
    require(size == 32 and 0 < count <= 64 and phoff >= 52 and phoff + size * count <= len(raw), "Invalid guard program headers")
    executable_entry = False
    for i in range(count):
        kind, offset, address, physical, file_size, memory_size, flags, align = struct.unpack_from("<8I", raw, phoff + size * i)
        require(kind not in (2, 3), "Guard has PT_DYNAMIC/PT_INTERP; shared-library independence is not satisfied")
        if kind == 1:
            require(file_size <= memory_size and offset + file_size <= len(raw), "Invalid guard load segment")
            if flags & 1 and address <= entry < address + file_size:
                executable_entry = True
    require(executable_entry, "Guard entry is not in an executable file-backed segment")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path)
    args = parser.parse_args()
    if args.binary.stat().st_size > 32 * 1024 * 1024:
        parser.error("Guard binary exceeds limit")
    verify(args.binary.read_bytes())
    print("Guard static ARM ELF check passed: no PT_DYNAMIC or PT_INTERP. Target execution and boot ordering remain unverified.")


if __name__ == "__main__":
    main()
