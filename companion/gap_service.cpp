// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
#include "gap_service.hpp"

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

namespace npm_companion {
namespace {

const char kGapIface[] = "SGBluetoothGap";
const char kGapRole[] = "BSS_GAP";
const int kGapMajor = 35, kGapMinor = 0;
const uint32_t kRegister = 0x2e, kDeregister = 0x2f;
const uint32_t kRegisterResponse = 0x80000043, kDeregisterResponse = 0x80000044;
const uint32_t kMaxPayload = 4096, kMaxString = 96, kLeaseTimeoutMs = 30000;

uint64_t monotonicMs() {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return uint64_t(ts.tv_sec) * 1000 + uint64_t(ts.tv_nsec / 1000000);
}

bool parseString(const uint8_t* p, uint32_t len, uint32_t& offset, std::string& out) {
    if (!p || offset > len || len - offset < 4) return false;
    uint32_t n = uint32_t(p[offset]) | uint32_t(p[offset + 1]) << 8 |
                 uint32_t(p[offset + 2]) << 16 | uint32_t(p[offset + 3]) << 24;
    offset += 4;
    if (!n || n > kMaxString || n > len - offset || p[offset + n - 1] != 0) return false;
    out.assign(reinterpret_cast<const char*>(p + offset), n - 1);
    offset += n;
    while (offset & 3) { if (offset >= len || p[offset] != 0) return false; ++offset; }
    return true;
}

bool parseAddressService(const uint8_t* p, uint32_t len, uint32_t id,
                         std::string& address, std::string& service) {
    uint32_t off = 0;
    std::string name;
    if (id == kGapServiceRequest && !parseString(p, len, off, name)) return false;
    return parseString(p, len, off, address) && parseString(p, len, off, service) && off == len;
}

bool deviceNodes(std::vector<NodeIdentity>& out, std::string& error) {
    out.clear();
    for (int i = 0; i != 8; ++i) {
        char path[32];
        snprintf(path, sizeof(path), "/dev/btspp%d", i);
        struct stat st;
        if (lstat(path, &st) == 0) {
            out.push_back(NodeIdentity(path, uint64_t(st.st_dev), uint64_t(st.st_ino)));
        } else if (errno != ENOENT) {
            error = std::string("cannot inspect ") + path + ": " + strerror(errno);
            return false;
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
    Client* cleanupClient;
    bool registered;
    bool registrationAttempted;
    bool registrationComplete;
    bool deregisterDone;
    uint32_t deregisterError;
    std::string error;
    Impl() : client(NULL), cleanupClient(NULL), registered(false), registrationAttempted(false), registrationComplete(false),
        deregisterDone(false), deregisterError(0xffffffffu) {
        pthread_mutex_init(&mutex, NULL);
    }
    ~Impl() { pthread_mutex_destroy(&mutex); }

    static void attached(Client* c) {
        Impl* self = static_cast<Impl*>(c->owner);
        if (c == self->cleanupClient) {
            std::vector<uint8_t> p; Client::putString(p, kDebugServiceName);
            if (!c->send(kDeregister, p)) {
                pthread_mutex_lock(&self->mutex); self->deregisterDone = true; self->deregisterError = 0xfffffffeu; pthread_mutex_unlock(&self->mutex);
            }
            return;
        }
        pthread_mutex_lock(&self->mutex);
        if (self->state.state() != Registering) { pthread_mutex_unlock(&self->mutex); return; }
        self->registrationAttempted = true;
        pthread_mutex_unlock(&self->mutex);
        for (uint32_t id = kGapServiceRequest; id <= kGapServiceRequestError; ++id) c->notify(id);
        std::vector<uint8_t> p;
        Client::putString(p, kDebugServiceName); Client::putString(p, kDebugServiceUuid);
        Client::putString(p, kDebugServiceUuid); Client::putU32(p, 0);
        if (!c->send(kRegister, p)) {
            pthread_mutex_lock(&self->mutex); self->state.fail("DSI send failed while registering NbtStoreDebug");
            self->error = self->state.error(); self->registrationComplete = true; pthread_mutex_unlock(&self->mutex);
        } else {
            pthread_mutex_lock(&self->mutex); self->registrationComplete = false; pthread_mutex_unlock(&self->mutex);
        }
    }

    static void data(Client* c, uint32_t type, uint32_t id, const uint8_t* payload, uint32_t len) {
        Impl* self = static_cast<Impl*>(c->owner);
        pthread_mutex_lock(&self->mutex);
        if (c == self->cleanupClient) {
            if (len > kMaxPayload || (len && !payload)) {
                self->deregisterError = 0xffffffffu; self->deregisterDone = true;
            } else if (type == 0x200 && id == kDeregisterResponse) {
                self->deregisterError = len == 4 ? uint32_t(payload[0]) | uint32_t(payload[1]) << 8 |
                    uint32_t(payload[2]) << 16 | uint32_t(payload[3]) << 24 : 0xffffffffu;
                self->deregisterDone = true;
            } else if (type == 0x202 || type == 0x204) {
                self->deregisterError = 0xffffffffu;
                self->deregisterDone = true;
            }
            pthread_mutex_unlock(&self->mutex); return;
        }
        if (id == 0xffffffffu || len > kMaxPayload || (len && !payload)) {
            self->state.fail("invalid or oversized DSI response metadata"); self->error = self->state.error();
            pthread_mutex_unlock(&self->mutex); return;
        }
        if (type == 0x200 && id == kRegisterResponse) {
            uint32_t gapError = len == 4 ? uint32_t(payload[0]) | uint32_t(payload[1]) << 8 |
                uint32_t(payload[2]) << 16 | uint32_t(payload[3]) << 24 : 0xffffffffu;
            bool ok = gapError == 0;
            State before = self->state.state();
            self->registrationComplete = true;
            if (ok) self->registered = true;  // even a late response after timeout must be cleaned up on stop()
            if (before == Stopping) {
                if (!ok) self->error = "NbtStoreDebug registration was not accepted; no deregistration sent";
            } else if (before == Registering) {
                if (!self->state.registrationResult(ok, monotonicMs()))
                    self->error = self->state.error().empty() ? "NbtStoreDebug registration rejected by GAP" : self->state.error();
            } else if (!ok) {
                self->error = "NbtStoreDebug registration was not accepted";
            }
        } else if (type == 0x204 && (id == kGapServiceRequest || id == kGapServiceRequestComplete || id == kGapServiceRequestError)) {
            std::string address, service;
            if (!parseAddressService(payload, len, id, address, service)) {
                self->state.fail("malformed bounded GAP service event"); self->error = self->state.error();
            } else if (!self->state.event(id, address, service, monotonicMs())) self->error = self->state.error();
        } else if (type == 0x202 || type == 0x204 || type == 0x200) {
            self->state.fail("unexpected or rejected GAP DSI message"); self->error = self->state.error();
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
    if (!guard.nbtAadAbsent) {
        pthread_mutex_lock(&impl_->mutex); impl_->state.fail("refusing Bluetooth debug lease: NBT-AAD absence was not proven");
        impl_->error = impl_->state.error(); pthread_mutex_unlock(&impl_->mutex); return false;
    }
    std::vector<NodeIdentity> baseline; std::string why;
    if (!deviceNodes(baseline, why) || !baseline.empty()) {
        pthread_mutex_lock(&impl_->mutex);
        impl_->state.fail(why.empty() ? "refusing Bluetooth debug lease: a btspp node already exists" : why);
        impl_->error = impl_->state.error(); pthread_mutex_unlock(&impl_->mutex); return false;
    }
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
    printf("[GapService] temporary NbtStoreDebug registration requested; standalone-only, no device nodes opened\n");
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
        if (!impl_->snapshot(nodes)) return false;
        pthread_mutex_lock(&impl_->mutex);
        bool ready = impl_->state.takeCandidate(candidate);
        State s = impl_->state.state();
        std::string err = impl_->error;
        if (s == Registering || s == Waiting) impl_->state.timeout(monotonicMs());
        State after = impl_->state.state();
        if (after == Failed) { err = impl_->state.error(); impl_->error = err; }
        pthread_mutex_unlock(&impl_->mutex);
        if (ready) {
            std::vector<NodeIdentity> now; std::string statErr;
            if (!deviceNodes(now, statErr) || now.size() != 1 || !(now[0] == candidate.node)) {
                pthread_mutex_lock(&impl_->mutex); impl_->state.fail("candidate node disappeared or changed before handoff");
                impl_->error = impl_->state.error(); pthread_mutex_unlock(&impl_->mutex); return false;
            }
            return true;
        }
        if (after == Failed) return false;
        if (monotonicMs() >= end) return false;
        usleep(100000);
    } while (true);
}

bool GapService::rearm(const RearmGuard& guard) {
    if (!guard.nbtAadAbsent) {
        pthread_mutex_lock(&impl_->mutex); impl_->state.fail("refusing reconnect: NBT-AAD absence was not proven");
        impl_->error = impl_->state.error(); pthread_mutex_unlock(&impl_->mutex); return false;
    }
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
    if (!deviceNodes(nodes, why) || !nodes.empty()) {
        pthread_mutex_lock(&impl_->mutex);
        impl_->state.fail(why.empty() ? "refusing reconnect: a btspp node still exists" : why);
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
        impl_->cleanupClient = new Client;
        bool opened = impl_->cleanupClient->open(&Impl::attached, &Impl::data, impl_);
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

std::string GapService::lastError() const { pthread_mutex_lock(&impl_->mutex); std::string v = impl_->error; pthread_mutex_unlock(&impl_->mutex); return v; }
State GapService::state() const { pthread_mutex_lock(&impl_->mutex); State v = impl_->state.state(); pthread_mutex_unlock(&impl_->mutex); return v; }

} // namespace npm_companion
