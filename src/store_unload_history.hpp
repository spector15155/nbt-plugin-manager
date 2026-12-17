// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_STORE_UNLOAD_HISTORY_HPP
#define NBTPM_STORE_UNLOAD_HISTORY_HPP
#include "store_baseline.hpp"
namespace npm {
// A runtime-only test cannot affect an already later, positively unmapped HMI.
// Keep every original marker: the live-unload test remains permanently single-use.
inline std::string unloadHistoryText(const std::string& file,unsigned limit){
    path(file);struct stat s=regular(file,limit);
    need(s.st_uid==geteuid() && s.st_nlink==1 && (s.st_mode&07777)==0600,"PM029","Untrusted unload history metadata");
    return read(file,limit);
}
inline bool historicalUnload(const Layout& l,const std::string& fp,uint64_t currentStarted){
    std::string attempt=l.settingsRoot.file("store-unload-attempt"),ack=l.settingsRoot.file("store-unload-ack"),result=l.settingsRoot.file("store-unload-result");
    path(attempt);path(ack);path(result);
    if(!exists(attempt)){need(!exists(ack)&&!exists(result),"PM029","Orphan unload history requires review");return false;}
    std::string raw=unloadHistoryText(attempt,1024),magic,recordedFp,kit,library,extra;unsigned oldPid=0;uint64_t oldStarted=0;
    std::istringstream in(raw);need(bool(in>>magic>>recordedFp>>kit>>library>>oldPid>>oldStarted)&&!(in>>extra),"PM029","Incomplete unload history; export its journal");
    std::ostringstream canonical;canonical<<magic<<"\n"<<recordedFp<<"\n"<<kit<<"\n"<<library<<"\n"<<oldPid<<"\n"<<oldStarted<<"\n";
    need(raw==canonical.str()&&magic=="NBTPM-STORE-UNLOAD-1"&&recordedFp==fp&&oldPid>0&&oldPid<=2147483647U&&oldStarted>0,"PM029","Unrecognized unload history identity");
    // Keep the exact pre-upgrade journal recorded on this HU even though the
    // installed predecessor has since changed. No payload is approved by this
    // pair: all nine installed files and the later unmapped HMI are still checked.
    bool earlier=kit=="40dc2a49ba6145e8f928514d3b5b56ce407ede15f38924f7dbb1f2c38424e8e9"&&
                 library=="404a6939f90acd3e57aa27887cc71cd46205afbc4fdf164395aeb401b0f21abd";
    need((kit==previousStoreHashes[8]&&library==previousStoreHashes[0])||(kit==recentStoreHashes[8]&&library==recentStoreHashes[0])||(kit==release018StoreHashes[8]&&library==release018StoreHashes[0])||(kit==release019StoreHashes[8]&&library==release019StoreHashes[0])||(kit==release0110StoreHashes[8]&&library==release0110StoreHashes[0])||(kit==release0111StoreHashes[8]&&library==release0111StoreHashes[0])||(kit==release0112StoreHashes[8]&&library==release0112StoreHashes[0])||(kit==storeKitDigest&&library==storeHashes[0])||earlier,"PM029","Unload history does not match a reviewed store");
    need(currentStarted>oldStarted,"PM029","Unload test belongs to this or a newer HMI instance. Restart HMI normally, leave the store closed, and review again");
    if(exists(ack))need(unloadHistoryText(ack,128)=="NBTPM-STORE-UNLOAD-ACK-1\n","PM029","Invalid unload acknowledgement history");
    if(exists(result)){
        need(exists(ack),"PM029","Unload result has no acknowledgement");
        std::string data=unloadHistoryText(result,256),header,status;unsigned samples=0,seconds=0;
        std::istringstream r(data);need(bool(r>>header>>status>>samples>>seconds)&&!(r>>extra),"PM029","Incomplete unload observation history");
        std::ostringstream exact;exact<<header<<"\n"<<status<<"\n"<<samples<<"\n"<<seconds<<"\n";
        need(data==exact.str()&&header=="NBTPM-STORE-UNLOAD-RESULT-1"&&(status=="unmapped"||status=="still_mapped"||status=="unconfirmed")&&samples<=1000&&seconds<=120,"PM029","Invalid unload observation history");
    }
    return true;
}
}
#endif
