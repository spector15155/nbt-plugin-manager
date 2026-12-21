// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_APPROVED_PROFILES_HPP
#define NBTPM_APPROVED_PROFILES_HPP
#include <string>
#include <stdio.h>
#include <stdint.h>

// Check the on-device HMI layout without pinning a single firmware build.
// The transaction journal and startup guard still bind to the exact file hashes.
namespace npmprofile {
inline unsigned le16(const unsigned char* p) { return p[0] | (unsigned(p[1]) << 8); }
inline unsigned le32(const unsigned char* p) { return le16(p) | (le16(p+2) << 16); }
inline bool compatible(FILE* file, bool mainImage) {
    unsigned char h[52], ph[32];
    if (fseek(file, 0, SEEK_END)) return false;
    long size = ftell(file);
    if (size < 52 || size > 128L*1024*1024 || fseek(file, 0, SEEK_SET) ||
        fread(h, 1, sizeof h, file) != sizeof h) return false;
    if (h[0]!=127 || h[1]!='E' || h[2]!='L' || h[3]!='F' ||
        h[4]!=1 || h[5]!=1 || h[6]!=1 || le16(h+18)!=40 || le32(h+20)!=1 ||
        le16(h+40)!=52 || le16(h+42)!=32 || (le32(h+36)&0x400U)) return false;
    if (le16(h+16)!=3 && !(mainImage && le16(h+16)==2)) return false;
    unsigned offset=le32(h+28), count=le16(h+44);
    if (!count || count>128 || offset<52 || offset>unsigned(size) ||
        count*32>unsigned(size)-offset || fseek(file,offset,SEEK_SET)) return false;
    bool code=false, dynamic=false;
    for (unsigned i=0;i<count;++i) {
        if (fread(ph,1,sizeof ph,file)!=sizeof ph) return false;
        unsigned pos=le32(ph+4), bytes=le32(ph+16);
        if (!bytes) continue;
        if (pos>unsigned(size) || bytes>unsigned(size)-pos) return false;
        if (le32(ph)==1 && (le32(ph+24)&1) && bytes<=le32(ph+20)) code=true;
        if (le32(ph)==2 && bytes>=8) dynamic=true;
    }
    return code && dynamic;
}
inline bool library(const char* name) {
    FILE* file=fopen(name,"rb");
    if (!file) return false;
    bool ok=compatible(file,false);
    fclose(file);
    return ok;
}
inline bool layout(const std::string& root) {
    const char* names[] = {"/bin/HmiMain3D","/lib/libAppFramework.A.so","/lib/libCoreFramework.A.so"};
    for (unsigned i=0;i<3;++i) {
        std::string path=root+"/fs/sda0/opt/hmi/ID5"+names[i];
        FILE* file=fopen(path.c_str(),"rb");
        if (!file) return false;
        bool ok=compatible(file,i==0);
        fclose(file);
        if (!ok) return false;
    }
    return true;
}
}
inline bool npmApprovedHmiProfile(const std::string& fingerprint) {
    return fingerprint.size()==64 && fingerprint.find_first_not_of("0123456789abcdef")==std::string::npos
        && npmprofile::layout("");
}
#endif
