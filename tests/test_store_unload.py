"""Unload state/journal and observation logic with fake procfs and time; no DSI or HU."""
from pathlib import Path
import hashlib, subprocess, tempfile, unittest, zipfile
import test_store_install as fixtures
ROOT=Path(__file__).resolve().parents[1]
DRIVER=r'''
#include <unistd.h>
#include <time.h>
inline void fixtureSync(){}
int fixtureClock(clockid_t,struct timespec* t){static long tick=0;t->tv_sec=tick++;t->tv_nsec=0;return 0;}
int fixtureSleep(const struct timespec*,struct timespec*){return 0;}
#define sync fixtureSync
#define clock_gettime fixtureClock
#define nanosleep fixtureSleep
#include "process_modules.hpp"
#define NBTPM_QNX_PROCESS_HPP
static std::string root,mode;static bool afterAck=false;
namespace npm {
class QnxProcess {
public:
    explicit QnxProcess(unsigned){}
    modules::Identity identity(){modules::Identity i;i.pid=123;i.started=afterAck && mode=="restart"?222:111;i.base=0x200000;return i;}
    std::string executable(){return "/opt/hmi/HmiMain3D";}
    std::vector<modules::Segment> maps(){
        std::vector<modules::Segment> out;modules::Segment m;m.address=0x200000;m.size=4096;m.flags=1;m.elf=true;m.device=7;m.inode=1;out.push_back(m);
        if(mode!="not-loaded" && (!afterAck || mode=="still-mapped")){
            struct stat s=regular(root+"/fs/sda0/opt/hmi/ID5/data/ro/Plugins/NpmManager/libNpmManager.so");
            m.address=0x400000;m.device=s.st_dev;m.inode=s.st_ino;out.push_back(m);
        }
        return out;
    }
    bool name(uint64_t address,std::string& name){if(afterAck && mode=="incomplete")return false;name=address==0x200000?"/opt/hmi/HmiMain3D":"/Plugins/NpmManager/libNpmManager.so";return true;}
};
}
#include "store_unload.hpp"
#include <iostream>
int main(int argc,char**argv){
    if(argc!=3)return 2;
    root=argv[1];mode=argv[2];
    try{
        npm::StoreUnload trial(123,npm::Layout(root));trial.begin();
        if(mode=="before-ack"){std::cout<<"JOURNALED\n";return 0;}
        afterAck=true;trial.observe();std::cout<<trial.observation<<" "<<trial.samples<<" "<<trial.seconds<<"\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
'''
@unittest.skipUnless((ROOT/'build/ui-preview/manager.zip').is_file() and (ROOT/'build/ui-preview/previous-manager.zip').is_file(),'Pinned integration kits required')
class StoreUnloadTests(unittest.TestCase):
 @classmethod
 def setUpClass(cls):
    cls.temp=tempfile.TemporaryDirectory();cls.addClassCleanup(cls.temp.cleanup);folder=Path(cls.temp.name)
    source=folder/'unload.cpp';source.write_text(DRIVER);cls.binary=folder/'unload'
    subprocess.run(['g++','-std=c++98','-DNBTPM_HOST','-Wall','-Wextra','-Werror','-Wno-deprecated-declarations','-I',str(ROOT/'src'),str(source),'-lcrypto','-o',str(cls.binary)],check=True)
    with zipfile.ZipFile(ROOT/'build/ui-preview/manager.zip') as z:cls.new={n:z.read(n) for n in z.namelist()}
    with zipfile.ZipFile(ROOT/'build/ui-preview/previous-manager.zip') as z:cls.old={n:z.read(n) for n in z.namelist()}
 def fixture(self):return fixtures.StoreInstallTests.fixture(self)
 def invoke(self,r,mode,ok=True):
    result=subprocess.run([str(self.binary),str(r),mode],capture_output=True,text=True,timeout=10);self.assertEqual(result.returncode,0 if ok else 1,result.stderr);return result.stdout
 def test_positive_loaded_control_then_unmapped_with_stable_hmi(self):
    r=self.fixture();old={p:p.read_bytes() for p in (r/'var/opt/nbtpm').iterdir()}
    self.assertTrue(self.invoke(r,'normal').startswith('unmapped '))
    for p,data in old.items():self.assertEqual(p.read_bytes(),data)
    for name in ['store-unload-attempt','store-unload-ack','store-unload-result']:self.assertTrue((r/'var/opt/nbtpm'/name).is_file())
    self.assertFalse((r/'var/opt/nbtpm/hmi-arm').exists())
 def test_remaining_mapping_is_not_called_unloaded(self):self.assertTrue(self.invoke(self.fixture(),'still-mapped').startswith('still_mapped '))
 def test_changed_hmi_or_incomplete_maps_are_unconfirmed(self):
    for mode in ['restart','incomplete']:self.assertTrue(self.invoke(self.fixture(),mode).startswith('unconfirmed '))
 def test_unloaded_or_unknown_store_cannot_enter_the_trial(self):
    r=self.fixture();self.invoke(r,'not-loaded',False);self.assertFalse((r/'var/opt/nbtpm/store-unload-attempt').exists())
    r=self.fixture();(r/'fs/sda0/opt/nbtpm/nbtpm').write_bytes(b'changed');self.invoke(r,'normal',False);self.assertFalse((r/'var/opt/nbtpm/store-unload-attempt').exists())
 def test_uncertain_attempt_is_retained_and_cannot_be_repeated(self):
    r=self.fixture();self.assertEqual(self.invoke(r,'before-ack').strip(),'JOURNALED');self.invoke(r,'normal',False)
    self.assertTrue((r/'var/opt/nbtpm/store-unload-attempt').is_file());self.assertFalse((r/'var/opt/nbtpm/store-unload-ack').exists())
 def test_current_kit_is_supported_without_resetting_its_trial(self):
    r=self.fixture()
    for name,data in self.new.items():
        folder='fs/sda0/opt/hmi/ID5/data/ro/Plugins/NpmManager' if name.startswith(('libNpm','Npm')) else 'fs/sda0/opt/nbtpm'
        (r/folder/name).write_bytes(data)
    trial=r/'var/opt/nbtpm/boot-trial';fp=trial.read_text().splitlines()[0]
    trial.write_text(fp+'\n'+hashlib.sha256(self.new['NpmManager.manifest']).hexdigest()+'\n'+hashlib.sha256(self.new['libNpmManager.so']).hexdigest()+'\n')
    self.assertTrue(self.invoke(r,'normal').startswith('unmapped '))

if __name__=='__main__':unittest.main()
