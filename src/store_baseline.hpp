// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_STORE_BASELINE_HPP
#define NBTPM_STORE_BASELINE_HPP
#include "engine.hpp"
#include "store_install_pins.hpp"
#include "store_manifest.hpp"
namespace npm {
const char* const previousStoreHashes[]={"5e1c76788e4d2ed76b9178e43d1a778e653ad9efd908d127c657de98ee7593d0","f1ebeb58de1442dd86a4735d73453e51e8d9025b00c01db23de772efa9c10094","bb61afd73102eaaa311066d851938ea3de08a12783d6aee01dc74349d2ea1218","f5a7b7f512914b4e2ae3875a0239bd1c13a1fe5921ff124944435cfa5f0d18fe","e596ad148c8dbd9143283739ed74b2e68397564e9367885f4e1d0dbfc2ea5945","778d21bd739daab647d7b7a668c1fa9e8e91fa6765cc298d86b6cfbe99899364","9944a35072fb8014ff6f99bf06d78d257a11267297622c643d9530c8a4fb2dc4","fbe45b572c0b09aa44898bde29dbd6f34ff02cac19f8f9dbb5639b647cf9f00b","23c486a6458ed0463fc752df8f4d71fa60b3d72fd19c866743ce7388bcf34617"};
inline std::string fixedStorePath(const Layout& l,unsigned i){
    need(i<9,"PM030","Unknown store file");
    return i<5?l.plugins+"/NpmManager/"+storeNames[i]:l.state+"/"+storeNames[i];
}
inline std::string verifiedStoreKit(const Layout& l){
    bool old=true,current=true;
    for(unsigned i=0;i<9;++i){
        std::string p=fixedStorePath(l,i);path(p);struct stat s=regular(p,2*1024*1024);
        need(s.st_uid==geteuid() && s.st_nlink==1 && !(s.st_mode&07022),"PM030","Unsafe store file");
        std::string digest=storeFileDigest(p,i);old=old && digest==previousStoreHashes[i];current=current && digest==storeHashes[i];
    }
    need(old || current,"PM030","Store does not match a pinned old/new kit");
    return current?storeKitDigest:previousStoreHashes[8];
}
}
#endif
