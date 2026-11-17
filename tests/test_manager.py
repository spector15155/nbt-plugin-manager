#!/usr/bin/env python3
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest
import zipfile

ROOT = Path(__file__).resolve().parents[1]
sys.dont_write_bytecode = True
spec = importlib.util.spec_from_file_location("npm_pack", ROOT / "tools/package.py")
pack = importlib.util.module_from_spec(spec)
spec.loader.exec_module(pack)

def digest(data): return hashlib.sha256(data).hexdigest()

class ManagerTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = tempfile.TemporaryDirectory(prefix="npm-tests-")
        cls.driver = Path(cls.build.name) / "driver"
        cls.cli = Path(cls.build.name) / "nbtpm"
        cls.inspector = Path(cls.build.name) / "nbtpm-inspect"
        cls.boundaries = Path(cls.build.name) / "boundaries"
        # Test real per-file fsync/fault paths without flushing every unrelated
        # host/WSL mount. This suite does not qualify power-loss durability.
        sync_fixture=Path(cls.build.name)/"no_global_sync.cpp"
        sync_fixture.write_text('#include <unistd.h>\nextern "C" void sync(void) throw() {}\n')
        for source, output in (("tests/driver.cpp", cls.driver), ("src/main.cpp", cls.cli), ("src/inspect.cpp", cls.inspector),
                               ("tests/boundaries.cpp", cls.boundaries)):
            subprocess.run([os.environ.get("CXX", "g++"), "-std=gnu++98", "-Wall", "-Wextra",
                            "-Wno-deprecated-declarations", "-DNBTPM_HOST", str(ROOT / source), str(sync_fixture),
                            "-lcrypto", "-o", str(output)], check=True)

    @classmethod
    def tearDownClass(cls): cls.build.cleanup()

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix="npm-case-")
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.volume = self.root / "fs/sda0"
        self.state = self.volume / "opt/nbtpm"
        self.plugins = self.volume / "opt/hmi/ID5/data/ro/Plugins"
        self.aa = self.volume / "opt/aa"
        self.config = self.root / "var/opt/nbtpm/device.conf"
        for p in (self.plugins, self.aa, self.config.parent, self.root / "dev/shmem", self.root / "mnt"):
            p.mkdir(parents=True, exist_ok=True)
        hashes = []
        for rel in ("opt/hmi/ID5/bin/HmiMain3D", "opt/hmi/ID5/lib/libAppFramework.A.so", "opt/hmi/ID5/lib/libCoreFramework.A.so"):
            p = self.volume / rel
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_bytes(rel.encode())
            hashes.append(digest(p.read_bytes()))
        self.firmware = digest(("\n".join(hashes) + "\n").encode())
        self.config.write_text(f"NBTPM-DEVICE-1 {self.firmware} allow-local-packages\n")
        self.pkg = self.package("NpmDemo", "1.0.0")

    def package(self, identifier, version, binary_padding=0):
        source = self.root / f"source-{identifier}-{version}"
        source.mkdir()
        for name in pack.names(identifier):
            path = source / name
            if name.endswith(".so") or name == "nbt-aad":
                h = bytearray(64)
                h[:7] = b"\x7fELF\x01\x01\x01"
                h[16] = 2 if name == "nbt-aad" else 3
                h[18] = 40
                path.write_bytes(bytes(h) + version.encode() + b"x" * binary_padding)
            elif name.endswith(".manifest"):
                path.write_text(f'<plugin><name>{identifier}</name><type>App</type><file>{{pluginDir}}/{identifier}</file>'
                                f'<config><parameters><DescFile>{{pluginDir}}/{identifier}.xml</DescFile>'
                                f'<TextDBFile>{{pluginDir}}/{identifier}_ALL_Texts.zip</TextDBFile>'
                                f'<ImageDBFile>{{pluginDir}}/{identifier}_ALL_Images.zip</ImageDBFile></parameters></config></plugin>')
            elif name.endswith(".xml"):
                path.write_text('<pluginApps><pluginApp><actions/><models/></pluginApp></pluginApps>')
            else:
                with zipfile.ZipFile(path, "w") as z: z.writestr("data", version)
        output = self.root / f"pkg-{identifier}-{version}"
        pack.build(identifier, version, self.firmware, source, source / "nbt-aad", output)
        return output

    def run_driver(self, *args, code=0, fault_env=None):
        env = os.environ.copy()
        for key in tuple(env):
            if key.startswith("NBTPM_FAIL"): del env[key]
        env.update(fault_env or {})
        result = subprocess.run([str(self.driver), str(self.root), *map(str, args)], capture_output=True, text=True, env=env)
        self.assertEqual(result.returncode, code, result.stdout + result.stderr)
        return result

    def plan(self, action, arg): return self.run_driver("plan", action, arg).stdout.strip()

    def act(self, action, arg, fault=None, code=0):
        ticket = self.plan(action, arg)
        args = ["apply", action, arg, ticket]
        if fault is not None: args.append(fault)
        return self.run_driver(*args, code=code)

    def reject(self, action, arg, reason):
        self.assertIn(reason, self.run_driver("plan", action, arg, code=1).stderr)

    def contents(self):
        # Ignore transaction history, but compare actual owned files and registry records.
        paths = [self.plugins, self.aa, self.state / "registry", self.state / "disabled", self.state / "history"]
        return {str(p.relative_to(self.root)): p.read_bytes() for base in paths if base.exists() for p in base.rglob("*") if p.is_file()}

    def test_install_update_disable_enable_remove_rollback(self):
        self.act("install", self.pkg)
        self.assertTrue((self.plugins / "NpmDemo/NpmDemo.manifest").exists())
        newer = self.package("NpmDemo", "1.1.0")
        self.act("install", newer)
        self.assertIn("1.1.0", (self.state / "registry/NpmDemo").read_text())

        self.act("disable", "NpmDemo")
        self.assertFalse((self.plugins / "NpmDemo/NpmDemo.manifest").exists())
        self.assertTrue((self.state / "disabled/NpmDemo.manifest").exists())
        self.act("enable", "NpmDemo")
        self.act("remove", "NpmDemo")
        self.assertFalse((self.state / "registry/NpmDemo").exists())
        self.act("rollback", "NpmDemo")
        self.assertIn("1.1.0", (self.state / "registry/NpmDemo").read_text())

    def test_recovery_repairs_empty_truncated_and_missing_live_files(self):
        self.act("install", self.pkg)
        before = self.contents()
        newer = self.package("NpmDemo", "2.0.0")
        lib = self.plugins / "NpmDemo/libNpmDemo.so"
        metadata = (lib.stat().st_mode, lib.stat().st_uid, lib.stat().st_gid)
        for content in (b"", b"broken", None):
            with self.subTest(content=content):
                self.act("install", newer, fault=107, code=88)
                if content is None: lib.unlink()
                else: lib.write_bytes(content)
                self.run_driver("recover")
                self.assertEqual(before, self.contents())
                self.assertEqual(metadata, (lib.stat().st_mode, lib.stat().st_uid, lib.stat().st_gid))
                self.assertFalse((self.state / "pending").exists())

    def test_recovery_removes_empty_file_when_snapshot_requires_absence(self):
        self.act("install", self.pkg, fault=100, code=88)
        lib = self.plugins / "NpmDemo/libNpmDemo.so"
        lib.write_bytes(b"")
        self.run_driver("recover")
        self.assertEqual({}, self.contents())
        self.assertFalse((self.state / "pending").exists())

    def test_recovery_rejects_unsafe_destinations_before_any_replacement(self):
        self.act("install", self.pkg)
        newer = self.package("NpmDemo", "2.0.0")
        lib = self.plugins / "NpmDemo/libNpmDemo.so"
        dest = self.plugins / "NpmDemo/NpmDemo.xml"
        outside = self.root / "unmanaged"
        outside.write_bytes(b"untouched")
        for kind in ("symlink", "hardlink", "directory", "fifo", "special-mode"):
            with self.subTest(kind=kind):
                self.act("install", newer, fault=107, code=88)
                lib.write_bytes(b"")
                original = dest.read_bytes()
                dest.unlink()
                if kind == "symlink": dest.symlink_to(outside)
                elif kind == "hardlink": os.link(outside, dest)
                elif kind == "directory": dest.mkdir()
                elif kind == "fifo": os.mkfifo(dest)
                else:
                    dest.write_bytes(b"")
                    dest.chmod(0o4644)
                result = self.run_driver("recover", code=1)
                self.assertIn("PM003", result.stderr)
                self.assertEqual(b"", lib.read_bytes())
                self.assertEqual(b"untouched", outside.read_bytes())
                self.assertTrue((self.state / "pending").exists())
                if kind == "directory": dest.rmdir()
                else: dest.unlink()
                dest.write_bytes(original)
                self.run_driver("recover")

    def test_empty_backup_is_rejected_even_when_live_file_is_empty(self):
        self.act("install", self.pkg)
        newer = self.package("NpmDemo", "2.0.0")
        self.act("install", newer, fault=100, code=88)
        (self.plugins / "NpmDemo/libNpmDemo.so").write_bytes(b"")
        tx = (self.state / "pending").read_text().strip()
        (self.state / "transactions" / tx / "old-0").write_bytes(b"")
        before = self.contents()
        self.run_driver("recover", code=1)
        self.assertEqual(before, self.contents())
        self.assertTrue((self.state / "pending").exists())

    def test_adopt_aa_and_update_official_plugin(self):
        aa = self.package("NbtAad", "1.0.0")
        dest = self.plugins / "NbtAad"
        dest.mkdir()
        for name in pack.names("NbtAad"):
            (self.aa / name if name == "nbt-aad" else dest / name).write_bytes((aa / name).read_bytes())
        (self.aa / "nbt-aad.env").write_bytes(b"user settings")
        self.reject("install", aa, "PM001")
        originals = {p: (p.stat().st_ino, p.stat().st_mtime_ns) for p in [*dest.iterdir(), self.aa / "nbt-aad"]}
        self.act("adopt", "NbtAad")
        self.assertEqual(originals, {p: (p.stat().st_ino, p.stat().st_mtime_ns) for p in originals})
        self.act("install", aa)  # ordinary upstream PluginApp has no USB updater marker
        self.act("disable", "NbtAad")
        self.act("remove", "NbtAad")
        self.assertEqual((self.aa / "nbt-aad.env").read_bytes(), b"user settings")
        self.act("rollback", "NbtAad")
        self.assertTrue((self.state / "disabled/NbtAad.manifest").exists())

    def test_every_commit_failure_rolls_back(self):
        for i in range(8):
            before = self.contents()
            self.act("install", self.pkg, fault=i, code=1)
            self.assertEqual(self.contents(), before)
            self.assertFalse((self.state / "pending").exists())

    def test_disable_enable_and_failed_update_leave_unchanged_files_in_place(self):
        self.act("install", self.pkg)
        files = [p for p in (self.plugins / "NpmDemo").iterdir() if p.suffix != ".manifest"]
        before = {p: (p.stat().st_ino, p.stat().st_mtime_ns) for p in files}
        self.act("disable", "NpmDemo")
        self.act("enable", "NpmDemo")
        self.assertEqual(before, {p: (p.stat().st_ino, p.stat().st_mtime_ns) for p in files})
        newer = self.package("NpmDemo", "2.0.0")
        xml = self.plugins / "NpmDemo/NpmDemo.xml"
        before_xml = xml.stat()
        self.act("install", newer, fault=7, code=1)
        self.assertEqual((xml.stat().st_ino, xml.stat().st_mtime_ns), (before_xml.st_ino, before_xml.st_mtime_ns))

    def test_owner_and_mode_survive_update_rollback_and_recovery(self):
        self.act("install", self.pkg)
        lib = self.plugins / "NpmDemo/libNpmDemo.so"
        if os.geteuid() == 0: os.chown(lib, 1234, 2345)
        lib.chmod(0o640)
        metadata = (lib.stat().st_uid, lib.stat().st_gid, lib.stat().st_mode & 0o777)
        newer = self.package("NpmDemo", "2.0.0")
        self.act("install", newer, fault=100, code=88)
        self.run_driver("recover")
        self.assertEqual(metadata, (lib.stat().st_uid, lib.stat().st_gid, lib.stat().st_mode & 0o777))
        self.act("install", newer)
        self.assertEqual(metadata[:2], (lib.stat().st_uid, lib.stat().st_gid))
        self.act("rollback", "NpmDemo")
        self.assertEqual(metadata, (lib.stat().st_uid, lib.stat().st_gid, lib.stat().st_mode & 0o777))

    def test_special_modes_and_hardlinks_are_rejected(self):
        self.act("install", self.pkg)
        lib = self.plugins / "NpmDemo/libNpmDemo.so"
        lib.chmod(0o4644)
        self.reject("disable", "NpmDemo", "PM003")
        lib.chmod(0o644)
        os.link(lib, self.root / "unexpected-link")
        self.reject("disable", "NpmDemo", "PM003")

    def test_storage_failures_before_commit_preserve_installation(self):
        for kind, path, nth in (("space", "/fs/sda0", 1), ("write", "/new-", 1),
                                ("write", "/old-", 1), ("fsync", "/new-", 1),
                                ("fsync", "/snapshot", 1), ("write", "/new-", 2)):
            with self.subTest(kind=kind, path=path, nth=nth):
                if not (self.state / "registry/NpmDemo").exists(): self.act("install", self.pkg)
                newer = self.root / "pkg-NpmDemo-2.0.0"
                if not newer.exists(): newer = self.package("NpmDemo", "2.0.0")
                before = self.contents()
                ticket = self.plan("install", newer)
                self.run_driver("apply", "install", newer, ticket, code=1,
                                fault_env={"NBTPM_FAIL": kind, "NBTPM_FAIL_PATH": path, "NBTPM_FAIL_NTH": str(nth)})
                self.assertEqual(before, self.contents())
                self.assertFalse((self.state / "pending").exists())

    def test_short_writes_are_completed(self):
        self.run_driver("apply", "install", self.pkg, self.plan("install", self.pkg),
                        fault_env={"NBTPM_FAIL": "short-write", "NBTPM_FAIL_PATH": "/new-"})
        self.plan("disable", "NpmDemo")  # validates every installed hash

    def test_partial_staging_write_and_usb_read_failure(self):
        newer = self.package("NpmDemo", "2.0.0", binary_padding=40000)
        for kind, path, nth, size in (("partial-write", "/new-0", "1", 1),
                                     ("source-read", "pkg-NpmDemo-2.0.0/libNpmDemo.so", "2", 16384)):
            with self.subTest(kind=kind):
                before = self.contents()
                previous = set((self.state / "transactions").glob("tx-*"))
                self.run_driver("apply", "install", newer, self.plan("install", newer), code=1,
                                fault_env={"NBTPM_FAIL": kind, "NBTPM_FAIL_PATH": path, "NBTPM_FAIL_NTH": nth})
                created = set((self.state / "transactions").glob("tx-*")) - previous
                self.assertEqual(len(created), 1)
                self.assertEqual((created.pop() / "new-0").stat().st_size, size)
                self.assertEqual(before, self.contents())
                self.assertFalse((self.state / "pending").exists())

    def test_mount_uncertainty_blocks_mutations_even_after_ram_gate_is_gone(self):
        marker = self.config.parent / "volume-uncertain"
        marker.write_text("prior mount failure\n")
        before = self.contents()
        result = subprocess.run([str(self.cli), "--root", str(self.root), "apply", "install", str(self.pkg),
                                 self.plan("install", self.pkg)], capture_output=True, text=True)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("volume state uncertain", result.stderr)
        self.assertEqual(before, self.contents())
        self.assertTrue(marker.exists())
        status = subprocess.run([str(self.inspector), "--root", str(self.root), "status"], capture_output=True, text=True)
        self.assertEqual(status.returncode, 0, status.stderr)
        self.assertIn("/var/opt/nbtpm/volume-uncertain: present", status.stdout)

    def use_system_var_alias(self):
        target = self.root / "fs/sda1"
        (self.root / "var").rename(target)
        (self.root / "var").symlink_to("/fs/sda1", target_is_directory=True)
        self.config = target / "opt/nbtpm/device.conf"
        return target / "opt/nbtpm"

    def test_system_var_alias_supports_profile_install_and_persistent_hmi_latch(self):
        base = self.use_system_var_alias()
        self.act("install", self.pkg)
        arm = base / "hmi-arm"
        arm.write_text(f"NBTPM-HMI-1 {self.firmware} 100\n")
        arm.chmod(0o600)
        checkpoint = base / "boot-attempt"
        checkpoint.write_text(f"NBTPM-BOOT-ATTEMPT-1 {self.firmware} 100\n");checkpoint.chmod(0o600)
        self.assertEqual(self.run_driver("guard", "reviewed", "100").stdout.strip(), "allowed")
        self.assertFalse(arm.exists())
        self.assertEqual((base / "hmi-attempt").read_text(), self.firmware + "\n")
        self.assertEqual(self.run_driver("approved").stdout.strip(), "no")
        self.assertEqual(self.run_driver("guard", "reviewed", "100").stdout.strip(), "denied")

    def test_system_var_alias_supports_mount_uncertainty_and_recovery(self):
        base = self.use_system_var_alias()
        marker = base / "volume-uncertain"
        marker.write_text("uncertain")
        result = subprocess.run([str(self.cli), "--root", str(self.root), "apply", "install", str(self.pkg), self.plan("install", self.pkg)], text=True, capture_output=True)
        self.assertEqual(result.returncode, 1)
        self.assertIn("volume state uncertain", result.stderr)
        status = subprocess.run([str(self.inspector), "--root", str(self.root), "status"], text=True, capture_output=True)
        self.assertEqual(status.returncode, 0, status.stderr)
        self.assertIn("volume-uncertain: present", status.stdout)
        marker.unlink()
        self.run_driver("apply", "install", self.pkg, self.plan("install", self.pkg), "100", code=88)
        self.run_driver("recover")
        self.assertFalse((self.state / "pending").exists())

    def test_commit_rename_failure_rolls_back(self):
        self.act("install", self.pkg)
        before = self.contents()
        newer = self.package("NpmDemo", "2.0.0")
        self.run_driver("apply", "install", newer, self.plan("install", newer), code=1,
                        fault_env={"NBTPM_FAIL": "rename", "NBTPM_FAIL_PATH": "/new-", "NBTPM_FAIL_NTH": "2"})
        self.assertEqual(before, self.contents())
        self.assertFalse((self.state / "pending").exists())

    def volume_probe_failure(self, kind, nth="1"):
        result = subprocess.run([str(self.cli), "--root", str(self.root), "apply", "install", str(self.pkg), self.plan("install", self.pkg)],
                                text=True, capture_output=True, env={**os.environ, "NBTPM_FAIL": kind, "NBTPM_FAIL_NTH": nth})
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("PM010", result.stderr)
        marker = self.config.parent / "volume-uncertain"
        if kind.startswith("readonly"):
            self.assertIn("READ-ONLY RESTORE FAILED", result.stderr)
            self.assertTrue(marker.exists())
            blocked = subprocess.run([str(self.cli), "--root", str(self.root), "recover", "invalid"], text=True, capture_output=True)
            self.assertEqual(blocked.returncode, 1)
            self.assertIn("volume state uncertain", blocked.stderr)
        else:
            self.assertFalse(marker.exists())  # RO was confirmed despite initial RW failure.
            self.assertFalse((self.plugins / "NpmDemo").exists())

    def test_writable_mode_query_failure_blocks_mutation(self):
        self.volume_probe_failure("writable-query")

    def test_still_readonly_volume_blocks_mutation(self):
        self.volume_probe_failure("writable-readonly")

    def test_readonly_mode_query_failure_keeps_uncertainty(self):
        self.volume_probe_failure("readonly-query")

    def test_still_writable_volume_keeps_uncertainty(self):
        self.volume_probe_failure("readonly-writable")

    def test_final_readonly_recheck_failure_keeps_uncertainty(self):
        self.volume_probe_failure("readonly-query", "2")

    def test_recovery_failures_and_interruption_are_retryable(self):
        self.act("install", self.pkg)
        before = self.contents()
        newer = self.package("NpmDemo", "2.0.0")
        for kind in ("write", "fsync", "rename", "crash"):
            with self.subTest(kind=kind):
                self.act("install", newer, fault=107, code=88)
                if kind == "crash": self.run_driver("recover", 0, code=89)
                else:
                    self.run_driver("recover", code=1,
                                    fault_env={"NBTPM_FAIL": kind, "NBTPM_FAIL_PATH": ".npm-restore"})
                self.assertTrue((self.state / "pending").exists())
                self.reject("disable", "NpmDemo", "PM011")
                self.run_driver("recover")
                self.assertEqual(before, self.contents())
                self.assertFalse((self.state / "pending").exists())

    def test_primary_and_recovery_errors_are_both_reported(self):
        self.act("install", self.pkg)
        before = self.contents()
        newer = self.package("NpmDemo", "2.0.0")
        result = self.run_driver("apply", "install", newer, self.plan("install", newer), 7, code=1,
                                 fault_env={"NBTPM_FAIL": "rename", "NBTPM_FAIL_PATH": ".npm-restore"})
        self.assertIn("Injected commit failure", result.stderr)
        self.assertIn("recovery failed", result.stderr)
        self.assertTrue((self.state / "pending").exists())
        self.run_driver("recover")
        self.assertEqual(before, self.contents())

    def test_missing_usb_source_after_plan_is_rejected(self):
        ticket = self.plan("install", self.pkg)
        self.pkg.rename(self.root / "removed-usb")
        before = self.contents()
        self.run_driver("apply", "install", self.pkg, ticket, code=1)
        self.assertEqual(before, self.contents())
        self.assertFalse((self.state / "pending").exists())

    def test_corrupt_or_legacy_journal_never_starts_recovery(self):
        self.act("install", self.pkg)
        self.act("disable", "NpmDemo", fault=107, code=88)
        tx = (self.state / "pending").read_text().strip()
        journal = self.state / "transactions" / tx / "snapshot"
        good = journal.read_text()
        before = self.contents()
        for bad in (good.replace("SNAPSHOT-2", "SNAPSHOT-1"), good[:50], good + "extra\n",
                    good.replace("0 1 420 ", "0 1 420 999999999999999999999999 ", 1)):
            journal.write_text(bad)
            self.run_driver("recover", code=1)
            self.assertEqual(before, self.contents())
            self.assertTrue((self.state / "pending").exists())
        journal.write_text(good)
        self.run_driver("recover")

    def test_mount_and_hmi_exception_boundaries(self):
        result = subprocess.run([str(self.boundaries)], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_process_interruption_each_commit_boundary(self):
        self.act("install", self.pkg)
        newer = self.package("NpmDemo", "2.0.0")
        for i in range(8):
            before = self.contents()
            self.act("install", newer, fault=100+i, code=88)
            self.reject("disable", "NpmDemo", "PM011")
            self.run_driver("recover")
            self.assertEqual(self.contents(), before)

    def test_corrupt_backup_preserves_pending(self):
        self.act("install", self.pkg)
        self.act("disable", "NpmDemo", fault=100, code=88)
        tx = (self.state / "pending").read_text().strip()
        (self.state / "transactions" / tx / "old-0").write_bytes(b"corrupt")
        before = self.contents()
        self.run_driver("recover", code=1)
        self.assertEqual(before, self.contents())
        self.assertTrue((self.state / "pending").exists())

    def test_stale_plan_rejected(self):
        ticket = self.plan("install", self.pkg)
        manifest = self.pkg / "package.npm"
        manifest.write_text(manifest.read_text().replace("1.0.0", "1.0.1"))
        result = self.run_driver("apply", "install", self.pkg, ticket, code=1)
        self.assertIn("PM009", result.stderr)
        self.assertFalse((self.state / "registry/NpmDemo").exists())

    def test_changed_firmware_blocks_enable_and_rollback(self):
        self.act("install", self.pkg)
        self.act("disable", "NpmDemo")
        firmware_file = self.volume / "opt/hmi/ID5/bin/HmiMain3D"
        firmware_file.write_bytes(b"new firmware")
        hashes = [digest((self.volume / p).read_bytes()) for p in
                  ("opt/hmi/ID5/bin/HmiMain3D", "opt/hmi/ID5/lib/libAppFramework.A.so", "opt/hmi/ID5/lib/libCoreFramework.A.so")]
        new_profile = digest(("\n".join(hashes) + "\n").encode())
        self.config.write_text(f"NBTPM-DEVICE-1 {new_profile} allow-local-packages\n")
        self.reject("enable", "NpmDemo", "PM002")
        self.reject("rollback", "NpmDemo", "PM002")

    def test_ui_duplicate_usb_packages_rejected(self):
        import shutil
        for stick in ("umass1", "umass2"):
            directory = self.root / "mnt" / stick / "nbt-packages" / "demo"
            shutil.copytree(self.pkg, directory)
        result = subprocess.run([str(self.cli), "--root", str(self.root), "ui", "scan"], capture_output=True, text=True)
        self.assertEqual(result.returncode, 1)
        self.assertIn("PM016", result.stderr)

    def test_changed_package_architecture_is_rejected(self):
        file = self.pkg / "libNpmDemo.so"
        old = file.read_bytes()
        new = bytearray(old)
        new[18] = 62  # x86-64 rather than ARM, even with a matching manifest hash
        file.write_bytes(new)
        manifest = self.pkg / "package.npm"
        manifest.write_text(manifest.read_text().replace(digest(old), digest(new)))
        self.reject("install", self.pkg, "PM002")

    def test_modified_managed_files_are_not_overwritten(self):
        self.act("install", self.pkg)
        path = self.plugins / "NpmDemo/NpmDemo.xml"
        path.write_bytes(b"manual edit")
        for op in ("disable", "enable", "remove", "rollback"):
            self.reject(op, "NpmDemo", "PM004")
        self.assertEqual(path.read_bytes(), b"manual edit")

    def test_same_package_and_downgrades_keep_backup(self):
        self.act("install", self.pkg)
        before = self.contents()
        self.reject("install", self.pkg, "PM015")
        old = self.package("NpmDemo", "0.9.0")
        self.reject("install", old, "PM014")
        self.assertEqual(before, self.contents())

    def test_factory_and_manager_are_protected(self):
        self.reject("remove", "SecurityMenu", "PM001")
        self.reject("remove", "NpmManager", "PM008")
        with self.assertRaises(ValueError): pack.names("NpmManager")

    def test_no_takeover_of_unmanaged_namespace(self):
        folder = self.plugins / "NpmDemo"
        folder.mkdir()
        (folder / "foreign-file").write_text("mine")
        self.reject("install", self.pkg, "PM001")

    def test_policy_firmware_and_dependencies(self):
        self.config.write_text(f"NBTPM-DEVICE-1 {self.firmware} deny-local-packages\n")
        self.reject("install", self.pkg, "PM007")
        self.config.write_text(f"NBTPM-DEVICE-1 {'a'*64} allow-local-packages\n")
        self.reject("install", self.pkg, "PM002")
        self.config.write_text(f"NBTPM-DEVICE-1 {self.firmware} allow-local-packages\n")
        manifest = self.pkg / "package.npm"
        manifest.write_text(manifest.read_text().replace("requires 0", "requires 1"))
        self.reject("install", self.pkg, "PM006")

    def test_corruption_extra_files_and_paths(self):
        file = self.pkg / "libNpmDemo.so"
        original = file.read_bytes()
        file.write_bytes(b"bad")
        self.reject("install", self.pkg, "PM004")
        file.write_bytes(original)
        extra = self.pkg / "install.sh"
        extra.write_text("echo forbidden")
        self.reject("install", self.pkg, "PM005")
        extra.unlink()
        manifest = self.pkg / "package.npm"
        manifest.write_text(manifest.read_text().replace("libNpmDemo.so", "../libNpmDemo.so"))
        self.reject("install", self.pkg, "PM003")

    def test_source_and_destination_symlinks(self):
        file = self.pkg / "libNpmDemo.so"
        other = self.root / "other"
        file.rename(other)
        file.symlink_to(other)
        self.reject("install", self.pkg, "PM003")
        file.unlink()
        other.rename(file)
        (self.plugins / "NpmDemo").symlink_to(self.root)
        self.reject("install", self.pkg, "PM003")

    def test_runtime_requires_restart_and_expires_confirmation(self):
        def cli(*args, code=0):
            result = subprocess.run([str(self.cli), "--root", str(self.root), *map(str,args)], capture_output=True, text=True)
            self.assertEqual(result.returncode, code, result.stdout + result.stderr)
            return result
        ticket = self.plan("install", self.pkg)
        cli("apply", "install", self.pkg, ticket)
        self.assertIn("PM013", cli("plan", "disable", "NpmDemo", code=1).stderr)
        (self.root / "dev/shmem/nbtpm.ticket").write_text(f"1 disable NpmDemo {ticket}\n")
        self.assertIn("PM009", cli("ui", "confirm", code=1).stderr)

    def test_limitations_catalog_covers_engine_errors(self):
        catalog = json.loads((ROOT / "docs/LIMITATIONS.json").read_text())
        codes = {entry["id"] for entry in catalog}
        used = set()
        for path in (ROOT / "src").glob("*"):
            used.update(re.findall(r'"(PM\d{3})"', path.read_text()))
        self.assertTrue(used <= codes, used - codes)
        for entry in catalog:
            self.assertTrue(entry["exit_criteria"])
            self.assertTrue(entry["enforcement"])
            self.assertTrue(entry["validation"])

    def arm(self, issued=1000):
        arm = self.config.parent / "hmi-arm"
        arm.write_text(f"NBTPM-HMI-1 {self.firmware} {issued}\n")
        arm.chmod(0o600)
        checkpoint = self.config.parent / "boot-attempt"
        checkpoint.write_text(f"NBTPM-BOOT-ATTEMPT-1 {self.firmware} {issued}\n");checkpoint.chmod(0o600)
        return arm

    def test_hmi_unreviewed_profile_cannot_start(self):
        arm = self.arm()
        self.assertEqual(self.run_driver("approved").stdout.strip(), "no")
        self.assertEqual(self.run_driver("guard", "unreviewed", 1001).stdout.strip(), "denied")
        self.assertTrue(arm.exists())
        self.assertFalse((self.config.parent / "hmi-attempt").exists())

    def test_hmi_arm_is_consumed_and_attempt_persists(self):
        arm = self.arm()
        self.assertEqual(self.run_driver("guard", "reviewed", 1001).stdout.strip(), "allowed")
        self.assertFalse(arm.exists())
        self.assertTrue((self.config.parent / "hmi-attempt").exists())
        self.arm(1002)
        self.assertEqual(self.run_driver("guard", "reviewed", 1003).stdout.strip(), "denied")

    def test_hmi_expiry_future_clock_and_kill_flag(self):
        self.arm()
        for now in (999, 1061):
            self.assertEqual(self.run_driver("guard", "reviewed", now).stdout.strip(), "denied")
        (self.config.parent / "hmi-disabled").write_text("disabled\n")
        self.assertEqual(self.run_driver("guard", "reviewed", 1001).stdout.strip(), "denied")
        self.assertFalse((self.config.parent / "hmi-attempt").exists())

    def test_hmi_arm_permissions_and_fingerprint(self):
        arm = self.arm()
        arm.chmod(0o644)
        self.assertEqual(self.run_driver("guard", "reviewed", 1001).stdout.strip(), "denied")
        arm.chmod(0o600)
        arm.write_text(f"NBTPM-HMI-1 {'a'*64} 1000\n")
        self.assertEqual(self.run_driver("guard", "reviewed", 1001).stdout.strip(), "denied")

    def test_hmi_arm_requires_matching_private_boot_checkpoint(self):
        self.arm()
        checkpoint = self.config.parent / "boot-attempt"
        checkpoint.unlink()
        self.assertEqual(self.run_driver("guard", "reviewed", 1001).stdout.strip(), "denied")
        for content in (f"NBTPM-BOOT-ATTEMPT-1 {self.firmware} 999\n", f"NBTPM-BOOT-ATTEMPT-1 {'a'*64} 1000\n", "corrupt checkpoint\n"):
            checkpoint.write_text(content);checkpoint.chmod(0o600)
            self.assertEqual(self.run_driver("guard", "reviewed", 1001).stdout.strip(), "denied")
        self.arm();checkpoint.chmod(0o644)
        self.assertEqual(self.run_driver("guard", "reviewed", 1001).stdout.strip(), "denied")
        self.assertFalse((self.config.parent / "hmi-attempt").exists())

    def test_hmi_rejects_hardlinked_arm_and_invalid_epoch(self):
        arm = self.arm()
        alias = self.config.parent / "extra-arm-link"
        os.link(arm, alias)
        self.assertEqual(self.run_driver("guard", "reviewed", 1001).stdout.strip(), "denied")
        alias.unlink()
        for issued in (-1, 0, 2147483648):
            arm.write_text(f"NBTPM-HMI-1 {self.firmware} {issued}\n")
            self.assertEqual(self.run_driver("guard", "reviewed", 1001).stdout.strip(), "denied")

    def test_inspector_has_no_mutating_commands_or_file_changes(self):
        def tree(): return {str(p.relative_to(self.root)): p.read_bytes() for p in self.root.rglob("*") if p.is_file()}
        before = tree()
        for command in ("status", "inventory", "fingerprint", "install", "apply", "recover", "ui", "disable"):
            result = subprocess.run([str(self.inspector), "--root", str(self.root), command], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0 if command in ("status", "inventory", "fingerprint") else 1, result.stderr)
        self.assertEqual(before, tree())

    def test_rescue_check_is_readonly_and_target_is_fixed(self):
        spec = importlib.util.spec_from_file_location("npm_rescue", ROOT / "tools/rescue_manager.py")
        rescue = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(rescue)
        check = rescue.command("127.0.0.1", 6969)[-1]
        for word in ("mount -o", "mv ", "mkdir", "hmi-disabled", "kill "):
            self.assertNotIn(word, check)
        disable = rescue.command("127.0.0.1", 6969, disable=True)[-1]
        self.assertIn("NpmManager/NpmManager.manifest", disable)
        self.assertNotIn("NbtAad", disable)
        self.assertNotIn("appreset", disable)
        with self.assertRaises(ValueError): rescue.command("127.0.0.1;reboot", 22)

if __name__ == "__main__": unittest.main(verbosity=2)
