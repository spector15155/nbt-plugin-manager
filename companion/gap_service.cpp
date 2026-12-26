// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
#include "gap_service.hpp"
#include "car_dial.hpp"

#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <vector>
#include <algorithm>

namespace npm_companion {
namespace {

const char kGapIface[] = "SGBluetoothGap";
const char kGapRole[] = "BSS_GAP";
const int kGapMajor = 35, kGapMinor = 0;
const uint64_t kDialCooldownMs = 4000;
const uint32_t kReqStoreDisconnect=0x1b;
const uint32_t kRegister = 0x2e, kDeregister = 0x2f;
const uint32_t kRegisterResponse = 0x80000043, kDeregisterResponse = 0x80000044;
const uint32_t kMaxPayload = 16384;

uint64_t monotonicMs() {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return uint64_t(ts.tv_sec) * 1000 + uint64_t(ts.tv_nsec / 1000000);
}

bool parseAddressService(const uint8_t* p,uint32_t len,uint32_t id,
                         std::string& address,std::string& service) {
    DialReader read(p,len);
    if(id==kGapServiceRequest)read.str();
    address=read.str();
    service=read.str();
    // GAP versions may append metadata after the three required fields.
    return read.ok() && !colonAddress(address).empty() && !service.empty();
}

bool deviceNodes(std::vector<NodeIdentity>& out, std::string& error) {
    out.clear();
    for (int i = 0; i != 8; ++i) {
        char path[32];
        snprintf(path, sizeof(path), "/dev/btspp%d", i);
        struct stat st;
        if (lstat(path, &st) == 0) {
            out.push_back(NodeIdentity(path, uint64_t(st.st_dev), uint64_t(st.st_ino)));
        } else {
            const int failure=errno;
            if (!sppNodeMissing(failure)) {
                error = std::string("cannot inspect ") + path + ": " + strerror(failure);
                return false;
            }
        }
    }
    return true;
}

// Private copy/adaptation of the local minimal DSI client. Incoming lengths are checked before any payload access;
// outgoing sends report the actual CDSIOStream::send result. No vendor headers are needed.
typedef void (*FnConnCtor)(void*);
typedef int (*FnConnAdd)(void*, void*);
typedef void (*FnConnStart)(void*);
typedef void (*FnCliCtor)(void*, const char*, const char*, int, int);
typedef void (*FnSetNotif)(void*, unsigned);
typedef void (*FnStreamCtor)(void*, void*, void*, int, unsigned, unsigned, unsigned,
                             const void*, const void*, int);
typedef void (*FnStreamWrite)(void*, const void*, unsigned);
typedef int (*FnStreamSend)(void*, int);
typedef void (*FnStreamDtor)(void*);
struct DsiSymbols {
    FnConnCtor connCtor; FnConnAdd connAdd; FnConnStart connStart; FnCliCtor cliCtor;
    FnSetNotif setNotif; FnStreamCtor streamCtor; FnStreamWrite streamWrite;
    FnStreamSend streamSend; FnStreamDtor streamDtor; void* vtable;
    DsiSymbols() : connCtor(NULL), connAdd(NULL), connStart(NULL), cliCtor(NULL), setNotif(NULL),
        streamCtor(NULL), streamWrite(NULL), streamSend(NULL), streamDtor(NULL), vtable(NULL) {}
};
DsiSymbols g_syms;
pthread_mutex_t g_symMutex = PTHREAD_MUTEX_INITIALIZER;

struct Client;
Client* g_clients[2] = { NULL, NULL };
int g_clientCount = 0;

struct Client {
    void* lib; void* conn; char* cli; volatile bool attached;
    void (*attachedCb)(Client*); void (*dataCb)(Client*, uint32_t, uint32_t, const uint8_t*, uint32_t);
    void* owner;
    Client() : lib(NULL), conn(NULL), cli(NULL), attached(false), attachedCb(NULL), dataCb(NULL), owner(NULL) {}
    static Client* lookup(void* cli) {
        for (int i = 0; i < g_clientCount; ++i) if (g_clients[i] && g_clients[i]->cli == cli) return g_clients[i];
        return NULL;
    }
    static void onAttached(void* self) {
        Client* c = lookup(self); if (!c) return;
        c->attached = true; if (c->attachedCb) c->attachedCb(c);
    }
    static void onDetached(void* self) { Client* c = lookup(self); if (c) c->attached = false; }
    static void onData(void* self, void* stream) {
        Client* c = lookup(self); if (!c || !stream || !c->dataCb) return;
        const char* s = static_cast<const char*>(stream);
        // CDSIOStream's known fixed header fields are read only after validating payload metadata bounds.
        uint32_t len = *reinterpret_cast<const uint32_t*>(s + 0x08);
        if (len > kMaxPayload) { c->dataCb(c, 0xffffffffu, 0xffffffffu, NULL, len); return; }
        const uint8_t* payload = *reinterpret_cast<const uint8_t* const*>(s + 0x10);
        if (len && !payload) { c->dataCb(c, 0xffffffffu, 0xffffffffu, NULL, len); return; }
        uint32_t type = *reinterpret_cast<const uint32_t*>(s + 0x44);
        uint32_t id = *reinterpret_cast<const uint32_t*>(s + 0x48);
        c->dataCb(c, type, id, payload, len);
    }
    static void* thread(void* arg) {
        Client* c = static_cast<Client*>(arg);
        g_syms.connStart(c->conn);
        return NULL;
    }
    static void* need(void* lib, const char* name) { return dlsym(lib, name); }
    bool open(void (*a)(Client*), void (*d)(Client*, uint32_t, uint32_t, const uint8_t*, uint32_t), void* u) {
        pthread_mutex_lock(&g_symMutex);
        if (g_clientCount >= 2) { pthread_mutex_unlock(&g_symMutex); return false; }
        if (!g_syms.vtable) {
            const char* paths[] = { "/opt/sys/lib/libsys_dsi_colibry.cpp-ne.so.8",
                                    "/fs/sda0/opt/sys/lib/libsys_dsi_colibry.cpp-ne.so.8",
                                    "libsys_dsi_colibry.cpp-ne.so.8", NULL };
            for (int i = 0; paths[i] && !lib; ++i) lib = dlopen(paths[i], RTLD_NOW | RTLD_GLOBAL);
            if (!lib) { pthread_mutex_unlock(&g_symMutex); return false; }
            g_syms.connCtor = (FnConnCtor)need(lib, "_ZN14CDSIConnectionC1Ev");
            g_syms.connAdd = (FnConnAdd)need(lib, "_ZN14CDSIConnection3addER10CDSIClient");
            g_syms.connStart = (FnConnStart)need(lib, "_ZN14CDSIConnection5startEv");
            g_syms.cliCtor = (FnCliCtor)need(lib, "_ZN10CDSIClientC1EPKcS1_ii");
            g_syms.setNotif = (FnSetNotif)need(lib, "_ZN10CDSIClient15setNotificationEj");
            g_syms.streamCtor = (FnStreamCtor)need(lib, "_ZN11CDSIOStreamC1ER11CDSIChannelP13CDSITCPSocketiN3DSI11RequestTypeENS4_7CommandEjRK8SPartyIDS9_i");
            g_syms.streamWrite = (FnStreamWrite)need(lib, "_ZN11CDSIOStream5writeEPKvj");
            g_syms.streamSend = (FnStreamSend)need(lib, "_ZN11CDSIOStream4sendEi");
            g_syms.streamDtor = (FnStreamDtor)need(lib, "_ZN11CDSIOStreamD1Ev");
            g_syms.vtable = need(lib, "_ZTV10CDSIClient");
            if (!g_syms.connCtor || !g_syms.connAdd || !g_syms.connStart || !g_syms.cliCtor ||
                !g_syms.setNotif || !g_syms.streamCtor || !g_syms.streamWrite || !g_syms.streamSend ||
                !g_syms.streamDtor || !g_syms.vtable) { pthread_mutex_unlock(&g_symMutex); return false; }
        }
        pthread_mutex_unlock(&g_symMutex);
        conn = calloc(1, 0x8c + 64); cli = static_cast<char*>(calloc(1, 0x14c + 64));
        if (!conn || !cli) return false;
        g_syms.connCtor(conn); g_syms.cliCtor(cli, kGapIface, kGapRole, kGapMajor, kGapMinor);
        void** vt = static_cast<void**>(calloc(32, sizeof(void*)));
        if (!vt) return false;
        memcpy(vt, static_cast<char*>(g_syms.vtable) + 8, 32 * sizeof(void*));
        vt[3] = reinterpret_cast<void*>(&Client::onAttached);
        vt[4] = reinterpret_cast<void*>(&Client::onDetached);
        vt[7] = reinterpret_cast<void*>(&Client::onData);
        *reinterpret_cast<void***>(cli) = vt;
        attachedCb = a; dataCb = d; owner = u;
        pthread_mutex_lock(&g_symMutex); g_clients[g_clientCount++] = this; pthread_mutex_unlock(&g_symMutex);
        int addResult = g_syms.connAdd(conn, cli);
        printf("[GapService] CDSIConnection::add -> %d\n", addResult);
        if (addResult < 0) return false;
        pthread_attr_t attr; pthread_attr_init(&attr); pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
        pthread_t tid; int rc = pthread_create(&tid, &attr, &Client::thread, this); pthread_attr_destroy(&attr);
        return rc == 0;
    }
    bool notify(uint32_t id) { if (!attached || !cli) return false; g_syms.setNotif(cli, id); return true; }
    static void putU32(std::vector<uint8_t>& v, uint32_t x) {
        while (v.size() & 3) v.push_back(0);
        v.push_back(uint8_t(x)); v.push_back(uint8_t(x >> 8)); v.push_back(uint8_t(x >> 16)); v.push_back(uint8_t(x >> 24));
    }
    static void putString(std::vector<uint8_t>& v, const char* value) {
        uint32_t n = uint32_t(strlen(value)) + 1; putU32(v, n);
        v.insert(v.end(), value, value + n); while (v.size() & 3) v.push_back(0);
    }
    bool send(uint32_t request, const std::vector<uint8_t>& payload) {
        if (!cli || !attached) return false;
        uint64_t storage[(0xbc + 64) / 8 + 1]; char* stream = reinterpret_cast<char*>(storage);
        memset(storage, 0, sizeof(storage));
        void* chan = cli + 0x130; void* tcp = cli + 0x138; int fd = *reinterpret_cast<int*>(cli + 0x140);
        g_syms.streamCtor(stream, chan, tcp, fd, 0x100u, 7u, request, cli + 0x110, cli + 0x118, 0);
        if (!payload.empty()) g_syms.streamWrite(stream, &payload[0], unsigned(payload.size()));
        int rc = g_syms.streamSend(stream, -1); g_syms.streamDtor(stream);
        printf("[GapService] DSI send request=0x%x rc=%d\n", request, rc); fflush(stdout);
        return rc == 0;
    }
};

} // namespace

struct GapService::Impl {
    mutable pthread_mutex_t mutex;
    GapServiceState state;
    Client* client;
    bool registered;
    bool registrationAttempted;
    bool registrationComplete;
    bool deregisterDone;
    uint32_t deregisterError;
    std::string error;
    enum DialPhase { DialIdle, DialDevices, DialServices, DialConnect, DialNode };
    DialPhase dialPhase;
    std::string dialAddress,dialService;
    std::vector<SeenPhone> connected,lookupPhones;
    size_t phoneIndex;
    bool initialDiscovery,storeOnly,requireSolePeer,advertisedOnly;
    std::string queuedPeer,namedAttempt;
    uint64_t queuedUntil;
    GapWake wake;
    uint64_t dialNotBefore, knockUntil, nextDial;
    std::string returnPeer,authenticatedPeer;
    uint64_t serialCooldown;
    uint64_t retryAt;
    bool dialHanded, dialBusy;
    Impl() : client(NULL), registered(false), registrationAttempted(false), registrationComplete(false),
        deregisterDone(false), deregisterError(0xffffffffu), dialPhase(DialIdle), phoneIndex(0), initialDiscovery(true), storeOnly(false), requireSolePeer(false), advertisedOnly(false), queuedUntil(0), dialNotBefore(0), knockUntil(0),
        nextDial(0), serialCooldown(0), retryAt(0), dialHanded(false), dialBusy(false) {
        pthread_mutex_init(&mutex, NULL);
    }
    ~Impl() { pthread_mutex_destroy(&mutex); }

    void queueDial(const std::string& address, uint64_t now, const char* source) {
        if((!registered && state.state()!=DialReady) || dialHanded)return;
        std::string peer=colonAddress(address);
        if(peer.empty())return;
        if(dialBusy || dialPhase!=DialIdle || knockUntil){
            if(dialAddress==peer && dialPhase==DialNode)return;
            queuedPeer=peer;queuedUntil=now+12000;
            return;
        }
        retryAt=0;initialDiscovery=false;requireSolePeer=false;
        dialAddress=peer;dialService=kStoreServiceName;
        dialNotBefore=std::max(now+700,nextDial);
        knockUntil=dialNotBefore+kKnockWindowMs;
        printf("[GapService] readiness signal received (%s)\n",source);
        fflush(stdout);
    }

    void inspectServices(const std::vector<SeenPhone>& phones,uint64_t now){
        advertisedOnly=false;lookupPhones=phones;phoneIndex=0;
        if(lookupPhones.empty())return;
        dialAddress=lookupPhones[0].address;dialPhase=DialServices;
        dialNotBefore=std::max(now,nextDial);knockUntil=dialNotBefore+kKnockWindowMs;
    }

    void finishServiceLookup(const std::string& token,uint64_t now){
        dialBusy=false;dialNotBefore=0;
        // Some GAP stacks omit custom SDP records even while the Android
        // listener is published. Only try the dedicated name once per link.
        requireSolePeer=!advertisedOnly && token.empty() && queuedPeer.empty() && namedAttempt!=dialAddress && singleStoreTarget(connected,dialAddress);
        dialService=requireSolePeer?kStoreServiceName:token;
        if(requireSolePeer)printf("[GapService] Store not listed; checking sole paired phone before named callback\n");
        if(!dialService.empty()){
            // Confirm the candidate is still paired and connected before dialing.
            dialPhase=DialIdle;
            knockUntil=now+kKnockWindowMs;
        }else if(!queuedPeer.empty()){
            dialPhase=DialIdle;knockUntil=0;
        }else if(++phoneIndex<lookupPhones.size()){
            dialAddress=lookupPhones[phoneIndex].address;
            knockUntil=now+kKnockWindowMs;
        }else{dialPhase=DialIdle;knockUntil=0;}
    }

    void serialWake(const std::string& peer,uint64_t now){
        // SPP belongs to other applications too. Only look up the Store UUID
        // on the requesting connected phone. Never open its serial node.
        if(!storeOnly || (!registered && state.state()!=DialReady) || dialHanded)return;
        const std::string address=colonAddress(peer);
        if(address.empty())return;
        // The last authenticated phone can have a missing custom SDP record.
        // Coalesce request/error events and let queueDial revalidate against
        // a fresh paired device list, including during teardown or cooldown.
        if(address==authenticatedPeer){
            if(now<serialCooldown)return;
            serialCooldown=now+kDialCooldownMs;
            queueDial(address,now,"previous Store phone serial event");
            return;
        }
        if(dialBusy || dialPhase!=DialIdle || knockUntil || now<nextDial ||
                !isConnectedPhone(connected,address))return;
        SeenPhone phone;phone.address=address;phone.connection=2;
        inspectServices(std::vector<SeenPhone>(1,phone),now);
        advertisedOnly=true;
        dialNotBefore=now+800;knockUntil=dialNotBefore+kKnockWindowMs;
        nextDial=now+kDialCooldownMs;
        printf("[GapService] checking Store advertisement after serial request\n");
    }

    bool onCarMessage(uint32_t type, uint32_t id, const uint8_t* payload, uint32_t len) {
        if((type==0x204 || type==0x200) && id==kInfDeviceListChanged){
            if((!registered && state.state()!=DialReady) || dialBusy || dialHanded || knockUntil || dialPhase!=DialIdle)return false;
            std::vector<SeenPhone> phones;
            if(!parsePhones(payload,len,false,&phones))return false;
            if(!isConnectedPhone(phones,namedAttempt))namedAttempt.clear();
            {
                std::vector<SeenPhone> added;
                for(size_t i=0;i<phones.size();++i){
                    bool same=false;
                    for(size_t j=0;j<connected.size();++j)
                        if(phones[i].address==connected[j].address && phones[i].connection==connected[j].connection)same=true;
                    if(!same)added.push_back(phones[i]);
                }
                connected=phones;
                if(!added.empty()){
                    initialDiscovery=false;
                    inspectServices(added,monotonicMs());
                }
            }
            return true;
        }
        if(type==0x200 && id==kRspServiceListQuery){
            if(dialPhase!=DialServices || !dialBusy)return false;
            finishServiceLookup(advertisedStore(payload,len,dialAddress),monotonicMs());
            return true;
        }
        if (type == 0x200 && id == kRspDeviceListGet) {
            if (dialPhase != DialDevices || !dialBusy) return false;
            std::vector<SeenPhone> phones;
            bool parsed=parsePhones(payload,len,true,&phones);
            if (parsed && state.state()==CheckingDial) {
                state.confirmDialCheck();
                printf("[GapService] device list confirmed; outbound RFCOMM only\n");
                fflush(stdout);
            }
            // Revalidate the target against a fresh device list.
            bool discovery=dialAddress.empty();
            if(parsed){connected=phones;if(!isConnectedPhone(phones,namedAttempt))namedAttempt.clear();}
            if(parsed && retryAt && !isConnectedPhone(phones,returnPeer))retryAt=0;
            bool eligible=parsed && !dialAddress.empty() && isConnectedPhone(phones,dialAddress) &&
                          (!requireSolePeer || singleStoreTarget(phones,dialAddress));
            if(eligible && requireSolePeer)namedAttempt=dialAddress;
            requireSolePeer=false;

            dialBusy=false;
            dialPhase=eligible?DialConnect:DialIdle;
            dialNotBefore=0;
            if(!eligible){
                knockUntil=0;
                if(discovery && parsed)inspectServices(phones,monotonicMs());
                if(!discovery)printf("[GapService] readiness signal ignored: phone is not connected with a pairing key\n");
                fflush(stdout);
            }
            return true;
        }
        if (type == 0x200 && id == kRspServiceConnect) {
            if (dialPhase != DialConnect || !dialBusy) return false;
            std::string address, service; uint32_t error = 1;
            bool parsed = parseCarConnect(payload, len, &address, &service, &error);
            if (parsed && (address != dialAddress || !sameStoreService(service))) return false;
            dialBusy = false;
            if (parsed && error == 0 && sameStoreService(service)) {
                dialAddress = address; dialPhase = DialNode; dialNotBefore = monotonicMs();
                printf("[GapService] car dial accepted\n"); fflush(stdout);
            } else {
                printf("[GapService] Store return link rejected, parsed=%d error=%u\n",int(parsed),unsigned(error));fflush(stdout);
                dialPhase = DialIdle; knockUntil = 0;
            }
            return true;
        }
        return false;
    }

    static void attached(Client* c) {
        Impl* self = static_cast<Impl*>(c->owner);
        pthread_mutex_lock(&self->mutex);
        // DSI can detach and reattach while HMI stays up. Its subscriptions
        // belong to the old attachment, so restore them on the new one.
        if(self->storeOnly && (self->state.state()==Waiting || self->state.state()==DialReady)){
            self->state=GapServiceState();
            self->state.begin(monotonicMs(),"");
            self->registered=false;
            self->initialDiscovery=true;
            self->connected.clear();
            self->queuedPeer.clear();self->retryAt=0;self->requireSolePeer=false;
            if(!self->dialHanded){
                self->dialPhase=DialIdle;self->dialBusy=false;self->knockUntil=0;
            }
        }
        if (self->state.state() != Registering) { pthread_mutex_unlock(&self->mutex); return; }
        self->registrationComplete = false;
        self->registrationAttempted = true;
        pthread_mutex_unlock(&self->mutex);
        c->notify(kInfDeviceListChanged);
        for (uint32_t id = kGapServiceRequest; id <= kGapServiceRequestError; ++id) c->notify(id);
        std::vector<uint8_t> p;
        Client::putString(p, kDebugServiceName); Client::putString(p, kDebugServiceUuid);
        Client::putString(p, kDebugServiceUuid); Client::putU32(p, 0);
        if (!c->send(kRegister, p)) {
            pthread_mutex_lock(&self->mutex); self->state.fail("DSI send failed while registering NbtStoreDebug");
            self->error = self->state.error(); self->registrationComplete = true; self->wake.notify(); pthread_mutex_unlock(&self->mutex);
        }
    }

    static void data(Client* c, uint32_t type, uint32_t id, const uint8_t* payload, uint32_t len) {
        Impl* self = static_cast<Impl*>(c->owner);
        pthread_mutex_lock(&self->mutex);
        if (c == self->client && type == 0x200 && id == kDeregisterResponse &&
                self->state.state() == Stopping && self->registered) {
            self->deregisterError = len == 4 && payload ?
                uint32_t(payload[0]) | uint32_t(payload[1]) << 8 |
                uint32_t(payload[2]) << 16 | uint32_t(payload[3]) << 24 : 0xffffffffu;
            self->deregisterDone = true;
            pthread_mutex_unlock(&self->mutex);
            return;
        }
        if (id == 0xffffffffu || len > kMaxPayload || (len && !payload)) {
            printf("[GapService] ignored GAP message type=0x%x id=0x%x len=%u\n", type, id, len);
            fflush(stdout);
            pthread_mutex_unlock(&self->mutex); return;
        }
        if (type == 0x200 && id == kRegisterResponse) {
            uint32_t gapError = len == 4 ? uint32_t(payload[0]) | uint32_t(payload[1]) << 8 |
                uint32_t(payload[2]) << 16 | uint32_t(payload[3]) << 24 : 0xffffffffu;
            bool ok = gapError == 0;
            State before = self->state.state();
            self->registrationComplete = true;
            self->wake.notify();
            if (ok) self->registered = true;  // even a late response after timeout must be cleaned up on stop()
            if (before == Stopping) {
                if (!ok) self->error = "NbtStoreDebug registration was not accepted; no deregistration sent";
            } else if (before == Registering) {
                if (!ok && len == 4 && self->state.beginDialCheck()) {
                    printf("[GapService] registration rejected (GapErrorCode=%u); checking outbound RFCOMM\n",gapError);
                    fflush(stdout);
                } else if (!self->state.registrationResult(ok, monotonicMs()))
                    self->error = self->state.error().empty() ? "NbtStoreDebug registration rejected by GAP" : self->state.error();
            } else if (!ok) {
                self->error = "NbtStoreDebug registration was not accepted";
            }
        } else if (serviceRequestMessage(type,id)) {
            std::string address, service;
            if(parseAddressService(payload,len,id,address,service)){
                uint64_t now=monotonicMs();
                // A paired Android client may not see our custom SDP record.
                // Observe a DUN request only. Do not register, accept, reject,
                // read or change that profile. The return link is Store-only.
                if(self->storeOnly && id==kGapServiceRequest && service=="DUN"){
                    self->queueDial(address,now,"paired phone wake request");
                    self->wake.notify();
                }else if(self->storeOnly && service=="SPP" &&
                        (id==kGapServiceRequest || (id==kGapServiceRequestError &&
                         colonAddress(address)==self->authenticatedPeer))){
                    self->serialWake(address,now);
                    self->wake.notify();
                }else if(sameStoreService(service) && !colonAddress(address).empty()){
                    if((self->storeOnly || self->state.state()==DialReady || id==kGapServiceRequestError) && (id==kGapServiceRequest || id==kGapServiceRequestComplete || id==kGapServiceRequestError))
                        self->queueDial(address,now,"store service request");
                    if(!self->storeOnly && self->state.state()!=DialReady && !self->state.event(id,address,service,now))
                        self->error=self->state.error();
                    self->wake.notify();
                }
            }
        } else if (self->onCarMessage(type, id, payload, len)) {
            self->wake.notify();
        }
        pthread_mutex_unlock(&self->mutex);
    }

    bool snapshot(std::vector<NodeIdentity>& nodes) {
        std::string why;
        if (!deviceNodes(nodes, why)) { pthread_mutex_lock(&mutex); state.fail(why); error = why; pthread_mutex_unlock(&mutex); return false; }
        pthread_mutex_lock(&mutex);
        bool ok = state.observeNodes(nodes, monotonicMs());
        if (!ok) error = state.error();
        pthread_mutex_unlock(&mutex);
        return ok;
    }
};

GapService::GapService() : impl_(new Impl) {}
// CDSIConnection::start blocks forever and has no verified cancellation API. Keep Impl alive for callbacks even after
// the facade is destroyed; the standalone diagnostic process is expected to exit after stop().
GapService::~GapService() { stop(); }

bool GapService::start(const StartGuard& guard) {
    std::vector<NodeIdentity> baseline; std::string why;
    if (!guard.storeOnly && !deviceNodes(baseline, why)) {
        pthread_mutex_lock(&impl_->mutex);
        impl_->state.fail(why); impl_->error = impl_->state.error(); pthread_mutex_unlock(&impl_->mutex); return false;
    }
    pthread_mutex_lock(&impl_->mutex);
    impl_->storeOnly=guard.storeOnly;
    impl_->state.rememberBaseline(baseline);
    pthread_mutex_unlock(&impl_->mutex);
    pthread_mutex_lock(&impl_->mutex);
    if (!impl_->state.begin(monotonicMs(), guard.expectedPhoneAddress)) {
        impl_->error = impl_->state.error(); pthread_mutex_unlock(&impl_->mutex); return false;
    }
    pthread_mutex_unlock(&impl_->mutex);
    impl_->client = new Client;
    if (!impl_->client->open(&Impl::attached, &Impl::data, impl_)) {
        pthread_mutex_lock(&impl_->mutex); impl_->state.fail("could not create BSS_GAP DSI client");
        impl_->error = impl_->state.error(); pthread_mutex_unlock(&impl_->mutex); return false;
    }
    printf("[GapService] temporary NbtStoreDebug registration requested; held btspp nodes=%u\n", unsigned(baseline.size()));
    fflush(stdout);
    return true;
}

bool GapService::registered() const {
    pthread_mutex_lock(&impl_->mutex); bool value = impl_->registered; pthread_mutex_unlock(&impl_->mutex); return value;
}

bool GapService::nextCandidate(Candidate& candidate, int timeoutMs) {
    if (timeoutMs < 0) timeoutMs = 0;
    const uint64_t end = monotonicMs() + uint64_t(timeoutMs);
    do {
        std::vector<NodeIdentity> nodes;
        pthread_mutex_lock(&impl_->mutex);
        bool needNodes=impl_->state.waitingForNode();
        pthread_mutex_unlock(&impl_->mutex);
        if (needNodes && !impl_->snapshot(nodes)) return false;
        pthread_mutex_lock(&impl_->mutex);
        bool ready = impl_->state.takeCandidate(candidate);
        State s = impl_->state.state();
        std::string err = impl_->error;
        if (s == Registering || s == Waiting) impl_->state.timeout(monotonicMs());
        State after = impl_->state.state();
        if (after == Failed) { err = impl_->state.error(); impl_->error = err; }
        pthread_mutex_unlock(&impl_->mutex);
        if (ready) {
            std::vector<NodeIdentity> now; std::string statErr; bool still = false;
            if (!deviceNodes(now, statErr)) {
                pthread_mutex_lock(&impl_->mutex); impl_->state.fail(statErr); impl_->error = impl_->state.error(); pthread_mutex_unlock(&impl_->mutex); return false;
            }
            for (size_t i = 0; i < now.size(); ++i) if (now[i] == candidate.node) still = true;
            if (!still) {
                pthread_mutex_lock(&impl_->mutex); impl_->state.discardCandidate();
                pthread_mutex_unlock(&impl_->mutex); return false;
            }
            return true;
        }
        if (after == Failed) return false;
        if (monotonicMs() >= end) return false;
        usleep(100000);
    } while (true);
}

bool GapService::rearm(const RearmGuard& guard) {
    if (!guard.previousStreamClosed) {
        pthread_mutex_lock(&impl_->mutex); impl_->state.fail("refusing reconnect: caller did not confirm prior stream close");
        impl_->error = impl_->state.error(); pthread_mutex_unlock(&impl_->mutex); return false;
    }
    pthread_mutex_lock(&impl_->mutex);
    if (!impl_->registered) {
        impl_->state.fail("refusing reconnect: NbtStoreDebug registration is not confirmed");
        impl_->error = impl_->state.error(); pthread_mutex_unlock(&impl_->mutex); return false;
    }
    pthread_mutex_unlock(&impl_->mutex);
    std::vector<NodeIdentity> nodes; std::string why;
    if (!deviceNodes(nodes, why) || impl_->state.extraNodes(nodes)) {
        pthread_mutex_lock(&impl_->mutex);
        impl_->state.fail(why.empty() ? "refusing reconnect: a new btspp node still exists" : why);
        impl_->error = impl_->state.error(); pthread_mutex_unlock(&impl_->mutex); return false;
    }
    pthread_mutex_lock(&impl_->mutex);
    bool ok = impl_->state.rearm(monotonicMs(), guard.expectedPhoneAddress);
    if (!ok) impl_->error = impl_->state.error();
    pthread_mutex_unlock(&impl_->mutex);
    if (ok) {
        printf("[GapService] waiting for another NbtStoreDebug link from pinned phone %s; no service re-registration\n",
               normalizeAddress(guard.expectedPhoneAddress).c_str());
        fflush(stdout);
    }
    return ok;
}

void GapService::stop() {
    if (!impl_) return;
    pthread_mutex_lock(&impl_->mutex);
    if (impl_->state.state() == Stopped || impl_->state.state() == Idle) { impl_->state.stopped(); pthread_mutex_unlock(&impl_->mutex); return; }
    bool shouldDeregister = false;
    bool registrationAttempted = impl_->registrationAttempted;
    impl_->state.stopping();
    pthread_mutex_unlock(&impl_->mutex);
    // Wait briefly for the in-flight register response so we never deregister a name that was not ours.
    uint64_t registrationEnd = monotonicMs() + 2000;
    while (registrationAttempted) {
        pthread_mutex_lock(&impl_->mutex);
        bool complete = impl_->registrationComplete;
        shouldDeregister = impl_->registered;
        pthread_mutex_unlock(&impl_->mutex);
        if (complete || monotonicMs() >= registrationEnd) break;
        usleep(50000);
    }
    if (registrationAttempted && !shouldDeregister) {
        pthread_mutex_lock(&impl_->mutex);
        bool known = impl_->registrationComplete;
        if (!known) impl_->error = "registration outcome is unknown; no deregistration sent because ownership was not confirmed";
        pthread_mutex_unlock(&impl_->mutex);
        if (!known) printf("[GapService] registration outcome unknown; no deregistration sent because service ownership was not confirmed\n");
    }
    if (shouldDeregister) {
        // Release only our confirmed registration, using its owning DSI connection.
        std::vector<uint8_t> payload;
        Client::putString(payload,kDebugServiceName);
        bool opened = impl_->client->send(kDeregister,payload);
        uint64_t end = monotonicMs() + 2000;
        while (opened && monotonicMs() < end) {
            pthread_mutex_lock(&impl_->mutex); bool done = impl_->deregisterDone; pthread_mutex_unlock(&impl_->mutex);
            if (done) break;
            usleep(50000);
        }
        pthread_mutex_lock(&impl_->mutex);
        if (!impl_->deregisterDone) {
            impl_->error = "NbtStoreDebug deregistration not confirmed within 2 seconds; SIGKILL/process loss cannot clean it up";
            printf("[GapService] %s\n", impl_->error.c_str());
        } else if (impl_->deregisterError != 0) {
            char b[120]; snprintf(b, sizeof(b), "NbtStoreDebug deregistration failed (GapErrorCode=%u)", impl_->deregisterError);
            impl_->error = b; printf("[GapService] %s\n", b);
        } else {
            impl_->registered = false;
            printf("[GapService] NbtStoreDebug deregistered\n");
        }
        pthread_mutex_unlock(&impl_->mutex);
    }
    pthread_mutex_lock(&impl_->mutex); impl_->state.stopped(); pthread_mutex_unlock(&impl_->mutex);
}

bool GapService::settledNodes() {
    std::vector<NodeIdentity> nodes; std::string why;
    if (!deviceNodes(nodes, why)) return false;
    pthread_mutex_lock(&impl_->mutex);
    bool extra = impl_->state.extraNodes(nodes);
    pthread_mutex_unlock(&impl_->mutex);
    return !extra;
}

int GapService::wakeDescriptor()const{return impl_->wake.writer();}

void GapService::waitForWork(int maxMs) const {
    pthread_mutex_lock(&impl_->mutex);
    const uint64_t now=monotonicMs();
    int delay=maxMs;
    if(impl_->state.waitingForNode() || impl_->dialPhase==Impl::DialNode){
        if(delay<0 || delay>100)delay=100;
    }else if(impl_->dialBusy || impl_->knockUntil){
        const int remaining=impl_->dialNotBefore>now?int(impl_->dialNotBefore-now):0;
        if(delay<0 || remaining<delay)delay=remaining;
    }
    if(!impl_->queuedPeer.empty() && !impl_->dialBusy && !impl_->knockUntil && impl_->dialPhase==Impl::DialIdle)delay=0;
    if(impl_->retryAt && !impl_->dialBusy && !impl_->knockUntil && impl_->dialPhase==Impl::DialIdle){
        const int remaining=impl_->retryAt>now?int(impl_->retryAt-now):0;
        if(delay<0 || remaining<delay)delay=remaining;
    }
    pthread_mutex_unlock(&impl_->mutex);
    impl_->wake.wait(delay);
}

void GapService::resumePeer(const std::string& peer,bool authenticated) {
    std::string address=colonAddress(peer);
    if(address.empty())return;
    pthread_mutex_lock(&impl_->mutex);
    impl_->returnPeer=address;
    if(authenticated)impl_->authenticatedPeer=address;
    impl_->retryAt=monotonicMs()+4000;
    impl_->initialDiscovery=false;
    pthread_mutex_unlock(&impl_->mutex);
    impl_->wake.notify();
}

void GapService::releaseCarLink(bool authenticated) {
    pthread_mutex_lock(&impl_->mutex);

    const bool owned=impl_->dialHanded;
    const std::string peer=impl_->dialAddress,service=impl_->dialService;
    Client* client=impl_->client;
    if(authenticated && !peer.empty())impl_->authenticatedPeer=peer;
    impl_->dialHanded = false;
    impl_->queuedPeer.clear();impl_->retryAt=0;impl_->requireSolePeer=false;
    impl_->dialBusy = false;
    impl_->dialPhase = Impl::DialIdle;
    impl_->knockUntil = 0;
    // Registration alone does not guarantee delivery of a serial knock.
    // Recheck the authenticated peer even when registration succeeded.
    // Failed opens/handshakes must never arm another dial.
    if(authenticated && (impl_->registered || impl_->state.state()==DialReady) && !impl_->dialAddress.empty()){
        const uint64_t now=monotonicMs();
        impl_->dialNotBefore=std::max(now+1500,impl_->nextDial);
        impl_->knockUntil=impl_->dialNotBefore+kKnockWindowMs;
        impl_->dialPhase=Impl::DialDevices;
        impl_->dialService=kStoreServiceName;
        impl_->returnPeer=impl_->dialAddress;
        impl_->retryAt=0;
        printf("[GapService] rechecking paired phone after session close\n");fflush(stdout);
    }
    pthread_mutex_unlock(&impl_->mutex);
    // Closing a character fd does not always retire the car-opened RFCOMM
    // instance. Only release our own confirmed, dedicated Store node.
    if(owned && client && sameStoreService(service) && !peer.empty() && access(kCarDialNode,F_OK)==0){
        std::vector<uint8_t> payload;
        Client::putString(payload,kCarDialDevice);Client::putString(payload,kCarDialInstance);
        Client::putString(payload,peer.c_str());Client::putString(payload,service.c_str());
        client->send(kReqStoreDisconnect,payload);
    }
    impl_->wake.notify();
}

void GapService::finishPhoneLink(const Candidate& candidate,bool knocked) {
    pthread_mutex_lock(&impl_->mutex);
    impl_->state.discardCandidate();
    if(knocked)impl_->queueDial(candidate.address,monotonicMs(),"serial knock");
    pthread_mutex_unlock(&impl_->mutex);
}

bool GapService::pollCarLink(Candidate& out) {
    if (!impl_->client) return false;
    pthread_mutex_lock(&impl_->mutex);
    State phase=impl_->state.state();
    if ((!impl_->registered && phase!=CheckingDial && phase!=DialReady) || impl_->dialHanded) { pthread_mutex_unlock(&impl_->mutex); return false; }
    uint64_t now = monotonicMs();
    if(impl_->dialBusy && impl_->dialPhase==Impl::DialServices && now>=impl_->dialNotBefore){
        printf("[GapService] Store service lookup timed out\n");
        impl_->finishServiceLookup("",now);
    }else if (impl_->dialBusy && now >= impl_->dialNotBefore) {
        impl_->dialBusy = false;
        impl_->dialPhase = Impl::DialIdle;
        impl_->knockUntil = 0;
    }
    if (impl_->dialPhase == Impl::DialNode) {
        pthread_mutex_unlock(&impl_->mutex);
        struct stat st;
        if (lstat(kCarDialNode, &st) == 0 && S_ISCHR(st.st_mode)) {
            pthread_mutex_lock(&impl_->mutex);
            impl_->dialHanded = true;
            out = Candidate(NodeIdentity(kCarDialNode, uint64_t(st.st_dev), uint64_t(st.st_ino)), impl_->dialAddress);
            pthread_mutex_unlock(&impl_->mutex);
            return true;
        }
        pthread_mutex_lock(&impl_->mutex);
        if (now > impl_->dialNotBefore + 5000) {
            printf("[GapService] /dev/nbtstore did not appear after an accepted dial\n"); fflush(stdout);
            impl_->dialPhase = Impl::DialIdle;
            impl_->knockUntil = 0;
        }
        pthread_mutex_unlock(&impl_->mutex);
        return false;
    }
    if(!impl_->dialBusy && !impl_->knockUntil && impl_->dialPhase==Impl::DialIdle){
        if(!impl_->queuedPeer.empty()){
            std::string peer=impl_->queuedPeer;impl_->queuedPeer.clear();
            if(now<=impl_->queuedUntil)impl_->queueDial(peer,now,"pending Store request");
        }
        if(impl_->retryAt && now>=impl_->retryAt){
            impl_->retryAt=0;
            impl_->queueDial(impl_->returnPeer,now,"previous authenticated session");
        }
    }
    if(impl_->initialDiscovery && !impl_->dialBusy && impl_->dialPhase==Impl::DialIdle && !impl_->knockUntil){
        impl_->initialDiscovery=false;
        impl_->dialAddress.clear();
        impl_->dialNotBefore=now;
        impl_->knockUntil=now+kKnockWindowMs;
    }
    if (impl_->dialBusy || !impl_->knockUntil || now >= impl_->knockUntil || now < impl_->dialNotBefore) {
        if(!impl_->dialBusy && impl_->knockUntil && now>=impl_->knockUntil){
            impl_->dialPhase=Impl::DialIdle;impl_->knockUntil=0;
        }
        pthread_mutex_unlock(&impl_->mutex); return false;
    }
    bool services=impl_->dialPhase==Impl::DialServices;
    std::string service=impl_->dialService;
    bool connect=impl_->dialPhase==Impl::DialConnect;
    std::string address=impl_->dialAddress;
    impl_->dialBusy=true;
    impl_->dialNotBefore=now+(connect?12000:3000);
    if(connect)impl_->nextDial=now+kDialCooldownMs;
    else if(!services)impl_->dialPhase=Impl::DialDevices;
    Client* client=impl_->client;
    pthread_mutex_unlock(&impl_->mutex);

    std::vector<uint8_t> payload;
    if(connect){
        Client::putString(payload,kCarDialDevice);
        Client::putString(payload,kCarDialInstance);
        Client::putString(payload,address.c_str());
        Client::putString(payload,service.c_str());

    }
    if(services)Client::putString(payload,address.c_str());
    if(!client->send(connect?kReqServiceConnect:services?kReqServiceListQuery:kReqDeviceListGet,payload)){
        pthread_mutex_lock(&impl_->mutex);
        if(services && impl_->dialPhase==Impl::DialServices && impl_->dialBusy){
            impl_->finishServiceLookup("",monotonicMs());
            impl_->wake.notify();
        }else{
            impl_->dialBusy=false;impl_->dialPhase=Impl::DialIdle;impl_->knockUntil=0;
        }
        pthread_mutex_unlock(&impl_->mutex);
    }
    return false;
}

std::string GapService::lastError() const { pthread_mutex_lock(&impl_->mutex); std::string v = impl_->error; pthread_mutex_unlock(&impl_->mutex); return v; }
State GapService::state() const { pthread_mutex_lock(&impl_->mutex); State v = impl_->state.state(); pthread_mutex_unlock(&impl_->mutex); return v; }

} // namespace npm_companion
