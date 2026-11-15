"""Exercise one NpmManager PluginLoad with fake DSI functions; never load vendor libraries."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT=Path(__file__).resolve().parents[1]
DRIVER=r'''
#define NBTPM_LOAD_CHECK
#define main diagnostic_entry_not_called
#include "manual_discovery.cpp"
#undef main
#include <assert.h>
#include <string.h>
#include <sys/mman.h>
unsigned requests=0,sends=0,notes=0,requested=0;bool corrupt=false;
void fakeConstruct(void* s,void*,void*,int,unsigned,unsigned,unsigned id,const void*,const void*,int sequence){
    assert((id==0xf && sequence==registrationSequence) || (id==0x10 && sequence==registrationSequence) ||
           (id==2 && sequence==loadSequence));
    requested=id;++requests;memset(s,0,0x200);
}
void fakeWrite(void* s,const void* p,unsigned n){
    if(requested==2){
        std::vector<uint8_t> expected=npm::manual::loadQuery(17,8227,8285,1);
        assert(n==expected.size() && !memcmp(p,&expected[0],n));
    }
    uint32_t length=n+(corrupt?1:0);memcpy(static_cast<char*>(s)+8,&length,4);
}
int fakeSend(void*,int){++sends;fprintf(stderr,"FAKE_DSI_REQUEST=%u\n",requested);return 0;}
void fakeDestroy(void*){}
void fakeNotify(void*,unsigned id){assert(id==0x80000001U);++notes;}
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
int main(int argc,char** argv){
    install();
    if(argc==2 && !strcmp(argv[1],"direct")){
        registeredClient=17;registeredDevice=8285;targets.push_back(npm::manual::Target(8227,1));
        assert(loadRequest()==0 && sends==1 && loadSubmitted);
        corrupt=true;assert(loadRequest()==-998 && sends==1);
        return 0;
    }
    void* memory=lowMap();
    unsigned char* payload=static_cast<unsigned char*>(memory);
    if(!strcmp(argv[1],"not-ready")){
        attached=subscribed=gotDevice=gotComm=gotRegistry=true;comm=0;
        targets.push_back(npm::manual::Target(8227,1));
        unsigned char object[0x54]={0};
        put32(object+4,16);put32(object+8,4);put32(object+16,uint32_t(uintptr_t(payload)));
        put32(object+0x44,0x202);put32(object+0x48,0xc0000000U);
        data(clientObject,object);assert(false);
    }
    put32(payload,17);payload[4]=0x5d;payload[5]=0x20;
    attached=subscribed=gotDevice=gotComm=gotRegistry=true;comm=1;
    targets.push_back(npm::manual::Target(8227,1));
    registrationSent=true;registrationSendRc=0;
    unsigned char object[0x54]={0};
    put32(object+4,128);put32(object+8,6);put32(object+16,uint32_t(uintptr_t(memory)));
    put32(object+0x44,0x200);put32(object+0x48,0x80000000U);put32(object+0x4c,registrationSequence);
    data(clientObject,object);
    assert(notes==1 && loadSubmitted && loadSendRc==0 && sends==1);
    memset(payload,0,40);
    payload[12]=0x5d;payload[13]=0x20;payload[14]=0x23;payload[15]=0x20;
    payload[16]=0xcf;payload[17]=1;payload[18]=0x32;payload[19]=0x0c;payload[20]=0x0d;
    payload[28]=3;payload[32]=0x4e;payload[33]=0x50;
    if(!strcmp(argv[1],"refused"))payload[34]=1;
    if(!strcmp(argv[1],"ignore"))payload[14]=0x24;
    memset(object,0,0x54);
    put32(object+4,128);put32(object+8,35);put32(object+16,uint32_t(uintptr_t(memory)));
    put32(object+0x44,0x200);put32(object+0x48,0x80000001U);
    if(!strcmp(argv[1],"ignore")){data(clientObject,object);assert(!loadSeen);return 0;}
    data(clientObject,object);assert(false);
}
'''

class LoadSenderTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp=tempfile.TemporaryDirectory();cls.addClassCleanup(cls.temp.cleanup)
        folder=Path(cls.temp.name);source=folder/'driver.cpp';source.write_text(DRIVER)
        cls.binary=folder/'driver'
        subprocess.run(['g++','-std=c++98','-Wall','-Wextra','-Werror','-Wno-deprecated-declarations',
                        '-I',str(ROOT/'src'),str(source),'-lcrypto','-lpthread','-ldl','-o',str(cls.binary)],check=True)

    def test_one_load_and_a_corrupt_write_does_not_send(self):
        subprocess.run([str(self.binary),'direct'],check=True,timeout=10)

    def test_accepted_result_unregisters_once(self):
        result=subprocess.run([str(self.binary),'status'],check=True,timeout=10,capture_output=True,text=True)
        self.assertIn('status=complete\n',result.stdout)
        self.assertIn('most_messages_requested=1\nload_requests=1\nload_send_rc=0\nload_seen=1\n',result.stdout)
        self.assertIn('load_operation=13\nload_result=0\nload_source=8227\nload_destination=8285\n',result.stdout)
        self.assertIn('startup_approved=0\n',result.stdout)
        self.assertEqual(result.stderr.count('FAKE_DSI_REQUEST=2\n'),1)
        self.assertEqual(result.stderr.count('FAKE_DSI_REQUEST=16\n'),1)

    def test_refusal_unrelated_and_unreadiness_do_not_send_again(self):
        refused=subprocess.run([str(self.binary),'refused'],check=True,timeout=10,capture_output=True,text=True)
        self.assertIn('status=load_refused\n',refused.stdout)
        self.assertEqual(refused.stderr.count('FAKE_DSI_REQUEST=2\n'),1)
        ignored=subprocess.run([str(self.binary),'ignore'],check=True,timeout=10,capture_output=True,text=True)
        self.assertNotIn('status=complete\n',ignored.stdout)
        ready=subprocess.run([str(self.binary),'not-ready'],check=True,timeout=10,capture_output=True,text=True)
        self.assertIn('status=not_ready\n',ready.stdout)
        self.assertIn('most_messages_requested=0\n',ready.stdout)
        self.assertNotIn('FAKE_DSI_REQUEST=',ready.stderr)

if __name__=='__main__':unittest.main()
