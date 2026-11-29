// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_INSTALLED_AGENT_HPP
#define NBTPM_INSTALLED_AGENT_HPP
#include "../src/store_lifecycle.hpp"
#include "lease_lock.hpp"
namespace npmcompanion {
inline std::string agentHome(const npm::Layout& l){return l.root+"/fs/sda1/opt/nbtpm-bt";}
struct AgentConfig {std::string session,pin,firmware,digest;};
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
inline AgentConfig installedAgent(const npm::Layout& l,bool verifyBinary=true){
    std::string home=agentHome(l);npm::path(home,true);struct stat folder;
    npm::need(lstat(home.c_str(),&folder)==0 && S_ISDIR(folder.st_mode) && folder.st_uid==geteuid() && (folder.st_mode&07777)==0700,"BT011","Install the Bluetooth agent over ENET first");
    std::string raw=agentPrivate(home+"/config",512),magic,extra;AgentConfig c;std::istringstream in(raw);
    npm::need(bool(in>>magic>>c.session>>c.pin>>c.firmware>>c.digest) && !(in>>extra) && magic=="NBTPM-INSTALLED-AGENT-1" && c.session.size()==32 && c.session.find_first_not_of("0123456789abcdef")==std::string::npos && npm::hex(c.pin) && npm::hex(c.firmware) && npm::hex(c.digest),"BT011","Invalid installed agent configuration");
    npm::need(raw==magic+"\n"+c.session+"\n"+c.pin+"\n"+c.firmware+"\n"+c.digest+"\n","BT011","Invalid agent configuration");
    if(verifyBinary){struct stat binary=npm::regular(home+"/agent",8*1024*1024);npm::need(binary.st_uid==geteuid() && binary.st_nlink==1 && (binary.st_mode&07777)==0700 && npm::sha(home+"/agent",8*1024*1024)==c.digest,"BT011","Installed agent executable changed");}
    return c;
}
inline bool agentAutostart(const npm::Layout& l,const AgentConfig& c){
    std::string file=agentHome(l)+"/autostart";if(!npm::exists(file))return false;
    npm::need(agentPrivate(file,256)=="NBTPM-BT-AUTOSTART-1\n"+c.session+"\n"+c.digest+"\n","BT011","Agent autostart setting changed");return true;
}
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
inline AgentConfig installAgent(const npm::Layout& l,const std::string& executable,const AgentConfig& c,const std::string& client,const std::string& certificate,const std::string& key){
    std::string home=agentHome(l);npm::path(home,true);
    if(npm::exists(home)){
        AgentConfig old=installedAgent(l);
        npm::need(old.pin==c.pin,"BT011","An agent enrolled to a different phone is installed. Remove it explicitly to enroll this phone");
        npm::need(old.digest==c.digest,"BT012","The enrolled phone matches and the installed agent needs an update");
        return old;
    }
    npm::need(!agentLockPid(l),"BT011","Stop the current Bluetooth agent before installation");
    npm::need(c.session.size()==32 && npm::hex(c.pin) && npm::hex(c.firmware) && npm::hex(c.digest) && npm::sha(executable,8*1024*1024)==c.digest,"BT011","Invalid agent installation");
    npm::need(!client.empty() && client.size()<=32768 && !certificate.empty() && certificate.size()<=32768 && !key.empty() && key.size()<=32768,"BT011","Invalid enrollment data");
    std::string stage=home+"-install-"+c.session;npm::path(stage,true);npm::need(mkdir(stage.c_str(),0700)==0,"BT011","Previous agent preparation is retained");
    npm::copyFile(executable,stage+"/agent",0700);npm::writeNew(stage+"/client.pem",client);npm::writeNew(stage+"/server.pem",certificate);npm::writeNew(stage+"/server.key",key);
    npm::writeNew(stage+"/config","NBTPM-INSTALLED-AGENT-1\n"+c.session+"\n"+c.pin+"\n"+c.firmware+"\n"+c.digest+"\n");
    npm::need(npm::fileRename(stage,home)==0,"BT011","Cannot publish installed agent");return installedAgent(l);
}
inline void setAgentAutostart(const npm::Layout& l,bool on){
    AgentConfig c=installedAgent(l);std::string file=agentHome(l)+"/autostart";
    if(on){
        // The store is the existing boot entry; no stock startup scripts are changed.
        unsigned char random[16];npm::need(RAND_bytes(random,sizeof(random))==1,"BT011","Cannot create operation identity");
        char op[33];for(unsigned i=0;i<16;++i)sprintf(op+2*i,"%02x",random[i]);
        npm::StoreLifecycle store(l,op,0,0);store.setAutostart(true);
        if(!agentAutostart(l,c))npm::writeNew(file,"NBTPM-BT-AUTOSTART-1\n"+c.session+"\n"+c.digest+"\n");
    }else if(npm::exists(file)){agentAutostart(l,c);npm::need(unlink(file.c_str())==0,"BT011","Cannot disable agent autostart");}
}
inline void removeAgent(const npm::Layout& l){
    std::string home=agentHome(l);installedAgent(l);
    const char* names[]={"autostart","config","client.pem","server.pem","server.key","agent"};
    std::vector<std::string> entries=npm::entries(home);
    for(size_t i=0;i<entries.size();++i){bool known=false;for(unsigned j=0;j<6;++j)if(entries[i]==names[j])known=true;npm::need(known,"BT011","Unexpected file in the agent directory; nothing deleted");}
    // Revoke boot access before deleting credentials or the program.
    for(unsigned i=0;i<6;++i){std::string file=home+"/"+names[i];if(npm::exists(file))npm::need(unlink(file.c_str())==0,"BT011","Agent removal incomplete: "+file);}
    npm::need(rmdir(home.c_str())==0,"BT011","Cannot remove agent directory");
}
}
#endif
