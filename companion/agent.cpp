// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Explicit temporary service or an enrolled installed service started with the store.
#ifndef NBTPM_COMPANION_LAB
#error Companion agent is an explicit lab build.
#endif
#include "session.hpp"
#include "store_commit.hpp"
#include "nbtpkg_install.hpp"
#include "gap_service.hpp"
#include "tls_stream.h"
#include "lease_lock.hpp"
#include "installed_agent.hpp"
#include "agent_release.hpp"
#include "stock_ssh.hpp"
#include "../src/qnx_process.hpp"
#include "../src/store_baseline.hpp"
#include "../hmi/approved_profiles.hpp"
#include <sys/utsname.h>
#include <signal.h>
#include <poll.h>

namespace {
volatile sig_atomic_t stopped=0;
void stopSignal(int){stopped=1;}
std::string prefix;
std::string pendingBinary;
npmcompanion::AgentConfig pendingConfig;
std::string verifiedAgent(const npmcompanion::OfferData& offer,const std::string& archive){
    using namespace npmcompanion;
    npm::need(releaseNumber(offer.version)>releaseNumber(kInstalledAgentVersion),"BT013","Agent version must be newer");
    std::string data=agentPrivate(archive,8*1024*1024+256);
    npm::need(data.size()==offer.size && data.size()>256,"BT013","Bad agent package length");
    std::string signature=data.substr(data.size()-256);
    data.resize(data.size()-256);
    npm::need(authenticRelease(offer.version,npm::shaBytes(data),signature),"BT013","Agent signature rejected");
    return data;
}
void trimInstalledLog(){struct stat s;if(fstat(1,&s)==0 && npmcompanion::agentLogStat(s) && s.st_size>65536)ftruncate(1,0);}
void ramText(const std::string& path,const std::string& data,bool replace=false){
    npm::need(data.size()<=32768,"BT010","RAM metadata limit");struct stat before;memset(&before,0,sizeof(before));
    if(replace)npm::need(lstat(path.c_str(),&before)==0 && npm::privateRamStat(before,unsigned(before.st_size)) && before.st_size<=32768,"BT010","Unsafe existing RAM state");
    int flags=O_WRONLY|(replace?0:(O_CREAT|O_EXCL));
#ifdef O_NOFOLLOW
    flags|=O_NOFOLLOW;
#endif
    int fd=open(path.c_str(),flags,0600);npm::need(fd>=0,"BT010","Cannot write private agent RAM state");
    struct stat s;bool ok=fstat(fd,&s)==0 && s.st_uid==geteuid() && (s.st_mode&07777)==0600 && (!replace || npm::sameRamStat(before,s));
    if(ok && replace)ok=ftruncate(fd,0)==0;
    size_t done=0;while(ok && done<data.size()){ssize_t n=::write(fd,data.data()+done,data.size()-done);if(n<0 && errno==EINTR)continue;if(n<=0){ok=false;break;}done+=n;}
    int rc=close(fd);npm::need(ok && rc==0,"BT010","Agent RAM state write failed");
}
std::string ramRead(const std::string& path,unsigned maximum){
    struct stat s;npm::need(lstat(path.c_str(),&s)==0 && s.st_size>0 && uint64_t(s.st_size)<=maximum && npm::privateRamStat(s,unsigned(s.st_size)),"BT010","Untrusted enrollment file");
    int fd=open(path.c_str(),O_RDONLY|O_NONBLOCK);npm::need(fd>=0,"BT010","Cannot read enrollment");std::string value;char buffer[1024];ssize_t n;
    struct stat opened;if(fstat(fd,&opened)!=0 || !npm::sameRamStat(s,opened)){close(fd);throw npm::Error("BT010","Enrollment changed");}
    while((n=::read(fd,buffer,sizeof(buffer)))!=0){if(n<0 && errno==EINTR)continue;if(n<0 || size_t(n)>maximum-value.size()){close(fd);throw npm::Error("BT010","Enrollment read failed");}value.append(buffer,n);}
    struct stat after;bool unchanged=fstat(fd,&after)==0 && npm::sameRamStat(s,after) && value.size()==unsigned(s.st_size);close(fd);
    npm::need(unchanged && lstat(path.c_str(),&after)==0 && npm::sameRamStat(s,after),"BT010","Enrollment identity changed");return value;
}
void publish(const std::string& session,unsigned ttl,const std::string& phase,const std::string& message,bool replace){
    std::ostringstream out;out<<"NBTPM-BT-LEASE-1\n"<<session<<"\n"<<getpid()<<"\n"<<ttl<<"\n"<<phase<<"\n"<<message.substr(0,256)<<"\n";
    ramText(prefix+"-status",out.str(),replace);
}
bool storeAutostartObserved(const npm::Layout& layout){
    std::string boot=ramRead(layout.root+"/dev/shmem/nbtpm-store-boot",128);
    const std::string lead="NBTPM-STORE-BOOT-1\n";
    if(boot.size()!=lead.size()+33 || boot.compare(0,lead.size(),lead)!=0 || boot[boot.size()-1]!='\n')return false;
    std::string token=boot.substr(lead.size(),32);
    if(!npmcompanion::operationId(token))return false;
    std::string grant=npm::privateStoreText(layout.settingsRoot.file("store-autostart"));
    std::string attempt=npm::privateStoreText(layout.settingsRoot.file("store-autostart-attempt"));
    std::vector<unsigned> hmi=npmcompanion::processes("HmiMain3D");
    if(hmi.size()!=1)return false;
    npm::QnxProcess process(hmi[0]);npm::modules::Identity id=process.identity();
    std::ostringstream expected;
    expected<<"NBTPM-STORE-AUTOSTART-ATTEMPT-1\n"<<npm::shaBytes(grant)<<"\n"<<token<<"\n"<<id.pid<<"\n"<<id.started<<"\n";
    return id.pid==hmi[0] && id.started && attempt==expected.str();
}
std::string agentInformation(const npm::Layout& layout,const npmcompanion::AgentConfig& c,bool serving=false){
    std::string storeKit, storeAuto="unknown";
    try{
        storeKit=npm::verifiedStoreKit(layout);
        std::string manifest=npm::read(npm::fixedStorePath(layout,1),4096);
        bool flag=manifest.find("<autoStart>yes</autoStart>")!=std::string::npos;
        std::string path=layout.settingsRoot.file("store-autostart");
        if(!flag && !npm::exists(path))storeAuto="off";
        if(flag && npm::exists(path)){
            const char* const* files=npm::storeHashesForKit(storeKit);
            std::string key="NBTPM-STORE-AUTOSTART-1\n"+c.firmware+"\n"+files[0]+"\n"+files[1]+"\n";
            if(npm::privateStoreText(path).compare(0,key.size(),key)==0)storeAuto="on";
        }
    }catch(const std::exception&){}
    std::string bootFile=layout.root+"/dev/shmem/nbtpm-bt-"+c.session+"-boot-ready";
    bool bootReady=false;
    try{bootReady=ramRead(bootFile,128)==c.digest+"\n";}catch(const std::exception&){}
    std::ostringstream out;
    std::string manager="unknown",ssh="unknown";
    int pid=-1;
    // Opening and closing our own lock file would release POSIX process locks.
    try{pid=serving?int(getpid()):int(npmcompanion::agentLockPid(layout));}catch(const std::exception&){}
    try{ssh=npmcompanion::processes("sshd").empty()?"off":"on";}catch(const std::exception&){}
    try{
        const std::vector<unsigned> hmi=npmcompanion::processes("HmiMain3D");
        if(hmi.size()==1 && !storeKit.empty()){
            struct stat lib=npm::regular(npm::fixedStorePath(layout,0),2*1024*1024);
            npm::QnxProcess process(hmi[0]);
            npm::modules::Observation observed=npm::modules::inspect(process,hmi[0],lib.st_dev,lib.st_ino);
            std::string state=npm::modules::presence(observed);
            if(state=="present")manager="running";
            if(state=="not_observed")manager="inactive";
        }
    }catch(const std::exception&){}
    out<<"NBTPM-HU-OVERVIEW-2\n"<<storeKit<<"\n"<<storeAuto<<"\n"<<npmcompanion::kInstalledAgentVersion<<"\n"
       <<(npmcompanion::agentAutostart(layout,c)?"on":"off")<<"\n"<<(bootReady?"observed":"unconfirmed")<<"\n"<<pid<<"\n"<<manager<<"\n"<<ssh<<"\nEND-NBTPM-HU-OVERVIEW\n";
    return out.str();
}
std::string startupInformation(const npm::Layout& layout,const npmcompanion::AgentConfig& c){
    const std::string boot=npm::storeBootSession(layout);
    std::string manager="unknown";
    try{
        if(!storeAutostartObserved(layout))manager="unconfirmed";
        else{
            manager="attempted";
            const std::vector<unsigned> hmi=npmcompanion::processes("HmiMain3D");
            if(hmi.size()==1){
                struct stat library=npm::regular(npm::fixedStorePath(layout,0),2*1024*1024);
                npm::QnxProcess process(hmi[0]);
                npm::modules::Observation observed=npm::modules::inspect(process,hmi[0],library.st_dev,library.st_ino);
                if(strcmp(npm::modules::presence(observed),"present")==0 && storeAutostartObserved(layout))manager="loaded";
            }
        }
    }catch(const std::exception&){}
    bool registered=false;
    try{registered=ramRead(layout.root+"/dev/shmem/nbtpm-bt-"+c.session+"-boot-ready",128)==c.digest+"\n";}
    catch(const std::exception&){}
    return "NBTPM-HU-STARTUP-1\n"+npm::shaBytes(c.session+"\n"+c.pin)+"\n"+boot+"\n"+manager+"\n"+
           (registered?"registered":"unconfirmed")+"\nEND-NBTPM-HU-STARTUP\n";
}
class Backend:public npmcompanion::Runtime {
    npm::Layout layout;std::string fp;uint64_t expires;bool persistent;
public:
    Backend(const std::string& fingerprint,uint64_t expiry,bool installed=false):fp(fingerprint),expires(expiry),persistent(installed){}
    npmcompanion::RuntimeStatus status(){
        npmcompanion::RuntimeStatus out;out.firmware=fp;uint64_t now=npmcompanion::nowMs();out.seconds=!persistent && now<expires?unsigned((expires-now)/1000):0;
        try{out.storeDigest=npm::verifiedStoreKit(layout);}catch(const std::exception&){}
        std::vector<unsigned> hmi=npmcompanion::processes("HmiMain3D");
        if(hmi.size()==1){
            out.hmiPid=hmi[0];struct stat s;if(lstat(npm::fixedStorePath(layout,0).c_str(),&s)==0){
                try{npm::QnxProcess process(hmi[0]);npm::modules::Observation observation=npm::modules::inspect(process,hmi[0],s.st_dev,s.st_ino);
                    const char* present=npm::modules::presence(observation);out.mapping=!strcmp(present,"not_observed")?0:!strcmp(present,"present")?1:2;
                }catch(const std::exception&){}
            }
        }
        out.mutations=(out.mapping==0 || (out.mapping==1 && !out.storeDigest.empty())) && (persistent || out.seconds>0);return out;
    }
    npm::uicatalog::Catalog inventory(){return npm::uicatalog::collect(layout);}
    void validateArchive(const npmcompanion::OfferData& offer,const std::string& archive){
        if(offer.kind=="agent"){
            npm::need(persistent,"BT013","Installed agent required");
            verifiedAgent(offer,archive);
            return;
        }
        if(offer.kind=="store"){npmcompanion::validateStoreArchive(archive);return;}
        if(offer.kind=="nbtpkg"){npmcompanion::validateNbtpkgArchive(archive);return;}
        throw npm::Error("BT007","Catalog package adapter is not enabled yet");
    }
    std::string commit(const npmcompanion::OfferData& offer,const std::string& archive){
        npm::need(!stopped && npmcompanion::nowMs()<expires,"BT010","Temporary lease expired");
        npm::need(npm::deviceFingerprint(layout)==fp,"BT010","HU firmware changed");
        if(offer.kind=="agent"){
            npm::need(persistent && pendingBinary.empty(),"BT013","Agent update unavailable");
            std::string bytes=verifiedAgent(offer,archive);
            pendingConfig=npmcompanion::installedAgent(layout);
            pendingConfig.digest=npm::shaBytes(bytes);
            pendingConfig.session=offer.operation;
            const std::string candidate=archive+".signed";
            npm::writeNew(candidate,bytes);
            pendingBinary=candidate;
            stopped=1;
            return "restarting\n";
        }
        if(offer.kind=="store") return npmcompanion::commitStore(offer,archive);
        if(offer.kind=="nbtpkg") return npmcompanion::commitNbtpkg(offer,archive);
        throw npm::Error("BT007","Unsupported installation adapter");
    }
    void stop(){if(persistent)npmcompanion::markAgentStopped(layout);stopped=1;}
    std::string startSsh(){return npmcompanion::startStockSsh();}
    npmcompanion::AgentState manageAgent(const std::string& action){
        npmcompanion::AgentState state;
        if(!npm::exists(npmcompanion::agentHome(layout))){npm::need(action=="status","BT011","Install the Bluetooth agent over ENET first");state.message="No installed Bluetooth agent";return state;}
        if(action=="remove"){npmcompanion::removeAgent(layout);stopped=1;state.message="Bluetooth agent and its phone enrollment removed. The store remains installed.";return state;}
        if(action=="enable" || action=="disable")npmcompanion::setAgentAutostart(layout,action=="enable");
        npmcompanion::AgentConfig c=npmcompanion::installedAgent(layout);state.installed=true;state.autostart=npmcompanion::agentAutostart(layout,c);
        if(action=="details"){state.message=agentInformation(layout,c,true);return state;}
        if(action=="startup"){state.message=startupInformation(layout,c);return state;}
        state.message=state.autostart?"Agent autostart enabled with the store. Store autostart must stay enabled.":"Agent autostart disabled. The current agent keeps running until stopped or the HU shuts down.";return state;
    }
};
bool readExact(nbt_companion::TlsStream& stream,void* buffer,unsigned length,uint64_t expiry,bool idle=false){
    unsigned done=0;uint64_t packetDeadline=idle?expiry:std::min(expiry,npmcompanion::nowMs()+20000);
    while(done<length && !stopped && npmcompanion::nowMs()<packetDeadline){
        int n=stream.Read((char*)buffer+done,int(std::min(16384U,length-done)),1000);
        if(n==nbt_companion::TlsStream::Timeout)continue;
        if(n<=0)return false;if(!done && idle)packetDeadline=std::min(expiry,npmcompanion::nowMs()+20000);done+=unsigned(n);
    }
    return done==length;
}
bool writeExact(nbt_companion::TlsStream& stream,const std::string& data){
    unsigned done=0;while(done<data.size()){int n=stream.Write(data.data()+done,int(std::min(size_t(16384),data.size()-done)),1000);if(n<=0)return false;done+=unsigned(n);}return true;
}
bool readKnock(int fd){
    const char* expected=npm_companion::kKnock;
    size_t received=0,length=sizeof(npm_companion::kKnock)-1;
    uint64_t deadline=npmcompanion::nowMs()+1000;
    while(!stopped && received<length && npmcompanion::nowMs()<deadline){
        struct pollfd p={fd,POLLIN,0};
        if(poll(&p,1,100)<=0)continue;
        char bytes[sizeof(npm_companion::kKnock)];
        ssize_t count=read(fd,bytes,length-received);
        if(count<0 && (errno==EAGAIN || errno==EINTR))continue;
        if(count<=0 || memcmp(bytes,expected+received,size_t(count))!=0)return false;
        received+=size_t(count);
    }
    return received==length;
}

int serve(const std::string& session,const std::string& pin,unsigned ttl,bool persistent=false,bool fromBoot=false){
    npm::Layout layout;std::string fp=npm::deviceFingerprint(layout);npm::need(npmApprovedHmiProfile(fp),"BT010","Unreviewed HU firmware");
    npm::need(npm::sha("/fs/sda0/opt/sys/lib/libsys_dsi_colibry.cpp-ne.so.8")=="adec5e17c4f4f4826de2eeee2aa2f3c5bf27de7e8edc3e107b79fa2ca6a88c10","BT010","Unreviewed DSI library");
    std::string client,certificate,key,error;
    if(persistent){
        npmcompanion::AgentConfig c=npmcompanion::installedAgent(layout);npm::need(c.session==session && c.pin==pin && c.firmware==fp,"BT011","Installed enrollment or firmware changed");
        client=npmcompanion::agentPrivate(npmcompanion::agentHome(layout)+"/client.pem");certificate=npmcompanion::agentPrivate(npmcompanion::agentHome(layout)+"/server.pem");key=npmcompanion::agentPrivate(npmcompanion::agentHome(layout)+"/server.key");
    }else{client=ramRead(prefix+"-client.pem",32768);npm::need(nbt_companion::CreateServerIdentity(certificate,key,error),"BT010","Cannot create secure identity: "+error);}
    ramText(prefix+"-server.pem",certificate,persistent && npm::exists(prefix+"-server.pem"));
    npm_companion::GapService gap;npm_companion::StartGuard guard;guard.nbtAadAbsent=true;
    npm::need(gap.start(guard),"BT010",gap.lastError());uint64_t expires=persistent?~uint64_t(0):npmcompanion::nowMs()+ttl*1000ULL,readyDeadline=npmcompanion::nowMs()+15000;
    while(!gap.registered() && !stopped && npmcompanion::nowMs()<readyDeadline){npm::need(gap.state()!=npm_companion::Failed,"BT010",gap.lastError());usleep(100000);}
    npm::need(gap.registered() && !stopped,"BT010","Bluetooth service registration did not complete");
    if(fromBoot){
        try{
            if(storeAutostartObserved(layout)){
                std::string marker=prefix+"-boot-ready";
                ramText(marker,npmcompanion::installedAgent(layout).digest+"\n",npm::exists(marker));
            }
        }catch(const std::exception& error){fprintf(stderr,"Boot observation unavailable: %.240s\n",error.what());}
    }
    publish(session,ttl,"waiting","Waiting for the enrolled phone to signal readiness",persistent && npm::exists(prefix+"-status"));
    Backend runtime(fp,expires,persistent);npmcompanion::Inbox inbox(layout,session);npm_companion::Candidate candidate;
    unsigned connections=0;
    while(!stopped && npmcompanion::nowMs()<expires && (persistent || connections<8)){
      bool found=false;
      while(!stopped && npmcompanion::nowMs()<expires){
        if(persistent)trimInstalledLog();
        if(gap.nextCandidate(candidate,200) || gap.pollCarLink(candidate)){found=true;break;}
        npm::need(gap.state()!=npm_companion::Failed,"BT010",gap.lastError());
      }
      if(!found || stopped)break;
      {
        const bool inbound=candidate.node.path!=npm_companion::kCarDialNode;
        struct stat before,opened;
        bool same=lstat(candidate.node.path.c_str(),&before)==0 && uint64_t(before.st_dev)==candidate.node.device &&
                  uint64_t(before.st_ino)==candidate.node.inode && S_ISCHR(before.st_mode);
        int fd=same?open(candidate.node.path.c_str(),O_RDWR|O_NONBLOCK):-1;
        if(fd<0 || fstat(fd,&opened)!=0 || opened.st_dev!=before.st_dev || opened.st_ino!=before.st_ino){
            if(fd>=0)close(fd);
            if(inbound)gap.finishPhoneLink(candidate,false);
            else gap.releaseCarLink();
            fprintf(stderr,"Bluetooth node went away before it could be opened\n");
            continue;
        }
        if(inbound){
            bool knocked=readKnock(fd);
            close(fd);
            gap.finishPhoneLink(candidate,knocked);
            continue;
        }
        ++connections;
        nbt_companion::TlsStream stream;
        bool authenticated=stream.OpenServerPem(fd,certificate,key,client,pin,15000);
        try{if(authenticated){
            publish(session,ttl,"connected","Mutually authenticated phone connected",true);
            npmcompanion::Session protocol(session,inbox,runtime);
            unsigned frames=0;
            while(!stopped && npmcompanion::nowMs()<expires && ++frames<=4096){
                std::string h(npmcompanion::HeaderSize,'\0');if(!readExact(stream,&h[0],unsigned(h.size()),expires,true))break;
                npmcompanion::Frame frame=npmcompanion::header(h);unsigned length=npmcompanion::be32((const unsigned char*)h.data()+16);frame.data.resize(length);
                if(length && !readExact(stream,&frame.data[0],length,expires))break;
                if(!writeExact(stream,npmcompanion::encode(protocol.dispatch(frame))))break;
            }
        }else if(connections<=8)fprintf(stderr,"companion TLS refused: %.300s\n",stream.LastError().c_str());
        }catch(...){stream.Close();close(fd);throw;}
        stream.Close();
        // The Bluetooth driver can invalidate the node when the phone hangs up.
        // Close once, then let releaseCarLink reset this connection.
        if(close(fd)<0)fprintf(stderr,"Bluetooth channel close failed (errno=%d); releasing link\n",errno);
        if((!authenticated && !persistent) || stopped || npmcompanion::nowMs()>=expires)break;
      }
      gap.releaseCarLink();
      publish(session,persistent?0:unsigned((expires-npmcompanion::nowMs())/1000),"waiting","Car link closed; waiting for another readiness signal",true);
    }
    gap.stop();publish(session,0,"stopped",persistent?"Installed agent stopped for this HU session":"Debug agent stopped; no autostart",true);return 0;
}
int launchInstalled(const npmcompanion::AgentConfig& c,unsigned delay,pid_t* trial=0){
    npm::Layout l;prefix="/dev/shmem/nbtpm-bt-"+c.session;
    unsigned running=npmcompanion::agentLockPid(l);
    if(running){
        npm::need(!trial,"BT011","Another Bluetooth agent acquired the lease");
        printf("NBTPM-BT-START-1\n%s\n%u\n0\nEND-NBTPM-BT-START\n",c.session.c_str(),running);return 0;
    }
    std::string logPath=prefix+"-log";struct stat before;bool present=lstat(logPath.c_str(),&before)==0;
    npm::need(present?npmcompanion::agentLogStat(before):errno==ENOENT,"BT011","Unsafe installed agent log");
    int null=open("/dev/null",O_RDWR),log=open(logPath.c_str(),O_WRONLY|O_APPEND|O_NONBLOCK|(present?0:(O_CREAT|O_EXCL)),0600);
    if(null<0 || log<0){if(null>=0)close(null);if(log>=0)close(log);throw npm::Error("BT011","Cannot open installed agent streams");}
    struct stat st;bool safe=fstat(log,&st)==0 && npmcompanion::agentLogStat(st) && (!present || (st.st_dev==before.st_dev && st.st_ino==before.st_ino));
    if(!safe){close(null);close(log);throw npm::Error("BT011","Unsafe installed agent log");}
    if(st.st_size>65536)ftruncate(log,0);
    publish(c.session,0,"starting","Installed agent starting",npm::exists(prefix+"-status"));
    std::string executable=npmcompanion::agentHome(l)+"/agent",wait=delay?"15":"0";
    char* args[]={(char*)executable.c_str(),(char*)"serve-installed",(char*)wait.c_str(),0};
    char* env[]={(char*)"PATH=/proc/boot:/bin:/usr/bin:/sbin:/usr/sbin",(char*)"LD_LIBRARY_PATH=/boot/lib:/lib:/usr/lib:/fs/sda0/opt/sys/lib",(char*)"LC_ALL=C",0};
    int map[]={null,log,log};inheritance inherited;memset(&inherited,0,sizeof(inherited));inherited.flags=SPAWN_SETGROUP|SPAWN_SETSIGMASK|SPAWN_SETSIGDEF|SPAWN_NOZOMBIE;inherited.pgroup=SPAWN_NEWPGROUP;sigemptyset(&inherited.sigmask);sigfillset(&inherited.sigdefault);
    pid_t child=spawn(executable.c_str(),3,map,&inherited,args,env);close(null);close(log);npm::need(child>0,"BT011","Cannot launch installed Bluetooth agent");
    if(trial)*trial=child;
    else printf("NBTPM-BT-START-1\n%s\n%d\n0\nEND-NBTPM-BT-START\n",c.session.c_str(),int(child));
    return 0;
}
void stopInstalledAgent(const npm::Layout& l){
    unsigned pid=npmcompanion::agentLockPid(l);
    if(!pid)return;
    npm::need(kill(pid,SIGTERM)==0,"BT011","Cannot stop the previous Bluetooth agent");
    uint64_t until=npmcompanion::nowMs()+8000;
    while(npmcompanion::agentLockPid(l) && npmcompanion::nowMs()<until)usleep(100000);
    npm::need(!npmcompanion::agentLockPid(l),"BT011","Previous agent has not stopped; files retained");
}
int updateInstalled(const npm::Layout& l,const std::string& binary,const npmcompanion::AgentConfig& request){
    npm::OperationLock operation(l.settingsRoot);
    npmcompanion::AgentUpdate swap(l,request.session);
    if(npm::exists(swap.backup)){
        npmcompanion::AgentConfig retained=npmcompanion::agentAt(swap.backup);
        npm::need(retained.pin==request.pin && retained.firmware==request.firmware,"BT011","Interrupted update belongs to a different enrollment");
        if(npm::exists(swap.home))npm::need(npmcompanion::sameEnrollment(retained,npmcompanion::agentAt(swap.home)),"BT011","Cannot correlate interrupted agent update");
        stopInstalledAgent(l);
        swap.restore(request);
        // A recovered trial may have been parked at this operation's stage.
        if(npm::exists(swap.stage))npmcompanion::removeAgentAt(swap.stage);
    }
    npmcompanion::AgentConfig old=npmcompanion::installedAgent(l);
    npm::need(old.pin==request.pin && old.firmware==request.firmware,"BT011","Installed agent belongs to a different phone or firmware");
    const bool reinstall=old.digest==request.digest;
    npmcompanion::AgentConfig next=swap.prepare(binary,request);
    try{
        stopInstalledAgent(l);
        swap.activate();
        npmcompanion::clearAgentStop(l);
        pid_t child=0;
        launchInstalled(next,0,&child);
        uint64_t until=npmcompanion::nowMs()+22000;
        std::ostringstream head;head<<"NBTPM-BT-LEASE-1\n"<<next.session<<"\n"<<child<<"\n0\n";
        bool ready=false;
        while(npmcompanion::nowMs()<until){
            if(npmcompanion::agentLockPid(l)==unsigned(child)){
                try{
                    std::string raw=ramRead(prefix+"-status",512);
                    ready=raw.find(head.str()+"waiting\n")==0 || raw.find(head.str()+"connected\n")==0;
                }catch(const std::exception&){}
            }
            if(ready)break;
            usleep(150000);
        }
        npm::need(ready,"BT011","New agent did not register its Bluetooth service");
        std::string retired=swap.home+"-previous";
        if(reinstall){
            // Preserve the last distinct build when replacing identical files.
            retired=swap.home+"-retired-"+request.session;
            npm::need(!npm::exists(retired),"BT011","Previous reinstall needs review");
        }else if(npm::exists(retired)){
            npm::need(npmcompanion::sameEnrollment(old,npmcompanion::agentAt(retired)),"BT011","Previous backup belongs to another enrollment");
            npmcompanion::removeAgentAt(retired);
        }
        npm::need(npm::fileRename(swap.backup,retired)==0,"BT011","Cannot retain previous agent");
        sync();
        if(reinstall)try{npmcompanion::removeAgentAt(retired);}catch(const std::exception& e){
            fprintf(stderr,"Identical agent backup retained: %.240s\n",e.what());
        }
        printf("NBTPM-BT-START-1\n%s\n%d\n0\nEND-NBTPM-BT-START\n",next.session.c_str(),int(child));
        return 0;
    }catch(const std::exception& failure){
        if(npm::exists(swap.backup)){
            stopInstalledAgent(l);
            swap.restore(request);
        }
        npmcompanion::clearAgentStop(l);
        pid_t restored=0;
        if(!npmcompanion::agentLockPid(l))launchInstalled(old,0,&restored);
        throw npm::Error("BT011",std::string("Previous agent retained after update failure: ")+failure.what());
    }
}
}
int main(int argc,char** argv){
    struct utsname u;if(geteuid()!=0 || uname(&u)!=0 || strcmp(u.sysname,"QNX") || (strcmp(u.nodename,"hu-omap") && strncmp(u.nodename,"hu-omap.",8)))return 2;
    if(argc>=2 && (!strcmp(argv[1],"boot") || !strcmp(argv[1],"start-installed") || !strcmp(argv[1],"serve-installed") || !strcmp(argv[1],"control"))){
        try{
            npm::Layout l;npmcompanion::AgentConfig c=npmcompanion::installedAgent(l);
            npm::need(npm::deviceFingerprint(l)==c.firmware && npmApprovedHmiProfile(c.firmware),"BT011","Installed agent firmware differs");prefix="/dev/shmem/nbtpm-bt-"+c.session;
            if(!strcmp(argv[1],"control")){
                npm::need(argc==3,"BT011","Agent action required");std::string action=argv[2];
                npm::need(action=="status" || action=="enable" || action=="disable" || action=="remove" || action=="details" || action=="startup","BT011","Unknown agent action");
                if(action=="details"){printf("%s",agentInformation(l,c).c_str());return 0;}
                if(action=="startup"){printf("%s",startupInformation(l,c).c_str());return 0;}
                if(action=="enable" || action=="disable")npmcompanion::setAgentAutostart(l,action=="enable");
                if(action=="remove"){
                    npmcompanion::setAgentAutostart(l,false);
                    unsigned pid=npmcompanion::agentLockPid(l);if(pid){npm::need(kill(pid,SIGTERM)==0,"BT011","Cannot stop installed agent");uint64_t until=npmcompanion::nowMs()+8000;while(npmcompanion::agentLockPid(l) && npmcompanion::nowMs()<until)usleep(100000);npm::need(!npmcompanion::agentLockPid(l),"BT011","Agent has not stopped; files retained");}
                    npmcompanion::removeAgent(l);
                }
                printf("NBTPM-BT-MANAGE-1\ninstalled=%u\nautostart=%u\nEND-NBTPM-BT-MANAGE\n",action=="remove"?0:1,action=="remove"?0:unsigned(npmcompanion::agentAutostart(l,c)));return 0;
            }
            if(!strcmp(argv[1],"boot")){
                npm::need(argc==2,"BT011","Unexpected boot parameters");return npmcompanion::claimAgentBoot(l,c)?launchInstalled(c,15):0;
            }
            if(!strcmp(argv[1],"start-installed") && argc==3){
                npm::need(c.session==argv[2],"BT011","Agent enrollment changed");
                npm::OperationLock operation(l.settingsRoot);
                npm::need(npmcompanion::sameEnrollment(c,npmcompanion::installedAgent(l)),"BT011","Agent enrollment changed");
                stopInstalledAgent(l);
                npmcompanion::clearAgentStop(l);
                return launchInstalled(c,0);
            }
            if(!strcmp(argv[1],"start-installed")){npm::need(argc==2,"BT011","Unexpected start parameters");npmcompanion::clearAgentStop(l);return launchInstalled(c,0);}
            npm::need(argc==3 && (!strcmp(argv[2],"0") || !strcmp(argv[2],"15")),"BT011","Invalid startup delay");
            int result=0;
            {
            npmcompanion::LeaseLock lease(l.settingsRoot);
            signal(SIGTERM,stopSignal);signal(SIGINT,stopSignal);signal(SIGPIPE,SIG_IGN);setvbuf(stdout,0,_IONBF,0);
            if(!strcmp(argv[2],"15"))for(unsigned i=0;i<150 && !stopped;++i)usleep(100000);
            result=stopped?0:serve(c.session,c.pin,0,true,!strcmp(argv[2],"15"));
            }
            if(pendingBinary.empty())return result;
            try{
                npm::need(npmcompanion::installedAgent(l).digest==c.digest,"BT013","Agent changed during update");
                result=updateInstalled(l,pendingBinary,pendingConfig);
                unlink(pendingBinary.c_str());
                return result;
            }catch(const std::exception& failure){
                unlink(pendingBinary.c_str());
                fprintf(stderr,"Bluetooth update: %.400s\n",failure.what());
                if(!npmcompanion::agentLockPid(l) && npmcompanion::installedAgent(l).digest==c.digest)
                    return launchInstalled(c,0);
                throw;
            }
        }catch(const std::exception& error){fprintf(stderr,"Installed agent: %.400s\n",error.what());try{if(!prefix.empty() && !npmcompanion::agentLockPid(npm::Layout()))publish(npmcompanion::installedAgent(npm::Layout(),false).session,0,"failed",error.what(),npm::exists(prefix+"-status"));}catch(...){}return 1;}
    }
    if(argc!=5 || (strcmp(argv[1],"serve") && strcmp(argv[1],"start") && strcmp(argv[1],"install")))return 2;
    std::string session=argv[2],pin=argv[3],duration=argv[4];
    if(!npmcompanion::operationId(session) || !npm::hex(pin) || duration.empty() || duration.size()>4 || duration.find_first_not_of("0123456789")!=std::string::npos)return 2;
    unsigned ttl=unsigned(strtoul(duration.c_str(),0,10));if(strcmp(argv[1],"install") && (ttl<30 || ttl>1800))return 2;
    prefix="/dev/shmem/nbtpm-bt-"+session;
    try{
        if(!strcmp(argv[1],"install")){
            npm::Layout l;npmcompanion::AgentConfig c;c.session=session;c.pin=pin;c.firmware=npm::deviceFingerprint(l);
            npm::need(npmApprovedHmiProfile(c.firmware) && ttl==0 && argv[0]==prefix+"-agent","BT011","Unsupported agent installation");
            c.digest=npm::sha(argv[0],8*1024*1024);
            if(npm::exists(npmcompanion::agentHome(l)) || npm::exists(npmcompanion::agentHome(l)+"-rollback"))
                return updateInstalled(l,argv[0],c);
            std::string certificate,key,error;npm::need(nbt_companion::CreateServerIdentity(certificate,key,error,3650),"BT011",error);
            c=npmcompanion::installAgent(l,argv[0],c,ramRead(prefix+"-client.pem",32768),certificate,key);npmcompanion::clearAgentStop(l);return launchInstalled(c,0);
        }
        if(!strcmp(argv[1],"start")){
            std::string executable=prefix+"-agent";npm::need(executable==argv[0],"BT010","Unexpected temporary agent executable");
            int null=open("/dev/null",O_RDWR),log=open((prefix+"-log").c_str(),O_WRONLY|O_CREAT|O_EXCL,0600);
            if(null<0 || log<0){if(null>=0)close(null);if(log>=0)close(log);throw npm::Error("BT010","Cannot reserve temporary agent streams");}
            char* args[]={(char*)executable.c_str(),(char*)"serve",argv[2],argv[3],argv[4],0};
            char* env[]={(char*)"PATH=/proc/boot:/bin:/usr/bin:/sbin:/usr/sbin",(char*)"LD_LIBRARY_PATH=/boot/lib:/lib:/usr/lib:/fs/sda0/opt/sys/lib",(char*)"LC_ALL=C",0};
            int map[]={null,log,log};inheritance inherited;memset(&inherited,0,sizeof(inherited));inherited.flags=SPAWN_SETGROUP|SPAWN_SETSIGMASK|SPAWN_SETSIGDEF;inherited.pgroup=SPAWN_NEWPGROUP;sigemptyset(&inherited.sigmask);sigfillset(&inherited.sigdefault);
            pid_t child=spawn(executable.c_str(),3,map,&inherited,args,env);close(null);close(log);npm::need(child>0,"BT010","Cannot launch temporary agent");
            printf("NBTPM-BT-START-1\n%s\n%d\n%u\nEND-NBTPM-BT-START\n",session.c_str(),int(child),ttl);return 0;
        }
        signal(SIGTERM,stopSignal);signal(SIGINT,stopSignal);signal(SIGPIPE,SIG_IGN);setvbuf(stdout,0,_IONBF,0);
        npm::Layout layout;npmcompanion::LeaseLock lease(layout.settingsRoot);
        return serve(session,pin,ttl);
    }catch(const std::exception& error){
        fprintf(stderr,"Temporary companion failed: %.400s\n",error.what());
        try{bool replace=npm::exists(prefix+"-status");publish(session,0,"failed",error.what(),replace);}catch(...){}
        return 1;
    }
}
