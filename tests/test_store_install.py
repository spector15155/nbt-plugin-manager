"""Real filesystem transactions with synthetic HMI identity; no vehicle or remounts."""
from pathlib import Path
import hashlib, os, subprocess, tempfile, unittest, zipfile

ROOT=Path(__file__).resolve().parents[1]
DRIVER=r'''
#include <unistd.h>
inline void fixtureSync(){}
#define sync fixtureSync
#include "store_install.hpp"
#include <iostream>
static std::string mode;
static unsigned observations=0;
uint64_t inactive(unsigned,uint64_t start,uint64_t,uint64_t){
    ++observations;
    npm::need(mode!="mapped-at-unload" || observations<3,"PM029","Mapped after preparation");
    npm::need(mode!="mapped" && mode!="unresolved","PM029","Synthetic mapped/incomplete observation");
    return mode=="changed" && start?start+1:1000000000ULL;
}
int main(int argc,char**argv){
    if(argc!=3)return 2;
    mode=argv[2];
    try{
        npm::StoreInstall install(npm::Layout(argv[1]),std::string(32,'a'),123,inactive);
        if(install.isCurrent()){std::cout<<"CURRENT\n";return 0;}
        install.begin();
        if(mode=="prepare-only"){std::cout<<"PREPARED\n";return 0;}
        if(mode=="fail-publication"){setenv("NBTPM_FAIL","rename",1);setenv("NBTPM_FAIL_PATH","new-plugin",1);}
        if(mode=="fail-readonly"){setenv("NBTPM_FAIL","readonly-query",1);setenv("NBTPM_FAIL_PATH","/fs/sda0",1);}
        install.beforeUnload();install.afterUnload();install.handoff();std::cout<<"INSTALLED\n";return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
'''
@unittest.skipUnless((ROOT/'build/ui-preview/manager.zip').is_file() and (ROOT/'build/ui-preview/previous-manager.zip').is_file(), 'Pinned old/new integration kits required; see docs/UI_UPGRADE.md')
class StoreInstallTests(unittest.TestCase):
 @classmethod
 def setUpClass(cls):
    cls.temp=tempfile.TemporaryDirectory();cls.addClassCleanup(cls.temp.cleanup)
    folder=Path(cls.temp.name);src=folder/'install.cpp';src.write_text(DRIVER);cls.binary=folder/'install'
    subprocess.run(['g++','-std=c++98','-DNBTPM_HOST','-Wall','-Wextra','-Werror','-Wno-deprecated-declarations','-I',str(ROOT/'src'),str(src),'-lcrypto','-o',str(cls.binary)],check=True)
    with zipfile.ZipFile(ROOT/'build/ui-preview/manager.zip') as z:cls.new={n:z.read(n) for n in z.namelist()}
    with zipfile.ZipFile(ROOT/'build/ui-preview/previous-manager.zip') as z:cls.old={n:z.read(n) for n in z.namelist()}
    cls.digest=hashlib.sha256(cls.new['bootstrap.npm']).hexdigest()
 def fixture(self,old=True):
    temp=tempfile.TemporaryDirectory();self.addCleanup(temp.cleanup);r=Path(temp.name)
    for p in ['fs/sda0/opt/hmi/ID5/data/ro/Plugins/NbtAad','fs/sda0/opt/hmi/ID5/bin','fs/sda0/opt/hmi/ID5/lib','var/opt/nbtpm','dev/shmem','mnt']:(r/p).mkdir(parents=True,exist_ok=True)
    (r/'var/opt/nbtpm').chmod(0o700)
    hashes=[]
    for n in ['bin/HmiMain3D','lib/libAppFramework.A.so','lib/libCoreFramework.A.so']:
        data=n.encode();(r/'fs/sda0/opt/hmi/ID5'/n).write_bytes(data);hashes.append(hashlib.sha256(data).hexdigest())
    fp=hashlib.sha256(('\n'.join(hashes)+'\n').encode()).hexdigest()
    (r/'fs/sda0/opt/hmi/ID5/data/ro/Plugins/NbtAad/NbtAad.manifest').write_text('stock')
    for name,data in self.new.items():
        p=r/('dev/shmem/npm-'+'a'*32+'-'+name);p.write_bytes(data);p.chmod(0o600)
    if old:
        plugin=r/'fs/sda0/opt/hmi/ID5/data/ro/Plugins/NpmManager';plugin.mkdir();helper=r/'fs/sda0/opt/nbtpm';helper.mkdir()
        for name,data in self.old.items():
            p=(plugin if name.startswith(('libNpm','Npm')) else helper)/name;p.write_bytes(data);p.chmod(0o755 if name in ['libNpmManager.so','nbtpm','nbtpm-inspect','nbtpm-boot-guard'] else 0o600 if name=='bootstrap.npm' else 0o644)
        settings=r/'var/opt/nbtpm'
        state={'boot-trial':fp+'\n'+hashlib.sha256(self.old['NpmManager.manifest']).hexdigest()+'\n'+hashlib.sha256(self.old['libNpmManager.so']).hexdigest()+'\n',
          'hmi-attempt':fp+'\n','boot-attempt':'NBTPM-BOOT-ATTEMPT-1 '+fp+' 1000\n','registered-start-attempt':'retained old journal\n','device.conf':'NBTPM-DEVICE-1 '+fp+' deny-local-packages\n'}
        for name,data in state.items():p=settings/name;p.write_text(data);p.chmod(0o600)
    return r
 def run_install(self,r,mode='normal',ok=True):
    result=subprocess.run([str(self.binary),str(r),mode],capture_output=True,text=True,timeout=20)
    self.assertEqual(result.returncode,0 if ok else 1,result.stderr);return result
 def test_upgrade_keeps_old_files_and_attempt_and_publishes_paired_ui(self):
    r=self.fixture();previous=(r/'var/opt/nbtpm/hmi-attempt').read_bytes();self.run_install(r)
    history=r/('var/opt/nbtpm/store-install-'+self.digest[:16]);self.assertEqual((history/'previous-hmi-attempt').read_bytes(),previous)
    self.assertTrue((history/'load-intent').is_file());self.assertTrue((r/'var/opt/nbtpm/registered-start-attempt').is_file())
    self.assertFalse((r/'var/opt/nbtpm/hmi-attempt').exists());self.assertTrue((r/'var/opt/nbtpm/hmi-arm').is_file())
    self.assertEqual((r/'fs/sda0/opt/nbtpm/nbtpm').read_bytes(),self.new['nbtpm'])
    self.assertEqual((r/('fs/sda0/opt/nbtpm-store-'+'a'*32+'/old-plugin/libNpmManager.so')).read_bytes(),self.old['libNpmManager.so'])
    self.assertFalse((r/'var/opt/nbtpm/volume-uncertain').exists())
 def test_fresh_install_creates_profile_and_one_trial(self):
    r=self.fixture(False);self.run_install(r)
    self.assertTrue((r/'var/opt/nbtpm/device.conf').is_file());self.assertTrue((r/'var/opt/nbtpm/boot-attempt').is_file())
    self.assertIn(b'<autoStart>no</autoStart>',(r/'fs/sda0/opt/hmi/ID5/data/ro/Plugins/NpmManager/NpmManager.manifest').read_bytes())
 def test_same_version_is_no_op_and_does_not_rearm(self):
    r=self.fixture();self.run_install(r);settings=r/'var/opt/nbtpm';arm=(settings/'hmi-arm').read_bytes();self.assertIn('CURRENT',self.run_install(r).stdout);self.assertEqual((settings/'hmi-arm').read_bytes(),arm)
 def test_mapped_unresolved_and_changed_process_cannot_publish(self):
    for mode in ['mapped','unresolved','changed']:
        r=self.fixture();self.run_install(r,mode,False);self.assertEqual((r/'fs/sda0/opt/nbtpm/nbtpm').read_bytes(),self.old['nbtpm'])
        if mode!='changed':self.assertFalse((r/'var/opt/nbtpm/store-install-attempt').exists())
 def test_unknown_baseline_and_corrupt_upload_are_refused_before_attempt(self):
    for target in ['fs/sda0/opt/nbtpm/nbtpm','dev/shmem/npm-'+'a'*32+'-NpmManager.xml']:
        r=self.fixture();(r/target).write_bytes(b'bad');self.run_install(r,ok=False);self.assertFalse((r/'var/opt/nbtpm/store-install-attempt').exists())
 def test_disable_and_active_arm_are_never_cleared(self):
    for marker in ['hmi-disabled','hmi-arm','volume-uncertain']:
        r=self.fixture();p=r/'var/opt/nbtpm'/marker;p.write_text('stop\n');p.chmod(0o600);self.run_install(r,ok=False);self.assertEqual(p.read_text(),'stop\n')
 def test_mismatched_checkpoint_and_incomplete_earlier_start_are_refused(self):
    for name in ['boot-attempt','registered-start.next-checkpoint']:
        r=self.fixture();p=r/'var/opt/nbtpm'/name;p.write_text('different\n');p.chmod(0o600)
        self.run_install(r,ok=False);self.assertFalse((r/'var/opt/nbtpm/store-install-attempt').exists())
 def test_interrupted_preparation_blocks_replay_and_preserves_original_trial(self):
    r=self.fixture();old=(r/'var/opt/nbtpm/hmi-attempt').read_bytes();self.run_install(r,'prepare-only');self.run_install(r,ok=False)
    self.assertEqual((r/'var/opt/nbtpm/hmi-attempt').read_bytes(),old);self.assertFalse((r/'var/opt/nbtpm/hmi-arm').exists())
 def test_mapping_after_preparation_blocks_the_unload_boundary(self):
    r=self.fixture();self.run_install(r,'mapped-at-unload',False)
    self.assertEqual((r/'fs/sda0/opt/nbtpm/nbtpm').read_bytes(),self.old['nbtpm'])
    self.assertTrue((r/'var/opt/nbtpm/store-install-attempt').is_file());self.assertFalse((r/'var/opt/nbtpm/hmi-arm').exists())
 def test_publication_failure_keeps_backup_uncertainty_and_never_arms(self):
    r=self.fixture();self.run_install(r,'fail-publication',False)
    self.assertTrue((r/('fs/sda0/opt/nbtpm-store-'+'a'*32+'/old-plugin/libNpmManager.so')).is_file())
    self.assertTrue((r/'var/opt/nbtpm/volume-uncertain').is_file());self.assertFalse((r/'var/opt/nbtpm/hmi-arm').exists())
 def test_unconfirmed_readonly_blocks_launch_and_a_same_version_retry(self):
    r=self.fixture();self.run_install(r,'fail-readonly',False)
    self.assertTrue((r/'var/opt/nbtpm/volume-uncertain').is_file());self.assertFalse((r/'var/opt/nbtpm/hmi-arm').exists())
    self.run_install(r,ok=False)

if __name__=='__main__':unittest.main()
