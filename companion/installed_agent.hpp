// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_INSTALLED_AGENT_HPP
#define NBTPM_INSTALLED_AGENT_HPP
#include "../src/store_lifecycle.hpp"
#include "lease_lock.hpp"
namespace npmcompanion {
inline std::string agentHome(const npm::Layout& l){return l.root+"/fs/sda1/opt/nbtpm-bt";}
struct AgentConfig {std::string session,pin,firmware,digest;};
#ifdef NBTPM_AGENT_BUILD_VERSION
#include "agent_build_version.hpp"
#else
static const char kInstalledAgentVersion[]="0.2.26-dev";
#endif
inline bool agentLogStat(const struct stat& s){
    bool type=S_ISREG(s.st_mode);
#ifdef S_TYPEISSHM
    type=type || S_TYPEISSHM(&s);
#endif
    return type && s.st_uid==geteuid() && (s.st_mode&07777)==0600 && s.st_size>=0;
}
inline std::string agentPrivate(const std::string& file,unsigned limit=32768){
    npm::path(file);struct stat s=npm::regular(file,limit);
    npm::need(s.st_uid==geteuid() && s.st_nlink==1 && (s.st_mode&07777)==0600,"BT011","Unsafe agent state: "+file);
    return npm::read(file,limit);
}
// The original AndroidKeyStore pin is immutable. Recovery only grants the
// authenticated peer's own key, and consumes the outstanding backup atomically.
class OwnerBackup {
    std::string file,primary,proof;
    std::vector<std::string> added;
    void save(){
        std::string data="NBTPM-OWNERS-1\n"+primary+"\n"+proof+"\n";
        for(size_t i=0;i<added.size();++i)data+=added[i]+"\n";
        npm::atomicText(file,data);
        npm::need(agentPrivate(file,2048)==data,"BT015","Could not confirm owner list");
    }
public:
    OwnerBackup(const npm::Layout& layout,const AgentConfig& config):primary(config.pin),proof("-"){
        file=layout.settingsRoot.file("bt-owners-"+config.session);
        if(!npm::exists(file))return;
        std::istringstream input(agentPrivate(file,2048));
        std::string magic,pin;
        npm::need(std::getline(input,magic) && magic=="NBTPM-OWNERS-1" && std::getline(input,pin) &&
            pin==primary && std::getline(input,proof) && (proof=="-" || npm::hex(proof)),"BT015","Invalid owner record");
        while(std::getline(input,pin)){
            npm::need(npm::hex(pin) && added.size()<16,"BT015","Invalid additional owner");
            added.push_back(pin);
        }
    }
    bool owns(const std::string& peer)const{
        return peer==primary || std::find(added.begin(),added.end(),peer)!=added.end();
    }
    void change(const std::string& peer,bool issue,const std::string& value){
        npm::need(npm::hex(peer) && npm::hex(value),"BT015","Invalid recovery request");
        if(issue){
            npm::need(owns(peer),"BT014","Owner access required");
            proof=value;
        }else{
            npm::need(!owns(peer) && proof!="-" && npm::shaBytes(value)==proof,"BT015","Backup is invalid, replaced or already used");
            npm::need(added.size()<16,"BT015","Owner list full");
            added.push_back(peer);proof="-";
        }
        save();
    }
};
inline AgentConfig agentAt(const std::string& home,bool verifyBinary=true){
    npm::path(home,true);struct stat folder;
    npm::need(lstat(home.c_str(),&folder)==0 && S_ISDIR(folder.st_mode) && folder.st_uid==geteuid() && (folder.st_mode&07777)==0700,"BT011","Install the Bluetooth agent over ENET first");
    std::string raw=agentPrivate(home+"/config",512),magic,extra;AgentConfig c;std::istringstream in(raw);
    npm::need(bool(in>>magic>>c.session>>c.pin>>c.firmware>>c.digest) && !(in>>extra) && magic=="NBTPM-INSTALLED-AGENT-1" && c.session.size()==32 && c.session.find_first_not_of("0123456789abcdef")==std::string::npos && npm::hex(c.pin) && npm::hex(c.firmware) && npm::hex(c.digest),"BT011","Invalid installed agent configuration");
    npm::need(raw==magic+"\n"+c.session+"\n"+c.pin+"\n"+c.firmware+"\n"+c.digest+"\n","BT011","Invalid agent configuration");
    if(verifyBinary){struct stat binary=npm::regular(home+"/agent",8*1024*1024);npm::need(binary.st_uid==geteuid() && binary.st_nlink==1 && (binary.st_mode&07777)==0700 && npm::sha(home+"/agent",8*1024*1024)==c.digest,"BT011","Installed agent executable changed");}
    return c;
}
inline AgentConfig installedAgent(const npm::Layout& l,bool verifyBinary=true){return agentAt(agentHome(l),verifyBinary);}
inline bool agentAutostartAt(const std::string& home,const AgentConfig& c){
    std::string file=home+"/autostart";if(!npm::exists(file))return false;
    npm::need(agentPrivate(file,256)=="NBTPM-BT-AUTOSTART-1\n"+c.session+"\n"+c.digest+"\n","BT011","Agent autostart setting changed");return true;
}
inline bool agentAutostart(const npm::Layout& l,const AgentConfig& c){return agentAutostartAt(agentHome(l),c);}
inline bool claimAgentBoot(const npm::Layout& l,const AgentConfig& c){
    if(!agentAutostart(l,c) || npm::exists(l.root+"/dev/shmem/nbtpm-bt-stopped"))return false;
    std::string file=l.root+"/dev/shmem/nbtpm-bt-boot-attempt";
    int fd=open(file.c_str(),O_WRONLY|O_CREAT|O_EXCL,0600);
    if(fd<0){npm::need(errno==EEXIST,"BT011","Cannot record agent boot attempt");return false;}
    npm::need(close(fd)==0,"BT011","Cannot close agent boot attempt");return true;
}
inline void markAgentStopped(const npm::Layout& l){
    std::string file=l.root+"/dev/shmem/nbtpm-bt-stopped";
    int fd=open(file.c_str(),O_WRONLY|O_CREAT|O_EXCL,0600);
    if(fd<0){npm::need(errno==EEXIST,"BT011","Cannot retain the explicit agent stop");return;}
    npm::need(close(fd)==0,"BT011","Cannot retain the explicit agent stop");
}
inline void clearAgentStop(const npm::Layout& l){
    std::string file=l.root+"/dev/shmem/nbtpm-bt-stopped";
    if(npm::exists(file))npm::need(unlink(file.c_str())==0,"BT011","Cannot clear the previous explicit stop");
}
inline unsigned agentLockPid(const npm::Layout& l){
    std::string file=l.settingsRoot.file("bt-agent.lock");if(!npm::exists(file))return 0;
    int fd=open(file.c_str(),O_RDWR|O_NONBLOCK);npm::need(fd>=0,"BT011","Cannot inspect agent state");struct stat st;struct flock lock;memset(&lock,0,sizeof(lock));lock.l_type=F_WRLCK;lock.l_whence=SEEK_SET;
    bool ok=fstat(fd,&st)==0 && npm::privateLock(st) && fcntl(fd,F_GETLK,&lock)==0;close(fd);
    npm::need(ok,"BT011","Cannot inspect running agent");return lock.l_type==F_UNLCK?0:unsigned(lock.l_pid);
}
inline void prepareAgent(const std::string& stage,const std::string& executable,const AgentConfig& c,
                         const std::string& client,const std::string& certificate,const std::string& key,bool autostart){
    npm::need(c.session.size()==32 && npm::hex(c.pin) && npm::hex(c.firmware) && npm::hex(c.digest) && npm::sha(executable,8*1024*1024)==c.digest,"BT011","Invalid agent installation");
    npm::need(!client.empty() && client.size()<=32768 && !certificate.empty() && certificate.size()<=32768 && !key.empty() && key.size()<=32768,"BT011","Invalid enrollment data");
    npm::path(stage,true);npm::need(mkdir(stage.c_str(),0700)==0,"BT011","Previous agent preparation is retained");
    npm::copyFile(executable,stage+"/agent",0700);npm::writeNew(stage+"/client.pem",client);npm::writeNew(stage+"/server.pem",certificate);npm::writeNew(stage+"/server.key",key);
    npm::writeNew(stage+"/config","NBTPM-INSTALLED-AGENT-1\n"+c.session+"\n"+c.pin+"\n"+c.firmware+"\n"+c.digest+"\n");
    if(autostart)npm::writeNew(stage+"/autostart","NBTPM-BT-AUTOSTART-1\n"+c.session+"\n"+c.digest+"\n");
    agentAt(stage);
    sync();
}
inline AgentConfig installAgent(const npm::Layout& l,const std::string& executable,const AgentConfig& c,const std::string& client,const std::string& certificate,const std::string& key){
    std::string home=agentHome(l);npm::path(home,true);
    if(npm::exists(home)){
        AgentConfig old=installedAgent(l);
        npm::need(old.pin==c.pin,"BT011","An agent enrolled to a different phone is installed. Remove it explicitly to enroll this phone");
        npm::need(old.digest==c.digest,"BT012","The enrolled phone matches and the installed agent needs an update");
        return old;
    }
    npm::need(!agentLockPid(l),"BT011","Stop the current Bluetooth agent before installation");
    std::string stage=home+"-install-"+c.session;
    prepareAgent(stage,executable,c,client,certificate,key,false);
    npm::need(npm::fileRename(stage,home)==0,"BT011","Cannot publish installed agent");return installedAgent(l);
}
inline bool sameEnrollment(const AgentConfig& a,const AgentConfig& b){
    return a.session==b.session && a.pin==b.pin && a.firmware==b.firmware;
}
struct AgentUpdate {
    const std::string home, stage, backup;
    AgentUpdate(const npm::Layout& l,const std::string& operation):
        home(agentHome(l)),stage(home+"-update-"+operation),backup(home+"-rollback"){}
    AgentConfig prepare(const std::string& executable,const AgentConfig& request) const {
        AgentConfig old=agentAt(home);
        npm::need(old.pin==request.pin && old.firmware==request.firmware,"BT011","Installed agent belongs to a different phone or firmware");
        AgentConfig next=old;next.digest=request.digest;
        prepareAgent(stage,executable,next,agentPrivate(home+"/client.pem"),
                     agentPrivate(home+"/server.pem"),agentPrivate(home+"/server.key"),agentAutostartAt(home,old));
        return next;
    }
    void activate() const {
        npm::need(!npm::exists(backup),"BT011","A previous Bluetooth update needs recovery");
        npm::need(npm::fileRename(home,backup)==0,"BT011","Cannot retain the previous agent");
        if(npm::fileRename(stage,home)!=0){
            npm::need(npm::fileRename(backup,home)==0,"BT011","Cannot restore the previous agent directory; keep ENET connected");
            throw npm::Error("BT011","Cannot activate the staged agent");
        }
        sync();
    }
    void restore(const AgentConfig& request) const {
        AgentConfig old=agentAt(backup);
        npm::need(old.pin==request.pin && old.firmware==request.firmware,"BT011","Previous agent belongs to a different enrollment");
        if(npm::exists(home)){
            npm::need(sameEnrollment(old,agentAt(home)),"BT011","Cannot correlate interrupted agent update");
            npm::need(!npm::exists(stage) && npm::fileRename(home,stage)==0,"BT011","Cannot retain the failed agent trial");
        }
        npm::need(npm::fileRename(backup,home)==0,"BT011","Cannot restore the previous agent directory; keep ENET connected");
        sync();
    }
};
#ifdef NBTPM_AGENT_BUILD_VERSION
#include "agent_entry_blob.hpp"
inline std::string startupDigest(){
    static const std::string digest=npm::shaBytes(std::string((const char*)agentEntryBlob,sizeof(agentEntryBlob)));
    return digest;
}
inline bool startupReady(const npm::Layout& l,const AgentConfig& c){
    if(!agentAutostart(l,c))return false;
    const std::string dir=npm::agentEntryDir(l);
    if(!npm::exists(dir+"/NpmManagerAgent.manifest") || !npm::exists(dir+"/libNpmManagerAgent.so"))return false;
    return npm::independentAgentEntry(l) && npm::sha(dir+"/libNpmManagerAgent.so")==startupDigest();
}
struct EntryMount {
    const npm::Layout& l;bool mounted;
    explicit EntryMount(const npm::Layout& layout):l(layout),mounted(false){
        npm::confirmApplicationVolume(l.root+"/fs/sda0",true);
        npm::need(!npm::exists(l.settingsRoot.file("volume-uncertain")),"BT011","Application volume needs verification");
        npm::writeNew(l.settingsRoot.file("volume-uncertain"),"bluetooth-entry\n");sync();
        try{npm::storeLifecycleMount(l,true);mounted=true;}
        catch(...){try{npm::storeLifecycleMount(l,false);}catch(...){}throw;}
    }
    void finish(){
        npm::storeLifecycleMount(l,false);mounted=false;
        npm::need(unlink(l.settingsRoot.file("volume-uncertain").c_str())==0,"BT011","Volume marker not cleared");sync();
    }
    ~EntryMount(){if(mounted)try{finish();}catch(...){}}
};
inline void publishAgentEntry(const npm::Layout& l,bool enabled){
    const std::string dir=npm::agentEntryDir(l),base=npm::parent(dir);
    const std::string lib="/libNpmManagerAgent.so",xml="/NpmManagerAgent.manifest";
    const std::string blob((const char*)agentEntryBlob,sizeof(agentEntryBlob));
    if(npm::independentAgentEntry(l)){
        const std::string installed=npm::sha(dir+lib);
        // The same helper was shipped in kits 0.1.10 through 0.1.13.
        const bool legacy=installed=="49fddc8ca233cfbec8c19b539c9707f2fabc3a28aaea42af6a85518f4304f3d0";
        npm::need(npm::entries(dir).size()==2 && (installed==startupDigest() || legacy),
                  "BT011","Bluetooth startup module changed; files retained");
        if(enabled && installed==startupDigest())return;
        EntryMount mount(l);
        if(enabled){
            const std::string tmp=npm::parent(base)+"/nbtpm-agent-entry-"+startupDigest().substr(0,16)+".new";
            npm::path(tmp,true);
            npm::need(!npm::exists(tmp),"BT011","Previous startup module staging file retained");
            npm::writeNew(tmp,blob,0755);
            try{
                npm::need(npm::sha(tmp)==startupDigest() && npm::sha(dir+lib)==installed &&
                          npm::fileRename(tmp,dir+lib)==0,"BT011","Cannot replace Bluetooth startup module");
            }catch(...){unlink(tmp.c_str());throw;}
            sync();mount.finish();return;
        }
        npm::need(unlink((dir+xml).c_str())==0 && unlink((dir+lib).c_str())==0 && rmdir(dir.c_str())==0,
                  "BT011","Cannot remove Bluetooth startup module");
        sync();mount.finish();return;
    }
    if(!enabled)return;
    npm::path(base);
    struct stat st;
    npm::need(lstat(base.c_str(),&st)==0 && S_ISDIR(st.st_mode) && st.st_uid==geteuid() && !(st.st_mode&0022),
              "BT011","HMI user plugin directory unavailable or writable by other users");
    const std::string stage=npm::parent(base)+"/nbtpm-agent-entry-"+npm::shaBytes(blob).substr(0,16);
    npm::path(stage,true);
    EntryMount mount(l);
    npm::need(mkdir(stage.c_str(),0755)==0,"BT011","Cannot stage Bluetooth startup module");
    try{
        npm::writeNew(stage+lib,blob,0755);
        npm::writeNew(stage+xml,npm::agentEntryManifest(),0644);
        npm::need(npm::sha(stage+lib)==npm::shaBytes(blob) && !npm::exists(dir) && npm::fileRename(stage,dir)==0,
                  "BT011","Cannot publish Bluetooth startup module");
    }catch(...){unlink((stage+xml).c_str());unlink((stage+lib).c_str());rmdir(stage.c_str());throw;}
    sync();mount.finish();
}
#else
inline bool startupReady(const npm::Layout& l,const AgentConfig& c){return agentAutostart(l,c);}
#endif
inline void setAgentAutostart(const npm::Layout& l,bool on){
    AgentConfig c=installedAgent(l);std::string file=agentHome(l)+"/autostart";
    bool wasOn=agentAutostart(l,c);
#ifdef NBTPM_AGENT_BUILD_VERSION
    npm::OperationLock lock(l.settingsRoot);
    if(on)publishAgentEntry(l,true);
#endif
    if(on && !wasOn)npm::writeNew(file,"NBTPM-BT-AUTOSTART-1\n"+c.session+"\n"+c.digest+"\n");
    if(!on && wasOn)npm::need(unlink(file.c_str())==0,"BT011","Cannot disable agent autostart");
#ifdef NBTPM_AGENT_BUILD_VERSION
    if(!on)publishAgentEntry(l,false);
    if(on)npm::need(startupReady(l,c),"BT011","Bluetooth startup module verification failed");
#endif
}
inline void removeAgentAt(const std::string& home){
    agentAt(home);
    const char* names[]={"autostart","config","client.pem","server.pem","server.key","agent"};
    std::vector<std::string> entries=npm::entries(home);
    for(size_t i=0;i<entries.size();++i){bool known=false;for(unsigned j=0;j<6;++j)if(entries[i]==names[j])known=true;npm::need(known,"BT011","Unexpected file in the agent directory; nothing deleted");}
    // Revoke boot access before deleting credentials or the program.
    for(unsigned i=0;i<6;++i){std::string file=home+"/"+names[i];if(npm::exists(file))npm::need(unlink(file.c_str())==0,"BT011","Agent removal incomplete: "+file);}
    npm::need(rmdir(home.c_str())==0,"BT011","Cannot remove agent directory");
}
inline void removeAgent(const npm::Layout& l){
    const std::string home=agentHome(l),previous=home+"-previous";
    if(npm::exists(previous)){
        npm::need(sameEnrollment(agentAt(home),agentAt(previous)),"BT011","Previous backup belongs to another enrollment");
        removeAgentAt(previous);
    }
    removeAgentAt(home);
}
}
#endif
