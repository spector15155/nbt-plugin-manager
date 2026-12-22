// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_STORE_SESSION_START_HPP
#define NBTPM_STORE_SESSION_START_HPP
#include "store_install.hpp"
namespace npm {
// Explicit, once per cold HMI instance, for this exact compiled kit only.
// No file installation, remount, automatic restart or same-session retry.
class StoreSessionStart {
    // Check a live mapping before restart and its absence after unload.
    StoreInstall::Inactive mapped;
    bool unloaded;
    Layout l;unsigned pid;StoreInstall::Inactive inactive;uint64_t started;
    std::string liveFirmware,fp,operation,history,checkpoint,attempt,arm;long issued;OperationLock* lock;bool begun,renewed,handed;
    StoreSessionStart(const StoreSessionStart&);StoreSessionStart& operator=(const StoreSessionStart&);
    std::string state(const char* name)const{return l.settingsRoot.file(name);}
    std::string text(const std::string& path,unsigned limit=4096)const{
        struct stat s=regular(path,limit);need(s.st_uid==geteuid() && s.st_nlink==1 && (s.st_mode&07777)==0600,"PM035","Untrusted session-start state");return read(path,limit);
    }
    void absent(const std::string& p)const{path(p);need(!exists(p),"PM035","Unresolved start state: "+p);}
    void installed()const{
        if(!mapped)need(!exists(state("store-autostart")),"PM035","Disable store autostart before a separate one-time trial");
        for(unsigned i=0;i<9;++i){std::string p=i<5?l.plugins+"/NpmManager/"+storeNames[i]:l.state+"/"+storeNames[i];struct stat s=regular(p,2*1024*1024);
            need(s.st_uid==geteuid() && s.st_nlink==1 && !(s.st_mode&07022) && storeFileDigest(p,i)==storeHashes[i],"PM035","Only the exact current store build may start");}
        need(deviceFingerprint(l)==liveFirmware && text(l.configPath())=="NBTPM-DEVICE-1 "+fp+" deny-local-packages\n","PM035","Firmware or profile changed");
    }
    void stopped()const{
        const char* names[]={"hmi-disabled","volume-uncertain","registered-start.next-checkpoint"};
        for(unsigned i=0;i<3;++i)absent(state(names[i]));
        historicalUnload(l,fp,started);
        absent(l.state+"/pending");absent(l.state+"-plugin.lock");absent(parent(l.settings())+"/nbtpm-bootstrap.lock");
        std::vector<std::string> mounts=entries(l.root+"/mnt");for(size_t i=0;i<mounts.size();++i)if(mounts[i].substr(0,5)=="umass")absent(l.root+"/mnt/"+mounts[i]+"/NBT_SAFE_MODE");
        confirmApplicationVolume(l.root+"/fs/sda0",true);
    }
    void process(){struct stat s=regular(l.plugins+"/NpmManager/libNpmManager.so");uint64_t value=(mapped&&!unloaded?mapped:inactive)(pid,started,s.st_dev,s.st_ino);need(value && (!started || started==value),"PM035","HMI changed");started=value;}
    void oldState()const{
        need(text(state("boot-attempt"),256)==checkpoint,"PM035","Checkpoint changed");
        need(text(state("boot-trial"),256)==fp+"\n"+storeHashes[1]+"\n"+storeHashes[0]+"\n","PM035","Trial identity changed");
        if(attempt.empty())absent(state("hmi-attempt"));else need(text(state("hmi-attempt"),256)==attempt,"PM035","Native attempt changed");
        if(arm.empty())absent(state("hmi-arm"));else need(text(state("hmi-arm"),256)==arm,"PM035","Reserved arm changed");
    }
    void journal(const char* name){writeNew(history+"/"+name,"NBTPM-STORE-SESSION-1\n"+operation+"\n"+storeKitDigest+"\n");sync();}
public:
    StoreSessionStart(const Layout& layout,const std::string& id,unsigned processId,StoreInstall::Inactive check,StoreInstall::Inactive running=0):mapped(running),unloaded(false),l(layout),pid(processId),inactive(check),started(0),operation(id),issued(0),lock(0),begun(false),renewed(false),handed(false){
        need(id.size()==32 && id.find_first_not_of("0123456789abcdef")==std::string::npos && pid && check,"PM035","Invalid start identity");liveFirmware=deviceFingerprint(l);fp=storeJournalIdentity(l);
#ifndef NBTPM_HOST
        need(npmApprovedHmiProfile(fp),"PM035","Incompatible HMI binaries");
#endif
        installed();process();stopped();checkpoint=text(state("boot-attempt"),256);
        std::istringstream in(checkpoint);std::string magic,fingerprint,extra;
        need(bool(in>>magic>>fingerprint>>issued) && !(in>>extra) && magic=="NBTPM-BOOT-ATTEMPT-1" && fingerprint==fp && issued>0 && issued<=2147483647L,"PM035","Invalid previous checkpoint");
        time_t now=time(0);
        if(!mapped)need(started/1000000000ULL>uint64_t(issued)+1 && now>0 && uint64_t(now)>uint64_t(issued)+60,"PM035","Wait for the previous permission to expire, then restart HMI normally before a separate manual trial");
        if(exists(state("hmi-attempt"))){attempt=text(state("hmi-attempt"),256);need(attempt==fp+"\n","PM035","Invalid native attempt");}
        if(mapped)need(!attempt.empty() && !exists(state("hmi-arm")),"PM035","Restart requires a confirmed running Store with no pending start");
        if(exists(state("hmi-arm"))){arm=text(state("hmi-arm"),256);std::ostringstream expected;expected<<"NBTPM-HMI-1 "<<fp<<" "<<issued<<"\n";need(arm==expected.str() && attempt.empty(),"PM035","Unknown reserved trial");}
        need(!attempt.empty() || !arm.empty(),"PM035","Prior trial evidence is incomplete");oldState();
        std::ostringstream name;if(mapped)name<<"store-restart-"<<operation;else name<<"store-start-session-"<<started;history=l.settings()+"/"+name.str();absent(history);
    }
    ~StoreSessionStart(){delete lock;}
    void begin(){need(!begun,"PM035","No repeated session start");lock=new OperationLock(l.settingsRoot);stopped();installed();process();oldState();absent(history);
        need(mkdir(history.c_str(),0700)==0,"PM035","Cannot reserve this HMI trial");
        std::ostringstream identity;identity<<"NBTPM-STORE-SESSION-1\npid="<<pid<<"\nstart_ns="<<started<<"\noperation="<<operation<<"\nkit="<<storeKitDigest<<"\n";
        writeNew(history+"/identity",identity.str());journal("attempt");begun=true;}
    void beforeUnload(){need(begun && !renewed,"PM035","Invalid unload boundary");stopped();installed();process();oldState();}
    void afterUnload(){unloaded=true;beforeUnload();
        writeNew(history+"/previous-boot-attempt",checkpoint);
        if(!attempt.empty())writeNew(history+"/previous-hmi-attempt",attempt);
        if(!arm.empty())writeNew(history+"/previous-hmi-arm",arm);
        sync();
        need(fileRename(state("boot-attempt"),history+"/retired-boot-attempt")==0,"PM035","Cannot retain previous checkpoint");
        if(!attempt.empty())need(fileRename(state("hmi-attempt"),history+"/retired-hmi-attempt")==0,"PM035","Cannot retain previous attempt");
        if(!arm.empty())need(fileRename(state("hmi-arm"),history+"/retired-hmi-arm")==0,"PM035","Cannot retain previous arm");
        long now=(long)time(0);need((now>issued || (mapped && now==issued)) && now<=2147483647L,"PM035","Invalid current clock");std::ostringstream boot,next;
        boot<<"NBTPM-BOOT-ATTEMPT-1 "<<fp<<" "<<now<<"\n";next<<"NBTPM-HMI-1 "<<fp<<" "<<now<<"\n";
        writeNew(state("boot-attempt"),boot.str());sync();writeNew(state("hmi-arm"),next.str());sync();journal("permission-issued");renewed=true;}
    void handoff(){need(renewed && !handed && lock,"PM035","No verified manual start permission");stopped();installed();process();
        need(npmguard::ready(l,true,(long)time(0)),"PM035","Manual permission expired or consumed");journal("load-intent");lock->releaseChecked();handed=true;}
};
}
#endif
