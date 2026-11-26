// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_STORE_AUTOSTART_HPP
#define NBTPM_STORE_AUTOSTART_HPP
#include "engine.hpp"
#include "operation_lock.hpp"
#include "store_manifest.hpp"
#include <openssl/rand.h>
#include <stdint.h>
namespace npm {
inline std::string storeBootSession(const Layout& l){
    std::string file=l.root+"/dev/shmem/nbtpm-store-boot";path(file);
    unsigned char random[16];need(RAND_bytes(random,sizeof(random))==1,"PM036","Cannot create boot identity");
    const char digits[]="0123456789abcdef";std::string token;for(unsigned i=0;i<sizeof(random);++i){token+=digits[random[i]>>4];token+=digits[random[i]&15];}
    std::string frame="NBTPM-STORE-BOOT-1\n"+token+"\n";
    int fd=open(file.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NONBLOCK,0600);
    if(fd>=0){ssize_t count=::write(fd,frame.data(),frame.size());int result=close(fd);need(count==(ssize_t)frame.size()&&result==0,"PM036","Cannot persist volatile boot identity");return token;}
    need(errno==EEXIST,"PM036","Cannot access volatile boot identity");
    fd=open(file.c_str(),O_RDONLY|O_NONBLOCK);need(fd>=0,"PM036","Cannot read volatile boot identity");
    struct stat st;bool metadata=fstat(fd,&st)==0 && st.st_uid==geteuid() && (st.st_mode&07777)==0600 && st.st_size>0 && st.st_size<=128;
    bool regular=metadata && S_ISREG(st.st_mode) && st.st_nlink==1;
#ifdef __QNX__
    regular=regular || (metadata && S_TYPEISSHM(&st));
#endif
    if(!regular){close(fd);throw Error("PM036","Unsafe volatile boot identity");}
    char bytes[129];ssize_t count=::read(fd,bytes,128);close(fd);need(count>0 && count==st.st_size,"PM036","Incomplete volatile boot identity");
    std::string saved(bytes,(size_t)count),magic,value,extra;std::istringstream input(saved);
    need(bool(input>>magic>>value)&&!(input>>extra)&&magic=="NBTPM-STORE-BOOT-1"&&value.size()==32&&value.find_first_not_of("0123456789abcdef")==std::string::npos&&saved==magic+"\n"+value+"\n","PM036","Invalid volatile boot identity");return value;
}
inline std::string privateStoreText(const std::string& file,unsigned limit=4096){
    path(file);struct stat st=regular(file,limit);
    need(st.st_uid==geteuid() && st.st_nlink==1 && (st.st_mode&07777)==0600,"PM036","Unsafe store state: "+file);
    return read(file,limit);
}
inline bool acquireStoreAutostart(const Layout& l,const std::string& fp,const std::string& boot,unsigned pid,uint64_t started){
    need(boot.size()==32 && boot.find_first_not_of("0123456789abcdef")==std::string::npos && pid && started,"PM036","Autostart process identity unavailable");
    const char* blockers[]={"hmi-disabled","volume-uncertain","registered-start.next-checkpoint"};
    for(unsigned i=0;i<3;++i)need(!exists(l.settingsRoot.file(blockers[i])),"PM036","Store autostart is blocked");
    need(!exists(l.state+"/pending") && !exists(l.state+"-plugin.lock"),"PM036","Plugin transaction is active");
    std::vector<std::string> mounts=entries(l.root+"/mnt");
    for(size_t i=0;i<mounts.size();++i)if(mounts[i].substr(0,5)=="umass")need(!exists(l.root+"/mnt/"+mounts[i]+"/NBT_SAFE_MODE"),"PM036","USB safe mode");
    OperationLock lock(l.settingsRoot);
    std::string grant=privateStoreText(l.settingsRoot.file("store-autostart"));
    std::istringstream in(grant);std::string magic,firmware,library,manifest,operation,extra;
    need(bool(in>>magic>>firmware>>library>>manifest>>operation) && !(in>>extra) && magic=="NBTPM-STORE-AUTOSTART-1" &&
         firmware==fp && hex(library) && hex(manifest) && operation.size()==32 && operation.find_first_not_of("0123456789abcdef")==std::string::npos,
         "PM036","Invalid store autostart permission");
    need(grant==magic+"\n"+firmware+"\n"+library+"\n"+manifest+"\n"+operation+"\n","PM036","Noncanonical autostart permission");
    std::string folder=l.plugins+"/NpmManager/",file=folder+"NpmManager.manifest";
    struct stat plugin=regular(folder+"libNpmManager.so",2*1024*1024),xml=regular(file,4096);
    need(plugin.st_uid==geteuid() && xml.st_uid==geteuid() && plugin.st_nlink==1 && xml.st_nlink==1 &&
         !(plugin.st_mode&07022) && !(xml.st_mode&07022),"PM036","Unsafe store files");
    need(sha(folder+"libNpmManager.so")==library && storeFileDigest(file,1)==manifest &&
         read(file,4096).find("<autoStart>yes</autoStart>")!=std::string::npos,"PM036","Autostart store identity changed");
    std::string attempt=l.settingsRoot.file("store-autostart-attempt"),grantHash=shaBytes(grant);
    if(exists(attempt)){
        std::istringstream old(privateStoreText(attempt));std::string header,oldGrant,oldBoot;uint64_t oldStarted=0;unsigned oldPid=0;
        need(bool(old>>header>>oldGrant>>oldBoot>>oldPid>>oldStarted) && !(old>>extra) && header=="NBTPM-STORE-AUTOSTART-ATTEMPT-1" &&
             hex(oldGrant) && oldBoot.size()==32 && oldBoot.find_first_not_of("0123456789abcdef")==std::string::npos && oldPid && oldStarted,"PM036","Invalid previous autostart attempt");
        need(oldGrant==grantHash && boot!=oldBoot,"PM036","Autostart already attempted in this HU boot; no HMI crash-loop retry");
        std::ostringstream archive;archive<<l.settings()<<"/store-autostart-retired-"<<oldBoot<<"-"<<oldPid;
        path(archive.str());need(!exists(archive.str()) && fileRename(attempt,archive.str())==0,"PM036","Cannot retain autostart history");
    }
    std::ostringstream record;record<<"NBTPM-STORE-AUTOSTART-ATTEMPT-1\n"<<grantHash<<"\n"<<boot<<"\n"<<pid<<"\n"<<started<<"\n";
    writeNew(attempt,record.str());sync();return true;
}
}
#endif
