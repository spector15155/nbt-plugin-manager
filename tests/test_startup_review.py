"""Offline startup evidence tests. No vehicle, binary execution or firmware approval."""
import importlib.util
import json
from pathlib import Path
import struct
import tempfile
import unittest
from unittest import mock
import warnings
import zipfile

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("review_startup", ROOT / "tools/review_startup.py")
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)


def elf():
    data = bytearray(256)
    data[:6] = b"\x7fELF\x01\x01"
    struct.pack_into("<H", data, 18, 40)
    struct.pack_into("<I", data, 28, 52)
    struct.pack_into("<HH", data, 42, 32, 1)
    struct.pack_into("<8I", data, 52, 1, 128, 0x1e6e0, 0, 16, 16, 5, 4)
    data[128:144] = bytes.fromhex("00482de90100a0e304b08de20088bde8")
    return bytes(data)


class StartupReviewTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.path = Path(self.temp.name) / "review.zip"
        self.report = {"schema": "NBTPM-STARTUP-REVIEW-1", "archive_complete": True,
                       "read_only_collection": True, "hu_writes_requested": False,
                       "recovery_verified": False, "records": []}
        self.entries = {}
        for name in sorted(module.FACTS):
            self.add_fact(name, b"Exit: 0\nlibNbtAad.so\n")

    def add_fact(self, name, data):
        entry = "facts/" + name + ".txt"
        self.entries[entry] = data
        self.report["records"].append({"kind": "fact", "name": name, "status": "captured",
                                       "entry": entry, "export_sha256": module.digest(data)})

    def add_file(self, path, raw, binary):
        entry = "files/00-" + path.rsplit("/", 1)[1] + ("" if binary else ".txt")
        self.entries[entry] = raw
        record = {"kind": "file", "path": path, "status": "captured", "entry": entry,
                  "export_sha256": module.digest(raw), "source_sha256": module.digest(raw),
                  "export_size": len(raw), "source_size": len(raw), "text_redaction_applied": not binary}
        self.report["records"].append(record)
        return record

    def write(self, duplicate=False):
        with zipfile.ZipFile(self.path, "w") as archive:
            for name, data in self.entries.items():
                archive.writestr(name, data)
            if duplicate:
                with warnings.catch_warnings():
                    warnings.simplefilter("ignore", UserWarning)
                    archive.writestr(next(iter(self.entries)), b"duplicate")
            archive.writestr("review.json", json.dumps(self.report))

    def test_optional_gaps_do_not_approve_startup_or_claim_mapping_absence(self):
        self.report["records"].append({"kind": "file", "path": module.DSI_PATH, "status": "absent"})
        self.write()
        review = module.review(self.path)
        self.assertFalse(review["startup_approved"])
        self.assertFalse(review["recovery_verified"])
        self.assertFalse(review["inputs_executed"])
        self.assertFalse(review["publisher_authenticity_verified"])
        self.assertFalse(review["mapping_snapshot"]["absence_proves_unloaded"])
        self.assertFalse(review["mapping_snapshot"]["manager_name_observed"])
        self.assertEqual(review["unavailable"][0]["status"], "absent")

    def test_process_policy_is_reported_without_echoing_arbitrary_arguments(self):
        config = b'''<DynamicConfig><Process><Number>17</Number>
          <Name>/opt/hmi/bin/zipped/HmiMain3D</Name><Args>-c=DSI,MOSTSubSystem --password=SECRET</Args>
          <OnTerminate>IGNORE_ALL</OnTerminate><MaxProcessRestarts>0</MaxProcessRestarts>
          <FinalAction>IGNORE</FinalAction></Process></DynamicConfig>'''
        self.add_file("/fs/sda0/opt/sys/etc/starter.cfg", config, False)
        self.write()
        review = module.review(self.path)
        policy = review["startup_policies"][0]["processes"][0]
        self.assertEqual(policy["OnTerminate"], "IGNORE_ALL")
        self.assertEqual(policy["MaxProcessRestarts"], "0")
        self.assertTrue(policy["configured_dsi_most_connector"])
        self.assertNotIn("SECRET", json.dumps(review))

    def test_unknown_elf_is_not_accepted_as_reviewed_code(self):
        self.add_file(module.PLUGIN_PATH, elf(), True)
        self.add_file(module.DSI_PATH, elf(), True)
        self.add_file(module.BASE_PATH, elf(), True)
        self.add_file(module.MOST_PATH, elf(), True)
        self.write()
        review = module.review(self.path)
        self.assertFalse(review["legacy_library_check"]["reviewed_binary_match"])
        self.assertNotIn("returns_true_unconditionally", review["legacy_library_check"])
        self.assertFalse(review["dsi_transport"]["reviewed_binary_match"])
        self.assertFalse(review["dsi_transport"]["reviewed_most_binary_match"])
        self.assertNotIn("payload_byte_order", review["hmi_uint16_encoding"])

    def test_reviewed_library_check_requires_hash_and_exact_code(self):
        raw = elf()
        self.add_file(module.PLUGIN_PATH, raw, True)
        self.write()
        with mock.patch.object(module, "PLUGIN_HASH", module.digest(raw)):
            review = module.review(self.path)
            self.assertTrue(review["legacy_library_check"]["returns_true_unconditionally"])
            self.assertFalse(review["startup_approved"])
        broken = bytearray(raw); broken[132] = 2
        self.entries.clear(); self.report["records"].clear()
        for name in sorted(module.FACTS): self.add_fact(name, b"Exit: 0\n")
        self.add_file(module.PLUGIN_PATH, bytes(broken), True)
        self.write()
        with mock.patch.object(module, "PLUGIN_HASH", module.digest(broken)):
            with self.assertRaisesRegex(ValueError, "code mismatch"): module.review(self.path)

    def test_hash_mismatch_and_binary_source_mismatch_are_refused(self):
        record = self.add_file(module.DSI_PATH, elf(), True)
        for key in ("export_sha256", "source_sha256"):
            old = record[key]; record[key] = "0" * 64; self.write()
            with self.assertRaises(ValueError): module.review(self.path)
            record[key] = old

    def test_duplicate_entries_records_and_unreferenced_members_are_refused(self):
        self.write(duplicate=True)
        with self.assertRaisesRegex(ValueError, "Duplicate"): module.review(self.path)
        self.report["records"].append(self.report["records"][0].copy()); self.write()
        with self.assertRaisesRegex(ValueError, "Duplicate"): module.review(self.path)
        self.report["records"].pop()
        self.entries["../../escape"] = b"no"
        self.write()
        with self.assertRaisesRegex(ValueError, "Unreferenced"): module.review(self.path)
        self.assertFalse((Path(self.temp.name).parent / "escape").exists())

    def test_incomplete_and_mutating_reports_are_refused(self):
        for key, value in (("archive_complete", False), ("hu_writes_requested", True),
                           ("read_only_collection", False), ("recovery_verified", True)):
            old = self.report[key]; self.report[key] = value; self.write()
            with self.assertRaises(ValueError): module.review(self.path)
            self.report[key] = old

    def test_failed_fact_output_is_not_used_as_mapping_evidence(self):
        record = next(r for r in self.report["records"] if r["name"] == "hmi_memory")
        self.entries[record["entry"]] = b"libNpmManager.so\n"
        record.update(status="unavailable", export_sha256=module.digest(self.entries[record["entry"]]))
        self.write()
        review = module.review(self.path)
        self.assertFalse(review["mapping_snapshot"]["available"])
        self.assertFalse(review["mapping_snapshot"]["manager_name_observed"])

    def test_mapping_match_is_only_a_snapshot(self):
        record = next(r for r in self.report["records"] if r["name"] == "hmi_memory")
        self.entries[record["entry"]] = b" libNpmManager.so @12340000\n"
        record["export_sha256"] = module.digest(self.entries[record["entry"]])
        self.write()
        snapshot = module.review(self.path)["mapping_snapshot"]
        self.assertTrue(snapshot["manager_name_observed"])
        self.assertFalse(snapshot["boot_behavior_verified"])

    def test_xml_entities_and_wrong_roots_are_refused(self):
        for raw in (b'<!DOCTYPE DynamicConfig [<!ENTITY x "unsafe">]><DynamicConfig/>', b'<Other/>'):
            with self.assertRaises(ValueError): module.starter_policy(raw)

    def test_elf_reads_require_file_backed_bounds(self):
        raw = elf()
        self.assertEqual(module.read_va(raw, 0x1e6e0, 4), bytes.fromhex("00482de9"))
        for address, size in ((0, 1), (0x1e6ef, 2)):
            with self.assertRaises(ValueError): module.read_va(raw, address, size)
        bad = bytearray(raw); struct.pack_into("<I", bad, 28, len(raw) - 1)
        with self.assertRaises(ValueError): module.read_va(bad, 0x1e6e0, 4)


if __name__ == "__main__":
    unittest.main()
