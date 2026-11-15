// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Separate process. Default build subscribes only. The optional registration check
// sends only fixed DSI requests F and 10; neither build can send MOST messages.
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
#ifdef NBTPM_REGISTRATION_CHECK
typedef void (*StreamCtor)(void*,void*,void*,int,unsigned,unsigned,unsigned,const void*,const void*,int);
typedef void (*StreamWrite)(void*,const void*,unsigned);
typedef int (*StreamSend)(void*,int);
struct OutputApi { StreamCtor construct; StreamWrite write; StreamSend send; Ctor destroy; } output;
const int registrationSequence=0x4e504d31;
bool registrationSent=false,registrationSeen=false,unregisterSent=false;
uint32_t registeredClient=0xffffffffU;uint16_t registeredDevice=0;
int registrationSendRc=-999,unregisterSendRc=-999;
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
#ifdef NBTPM_REGISTRATION_CHECK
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
#ifdef NBTPM_REGISTRATION_CHECK
    printf("registration_requests=%u\nregistration_sequence=%u\nregistration_send_rc=%d\nregistration_seen=%u\nregistered_client=%u\nregistered_device=%u\nunregister_requests=%u\nunregister_send_rc=%d\nmost_messages_requested=0\n",
           registrationSent?1:0,unsigned(registrationSequence),registrationSendRc,registrationSeen?1:0,
           unsigned(registeredClient),unsigned(registeredDevice),unregisterSent?1:0,unregisterSendRc);
#endif
    printf("load_requests=0\npersistent_writes_requested=0\nstartup_approved=0\n");
#ifdef NBTPM_REGISTRATION_CHECK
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
        if (now.tv_sec - start.tv_sec >= 20) finish("timeout");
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
#ifdef NBTPM_REGISTRATION_CHECK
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
#ifdef NBTPM_REGISTRATION_CHECK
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
        stage("unregister_client");
        pthread_mutex_lock(&lock);unregisterSent=true;pthread_mutex_unlock(&lock);
        int rc=registrationRequest(true);
        pthread_mutex_lock(&lock);unregisterSendRc=rc;pthread_mutex_unlock(&lock);
        finish(rc==0?"complete":"unregister_send_failed");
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
#ifdef NBTPM_REGISTRATION_CHECK
        pthread_mutex_lock(&lock);
        bool already=registrationSent;
        if(!already)registrationSent=true;
        pthread_mutex_unlock(&lock);
        if(already)return;
        stage("register_client");
        // Registration has its own direct information reply; no global info subscription.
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
#ifdef NBTPM_REGISTRATION_CHECK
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
#ifdef NBTPM_REGISTRATION_CHECK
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
