"""Real temporary state/locks and fake DSI callbacks; never execute vendor code or contact a HU."""
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile
import time
import unittest

ROOT=Path(__file__).resolve().parents[1]
DRIVER=r'''
#define NBTPM_HOST
#define NBTPM_REGISTERED_CHECK
#define main unused_target_entry
#include "manual_discovery.cpp"
#undef main
#include <assert.h>
#include <sys/mman.h>
#include <sys/wait.h>
// WSL global sync can stall on unrelated FUSE filesystems. Keep file fsync and locks real.
extern "C" void sync(void) throw() {}
std::string fixture;unsigned function=0,request=0,loadCount=0,unloadCount=0;
void construct(void* s,void*,void*,int,unsigned,unsigned,unsigned id,const void*,const void*,int){memset(s,0,0x200);request=id;}
void write(void* s,const void* raw,unsigned n){
    if(request==2){const uint8_t* p=static_cast<const uint8_t*>(raw);function=npm::manual::le16(p+22);
        std::vector<uint8_t> expected=function==npm::manual::Unload?npm::manual::unloadQuery(17,8227,8285,1):npm::manual::loadQuery(17,8227,8285,1);
        assert(n==expected.size() && !memcmp(raw,&expected[0],n));
    }
    memcpy(static_cast<char*>(s)+8,&n,4);
}
int send(void*,int){
    if(request==2){
        if(function==npm::manual::Unload){++unloadCount;assert(!loadCount);fprintf(stderr,"PLUGIN_REQUEST=unload\n");}
        else {++loadCount;assert(unloadCount==1);fprintf(stderr,"PLUGIN_REQUEST=load\n");
            // The manager CLI must be able to acquire the lock while HMI starts.
            pid_t child=fork();assert(child>=0);
            if(child==0){try{npm::OperationLock available(npm::Layout(fixture).settingsRoot);_exit(0);}catch(...){_exit(9);}}
            int status=0;assert(waitpid(child,&status,0)==child && WIFEXITED(status) && WEXITSTATUS(status)==0);
            assert(npmguard::acquire(npm::Layout(fixture),true,(long)time(NULL)));
        }
    }
    return 0;
}
void destroy(void*){}
bool permit(){return npmguard::ready(npm::Layout(fixture),true,(long)time(NULL));}
void put32(uint8_t* p,uint32_t n){for(unsigned i=0;i<4;++i)p[i]=uint8_t(n>>(8*i));}
void reply(bool unloading,bool error,bool badHandle){
    int flags=MAP_PRIVATE|MAP_ANONYMOUS;
#ifdef MAP_32BIT
    flags|=MAP_32BIT;
#endif
    uint8_t* p=static_cast<uint8_t*>(mmap((void*)0x10000000,4096,PROT_READ|PROT_WRITE,flags,-1,0));
    assert(p!=MAP_FAILED && uintptr_t(p)<=0xffffffffU);memset(p,0,4096);
    p[12]=0x5d;p[13]=0x20;p[14]=0x23;p[15]=0x20;p[16]=0xcf;p[17]=1;p[18]=unloading?0x33:0x32;p[19]=0x0c;p[20]=error?9:13;
    p[28]=error?4:3;p[32]=0x4e;p[33]=badHandle?0x56:unloading?0x55:0x50;p[34]=error?4:0;
    uint8_t stream[0x54]={0};put32(stream+4,128);put32(stream+8,error?36:35);put32(stream+16,uint32_t(uintptr_t(p)));
    put32(stream+0x44,0x200);put32(stream+0x48,0x80000001U);data(clientObject,stream);munmap(p,4096);
}
int main(int argc,char** argv){
    assert(argc==3);fixture=argv[1];std::string mode=argv[2];
    try{registeredTrial=new npm::RegisteredStart(npm::Layout(fixture));}
    catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());finish("adapter_failed");}
    static uint64_t object[0x200/8]={0};clientObject=object;
    output.construct=construct;output.write=write;output.send=send;output.destroy=destroy;checkLoadPermission=permit;
    attached=subscribed=gotDevice=gotComm=gotRegistry=registrationSent=registrationSeen=true;
    registeredClient=17;registeredDevice=8285;device=8192;comm=1;registrationSendRc=0;targets.push_back(npm::manual::Target(8227,1));
    unloadSendRc=unloadRequest();if(unloadSendRc!=0)finish("permission_denied");
    if(mode=="disconnect")componentDetached(clientObject);
    if(mode=="native-attempt")npm::writeNew(npm::Layout(fixture).settingsRoot.file("hmi-attempt"),"unexpected\n");
    reply(true,mode=="unload-error",mode=="wrong-handle");
    if(mode=="wrong-handle"){assert(!loadSubmitted);finish("timeout");}
    assert(loadSubmitted && unloadSeen && trialRenewed);
    reply(false,mode=="load-error",false);assert(false);
}
'''

class RegisteredStartTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build=tempfile.TemporaryDirectory();cls.addClassCleanup(cls.build.cleanup)
        source=Path(cls.build.name)/'driver.cpp';source.write_text(DRIVER)
        cls.binary=Path(cls.build.name)/'driver'
        subprocess.run(['g++','-std=c++98','-Wall','-Wextra','-Werror','-Wno-deprecated-declarations','-I',str(ROOT/'src'),str(source),'-lcrypto','-ldl','-lpthread','-o',str(cls.binary)],check=True)
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory();self.addCleanup(self.temp.cleanup);self.root=Path(self.temp.name)
        self.base=self.root/'fs/sda1/opt/nbtpm';self.base.mkdir(parents=True,mode=0o700)
        (self.root/'var').symlink_to('/fs/sda1');(self.root/'mnt').mkdir()
        files=['fs/sda0/opt/hmi/ID5/bin/HmiMain3D','fs/sda0/opt/hmi/ID5/lib/libAppFramework.A.so','fs/sda0/opt/hmi/ID5/lib/libCoreFramework.A.so']
        hashes=[]
        for name in files:
            path=self.root/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name);hashes.append(hashlib.sha256(path.read_bytes()).hexdigest())
        self.fp=hashlib.sha256(('\n'.join(hashes)+'\n').encode()).hexdigest()
        self.folder=self.root/'fs/sda0/opt/hmi/ID5/data/ro/Plugins/NpmManager';self.folder.mkdir(parents=True)
        hashes=[]
        for name in ('NpmManager.manifest','libNpmManager.so'):
            path=self.folder/name;path.write_text(name);path.chmod(0o644);hashes.append(hashlib.sha256(path.read_bytes()).hexdigest())
        for name in ('NpmManager.xml','NpmManager_ALL_Texts.zip','NpmManager_ALL_Images.zip'):
            path=self.folder/name;path.write_text(name);path.chmod(0o644)
        core=self.root/'fs/sda0/opt/nbtpm/nbtpm';core.parent.mkdir(parents=True);core.write_text('fixture helper');core.chmod(0o755)
        self.old=int(time.time())-120
        self.state={'boot-trial':self.fp+'\n'+'\n'.join(hashes)+'\n','hmi-arm':f'NBTPM-HMI-1 {self.fp} {self.old}\n','boot-attempt':f'NBTPM-BOOT-ATTEMPT-1 {self.fp} {self.old}\n'}
        for name,body in self.state.items():self.write(name,body)
    def write(self,name,body):
        p=self.base/name;p.write_text(body);p.chmod(0o600)
    def run_trial(self,mode='complete',**fault):
        env=os.environ.copy();env.update(fault)
        return subprocess.run([str(self.binary),str(self.root),mode],check=True,capture_output=True,text=True,env=env,timeout=15)
    def test_confirmed_unload_renews_once_loads_once_and_releases_cli_lock(self):
        r=self.run_trial();self.assertIn('status=complete\n',r.stdout)
        self.assertEqual(r.stderr.count('PLUGIN_REQUEST=unload'),1);self.assertEqual(r.stderr.count('PLUGIN_REQUEST=load'),1)
        journal=(self.base/'registered-start-attempt').read_text()
        for old in self.state.values():self.assertIn(old,journal)
        self.assertFalse((self.base/'hmi-arm').exists());self.assertTrue((self.base/'hmi-attempt').exists())
        self.assertNotEqual((self.base/'boot-attempt').read_text(),self.state['boot-attempt'])
        again=self.run_trial();self.assertIn('status=adapter_failed\n',again.stdout);self.assertNotIn('PLUGIN_REQUEST',again.stderr)
    def test_unload_error_disconnect_and_wrong_handle_never_renew_or_load(self):
        for mode in ('unload-error','disconnect','wrong-handle'):
            with self.subTest(mode=mode):
                journal=self.base/'registered-start-attempt'
                if journal.exists():journal.unlink()
                self.write('hmi-arm',self.state['hmi-arm'])
                r=self.run_trial(mode);self.assertNotIn('PLUGIN_REQUEST=load',r.stderr)
                self.assertIn('trial_renewed=0\n',r.stdout);self.assertTrue(journal.exists())
                self.assertEqual((self.base/'boot-attempt').read_text(),self.state['boot-attempt'])
    def test_load_error_is_not_retried_and_preserves_native_attempt(self):
        r=self.run_trial('load-error');self.assertIn('status=load_error\n',r.stdout)
        self.assertEqual(r.stderr.count('PLUGIN_REQUEST=load'),1);self.assertTrue((self.base/'hmi-attempt').exists())
    def test_native_attempt_appearing_after_unload_blocks_permission_and_load(self):
        r=self.run_trial('native-attempt');self.assertIn('status=permission_denied\n',r.stdout)
        self.assertNotIn('PLUGIN_REQUEST=load',r.stderr);self.assertFalse((self.base/'hmi-arm').exists())
    def test_active_or_mismatched_arm_is_refused_without_a_journal_or_messages(self):
        for body in (f'NBTPM-HMI-1 {self.fp} {int(time.time())}\n',f'NBTPM-HMI-1 {"a"*64} {self.old}\n'):
            self.write('hmi-arm',body);r=self.run_trial()
            self.assertIn('status=adapter_failed\n',r.stdout);self.assertNotIn('PLUGIN_REQUEST',r.stderr)
            self.assertFalse((self.base/'registered-start-attempt').exists())
    def test_stop_markers_and_pending_transactions_are_refused(self):
        for name in ('hmi-attempt','hmi-disabled','volume-uncertain'):
            self.write(name,'stop\n');r=self.run_trial();self.assertNotIn('PLUGIN_REQUEST',r.stderr);(self.base/name).unlink()
        pending=self.root/'fs/sda0/opt/nbtpm/pending';pending.write_text('pending')
        self.assertNotIn('PLUGIN_REQUEST',self.run_trial().stderr)
    def test_failed_journal_persistence_never_sends_and_blocks_replay(self):
        r=self.run_trial(NBTPM_FAIL='fsync',NBTPM_FAIL_PATH='registered-start-attempt')
        self.assertNotIn('PLUGIN_REQUEST',r.stderr);self.assertTrue((self.base/'hmi-arm').exists())
        self.assertIn('status=adapter_failed\n',self.run_trial().stdout)
    def test_failed_checkpoint_write_keeps_old_checkpoint_and_sends_no_load(self):
        r=self.run_trial(NBTPM_FAIL='write',NBTPM_FAIL_PATH='registered-start.next-checkpoint')
        self.assertIn('status=permission_denied\n',r.stdout);self.assertNotIn('PLUGIN_REQUEST=load',r.stderr)
        self.assertEqual((self.base/'boot-attempt').read_text(),self.state['boot-attempt']);self.assertFalse((self.base/'hmi-arm').exists())
    def test_untrusted_or_changed_plugin_and_unsafe_state_are_refused(self):
        (self.folder/'libNpmManager.so').chmod(0o666)
        self.assertNotIn('PLUGIN_REQUEST',self.run_trial().stderr)
        (self.folder/'libNpmManager.so').chmod(0o644);self.write('boot-trial','changed\n')
        self.assertNotIn('PLUGIN_REQUEST',self.run_trial().stderr)

if __name__=='__main__':unittest.main()
