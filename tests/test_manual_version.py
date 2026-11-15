"""Exercise one HMIVersionInfo Get with fake DSI functions; never load vendor libraries."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT=Path(__file__).resolve().parents[1]
DRIVER=r'''
#define NBTPM_VERSION_CHECK
#define main diagnostic_entry_not_called
#include "manual_discovery.cpp"
#undef main
#include <assert.h>
#include <string.h>
#include <sys/mman.h>
unsigned requests=0,writes=0,sends=0,destroys=0,notes=0;
unsigned requested=0;bool corrupt=false;
void fakeConstruct(void* s,void* channel,void* tcp,int fd,unsigned type,unsigned command,unsigned id,
                   const void* source,const void* destination,int sequence){
    char* c=static_cast<char*>(clientObject);
    assert(channel==c+0x130 && tcp==c+0x138 && fd==17);
    assert(type==0x100 && command==7 && source==c+0x110 && destination==c+0x118);
    assert((id==0xf && sequence==registrationSequence) || (id==0x10 && sequence==registrationSequence) ||
           (id==2 && sequence==versionSequence));
    requested=id;++requests;memset(s,0,0x200);
}
void fakeWrite(void* s,const void* p,unsigned n){
    if(requested==0xf){
        std::vector<uint8_t> expected=npm::manual::registrationPayload();
        assert(n==expected.size() && !memcmp(p,&expected[0],n));
    }else if(requested==2){
        std::vector<uint8_t> expected=npm::manual::versionQuery(17,8227,8285,1);
        assert(n==expected.size() && !memcmp(p,&expected[0],n));
    }else assert(false);
    uint32_t length=n+(corrupt?1:0);memcpy(static_cast<char*>(s)+8,&length,4);++writes;
}
int fakeSend(void*,int timeout){assert(timeout==-1);++sends;fprintf(stderr,"FAKE_DSI_REQUEST=%u\n",requested);return 0;}
void fakeDestroy(void*){++destroys;}
void fakeNotify(void* self,unsigned id){assert(self==clientObject && id==0x80000001U);++notes;}
void put32(unsigned char* p,uint32_t value){for(unsigned i=0;i<4;++i)p[i]=uint8_t(value>>(8*i));}
void install(){
    static uint64_t client[0x200/8];memset(client,0,sizeof(client));clientObject=client;
    int fd=17;memcpy(static_cast<char*>(clientObject)+0x140,&fd,4);
    output.construct=fakeConstruct;output.write=fakeWrite;output.send=fakeSend;output.destroy=fakeDestroy;
    api.notify=fakeNotify;
}
void* lowMap(){
    int flags=MAP_PRIVATE|MAP_ANONYMOUS;
#ifdef MAP_32BIT
    flags|=MAP_32BIT;
#endif
    void* memory=mmap(reinterpret_cast<void*>(uintptr_t(0x10000000)),4096,PROT_READ|PROT_WRITE,flags,-1,0);
    assert(memory!=MAP_FAILED && uintptr_t(memory)<=0xffffffffU);
    return memory;
}
void registrationObject(unsigned char* object,void* memory){
    memset(object,0,0x54);
    put32(object+4,128);put32(object+8,6);put32(object+16,uint32_t(uintptr_t(memory)));
    put32(object+0x44,0x200);put32(object+0x48,0x80000000U);put32(object+0x4c,registrationSequence);
}
void statusBytes(unsigned char* payload,unsigned op,unsigned body){
    memset(payload,0,34);
    payload[12]=0x5d;payload[13]=0x20;payload[14]=0x23;payload[15]=0x20;
    payload[16]=0xcf;payload[17]=1;payload[18]=0x04;payload[19]=0x0c;
    payload[20]=uint8_t(op);payload[28]=2;payload[32]=uint8_t(body);payload[33]=0;
}
int main(int argc,char** argv){
    install();
    if(argc==2 && !strcmp(argv[1],"direct")){
        registeredClient=17;registeredDevice=8285;targets.push_back(npm::manual::Target(8227,1));
        assert(versionRequest()==0);
        assert(requests==1 && sends==1 && requested==2 && versionSubmitted);
        corrupt=true;assert(versionRequest()==-998);
        assert(sends==1);
        return 0;
    }
    if(argc!=2)return 1;
    void* memory=lowMap();
    unsigned char* payload=static_cast<unsigned char*>(memory);
    put32(payload,17);payload[4]=0x5d;payload[5]=0x20;
    attached=subscribed=gotDevice=gotComm=gotRegistry=true;device=8192;comm=1;
    targets.push_back(npm::manual::Target(8227,1));
    if(!strcmp(argv[1],"not-ready")){
        comm=0;memset(payload,0,4);
        unsigned char object[0x54]={0};
        put32(object+4,16);put32(object+8,4);put32(object+16,uint32_t(uintptr_t(payload)));
        put32(object+0x44,0x202);put32(object+0x48,0xc0000000U);
        data(clientObject,object);assert(false);
    }
    registrationSent=true;registrationSendRc=0;
    unsigned char object[0x54]={0};
    registrationObject(object,memory);
    if(!strcmp(argv[1],"send-failed"))corrupt=true;
    data(clientObject,object);
    if(!strcmp(argv[1],"send-failed"))assert(false);
    assert(notes==1 && versionSubmitted && versionSendRc==0 && sends==1 && requested==2);
    statusBytes(payload,0x0c,1);
    if(!strcmp(argv[1],"error"))statusBytes(payload,0x0f,1);
    if(!strcmp(argv[1],"unexpected"))statusBytes(payload,0x0c,0);
    if(!strcmp(argv[1],"ignore"))payload[14]=0x24;
    memset(object,0,0x54);
    put32(object+4,128);put32(object+8,34);put32(object+16,uint32_t(uintptr_t(memory)));
    put32(object+0x44,0x200);put32(object+0x48,0x80000001U);
    if(!strcmp(argv[1],"ignore")){data(clientObject,object);assert(!versionSeen);return 0;}
    data(clientObject,object);assert(false);
}
'''

class VersionSenderTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp=tempfile.TemporaryDirectory();cls.addClassCleanup(cls.temp.cleanup)
        folder=Path(cls.temp.name);source=folder/'driver.cpp';source.write_text(DRIVER)
        cls.binary=folder/'driver'
        subprocess.run(['g++','-std=c++98','-Wall','-Wextra','-Werror','-Wno-deprecated-declarations',
                        '-I',str(ROOT/'src'),str(source),'-lcrypto','-lpthread','-ldl','-o',str(cls.binary)],check=True)

    def test_one_get_and_a_corrupt_write_does_not_send(self):
        subprocess.run([str(self.binary),'direct'],check=True,timeout=10)

    def test_status_unregisters_once_and_reports_the_route(self):
        result=subprocess.run([str(self.binary),'status'],check=True,timeout=10,capture_output=True,text=True)
        self.assertIn('status=complete\n',result.stdout)
        self.assertIn('most_messages_requested=1\nversion_requests=1\nversion_send_rc=0\nversion_seen=1\n',result.stdout)
        self.assertIn('version_operation=12\nversion_source=8227\nversion_destination=8285\n',result.stdout)
        self.assertIn('unregister_requests=1\nunregister_send_rc=0\n',result.stdout)
        self.assertEqual(result.stderr.count('FAKE_DSI_REQUEST=2\n'),1)
        self.assertEqual(result.stderr.count('FAKE_DSI_REQUEST=16\n'),1)
        self.assertNotIn('FAKE_DSI_REQUEST=15\n',result.stderr)

    def test_error_and_unexpected_payload_do_not_retry(self):
        for mode,status in (('error','version_error'),('unexpected','unexpected_payload')):
            with self.subTest(mode=mode):
                result=subprocess.run([str(self.binary),mode],check=True,timeout=10,capture_output=True,text=True)
                self.assertIn('status=%s\n'%status,result.stdout)
                self.assertEqual(result.stderr.count('FAKE_DSI_REQUEST=2\n'),1)
                self.assertEqual(result.stderr.count('FAKE_DSI_REQUEST=16\n'),1)

    def test_unrelated_traffic_and_unreadiness_send_no_get(self):
        ignored=subprocess.run([str(self.binary),'ignore'],check=True,timeout=10,capture_output=True,text=True)
        self.assertEqual(ignored.returncode,0)
        self.assertNotIn('status=complete\n',ignored.stdout)
        self.assertEqual(ignored.stderr.count('FAKE_DSI_REQUEST=2\n'),1)
        self.assertNotIn('FAKE_DSI_REQUEST=16\n',ignored.stderr)
        refused=subprocess.run([str(self.binary),'not-ready'],check=True,timeout=10,capture_output=True,text=True)
        self.assertIn('status=not_ready\n',refused.stdout)
        self.assertIn('most_messages_requested=0\n',refused.stdout)
        self.assertNotIn('FAKE_DSI_REQUEST=',refused.stderr)
        failed=subprocess.run([str(self.binary),'send-failed'],check=True,timeout=10,capture_output=True,text=True)
        self.assertIn('status=version_send_failed\n',failed.stdout)
        self.assertIn('most_messages_requested=0\n',failed.stdout)
        self.assertEqual(failed.stderr.count('FAKE_DSI_REQUEST=2\n'),0)
        self.assertEqual(failed.stderr.count('FAKE_DSI_REQUEST=16\n'),1)

if __name__=='__main__':unittest.main()
