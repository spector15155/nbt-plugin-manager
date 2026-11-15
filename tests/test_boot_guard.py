#!/usr/bin/env python3
"""Host-only gate tests. No mount, vehicle, boot-script or network operations."""
import os
from pathlib import Path
import subprocess
import tempfile
import time
import unittest

ROOT = Path(__file__).resolve().parents[1]
HANDOFF_DRIVER = r'''
#include "hmi/start_guard.hpp"
int main(int argc,char**argv) {
    try {
        npm::need(argc==2 || argc==3,"TEST","root required");npm::Layout layout(argv[1]);
        if(npmApprovedHmiProfile(npm::deviceFingerprint(layout)))return 2;
        if(argc==3)return npmguard::ready(layout,true,(long)time(NULL))?0:1;
        return npmguard::acquire(layout,true,(long)time(NULL)) ? 0 : 1;
    }catch(const std::exception&e){fprintf(stderr,"%s",e.what());return 1;}
}
'''


class BootGuardTests(unittest.TestCase):
    def test_capabilities_are_read_only_and_identify_the_shared_lock_protocol(self):
        before={p.name:p.read_bytes() for p in self.base.iterdir() if p.is_file()}
        self.assertEqual(self.run_guard("capabilities").strip(),"NBTPM-GUARD-2 settings-operation-lock")
        self.assertEqual(before,{p.name:p.read_bytes() for p in self.base.iterdir() if p.is_file()})
        self.assertFalse((self.base/"operation.lock").exists())

    def test_read_only_permission_check_never_consumes_the_arm(self):
        self.run_guard("arm");self.run_guard("gate")
        before={p.name:p.read_bytes() for p in self.base.iterdir() if p.is_file()}
        result=subprocess.run([str(self.hmi_guard),str(self.root),'ready'],capture_output=True,text=True)
        self.assertEqual(result.returncode,0,result.stderr)
        self.assertEqual(before,{p.name:p.read_bytes() for p in self.base.iterdir() if p.is_file()})

    def test_read_only_check_denies_expired_permission_without_clearing_evidence(self):
        self.run_guard("arm");self.run_guard("gate")
        arm=self.base/"hmi-arm";checkpoint=self.base/"boot-attempt"
        fingerprint=arm.read_text().split()[1];expired=int(time.time())-120
        arm.write_text(f"NBTPM-HMI-1 {fingerprint} {expired}\n")
        checkpoint.write_text(f"NBTPM-BOOT-ATTEMPT-1 {fingerprint} {expired}\n")
        before={p.name:p.read_bytes() for p in self.base.iterdir() if p.is_file()}
        result=subprocess.run([str(self.hmi_guard),str(self.root),'ready'],capture_output=True,text=True)
        self.assertEqual(result.returncode,1,result.stderr)
        self.assertEqual(before,{p.name:p.read_bytes() for p in self.base.iterdir() if p.is_file()})

    @classmethod
    def setUpClass(cls):
        cls.build = tempfile.TemporaryDirectory(prefix="npm-guard-build-")
        cls.binary = Path(cls.build.name) / "guard"
        subprocess.run(["g++", "-std=c++11", "-Wno-deprecated-declarations", "-DNBTPM_HOST",
                        str(ROOT / "src/boot_guard.cpp"), "-lcrypto", "-o", str(cls.binary)], check=True)
        source = Path(cls.build.name) / "handoff.cpp"
        source.write_text(HANDOFF_DRIVER)
        cls.hmi_guard = Path(cls.build.name) / "hmi-guard"
        subprocess.run(["g++", "-std=gnu++98", "-Wno-deprecated-declarations", "-I", str(ROOT),
                        str(source), "-lcrypto", "-o", str(cls.hmi_guard)], check=True)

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

    def test_gate_hands_private_expiring_arm_to_real_hmi_guard_once(self):
        self.run_guard("arm")
        self.assertFalse((self.base / "hmi-arm").exists())
        self.run_guard("gate")
        arm = self.base / "hmi-arm"
        fields = arm.read_text().split()
        self.assertEqual(fields[0], "NBTPM-HMI-1")
        self.assertEqual(len(fields[1]), 64)
        self.assertLessEqual(abs(int(fields[2]) - int(time.time())), 60)
        self.assertEqual(arm.stat().st_mode & 0o777, 0o600)
        # Test-only reviewed=true; the synthetic firmware is absent from compiled trial profiles.
        result = subprocess.run([str(self.hmi_guard), str(self.root)], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertFalse(arm.exists())
        self.assertEqual((self.base / "hmi-attempt").read_text(), fields[1] + "\n")
        self.assertEqual(subprocess.run([str(self.hmi_guard), str(self.root)]).returncode, 1)
        self.run_guard("gate", 20)

    def test_failed_hmi_arm_write_never_reports_permission_and_keeps_attempt(self):
        self.run_guard("arm")
        self.run_guard("gate", 30, NBTPM_FAIL="write", NBTPM_FAIL_PATH="hmi-arm")
        self.assertTrue((self.base / "boot-attempt").exists())
        result = subprocess.run([str(self.hmi_guard), str(self.root)], capture_output=True, text=True)
        self.assertNotEqual(result.returncode, 0)
        self.run_guard("gate", 30)

    def test_existing_hmi_arm_is_not_overwritten(self):
        self.run_guard("arm")
        arm = self.base / "hmi-arm"
        arm.write_text("preserve this evidence\n");arm.chmod(0o600)
        self.run_guard("gate", 30)
        self.assertEqual(arm.read_text(), "preserve this evidence\n")
        self.assertFalse((self.base / "boot-attempt").exists())

    def test_system_var_alias_trial_and_quarantine_use_physical_state(self):
        target = self.root / "fs/sda1"
        (self.root / "var").rename(target)
        (self.root / "var").symlink_to("/fs/sda1", target_is_directory=True)
        self.base = target / "opt/nbtpm"
        self.run_guard("arm")
        self.assertIn("TRIAL_ALLOWED", self.run_guard("gate"))
        self.assertTrue((self.base / "boot-attempt").exists())
        handoff = subprocess.run([str(self.hmi_guard), str(self.root)], capture_output=True, text=True)
        self.assertEqual(handoff.returncode, 0, handoff.stderr)
        self.assertTrue((self.base / "hmi-attempt").exists())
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

    def test_failed_readonly_confirmation_never_allows_followup_gate(self):
        self.run_guard("disable", 30, NBTPM_FAIL="readonly-query")
        self.assertTrue((self.base / "hmi-disabled").exists())
        self.assertTrue((self.base / "volume-uncertain").exists())
        self.assertTrue(self.saved.exists())
        self.run_guard("gate", 30)

    def test_writable_mode_failure_preserves_manifest_and_disable_flag(self):
        self.run_guard("disable", 30, NBTPM_FAIL="writable-readonly")
        self.assertTrue(self.manifest.exists())
        self.assertTrue((self.base / "hmi-disabled").exists())
        self.assertFalse((self.base / "volume-uncertain").exists())

    def test_shared_manager_lock_prevents_quarantine(self):
        import fcntl
        with (self.base / "operation.lock").open("w") as lock:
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
