// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Separate process. Default build subscribes only. Registration sends DSI requests
// F and 10. The version build sends one HMIVersionInfo Get. The load build sends
// one NpmManager PluginLoad. Neither changes autostart or retries.
#if defined(NBTPM_STORE_INSTALL) || defined(NBTPM_STORE_UNLOAD)
#define NBTPM_REGISTERED_CHECK 1
#endif
#if defined(NBTPM_PLUGIN_CONTROL)
#define NBTPM_LOAD_CHECK 1
#endif
#if defined(NBTPM_LOAD_CHECK) || defined(NBTPM_REGISTERED_CHECK)
#define NBTPM_HAS_OUTPUT 1
#define NBTPM_VERSION_QUERY 0
#define NBTPM_LOAD_QUERY 1
#elif defined(NBTPM_VERSION_CHECK)
#define NBTPM_HAS_OUTPUT 1
#define NBTPM_VERSION_QUERY 1
#define NBTPM_LOAD_QUERY 0
#elif defined(NBTPM_REGISTRATION_CHECK)
#define NBTPM_HAS_OUTPUT 1
#define NBTPM_VERSION_QUERY 0
#define NBTPM_LOAD_QUERY 0
#else
#define NBTPM_HAS_OUTPUT 0
#define NBTPM_VERSION_QUERY 0
#define NBTPM_LOAD_QUERY 0
#endif
#include "fs.hpp"
#include "transport_library.hpp"
#include "manual_protocol.hpp"
#if NBTPM_LOAD_QUERY
#include "../hmi/start_guard.hpp"
#include "store_manifest.hpp"
#include "operation_lock.hpp"
#include <iostream>
#if defined(NBTPM_REGISTERED_CHECK)
#if defined(NBTPM_STORE_UNLOAD)
#include "store_unload.hpp"
#elif defined(NBTPM_STORE_INSTALL)
#include "store_install.hpp"
#include "store_session_start.hpp"
#include "qnx_process.hpp"
#else
#include "registered_start.hpp"
#endif
#endif
#endif
#include <dlfcn.h>
#include <pthread.h>
#include <sys/utsname.h>
#if defined(NBTPM_PLUGIN_CONTROL)
#include "ui_catalog.hpp"
static bool controlUnload=false;
static std::string controlName;
#endif

namespace {
typedef void (*Ctor)(void*);
typedef void (*ClientCtor)(void*, const char*, const char*, int, int);
typedef void (*Add)(void*, void*);
typedef void (*Notify)(void*, unsigned);
struct Adapter { Ctor connection, start; ClientCtor client; Add add; Notify notify; void** table; } api;
#if NBTPM_HAS_OUTPUT
typedef void (*StreamCtor)(void*,void*,void*,int,unsigned,unsigned,unsigned,const void*,const void*,int);
typedef void (*StreamWrite)(void*,const void*,unsigned);
typedef int (*StreamSend)(void*,int);
struct OutputApi { StreamCtor construct; StreamWrite write; StreamSend send; Ctor destroy; } output;
const int registrationSequence=0x4e504d31;
bool registrationSent=false,registrationSeen=false,unregisterSent=false;
uint32_t registeredClient=0xffffffffU;uint16_t registeredDevice=0;
int registrationSendRc=-999,unregisterSendRc=-999;
#if NBTPM_VERSION_QUERY || NBTPM_LOAD_QUERY
void releaseClient();
#endif
#if NBTPM_VERSION_QUERY
const int versionSequence=0x4e504d32;
bool versionSubmitted=false,versionSeen=false;
int versionSendRc=-999;unsigned versionOperation=0;
uint16_t versionSource=0,versionDestination=0;
int versionRequest();
#elif NBTPM_LOAD_QUERY
const int loadSequence=0x4e504d33;
bool loadSubmitted=false,loadSeen=false;
bool permissionMissing=false;
int loadSendRc=-999;unsigned loadOperation=0,loadResult=255;
uint16_t loadSource=0,loadDestination=0;
int loadRequest();
#if defined(NBTPM_REGISTERED_CHECK)
#if defined(NBTPM_STORE_UNLOAD)
npm::StoreUnload* registeredTrial=0;
#elif defined(NBTPM_STORE_INSTALL)
npm::StoreInstall* registeredTrial=0;
npm::StoreSessionStart* sessionTrial=0;
bool sessionStartMode=false,sessionRestartMode=false;
void trialBegin(){if(sessionTrial)sessionTrial->begin();else registeredTrial->begin();}
void trialHandoff(){if(sessionTrial)sessionTrial->handoff();else registeredTrial->handoff();}
void trialBeforeUnload(){if(sessionTrial)sessionTrial->beforeUnload();else registeredTrial->beforeUnload();}
void trialAfterUnload(){if(sessionTrial)sessionTrial->afterUnload();else registeredTrial->afterUnload();}
uint64_t inactiveStore(unsigned pid,uint64_t started,uint64_t dev,uint64_t ino){
    npm::QnxProcess process(pid);npm::modules::Observation o=npm::modules::inspect(process,pid,dev,ino);
    npm::modules::describe(o,"install-inactive");
    npm::need(!strcmp(npm::modules::presence(o),"not_observed") && (!started || started==o.before.started),"PM029","Store is loaded or HMI module coverage is incomplete. Restart HU normally, leave the store unopened and retry before any installation attempt.");
    return o.before.started;
}
uint64_t hotStoreCheck(unsigned pid,uint64_t started,uint64_t dev,uint64_t ino){
    npm::QnxProcess process(pid);
    npm::modules::Observation observation=npm::modules::inspect(process,pid,dev,ino);
    npm::need(observation.processStable && observation.before.started &&
              (!started || observation.before.started==started) &&
              (strcmp(npm::modules::presence(observation),"unknown")!=0),
              "PM029","Cannot verify the HMI and Manager mapping before unload");
    return observation.before.started;
}
uint64_t runningStore(unsigned pid,uint64_t started,uint64_t dev,uint64_t ino){
    npm::QnxProcess process(pid);
    npm::modules::Observation o=npm::modules::inspect(process,pid,dev,ino);
    npm::need(o.processStable && o.before.started && (!started || started==o.before.started) &&
              !strcmp(npm::modules::presence(o),"present"),"PM035","Store is not confirmed running. Refresh HU details.");
    return o.before.started;
}
uint64_t hotStoreUnmapped(unsigned pid,uint64_t started,uint64_t dev,uint64_t ino){
    for(unsigned attempt=0;attempt<8;++attempt){
        npm::QnxProcess process(pid);
        npm::modules::Observation observation=npm::modules::inspect(process,pid,dev,ino);
        npm::need(observation.processStable && observation.before.started==started,
                  "PM029","HMI changed during Manager unload");
        if(!strcmp(npm::modules::presence(observation),"not_observed"))return started;
        usleep(250000);
    }
    throw npm::Error("PM029","Manager mapping remained present or unconfirmed after unload. Files were not replaced.");
}
bool unloadAccepted();
#else
npm::RegisteredStart* registeredTrial=0;
#endif
bool unloadSubmitted=false,unloadSeen=false,trialRenewed=false,journalWritten=false;
int unloadSendRc=-999;unsigned unloadOperation=0,unloadResult=255;
uint16_t unloadSource=0,unloadDestination=0;
int unloadRequest();
#if defined(NBTPM_STORE_INSTALL)
bool unloadAccepted(){return (unloadOperation==13 && unloadResult==0) || (registeredTrial && registeredTrial->allowMissingRegistration() && unloadOperation==9 && unloadResult==4);}
#endif
#endif
void checkUsbStart(const npm::Layout& layout) {
    std::vector<std::string> mounts=npm::entries(layout.root+"/mnt");
    for(size_t i=0;i<mounts.size();++i)if(mounts[i].substr(0,5)=="umass"){
        std::string stop=layout.root+"/mnt/"+mounts[i]+"/NBT_SAFE_MODE";npm::path(stop);
        npm::need(!npm::exists(stop),"PM022","USB safe-mode marker blocks startup");
    }
}
bool loadPermissionAt(const npm::Layout& layout) {
    try {
        permissionMissing=false;
        const std::string base=layout.settings()+"/";
        checkUsbStart(layout);
#if !defined(NBTPM_REGISTERED_CHECK)
        npm::need(!npm::exists(layout.settingsRoot.file("registered-start-attempt")),"PM026",
                  "A registered-start attempt is journaled; ordinary loads and permission checks cannot authorize a retry");
#endif
        struct statvfs settingsVolume;
        npm::need(statvfs(base.c_str(),&settingsVolume)==0,"PM010","Cannot inspect settings volume mount flags");
        npm::need(!(settingsVolume.f_flag&ST_RDONLY),"PM010","Settings volume is read-only; one-shot state cannot be written or consumed");
        if(!npm::exists(layout.settingsRoot.file("hmi-arm")) && !npm::exists(base+"hmi-disabled") &&
           !npm::exists(base+"hmi-attempt") && !npm::exists(base+"boot-attempt") &&
           !npm::exists(base+"volume-uncertain") && !npm::exists(layout.state+"/pending") &&
           npm::exists(layout.plugins+"/NpmManager/NpmManager.manifest") && npm::exists(layout.plugins+"/NpmManager/libNpmManager.so")) {
            permissionMissing=true;
            fprintf(stderr,"One-shot permission has not been issued. Use Allow one start; no load request sent.\n");return false;
        }
        std::string fingerprint;
        if (!npmguard::ready(layout,true,(long)time(NULL),&fingerprint)) {
            fprintf(stderr,"Start permission denied: missing, expired, consumed or inconsistent arm/checkpoint\n");return false;
        }
        npm::need(npmApprovedHmiProfile(fingerprint),"PM002","Incompatible HMI layout; no load request");
        npm::need(!npm::exists(base+"volume-uncertain") && !npm::exists(layout.state+"/pending"),"PM010","Unfinished operation blocks startup");
        const std::string folder=layout.plugins+"/NpmManager";
        std::string identity=fingerprint+"\n"+npm::storeFileDigest(folder+"/NpmManager.manifest",1)+"\n"+npm::sha(folder+"/libNpmManager.so")+"\n";
        struct stat trial=npm::regular(base+"boot-trial",4096);
        npm::need(trial.st_uid==geteuid() && !(trial.st_mode&0077) && trial.st_nlink==1 && npm::read(base+"boot-trial",4096)==identity,
                  "PM022","Installed plugin differs from the armed trial");
        std::istringstream arm(npm::read(layout.settingsRoot.file("hmi-arm"),256));
        std::string magic,armedFingerprint,extra;long issued=0,now=(long)time(NULL);
        npm::need(bool(arm>>magic>>armedFingerprint>>issued) && !(arm>>extra) && magic=="NBTPM-HMI-1" &&
                  armedFingerprint==fingerprint && issued>0 && now>=issued && now-issued<=60,
                  "PM022","Start permission expired or changed during verification");
        npm::need(!npm::exists(layout.settingsRoot.file("hmi-disabled")) && !npm::exists(layout.settingsRoot.file("hmi-attempt")) &&
                  !npm::exists(layout.settingsRoot.file("volume-uncertain")) && !npm::exists(layout.state+"/pending"),
                  "PM022","Guard state changed during verification");
        checkUsbStart(layout);
        return true;
    } catch(const std::exception& e) {fprintf(stderr,"Start permission denied: %.400s\n",e.what());return false;}
    catch(...) {fprintf(stderr,"Start permission denied: unknown check failure\n");return false;}
}
bool loadPermission() { return loadPermissionAt(npm::Layout()); }
// Internal seam for host tests; no command-line override is exposed.
bool (*checkLoadPermission)()=loadPermission;
#endif
int registrationRequest(bool remove);
#endif
pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
bool attached = false, subscribed = false, gotDevice = false, gotComm = false, gotRegistry = false;
uint16_t device = 0; uint32_t comm = 0;
uint32_t lastId = 0, lastType = 0, lastCapacity = 0, lastSize = 0, lastCursor = 0, lastError = 0;
std::vector<npm::manual::Target> targets;
void* clientObject = 0;
const char* currentStage = "preflight";
void stage(const char* value) { pthread_mutex_lock(&lock); currentStage=value; pthread_mutex_unlock(&lock); }
void __attribute__((noreturn)) finish(const char* status) {
    pthread_mutex_lock(&lock);
#if defined(NBTPM_REGISTERED_CHECK)
    #if defined(NBTPM_STORE_UNLOAD)
    printf("NBTPM-STORE-UNLOAD-1\n");
#elif defined(NBTPM_STORE_INSTALL)
    printf(sessionStartMode?"NBTPM-STORE-START-1\n":"NBTPM-STORE-INSTALL-1\n");
#else
    printf("NBTPM-MANUAL-REGISTERED-1\n");
#endif
#elif NBTPM_LOAD_QUERY
    printf("NBTPM-MANUAL-LOAD-1\n");
#elif NBTPM_VERSION_QUERY
    printf("NBTPM-MANUAL-VERSION-1\n");
#elif NBTPM_HAS_OUTPUT
    printf("NBTPM-MANUAL-REGISTRATION-1\n");
#else
    printf("NBTPM-MANUAL-DISCOVERY-2\n");
#endif
    printf("status=%s\nstage=%s\nattached=%u\nsubscriptions=%u\n", status, currentStage, attached?1:0, subscribed?1:0);
    printf("device_seen=%u\ndevice=%u\ncomm_seen=%u\ncomm=%u\nregistry_seen=%u\n",
           gotDevice?1:0, unsigned(device), gotComm?1:0, unsigned(comm), gotRegistry?1:0);
    printf("last_id=%u\nlast_type=%u\nlast_capacity=%u\nlast_size=%u\nlast_cursor=%u\nlast_error=%u\ntargets=%u\n",
           unsigned(lastId),unsigned(lastType),unsigned(lastCapacity),unsigned(lastSize),unsigned(lastCursor),unsigned(lastError),unsigned(targets.size()));
    for (size_t i = 0; i < targets.size(); ++i) printf("target=%u,%u\n", unsigned(targets[i].address), unsigned(targets[i].instance));
#if NBTPM_LOAD_QUERY
    printf("registration_requests=%u\nregistration_sequence=%u\nregistration_send_rc=%d\nregistration_seen=%u\nregistered_client=%u\nregistered_device=%u\nunregister_requests=%u\nunregister_send_rc=%d\nmost_messages_requested=%u\nload_requests=%u\nload_send_rc=%d\nload_seen=%u\nload_operation=%u\nload_result=%u\nload_source=%u\nload_destination=%u\n",
           registrationSent?1:0,unsigned(registrationSequence),registrationSendRc,registrationSeen?1:0,
           unsigned(registeredClient),unsigned(registeredDevice),unregisterSent?1:0,unregisterSendRc,
#if defined(NBTPM_REGISTERED_CHECK)
           unsigned(loadSubmitted)+unsigned(unloadSubmitted),
#else
           loadSubmitted?1:0,
#endif
           loadSubmitted?1:0,loadSendRc,loadSeen?1:0,loadOperation,loadResult,
           unsigned(loadSource),unsigned(loadDestination));
#if defined(NBTPM_REGISTERED_CHECK)
    printf("unload_requests=%u\nunload_send_rc=%d\nunload_seen=%u\nunload_operation=%u\nunload_result=%u\nunload_source=%u\nunload_destination=%u\ntrial_renewed=%u\njournal_written=%u\n",
           unloadSubmitted?1:0,unloadSendRc,unloadSeen?1:0,unloadOperation,unloadResult,unsigned(unloadSource),unsigned(unloadDestination),trialRenewed?1:0,journalWritten?1:0);
#endif
#elif NBTPM_VERSION_QUERY
    printf("registration_requests=%u\nregistration_sequence=%u\nregistration_send_rc=%d\nregistration_seen=%u\nregistered_client=%u\nregistered_device=%u\nunregister_requests=%u\nunregister_send_rc=%d\nmost_messages_requested=%u\nversion_requests=%u\nversion_send_rc=%d\nversion_seen=%u\nversion_operation=%u\nversion_source=%u\nversion_destination=%u\n",
           registrationSent?1:0,unsigned(registrationSequence),registrationSendRc,registrationSeen?1:0,
           unsigned(registeredClient),unsigned(registeredDevice),unregisterSent?1:0,unregisterSendRc,
           versionSubmitted?1:0,versionSubmitted?1:0,versionSendRc,versionSeen?1:0,versionOperation,
           unsigned(versionSource),unsigned(versionDestination));
#elif NBTPM_HAS_OUTPUT
    printf("registration_requests=%u\nregistration_sequence=%u\nregistration_send_rc=%d\nregistration_seen=%u\nregistered_client=%u\nregistered_device=%u\nunregister_requests=%u\nunregister_send_rc=%d\nmost_messages_requested=0\n",
           registrationSent?1:0,unsigned(registrationSequence),registrationSendRc,registrationSeen?1:0,
           unsigned(registeredClient),unsigned(registeredDevice),unregisterSent?1:0,unregisterSendRc);
#endif
#if !NBTPM_LOAD_QUERY
    printf("load_requests=0\n");
#endif
#if defined(NBTPM_REGISTERED_CHECK)
    #if defined(NBTPM_STORE_UNLOAD)
    if(registeredTrial)registeredTrial->fields();
    else puts("hmi_pid=0\nhmi_start_time_ns=0\nhmi_after_pid=0\nhmi_after_start_time_ns=0\nkit_digest=unavailable\nlibrary_sha256=unavailable\nmapping_before=unknown\nmapping_after=unknown\nobservations=0\nobservation_seconds=0\nobservation_status=not_started");
    puts("persistent_writes_requested=1\nstartup_approved=0\nEND-NBTPM-STORE-UNLOAD");
#elif defined(NBTPM_STORE_INSTALL)
    printf("kit_digest=%s\nfresh_install=%u\nfiles_installed=%u\n",npm::storeKitDigest,registeredTrial && registeredTrial->allowMissingRegistration()?1:0,!sessionStartMode && trialRenewed?1:0);
    printf(sessionStartMode?"persistent_writes_requested=1\nstartup_approved=0\nEND-NBTPM-STORE-START\n":"persistent_writes_requested=1\nstartup_approved=0\nEND-NBTPM-STORE-INSTALL\n");
#else
    printf("persistent_writes_requested=1\nstartup_approved=0\nEND-NBTPM-MANUAL-REGISTERED\n");
#endif
#else
    printf("persistent_writes_requested=0\nstartup_approved=0\n");
#if NBTPM_LOAD_QUERY
    printf("END-NBTPM-MANUAL-LOAD\n");
#elif NBTPM_VERSION_QUERY
    printf("END-NBTPM-MANUAL-VERSION\n");
#elif NBTPM_HAS_OUTPUT
    printf("END-NBTPM-MANUAL-REGISTRATION\n");
#else
    printf("END-NBTPM-MANUAL-DISCOVERY\n");
#endif
#endif
    fflush(stdout);
    // Process termination closes the DSI subscription. No unsafe C++ teardown of a live callback.
    _exit(0);
}
void* deadline(void*) {
    struct timespec start, now, pause = {0, 100000000};
    if (clock_gettime(CLOCK_MONOTONIC, &start) != 0) finish("clock_failed");
    for (;;) {
        nanosleep(&pause, 0);
        if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) finish("clock_failed");
        if (now.tv_sec - start.tv_sec >=
#if defined(NBTPM_REGISTERED_CHECK)
            90
#else
            20
#endif
        ) {
            // Only the DSI callback thread may send. A timer must never block in
            // unregister; process termination leaves server cleanup unconfirmed.
            finish("timeout");
        }
    }
    return 0;
}
void componentAttached(void* self) {
    if (self != clientObject) finish("callback_mismatch");
    pthread_mutex_lock(&lock);
    if (subscribed) { pthread_mutex_unlock(&lock); finish("reattach_refused"); }
    attached = true; subscribed = true; pthread_mutex_unlock(&lock);
    stage("notifications");
    // Attributes only: no registerMOSTClient, processMessage, registerDevCtrls or communication control.
    api.notify(self, 0xc0000002U); api.notify(self, 0xc0000000U); api.notify(self, 0xc0000001U);
    stage("attributes");
}
void componentDetached(void*) { finish("detached"); }
#if NBTPM_HAS_OUTPUT
// Only invoked on the DSI callback thread. No caller-controlled request ID or bytes.
int registrationRequest(bool remove) {
    std::vector<uint8_t> p=remove?std::vector<uint8_t>():npm::manual::registrationPayload();
    uint64_t storage[0x200/8]={0};void* stream=storage;
    char* c=static_cast<char*>(clientObject);
    output.construct(stream,c+0x130,c+0x138,*reinterpret_cast<int*>(c+0x140),
                     0x100,7,remove?0x10:0xf,c+0x110,c+0x118,registrationSequence);
    if(!p.empty())output.write(stream,&p[0],unsigned(p.size()));
    // Check the vendor stream's error and byte count before sending.
    const uint8_t* s=static_cast<const uint8_t*>(stream);
    int rc=-998;
    if(!npm::manual::le32(s+0x50) && npm::manual::le32(s+8)==p.size())rc=output.send(stream,-1);
    fprintf(stderr,"DSI registration transport: request=%u sequence=%u bytes=%u stream_error=%u send_rc=%d\n",
            remove?16:15,unsigned(registrationSequence),unsigned(npm::manual::le32(s+8)),unsigned(npm::manual::le32(s+0x50)),rc);
    output.destroy(stream);return rc;
}
#if NBTPM_VERSION_QUERY || NBTPM_LOAD_QUERY
void releaseClient() {
    pthread_mutex_lock(&lock);
    bool drop=registrationSeen && registeredClient!=0xffffffffU && !unregisterSent;
    if(drop)unregisterSent=true;
    pthread_mutex_unlock(&lock);
    if(!drop)return;
    int rc=registrationRequest(true);
    pthread_mutex_lock(&lock);unregisterSendRc=rc;pthread_mutex_unlock(&lock);
}
#endif
#if NBTPM_VERSION_QUERY
int versionRequest() {
    uint32_t client;uint16_t destination=0,source=0;uint8_t instance=255;bool one=false;
    pthread_mutex_lock(&lock);
    client=registeredClient;source=registeredDevice;one=targets.size()==1;
    if(one){destination=targets[0].address;instance=targets[0].instance;}
    pthread_mutex_unlock(&lock);
    std::vector<uint8_t> p=one?npm::manual::versionQuery(client,destination,source,instance):std::vector<uint8_t>();
    if(p.empty())return -997;
    uint64_t storage[0x200/8]={0};void* stream=storage;
    char* c=static_cast<char*>(clientObject);
    output.construct(stream,c+0x130,c+0x138,*reinterpret_cast<int*>(c+0x140),
                     0x100,7,2,c+0x110,c+0x118,versionSequence);
    output.write(stream,&p[0],unsigned(p.size()));
    const uint8_t* s=static_cast<const uint8_t*>(stream);
    int rc=-998;
    if(!npm::manual::le32(s+0x50) && npm::manual::le32(s+8)==p.size()){
        pthread_mutex_lock(&lock);versionSubmitted=true;pthread_mutex_unlock(&lock);
        rc=output.send(stream,-1);
    }
    fprintf(stderr,"DSI version transport: request=2 sequence=%u bytes=%u stream_error=%u send_rc=%d\n",
            unsigned(versionSequence),unsigned(npm::manual::le32(s+8)),unsigned(npm::manual::le32(s+0x50)),rc);
    output.destroy(stream);return rc;
}
#elif NBTPM_LOAD_QUERY
int pluginRequest(bool unloading) {
#if defined(NBTPM_STORE_UNLOAD)
    if(!unloading)return -996; // This build must never send a load request.
#endif
    uint32_t client;uint16_t destination=0,source=0;uint8_t instance=255;bool one=false;
    pthread_mutex_lock(&lock);
    client=registeredClient;source=registeredDevice;one=targets.size()==1;
    if(one){destination=targets[0].address;instance=targets[0].instance;}
#if defined(NBTPM_REGISTERED_CHECK)
    one=one && comm==1 && (unloading?(!unloadSubmitted && !loadSubmitted):
        (unloadSeen && unloadSendRc==0 &&
#if defined(NBTPM_STORE_INSTALL)
         unloadAccepted() &&
#else
         unloadOperation==13 && unloadResult==0 &&
#endif
         trialRenewed &&
         !loadSubmitted && destination==unloadSource && source==unloadDestination));
#endif
    pthread_mutex_unlock(&lock);
#if defined(NBTPM_PLUGIN_CONTROL)
    if(unloading!=controlUnload || controlName.empty())return -996;
    std::vector<uint8_t> p=one?npm::manual::pluginQuery(client,destination,source,instance,controlName.c_str(),unloading):std::vector<uint8_t>();
#else
    std::vector<uint8_t> p=one?(unloading?npm::manual::unloadQuery(client,destination,source,instance):npm::manual::loadQuery(client,destination,source,instance)):std::vector<uint8_t>();
#endif
    if(p.empty())return -997;
    uint64_t storage[0x200/8]={0};void* stream=storage;
    char* c=static_cast<char*>(clientObject);
    output.construct(stream,c+0x130,c+0x138,*reinterpret_cast<int*>(c+0x140),
                     0x100,7,2,c+0x110,c+0x118,loadSequence);
    output.write(stream,&p[0],unsigned(p.size()));
    const uint8_t* s=static_cast<const uint8_t*>(stream);
    int rc=-998;
    if(!npm::manual::le32(s+0x50) && npm::manual::le32(s+8)==p.size()){
        stage(unloading?"unload_permission":"load_permission");
#if defined(NBTPM_REGISTERED_CHECK)
        if(unloading){
            try{
#if defined(NBTPM_STORE_INSTALL)
                trialBegin();
#else
                registeredTrial->begin();
#endif
                pthread_mutex_lock(&lock);journalWritten=true;pthread_mutex_unlock(&lock);}
            catch(const std::exception& e){fprintf(stderr,"Registered start refused: %.400s\n",e.what());output.destroy(stream);return -996;}
        }
#else
#if !defined(NBTPM_PLUGIN_CONTROL)
        if(unloading){output.destroy(stream);return -996;}
#endif
#endif
        bool permitted=true;
#if !defined(NBTPM_PLUGIN_CONTROL)
        if(!unloading)permitted=checkLoadPermission();
#endif
        if(!permitted)rc=-996;
        else {
#if defined(NBTPM_REGISTERED_CHECK)
            if(!unloading){
#if !defined(NBTPM_STORE_UNLOAD)
                try{
#if defined(NBTPM_STORE_INSTALL)
                    trialHandoff();
#else
                    registeredTrial->handoff();
#endif
                }
                catch(const std::exception& e){fprintf(stderr,"Registered handoff refused: %.400s\n",e.what());output.destroy(stream);return -996;}
#endif
            }
#endif
#if defined(NBTPM_STORE_INSTALL)
            if(unloading){try{trialBeforeUnload();}catch(const std::exception& e){fprintf(stderr,"Inactive unload refused: %.400s\n",e.what());output.destroy(stream);return -996;}}
#endif
            stage(unloading?"unload_request":"load_request");
            pthread_mutex_lock(&lock);
#if defined(NBTPM_REGISTERED_CHECK)
            if(unloading)unloadSubmitted=true;
            else loadSubmitted=true;
#else
            loadSubmitted=true;
#endif
            pthread_mutex_unlock(&lock);
            rc=output.send(stream,-1);
        }
    }
    fprintf(stderr,"DSI %s transport: request=2 sequence=%u bytes=%u stream_error=%u send_rc=%d\n",
            unloading?"unload":"load",unsigned(loadSequence),unsigned(npm::manual::le32(s+8)),unsigned(npm::manual::le32(s+0x50)),rc);
    output.destroy(stream);return rc;
}
int loadRequest(){return pluginRequest(false);}
#if defined(NBTPM_REGISTERED_CHECK)
int unloadRequest(){return pluginRequest(true);}
#endif
#endif
#endif
void __attribute__((noreturn)) rejectPayload(const char* status, uint32_t id, const uint8_t* p, size_t n) {
    // Only after metadata bounds passed. Keep rejected fixed-attribute diagnostics finite.
    fprintf(stderr,"Attribute payload rejected: id=%08x bytes=%u prefix=",unsigned(id),unsigned(n));
    for(size_t i=0;i<n && i<32;++i)fprintf(stderr,"%02x",unsigned(p[i]));
    fprintf(stderr,"\n");finish(status);
}
void data(void* self, void* stream) {
    if (self != clientObject || !stream) finish("callback_mismatch");
    const unsigned char* s = static_cast<const unsigned char*>(stream);
    npm::manual::IncomingStream view;
    if (!npm::manual::incomingStream(s,0x54,view)) finish("invalid_data");
    uint32_t id=view.id;
#if NBTPM_HAS_OUTPUT
    if(id==0x80000000U){
        fprintf(stderr,"DSI registration reply: sequence=%u type=%u capacity=%u used=%u cursor=%u error=%u\n",
                unsigned(view.sequence),unsigned(view.type),unsigned(view.capacity),unsigned(view.used),unsigned(view.cursor),unsigned(view.error));
        pthread_mutex_lock(&lock);
        bool expected=registrationSent && !registrationSeen && registrationSendRc==0;
        pthread_mutex_unlock(&lock);
        if(!expected)finish("invalid_registration");
        const uint8_t* raw=reinterpret_cast<const uint8_t*>(uintptr_t(view.address));
        uint32_t client;uint16_t address;
        if(!npm::manual::registrationResponse(view,raw,unsigned(registrationSequence),client,address))finish("invalid_registration");
        pthread_mutex_lock(&lock);
        registrationSeen=true;registeredClient=client;registeredDevice=address;
        pthread_mutex_unlock(&lock);
        if(client==0xffffffffU)finish("registration_refused");
#if NBTPM_VERSION_QUERY
        pthread_mutex_lock(&lock);
        bool again=versionSubmitted;
        pthread_mutex_unlock(&lock);
        if(again)finish("duplicate_registration");
        // The server stub drops information 0x80000001 when no subscriber is
        // recorded. Subscribe after this registration is accepted, then send once.
        stage("info_subscribe");
        api.notify(self,0x80000001U);
        stage("version_request");
        int rc=versionRequest();
        pthread_mutex_lock(&lock);versionSendRc=rc;pthread_mutex_unlock(&lock);
        if(rc!=0){releaseClient();finish("version_send_failed");}
        stage("version_reply");
        return;
#elif NBTPM_LOAD_QUERY
        pthread_mutex_lock(&lock);
        bool again=loadSubmitted;
        pthread_mutex_unlock(&lock);
        if(again)finish("duplicate_registration");
        stage("info_subscribe");
        api.notify(self,0x80000001U);
#if defined(NBTPM_PLUGIN_CONTROL)
        stage(controlUnload?"unload_request":"load_request");int rc=controlUnload?pluginRequest(true):loadRequest();
        pthread_mutex_lock(&lock);loadSendRc=rc;pthread_mutex_unlock(&lock);
        if(rc!=0){releaseClient();finish(rc==-996?"permission_denied":controlUnload?"unload_send_failed":"load_send_failed");}
        stage(controlUnload?"unload_reply":"load_reply");
#elif defined(NBTPM_REGISTERED_CHECK)
        stage("unload_request");int rc=unloadRequest();
        pthread_mutex_lock(&lock);unloadSendRc=rc;pthread_mutex_unlock(&lock);
        if(rc!=0){releaseClient();finish(rc==-996?"permission_denied":"unload_send_failed");}
        stage("unload_reply");
#else
        stage("load_request");
        int rc=loadRequest();
        pthread_mutex_lock(&lock);loadSendRc=rc;pthread_mutex_unlock(&lock);
        if(rc!=0){releaseClient();finish(rc==-996?"permission_denied":"load_send_failed");}
        stage("load_reply");
#endif
        return;
#else
        stage("unregister_client");
        pthread_mutex_lock(&lock);unregisterSent=true;pthread_mutex_unlock(&lock);
        int rc=registrationRequest(true);
        pthread_mutex_lock(&lock);unregisterSendRc=rc;pthread_mutex_unlock(&lock);
        finish(rc==0?"complete":"unregister_send_failed");
#endif
    }
#endif
#if NBTPM_VERSION_QUERY
    if(id==0x80000001U){
        pthread_mutex_lock(&lock);
        bool ready=versionSubmitted && versionSendRc==0 && !versionSeen && targets.size()==1;
        bool again=versionSeen;
        npm::manual::Target target=(ready||again)&&targets.size()==1?targets[0]:npm::manual::Target();
        uint16_t ours=registeredDevice;
        pthread_mutex_unlock(&lock);
        if(!ready){
            if(!again)return;
            const uint8_t* prior=reinterpret_cast<const uint8_t*>(uintptr_t(view.address));
            if(npm::manual::versionStatus(view,prior,target,ours)==npm::manual::VersionUnrelated)return;
            finish("duplicate_reply");
        }
        const uint8_t* raw=reinterpret_cast<const uint8_t*>(uintptr_t(view.address));
        npm::manual::VersionView verdict=npm::manual::versionStatus(view,raw,target,ours);
        if(verdict==npm::manual::VersionUnrelated)return;
        pthread_mutex_lock(&lock);
        versionSeen=true;versionOperation=raw&&view.used>20?raw[20]:0;
        versionSource=target.address;versionDestination=ours;
        lastId=id;lastType=view.type;lastCapacity=view.capacity;lastSize=view.used;lastCursor=view.cursor;lastError=view.error;
        pthread_mutex_unlock(&lock);
        releaseClient();
        finish(verdict==npm::manual::VersionStatusSeen?"complete":verdict==npm::manual::VersionErrorSeen?"version_error":"unexpected_payload");
    }
#elif NBTPM_LOAD_QUERY
    if(id==0x80000001U){
#if defined(NBTPM_REGISTERED_CHECK)
        pthread_mutex_lock(&lock);
        bool waitingUnload=unloadSubmitted && unloadSendRc==0 && !unloadSeen && !loadSubmitted && targets.size()==1;
        npm::manual::Target unloadingTarget=waitingUnload?targets[0]:npm::manual::Target();
        uint16_t unloadingOurs=registeredDevice;
        pthread_mutex_unlock(&lock);
        if(waitingUnload){
            const uint8_t* raw=reinterpret_cast<const uint8_t*>(uintptr_t(view.address));
            npm::manual::LoadView verdict=npm::manual::unloadStatus(view,raw,unloadingTarget,unloadingOurs);
            if(verdict==npm::manual::LoadUnrelated)return;
            pthread_mutex_lock(&lock);
            unloadSeen=true;unloadOperation=raw[20];
            unloadResult=verdict==npm::manual::LoadUnexpected?255:raw[20]==15?raw[32]:raw[34];
            unloadSource=unloadingTarget.address;unloadDestination=unloadingOurs;
            lastId=id;lastType=view.type;lastCapacity=view.capacity;lastSize=view.used;lastCursor=view.cursor;lastError=view.error;
            pthread_mutex_unlock(&lock);
            fprintf(stderr,"PluginUnload reply: operation=%u result=%u\n",unloadOperation,unloadResult);
            #if defined(NBTPM_STORE_INSTALL)
            if(verdict!=npm::manual::LoadAccepted && !(verdict==npm::manual::LoadErrorSeen && unloadAccepted() && view.used==36 && raw[35]==0)){releaseClient();finish("unload_error");}
#else
            if(verdict!=npm::manual::LoadAccepted){releaseClient();finish(verdict==npm::manual::LoadErrorSeen?"unload_error":verdict==npm::manual::LoadRefused?"unload_refused":"unexpected_payload");}
#endif
#if defined(NBTPM_STORE_UNLOAD)
            releaseClient();stage("unload_observation");
            try{registeredTrial->observe();}catch(const std::exception& error){fprintf(stderr,"Unload observation incomplete: %.300s\n",error.what());}
            finish("complete");
#else
            stage("renew_trial");
            try{
#if defined(NBTPM_STORE_INSTALL)
                trialAfterUnload();
#else
                registeredTrial->afterUnload();
#endif
                pthread_mutex_lock(&lock);trialRenewed=true;pthread_mutex_unlock(&lock);}
            catch(const std::exception& e){fprintf(stderr,"Registered trial handoff refused: %.400s\n",e.what());releaseClient();finish("permission_denied");}
            int rc=loadRequest();pthread_mutex_lock(&lock);loadSendRc=rc;pthread_mutex_unlock(&lock);
            if(rc!=0){releaseClient();finish(rc==-996?"permission_denied":"load_send_failed");}
            stage("load_reply");return;
#endif
        }
#endif
        pthread_mutex_lock(&lock);
        bool ready=loadSubmitted && loadSendRc==0 && !loadSeen && targets.size()==1;
        bool again=loadSeen;
        npm::manual::Target target=(ready||again)&&targets.size()==1?targets[0]:npm::manual::Target();
        uint16_t ours=registeredDevice;
        pthread_mutex_unlock(&lock);
        if(!ready){
            if(!again)return;
            const uint8_t* prior=reinterpret_cast<const uint8_t*>(uintptr_t(view.address));
            if(npm::manual::loadStatus(view,prior,target,ours)==npm::manual::LoadUnrelated)return;
            finish("duplicate_reply");
        }
        const uint8_t* raw=reinterpret_cast<const uint8_t*>(uintptr_t(view.address));
#if defined(NBTPM_PLUGIN_CONTROL)
        npm::manual::LoadView verdict=controlUnload?npm::manual::unloadStatus(view,raw,target,ours):npm::manual::loadStatus(view,raw,target,ours);
#else
        npm::manual::LoadView verdict=npm::manual::loadStatus(view,raw,target,ours);
#endif
        if(verdict==npm::manual::LoadUnrelated)return;
        fprintf(stderr,"PluginLoad reply: operation=%u payload_hex=",unsigned(raw[20]));
        for(size_t i=32;i<view.used && i<64;++i)fprintf(stderr,"%02x",unsigned(raw[i]));
        fprintf(stderr,"\n");
        pthread_mutex_lock(&lock);
        loadSeen=true;loadOperation=raw&&view.used>20?raw[20]:0;
        loadResult=verdict==npm::manual::LoadUnexpected?255:raw[20]==15?raw[32]:raw[34];
        loadSource=target.address;loadDestination=ours;
        lastId=id;lastType=view.type;lastCapacity=view.capacity;lastSize=view.used;lastCursor=view.cursor;lastError=view.error;
        pthread_mutex_unlock(&lock);
        releaseClient();
        finish(verdict==npm::manual::LoadAccepted?"complete":verdict==npm::manual::LoadRefused?"load_refused":verdict==npm::manual::LoadErrorSeen?"load_error":"unexpected_payload");
    }
#endif
    if (id != 0xc0000000U && id != 0xc0000001U && id != 0xc0000002U) return;
    // Reviewed receive() stores the actual payload length at +8, separately from capacity.
    pthread_mutex_lock(&lock);
    lastId=id;lastType=view.type;lastCapacity=view.capacity;lastSize=view.used;lastCursor=view.cursor;lastError=view.error;
    pthread_mutex_unlock(&lock);
    const uint8_t* p=0;size_t n=0;
    const uint8_t* raw=reinterpret_cast<const uint8_t*>(uintptr_t(view.address));
    if (!npm::manual::attributePayload(raw,view.capacity,view.used,view.cursor,view.type,view.error,p,n)) finish("invalid_data");
    std::vector<npm::manual::Target> found;
    if (id == 0xc0000001U && !npm::manual::registry(p,n,found)) rejectPayload("invalid_registry",id,p,n);
    if ((id == 0xc0000002U && n != 2) || (id == 0xc0000000U && n != 4)) rejectPayload("invalid_data",id,p,n);
    pthread_mutex_lock(&lock);
    if (id == 0xc0000002U) { device = npm::manual::le16(p); gotDevice = true; }
    if (id == 0xc0000000U) { comm = npm::manual::le32(p); gotComm = true; }
    if (id == 0xc0000001U) { targets.swap(found); gotRegistry = true; }
    bool complete = gotDevice && gotComm && gotRegistry;
    pthread_mutex_unlock(&lock);
    if (complete) {
#if NBTPM_HAS_OUTPUT
#if NBTPM_VERSION_QUERY || NBTPM_LOAD_QUERY
        pthread_mutex_lock(&lock);
        bool ready=comm==1 && targets.size()==1;
        bool already=registrationSent;
        if(ready && !already)registrationSent=true;
        pthread_mutex_unlock(&lock);
        if(!ready)finish("not_ready");
        if(already)return;
#else
        pthread_mutex_lock(&lock);
        bool already=registrationSent;
        if(!already)registrationSent=true;
        pthread_mutex_unlock(&lock);
        if(already)return;
#endif
        stage("register_client");
        // Registration has its own direct information reply.
        int rc=registrationRequest(false);
        pthread_mutex_lock(&lock);registrationSendRc=rc;pthread_mutex_unlock(&lock);
        if(rc!=0)finish("registration_send_failed");
        stage("registration_reply");
#else
        finish("complete");
#endif
    }
}
template<class T> T symbol(void* library, const char* name) {
    void* p = dlsym(library,name); npm::need(p != 0,"PM026","Missing required DSI symbol");
    return reinterpret_cast<T>(p);
}

}
int main(int argc, char** argv) {
#if defined(NBTPM_STORE_UNLOAD)
    if(argc!=3 || strcmp(argv[1],"unload-store"))return 1;
    bool permissionOnly=false;
#elif defined(NBTPM_STORE_INSTALL)
    if(argc!=4 || (strcmp(argv[1],"install-store") && strcmp(argv[1],"install-store-live") && strcmp(argv[1],"start-store") && strcmp(argv[1],"restart-store") && strcmp(argv[1],"review-store") && strcmp(argv[1],"recover-store-preparation")))return 1;
    sessionRestartMode=!strcmp(argv[1],"restart-store");
    sessionStartMode=sessionRestartMode || !strcmp(argv[1],"start-store");
    bool permissionOnly=false;
#elif defined(NBTPM_REGISTERED_CHECK)
    if(argc!=2 || strcmp(argv[1],"registered-start"))return 1;
    bool permissionOnly=false;
#elif defined(NBTPM_PLUGIN_CONTROL)
    if(argc!=3 || (strcmp(argv[1],"plugin-load") && strcmp(argv[1],"plugin-unload")))return 1;
    bool permissionOnly=false;
#elif NBTPM_LOAD_QUERY
    if (argc != 2 || (strcmp(argv[1],"load-check") && strcmp(argv[1],"permission-check"))) return 1;
    bool permissionOnly=!strcmp(argv[1],"permission-check");
#elif NBTPM_VERSION_QUERY
    if (argc != 2 || strcmp(argv[1],"version-check")) return 1;
#elif NBTPM_HAS_OUTPUT
    if (argc != 2 || strcmp(argv[1],"register-check")) return 1;
#else
    if (argc != 2 || strcmp(argv[1],"discover")) return 1;
#endif
    struct utsname u;
    if (sizeof(void*) != 4 ||
#if !defined(NBTPM_PLUGIN_CONTROL)
        getuid() != 0 ||
#endif
        uname(&u) || strcmp(u.sysname,"QNX") ||
        (strcmp(u.nodename,"hu-omap") && strncmp(u.nodename,"hu-omap.",8))) return 1;
#if defined(NBTPM_PLUGIN_CONTROL)
    if(!npm::uicatalog::thirdPartyId(argv[2]))return 1;
    controlUnload=strcmp(argv[1],"plugin-unload")==0;controlName=argv[2];
#endif
    setvbuf(stdout,0,_IONBF,0);
    // The timeout covers hashing, dlopen, constructors and any blocking subscription call.
    pthread_t timer;
    if (pthread_create(&timer,0,deadline,0)) return 1;
    try {
#if defined(NBTPM_REGISTERED_CHECK)
        #if defined(NBTPM_STORE_UNLOAD)
        stage("registered_preflight");
        std::string processId=argv[2];npm::need(!processId.empty() && processId.size()<=10 && processId.find_first_not_of("0123456789")==std::string::npos,"PM030","Invalid HMI PID");
        unsigned long selectedPid=strtoul(argv[2],0,10);npm::need(selectedPid>0 && selectedPid<=2147483647UL,"PM030","Invalid HMI PID");
        npm::StoreUnload* ready=new npm::StoreUnload(unsigned(selectedPid));
        pthread_mutex_lock(&lock);registeredTrial=ready;pthread_mutex_unlock(&lock);
#elif defined(NBTPM_STORE_INSTALL)
        stage("registered_preflight");
        std::string processId=argv[3];npm::need(!processId.empty() && processId.size()<=10 && processId.find_first_not_of("0123456789")==std::string::npos,"PM029","Invalid HMI PID");
        unsigned long selectedPid=strtoul(argv[3],0,10);npm::need(selectedPid>0 && selectedPid<=2147483647UL,"PM029","Invalid HMI PID");
        if(!strcmp(argv[1],"review-store")){
            uint64_t started=0;bool historical=false;std::string result="blocked",reason="";
            try{result=npm::reviewStore(npm::Layout(),unsigned(selectedPid),hotStoreCheck,started,historical);}catch(const std::exception& error){reason=error.what();}
            for(size_t i=0;i<reason.size();++i)if(reason[i]=='\n'||reason[i]=='\r')reason[i]=' ';
            printf("NBTPM-STORE-REVIEW-1\nstatus=%s\nkit_digest=%s\nhmi_pid=%lu\nhmi_start_ns=%llu\nhistorical_unload=%u\npersistent_writes=0\nruntime_requests=0\nreason=%.600s\nEND-NBTPM-STORE-REVIEW\n",result.c_str(),npm::storeKitDigest,selectedPid,(unsigned long long)started,historical?1U:0U,reason.c_str());
            return 0;
        }
        if(!strcmp(argv[1],"recover-store-preparation")){
            npm::StoreInstall recovered(npm::Layout(),argv[2],unsigned(selectedPid),inactiveStore,hotStoreCheck,true);
            printf("NBTPM-STORE-PREPARATION-RECOVERED-1\n%s\n",argv[2]);return 0;
        }
        if(sessionStartMode)sessionTrial=new npm::StoreSessionStart(npm::Layout(),argv[2],unsigned(selectedPid),
                sessionRestartMode?hotStoreUnmapped:inactiveStore,sessionRestartMode?runningStore:0);
        else {
            bool live=!strcmp(argv[1],"install-store-live");
            registeredTrial=new npm::StoreInstall(npm::Layout(),argv[2],unsigned(selectedPid),
                    live?hotStoreUnmapped:inactiveStore,live?hotStoreCheck:0);
            if(registeredTrial->isCurrent())finish("already_installed");
        }
#else
        stage("registered_preflight");registeredTrial=new npm::RegisteredStart(npm::Layout());
#endif
#endif
#if NBTPM_LOAD_QUERY
        if(permissionOnly){
            stage("load_permission");const npm::Layout diagnostic;
            npm::describeOperationEnvironment(diagnostic.settingsRoot,diagnostic.root,std::cerr);
            bool ready=checkLoadPermission();finish(ready?"permission_ready":permissionMissing?"permission_missing":"permission_denied");
        }
#endif
        stage("pin_dsi");
        npm::requireTransportLibrary("/fs/sda0/opt/sys/lib/libsys_dsi_colibry.cpp-ne.so.8","PM026");
        stage("pin_most");
        npm::requireTransportLibrary("/fs/sda0/opt/sys/lib/libimp_sys_most_base_nbt.cpp-ne.so.17","PM026");
        stage("dlopen");
        void* lib = dlopen("/fs/sda0/opt/sys/lib/libsys_dsi_colibry.cpp-ne.so.8",RTLD_NOW|RTLD_LOCAL);
        if (!lib) { const char* error=dlerror(); if(error) fprintf(stderr,"DSI library open failed: %.240s\n",error); }
        npm::need(lib != 0,"PM026","Cannot open DSI library");
        stage("symbols");
        api.connection=symbol<Ctor>(lib,"_ZN14CDSIConnectionC1Ev");
        api.start=symbol<Ctor>(lib,"_ZN14CDSIConnection5startEv");
        api.client=symbol<ClientCtor>(lib,"_ZN10CDSIClientC1EPKcS1_ii");
        api.add=symbol<Add>(lib,"_ZN14CDSIConnection3addER10CDSIClient");
        api.notify=symbol<Notify>(lib,"_ZN10CDSIClient15setNotificationEj");
        api.table=symbol<void**>(lib,"_ZTV10CDSIClient");
#if NBTPM_HAS_OUTPUT
        output.construct=symbol<StreamCtor>(lib,"_ZN11CDSIOStreamC1ER11CDSIChannelP13CDSITCPSocketiN3DSI11RequestTypeENS4_7CommandEjRK8SPartyIDS9_i");
        output.write=symbol<StreamWrite>(lib,"_ZN11CDSIOStream5writeEPKvj");
        output.send=symbol<StreamSend>(lib,"_ZN11CDSIOStream4sendEi");
        output.destroy=symbol<Ctor>(lib,"_ZN11CDSIOStreamD1Ev");
#endif
        // Exact reviewed export: two ABI header words plus eight slots, not 32 guessed slots.
        void** vtable = static_cast<void**>(calloc(10,sizeof(void*)));
        void* connection = calloc(1,0x200); clientObject = calloc(1,0x200);
        npm::need(vtable && connection && clientObject,"PM026","Diagnostic allocation failed");
        stage("construct");
        api.connection(connection); api.client(clientObject,"DSYSMOSTServer","MOSTSubSystem",4,5);
        memcpy(vtable,api.table,10*sizeof(void*));
        vtable[2+3]=reinterpret_cast<void*>(&componentAttached);
        vtable[2+4]=reinterpret_cast<void*>(&componentDetached);
        vtable[2+7]=reinterpret_cast<void*>(&data);
        *static_cast<void***>(clientObject)=vtable+2;
        stage("attach");
        api.add(connection,clientObject); api.start(connection);
        finish("connection_returned");
    } catch (const std::exception& error) { fprintf(stderr,"Discovery failed: %.240s\n",error.what()); finish("adapter_failed"); }
    catch (...) { finish("adapter_failed"); }
    return 1;
}
