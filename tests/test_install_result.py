"""Strict native install-frame parity tests; parser-only, never invokes a HU installer."""
from pathlib import Path
import re
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
ANDROID = ROOT.parent / "nbt-workbench-android"
FIXTURE = ANDROID / "tests/fixtures/registered-start-live-complete.txt"
DIGEST = re.search(r'storeKitDigest="([0-9a-f]{64})"', (ROOT / "src/store_install_pins.hpp").read_text()).group(1)
BASE = FIXTURE.read_text(encoding="ascii")
FRAME = (BASE.replace("NBTPM-MANUAL-REGISTERED-1", "NBTPM-STORE-INSTALL-1")
         .replace("END-NBTPM-MANUAL-REGISTERED", "END-NBTPM-STORE-INSTALL")
         .replace("persistent_writes_requested=1", f"kit_digest={DIGEST}\nfresh_install=0\nfiles_installed=1\npersistent_writes_requested=1"))


class InstallResultTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.temp.cleanup)
        cls.binary = Path(cls.temp.name) / "install-result"
        subprocess.run([
            "g++", "-std=c++98", "-Wall", "-Wextra", "-Werror", "-Wno-deprecated-declarations",
            "-I", str(ROOT), str(ROOT / "tests/test_install_result.cpp"), "-lcrypto", "-o", str(cls.binary)
        ], check=True)

    def parse(self, frame, accepts=True):
        path = Path(self.temp.name) / "frame.txt"
        path.write_text(frame, encoding="ascii")
        result = subprocess.run([str(self.binary), str(path)], capture_output=True, text=True, timeout=10)
        self.assertEqual(result.returncode, 0 if accepts else 1, result.stderr)
        return result.stdout.strip()

    def test_complete_matches_registered_start_fixture_and_java_shape(self):
        self.assertEqual(self.parse(FRAME), "complete load_reply fresh=0 files=1")
        for old, new in [
            ("load_send_rc=0", "load_send_rc=-999"),
            ("unregister_send_rc=0", "unregister_send_rc=-999"),
            ("unload_send_rc=0", "unload_send_rc=-999"),
            ("unload_seen=1", "unload_seen=0"),
            ("load_source=8219", "load_source=1"),
            ("load_destination=8285", "load_destination=1"),
            ("stage=load_reply", "stage=registered_preflight"),
            (f"kit_digest={DIGEST}", "kit_digest=" + "0" * 64),
        ]:
            with self.subTest(old=old): self.parse(FRAME.replace(old, new), accepts=False)
        self.parse(FRAME.replace("load_seen=1\n", "load_seen=1\nunknown=1\n"), accepts=False)
        self.parse(FRAME.replace("END-NBTPM-STORE-INSTALL\n", ""), accepts=False)

    def test_missing_registry_error_is_fresh_install_only(self):
        missing = FRAME.replace("unload_operation=13", "unload_operation=9").replace("unload_result=0", "unload_result=4")
        self.parse(missing, accepts=False)
        self.assertEqual(self.parse(missing.replace("fresh_install=0", "fresh_install=1")), "complete load_reply fresh=1 files=1")

    def test_already_installed_requires_exact_no_action_baseline(self):
        current = FRAME.replace("status=complete", "status=already_installed").replace("stage=load_reply", "stage=registered_preflight")
        replacements = {
            "attached": "0", "subscriptions": "0", "device_seen": "0", "device": "0", "comm_seen": "0", "comm": "0",
            "registry_seen": "0", "last_id": "0", "last_type": "0", "last_capacity": "0", "last_size": "0",
            "last_cursor": "0", "last_error": "0", "targets": "0", "registration_requests": "0",
            "registration_send_rc": "-999", "registration_seen": "0", "registered_client": "4294967295",
            "registered_device": "0", "unregister_requests": "0", "unregister_send_rc": "-999", "most_messages_requested": "0",
            "load_requests": "0", "load_send_rc": "-999", "load_seen": "0", "load_operation": "0", "load_result": "255",
            "load_source": "0", "load_destination": "0", "unload_requests": "0", "unload_send_rc": "-999",
            "unload_seen": "0", "unload_operation": "0", "unload_result": "255", "unload_source": "0", "unload_destination": "0",
            "trial_renewed": "0", "journal_written": "0", "fresh_install": "0", "files_installed": "0",
        }
        for key, value in replacements.items():
            current = re.sub(rf"(?m)^{key}=.*$", f"{key}={value}", current)
        current = current.replace("target=8219,1\n", "")
        self.assertEqual(self.parse(current), "already_installed registered_preflight fresh=0 files=0")
        self.parse(current.replace("load_requests=0", "load_requests=1"), accepts=False)
        self.parse(current.replace("stage=registered_preflight", "stage=load_reply"), accepts=False)


if __name__ == "__main__":
    unittest.main()
