// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_STORE_BASELINE_HPP
#define NBTPM_STORE_BASELINE_HPP
#include "engine.hpp"
#include "store_install_pins.hpp"
namespace npm {
const char* const previousStoreHashes[]={"be1a27dd262910baaadf3dc263f3f793d420dd32868896ca62af32f8f2ba89a9",
          "f1ebeb58de1442dd86a4735d73453e51e8d9025b00c01db23de772efa9c10094",
          "f15a322fff265f819fd55222d0363ae1a7d6a3a87e39bdc4e2a66aba772a2814",
          "7c56b4137ef49dedcf090bae245f67cd1c6c2eb1a5f50ebabf42369daf2886f9",
          "e596ad148c8dbd9143283739ed74b2e68397564e9367885f4e1d0dbfc2ea5945",
          "8fab68d568524bcd1378f8ab976ea1381ebf830734d8404e7cbfb9a83f86811e",
          "9944a35072fb8014ff6f99bf06d78d257a11267297622c643d9530c8a4fb2dc4",
          "fbe45b572c0b09aa44898bde29dbd6f34ff02cac19f8f9dbb5639b647cf9f00b",
          "77f984ac57564ab078f85c62b7c0369e9de40ff21ad4ecfba69c0a9724551c07"};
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
