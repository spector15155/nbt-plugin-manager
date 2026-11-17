// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_STORE_BASELINE_HPP
#define NBTPM_STORE_BASELINE_HPP
#include "engine.hpp"
#include "store_install_pins.hpp"
namespace npm {
const char* const previousStoreHashes[]={"404a6939f90acd3e57aa27887cc71cd46205afbc4fdf164395aeb401b0f21abd","f1ebeb58de1442dd86a4735d73453e51e8d9025b00c01db23de772efa9c10094","70e0afc8c96079e7258db2bb152c37a4d3eabe1210134021a8c6e5f8c1284b47","7c56b4137ef49dedcf090bae245f67cd1c6c2eb1a5f50ebabf42369daf2886f9","e596ad148c8dbd9143283739ed74b2e68397564e9367885f4e1d0dbfc2ea5945","778d21bd739daab647d7b7a668c1fa9e8e91fa6765cc298d86b6cfbe99899364","9944a35072fb8014ff6f99bf06d78d257a11267297622c643d9530c8a4fb2dc4","fbe45b572c0b09aa44898bde29dbd6f34ff02cac19f8f9dbb5639b647cf9f00b","40dc2a49ba6145e8f928514d3b5b56ce407ede15f38924f7dbb1f2c38424e8e9"};
inline std::string fixedStorePath(const Layout& l,unsigned i){
    need(i<9,"PM030","Unknown store file");
    return i<5?l.plugins+"/NpmManager/"+storeNames[i]:l.state+"/"+storeNames[i];
}
inline std::string verifiedStoreKit(const Layout& l){
    bool old=true,current=true;
    for(unsigned i=0;i<9;++i){
        std::string p=fixedStorePath(l,i);path(p);struct stat s=regular(p,2*1024*1024);
        need(s.st_uid==geteuid() && s.st_nlink==1 && !(s.st_mode&07022),"PM030","Unsafe store file");
        std::string digest=sha(p);old=old && digest==previousStoreHashes[i];current=current && digest==storeHashes[i];
    }
    need(old || current,"PM030","Store does not match a pinned old/new kit");
    return current?storeKitDigest:previousStoreHashes[8];
}
}
#endif
