// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
#include "framework.hpp"
#if !defined(NBTPM_LAB)
#error HMI integration is lab-only and must not be included in diagnostic releases.
#endif
#include "start_guard.hpp"
#include "../src/ui_catalog.hpp"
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
npm::uicatalog::Catalog catalog;
void callbackFailed() throw() {
    polling = false; failed = true;
    // Do not call the BMW framework again from an exception handler.
    fputs("NBT-PM: HMI callback exception; actions disabled\n", stderr);
}
void noop(void*) {}
void message(const char* s) { if (app) app->updateModel(11, s); }
void property(unsigned component,unsigned id,bool value){bmw::Parcel p(value);app->setProperty(component,id,p);}
void render(const npm::uicatalog::Catalog& value) {
    // Inventory is descriptive. This UI build never issues settings mutations.
    npm::need(value.rows.size()<=npm::uicatalog::MaxRows,"PM028","Too many UI rows");
    for(size_t i=0;i<value.rows.size();++i)npm::need(npm::uicatalog::visible(value.rows[i]),"PM028","Protected plugin cannot have a settings page");
    for(unsigned i=0;i<npm::uicatalog::MaxRows;++i){
        bool visible=i<value.rows.size();unsigned detail=4000+i*4;
        if(visible){
            const npm::uicatalog::Row& row=value.rows[i];
            std::string name=npm::uicatalog::name(row);if(row.source>=2)name+=" (user)";
            app->updateModel(200+i,name.c_str());
            app->updateModel(300+i,bmw::ImageID(npm::uicatalog::icon(row)));
            app->updateModel(500+i,("Version: "+row.version).c_str());
            const char* kind=row.kind==3?"Managed plugin":"Not managed";
            app->updateModel(800+i,kind);
            app->updateModel(600+i,row.enabled==1);app->updateModel(700+i,row.autostart==1);
            property(detail+1,3,row.enabled!=2);property(detail+2,3,row.autostart!=2);
            std::string note=npm::uicatalog::note(row);size_t split=note.size()>43?note.rfind(' ',43):std::string::npos;
            app->updateModel(900+i,(split==std::string::npos?note:note.substr(0,split)).c_str());
            app->updateModel(1100+i,(split==std::string::npos?std::string():note.substr(split+1)).c_str());
            property(detail+1,1,false);property(detail+2,1,false);
        }
        property(400+i,3,visible);property(400+i,1,visible);
    }
    catalog=value;std::ostringstream title;title<<value.rows.size()<<" installed plugins";
    if(value.omitted)title<<" | "<<value.omitted<<" entries not shown";
    if(value.rows.empty())title.str("No readable installed plugins");
    message(title.str().c_str());
}
bool refresh() {
    if(child>0)return false;
    std::string log = settings.file("manager.log");
    npm::path(log);
    int flags=O_WRONLY|O_CREAT|O_APPEND|O_NONBLOCK;
#ifdef O_NOFOLLOW
    flags|=O_NOFOLLOW;
#endif
    int fd = open(log.c_str(),flags,0600);
    if (fd < 0) { message("PM010: create /var/opt/nbtpm during bootstrap"); return false; }
    struct stat metadata;
    if(fstat(fd,&metadata)!=0 || !S_ISREG(metadata.st_mode) || metadata.st_uid!=geteuid() ||
       metadata.st_nlink!=1 || (metadata.st_mode&07777)!=0600 || metadata.st_size>1024*1024){close(fd);message("Plugin reader log is unavailable.");return false;}
    posix_spawn_file_actions_t fa;
    if(posix_spawn_file_actions_init(&fa)!=0){close(fd);return false;}
    int setup=posix_spawn_file_actions_adddup2(&fa,fd,1);
    if(!setup)setup=posix_spawn_file_actions_adddup2(&fa,fd,2);
    if(!setup && fd>2)setup=posix_spawn_file_actions_addclose(&fa,fd);
    if(setup){posix_spawn_file_actions_destroy(&fa);close(fd);return false;}
    char pid[24];snprintf(pid,sizeof(pid),"%d",(int)getpid());
    char* args[] = { (char*)"/fs/sda0/opt/nbtpm/nbtpm", (char*)"ui", (char*)"browse", pid, NULL };
    int rc = posix_spawn(&child, args[0], &fa, NULL, args, environ);
    posix_spawn_file_actions_destroy(&fa); close(fd);
    if (rc != 0) { child = 0; message("PM010: cannot start /opt/nbtpm/nbtpm"); return false; }
    message("Reading installed plugins..."); return true;
}
void poll(void*) try {
    if (!app || !polling) return;
    if (child > 0) {
        int status = 0; pid_t result = waitpid(child, &status, WNOHANG);
        if (result > 0) {
            child = 0;
            if(!WIFEXITED(status) || WEXITSTATUS(status)!=0)message("Could not read plugins. See manager log.");
            else try{
                const std::string file=settings.file("ui-catalog");npm::path(file);struct stat s=npm::regular(file,npm::uicatalog::MaxFrame);
                npm::need(s.st_uid==geteuid() && !(s.st_mode&0077) && s.st_nlink==1,"PM028","Unsafe UI snapshot");
                render(npm::uicatalog::decode(npm::read(file,npm::uicatalog::MaxFrame),(unsigned)getpid()));
            }catch(const std::exception&){message("Plugin list unavailable. See manager log.");}
        } else if (result < 0 && errno != EINTR) { child = 0; message("Plugin reader is unavailable."); }
    }
    app->post(reinterpret_cast<bmw::Runnable*>(&runner), 750);
} catch (...) { callbackFailed(); }
bool unavailable(void*,const bmw::Parcel&) try {return false;}catch(...){return false;}
bool focused(void*,const bmw::Parcel& p) try {bool on=false;p.readBool(on);if(on && polling && !failed)refresh();return true;}
catch(...){callbackFailed();return false;}
bool init(bmw::PluginApp* self) try {
    polling = false;
    if (failed || !self->onInit()) { failed = true; return false; }
    void** base = reinterpret_cast<void**>(dlsym(RTLD_DEFAULT, "_ZTVN3bmw8RunnableE"));
    if (!base) { failed = true; message("PM002: unsupported Runnable ABI; actions disabled"); return false; }
    bmw::ActionDelegate action;action.object=self;action.stub=&unavailable;
    for(unsigned i=0;i<npm::uicatalog::MaxRows*2;++i)self->addHandler(2000+i,action);
    bmw::ActionDelegate focus;focus.object=self;focus.stub=&focused;self->addHandler(10,1,focus);
    memcpy(runnerVtable, base, sizeof(runnerVtable)); runnerVtable[2] = (void*)&noop;
    runnerVtable[3] = (void*)&noop; runnerVtable[4] = (void*)&poll; runner.vptr = runnerVtable + 2;
    polling = true;
    render(npm::uicatalog::Catalog());
    if (!refresh()) { polling = false; failed = true; return false; }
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
    // Must precede the BMW constructor and every vtable read/write.
    if (!npmguard::allowed()) return NULL;
    const char* required[] = { "_ZTVN3bmw8RunnableE", "_ZN3bmw9PluginApp11updateModelEjPKc",
        "_ZN3bmw9PluginApp6onInitEv", "_ZN3bmw9PluginApp10onFinalizeEv",
        "_ZN3bmw9PluginApp11updateModelEjb", "_ZN3bmw9PluginApp11updateModelEjRKNS_7ImageIDE",
        "_ZN3bmw9PluginApp11setPropertyEjjRKNS_6ParcelE", "_ZN3bmw7ImageIDC1Ej",
        "_ZN3bmw6ParcelC1Eb", "_ZN3bmw6ParcelD1Ev", "_ZNK3bmw6Parcel8readBoolERb",
        "_ZN3bmw9PluginApp10addHandlerEjjRKNS_8DelegateIbRKNS_6ParcelEvvvEE" };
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
