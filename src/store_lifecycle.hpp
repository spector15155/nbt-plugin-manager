// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_STORE_LIFECYCLE_HPP
#define NBTPM_STORE_LIFECYCLE_HPP
#include "store_baseline.hpp"
#include "store_autostart.hpp"
#include "volume.hpp"
#include "../hmi/approved_profiles.hpp"
#ifdef __QNX__
#include <spawn.h>
#include <sys/wait.h>
extern char** environ;
#endif
#include "agent_entry.hpp"
namespace npm {
inline std::string storeReceiptArtifacts(const Layout& l,const std::string& operation,const std::string& kit){
    need(operation.size()==32 && operation.find_first_not_of("0123456789abcdef")==std::string::npos && hex(kit),"PM036","Invalid receipt identity");
    verifiedStoreKit(l);
    std::string transaction=l.root+"/fs/sda0/opt/nbtpm-store-"+operation,history=l.settings()+"/store-install-"+kit.substr(0,16);
    path(transaction);path(history);
    std::string historyState=exists(history)?"present":"absent";
    if(exists(history)){
        struct stat st;need(lstat(history.c_str(),&st)==0 && S_ISDIR(st.st_mode) && st.st_uid==geteuid() && (st.st_mode&07777)==0700,"PM036","Unsafe receipt history");
        std::vector<std::string> names=entries(history),allowed;const char* phases[]={"preparing","prepared","publishing","files-installed","trial-issued","load-intent"};
        for(unsigned i=0;i<6;++i)allowed.push_back(phases[i]);
        const char* previous[]={"previous-boot-trial","previous-boot-attempt","previous-hmi-attempt"};for(unsigned i=0;i<3;++i)allowed.push_back(previous[i]);
        const char* retired[]={"previous-store-autostart","previous-store-autostart-attempt"};
        for(unsigned i=0;i<2;++i){allowed.push_back(retired[i]);if(exists(history+"/"+retired[i]))privateStoreText(history+"/"+retired[i]);}
        bool complete=true;for(size_t i=0;i<names.size();++i)if(std::find(allowed.begin(),allowed.end(),names[i])==allowed.end())complete=false;
        std::string owner;
        for(unsigned i=0;i<6 && complete;++i){
            std::string file=history+"/"+phases[i];if(!exists(file)){complete=false;break;}
            std::string raw=privateStoreText(file,512),magic,recordedOperation,recordedKit,extra;std::istringstream input(raw);
            if(!(input>>magic>>recordedOperation>>recordedKit)||input>>extra||magic!="NBTPM-STORE-INSTALL-1"||recordedOperation.size()!=32||recordedOperation.find_first_not_of("0123456789abcdef")!=std::string::npos||recordedKit!=kit||raw!=magic+"\n"+recordedOperation+"\n"+kit+"\n"||(!owner.empty()&&owner!=recordedOperation))complete=false;
            owner=recordedOperation;
        }
        if(complete && owner!=operation)historyState="complete_other_"+owner;
    }
    return "NBTPM-STORE-ARTIFACTS-1\noperation="+operation+"\nkit="+kit+"\ntx="+(exists(transaction)?"present":"absent")+"\nhistory="+historyState+"\nEND-NBTPM-STORE-ARTIFACTS\n";
}
inline void storeLifecycleMount(const Layout& l,bool writable){
#ifdef __QNX__
    char* args[]={(char*)"/bin/mount",writable?(char*)"-uw":(char*)"-ur",(char*)"/fs/sda0",0};
    pid_t child;need(posix_spawn(&child,args[0],0,0,args,environ)==0,"PM036","Cannot start application remount");
    int status=0;pid_t result;do{result=waitpid(child,&status,0);}while(result<0 && errno==EINTR);
    need(result==child && WIFEXITED(status),"PM036","Application remount completion unknown");
#endif
    confirmApplicationVolume(l.root+"/fs/sda0",!writable);
}
class StoreLifecycle {
public:
    typedef uint64_t (*Inactive)(unsigned,uint64_t,uint64_t,uint64_t);
private:
    Layout l;std::string operation,fp,kit,folder,journal;unsigned pid;Inactive inactive;
    std::string state(const char* name)const{return l.settingsRoot.file(name);}
    void owned(const std::string& file,unsigned limit=2*1024*1024)const{
        path(file);struct stat s=regular(file,limit);
        need(s.st_uid==geteuid() && s.st_nlink==1 && !(s.st_mode&07022),"PM036","Unsafe store file: "+file);
    }
    void clear(bool removing=false)const{
        const char* stop[]={"volume-uncertain","registered-start.next-checkpoint","hmi-disabled"};
        for(unsigned i=0;i<(removing?2u:3u);++i)need(!exists(state(stop[i])),"PM036","Unresolved store state: "+std::string(stop[i]));
        need(!exists(l.state+"/pending") && !exists(l.state+"-plugin.lock") && !exists(parent(l.settings())+"/nbtpm-bootstrap.lock"),"PM036","Pending HU transaction");
        confirmApplicationVolume(l.root+"/fs/sda0",true);
    }
    void begin(const char* action){
        path(journal);need(!exists(journal) && mkdir(journal.c_str(),0700)==0,"PM036","Lifecycle operation already exists");
        writeNew(journal+"/intent","NBTPM-STORE-LIFECYCLE-1\n"+operation+"\n"+action+"\n"+fp+"\n"+kit+"\n");sync();
    }
    void finish(const char* action){writeNew(journal+"/complete",std::string(action)+"\n");sync();}
    void manifest(const std::string& canonical,bool enabled){
        std::string target=folder+"/NpmManager.manifest",data=canonical;
        const std::string no="<autoStart>no</autoStart>";
        if(enabled)data.replace(data.find(no),no.size(),"<autoStart>yes</autoStart>");
        std::string temporary=folder+"/.nbtpm-autostart-"+operation;
        writeNew(state("volume-uncertain"),"store-lifecycle "+operation+"\n");sync();
        try{
            storeLifecycleMount(l,true);owned(target,4096);
            need(canonicalStoreManifest(read(target,4096))==canonical,"PM036","Store manifest changed before publication");
            writeNew(temporary,data,0644);need(fileRename(temporary,target)==0,"PM036","Cannot publish autostart setting");sync();
            need(read(target,4096)==data,"PM036","Autostart manifest verification failed");storeLifecycleMount(l,false);
        }catch(...){try{storeLifecycleMount(l,false);}catch(...){}throw;}
        need(unlink(state("volume-uncertain").c_str())==0,"PM036","Read-only state not confirmed");sync();
    }
    void retire(const char* name){
        std::string source=state(name);path(source);
        if(exists(source)){owned(source,65536);need(fileRename(source,journal+"/"+name)==0,"PM036","Cannot retain store state");}
    }
public:
    StoreLifecycle(const Layout& layout,const std::string& id,unsigned process,Inactive check):l(layout),operation(id),pid(process),inactive(check){
        need(id.size()==32 && id.find_first_not_of("0123456789abcdef")==std::string::npos,"PM036","Invalid lifecycle operation");
        fp=storeJournalIdentity(l);
#ifndef NBTPM_HOST
        need(geteuid()==0 && npmApprovedHmiProfile(fp),"PM036","Unsupported HU firmware");
#endif
        folder=l.plugins+"/NpmManager";kit=verifiedStoreKit(l);journal=l.settings()+"/store-lifecycle-"+operation;
    }
    // The HMI manifest is a shared entry point. Only the Store grant opens the UI.
    void agentEntry(bool enabled){
        OperationLock lock(l.settingsRoot);clear();
        need(verifiedStoreKit(l)==kit,"PM036","Installed store changed");
        if(exists(state("store-autostart")))return;
        if(enabled)need(kit==storeKitDigest,"PM036","Update Store to support agent-only startup.");
        std::string data=read(folder+"/NpmManager.manifest",4096);
        std::string canonical=canonicalStoreManifest(data);
        if((data!=canonical)!=enabled)manifest(canonical,enabled);
    }
    std::string setAutostart(bool enabled){
        OperationLock lock(l.settingsRoot);clear();
        need(verifiedStoreKit(l)==kit,"PM036","Installed store changed");
        if(enabled)need(kit==storeKitDigest,"PM036","Install / update the store from this APK before enabling autostart");
        std::string file=folder+"/NpmManager.manifest",canonical=canonicalStoreManifest(read(file,4096));
        std::string grant=state("store-autostart");
        if(exists(grant))privateStoreText(grant);
        if(exists(state("store-autostart-attempt")))privateStoreText(state("store-autostart-attempt"));
        if(enabled && exists(grant)){
            std::string existing=privateStoreText(grant);
            need(existing.find("NBTPM-STORE-AUTOSTART-1\n"+fp+"\n"+sha(folder+"/libNpmManager.so")+"\n"+shaBytes(canonical)+"\n")==0 && read(file,4096).find("<autoStart>yes</autoStart>")!=std::string::npos,"PM036","Existing autostart permission differs; disable it first");
            return "already_enabled";
        }
        bool keepAgent=sharedAgentEntry(l) && kit==storeKitDigest;
        if(!enabled && !exists(grant) && (read(file,4096)!=canonical)==keepAgent)return "already_disabled";
        begin(enabled?"enable":"disable");writeNew(journal+"/previous-manifest",read(file,4096));
        if(enabled){
            writeNew(grant,"NBTPM-STORE-AUTOSTART-1\n"+fp+"\n"+sha(folder+"/libNpmManager.so")+"\n"+shaBytes(canonical)+"\n"+operation+"\n");sync();
            manifest(canonical,true);
        }else{manifest(canonical,keepAgent);retire("store-autostart");retire("store-autostart-attempt");}
        finish(enabled?"enable":"disable");return "complete";
    }
    uint64_t checkRemoval()const{
        clear(true);need(pid && inactive,"PM036","HMI identity required for removal");
        need(verifiedStoreKit(l)==kit,"PM036","Installed store changed");
        std::string manifest=read(folder+"/NpmManager.manifest",4096);
        need(!sharedAgentEntry(l),"PM036","Update the Bluetooth agent to separate its startup entry before removing Store.");
        // The entire verified manifest is detached together with the library.
        // Archive the Store grant with the transaction, never toggle it before removal.
        if(exists(state("store-autostart")))privateStoreText(state("store-autostart"));
        if(exists(state("store-autostart-attempt")))privateStoreText(state("store-autostart-attempt"));
        std::vector<std::string> expected;for(unsigned i=0;i<5;++i)expected.push_back(storeNames[i]);std::sort(expected.begin(),expected.end());
        need(entries(folder)==expected,"PM036","Unexpected files in the store folder");
        struct stat library=regular(folder+"/libNpmManager.so");uint64_t started=inactive(pid,0,library.st_dev,library.st_ino);
        need(started,"PM036","Switch to a standard iDrive screen and try Remove again");
        return started;
    }
    void remove(){
        OperationLock lock(l.settingsRoot);
        uint64_t started=checkRemoval();
        struct stat library=regular(folder+"/libNpmManager.so");
        begin("remove");std::string pluginBackup=l.root+"/fs/sda0/opt/nbtpm-removed-"+operation+"-plugin",helperBackup=l.root+"/fs/sda0/opt/nbtpm-removed-"+operation+"-helper";
        path(pluginBackup);path(helperBackup);need(!exists(pluginBackup)&&!exists(helperBackup),"PM036","Removal destination already exists");
        writeNew(state("volume-uncertain"),"store-remove "+operation+"\n");sync();
        try{
            storeLifecycleMount(l,true);need(verifiedStoreKit(l)==kit && inactive(pid,started,library.st_dev,library.st_ino)==started,"PM036","HMI or store changed before removal");
            need(fileRename(folder,pluginBackup)==0,"PM036","Cannot detach store UI files");sync();
            need(inactive(pid,started,library.st_dev,library.st_ino)==started,"PM036","HMI changed during removal");
            need(fileRename(l.state,helperBackup)==0,"PM036","Cannot detach store helper files");sync();
            // Only the nine verified program files are deleted. Other metadata
            // in the helper directory stays in the detached archive.
            for(unsigned i=0;i<9;++i){std::string file=(i<5?pluginBackup:helperBackup)+"/"+storeNames[i];owned(file);
                need(storeFileDigest(file,i)==storeHashesForKit(kit)[i],"PM036","Detached store file changed");
                need(unlink(file.c_str())==0,"PM036","Cannot delete detached store file");}
            need(rmdir(pluginBackup.c_str())==0,"PM036","Store folder cleanup incomplete");
            if(entries(helperBackup).empty())need(rmdir(helperBackup.c_str())==0,"PM036","Helper folder cleanup incomplete");
            sync();storeLifecycleMount(l,false);
        }catch(...){try{storeLifecycleMount(l,false);}catch(...){}throw;}
        const char* markers[]={"store-autostart","store-autostart-attempt","boot-trial","boot-attempt","hmi-attempt","hmi-arm","hmi-disabled","device.conf","registered-start-attempt","store-install-attempt","store-unload-attempt","store-unload-ack","store-unload-result"};
        for(unsigned i=0;i<sizeof(markers)/sizeof(markers[0]);++i)retire(markers[i]);
        std::vector<std::string> histories=entries(l.settings());
        for(size_t i=0;i<histories.size();++i)if(histories[i].substr(0,14)=="store-install-" || histories[i].substr(0,20)=="store-start-session-"){
            std::string source=l.settings()+"/"+histories[i];path(source,true);struct stat s;
            need(lstat(source.c_str(),&s)==0 && S_ISDIR(s.st_mode) && s.st_uid==geteuid() && (s.st_mode&07777)==0700,"PM036","Unsafe store history directory");
            need(fileRename(source,journal+"/"+histories[i])==0,"PM036","Cannot retain store installation history");
        }
        need(unlink(state("volume-uncertain").c_str())==0,"PM036","Removal state could not be finalized");finish("remove");
    }
    const std::string& installedKit()const{return kit;}
};

inline std::string readStoreAutostart(const Layout& l){
    std::string kit,status="unknown";
    try{
        kit=verifiedStoreKit(l);
        std::string manifest=read(fixedStorePath(l,1),4096);
        std::string canonical=canonicalStoreManifest(manifest);
        std::string grant=l.settingsRoot.file("store-autostart");
        if(!exists(l.settingsRoot.file("volume-uncertain"))){
            if(!exists(grant) && (manifest==canonical || sharedAgentEntry(l)))status="off";
            if(manifest!=canonical && exists(grant)){
                const char* const* files=storeHashesForKit(kit);
                std::string prefix="NBTPM-STORE-AUTOSTART-1\n"+storeJournalIdentity(l)+"\n"+files[0]+"\n"+files[1]+"\n";
                std::string saved=privateStoreText(grant);
                if(saved.size()==prefix.size()+33 && saved.compare(0,prefix.size(),prefix)==0 &&
                   saved.find_first_not_of("0123456789abcdef",prefix.size())==saved.size()-1 &&
                   saved[saved.size()-1]=='\n')status="on";
            }
        }
    }catch(const std::exception&){}
    return "NBTPM-STORE-AUTOSTART-STATUS-1\n"+kit+"\n"+status+"\nEND-NBTPM-STORE-AUTOSTART-STATUS\n";
}

inline std::string confirmedStoreLifecycle(const Layout& l,const std::string& operation,const std::string& action){
    need(operation.size()==32 && operation.find_first_not_of("0123456789abcdef")==std::string::npos &&
         (action=="enable" || action=="disable" || action=="remove"),"PM036","Invalid lifecycle receipt identity");
    const std::string journal=l.settings()+"/store-lifecycle-"+operation;
    const std::string prefix="NBTPM-STORE-LIFECYCLE-1\n"+operation+"\n"+action+"\n"+storeJournalIdentity(l)+"\n";
    const std::string intent=privateStoreText(journal+"/intent",512);
    need(intent.size()==prefix.size()+65 && intent.compare(0,prefix.size(),prefix)==0 && intent[intent.size()-1]=='\n' &&
         privateStoreText(journal+"/complete",64)==action+"\n","PM036","Exact lifecycle completion record is unavailable");
    const std::string kit=intent.substr(prefix.size(),64);storeHashesForKit(kit);
    confirmApplicationVolume(l.root+"/fs/sda0",true);
    need(!exists(l.settingsRoot.file("volume-uncertain")),"PM036","HU volume state is unresolved");
    if(action=="remove"){
        for(unsigned i=0;i<9;++i){std::string file=fixedStorePath(l,i);path(file);need(!exists(file),"PM036","Store files are still present");}
        need(!exists(l.settingsRoot.file("store-autostart")),"PM036","Store autostart is still configured");
    }else{
        need(verifiedStoreKit(l)==kit,"PM036","Installed store changed");
        std::string manifest=read(fixedStorePath(l,1),4096);
        std::string canonical=canonicalStoreManifest(manifest),grant=l.settingsRoot.file("store-autostart");
        if(action=="enable"){
            std::string expected="NBTPM-STORE-AUTOSTART-1\n"+storeJournalIdentity(l)+"\n"+sha(l.plugins+"/NpmManager/libNpmManager.so")+"\n"+shaBytes(canonical)+"\n"+operation+"\n";
            need(privateStoreText(grant)==expected && manifest!=canonical,"PM036","Store autostart is not enabled by this operation");
        }else need((manifest==canonical || sharedAgentEntry(l)) && !exists(grant),"PM036","Store autostart is still configured");
    }
    return kit;
}
}
#endif
