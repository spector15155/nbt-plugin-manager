// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
#include "framework.hpp"
#if !defined(NBTPM_LAB)
#error HMI integration is lab-only and must not be included in diagnostic releases.
#endif
#include "start_guard.hpp"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <dlfcn.h>
#include <new>
extern char** environ;
#ifndef RTLD_DEFAULT
#define RTLD_DEFAULT ((void*)-2)
#endif
namespace {
bmw::PluginApp* app = NULL;
pid_t child = 0;
void* appVtable[36];
struct Runner { void** vptr; } runner;
void* runnerVtable[5];
bool polling = false;
bool failed = false;
npm::SettingsRoot settings;
void callbackFailed() throw() {
    polling = false; failed = true;
    // Do not call the BMW framework again from an exception handler.
    fputs("NBT-PM: HMI callback exception; actions disabled\n", stderr);
}
void noop(void*) {}
void message(const char* s) { if (app) app->updateModel(13, s); }
bool launch(const char* action, const char* extra = NULL) {
    if (child > 0) { message("An operation is still running"); return false; }
    std::string log = settings.file("manager.log");
    int fd = open(log.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0600);
    if (fd < 0) { message("PM010: create /var/opt/nbtpm during bootstrap"); return false; }
    posix_spawn_file_actions_t fa; posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, fd, 1); posix_spawn_file_actions_adddup2(&fa, fd, 2);
    if (fd > 2) posix_spawn_file_actions_addclose(&fa, fd);
    char* args[] = { (char*)"/fs/sda0/opt/nbtpm/nbtpm", (char*)"ui", const_cast<char*>(action), const_cast<char*>(extra), NULL };
    int rc = posix_spawn(&child, args[0], &fa, NULL, args, environ);
    posix_spawn_file_actions_destroy(&fa); close(fd);
    if (rc != 0) { child = 0; message("PM010: cannot start /opt/nbtpm/nbtpm"); return false; }
    message("Working... do not switch off power"); return true;
}
void poll(void*) try {
    if (!app || !polling) return;
    if (child > 0) {
        int status = 0; pid_t result = waitpid(child, &status, WNOHANG);
        if (result > 0) {
            child = 0;
            if (!WIFEXITED(status)) message("PM011: helper interrupted; check recovery / reboot");
            else {
                std::string statusPath = settings.file("status");
                FILE* f = fopen(statusPath.c_str(), "r");
                if (f) {
                    char line[1024];
                    for (unsigned model = 11; model <= 13; ++model) {
                        if (!fgets(line, sizeof(line), f)) break;
                        line[strcspn(line, "\r\n")] = 0;
                        try { app->updateModel(model, line); } catch (...) { fclose(f); throw; }
                    }
                    fclose(f);
                } else message("PM010: no status; see /var/opt/nbtpm/manager.log");
            }
        } else if (result < 0 && errno != EINTR) { child = 0; message("PM011: lost helper; reboot before another operation"); }
    }
    app->post(reinterpret_cast<bmw::Runnable*>(&runner), 750);
} catch (...) { callbackFailed(); }
#define ACTION(name, command) bool name(void*, const bmw::Parcel&) try { if (!polling || failed) return false; return launch(command); } catch (...) { callbackFailed(); return false; }
ACTION(scan, "scan") ACTION(next, "next") ACTION(install, "install") ACTION(adopt, "adopt")
ACTION(enable, "enable") ACTION(disable, "disable") ACTION(removePackage, "remove")
ACTION(rollback, "rollback") ACTION(confirm, "confirm") ACTION(recover, "recover")
bool init(bmw::PluginApp* self) try {
    polling = false;
    if (failed || !self->onInit()) { failed = true; return false; }
    void** base = reinterpret_cast<void**>(dlsym(RTLD_DEFAULT, "_ZTVN3bmw8RunnableE"));
    if (!base) { failed = true; message("PM002: unsupported Runnable ABI; actions disabled"); return false; }
    bool (*handlers[])(void*, const bmw::Parcel&) = { scan, next, install, adopt, enable, disable, removePackage, rollback, confirm, recover };
    for (unsigned i = 0; i < 10; ++i) { bmw::ActionDelegate d; d.object = self; d.stub = handlers[i]; self->addHandler(21+i, d); }
    memcpy(runnerVtable, base, sizeof(runnerVtable)); runnerVtable[2] = (void*)&noop;
    runnerVtable[3] = (void*)&noop; runnerVtable[4] = (void*)&poll; runner.vptr = runnerVtable + 2;
    polling = true;
    char pid[24]; snprintf(pid, sizeof(pid), "%d", (int)getpid());
    if (!launch("init", pid)) { polling = false; failed = true; return false; }
    self->post(reinterpret_cast<bmw::Runnable*>(&runner), 750); return true;
} catch (...) { callbackFailed(); return false; }
void finalize(bmw::PluginApp* self) try { polling = false; app = NULL; self->onFinalize(); }
catch (...) { callbackFailed(); }
void error(bmw::PluginApp*, unsigned, const bmw::BasicString<char>&) try {
    polling = false; failed = true; message("PM002: HMI framework error");
} catch (...) { callbackFailed(); }
bmw::PluginApp* create(bmw::IDispatcher& d, const char* name, const bmw::Bundle& p, const bmw::Bundle& c) {
    void* memory = NULL;
    try {
    if (app || failed) return NULL;
    // Must precede the BMW constructor and every vtable read/write. Current allowlist is empty.
    if (!npmguard::allowed()) return NULL;
    const char* required[] = { "_ZTVN3bmw8RunnableE", "_ZN3bmw9PluginApp11updateModelEjPKc",
        "_ZN3bmw9PluginApp6onInitEv", "_ZN3bmw9PluginApp10onFinalizeEv" };
    for (unsigned i = 0; i < sizeof(required)/sizeof(required[0]); ++i)
        if (!dlsym(RTLD_DEFAULT, required[i])) return NULL;
    memory = ::operator new(0x200); memset(memory, 0, 0x200);
    app = new(memory) bmw::PluginApp(d, bmw::BasicString<char>(name ? name : "NpmManager"), 1, 0, bmw::RHMI_INTERFACE_VERSION_1, p, c);
    void** base = *reinterpret_cast<void***>(app); memcpy(appVtable, base - 2, sizeof(appVtable));
    appVtable[23] = (void*)&error; appVtable[24] = (void*)&init; appVtable[25] = (void*)&finalize;
    *reinterpret_cast<void***>(app) = appVtable + 2; return app;
    } catch (...) {
        // Free storage only if construction never completed. Do not retry framework cleanup on a failed ABI.
        if (!app) ::operator delete(memory);
        app = NULL; callbackFailed(); return NULL;
    }
}
void destroy(void* object) try {
    if (!object) return;
    polling = false;
    if (object == app) app = NULL;
    void** vt = *reinterpret_cast<void***>(object); reinterpret_cast<void(*)(void*)>(vt[1])(object);
} catch (...) { callbackFailed(); }
}
extern "C" {
struct Info {
    uint16_t major, minor; const char* name; const char* vendor; uint32_t rhmi;
    bmw::PluginApp* (*create)(bmw::IDispatcher&, const char*, const bmw::Bundle&, const bmw::Bundle&); void (*destroy)(void*);
};
__attribute__((visibility("default"))) Info pluginAppInfo = { 1, 0, "Plugin Manager", "NBT-PM", 1, &create, &destroy };
}
