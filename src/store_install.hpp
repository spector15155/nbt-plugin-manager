// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_STORE_INSTALL_HPP
#define NBTPM_STORE_INSTALL_HPP
#include "../hmi/start_guard.hpp"
#include "operation_lock.hpp"
#include "store_baseline.hpp"
#include "volume.hpp"
#ifdef __QNX__
#include <spawn.h>
#include <sys/wait.h>
extern char** environ;
#endif
namespace npm {
// A fixed old/new kit transaction. The inactive check is repeated before each
// lifecycle boundary. No active unload, arbitrary package, reset or replay.
class StoreInstall {
public:
    typedef uint64_t (*Inactive)(unsigned,uint64_t,uint64_t,uint64_t);
private:
    Layout l; unsigned pid; uint64_t started; Inactive inactive;
    OperationLock* lock;
    std::string operation, source, plugin, tx, history, fp;
    std::string oldState[3]; bool fresh, current, begun, published, handed;
    StoreInstall(const StoreInstall&); StoreInstall& operator=(const StoreInstall&);
    std::string state(const char* n) const { return l.settingsRoot.file(n); }
    std::string installed(unsigned i) const {
        return i<5?plugin+"/"+storeNames[i]:l.state+"/"+storeNames[i];
    }
    std::string uploaded(unsigned i) const { return source+"-"+storeNames[i]; }
    static void absent(const std::string& p){path(p);need(!exists(p),"PM029","Unresolved installation state: "+p);}
    static void directory(const std::string& p,mode_t mode){
        path(p,true);need(mkdir(p.c_str(),mode)==0,"PM029","Cannot create private installation directory: "+p);
    }
    static void trusted(const std::string& p,unsigned long limit){
        path(p);struct stat s=regular(p,limit);
        need(s.st_uid==geteuid() && s.st_nlink==1 && !(s.st_mode&07022),"PM029","Unsafe installation file: "+p);
    }
    std::string privateText(const std::string& p,unsigned limit) const {
        trusted(p,limit);struct stat s=regular(p,limit);need((s.st_mode&07777)==0600,"PM029","Expected private state");return read(p,limit);
    }
    void stopChecks() const {
        const char* stops[]={"hmi-disabled","volume-uncertain","hmi-arm"};
        for(unsigned i=0;i<3;++i)absent(state(stops[i]));
        absent(l.state+"/pending");absent(l.state+"-plugin.lock");
        absent(state("registered-start.next-checkpoint"));absent(state("store-unload-attempt"));
        absent(parent(l.settings())+"/nbtpm-bootstrap.lock");
        std::vector<std::string> mounts=entries(l.root+"/mnt");
        for(size_t i=0;i<mounts.size();++i)if(mounts[i].substr(0,5)=="umass")absent(l.root+"/mnt/"+mounts[i]+"/NBT_SAFE_MODE");
    }
    bool matchesNew() const {
        for(unsigned i=0;i<9;++i){if(!exists(installed(i)))return false;trusted(installed(i),2*1024*1024);if(sha(installed(i))!=storeHashes[i])return false;}return true;
    }
    void checkOld() const {
        for(unsigned i=0;i<9;++i){trusted(installed(i),2*1024*1024);need(sha(installed(i))==previousStoreHashes[i],"PM029","Only the reviewed 0.1.2 baseline can be upgraded");}
    }
    void processCheck(){
        uint64_t dev=0,ino=0;struct stat s;
        if(exists(plugin+"/libNpmManager.so")){s=regular(plugin+"/libNpmManager.so");dev=s.st_dev;ino=s.st_ino;}
        uint64_t observed=inactive(pid,started,dev,ino);need(observed!=0 && (!started || observed==started),"PM029","HMI changed; restart the operation without replaying a trial");started=observed;
    }
    void staged() const {
        for(unsigned i=0;i<9;++i){trusted(uploaded(i),2*1024*1024);need(sha(uploaded(i))==storeHashes[i],"PM029","Uploaded store differs from the APK-pinned kit");}
        need(read(uploaded(1),4096).find("<autoStart>no</autoStart>")!=std::string::npos,"PM029","Autostart must be off");
    }
    void mountApp(bool rw) const {
#ifdef __QNX__
        for(unsigned form=0;form<2;++form){
            char* separate[]={(char*)"/bin/mount",(char*)"-o",(char*)"remount",rw?(char*)"rw":(char*)"ro",(char*)"/fs/sda0",0};
            char* combined[]={(char*)"/bin/mount",(char*)"-o",rw?(char*)"remount,rw":(char*)"remount,ro",(char*)"/fs/sda0",0};
            char** args=form?combined:separate;
            pid_t child;need(posix_spawn(&child,args[0],0,0,args,environ)==0,"PM010","Cannot run fixed application remount");
            int result=0;pid_t got;do{got=waitpid(child,&result,0);}while(got<0 && errno==EINTR);
            need(got==child && WIFEXITED(result),"PM010","Remount completion unknown");
            struct statvfs flags;need(statvfs((l.root+"/fs/sda0").c_str(),&flags)==0,"PM010","Cannot inspect remount result");
            if(bool(flags.f_flag&ST_RDONLY)==!rw)return;
        }
        // The observed filesystem flags, not the utility exit code, are decisive.
#endif
        confirmApplicationVolume(l.root+"/fs/sda0",!rw);
    }
    void journal(const char* phase) const {
        writeNew(history+"/"+phase,"NBTPM-STORE-INSTALL-1\n"+operation+"\n"+storeKitDigest+"\n");sync();
    }
    void beforePublication(){
        stopChecks();processCheck();need(deviceFingerprint(l)==fp,"PM029","Firmware changed");
        if(fresh){absent(plugin);absent(l.state);}else checkOld();
    }
public:
    StoreInstall(const Layout& layout,const std::string& id,unsigned process,Inactive check):l(layout),pid(process),started(0),inactive(check),lock(0),operation(id),fresh(false),current(false),begun(false),published(false),handed(false){
        need(operation.size()==32 && operation.find_first_not_of("0123456789abcdef")==std::string::npos && pid>0 && inactive,"PM029","Invalid fixed installer identity");
        plugin=l.plugins+"/NpmManager";source=l.root+"/dev/shmem/npm-"+operation;
        tx=l.root+"/fs/sda0/opt/nbtpm-store-"+operation;
        history=l.settings()+"/store-install-"+std::string(storeKitDigest).substr(0,16);
        fp=deviceFingerprint(l);
#ifndef NBTPM_HOST
        need(fp=="fbf96a078cfb92ba1dccdd0e1ac98565651a40890ee45450e3fea74df82408f2" && npmApprovedHmiProfile(fp),"PM029","This HU firmware has not been reviewed");
#endif
        if(matchesNew()){
            absent(state("volume-uncertain"));absent(l.state+"/pending");
            need(exists(history+"/load-intent"),"PM029","Files match but the installation journal is incomplete; no retry");
            current=true;return;
        }
        staged();stopChecks();processCheck();
        absent(state("store-install-attempt"));absent(history);absent(tx);
        fresh=!exists(plugin) && !exists(l.state);
        if(!fresh)checkOld();
        need(exists(l.plugins+"/NbtAad/NbtAad.manifest"),"PM029","Reviewed NbtAad layout required");
        const char* markers[]={"boot-trial","boot-attempt","hmi-attempt"};
        if(fresh){for(unsigned i=0;i<3;++i)absent(state(markers[i]));absent(state("registered-start-attempt"));absent(l.configPath());}
        else {
            for(unsigned i=0;i<3;++i)oldState[i]=privateText(state(markers[i]),4096);
            need(oldState[0]==fp+"\nf1ebeb58de1442dd86a4735d73453e51e8d9025b00c01db23de772efa9c10094\n4d37427d55d0787cc80a1dc57e0fa47c90851c673d02f2cccb25561293b5f40b\n" && oldState[2]==fp+"\n","PM029","Previous native trial identity differs");
            std::istringstream previous(oldState[1]);std::string magic,previousFp,extra;long issued=0;
            need(bool(previous>>magic>>previousFp>>issued) && !(previous>>extra) && magic=="NBTPM-BOOT-ATTEMPT-1" && previousFp==fp && issued>0 && issued<=2147483647L && issued<=(long)time(NULL),"PM029","Previous checkpoint identity differs");
            need(privateText(l.configPath(),4096)=="NBTPM-DEVICE-1 "+fp+" deny-local-packages\n","PM029","Unexpected device profile");
        }
    }
    ~StoreInstall(){delete lock;}
    bool isCurrent() const{return current;}
    bool allowMissingRegistration() const{return fresh;}
    void beforeUnload(){need(begun && !published,"PM029","Unexpected unload boundary");beforePublication();}
    void begin(){
        need(!current && !begun,"PM029","Installation cannot be replayed");beforePublication();staged();
        confirmApplicationVolume(l.root+"/fs/sda0",true);
        struct statvfs space;need(statvfs((l.root+"/fs/sda0").c_str(),&space)==0 && space.f_frsize>0,"PM029","Cannot inspect installation space");
        uint64_t required=2*1024*1024;
        for(unsigned i=0;i<9;++i)required+=uint64_t(regular(uploaded(i)).st_size)+(fresh?0:uint64_t(regular(installed(i)).st_size));
        need(uint64_t(space.f_bavail)>=((required+space.f_frsize-1)/space.f_frsize),"PM029","Insufficient free space for verified files and backup");
        struct statvfs settings;need(statvfs(parent(l.settings()).c_str(),&settings)==0 && !(settings.f_flag&ST_RDONLY),"PM029","Settings volume must be writable for the trial journal");
        if(!exists(l.settings()))directory(l.settings(),0700);
        lock=new OperationLock(l.settingsRoot);stopChecks();absent(state("store-install-attempt"));absent(history);
        directory(history,0700);writeNew(state("store-install-attempt"),"NBTPM-STORE-INSTALL-1\n"+std::string(storeKitDigest)+"\n"+operation+"\n");sync();begun=true;
        journal("preparing");
        writeNew(state("volume-uncertain"),"store-install "+operation+"\n");sync();
        try {
            mountApp(true);directory(tx,0700);directory(tx+"/new-plugin",0755);directory(tx+"/new-helper",0755);
            for(unsigned i=0;i<9;++i){std::string to=tx+(i<5?"/new-plugin/":"/new-helper/")+storeNames[i];copyFile(uploaded(i),to,(i==0 || (i>=5 && i<=7))?0755:(i==8?0600:0644));need(sha(to)==storeHashes[i],"PM029","Prepared store copy mismatch");}
            if(!fresh){directory(tx+"/old-helper",0700);for(unsigned i=5;i<9;++i)copyFile(installed(i),tx+"/old-helper/"+storeNames[i],0600);}
            sync();mountApp(false);
        }catch(...){try{mountApp(false);}catch(...){}throw;}
        need(unlink(state("volume-uncertain").c_str())==0,"PM029","Cannot finish preparation");sync();journal("prepared");
    }
    // Invoked only after a correlated unload success, or ErrorAck 4 on a fresh
    // installation where both manager destinations were absent before the request.
    void afterUnload(){
        need(begun && !published,"PM029","Unexpected publication transition");beforePublication();
        const char* markers[]={"boot-trial","boot-attempt","hmi-attempt"};
        for(unsigned i=0;i<3 && !fresh;++i)need(privateText(state(markers[i]),4096)==oldState[i],"PM029","Previous trial changed");
        journal("publishing");writeNew(state("volume-uncertain"),"store-install "+operation+"\n");sync();
        try {
            mountApp(true);
            if(!fresh)need(fileRename(plugin,tx+"/old-plugin")==0,"PM029","Cannot preserve previous plugin directory");
            need(fileRename(tx+"/new-plugin",plugin)==0,"PM029","Cannot publish complete plugin directory");
            if(fresh)need(fileRename(tx+"/new-helper",l.state)==0,"PM029","Cannot publish helper directory");
            else for(unsigned i=5;i<9;++i)need(fileRename(tx+"/new-helper/"+storeNames[i],installed(i))==0,"PM029","Cannot publish paired helper");
            sync();need(matchesNew(),"PM029","Installed store verification failed");mountApp(false);
        }catch(...){try{mountApp(false);}catch(...){}throw;}
        need(unlink(state("volume-uncertain").c_str())==0,"PM029","Read-only publication is unconfirmed");sync();published=true;journal("files-installed");
        if(fresh)writeNew(l.configPath(),"NBTPM-DEVICE-1 "+fp+" deny-local-packages\n");
        else for(unsigned i=0;i<3;++i){need(privateText(state(markers[i]),4096)==oldState[i],"PM029","Trial changed before archival");need(fileRename(state(markers[i]),history+"/previous-"+markers[i])==0,"PM029","Cannot archive previous trial");}
        writeNew(state("boot-trial"),fp+"\n"+storeHashes[1]+"\n"+storeHashes[0]+"\n");
        long now=(long)time(NULL);need(now>0 && now<=2147483647L,"PM029","Invalid trial clock");
        std::ostringstream checkpoint,arm;checkpoint<<"NBTPM-BOOT-ATTEMPT-1 "<<fp<<" "<<now<<"\n";arm<<"NBTPM-HMI-1 "<<fp<<" "<<now<<"\n";
        writeNew(state("boot-attempt"),checkpoint.str());sync();writeNew(state("hmi-arm"),arm.str());sync();journal("trial-issued");
    }
    void handoff(){
        need(published && !handed && lock,"PM029","Cannot load without a verified publication");
        need(matchesNew() && deviceFingerprint(l)==fp,"PM029","Installed kit changed before load");processCheck();
        journal("load-intent");lock->releaseChecked();handed=true;
    }
};
}
#endif
