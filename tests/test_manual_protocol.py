"""Compile the actual codec on a host; never connect to a vehicle."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT=Path(__file__).resolve().parents[1]
DRIVER=r'''
#include "manual_protocol.hpp"
#include <assert.h>
#include <string.h>
using namespace npm::manual;
int main() {
    unsigned char object[0x54]={0};object[4]=128;object[8]=2;
    object[16]=0x78;object[17]=0x56;object[18]=0x34;object[19]=0x12;
    object[0x44]=2;object[0x45]=2;object[0x48]=2;object[0x4b]=0xc0;object[0x4c]=0x31;object[0x4f]=0x4e;
    IncomingStream view;
    assert(incomingStream(object,sizeof(object),view));
    assert(view.capacity==128 && view.used==2 && view.cursor==0 && view.address==0x12345678);
    assert(view.type==0x202 && view.id==0xc0000002U && view.error==0);
    assert(view.sequence==0x4e000031);
    std::vector<uint8_t> registration=registrationPayload();
    const unsigned char registrationBytes[]={20,0,0,0,'N','b','t','P','m','T','r','a','n','s','p','o','r','t','C','h','e','c','k',0};
    assert(registration.size()==sizeof(registrationBytes) && !memcmp(&registration[0],registrationBytes,sizeof(registrationBytes)));
    uint32_t client=0;uint16_t address=0;
    const unsigned char accepted[]={0x78,0x56,0x34,0x12,0,0x20},denied[]={255,255,255,255,0,0};
    assert(registrationReply(accepted,6,client,address) && client==0x12345678 && address==0x2000);
    assert(registrationReply(denied,6,client,address) && client==0xffffffffU);
    // Metadata observed in nbt-session-20261115-093654.log.txt. Payload bytes
    // were not exported; use synthetic accepted/refused payloads with that metadata.
    IncomingStream registrationView={128,6,0,0x12345678,512,0x80000000U,1313885489,0};
    assert(registrationResponse(registrationView,accepted,1313885489,client,address));
    assert(client==0x12345678 && address==0x2000);
    assert(registrationResponse(registrationView,denied,1313885489,client,address) && client==0xffffffffU);
    assert(!registrationResponse(registrationView,accepted,1313885490,client,address));
    assert(!registrationResponse(registrationView,0,1313885489,client,address));
    // RESULT_OK is valid only for the direct registration reply, never attributes.
    for(unsigned type=0x200;type<=0x205;++type){
        IncomingStream bad=registrationView;bad.type=type;
        assert(registrationResponse(bad,accepted,1313885489,client,address)==(type==0x200));
    }
    for(unsigned i=0;i<7;++i){
        IncomingStream bad=registrationView;
        switch(i){case 0:bad.id=0xc0000002U;break;case 1:bad.sequence++;break;
            case 2:bad.capacity=5;break;case 3:bad.capacity=8193;break;
            case 4:bad.cursor=16;break;case 5:bad.used=7;break;default:bad.error=1;}
        assert(!registrationResponse(bad,accepted,1313885489,client,address));
        assert(client==0xffffffffU && address==0);
    }
    for(unsigned used=0;used<10;++used){
        IncomingStream bad=registrationView;bad.used=used;
        assert(registrationResponse(bad,accepted,1313885489,client,address)==(used==6));
    }
    for(unsigned n=0;n<10;++n)if(n!=6)assert(!registrationReply(accepted,n,client,address));
    assert(!registrationReply(0,6,client,address));
    unsigned char invalidAddress[]={1,0,0,0,0,0};
    assert(!registrationReply(invalidAddress,6,client,address));invalidAddress[4]=255;invalidAddress[5]=255;
    assert(!registrationReply(invalidAddress,6,client,address));
    assert(!incomingStream(object,sizeof(object)-1,view));assert(!incomingStream(0,sizeof(object),view));
    unsigned char framed[128];memset(framed,0xcd,sizeof(framed));framed[0]=0x34;framed[1]=0x12;
    const uint8_t* body=0;size_t length=0;
    // Reproduce the live IPC layout: capacity=128, two received bytes, cursor=0.
    assert(attributePayload(framed,128,2,0,0x202,0,body,length) && body==framed && length==2);
    assert(le16(body)==0x1234); // No header skip and no decoding allocator padding.
    assert(!attributePayload(framed,128,129,0,0x202,0,body,length) && !body && !length);
    assert(!attributePayload(framed,128,0,0,0x202,0,body,length));
    assert(!attributePayload(framed,128,2,16,0x202,0,body,length));
    assert(!attributePayload(framed,128,2,0,0x200,0,body,length));
    assert(!attributePayload(framed,128,2,0,0x202,1,body,length));
    assert(!attributePayload(framed,16384,2,0,0x202,0,body,length));
    std::vector<uint8_t> largest(8192,0);
    assert(attributePayload(&largest[0],8192,4100,0,0x202,0,body,length) && length==4100);
    assert(!attributePayload(&largest[0],8192,4101,0,0x202,0,body,length));
    assert(!attributePayload(0,128,2,0,0x202,0,body,length));
    std::vector<uint8_t> p=loadPayload(0x1234);
    const unsigned char expected[]={0x12,0x34,2,'N','p','m','M','a','n','a','g','e','r',0,0};
    assert(p.size()==sizeof(expected) && !memcmp(&p[0],expected,sizeof(expected)));
    for (unsigned h=0;h<=65535;++h) {
        p=loadPayload(uint16_t(h));
        assert(p.size()==15 && p[0]==h/256 && p[1]==h%256 && !memcmp(&p[2],expected+2,13));
    }
    std::vector<Target> t;
    const unsigned char reg[]={3,0,0,0, 0x01,0x01,0x01,0xcf, 0x01,0x01,0x01,0xcf, 0x02,0x01,0x00,0x12};
    assert(registry(reg,sizeof(reg),t) && t.size()==1 && t[0].address==0x101 && t[0].instance==1);
    assert(!registry(reg,sizeof(reg)-1,t) && t.empty());
    assert(!registry(0,0,t));
    unsigned char bad[sizeof(reg)]; memcpy(bad,reg,sizeof(bad)); bad[0]=255; bad[1]=255;
    assert(!registry(bad,sizeof(bad),t));
    memcpy(bad,reg,sizeof(bad)); bad[4]=255; bad[5]=255; assert(!registry(bad,sizeof(bad),t));
    memcpy(bad,reg,sizeof(bad)); bad[6]=255; assert(!registry(bad,sizeof(bad),t));
    const unsigned char empty[]={0,0,0,0}; assert(registry(empty,4,t) && t.empty());
    std::vector<uint8_t> huge(4+4*1025,0); huge[0]=1; huge[1]=4;
    assert(!registry(&huge[0],huge.size(),t));
    for(unsigned i=0;i<17;++i){p.clear();p.resize(4+4*17,0);p[0]=17;
       for(unsigned j=0;j<17;++j){p[4+j*4]=1+j;p[6+j*4]=1;p[7+j*4]=0xcf;}
       assert(!registry(&p[0],p.size(),t) && t.empty());}
    const unsigned char ok[]={0x12,0x34,0}, refused[]={0x12,0x34,3};
    Target target(0x101,1);
    assert(loadReply(target,0x102,0x1234,0x101,0x102,FBlock,1,Load,ResultAck,ok,3)==Success);
    assert(loadReply(target,0x102,0x1234,0x101,0x102,FBlock,1,Load,ResultAck,refused,3)==Refused);
    assert(loadReply(target,0x102,0x3412,0x101,0x102,FBlock,1,Load,ResultAck,ok,3)==Unrelated);
    for(unsigned i=0;i<7;++i) {
       unsigned v[]={0x101,0x102,FBlock,1,Load,ResultAck,3};++v[i];
       Reply r=loadReply(target,0x102,0x1234,v[0],v[1],v[2],v[3],v[4],v[5],ok,v[6]);
       assert(r!=Success && r!=Refused);
    }
    assert(loadReply(target,0x102,0x1234,0x101,0x102,FBlock,1,Load,ResultAck,0,3)==Malformed);
    assert(loadReply(Target(),0,0x1234,0,0,FBlock,0,Load,ResultAck,ok,3)==Malformed);
    std::vector<uint8_t> query=versionQuery(17,0x2023,0x205D,1);
    assert(query.size()==38 && le32(&query[0])==17 && le32(&query[4])==0 && le32(&query[8])==1 && le32(&query[12])==0);
    assert(le16(&query[16])==0x2023 && le16(&query[18])==0x205D && query[20]==0xcf && query[21]==1);
    assert(le16(&query[22])==0xc04 && query[24]==1 && query[36]==1 && query[37]==0);
    assert(versionQuery(0xffffffffU,0x2023,0x205D,1).empty());
    assert(versionQuery(17,0,0x205D,1).empty());
    unsigned char status[34]={0};
    status[12]=0x5d;status[13]=0x20;status[14]=0x23;status[15]=0x20;status[16]=0xcf;status[17]=1;
    status[18]=0x04;status[19]=0x0c;status[20]=0x0c;status[28]=2;status[32]=1;status[33]=0;
    IncomingStream info={128,34,0,0x1000,0x200,0x80000001U,1,0};
    assert(versionStatus(info,status,Target(0x2023,1),0x205D)==VersionStatusSeen);
    info.type=0x202;assert(versionStatus(info,status,Target(0x2023,1),0x205D)==VersionUnrelated);
    info.type=0x200;
    std::vector<uint8_t> load=loadQuery(17,0x2023,0x205D,1);
    assert(load.size()==51 && load[24]==6 && le16(&load[22])==0xc32 && load[36]==0x4e && load[37]==0x50 && load[50]==0);
    unsigned char ack[56]={0};
    ack[12]=0x5d;ack[13]=0x20;ack[14]=0x23;ack[15]=0x20;ack[16]=0xcf;ack[17]=1;
    ack[18]=0x32;ack[19]=0x0c;ack[20]=0x0d;ack[28]=3;ack[32]=0x4e;ack[33]=0x50;
    IncomingStream loaded={128,35,0,0x1000,0x200,0x80000001U,1,0};
    assert(loadStatus(loaded,ack,Target(0x2023,1),0x205D)==LoadAccepted);
    ack[34]=1;assert(loadStatus(loaded,ack,Target(0x2023,1),0x205D)==LoadRefused);
    ack[34]=0;ack[14]=0x24;assert(loadStatus(loaded,ack,Target(0x2023,1),0x205D)==LoadUnrelated);
    ack[14]=0x23;ack[20]=9;ack[28]=4;ack[34]=1;loaded.used=36;
    assert(loadStatus(loaded,ack,Target(0x2023,1),0x205D)==LoadErrorSeen);
    ack[33]=0x51;assert(loadStatus(loaded,ack,Target(0x2023,1),0x205D)==LoadUnrelated);ack[33]=0x50;
    ack[28]=3;assert(loadStatus(loaded,ack,Target(0x2023,1),0x205D)==LoadUnexpected);
    ack[20]=15;ack[28]=1;loaded.used=33;ack[32]=1;
    assert(loadStatus(loaded,ack,Target(0x2023,1),0x205D)==LoadErrorSeen);
    status[20]=0x0f;assert(versionStatus(info,status,Target(0x2023,1),0x205D)==VersionErrorSeen);
    status[20]=0x0c;status[14]=0x24;assert(versionStatus(info,status,Target(0x2023,1),0x205D)==VersionUnrelated);
    status[14]=0x23;status[32]=0;assert(versionStatus(info,status,Target(0x2023,1),0x205D)==VersionUnexpected);
}
'''


class ManualProtocolTests(unittest.TestCase):
    def test_fixed_payload_registry_bounds_and_correlated_replies(self):
        with tempfile.TemporaryDirectory() as temporary:
            p=Path(temporary);source=p/"driver.cpp";source.write_text(DRIVER)
            subprocess.run(["g++","-std=c++98","-Wall","-Wextra","-Werror","-I",str(ROOT/"src"),str(source),"-o",str(p/"driver")],check=True)
            subprocess.run([str(p/"driver")],check=True,timeout=15)


if __name__=="__main__":unittest.main()
