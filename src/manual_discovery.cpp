// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Separate process. Default build subscribes only. Registration sends DSI requests
// F and 10. The version build sends one HMIVersionInfo Get. The load build sends
// one NpmManager PluginLoad. Neither changes autostart or retries.
#if defined(NBTPM_LOAD_CHECK)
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
#include "manual_protocol.hpp"
#include <dlfcn.h>
#include <pthread.h>
#include <sys/utsname.h>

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
int loadSendRc=-999;unsigned loadOperation=0,loadResult=255;
uint16_t loadSource=0,loadDestination=0;
int loadRequest();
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
#if NBTPM_LOAD_QUERY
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
           loadSubmitted?1:0,loadSubmitted?1:0,loadSendRc,loadSeen?1:0,loadOperation,loadResult,
           unsigned(loadSource),unsigned(loadDestination));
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
        if (now.tv_sec - start.tv_sec >= 20) {
#if NBTPM_VERSION_QUERY || NBTPM_LOAD_QUERY
            releaseClient();
#endif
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
int loadRequest() {
    uint32_t client;uint16_t destination=0,source=0;uint8_t instance=255;bool one=false;
    pthread_mutex_lock(&lock);
    client=registeredClient;source=registeredDevice;one=targets.size()==1;
    if(one){destination=targets[0].address;instance=targets[0].instance;}
    pthread_mutex_unlock(&lock);
    std::vector<uint8_t> p=one?npm::manual::loadQuery(client,destination,source,instance):std::vector<uint8_t>();
    if(p.empty())return -997;
    uint64_t storage[0x200/8]={0};void* stream=storage;
    char* c=static_cast<char*>(clientObject);
    output.construct(stream,c+0x130,c+0x138,*reinterpret_cast<int*>(c+0x140),
                     0x100,7,2,c+0x110,c+0x118,loadSequence);
    output.write(stream,&p[0],unsigned(p.size()));
    const uint8_t* s=static_cast<const uint8_t*>(stream);
    int rc=-998;
    if(!npm::manual::le32(s+0x50) && npm::manual::le32(s+8)==p.size()){
        pthread_mutex_lock(&lock);loadSubmitted=true;pthread_mutex_unlock(&lock);
        rc=output.send(stream,-1);
    }
    fprintf(stderr,"DSI load transport: request=2 sequence=%u bytes=%u stream_error=%u send_rc=%d\n",
            unsigned(loadSequence),unsigned(npm::manual::le32(s+8)),unsigned(npm::manual::le32(s+0x50)),rc);
    output.destroy(stream);return rc;
}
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
        stage("load_request");
        int rc=loadRequest();
        pthread_mutex_lock(&lock);loadSendRc=rc;pthread_mutex_unlock(&lock);
        if(rc!=0){releaseClient();finish("load_send_failed");}
        stage("load_reply");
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
        npm::manual::LoadView verdict=npm::manual::loadStatus(view,raw,target,ours);
        if(verdict==npm::manual::LoadUnrelated)return;
        pthread_mutex_lock(&lock);
        loadSeen=true;loadOperation=raw&&view.used>20?raw[20]:0;
        loadResult=raw&&view.used>34?raw[34]:255;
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
    void* p = dlsym(library,name); npm::need(p != 0,"PM026","Missing pinned DSI symbol");
    return reinterpret_cast<T>(p);
}
void pin(const char* path, const char* expected) {
    npm::path(path); struct stat before = npm::regular(path, 2*1024*1024);
    npm::need(before.st_uid == 0 && !(before.st_mode & 07002),"PM026","Unsafe transport library metadata");
    std::string raw = npm::read(path,2*1024*1024);
    npm::need(npm::shaBytes(raw) == expected,"PM026","Transport library hash is not reviewed");
}
}
int main(int argc, char** argv) {
#if NBTPM_LOAD_QUERY
    if (argc != 2 || strcmp(argv[1],"load-check")) return 1;
#elif NBTPM_VERSION_QUERY
    if (argc != 2 || strcmp(argv[1],"version-check")) return 1;
#elif NBTPM_HAS_OUTPUT
    if (argc != 2 || strcmp(argv[1],"register-check")) return 1;
#else
    if (argc != 2 || strcmp(argv[1],"discover")) return 1;
#endif
    struct utsname u;
    if (sizeof(void*) != 4 || getuid() != 0 || uname(&u) || strcmp(u.sysname,"QNX") ||
        (strcmp(u.nodename,"hu-omap") && strncmp(u.nodename,"hu-omap.",8))) return 1;
    setvbuf(stdout,0,_IONBF,0);
    // The timeout covers hashing, dlopen, constructors and any blocking subscription call.
    pthread_t timer;
    if (pthread_create(&timer,0,deadline,0)) return 1;
    try {
        stage("pin_dsi");
        pin("/fs/sda0/opt/sys/lib/libsys_dsi_colibry.cpp-ne.so.8","adec5e17c4f4f4826de2eeee2aa2f3c5bf27de7e8edc3e107b79fa2ca6a88c10");
        stage("pin_most");
        pin("/fs/sda0/opt/sys/lib/libimp_sys_most_base_nbt.cpp-ne.so.17","63f534151854b50e9a8fd4cdd19f4d8837828d6c9a15ee9097dc97d609f3bc8f");
        stage("dlopen");
        void* lib = dlopen("/fs/sda0/opt/sys/lib/libsys_dsi_colibry.cpp-ne.so.8",RTLD_NOW|RTLD_LOCAL);
        if (!lib) { const char* error=dlerror(); if(error) fprintf(stderr,"DSI library open failed: %.240s\n",error); }
        npm::need(lib != 0,"PM026","Cannot open pinned DSI library");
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
