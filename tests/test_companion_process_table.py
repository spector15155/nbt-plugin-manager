"""QNX pidin emits a header even when no matching daemon exists."""
from pathlib import Path
import subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
DRIVER=r'''
#include "companion/process_table.hpp"
#include <assert.h>
bool refused(const std::string& input){try{npmcompanion::parseProcesses(input,"nbt-aad");return false;}catch(const npm::Error&){return true;}}
int main(){
 assert(npmcompanion::parseProcesses("     pid name\n", "nbt-aad").empty());
 assert(npmcompanion::parseProcesses("\n pid name\n 262200 opt/hmi/bin/zipped/HmiMain3D \n", "HmiMain3D")[0]==262200);
 assert(npmcompanion::parseProcesses("pid name\n 123 /opt/aa/nbt-aad\n", "nbt-aad")[0]==123);
 assert(refused("pid name\npid name\n"));assert(refused("pid uid\n"));assert(refused("pid name\n123 Other\n"));
 assert(refused("pid name\n123 nbt-aad extra\n"));assert(refused("pid name\n9999999999 nbt-aad\n"));assert(refused("pid name\n0 nbt-aad\n"));
}
'''
class ProcessTableTests(unittest.TestCase):
 def test_exact_header_and_process_identity(self):
  with tempfile.TemporaryDirectory() as temp:
   src=Path(temp)/'test.cpp';src.write_text(DRIVER);binary=Path(temp)/'test'
   subprocess.run(['g++','-std=c++98','-Wall','-Wextra','-Werror','-Wno-deprecated-declarations','-I',str(ROOT),str(src),'-lcrypto','-o',str(binary)],check=True)
   subprocess.run([str(binary)],check=True)
if __name__=='__main__':unittest.main()
