"""The media process is refused; every other opener continues to the next server."""
from pathlib import Path
import os, shutil, subprocess, tempfile, unittest
ROOT = Path(__file__).resolve().parents[1]
DRIVER = r'''
#include "companion/spp_gate.hpp"
#include <assert.h>
#include <iostream>
int main() {
  assert(npm_companion::sppProgramBase("/opt/sys/bin/NBTMediaMainApp") == "NBTMediaMainApp");
  assert(npm_companion::sppProgramBase("NBTMediaMainApp") == "NBTMediaMainApp");
  assert(npm_companion::sppGateAnswer("NBTMediaMainApp") == EACCES);
  assert(npm_companion::sppGateAnswer("nbt-aad") == ENOENT);
  assert(npm_companion::sppGateAnswer("") == ENOENT);
  assert(npm_companion::sppGateAnswer("HmiMain3D") == ENOENT);
  std::cout << "SPP gate answers passed" << std::endl;
  return 0;
}
'''
class SppGateAnswerTests(unittest.TestCase):
 def test_media_is_refused_and_other_programs_continue(self):
  folder = tempfile.TemporaryDirectory(); self.addCleanup(folder.cleanup)
  source = Path(folder.name) / "test.cpp"
  binary = Path(folder.name) / "test"
  source.write_text(DRIVER)
  compiler = shutil.which("g++")
  if compiler:
   subprocess.run([compiler, "-std=c++98", "-Wall", "-Wextra", "-Werror", "-I", str(ROOT), str(source), "-o", str(binary)], check=True)
   result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=10)
   self.assertEqual(result.returncode, 0, result.stderr)
   self.assertIn("SPP gate answers passed", result.stdout)
   return
  qnx_host = Path(os.environ.get("QNX_HOST", "C:/QNX650/host/win32/x86"))
  if not (qnx_host / "usr/bin/qcc.exe").is_file():
   qnx_host = Path("C:/QNX650/host/win32/x86")
  qcc = qnx_host / "usr/bin/qcc.exe"
  subprocess.run([str(qcc), "-Vgcc_ntoarmv7le_cpp", "-Wall", "-Werror", "-c", "-I", str(ROOT), str(source), "-o", str(binary) + ".o"], check=True, env=dict(os.environ, QNX_HOST=str(qnx_host), QNX_TARGET=os.environ.get("QNX_TARGET", "C:/QNX650/target/qnx6")))
if __name__ == "__main__":
 unittest.main()
