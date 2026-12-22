"""Explicit start on a later HMI identity; no remount, installation or silent guard reset."""
from pathlib import Path
import hashlib,subprocess,tempfile,unittest,zipfile
ROOT=Path(__file__).resolve().parents[1]
DRIVER=r'''
#include <unistd.h>
inline void fixtureSync(){}
#define sync fixtureSync
#include "store_session_start.hpp"
#include <iostream>
std::string mode;
uint64_t inactive(unsigned,uint64_t start,uint64_t,uint64_t){npm::need(mode!="mapped","PM035","Mapped");return mode=="same-hmi"?999000000000ULL:mode=="changed" && start?start+1:2000000000000ULL;}
uint64_t running(unsigned,uint64_t,uint64_t,uint64_t){npm::need(mode!="restart-missing","PM035","Not running");return 999000000000ULL;}
uint64_t unmapped(unsigned,uint64_t start,uint64_t,uint64_t){npm::need(mode!="restart-stuck","PM035","Still mapped");return mode=="restart-changed"?start+1:start;}
int main(int argc,char** argv){if(argc!=3)return 2;mode=argv[2];umask(0077);try{
 bool restart=mode.find("restart")==0;
 npm::StoreSessionStart trial(npm::Layout(argv[1]),std::string(32,'a'),123,restart?unmapped:inactive,restart?running:0);trial.begin();
 if(mode=="stop-before-unload")return 0;
 trial.beforeUnload();trial.afterUnload();trial.handoff();std::cout<<"ACKNOWLEDGED";return 0;
 }catch(const std::exception& error){std::cerr<<error.what();return 1;}}
'''
@unittest.skipUnless((ROOT/'build/ui-preview/manager.zip').is_file(),'Pinned current kit required')
class StoreSessionStartTests(unittest.TestCase):
 @classmethod
 def setUpClass(cls):
  cls.build=tempfile.TemporaryDirectory();cls.addClassCleanup(cls.build.cleanup);folder=Path(cls.build.name);source=folder/'test.cpp';source.write_text(DRIVER);cls.binary=folder/'test'
  subprocess.run(['g++','-std=c++98','-DNBTPM_HOST','-Wall','-Wextra','-Werror','-Wno-deprecated-declarations','-I',str(ROOT/'src'),str(source),'-lcrypto','-o',str(cls.binary)],check=True)
  with zipfile.ZipFile(ROOT/'build/ui-preview/manager.zip') as z:cls.kit={n:z.read(n) for n in z.namelist()}
 def setUp(self):
  self.temp=tempfile.TemporaryDirectory();self.addCleanup(self.temp.cleanup);self.root=Path(self.temp.name);self.state=self.root/'var/opt/nbtpm';self.state.mkdir(parents=True,mode=0o700)
  hashes=[]
  for name in ['bin/HmiMain3D','lib/libAppFramework.A.so','lib/libCoreFramework.A.so']:
   file=self.root/'fs/sda0/opt/hmi/ID5'/name;file.parent.mkdir(parents=True,exist_ok=True);file.write_text(name);hashes.append(hashlib.sha256(name.encode()).hexdigest())
  self.fp=hashlib.sha256(('\n'.join(hashes)+'\n').encode()).hexdigest()
  for name,data in self.kit.items():
   folder=self.root/('fs/sda0/opt/hmi/ID5/data/ro/Plugins/NpmManager' if name.startswith(('libNpm','Npm')) else 'fs/sda0/opt/nbtpm');folder.mkdir(parents=True,exist_ok=True);file=folder/name;file.write_bytes(data);file.chmod(0o755 if name in ['libNpmManager.so','nbtpm','nbtpm-inspect','nbtpm-boot-guard'] else 0o600 if name=='bootstrap.npm' else 0o644)
  for name,text in {'boot-trial':self.fp+'\n'+hashlib.sha256(self.kit['NpmManager.manifest']).hexdigest()+'\n'+hashlib.sha256(self.kit['libNpmManager.so']).hexdigest()+'\n','boot-attempt':'NBTPM-BOOT-ATTEMPT-1 '+self.fp+' 1000\n','hmi-attempt':self.fp+'\n','device.conf':'NBTPM-DEVICE-1 '+self.fp+' deny-local-packages\n'}.items():self.write(name,text)
 def write(self,name,text):p=self.state/name;p.write_text(text);p.chmod(0o600)
 def run_trial(self,mode='normal',ok=True):
  result=subprocess.run([str(self.binary),str(self.root),mode],capture_output=True,text=True,timeout=15);self.assertEqual(result.returncode,0 if ok else 1,result.stderr);return result
 def test_restart_same_hmi_only_after_unmapping(self):
  self.run_trial('restart')
  self.assertTrue((self.state/'hmi-arm').exists())
  self.run_trial('restart',ok=False)
 def test_restart_missing_mapping(self):self.run_trial('restart-missing',ok=False)
 def test_restart_unload_failure(self):
  self.run_trial('restart-stuck',ok=False)
  self.assertFalse((self.state/'hmi-arm').exists())
 def test_restart_changed_hmi(self):self.run_trial('restart-changed',ok=False)
 def test_agent_entry_preserves_trial_identity(self):
  manifest=self.root/'fs/sda0/opt/hmi/ID5/data/ro/Plugins/NpmManager/NpmManager.manifest'
  data=manifest.read_bytes().replace(b'<autoStart>no</autoStart>',b'<autoStart>yes</autoStart>')
  self.assertIn(b'<autoStart>yes</autoStart>',data)
  manifest.write_bytes(data+b'changed');self.run_trial(ok=False)
  manifest.write_bytes(data);self.run_trial()
  self.assertEqual(manifest.read_bytes(),data)
 def test_manual_start_after_firmware_change(self):
  (self.root/'fs/sda0/opt/hmi/ID5/bin/HmiMain3D').write_bytes(b"second firmware")
  self.run_trial()
  self.assertIn(self.fp,(self.state/'hmi-arm').read_text())
 def test_one_manual_trial_retains_previous_attempt_and_all_installed_files(self):
  before={str(p.relative_to(self.root)):p.read_bytes() for p in (self.root/'fs/sda0').rglob('*') if p.is_file()};self.run_trial()
  history=self.state/'store-start-session-2000000000000'
  self.assertEqual((history/'previous-hmi-attempt').read_text(),self.fp+'\n');self.assertEqual((history/'retired-boot-attempt').read_text(),'NBTPM-BOOT-ATTEMPT-1 '+self.fp+' 1000\n')
  self.assertTrue((history/'load-intent').is_file());self.assertTrue((self.state/'hmi-arm').exists());self.assertFalse((self.state/'hmi-attempt').exists())
  after={str(p.relative_to(self.root)):p.read_bytes() for p in (self.root/'fs/sda0').rglob('*') if p.is_file()};self.assertEqual(before,after);self.run_trial(ok=False)
 def test_refusal_before_unload_does_not_change_previous_trial_and_blocks_same_session(self):
  old=(self.state/'hmi-attempt').read_bytes();self.run_trial('stop-before-unload');self.assertEqual((self.state/'hmi-attempt').read_bytes(),old);self.assertFalse((self.state/'hmi-arm').exists());self.run_trial(ok=False)
 def test_mapped_or_same_hmi_or_changed_process_cannot_start(self):
  for mode in ['mapped','same-hmi','changed']:
   with self.subTest(mode=mode):self.run_trial(mode,False);self.assertTrue((self.state/'hmi-attempt').exists());self.assertFalse((self.state/'hmi-arm').exists())
 def test_modified_kit_and_stop_markers_do_not_change_attempt(self):
  self.write('hmi-disabled','stop\n');self.run_trial(ok=False);(self.state/'hmi-disabled').unlink()
  path=self.root/'fs/sda0/opt/hmi/ID5/data/ro/Plugins/NpmManager/libNpmManager.so';path.write_bytes(b'changed');self.run_trial(ok=False);self.assertTrue((self.state/'hmi-attempt').exists())
 def test_expired_unconsumed_arm_is_preserved_before_new_permission(self):
  (self.state/'hmi-attempt').unlink();old='NBTPM-HMI-1 '+self.fp+' 1000\n';self.write('hmi-arm',old);self.run_trial()
  self.assertEqual((self.state/'store-start-session-2000000000000/retired-hmi-arm').read_text(),old)
 def test_historical_unload_is_preserved_during_new_hmi_manual_start(self):
  text='NBTPM-STORE-UNLOAD-1\n'+self.fp+'\n'+hashlib.sha256(self.kit['bootstrap.npm']).hexdigest()+'\n'+hashlib.sha256(self.kit['libNpmManager.so']).hexdigest()+'\n123\n500000000000\n'
  self.write('store-unload-attempt',text);self.run_trial();self.assertEqual((self.state/'store-unload-attempt').read_text(),text)
if __name__=='__main__':unittest.main()
