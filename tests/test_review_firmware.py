"""Offline static review tests; synthetic data only, no vehicle or proprietary firmware required."""
import hashlib
import importlib.util
import json
from pathlib import Path
import struct
import tempfile
import unittest
import warnings
import zipfile

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("firmware_review", ROOT / "tools/review_firmware.py")
review = importlib.util.module_from_spec(spec)
spec.loader.exec_module(review)


def archive(path, change=None, extra=None):
    payload = bytearray(64)
    payload[:6] = b"\x7fELF\x01\x01"
    payload[18] = 40
    raw = bytes(payload)
    records = [{"path": remote, "status": "ok", "size": 64, "sha256": review.digest(raw)} for remote in review.FILES.values()]
    fingerprint = review.digest(((review.digest(raw) + "\n") * 3).encode())
    manifest = {"schema": "NBTPM-FIRMWARE-REVIEW-1", "archive_complete": True,
                "archive_files": ["firmware/" + name for name in review.FILES],
                "hu_report": {"firmware": records, "fingerprint": fingerprint}}
    if change:
        change(manifest)
    with zipfile.ZipFile(path, "w") as output:
        for name in review.FILES:
            output.writestr("firmware/" + name, raw)
        output.writestr("review.json", json.dumps(manifest))
        if extra:
            with warnings.catch_warnings():
                warnings.simplefilter("ignore", UserWarning)
                output.writestr(extra, b"must not be extracted")


def table_fixture(slots, secondary=False):
    base = 0x1000
    size = 172 if secondary else 20
    memory = {base + index: 0 for index in range(size)}
    if secondary:
        for offset, value in enumerate(struct.pack("<i", -4)):
            memory[base + 144 + offset] = value
    relocations = {base + 8 + 4 * slot: name for slot, name in slots.items()}
    return {"address": base, "section": ".data.rel.ro", "size": size}, relocations, memory


class FirmwareReviewTests(unittest.TestCase):
    def setUp(self):
        self.storage = tempfile.TemporaryDirectory()
        self.addCleanup(self.storage.cleanup)
        self.path = Path(self.storage.name) / "review.zip"

    def test_archive_hashes_and_fingerprint_are_recomputed(self):
        archive(self.path)
        data, fingerprint = review.read_archive(self.path)
        self.assertEqual(list(data), list(review.FILES))
        self.assertEqual(fingerprint, hashlib.sha256(((review.digest(next(iter(data.values()))) + "\n") * 3).encode()).hexdigest())

    def test_member_inventory_rejects_traversal_and_duplicate_members(self):
        for extra in ("../HmiMain3D", "firmware/HmiMain3D"):
            archive(self.path, extra=extra)
            with self.assertRaisesRegex(ValueError, "ZIP member"):
                review.read_archive(self.path)
        self.assertFalse((self.path.parent / "HmiMain3D").exists())

    def test_hash_size_fingerprint_and_completion_fail_closed(self):
        changes = [lambda m: m.update(archive_complete=False),
                   lambda m: m["hu_report"].update(fingerprint="0" * 64),
                   lambda m: m["hu_report"]["firmware"][0].update(sha256="0" * 64),
                   lambda m: m["hu_report"]["firmware"][1].update(size=65)]
        for change in changes:
            archive(self.path, change)
            with self.assertRaises(ValueError):
                review.read_archive(self.path)

    def test_oversized_manifest_is_refused(self):
        archive(self.path, lambda m: m.update(note="x" * (129 * 1024)))
        with self.assertRaisesRegex(ValueError, "size refused"):
            review.read_archive(self.path)

    def test_objdump_parser_handles_versions_weak_symbols_and_undefineds(self):
        table = review.symbols("00000000      D  *UND* 00000000 constructor\n"
                               "00001200 g DF .text 00000010 method\n"
                               "00001000 w DO .data.rel.ro 00000014 Base vtable\n")
        self.assertEqual(table["constructor"]["section"], "*UND*")
        self.assertEqual(table["method"]["address"], 0x1200)
        self.assertEqual(table["vtable"]["size"], 20)
        self.assertEqual(review.relocations("00001010 R_ARM_ABS32 __cxa_pure_virtual\n"), {0x1010: "__cxa_pure_virtual"})

    def test_primary_table_and_runnable_contracts_match(self):
        for slots, secondary, count in ((review.APP_SLOTS, True, 34), (review.RUN_SLOTS, False, 3)):
            table, relocations, memory = table_fixture(slots, secondary)
            result = review.table_review(table, relocations, memory, slots, count, secondary)
            self.assertTrue(result["matches"])

    def test_wrong_callback_short_table_and_wrong_headers_are_rejected(self):
        for scenario in ("callback", "size", "primary-header", "secondary-header"):
            table, relocations, memory = table_fixture(review.APP_SLOTS, True)
            if scenario == "callback": relocations[0x1000 + 8 + 22 * 4] = "wrong_method"
            if scenario == "size": table["size"] = 64
            if scenario == "primary-header": memory[0x1000] = 1
            if scenario == "secondary-header": memory[0x1000 + 144] = 0
            self.assertFalse(review.table_review(table, relocations, memory, review.APP_SLOTS, 34, True)["matches"])

    def test_full_source_contract_is_checked_even_when_plugin_lacks_constructor_import(self):
        archive(self.path)
        data, fingerprint = review.read_archive(self.path)
        paths = {}
        for name, raw in data.items():
            paths[name] = self.path.parent / name
            paths[name].write_bytes(raw)
        plugin = self.path.parent / "plugin.so"
        plugin.write_bytes(next(iter(data.values())))

        class Dumper:
            missing_constructor = False
            def run(self, path, *args):
                if path == plugin:
                    return "00000000 D *UND* 00000000 regular_import\n" if args == ("-T",) else " NEEDED libcrypto.so.1\n"
                is_app = Path(path).name == "libAppFramework.A.so"
                slots = review.APP_SLOTS if is_app else review.RUN_SLOTS
                if args == ("-T",):
                    lines = ["00002000 g DF .text 00000004 " + name for name in review.REQUIRED
                             if not name.startswith("_ZTV") and not (self.missing_constructor and name == review.CONSTRUCTOR)]
                    if is_app: lines += ["00001000 g DO .data.rel.ro 000000ac _ZTVN3bmw9PluginAppE"]
                    else: lines += ["00001000 w DO .data.rel.ro 00000014 Base _ZTVN3bmw8RunnableE"]
                    return "\n".join(lines)
                if args == ("-R",):
                    return "\n".join(f"{0x1000+8+4*slot:08x} R_ARM_ABS32 {target}" for slot, target in slots.items())
                table, relocations, memory = table_fixture(slots, is_app)
                raw = bytes(memory[address] for address in sorted(memory))
                return "\n".join(f"{0x1000+i:08x} " + " ".join(raw[offset:offset+4].hex() for offset in range(i, min(i+16,len(raw)),4)) for i in range(0,len(raw),16))

        dumper = Dumper()
        result = review.analyze(paths, plugin, fingerprint, dumper)
        self.assertTrue(result["static_contract_checks_match"])
        self.assertFalse(result["constructor_import_present_in_plugin"])
        self.assertFalse(result["profile_approved"])
        self.assertFalse(result["native_compatibility_verified"])
        self.assertFalse(result["recovery_verified"])
        self.assertEqual(result["plugin_needed_libraries"], ["libcrypto.so.1"])
        dumper.missing_constructor = True
        result = review.analyze(paths, plugin, fingerprint, dumper)
        self.assertFalse(result["static_contract_checks_match"])


if __name__ == "__main__":
    unittest.main()
