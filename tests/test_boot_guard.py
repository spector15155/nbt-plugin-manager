#!/usr/bin/env python3
"""Host-only gate tests. No mount, vehicle, boot-script or network operations."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class BootGuardTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = tempfile.TemporaryDirectory(prefix="npm-guard-build-")
        cls.binary = Path(cls.build.name) / "guard"
        subprocess.run(["g++", "-std=c++11", "-Wno-deprecated-declarations", "-DNBTPM_HOST",
                        str(ROOT / "src/boot_guard.cpp"), "-lcrypto", "-o", str(cls.binary)], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.build.cleanup()

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="npm-guard-")
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.base = self.root / "var/opt/nbtpm"
        self.base.mkdir(parents=True, mode=0o700)
        (self.root / "dev/shmem").mkdir(parents=True)
        (self.root / "mnt/umass0").mkdir(parents=True)
        volume = self.root / "fs/sda0"
        self.plugin = volume / "opt/hmi/ID5/data/ro/Plugins/NpmManager"
        self.plugin.mkdir(parents=True)
        self.manifest = self.plugin / "NpmManager.manifest"
        self.manifest.write_text("manager-manifest\n")
        (self.plugin / "libNpmManager.so").write_bytes(b"test library")
        for name in ("bin/HmiMain3D", "lib/libAppFramework.A.so", "lib/libCoreFramework.A.so"):
            p = volume / "opt/hmi/ID5" / name
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_text(name)
        self.saved = volume / "opt/nbtpm/quarantine/NpmManager.manifest"

    def run_guard(self, action, code=0, **fault):
        env = os.environ.copy()
        env.update(fault)
        result = subprocess.run([str(self.binary), "--root", str(self.root), action],
                                text=True, capture_output=True, env=env)
        self.assertEqual(result.returncode, code, result.stdout + result.stderr)
        return result.stdout

    def test_unarmed_gate_and_status_do_not_change_manifest(self):
        self.run_guard("status")
        self.run_guard("gate", 30)
        self.assertTrue(self.manifest.exists())
        self.assertFalse((self.base / "boot-attempt").exists())

    def test_system_var_alias_trial_and_quarantine_use_physical_state(self):
        target = self.root / "fs/sda1"
        (self.root / "var").rename(target)
        (self.root / "var").symlink_to("/fs/sda1", target_is_directory=True)
        self.base = target / "opt/nbtpm"
        self.run_guard("arm")
        self.assertIn("TRIAL_ALLOWED", self.run_guard("gate"))
        self.assertTrue((self.base / "boot-attempt").exists())
        self.run_guard("gate", 20)
        self.assertFalse(self.manifest.exists())
        self.assertTrue((self.base / "hmi-disabled").exists())
        self.assertEqual(self.saved.read_text(), "manager-manifest\n")

    def test_attempt_latched_before_permission_second_gate_quarantines(self):
        self.run_guard("arm")
        self.assertIn("TRIAL_ALLOWED", self.run_guard("gate"))
        self.assertTrue((self.base / "boot-attempt").exists())
        self.run_guard("gate", 20)
        self.assertFalse(self.manifest.exists())
        self.assertEqual(self.saved.read_text(), "manager-manifest\n")
        self.assertTrue((self.base / "hmi-disabled").exists())
        self.assertFalse((self.base / "volume-uncertain").exists())
        self.run_guard("gate", 20)
        self.run_guard("arm", 30)

    def test_usb_flag_quarantines_only_manager_without_executing_usb(self):
        other = self.plugin.parent / "FactoryPlugin"
        other.mkdir()
        (other / "FactoryPlugin.manifest").write_text("factory")
        (self.root / "mnt/umass0/NBT_SAFE_MODE").write_text("this is not executable code")
        self.run_guard("gate", 20)
        self.assertEqual((other / "FactoryPlugin.manifest").read_text(), "factory")
        self.assertTrue((self.plugin / "libNpmManager.so").exists())

    def test_changed_candidate_is_quarantined(self):
        self.run_guard("arm")
        (self.plugin / "libNpmManager.so").write_text("changed")
        self.run_guard("gate", 20)
        self.assertFalse((self.base / "boot-attempt").exists())
        self.assertFalse(self.manifest.exists())
        self.assertEqual(self.saved.read_text(), "manager-manifest\n")
        self.assertTrue((self.base / "hmi-disabled").exists())

    def test_quarantine_conflict_preserves_both_manifests(self):
        self.saved.parent.mkdir(parents=True)
        self.saved.write_text("older backup")
        self.run_guard("disable", 30)
        self.assertEqual(self.manifest.read_text(), "manager-manifest\n")
        self.assertEqual(self.saved.read_text(), "older backup")
        self.assertTrue((self.base / "hmi-disabled").exists())

    def test_quarantine_publish_failure_preserves_manifest_and_disable_latch(self):
        self.run_guard("disable", 30, NBTPM_FAIL="link", NBTPM_FAIL_PATH="NpmManager.manifest")
        self.assertTrue(self.manifest.exists())
        self.assertTrue((self.base / "hmi-disabled").exists())
        self.assertFalse((self.base / "volume-uncertain").exists())

    def test_failed_state_write_never_permits_trial(self):
        self.run_guard("arm")
        self.run_guard("gate", 30, NBTPM_FAIL="write", NBTPM_FAIL_PATH="boot-attempt")

    def test_symlink_and_untrusted_state_refused(self):
        target = self.root / "target"
        target.write_text("keep")
        (self.base / "hmi-disabled").symlink_to(target)
        self.run_guard("gate", 30)
        self.assertTrue(self.manifest.exists())
        self.assertEqual(target.read_text(), "keep")

    def test_uncertain_volume_never_permits_gate(self):
        self.run_guard("arm")
        marker = self.base / "volume-uncertain"
        marker.write_text("uncertain")
        marker.chmod(0o600)
        self.run_guard("gate", 30)
        self.run_guard("arm", 30)
        self.run_guard("disable", 30)
        self.assertTrue(self.manifest.exists())

    def test_shared_manager_lock_prevents_quarantine(self):
        import fcntl
        with (self.root / "dev/shmem/nbtpm.lock").open("w") as lock:
            os.chmod(lock.name, 0o600)
            fcntl.lockf(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            self.run_guard("disable", 30)
        self.assertTrue(self.manifest.exists())
        self.assertFalse((self.base / "hmi-disabled").exists())

    def test_interrupted_publication_with_both_names_refuses_retry(self):
        self.saved.parent.mkdir(parents=True)
        os.link(self.manifest, self.saved)
        self.run_guard("disable", 30)
        self.assertTrue(self.manifest.exists())
        self.assertEqual(self.saved.read_text(), "manager-manifest\n")
        self.assertTrue((self.base / "hmi-disabled").exists())


if __name__ == "__main__":
    unittest.main()
