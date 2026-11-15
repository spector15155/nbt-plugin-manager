// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_STORE_BASELINE_HPP
#define NBTPM_STORE_BASELINE_HPP
#include "engine.hpp"
#include "store_install_pins.hpp"
namespace npm {
const char* const previousStoreHashes[]={"4d37427d55d0787cc80a1dc57e0fa47c90851c673d02f2cccb25561293b5f40b",
          "f1ebeb58de1442dd86a4735d73453e51e8d9025b00c01db23de772efa9c10094",
          "0240cf5d7b7ed6a54f9daa44182a531458e244d799536588e77f3a9b82803c6d",
          "6e36f79a496d22c1449cf91ef4f92a6f96b2777306eccaa1c4f7ef8129b41562",
          "1c6a6feb00be25e3842e6ea67ffea2ed35428e4103cf79ac36aa7480b3e9e654",
          "9b6c81c96b362600f1f8ba178dd522506d6359ecd448bba94cae4e090d1eb730",
          "9944a35072fb8014ff6f99bf06d78d257a11267297622c643d9530c8a4fb2dc4",
          "fbe45b572c0b09aa44898bde29dbd6f34ff02cac19f8f9dbb5639b647cf9f00b",
          "5ce4fa876be10691126ea097bc2c411e666e92ba2e06980d94f4cd1f4eee2340"};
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
