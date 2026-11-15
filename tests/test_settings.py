"""Compile and exercise the actual native settings resolver in temporary POSIX trees."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
DRIVER = r'''
#include "fs.hpp"
#include <stdlib.h>
// Test-only readlink result injection; production settings code has no override.
ssize_t fixtureReadlink(const char* name,char* target,size_t size) {
    const char* hex=getenv("NBTPM_TEST_LINK_HEX");
    if(!hex)return ::readlink(name,target,size);
    if(!strcmp(hex,"error")){errno=EIO;return -1;}
    size_t bytes=strlen(hex)/2;
    for(size_t i=0;i<bytes && i<size;++i){unsigned value=0;sscanf(hex+2*i,"%2x",&value);target[i]=(char)value;}
    return bytes>size?size:bytes;
}
#define readlink fixtureReadlink
#include "settings.hpp"
#undef readlink
#include <iostream>
int main(int argc,char** argv) {
    try {
        npm::need(argc==3,"TEST","root action"); npm::SettingsRoot settings(argv[1]);
        std::string action(argv[2]);
        if(action=="pin") { std::cout << settings.base() << std::endl; std::string line; std::getline(std::cin,line); }
        if(action=="write") npm::writeNew(settings.file("hmi-arm"),"test arm\n");
        else if(action=="strict") npm::path(std::string(argv[1])+"/var/opt/nbtpm/device.conf");
        else std::cout << npm::read(settings.file("device.conf"));
        return 0;
    }catch(const std::exception& e){std::cerr << e.what();return 1;}
}
'''


class SettingsTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = tempfile.TemporaryDirectory(prefix="npm-settings-build-")
        cls.addClassCleanup(cls.build.cleanup)
        source = Path(cls.build.name) / "driver.cpp"
        source.write_text(DRIVER)
        cls.binary = Path(cls.build.name) / "driver"
        subprocess.run([os.environ.get("CXX", "g++"), "-std=gnu++98", "-Wall", "-Wextra", "-Wno-deprecated-declarations",
                        "-I", str(ROOT / "src"), str(source), "-lcrypto", "-o", str(cls.binary)], check=True)

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="npm-settings-")
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.base = self.root / "fs/sda1/opt/nbtpm"
        self.base.mkdir(parents=True, mode=0o700)
        (self.base / "device.conf").write_text("profile marker\n")
        (self.root / "var").symlink_to("/fs/sda1", target_is_directory=True)

    def invoke(self, action="read", success=True, link_result=None):
        env=os.environ.copy();env.pop("NBTPM_TEST_LINK_HEX",None)
        if link_result is not None:env["NBTPM_TEST_LINK_HEX"]=link_result.hex() if isinstance(link_result,bytes) else link_result
        result = subprocess.run([str(self.binary), str(self.root), action], text=True, capture_output=True,env=env)
        self.assertEqual(result.returncode, 0 if success else 1, result.stdout + result.stderr)
        return result

    def test_expected_alias_reads_and_writes_only_under_physical_root(self):
        self.assertEqual(self.invoke().stdout, "profile marker\n")
        self.invoke("write")
        self.assertEqual((self.base / "hmi-arm").read_text(), "test arm\n")
        # The alias points outside the fixture if followed literally. The code must rewrite it.
        self.assertEqual(os.readlink(self.root / "var"), "/fs/sda1")

    def test_real_var_directory_is_still_supported(self):
        (self.root / "var").unlink()
        self.base.rename(self.root / "fs/sda1/old-state")
        self.base = self.root / "var/opt/nbtpm"
        self.base.mkdir(parents=True, mode=0o700)
        (self.base / "device.conf").write_text("real var\n")
        self.assertEqual(self.invoke().stdout, "real var\n")

    def test_observed_qnx_link_result_with_counted_nul_uses_only_the_same_physical_root(self):
        # nbt-session-20261115-132250: return=9, bytes=2f66732f7364613100.
        raw=bytes.fromhex("2f66732f7364613100")
        self.assertEqual(self.invoke(link_result=raw).stdout,"profile marker\n")
        self.invoke("write",link_result=raw)
        self.assertEqual((self.base/"hmi-arm").read_text(),"test arm\n")

    def test_counted_nul_does_not_allow_other_targets_or_trailing_bytes(self):
        for raw in (b"/fs/sda0\0",b"/fs/sda1X",b"/fs/sda1/",b"/fs/sda\0",b"/fs/sda1\0\0",
                    b"/fs/sda1\0/elsewhere",b"/fs/sda1"+b"X"*80,b"/fs/sda1\0"+b"X"*80):
            with self.subTest(raw=raw):
                error=self.invoke("write",False,link_result=raw).stderr
                self.assertIn("Unexpected /var alias",error)
                self.assertIn("bytes_hex="+raw[:64].hex(),error)
                self.assertFalse((self.base/"hmi-arm").exists())

    def test_readlink_error_remains_a_denial_with_errno(self):
        result=self.invoke("write",False,link_result="error")
        self.assertIn("readlink_result=-1 errno=",result.stderr)
        self.assertFalse((self.base/"hmi-arm").exists())

    def test_general_path_guard_never_gains_symlink_exceptions(self):
        self.assertIn("Symlink rejected", self.invoke("strict", False).stderr)

    def test_unapproved_relative_and_long_targets_are_rejected(self):
        for target in ("/fs/sda0", "fs/sda1", "../fs/sda1", "/fs/sda1/", "/fs/sda1/../sda1", "/" + "x" * 120):
            (self.root / "var").unlink()
            (self.root / "var").symlink_to(target, target_is_directory=True)
            self.assertIn("Unexpected /var alias", self.invoke(success=False).stderr)
            error=self.invoke(success=False).stderr
            self.assertIn("readlink_result=",error);self.assertIn("errno=",error);self.assertIn("bytes_hex=",error)
        self.assertFalse((self.base / "hmi-arm").exists())

    def test_nested_file_directory_and_volume_links_are_rejected(self):
        profile = self.base / "device.conf"
        outside = self.root / "outside"
        outside.write_text("keep")
        profile.unlink();profile.symlink_to(outside)
        self.invoke(success=False)
        profile.unlink();profile.write_text("profile")
        self.base.rename(self.base.parent / "old")
        self.base.symlink_to(self.base.parent / "old", target_is_directory=True)
        self.invoke(success=False)
        self.base.unlink()
        volume = self.root / "fs/sda1"
        volume.rename(self.root / "fs/other")
        volume.symlink_to(self.root / "fs/other", target_is_directory=True)
        self.invoke(success=False)
        self.assertEqual(outside.read_text(), "keep")

    def test_untrusted_settings_permissions_are_rejected(self):
        for mode in (0o777, 0o770):
            self.base.chmod(mode)
            self.assertIn("Untrusted manager settings", self.invoke(success=False).stderr)

    def test_alias_replacement_during_operation_is_rejected(self):
        process = subprocess.Popen([str(self.binary), str(self.root), "pin"], stdin=subprocess.PIPE,
                                   stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        try:
            self.assertEqual(process.stdout.readline().strip(), str(self.base))
            (self.root / "var").rename(self.root / "old-var")
            (self.root / "var").symlink_to("/fs/sda1", target_is_directory=True)
            output, error = process.communicate("continue\n", timeout=10)
            self.assertEqual(process.returncode, 1, output + error)
            self.assertIn("Settings root changed", error)
        finally:
            if process.poll() is None: process.kill()
            process.communicate()

    def test_volume_replacement_during_operation_is_rejected(self):
        process = subprocess.Popen([str(self.binary), str(self.root), "pin"], stdin=subprocess.PIPE,
                                   stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        try:
            self.assertEqual(process.stdout.readline().strip(), str(self.base))
            (self.root / "fs/sda1").rename(self.root / "fs/old-sda1")
            self.base.mkdir(parents=True, mode=0o700)
            (self.base / "device.conf").write_text("replacement")
            output, error = process.communicate("continue\n", timeout=10)
            self.assertEqual(process.returncode, 1, output + error)
            self.assertIn("changed during this operation", error)
        finally:
            if process.poll() is None: process.kill()
            process.communicate()

    def test_private_state_directory_replacement_is_rejected(self):
        process = subprocess.Popen([str(self.binary), str(self.root), "pin"], stdin=subprocess.PIPE,
                                   stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        try:
            self.assertEqual(process.stdout.readline().strip(), str(self.base))
            self.base.rename(self.base.parent / "old-state")
            self.base.mkdir(mode=0o700)
            (self.base / "device.conf").write_text("replacement")
            output, error = process.communicate("continue\n", timeout=10)
            self.assertEqual(process.returncode, 1, output + error)
            self.assertIn("settings directory changed", error)
        finally:
            if process.poll() is None: process.kill()
            process.communicate()


if __name__ == "__main__":
    unittest.main()
