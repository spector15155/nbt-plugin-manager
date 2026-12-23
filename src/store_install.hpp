// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_STORE_INSTALL_HPP
#define NBTPM_STORE_INSTALL_HPP
#include "../hmi/start_guard.hpp"
#include "operation_lock.hpp"
#include "store_baseline.hpp"
#include "store_unload_history.hpp"
#include "volume.hpp"
#include "ram_payload.hpp"
#ifdef __QNX__
#include <spawn.h>
#include <sys/wait.h>
extern char** environ;
#endif
#include "agent_entry.hpp"
namespace npm {
// A fixed old/new kit transaction. Publication always requires confirmed unmapping.
class StoreInstall {
public:
    typedef uint64_t (*Inactive)(unsigned,uint64_t,uint64_t,uint64_t);
private:
    Layout l; unsigned pid; uint64_t started; Inactive inactive, beforeUnloadCheck;
    OperationLock* lock;
    std::string operation, source, plugin, tx, history, fp, liveFirmware;
    const char* const* baseline;
    std::string oldAutostart[2];bool hadAutostart[2];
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
    void stopChecks(bool earlyPreparation=false) const {
        const char* stops[]={"hmi-disabled","volume-uncertain","hmi-arm"};
        for(unsigned i=0;i<3;++i)if(!earlyPreparation || i!=1)absent(state(stops[i]));
        absent(l.state+"/pending");absent(l.state+"-plugin.lock");
        absent(state("registered-start.next-checkpoint"));historicalUnload(l,fp,started);
        absent(parent(l.settings())+"/nbtpm-bootstrap.lock");
        std::vector<std::string> mounts=entries(l.root+"/mnt");
        for(size_t i=0;i<mounts.size();++i)if(mounts[i].substr(0,5)=="umass")absent(l.root+"/mnt/"+mounts[i]+"/NBT_SAFE_MODE");
    }
    bool matchesNew() const {
        for(unsigned i=0;i<9;++i){if(!exists(installed(i)))return false;trusted(installed(i),2*1024*1024);if(storeFileDigest(installed(i),i)!=storeHashes[i])return false;}return true;
    }
    void checkOld() const {
        const char* names[]={"store-autostart","store-autostart-attempt"};
        for(unsigned i=0;i<2;++i){
            std::string file=state(names[i]);path(file);
            need(exists(file)==hadAutostart[i],"PM029","Store autostart changed during update");
            if(hadAutostart[i])need(privateText(file,4096)==oldAutostart[i],"PM029","Store autostart changed during update");
        }
        for(unsigned i=0;i<9;++i){trusted(installed(i),2*1024*1024);need(storeFileDigest(installed(i),i)==baseline[i],"PM029","Only the exact reviewed baseline can be upgraded");}
    }
    void processCheck(bool requireUnmapped=false){
        uint64_t dev=0,ino=0;struct stat s;
        if(exists(plugin+"/libNpmManager.so")){s=regular(plugin+"/libNpmManager.so");dev=s.st_dev;ino=s.st_ino;}
        uint64_t observed=(requireUnmapped?inactive:beforeUnloadCheck)(pid,started,dev,ino);need(observed!=0 && (!started || observed==started),"PM029","HMI changed; restart the operation without replaying a trial");started=observed;
    }
    void staged() const {
        for(unsigned i=0;i<9;++i){
            std::string data=verifiedRamPayload(l.root,operation,storeNames[i],storeHashes[i],storeSizes[i]);
            if(i==1)need(data.find("<autoStart>no</autoStart>")!=std::string::npos,"PM029","Autostart must be off");
        }
    }
    void mountApp(bool rw) const {
#ifdef __QNX__
        {
            // QNX mount uses -u for update and -w/-r for the desired mode.
            // Never fall back to a new mount, '/', another volume or unmount.
            char* args[]={(char*)"/bin/mount",rw?(char*)"-uw":(char*)"-ur",(char*)"/fs/sda0",0};
            pid_t child;need(posix_spawn(&child,args[0],0,0,args,environ)==0,"PM010","Cannot run fixed application remount");
            int result=0;pid_t got;do{got=waitpid(child,&result,0);}while(got<0 && errno==EINTR);
            need(got==child && WIFEXITED(result),"PM010","Remount completion unknown");
            struct statvfs flags;need(statvfs((l.root+"/fs/sda0").c_str(),&flags)==0,"PM010","Cannot inspect remount result");
            fprintf(stderr,"NBTPM-APP-MOUNT-1 mode=%s exit=%d flags=%lu readonly=%u\n",rw?"rw":"ro",WEXITSTATUS(result),(unsigned long)flags.f_flag,unsigned(bool(flags.f_flag&ST_RDONLY)));
            if(bool(flags.f_flag&ST_RDONLY)==!rw)return;
        }
        // The observed filesystem flags, not the utility exit code, are decisive.
#endif
        confirmApplicationVolume(l.root+"/fs/sda0",!rw);
    }
    void journal(const char* phase) const {
        writeNew(history+"/"+phase,"NBTPM-STORE-INSTALL-1\n"+operation+"\n"+storeKitDigest+"\n");sync();
    }
    void beforePublication(bool requireUnmapped=false){
        stopChecks();processCheck(requireUnmapped);need(deviceFingerprint(l)==liveFirmware,"PM029","Firmware changed");
        if(fresh){absent(plugin);absent(l.state);}else checkOld();
    }
    static void preparationDirectory(const std::string& p,bool allow755){
        path(p,true);struct stat s;
        need(lstat(p.c_str(),&s)==0 && S_ISDIR(s.st_mode) && s.st_uid==geteuid() &&
             ((s.st_mode&07777)==0700 || (allow755 && (s.st_mode&07777)==0755)),"PM029","Untrusted preparation directory: "+p);
    }
    void preparedCopies(const std::string& folder,unsigned first,unsigned end,bool previous) const {
        preparationDirectory(folder,!previous);
        std::vector<std::string> expected;
        for(unsigned i=first;i<end;++i)expected.push_back(storeNames[i]);
        std::sort(expected.begin(),expected.end());std::vector<std::string> actual=entries(folder);
        fprintf(stderr,"NBTPM-PREPARATION-1 directory=%s files=%u expected=%u\n",folder.c_str(),unsigned(actual.size()),unsigned(expected.size()));
        need(actual==expected,"PM029","Incomplete or unexpected preparation files: "+folder);
        for(unsigned i=first;i<end;++i){
            std::string file=folder+"/"+storeNames[i];trusted(file,2*1024*1024);struct stat s=regular(file,2*1024*1024);
            mode_t mode=previous?0600:((i==0 || (i>=5 && i<=7))?0755:(i==8?0600:0644));
            need((s.st_mode&07777)==mode,"PM029","Unexpected preparation permissions: "+file);
            std::string digest=storeFileDigest(file,i);bool matches=digest==(previous?baseline[i]:storeHashes[i]);
            fprintf(stderr,"NBTPM-PREPARATION-1 file=%s size=%lu sha256=%s pinned=%u\n",file.c_str(),(unsigned long)s.st_size,digest.c_str(),unsigned(matches));
            need(matches,"PM029","Preparation copy differs from the pinned kit: "+file);
        }
    }
    bool checkedPreparation(const std::string& oldTx) const {
        path(oldTx);if(!exists(oldTx))return false;
        preparationDirectory(oldTx,false);
        std::vector<std::string> expected;expected.push_back("new-helper");expected.push_back("new-plugin");expected.push_back("old-helper");
        std::vector<std::string> actual=entries(oldTx);
        fprintf(stderr,"NBTPM-PREPARATION-1 root=%s entries=%u expected=3\n",oldTx.c_str(),unsigned(actual.size()));
        need(actual==expected,"PM029","Incomplete or advanced preparation directory: "+oldTx);
        preparedCopies(oldTx+"/new-plugin",0,5,false);preparedCopies(oldTx+"/new-helper",5,9,false);preparedCopies(oldTx+"/old-helper",5,9,true);
        return true;
    }
    void archiveCompletedInstallation(){
        if(fresh || !exists(state("store-install-attempt")))return;
        std::string saved=privateText(state("store-install-attempt"),512);
        std::istringstream in(saved);std::string magic,digest,previousOperation,extra;
        need(bool(in>>magic>>digest>>previousOperation) && !(in>>extra) && magic=="NBTPM-STORE-INSTALL-1" &&
             previousOperation.size()==32 && previousOperation.find_first_not_of("0123456789abcdef")==std::string::npos && previousOperation!=operation,
             "PM029","Invalid previous installation intent");
        if(digest==storeKitDigest)return; // Same-kit failures retain the preparation-only rules.
        need(digest==baseline[8],"PM029","Previous installation intent belongs to an unsupported kit");
        need(saved=="NBTPM-STORE-INSTALL-1\n"+digest+"\n"+previousOperation+"\n","PM029","Previous installation intent format differs");
        OperationLock previousLock(l.settingsRoot);
        stopChecks();processCheck();checkOld();absent(history);absent(tx);
        need(deviceFingerprint(l)==liveFirmware,"PM029","Firmware changed before completed-installation archival");
        const char* markers[]={"boot-trial","boot-attempt","hmi-attempt"};
        for(unsigned i=0;i<3;++i)need(privateText(state(markers[i]),4096)==oldState[i],"PM029","Previous trial changed before completed-installation archival");
        need(privateText(l.configPath(),4096)=="NBTPM-DEVICE-1 "+fp+" deny-local-packages\n","PM029","Device profile changed");
        std::string previousHistory=l.settings()+"/store-install-"+digest.substr(0,16);
        preparationDirectory(previousHistory,false);
        const char* phases[]={"preparing","prepared","publishing","files-installed","trial-issued","load-intent"};
        std::vector<std::string> expected;
        std::string frame="NBTPM-STORE-INSTALL-1\n"+previousOperation+"\n"+digest+"\n";
        for(unsigned i=0;i<6;++i){
            expected.push_back(phases[i]);need(privateText(previousHistory+"/"+phases[i],512)==frame,"PM029","Previous installation phase differs");
        }
        // Upgrades preserve a complete previous trial; fresh installs have none.
        bool priorTrial=exists(previousHistory+"/previous-boot-trial");
        for(unsigned i=0;i<3;++i){
            std::string name="previous-"+std::string(markers[i]);
            if(priorTrial){privateText(previousHistory+"/"+name,4096);expected.push_back(name);}
            else absent(previousHistory+"/"+name);
        }
        const char* autostart[]={"previous-store-autostart","previous-store-autostart-attempt"};
        for(unsigned i=0;i<2;++i)if(exists(previousHistory+"/"+autostart[i])){privateText(previousHistory+"/"+autostart[i],4096);expected.push_back(autostart[i]);}
        std::sort(expected.begin(),expected.end());
        need(entries(previousHistory)==expected,"PM029","Previous installation history is incomplete or has unexpected records");
        std::string destination=previousHistory+"/completed-install-attempt";absent(destination);
        confirmApplicationVolume(l.root+"/fs/sda0",true);
        need(privateText(state("store-install-attempt"),512)==saved,"PM029","Previous installation intent changed");
        // Preserve the intent atomically. Native HMI attempt/trial records and
        // backups stay intact until the ordinary new-kit publication boundary.
        need(fileRename(state("store-install-attempt"),destination)==0,"PM029","Cannot preserve completed installation intent");sync();
        fprintf(stderr,"NBTPM-STORE-PREVIOUS-1 archived=%s kit=%s installed_files_verified=1 application_readonly=1\n",destination.c_str(),digest.c_str());
    }
    void archiveEarlyPreparation(bool explicitRecovery=false){
        if(!exists(state("store-install-attempt")) && !exists(history) && !exists(state("volume-uncertain")))return;
        // Only an unchanged old installation and the sole preparing journal can
        // qualify. Existing staging must be complete and match both pinned kits.
        // Keep every record; never clear a trial, partial copy or published kit.
        need(!fresh,"PM029","Fresh installation recovery is not qualified");
        OperationLock recoveryLock(l.settingsRoot);
        stopChecks(true);processCheck();checkOld();need(deviceFingerprint(l)==liveFirmware,"PM029","Firmware changed before preparation archival");
        const char* markers[]={"boot-trial","boot-attempt","hmi-attempt"};
        for(unsigned i=0;i<3;++i)need(privateText(state(markers[i]),4096)==oldState[i],"PM029","Previous trial changed before preparation archival");
        need(privateText(l.configPath(),4096)=="NBTPM-DEVICE-1 "+fp+" deny-local-packages\n","PM029","Device profile changed");
        std::istringstream intent(privateText(state("store-install-attempt"),512));std::string magic,digest,oldOperation,extra;
        need(bool(intent>>magic>>digest>>oldOperation) && !(intent>>extra) && magic=="NBTPM-STORE-INSTALL-1" && digest==storeKitDigest &&
             oldOperation.size()==32 && oldOperation.find_first_not_of("0123456789abcdef")==std::string::npos && (explicitRecovery?oldOperation==operation:oldOperation!=operation),
             "PM029","Unrecognized previous preparation intent");
        std::string oldTx=l.root+"/fs/sda0/opt/nbtpm-store-"+oldOperation;
        if(!explicitRecovery)absent(tx);
        path(history,true);struct stat folder;
        need(lstat(history.c_str(),&folder)==0 && S_ISDIR(folder.st_mode) && folder.st_uid==geteuid() && (folder.st_mode&07777)==0700,"PM029","Untrusted preparation journal directory");
        std::vector<std::string> phases=entries(history);
        need(phases.size()==1 && phases[0]=="preparing","PM029","Preparation advanced or journal is incomplete; no automatic recovery");
        need(privateText(history+"/preparing",512)=="NBTPM-STORE-INSTALL-1\n"+oldOperation+"\n"+storeKitDigest+"\n" &&
             privateText(state("volume-uncertain"),512)=="store-install "+oldOperation+"\n","PM029","Preparation records differ");
        bool retained=explicitRecovery?exists(oldTx):checkedPreparation(oldTx);
        if(explicitRecovery && retained){
            preparationDirectory(oldTx,false);
            std::vector<std::string> folders=entries(oldTx);
            for(size_t i=0;i<folders.size();++i){
                const std::string& folder=folders[i];
                unsigned first=folder=="new-plugin"?0:5,end=folder=="new-plugin"?5:9;
                need(folder=="new-plugin" || folder=="new-helper" || folder=="old-helper","PM029","Unexpected staging directory");
                const std::string dir=oldTx+"/"+folder;
                preparationDirectory(dir,true);
                std::vector<std::string> names=entries(dir);
                for(size_t a=0;a<names.size();++a){
                    unsigned b=first;
                    while(b<end && names[a]!=storeNames[b])++b;
                    need(b<end,"PM029","Unexpected staging file");
                    trusted(dir+"/"+names[a],2*1024*1024);
                }
            }
        }
        // A complete isolated preparation plus the sole initial journal proves
        // begin() could not return and no unload request could be sent. Restore
        // RO only after validating that state; never use this for partial copies.
        if(retained && !explicitRecovery){sync();mountApp(false);}
        confirmApplicationVolume(l.root+"/fs/sda0",true);
        stopChecks(true);processCheck();checkOld();need(deviceFingerprint(l)==liveFirmware,"PM029","Firmware changed after preparation validation");
        for(unsigned i=0;i<3;++i)need(privateText(state(markers[i]),4096)==oldState[i],"PM029","Previous trial changed after preparation validation");
        if(retained){if(!explicitRecovery)need(checkedPreparation(oldTx),"PM029","Preparation disappeared");}else absent(oldTx);
        std::string archive=l.settings()+"/store-aborted-"+oldOperation;absent(archive);
        if(retained)writeNew(history+"/staging-retained",oldTx+"\n");
        writeNew(history+"/aborted-before-unload","NBTPM-STORE-ABORT-1\n"+oldOperation+"\n"+storeKitDigest+"\n");sync();
        need(fileRename(history,archive)==0,"PM029","Cannot preserve failed preparation journal");sync();
        need(fileRename(state("store-install-attempt"),archive+"/attempt")==0,"PM029","Cannot preserve failed preparation intent");sync();
        need(fileRename(state("volume-uncertain"),archive+"/volume-uncertain")==0,"PM029","Cannot preserve failed preparation volume record");sync();
        fprintf(stderr,"NBTPM-STORE-ABORT-1 archived=%s old_files_verified=1 application_readonly=1 staging_retained=%u\n",archive.c_str(),unsigned(retained));
    }
public:
    StoreInstall(const Layout& layout,const std::string& id,unsigned process,Inactive check,Inactive preUnload=0,bool recoverPreparation=false):l(layout),pid(process),started(0),inactive(check),beforeUnloadCheck(preUnload?preUnload:check),lock(0),operation(id),baseline(previousStoreHashes),fresh(false),current(false),begun(false),published(false),handed(false){
        need(operation.size()==32 && operation.find_first_not_of("0123456789abcdef")==std::string::npos && pid>0 && inactive,"PM029","Invalid fixed installer identity");
        plugin=l.plugins+"/NpmManager";source=l.root+"/dev/shmem/npm-"+operation;
        tx=l.root+"/fs/sda0/opt/nbtpm-store-"+operation;
        history=l.settings()+"/store-install-"+std::string(storeKitDigest).substr(0,16);
        liveFirmware=deviceFingerprint(l);fp=storeJournalIdentity(l);
#ifndef NBTPM_HOST
        need(npmApprovedHmiProfile(fp),"PM029","Incompatible HMI binaries or layout");
#endif
        if(!recoverPreparation && matchesNew()){
            absent(state("volume-uncertain"));absent(l.state+"/pending");
            need(exists(history+"/load-intent"),"PM029","Files match but the installation journal is incomplete; no retry");
            current=true;return;
        }
        if(!recoverPreparation)staged();
        processCheck();stopChecks(true);
        if(!recoverPreparation)absent(tx);
        fresh=!exists(plugin) && !exists(l.state);
        if(!fresh){
            baseline=storeHashesForKit(verifiedStoreKit(l));
            const char* names[]={"store-autostart","store-autostart-attempt"};
            for(unsigned i=0;i<2;++i){std::string file=state(names[i]);path(file);hadAutostart[i]=exists(file);if(hadAutostart[i])oldAutostart[i]=privateText(file,4096);}
            checkOld();
            if(hadAutostart[0]){
                const std::string prefix="NBTPM-STORE-AUTOSTART-1\n"+fp+"\n"+baseline[0]+"\n"+baseline[1]+"\n";
                need(oldAutostart[0].size()==prefix.size()+33 && oldAutostart[0].find(prefix)==0 &&
                     oldAutostart[0].substr(prefix.size(),32).find_first_not_of("0123456789abcdef")==std::string::npos &&
                     oldAutostart[0][prefix.size()+32]=='\n',"PM029","Previous Store autostart permission is invalid");
            }
        }
        need(exists(l.plugins+"/NbtAad/NbtAad.manifest"),"PM029","Reviewed NbtAad layout required");
        const char* markers[]={"boot-trial","boot-attempt","hmi-attempt"};
        if(fresh){for(unsigned i=0;i<3;++i)absent(state(markers[i]));absent(state("registered-start-attempt"));absent(l.configPath());}
        else {
            for(unsigned i=0;i<3;++i)oldState[i]=privateText(state(markers[i]),4096);
            need(oldState[0]==fp+"\n"+std::string(baseline[1])+"\n"+baseline[0]+"\n" && oldState[2]==fp+"\n","PM029","Previous native trial identity differs");
            std::istringstream previous(oldState[1]);std::string magic,previousFp,extra;long issued=0;
            need(bool(previous>>magic>>previousFp>>issued) && !(previous>>extra) && magic=="NBTPM-BOOT-ATTEMPT-1" && previousFp==fp && issued>0 && issued<=2147483647L && issued<=(long)time(NULL),"PM029","Previous checkpoint identity differs");
            need(privateText(l.configPath(),4096)=="NBTPM-DEVICE-1 "+fp+" deny-local-packages\n","PM029","Unexpected device profile");
        }
        if(recoverPreparation){
            need(!fresh && !matchesNew(),"PM029","Previous installed version required for preparation recovery");
            archiveEarlyPreparation(true);
            return;
        }
        archiveCompletedInstallation();archiveEarlyPreparation();stopChecks();absent(state("store-install-attempt"));absent(history);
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
        for(unsigned i=0;i<9;++i)required+=uint64_t(storeSizes[i])+(fresh?0:uint64_t(regular(installed(i)).st_size));
        need(uint64_t(space.f_bavail)>=((required+space.f_frsize-1)/space.f_frsize),"PM029","Insufficient free space for verified files and backup");
        struct statvfs settings;need(statvfs(parent(l.settings()).c_str(),&settings)==0 && !(settings.f_flag&ST_RDONLY),"PM029","Settings volume must be writable for the trial journal");
        if(!exists(l.settings()))directory(l.settings(),0700);
        lock=new OperationLock(l.settingsRoot);stopChecks();absent(state("store-install-attempt"));absent(history);
        directory(history,0700);writeNew(state("store-install-attempt"),"NBTPM-STORE-INSTALL-1\n"+std::string(storeKitDigest)+"\n"+operation+"\n");sync();begun=true;
        journal("preparing");
        writeNew(state("volume-uncertain"),"store-install "+operation+"\n");sync();
        try {
            mountApp(true);directory(tx,0700);directory(tx+"/new-plugin",0755);directory(tx+"/new-helper",0755);
            for(unsigned i=0;i<9;++i){std::string to=tx+(i<5?"/new-plugin/":"/new-helper/")+storeNames[i];writeNew(to,verifiedRamPayload(l.root,operation,storeNames[i],storeHashes[i],storeSizes[i]),(i==0 || (i>=5 && i<=7))?0755:(i==8?0600:0644));need(sha(to)==storeHashes[i],"PM029","Prepared store copy mismatch");}
            if(!fresh){directory(tx+"/old-helper",0700);for(unsigned i=5;i<9;++i)copyFile(installed(i),tx+"/old-helper/"+storeNames[i],0600);}
            sync();mountApp(false);
        }catch(...){try{mountApp(false);}catch(...){}throw;}
        need(unlink(state("volume-uncertain").c_str())==0,"PM029","Cannot finish preparation");sync();journal("prepared");
    }
    // Invoked only after a correlated unload success, or ErrorAck 4 on a fresh
    // installation where both manager destinations were absent before the request.
    void afterUnload(){
        need(begun && !published,"PM029","Unexpected publication transition");beforePublication(true);
        const char* markers[]={"boot-trial","boot-attempt","hmi-attempt"};
        for(unsigned i=0;i<3 && !fresh;++i)need(privateText(state(markers[i]),4096)==oldState[i],"PM029","Previous trial changed");
        journal("publishing");writeNew(state("volume-uncertain"),"store-install "+operation+"\n");sync();
        try {
            mountApp(true);
            if(!fresh)need(fileRename(plugin,tx+"/old-plugin")==0,"PM029","Cannot preserve previous plugin directory");
            need(fileRename(tx+"/new-plugin",plugin)==0,"PM029","Cannot publish complete plugin directory");
            if(fresh)need(fileRename(tx+"/new-helper",l.state)==0,"PM029","Cannot publish helper directory");
            else for(unsigned i=5;i<9;++i)need(fileRename(tx+"/new-helper/"+storeNames[i],installed(i))==0,"PM029","Cannot publish paired helper");
            // The Store grant belongs to the old build, but the independent
            // agent setting must still have its HMI entry after an upgrade.
            if(sharedAgentEntry(l) || (!fresh && hadAutostart[0])){
                std::string data=read(installed(1),4096);
                const std::string no="<autoStart>no</autoStart>";
                need(shaBytes(data)==storeHashes[1] && data.find(no)!=std::string::npos,"PM029","Unexpected staged manifest");
                data.replace(data.find(no),no.size(),"<autoStart>yes</autoStart>");
                writeNew(tx+"/agent-entry",data,0644);
                need(fileRename(tx+"/agent-entry",installed(1))==0,"PM029","Cannot restore agent startup entry");
            }
            sync();need(matchesNew(),"PM029","Installed store verification failed");mountApp(false);
        }catch(...){try{mountApp(false);}catch(...){}throw;}
        need(unlink(state("volume-uncertain").c_str())==0,"PM029","Read-only publication is unconfirmed");sync();published=true;journal("files-installed");
        if(fresh)writeNew(l.configPath(),"NBTPM-DEVICE-1 "+fp+" deny-local-packages\n");
        else for(unsigned i=0;i<3;++i){need(privateText(state(markers[i]),4096)==oldState[i],"PM029","Trial changed before archival");need(fileRename(state(markers[i]),history+"/previous-"+markers[i])==0,"PM029","Cannot archive previous trial");}
        // Retire the old attempt and bind the existing preference to the new kit.
        if(!fresh){
            const char* names[]={"store-autostart","store-autostart-attempt"};
            for(unsigned i=0;i<2;++i)if(hadAutostart[i]){
                need(privateText(state(names[i]),4096)==oldAutostart[i],"PM029","Autostart changed before archival");
                need(fileRename(state(names[i]),history+"/previous-"+names[i])==0,"PM029","Cannot preserve previous autostart state");
            }
            sync();
        }
        if(!fresh && hadAutostart[0])
            writeNew(state("store-autostart"),"NBTPM-STORE-AUTOSTART-1\n"+fp+"\n"+storeHashes[0]+"\n"+storeHashes[1]+"\n"+operation+"\n");
        writeNew(state("boot-trial"),fp+"\n"+storeHashes[1]+"\n"+storeHashes[0]+"\n");
        long now=(long)time(NULL);need(now>0 && now<=2147483647L,"PM029","Invalid trial clock");
        std::ostringstream checkpoint,arm;checkpoint<<"NBTPM-BOOT-ATTEMPT-1 "<<fp<<" "<<now<<"\n";arm<<"NBTPM-HMI-1 "<<fp<<" "<<now<<"\n";
        writeNew(state("boot-attempt"),checkpoint.str());sync();writeNew(state("hmi-arm"),arm.str());sync();journal("trial-issued");
    }
    void handoff(){
        need(published && !handed && lock,"PM029","Cannot load without a verified publication");
        need(matchesNew() && deviceFingerprint(l)==liveFirmware,"PM029","Installed kit changed before load");processCheck(true);
        journal("load-intent");lock->releaseChecked();handed=true;
    }
};
// Called before uploading the kit. Reads only: no locks, remounts, journal writes,
// DSI objects, registration, unload or load requests. Transaction checks repeat later.
inline const char* reviewStore(const Layout& l,unsigned pid,StoreInstall::Inactive inactive,uint64_t& started,bool& historical){
    std::string fp=storeJournalIdentity(l);
#ifndef NBTPM_HOST
    need(npmApprovedHmiProfile(fp),"PM029","Incompatible HMI binaries or layout");
#endif
    const char* hard[]={"volume-uncertain","hmi-disabled","registered-start.next-checkpoint"};
    for(unsigned i=0;i<3;++i){std::string p=l.settingsRoot.file(hard[i]);path(p);need(!exists(p),"PM029","Unresolved installation state: "+p);}
    path(l.state+"/pending");need(!exists(l.state+"/pending"),"PM029","Pending transaction requires review");
    std::string plugin=l.plugins+"/NpmManager";path(plugin);path(l.state);
    bool fresh=!exists(plugin)&&!exists(l.state);
    if(!fresh){
        std::string kit=verifiedStoreKit(l);
        if(kit==storeKitDigest){
            std::string history=l.settings()+"/store-install-"+std::string(storeKitDigest).substr(0,16)+"/load-intent";
            path(history);need(exists(history),"PM029","Current kit has incomplete installation history");return "already_installed";
        }
    }
    uint64_t dev=0,ino=0;if(exists(plugin+"/libNpmManager.so")){struct stat s=regular(plugin+"/libNpmManager.so");dev=s.st_dev;ino=s.st_ino;}
    started=inactive(pid,0,dev,ino);need(started!=0,"PM029","HMI identity is unavailable");
    historical=historicalUnload(l,fp,started);
    const char* other[]={"hmi-arm"};
    for(unsigned i=0;i<1;++i){std::string p=l.settingsRoot.file(other[i]);path(p);need(!exists(p),"PM029","Unresolved installation state: "+p);}
    path(l.state+"-plugin.lock");need(!exists(l.state+"-plugin.lock"),"PM029","Plugin installation lock requires review");
    std::string bootstrap=parent(l.settings())+"/nbtpm-bootstrap.lock";path(bootstrap);need(!exists(bootstrap),"PM029","Bootstrap lock requires review");
    std::vector<std::string> mounts=entries(l.root+"/mnt");for(size_t i=0;i<mounts.size();++i)if(mounts[i].substr(0,5)=="umass"){std::string safe=l.root+"/mnt/"+mounts[i]+"/NBT_SAFE_MODE";path(safe);need(!exists(safe),"PM029","USB safe mode blocks installation");}
    return "ready";
}
}
#endif
