"""Run the actual read-only diagnostic process against temporary filesystem trees."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT=Path(__file__).resolve().parents[1]


class RecoveryProbeTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build=tempfile.TemporaryDirectory(prefix="npm-probe-build-");cls.addClassCleanup(cls.build.cleanup)
        cls.binary=Path(cls.build.name)/"probe"
        subprocess.run(["g++","-std=gnu++98","-Wall","-Wextra","-Wno-deprecated-declarations","-DNBTPM_HOST",
                        str(ROOT/"src/recovery_probe.cpp"),"-o",str(cls.binary)],check=True)

    def setUp(self):
        self.temp=tempfile.TemporaryDirectory(prefix="npm-probe-");self.addCleanup(self.temp.cleanup)
        self.root=Path(self.temp.name);self.base=self.root/"fs/sda1/opt/nbtpm";self.base.mkdir(parents=True,mode=0o700)
        (self.root/"fs/sda0/opt/nbtpm").mkdir(parents=True)
        (self.root/"var").symlink_to("/fs/sda1",target_is_directory=True)
        (self.base/"device.conf").write_text("private profile\n");(self.base/"device.conf").chmod(0o600)

    def snapshot(self):
        return {str(p.relative_to(self.root)):(os.readlink(p) if p.is_symlink() else p.read_bytes() if p.is_file() else None,p.lstat().st_mode,p.lstat().st_mtime_ns)
                for p in self.root.rglob("*")}

    def invoke(self,action="probe"):
        before=self.snapshot()
        result=subprocess.run([str(self.binary),"--root",str(self.root),action],text=True,capture_output=True)
        self.assertEqual(before,self.snapshot())
        return result

    def test_complete_frame_and_actual_writable_flags_without_changes(self):
        result=self.invoke();self.assertEqual(result.returncode,0,result.stderr)
        lines=result.stdout.splitlines();self.assertEqual(lines[0],"NBTPM-RECOVERY-PROBE-1");self.assertEqual(lines[-1],"END-NBTPM-RECOVERY-PROBE")
        fields=dict(line.split("=",1) for line in lines[1:-1])
        self.assertEqual(fields["node"],"host-fixture");self.assertEqual(fields["application_volume"],"rw")
        self.assertEqual(fields["device.conf"],"present");self.assertEqual(fields["persistent_writes"],"0")
        self.assertEqual(fields["recovery_verified"],"0");self.assertEqual(fields["hmi_started"],"0")

    def test_mutating_guard_commands_are_unavailable(self):
        for action in ("arm","gate","disable","install","readonly","probe;reboot"):
            result=self.invoke(action);self.assertEqual(result.returncode,1);self.assertFalse(result.stdout)

    def test_invalid_marker_metadata_is_visible_without_reading_contents(self):
        (self.base/"hmi-arm").write_text("NEVER-EXPORT-CONTENTS");(self.base/"hmi-arm").chmod(0o644)
        result=self.invoke();self.assertEqual(result.returncode,0,result.stderr)
        self.assertIn("hmi-arm=unsafe",result.stdout);self.assertNotIn("NEVER-EXPORT",result.stdout)

    def test_symlink_and_untrusted_var_alias_fail_without_success_frame(self):
        (self.base/"hmi-arm").symlink_to(self.base/"device.conf")
        result=self.invoke();self.assertEqual(result.returncode,1);self.assertFalse(result.stdout)
        (self.root/"var").unlink();(self.root/"var").symlink_to("/fs/sda0",target_is_directory=True)
        result=self.invoke();self.assertEqual(result.returncode,1);self.assertFalse(result.stdout)


if __name__=="__main__":unittest.main()
