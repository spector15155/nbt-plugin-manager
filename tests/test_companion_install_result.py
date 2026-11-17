"""Require the Bluetooth parent to accept the same correlated result as the ENET controller."""
from pathlib import Path
import re,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
DIGEST=re.search(r'storeKitDigest="([0-9a-f]{64})"',(ROOT/'src/store_install_pins.hpp').read_text()).group(1)
FRAME=(ROOT/'tests/fixtures/store-install-complete.txt').read_text().replace('@KIT_DIGEST@',DIGEST)
DRIVER=r'''
#include "companion/install_result.hpp"
#include <iostream>
int main(int argc,char** argv){if(argc!=2)return 2;try{npmcompanion::InstallResult result=npmcompanion::parseInstallResult(npm::read(argv[1],16384));std::cout<<result.status;return 0;}catch(const std::exception& e){std::cerr<<e.what();return 1;}}
'''
def already_installed():
 values={'status':'already_installed','stage':'registered_preflight','kit_digest':DIGEST,'persistent_writes_requested':'1','startup_approved':'0',
         'registered_client':'4294967295','registration_sequence':'1313885489','load_result':'255','unload_result':'255'}
 result=[]
 for line in FRAME.splitlines():
  if line.startswith('target='):continue
  if '=' not in line:result.append(line);continue
  key=line.split('=',1)[0];value=values.get(key,'-999' if key.endswith('_send_rc') else '0');result.append(key+'='+value)
 return '\n'.join(result)+'\n'
class CompanionInstallResultTests(unittest.TestCase):
 @classmethod
 def setUpClass(cls):
  cls.temp=tempfile.TemporaryDirectory();cls.addClassCleanup(cls.temp.cleanup);folder=Path(cls.temp.name);source=folder/'driver.cpp';source.write_text(DRIVER);cls.binary=folder/'driver'
  subprocess.run(['g++','-std=c++98','-Wall','-Wextra','-Werror','-Wno-deprecated-declarations','-I',str(ROOT),str(source),'-lcrypto','-o',str(cls.binary)],check=True)
 def frame(self,text,accept):
  path=Path(self.temp.name)/'frame';path.write_text(text,newline='\n');result=subprocess.run([str(self.binary),str(path)],capture_output=True,text=True,timeout=5)
  self.assertEqual(result.returncode,0 if accept else 1,result.stderr);return result.stdout
 def test_success_requires_all_endpoint_stream_and_transaction_checks(self):
  self.assertEqual(self.frame(FRAME,True),'complete')
  changes=[('load_send_rc=0','load_send_rc=-1'),('unload_send_rc=0','unload_send_rc=1'),('unload_seen=1','unload_seen=0'),('unload_source=8219','unload_source=1'),('load_destination=8285','load_destination=1'),('unregister_send_rc=0','unregister_send_rc=-1'),('comm=1','comm=0'),('registration_sequence=1313885489','registration_sequence=1'),('last_capacity=128','last_capacity=34'),('last_cursor=0','last_cursor=1'),('journal_written=1','journal_written=0'),('files_installed=1','files_installed=0'),('kit_digest='+DIGEST,'kit_digest='+'0'*64),('targets=1','targets=2')]
  for old,new in changes:
   with self.subTest(field=old):self.frame(FRAME.replace(old,new),False)
 def test_only_fresh_install_can_accept_missing_old_registration(self):
  missing=FRAME.replace('unload_operation=13','unload_operation=9').replace('unload_result=0','unload_result=4')
  self.frame(missing,False);self.frame(missing.replace('fresh_install=0','fresh_install=1'),True)
 def test_already_installed_must_be_an_inactive_zero_action_reply(self):
  base=already_installed();self.assertEqual(self.frame(base,True),'already_installed')
  for old,new in [('load_requests=0','load_requests=1'),('files_installed=0','files_installed=1'),('load_send_rc=-999','load_send_rc=0'),('stage=registered_preflight','stage=load_reply')]:
   with self.subTest(field=old):self.frame(base.replace(old,new),False)
 def test_duplicate_extra_reordered_truncated_or_overflow_fields_are_refused(self):
  for text in [FRAME.replace('stage=load_reply\n','stage=load_reply\nstage=load_reply\n'),FRAME.replace('startup_approved=0','startup_approved=0\nextra=1'),FRAME.replace('attached=1\nsubscriptions=1','subscriptions=1\nattached=1'),FRAME[:-1],FRAME.replace('last_size=35','last_size=9999999999'),FRAME.replace('load_send_rc=0','load_send_rc=9999999999')]:self.frame(text,False)
if __name__=='__main__':unittest.main()
