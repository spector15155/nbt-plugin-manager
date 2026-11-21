// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Explicit RAM-only debug process. No boot hooks, autostart or persistent credentials.
#ifndef NBTPM_COMPANION_LAB
#error Companion agent is an explicit lab build.
#endif
#include "session.hpp"
#include "store_commit.hpp"
#include "gap_service.hpp"
#include "spp_gate.hpp"
#include "tls_stream.h"
#include "lease_lock.hpp"
#include "../src/qnx_process.hpp"
#include "../src/store_baseline.hpp"
#include "../hmi/approved_profiles.hpp"
#include <sys/utsname.h>
#include <signal.h>

namespace {
volatile sig_atomic_t stopped=0;
void stopSignal(int){stopped=1;}
std::string prefix;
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
class Backend:public npmcompanion::Runtime {
    npm::Layout layout;std::string fp;uint64_t expires;
public:
    Backend(const std::string& fingerprint,uint64_t expiry):fp(fingerprint),expires(expiry){}
    npmcompanion::RuntimeStatus status(){
        npmcompanion::RuntimeStatus out;out.firmware=fp;uint64_t now=npmcompanion::nowMs();out.seconds=now<expires?unsigned((expires-now)/1000):0;
        try{out.storeDigest=npm::verifiedStoreKit(layout);}catch(const std::exception&){}
        std::vector<unsigned> hmi=npmcompanion::processes("HmiMain3D");
        if(hmi.size()==1){
            out.hmiPid=hmi[0];struct stat s;if(lstat(npm::fixedStorePath(layout,0).c_str(),&s)==0){
                try{npm::QnxProcess process(hmi[0]);npm::modules::Observation observation=npm::modules::inspect(process,hmi[0],s.st_dev,s.st_ino);
                    const char* present=npm::modules::presence(observation);out.mapping=!strcmp(present,"not_observed")?0:!strcmp(present,"present")?1:2;
                }catch(const std::exception&){}
            }
        }
        out.mutations=out.mapping==0 && out.seconds>0;return out;
    }
    npm::uicatalog::Catalog inventory(){return npm::uicatalog::collect(layout);}
    void validateArchive(const npmcompanion::OfferData& offer,const std::string& archive){
        npm::need(offer.kind=="store","BT007","Catalog package adapter is not enabled yet");
        npmcompanion::validateStoreArchive(archive);
    }
    std::string commit(const npmcompanion::OfferData& offer,const std::string& archive){
        npm::need(!stopped && npmcompanion::nowMs()<expires,"BT010","Temporary lease expired");
        npm::need(npmcompanion::processes("nbt-aad").empty(),"BT010","Stop Android Auto before Bluetooth debugging");
        npm::need(npm::deviceFingerprint(layout)==fp,"BT010","HU firmware changed");
        npm::need(offer.kind=="store","BT007","Unsupported installation adapter");
        return npmcompanion::commitStore(offer,archive);
    }
    void stop(){stopped=1;}
};
bool readExact(nbt_companion::TlsStream& stream,void* buffer,unsigned length,uint64_t expiry,bool idle=false){
    unsigned done=0;uint64_t packetDeadline=idle?expiry:std::min(expiry,npmcompanion::nowMs()+20000);
    while(done<length && !stopped && npmcompanion::nowMs()<packetDeadline){
        int n=stream.Read((char*)buffer+done,int(std::min(16384U,length-done)),1000);
        if(n==nbt_companion::TlsStream::Timeout){
            npm::need(npmcompanion::processes("nbt-aad").empty(),"BT010","Android Auto started during standalone lease");continue;
        }
        if(n<=0)return false;if(!done && idle)packetDeadline=std::min(expiry,npmcompanion::nowMs()+20000);done+=unsigned(n);
    }
    return done==length;
}
bool writeExact(nbt_companion::TlsStream& stream,const std::string& data){
    unsigned done=0;while(done<data.size()){int n=stream.Write(data.data()+done,int(std::min(size_t(16384),data.size()-done)),1000);if(n<=0)return false;done+=unsigned(n);}return true;
}
int serve(const std::string& session,const std::string& pin,unsigned ttl){
    npm::Layout layout;npmcompanion::LeaseLock lease(layout.settingsRoot);std::string fp=npm::deviceFingerprint(layout);npm::need(npmApprovedHmiProfile(fp),"BT010","Unreviewed HU firmware");
    npm::need(npm::sha("/fs/sda0/opt/sys/lib/libsys_dsi_colibry.cpp-ne.so.8")=="adec5e17c4f4f4826de2eeee2aa2f3c5bf27de7e8edc3e107b79fa2ca6a88c10","BT010","Unreviewed DSI library");
    npm::need(npmcompanion::processes("nbt-aad").empty(),"BT010","Stop Android Auto before starting the temporary agent");
    std::string client=ramRead(prefix+"-client.pem",32768),certificate,key,error;
    npm::need(nbt_companion::CreateServerIdentity(certificate,key,error),"BT010","Cannot create secure identity: "+error);
    ramText(prefix+"-server.pem",certificate);
    npm_companion::SppGate mediaGate;std::string gateError;
    npm::need(mediaGate.attach("/dev/btspp0",&gateError),"BT010",gateError.empty()?std::string("Bluetooth media gate did not attach"):gateError);
    npm_companion::GapService gap;npm_companion::StartGuard guard;guard.nbtAadAbsent=true;
    npm::need(gap.start(guard),"BT010",gap.lastError());uint64_t expires=npmcompanion::nowMs()+ttl*1000ULL,readyDeadline=npmcompanion::nowMs()+15000;
    while(!gap.registered() && !stopped && npmcompanion::nowMs()<readyDeadline){npm::need(gap.state()!=npm_companion::Failed,"BT010",gap.lastError());usleep(100000);}
    npm::need(gap.registered() && !stopped,"BT010","Bluetooth service registration did not complete");
    publish(session,ttl,"waiting","Temporary standalone Bluetooth; Android Auto must stay stopped",false);
    Backend runtime(fp,expires);npmcompanion::Inbox inbox(layout,session);npm_companion::Candidate candidate;
    unsigned connections=0;
    while(!stopped && npmcompanion::nowMs()<expires && connections<8){
      bool found=false;
      while(!stopped && npmcompanion::nowMs()<expires){
        npm::need(npmcompanion::processes("nbt-aad").empty(),"BT010","Android Auto started; stopping standalone agent");
        if(gap.nextCandidate(candidate,1000)){found=true;break;}
        npm::need(gap.state()!=npm_companion::Failed,"BT010",gap.lastError());
      }
      if(!found || stopped)break;
      ++connections;
      {
        struct stat before;npm::need(lstat(candidate.node.path.c_str(),&before)==0 && uint64_t(before.st_dev)==candidate.node.device && uint64_t(before.st_ino)==candidate.node.inode && S_ISCHR(before.st_mode),"BT010","Bluetooth candidate changed");
        int fd=open(candidate.node.path.c_str(),O_RDWR|O_NONBLOCK);npm::need(fd>=0,"BT010","Cannot open uniquely correlated Bluetooth node");
        struct stat opened;if(fstat(fd,&opened)!=0 || opened.st_dev!=before.st_dev || opened.st_ino!=before.st_ino){close(fd);throw npm::Error("BT010","Bluetooth descriptor identity differs");}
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
                npm::need(npmcompanion::processes("nbt-aad").empty(),"BT010","Android Auto started; Bluetooth operations stopped");
                if(!writeExact(stream,npmcompanion::encode(protocol.dispatch(frame))))break;
            }
        }else fprintf(stderr,"companion TLS refused: %.300s\n",stream.LastError().c_str());
        }catch(...){stream.Close();close(fd);throw;}
        stream.Close();npm::need(close(fd)==0,"BT010","Bluetooth stream close unconfirmed");
        if(!authenticated || stopped || npmcompanion::nowMs()>=expires)break;
      }
      // A disconnected link is never reused. Reconnect is allowed only after
      // every shared node disappears and only for the original phone address.
      uint64_t clearDeadline=std::min(expires,npmcompanion::nowMs()+5000);bool clear=false;
      while(!stopped && npmcompanion::nowMs()<clearDeadline){
        clear=true;for(unsigned i=0;i<8;++i){std::ostringstream path;path<<"/dev/btspp"<<i;struct stat s;
            if(lstat(path.str().c_str(),&s)==0)clear=false;else npm::need(errno==ENOENT,"BT010","Cannot inspect disconnected Bluetooth node");}
        if(clear)break;usleep(100000);
      }
      npm::need(clear,"BT010","Bluetooth node remained after disconnect; no reconnect attempted");
      npm_companion::RearmGuard again;again.nbtAadAbsent=npmcompanion::processes("nbt-aad").empty();again.previousStreamClosed=true;again.expectedPhoneAddress=candidate.address;
      npm::need(gap.rearm(again),"BT010",gap.lastError());
      publish(session,unsigned((expires-npmcompanion::nowMs())/1000),"waiting","Reconnect the same enrolled phone within 30 seconds",true);
    }
    gap.stop();publish(session,0,"stopped","Debug agent stopped; no autostart",true);return 0;
}
}
int main(int argc,char** argv){
    if(argc!=5 || (strcmp(argv[1],"serve") && strcmp(argv[1],"start")))return 2;
    std::string session=argv[2],pin=argv[3],duration=argv[4];
    if(!npmcompanion::operationId(session) || !npm::hex(pin) || duration.empty() || duration.size()>4 || duration.find_first_not_of("0123456789")!=std::string::npos)return 2;
    unsigned ttl=unsigned(strtoul(duration.c_str(),0,10));if(ttl<30 || ttl>1800)return 2;
    struct utsname u;if(geteuid()!=0 || uname(&u)!=0 || strcmp(u.sysname,"QNX") || (strcmp(u.nodename,"hu-omap") && strncmp(u.nodename,"hu-omap.",8)))return 2;
    prefix="/dev/shmem/nbtpm-bt-"+session;
    try{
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
        return serve(session,pin,ttl);
    }catch(const std::exception& error){
        fprintf(stderr,"Temporary companion failed: %.400s\n",error.what());
        try{bool replace=npm::exists(prefix+"-status");publish(session,0,"failed",error.what(),replace);}catch(...){}
        return 1;
    }
}
