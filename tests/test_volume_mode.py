"""Production mount-flag validation with injected queries and real temporary-volume statvfs."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
DRIVER = r'''
#define NBTPM_HOST
#include "volume.hpp"
struct Query {
    bool ok; unsigned long flags;
    bool operator()(const std::string&, unsigned long& out)const { out=flags;return ok; }
};
int main(int argc,char**argv) {
    try {
        npm::need(argc>=4,"TEST","root mode readOnly [ok flags]");
        std::string mode(argv[2]);bool readOnly=atoi(argv[3])!=0;
        if(mode=="actual")npm::requireVolumeMode(argv[1],readOnly);
        else if(mode=="fixture")npm::confirmApplicationVolume(argv[1],readOnly);
        else {npm::need(argc==6,"TEST","query args");Query q={atoi(argv[4])!=0,(unsigned long)(atoi(argv[5])?ST_RDONLY:0)};npm::requireVolumeMode(argv[1],readOnly,q);}
        return 0;
    }catch(const std::exception&e){fprintf(stderr,"%s",e.what());return 1;}
}
'''


class VolumeModeTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.storage = tempfile.TemporaryDirectory(prefix="npm-volume-")
        cls.addClassCleanup(cls.storage.cleanup)
        cls.root = Path(cls.storage.name)
        source = cls.root / "driver.cpp"
        source.write_text(DRIVER)
        cls.binary = cls.root / "driver"
        subprocess.run(["g++", "-std=gnu++98", "-Wall", "-Wextra", "-Wno-deprecated-declarations",
                        "-I", str(ROOT / "src"), str(source), "-lcrypto", "-o", str(cls.binary)], check=True)

    def invoke(self, mode, wanted, ok=1, flags=0, fault=None):
        env = dict(os.environ)
        if fault: env["NBTPM_FAIL"] = fault
        return subprocess.run([str(self.binary), str(self.root), mode, str(wanted), str(ok), str(flags)],
                              text=True, capture_output=True, env=env)

    def test_all_query_and_requested_modes(self):
        for wanted in (0, 1):
            for ok in (0, 1):
                for flags in (0, 1):
                    result = self.invoke("fake", wanted, ok, flags)
                    self.assertEqual(result.returncode == 0, bool(ok and wanted == flags), result.stderr)

    def test_actual_temporary_filesystem_is_writable_not_readonly(self):
        self.assertEqual(self.invoke("actual", 0).returncode, 0)
        result = self.invoke("actual", 1)
        self.assertEqual(result.returncode, 1)
        self.assertIn("not read-only", result.stderr)

    def test_fixture_faults_are_not_accepted_as_confirmation(self):
        for mode, faults in ((0, ("writable-query", "writable-readonly")), (1, ("readonly-query", "readonly-writable"))):
            self.assertEqual(self.invoke("fixture", mode).returncode, 0)
            for fault in faults:
                result = self.invoke("fixture", mode, fault=fault)
                self.assertEqual(result.returncode, 1, result.stderr)
                self.assertIn("PM010", result.stderr)


if __name__ == "__main__":
    unittest.main()
