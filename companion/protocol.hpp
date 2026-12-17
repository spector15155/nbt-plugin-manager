// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_COMPANION_PROTOCOL_HPP
#define NBTPM_COMPANION_PROTOCOL_HPP
#include "../src/fs.hpp"
#include <stdint.h>
namespace npmcompanion {
enum { MaxFrame=65536, MaxChunk=32768, MaxArchive=32*1024*1024, HeaderSize=20 };
enum Command { Status=1, Inventory=2, Offer=3, Chunk=4, Verify=5, Commit=6, Operation=7, Stop=8, Plan=9, Apply=10, SshStart=11, AgentManage=12, Ping=13 };
enum { Response=1, Failure=2 };
inline bool operationId(const std::string& id){return id.size()==32 && id.find_first_not_of("0123456789abcdef")==std::string::npos;}
inline uint32_t be32(const unsigned char* p){return uint32_t(p[0])<<24|uint32_t(p[1])<<16|uint32_t(p[2])<<8|p[3];}
inline void put32(std::string& out,uint32_t v){for(int i=3;i>=0;--i)out+=char((v>>(i*8))&255);}
struct Reader {
    const std::string& data;size_t offset;
    explicit Reader(const std::string& s):data(s),offset(0){npm::need(s.size()<=MaxFrame,"BT001","Frame too large");}
    uint32_t number(){npm::need(data.size()-offset>=4,"BT001","Truncated integer");uint32_t n=be32((const unsigned char*)data.data()+offset);offset+=4;return n;}
    std::string bytes(unsigned max){uint32_t n=number();npm::need(n<=max && n<=data.size()-offset,"BT001","Truncated or oversized field");std::string s=data.substr(offset,n);offset+=n;return s;}
    std::string text(unsigned max){std::string s=bytes(max);for(size_t i=0;i<s.size();++i)npm::need((unsigned char)s[i]>=32 && (unsigned char)s[i]<=126,"BT001","Text must be single-line ASCII");return s;}
    void end(){npm::need(offset==data.size(),"BT001","Extra fields");}
};
struct Writer {
    std::string data;
    void number(uint32_t n){npm::need(data.size()+4<=MaxFrame,"BT001","Response too large");put32(data,n);}
    void bytes(const std::string& s){npm::need(s.size()<=MaxFrame && data.size()+s.size()+4<=MaxFrame,"BT001","Response too large");number(unsigned(s.size()));data+=s;}
    void text(const std::string& s){bytes(s);}
};
struct Frame {unsigned type,flags;uint32_t id;std::string data;Frame():type(0),flags(0),id(0){} };
inline Frame header(const std::string& h){
    npm::need(h.size()==HeaderSize && h.substr(0,8)=="NBTPMB01","BT001","Invalid protocol header");
    const unsigned char* p=(const unsigned char*)h.data();Frame f;f.type=p[8]*256U+p[9];f.flags=p[10]*256U+p[11];f.id=be32(p+12);
    npm::need(f.type>=Status && f.type<=Ping && f.id && f.flags<=3 && !(f.flags==Failure),"BT001","Invalid frame kind or request ID");
    uint32_t size=be32(p+16);npm::need(size<=MaxFrame,"BT001","Frame allocation refused");return f;
}
inline std::string encode(const Frame& f){
    npm::need(f.data.size()<=MaxFrame,"BT001","Frame too large");std::string h="NBTPMB01";
    h+=char(f.type>>8);h+=char(f.type);h+=char(f.flags>>8);h+=char(f.flags);put32(h,f.id);put32(h,unsigned(f.data.size()));header(h);return h+f.data;
}
inline Frame response(const Frame& request,const std::string& data,bool failure=false){Frame f;f.type=request.type;f.id=request.id;f.flags=Response|(failure?Failure:0);f.data=data;return f;}
}
#endif
