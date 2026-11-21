// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
#include "spp_gate.hpp"

#include <stdio.h>
#include <string.h>

#ifdef __QNXNTO__

#include <fcntl.h>
#include <pthread.h>
#include <sys/dispatch.h>
#include <sys/iofunc.h>
#include <sys/neutrino.h>
#include <unistd.h>

namespace npm_companion {
namespace {

struct Gate {
    iofunc_attr_t attr;
    dispatch_t* dpp;
    dispatch_context_t* ctp;
    int id;
    resmgr_connect_funcs_t connect;
    resmgr_io_funcs_t io;
    pthread_t thread;
    pthread_mutex_t mu;
    bool running;
    bool attached;
    bool joined;
};

std::string openerProgram(int pid) {
    char proc[64], link[256];
    snprintf(proc, sizeof proc, "/proc/%d/exefile", pid);
    ssize_t n = readlink(proc, link, sizeof link - 1);
    if (n <= 0) return std::string();
    link[n] = 0;
    return sppProgramBase(link);
}

int onOpen(resmgr_context_t* ctp, io_open_t*, RESMGR_HANDLE_T*, void*) {
    std::string program = openerProgram((int)ctp->info.pid);
    int answer = sppGateAnswer(program);
    printf("[SppGate] open pid=%d program=%.64s answer=%d\n", (int)ctp->info.pid, program.empty() ? "-" : program.c_str(), answer);
    fflush(stdout);
    return answer;
}

void* threadMain(void* arg) {
    Gate* gate = static_cast<Gate*>(arg);
    struct timespec tick;
    tick.tv_sec = 0;
    tick.tv_nsec = 500000000L;
    dispatch_timeout(gate->dpp, &tick);
    for (;;) {
        pthread_mutex_lock(&gate->mu);
        bool run = gate->running;
        pthread_mutex_unlock(&gate->mu);
        if (!run) break;
        dispatch_context_t* ready = dispatch_block(gate->ctp);
        if (ready) {
            gate->ctp = ready;
            dispatch_handler(ready);
        } else if (errno != ETIMEDOUT && errno != EINTR) {
            break;
        }
    }
    return NULL;
}

}  // namespace

struct SppGate::Impl {
    Gate gate;
    Impl() { memset(&gate, 0, sizeof gate); gate.id = -1; pthread_mutex_init(&gate.mu, NULL); }
    ~Impl() { pthread_mutex_destroy(&gate.mu); }
};

SppGate::SppGate() : impl_(new Impl) {}
SppGate::~SppGate() { detach(); delete impl_; }

bool SppGate::attach(const char* path, std::string* error) {
    if (!path || !error) return false;
    if (impl_->gate.attached) return true;
    Gate* gate = &impl_->gate;
    gate->dpp = dispatch_create();
    if (!gate->dpp) { *error = "dispatch_create failed"; return false; }
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &gate->connect, _RESMGR_IO_NFUNCS, &gate->io);
    gate->connect.open = onOpen;
    iofunc_attr_init(&gate->attr, S_IFCHR | 0666, NULL, NULL);
    resmgr_attr_t limits;
    memset(&limits, 0, sizeof limits);
    limits.nparts_max = 1;
    limits.msg_max_size = 2048;
    // BEFORE puts this ahead of the stack node that appears with a link.
    // Omitting SELF lets this process open the real node.
    gate->id = resmgr_attach(gate->dpp, &limits, path, _FTYPE_ANY, _RESMGR_FLAG_BEFORE, &gate->connect, &gate->io,
                             reinterpret_cast<RESMGR_HANDLE_T*>(&gate->attr));
    if (gate->id == -1) {
        *error = std::string("resmgr_attach failed: ") + strerror(errno);
        dispatch_destroy(gate->dpp);
        gate->dpp = NULL;
        return false;
    }
    gate->ctp = dispatch_context_alloc(gate->dpp);
    if (!gate->ctp) {
        *error = "dispatch_context_alloc failed";
        resmgr_detach(gate->dpp, gate->id, _RESMGR_DETACH_ALL);
        dispatch_destroy(gate->dpp);
        gate->dpp = NULL;
        gate->id = -1;
        return false;
    }
    pthread_mutex_lock(&gate->mu);
    gate->running = true;
    pthread_mutex_unlock(&gate->mu);
    if (pthread_create(&gate->thread, NULL, threadMain, gate) != 0) {
        *error = "gate thread did not start";
        gate->running = false;
        resmgr_detach(gate->dpp, gate->id, _RESMGR_DETACH_ALL);
        dispatch_context_free(gate->ctp);
        dispatch_destroy(gate->dpp);
        gate->ctp = NULL;
        gate->dpp = NULL;
        gate->id = -1;
        return false;
    }
    gate->attached = true;
    printf("[SppGate] attached before %s; NBTMediaMainApp opens are refused\n", path);
    fflush(stdout);
    return true;
}

void SppGate::detach() {
    if (!impl_) return;
    Gate* gate = &impl_->gate;
    if (!gate->attached && gate->id == -1 && !gate->dpp) return;
    if (gate->id != -1 && gate->dpp) resmgr_detach(gate->dpp, gate->id, _RESMGR_DETACH_ALL);
    gate->id = -1;
    pthread_mutex_lock(&gate->mu);
    gate->running = false;
    pthread_mutex_unlock(&gate->mu);
    if (gate->attached && !gate->joined) {
        pthread_join(gate->thread, NULL);
        gate->joined = true;
    }
    if (gate->ctp) dispatch_context_free(gate->ctp);
    gate->ctp = NULL;
    if (gate->dpp) dispatch_destroy(gate->dpp);
    gate->dpp = NULL;
    gate->attached = false;
}

}  // namespace npm_companion

#else

namespace npm_companion {
struct SppGate::Impl {};
SppGate::SppGate() : impl_(NULL) {}
SppGate::~SppGate() {}
bool SppGate::attach(const char*, std::string* error) {
    if (error) *error = "the media gate attaches only on the head unit";
    return false;
}
void SppGate::detach() {}
}  // namespace npm_companion

#endif
