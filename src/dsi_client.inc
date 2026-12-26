// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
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
    bool open(void (*a)(Client*), void (*d)(Client*, uint32_t, uint32_t, const uint8_t*, uint32_t), void* u, const char* iface, const char* role, int major, int minor) {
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
        g_syms.connCtor(conn); g_syms.cliCtor(cli, iface, role, major, minor);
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
