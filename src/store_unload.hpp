// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_STORE_UNLOAD_HPP
#define NBTPM_STORE_UNLOAD_HPP
#include "store_baseline.hpp"
#include "operation_lock.hpp"
#include "qnx_process.hpp"
#include "../hmi/approved_profiles.hpp"
#include <pthread.h>
namespace npm {
// Experimental, fixed NpmManager unload only. No remount, load, arm or reset.
class StoreUnload {
    Layout l;unsigned pid;uint64_t started;OperationLock* lock;
    std::string fp,kit,library;bool begun;
    mutable pthread_mutex_t observationLock;
    StoreUnload(const StoreUnload&);StoreUnload& operator=(const StoreUnload&);
    std::string file(const char* name) const{return l.settingsRoot.file(name);}
    static void absent(const std::string& p){path(p);need(!exists(p),"PM030","Stop/unresolved state blocks live unload: "+p);}
    std::string privateRead(const char* name,unsigned limit) const {
        std::string p=file(name);path(p);struct stat s=regular(p,limit);
        need(s.st_uid==geteuid() && s.st_nlink==1 && (s.st_mode&07777)==0600,"PM030","Unsafe trial state");return read(p,limit);
    }
    void stops() const {
        const char* markers[]={"hmi-disabled","hmi-arm","volume-uncertain","registered-start.next-checkpoint"};
        for(unsigned i=0;i<4;++i)absent(file(markers[i]));
        absent(l.state+"/pending");absent(l.state+"-plugin.lock");absent(parent(l.settings())+"/nbtpm-bootstrap.lock");
        std::vector<std::string> mounts=entries(l.root+"/mnt");
        for(size_t i=0;i<mounts.size();++i)if(mounts[i].substr(0,5)=="umass")absent(l.root+"/mnt/"+mounts[i]+"/NBT_SAFE_MODE");
    }
    modules::Observation snapshot(){
        struct stat s=regular(fixedStorePath(l,0),1024*1024);
        QnxProcess process(pid);return modules::inspect(process,pid,s.st_dev,s.st_ino);
    }
    static bool complete(const modules::Observation& o){return o.processStable && o.mapsStable && !o.first.unresolved && !o.second.unresolved;}
    void loaded(){
        modules::Observation o=snapshot();modules::describe(o,"unload-loaded");
        need(complete(o) && (!started || started==o.before.started),"PM030","HMI identity or module coverage is incomplete/changed; no unload sent");
        need(!strcmp(modules::presence(o),"present"),"PM030","The store library is not loaded. Start the store before a live unload test; no unload sent");
        pthread_mutex_lock(&observationLock);started=o.before.started;pthread_mutex_unlock(&observationLock);
    }
    void verify(){
        stops();need(verifiedStoreKit(l)==kit && deviceFingerprint(l)==fp,"PM030","Store kit or firmware changed");
        need(privateRead("hmi-attempt",256)==fp+"\n","PM030","No matching consumed native attempt");
        const std::string identity=fp+"\n"+sha(fixedStorePath(l,1))+"\n"+library+"\n";
        const std::string trial=privateRead("boot-trial",4096);
        need(trial==identity || trial==fp+"\n"+storeFileDigest(fixedStorePath(l,1),1)+"\n"+library+"\n","PM030","Loaded trial identity differs");
        loaded();
    }
public:
    unsigned afterPid,samples,seconds;uint64_t afterStarted;
    const char* observation;const char* mappingAfter;
    explicit StoreUnload(unsigned selected,const Layout& layout=Layout()):l(layout),pid(selected),started(0),lock(0),begun(false),afterPid(0),samples(0),seconds(0),afterStarted(0),observation("not_started"),mappingAfter("unknown"){
        need(pthread_mutex_init(&observationLock,0)==0,"PM030","Cannot initialize observation lock");
        need(pid>0,"PM030","Invalid HMI PID");fp=deviceFingerprint(l);
#ifndef NBTPM_HOST
        need(fp=="fbf96a078cfb92ba1dccdd0e1ac98565651a40890ee45450e3fea74df82408f2" && npmApprovedHmiProfile(fp),"PM030","Live unload is restricted to the reviewed firmware");
#else
        need(!l.root.empty(),"PM030","Host fixture root required");
#endif
        kit=verifiedStoreKit(l);library=sha(fixedStorePath(l,0));verify();
        absent(file("store-unload-attempt"));absent(file("store-unload-ack"));absent(file("store-unload-result"));
    }
    ~StoreUnload(){delete lock;pthread_mutex_destroy(&observationLock);}
    void begin(){
        need(!begun,"PM030","No repeated live unload");lock=new OperationLock(l.settingsRoot);
        absent(file("store-unload-attempt"));verify();
        std::ostringstream record;record<<"NBTPM-STORE-UNLOAD-1\n"<<fp<<"\n"<<kit<<"\n"<<library<<"\n"<<pid<<"\n"<<started<<"\n";
        writeNew(file("store-unload-attempt"),record.str());sync();begun=true;
        // sync and journal publication can take time; the send boundary needs
        // a fresh positive loaded-state/process observation too.
        loaded();
    }
    void observe() {
        need(begun,"PM030","No unload acknowledgement without an attempt");
        writeNew(file("store-unload-ack"),"NBTPM-STORE-UNLOAD-ACK-1\n");sync();
        pthread_mutex_lock(&observationLock);observation="unconfirmed";pthread_mutex_unlock(&observationLock);
        struct timespec start,now,pause={1,0};
        if(clock_gettime(CLOCK_MONOTONIC,&start)!=0)return;
        try {
            for(;;){
                modules::Observation o=snapshot();
                if(!complete(o) || o.before.started!=started || o.after.started!=started)modules::describe(o,"unload-after");
                pthread_mutex_lock(&observationLock);afterPid=o.after.pid;afterStarted=o.after.started;pthread_mutex_unlock(&observationLock);
                need(complete(o) && o.before.started==started && o.after.started==started,"PM030","HMI identity or map coverage changed after unload");
                pthread_mutex_lock(&observationLock);mappingAfter=modules::presence(o);++samples;pthread_mutex_unlock(&observationLock);
                need(clock_gettime(CLOCK_MONOTONIC,&now)==0,"PM030","Observation clock unavailable");
                int64_t elapsed=int64_t(now.tv_sec-start.tv_sec)*1000000000LL+int64_t(now.tv_nsec-start.tv_nsec);
                need(elapsed>=0,"PM030","Observation clock went backwards");
                pthread_mutex_lock(&observationLock);seconds=unsigned(elapsed/1000000000LL);pthread_mutex_unlock(&observationLock);
                if(seconds>=20 && samples>=2)break;
                while(nanosleep(&pause,&pause)!=0 && errno==EINTR){}pause.tv_sec=1;pause.tv_nsec=0;
            }
            pthread_mutex_lock(&observationLock);observation=!strcmp(mappingAfter,"not_observed")?"unmapped":"still_mapped";pthread_mutex_unlock(&observationLock);
        }catch(const std::exception& error){pthread_mutex_lock(&observationLock);observation="unconfirmed";mappingAfter="unknown";pthread_mutex_unlock(&observationLock);fprintf(stderr,"Post-unload observation: %.300s\n",error.what());}
        std::ostringstream result;result<<"NBTPM-STORE-UNLOAD-RESULT-1\n"<<observation<<"\n"<<samples<<"\n"<<seconds<<"\n";
        writeNew(file("store-unload-result"),result.str());sync();
    }
    void fields() const {
        pthread_mutex_lock(&observationLock);
        printf("hmi_pid=%u\nhmi_start_time_ns=%llu\nhmi_after_pid=%u\nhmi_after_start_time_ns=%llu\n",pid,(unsigned long long)started,afterPid,(unsigned long long)afterStarted);
        printf("kit_digest=%s\nlibrary_sha256=%s\nmapping_before=present\nmapping_after=%s\nobservations=%u\nobservation_seconds=%u\nobservation_status=%s\n",kit.c_str(),library.c_str(),mappingAfter,samples,seconds,observation);
        pthread_mutex_unlock(&observationLock);
    }
};
}
#endif
