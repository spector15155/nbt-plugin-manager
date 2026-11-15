"""Exercise the actual fixed sender with fake DSI functions; never load vendor libraries."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT=Path(__file__).resolve().parents[1]
DRIVER=r'''
#define NBTPM_REGISTRATION_CHECK
#define main diagnostic_entry_not_called
#include "manual_discovery.cpp"
#undef main
#include <assert.h>
#include <sys/mman.h>
unsigned requests=0,writes=0,sends=0,destroys=0;
unsigned requested=0;bool corrupt=false;
void fakeConstruct(void* s,void* channel,void* tcp,int fd,unsigned type,unsigned command,unsigned id,
                   const void* source,const void* destination,int sequence){
    char* c=static_cast<char*>(clientObject);
    assert(channel==c+0x130 && tcp==c+0x138 && fd==17);
    assert(type==0x100 && command==7 && source==c+0x110 && destination==c+0x118);
    assert(sequence==registrationSequence && (id==0xf || id==0x10));
    requested=id;++requests;memset(s,0,0x200);
}
void fakeWrite(void* s,const void* p,unsigned n){
    std::vector<uint8_t> expected=npm::manual::registrationPayload();
    assert(requested==0xf && n==expected.size() && !memcmp(p,&expected[0],n));
    uint32_t length=n+(corrupt?1:0);memcpy(static_cast<char*>(s)+8,&length,4);++writes;
}
int fakeSend(void*,int timeout){assert(timeout==-1);++sends;fprintf(stderr,"FAKE_DSI_REQUEST=%u\n",requested);return 0;}
void fakeDestroy(void*){++destroys;}
void put32(unsigned char* p,uint32_t value){for(unsigned i=0;i<4;++i)p[i]=uint8_t(value>>(8*i));}
int main(int argc,char** argv){
    uint64_t client[0x200/8]={0};clientObject=client;
    int fd=17;memcpy(static_cast<char*>(clientObject)+0x140,&fd,4);
    output.construct=fakeConstruct;output.write=fakeWrite;output.send=fakeSend;output.destroy=fakeDestroy;
    if(argc==2){
        // Exercise the production callback, including unregister and finish().
        // ARM IPC pointers are 32-bit; this Linux-only fixture owns a low-address mapping.
        int flags=MAP_PRIVATE|MAP_ANONYMOUS;
#ifdef MAP_32BIT
        flags|=MAP_32BIT;
#endif
        void* memory=mmap(reinterpret_cast<void*>(uintptr_t(0x10000000)),4096,PROT_READ|PROT_WRITE,flags,-1,0);
        assert(memory!=MAP_FAILED && uintptr_t(memory)<=0xffffffffU);
        unsigned char* payload=static_cast<unsigned char*>(memory);
        put32(payload,!strcmp(argv[1],"refused")?0xffffffffU:17);payload[4]=0;payload[5]=0x20;
        attached=subscribed=gotDevice=gotComm=gotRegistry=true;device=8192;comm=1;
        lastId=0xc0000001U;lastType=514;lastCapacity=512;lastSize=440;
        targets.push_back(npm::manual::Target(8227,1));
        registrationSent=true;registrationSendRc=registrationRequest(false);
        currentStage="registration_reply";
        unsigned char object[0x54]={0};
        put32(object+4,128);put32(object+8,6);put32(object+16,uint32_t(uintptr_t(memory)));
        put32(object+0x44,0x200);put32(object+0x48,0x80000000U);put32(object+0x4c,registrationSequence);
        if(!strcmp(argv[1],"attribute-type"))put32(object+0x44,0x202);
        if(!strcmp(argv[1],"wrong-sequence"))put32(object+0x4c,registrationSequence+1);
        if(!strcmp(argv[1],"truncated"))put32(object+8,5);
        if(!strcmp(argv[1],"stream-error"))put32(object+0x50,1);
        if(!strcmp(argv[1],"bad-capacity"))put32(object+4,5);
        if(!strcmp(argv[1],"wrong-cursor"))put32(object+12,16);
        data(clientObject,object);assert(false);
    }
    assert(registrationRequest(false)==0);
    assert(requests==1 && writes==1 && sends==1 && destroys==1 && requested==0xf);
    assert(registrationRequest(true)==0);
    assert(requests==2 && writes==1 && sends==2 && destroys==2 && requested==0x10);
    corrupt=true;
    assert(registrationRequest(false)==-998);
    assert(requests==3 && writes==2 && sends==2 && destroys==3);
}
'''

class RegistrationSenderTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp=tempfile.TemporaryDirectory();cls.addClassCleanup(cls.temp.cleanup)
        folder=Path(cls.temp.name);source=folder/'driver.cpp';source.write_text(DRIVER)
        cls.binary=folder/'driver'
        subprocess.run(['g++','-std=c++98','-Wall','-Wextra','-Werror','-Wno-deprecated-declarations',
                        '-I',str(ROOT/'src'),str(source),'-lcrypto','-lpthread','-ldl','-o',str(cls.binary)],check=True)

    def test_fixed_requests_sequence_and_failed_write_never_sends(self):
        subprocess.run([str(self.binary)],check=True,timeout=10,capture_output=True)

    def test_actual_result_ok_metadata_reaches_unregister_in_production_callback(self):
        result=subprocess.run([str(self.binary),'accepted'],check=True,timeout=10,capture_output=True,text=True)
        self.assertIn('status=complete\n',result.stdout)
        self.assertIn('registration_seen=1\nregistered_client=17\n',result.stdout)
        self.assertIn('unregister_requests=1\nunregister_send_rc=0\n',result.stdout)
        self.assertEqual(result.stderr.count('FAKE_DSI_REQUEST=15\n'),1)
        self.assertEqual(result.stderr.count('FAKE_DSI_REQUEST=16\n'),1)

    def test_invalid_metadata_and_refusal_never_send_unregister_or_claim_success(self):
        for mode in ('attribute-type','wrong-sequence','truncated','stream-error','bad-capacity','wrong-cursor','refused'):
            with self.subTest(mode=mode):
                result=subprocess.run([str(self.binary),mode],check=True,timeout=10,capture_output=True,text=True)
                self.assertIn('status=registration_refused\n' if mode=='refused' else 'status=invalid_registration\n',result.stdout)
                self.assertNotIn('status=complete\n',result.stdout)
                self.assertIn('unregister_requests=0\n',result.stdout)
                self.assertNotIn('FAKE_DSI_REQUEST=16\n',result.stderr)

if __name__=='__main__':unittest.main()
