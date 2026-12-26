// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
#include "framework.hpp"
#if !defined(NBTPM_LAB)
#error HMI integration is lab-only and must not be included in diagnostic releases.
#endif
#include "start_guard.hpp"
#include "../src/ui_catalog.hpp"
#include "reader_spawn.hpp"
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
#include <stdarg.h>
extern char** environ;
#ifndef RTLD_DEFAULT
#define RTLD_DEFAULT ((void*)-2)
#endif
namespace {
namespace text {
enum Id {
    None=0,
#define NBT_TEXT(name,id,english,russian) name=id,
#include "manager_texts.inc"
#undef NBT_TEXT
};
}
bmw::PluginApp* app = NULL;
pid_t child = 0;
void* appVtable[36];
struct Runner { void** vptr; } runner;
void* runnerVtable[5];
bool polling = false;
bool failed = false;
npm::SettingsRoot settings;
npm::uicatalog::Catalog catalog;
std::string request;
unsigned requestSerial=0;
uint64_t readerDeadline=0;
bool readerPending=false;
int readerLog=-1;
void readerTrace(const char* format,...) throw(){
    if(readerLog<0)return;
    char line[640];va_list args;va_start(args,format);int n=vsnprintf(line,sizeof(line),format,args);va_end(args);
    if(n>0){size_t size=n>=(int)sizeof(line)?sizeof(line)-1:(size_t)n;write(readerLog,line,size);}
}
uint64_t monotonic(){struct timespec t;return clock_gettime(CLOCK_MONOTONIC,&t)==0?uint64_t(t.tv_sec)*1000000000ULL+t.tv_nsec:0;}
void finishReader(){readerPending=false;if(readerLog>=0){close(readerLog);readerLog=-1;}}
void callbackFailed() throw() {
    polling = false; failed = true;finishReader();
    // Do not call the BMW framework again from an exception handler.
    fputs("NBT-PM: HMI callback exception; actions disabled\n", stderr);
}
void noop(void*) {}
void property(unsigned component,unsigned id,bool value){bmw::Parcel p(value);app->setProperty(component,id,p);}
void listMessage(text::Id label,const std::string& detail=std::string()){
    if(!app)return;
    if(label!=text::None)app->updateModel(11,bmw::TextID(label));
    property(12,3,label!=text::None);
    app->updateModel(14,detail.c_str());
    property(13,3,!detail.empty());
}
unsigned selected=0,rowSlots[npm::uicatalog::MaxRows];
bool catalogReady=false,listVisible=false,detailVisible=false;
bool refreshRequested=false;
const char* const dirtyCatalog="/dev/shmem/nbtpm-catalog-dirty";
pid_t controlChild=0;bool controlPending=false,controlEnable=false,controlAutostart=false;unsigned controlIndex=0;uint64_t controlDeadline=0;
text::Id lastControlText=text::None;
std::string lastControlCode;
void detailMessage(text::Id label,const std::string& code=std::string()){
    if(label!=text::None)app->updateModel(45,bmw::TextID(label));
    property(74,3,label!=text::None);
    if(!code.empty())app->updateModel(46,code.c_str());
    property(75,3,!code.empty());
}
std::string errorCode(const std::string& detail){
    size_t at=detail.find("PM");
    if(at==std::string::npos || at+5>detail.size())return std::string();
    for(size_t i=at+2;i<at+5;++i)if(detail[i]<'0'||detail[i]>'9')return std::string();
    return detail.substr(at,5);
}
text::Id autostartError(const std::string& detail){
    if(detail.find("Plugin manifest is missing")!=std::string::npos)return text::ManifestMissing;
    if(detail.find("Cannot publish plugin manifest")!=std::string::npos)return text::ManifestWriteFailed;
    if(detail.find("Cannot inspect application volume mount flags")!=std::string::npos)return text::VolumeUnknown;
    return text::AutostartFailed;
}
void settingsAvailability(){
    if(selected>=catalog.rows.size())return;
    const npm::uicatalog::Row& row=catalog.rows[selected];bool idle=!controlPending && controlChild<=0;
    const bool loadable=row.source==0 && row.enabled==1;
    property(72,3,loadable);property(76,3,loadable);property(73,3,row.autostart!=2);
    property(72,1,idle && loadable);property(76,1,idle && loadable);property(73,1,idle && row.autostart!=2);
    property(77,3,row.kind==0);property(77,1,idle && row.kind==0);
}
void controlMessage(text::Id label,const std::string& code=std::string()){
    lastControlText=label;lastControlCode=code;
    if(selected==controlIndex)detailMessage(label,code);
}
bool lastRunVersion(const npm::uicatalog::Row& row){return row.version.compare(0,9,"last-run.")==0;}
std::string rowLabel(const npm::uicatalog::Row& row){
    std::string name=npm::uicatalog::name(row);
    if(row.version!="unknown" && !lastRunVersion(row) && name.size()+row.version.size()+3<=30)
        name+=" - "+row.version;
    return name;
}
void renderList(){
    for(unsigned i=0;i<npm::uicatalog::MaxRows;++i){
        unsigned at=i;bool visible=at<catalog.rows.size();
        if(visible){const npm::uicatalog::Row& row=catalog.rows[at];std::string name=rowLabel(row);
            app->updateModel(200+i,name.c_str());app->updateModel(240+i,bmw::ImageID(npm::uicatalog::icon(row)));}
        property(280+i,3,visible);property(280+i,1,visible);
    }
    if(catalog.rows.empty()){
        listMessage(catalog.omitted?text::ListUnavailable:text::NoPlugins);
        return;
    }
    std::ostringstream omitted;
    if(catalog.omitted)omitted<<"+"<<catalog.omitted;
    listMessage(catalog.omitted?text::PluginsOmitted:text::None,omitted.str());
}
void renderDetail(unsigned index);
void render(const npm::uicatalog::Catalog& value){
    npm::need(value.rows.size()<=npm::uicatalog::MaxRows,"PM028","Too many UI rows");
    for(size_t i=0;i<value.rows.size();++i)npm::need(npm::uicatalog::visible(value.rows[i]),"PM028","Protected plugin cannot have a settings page");
    const bool hadDetail=catalogReady && selected<catalog.rows.size();
    npm::uicatalog::Row previous;
    if(hadDetail)previous=catalog.rows[selected];
    catalog=value;catalogReady=true;renderList();
    if(!hadDetail)return;
    lastControlText=text::None;
    for(unsigned i=0;i<catalog.rows.size();++i){
        if(catalog.rows[i].id==previous.id && catalog.rows[i].source==previous.source){
            renderDetail(i);return;
        }
    }
    selected=npm::uicatalog::MaxRows;
    property(72,3,false);property(73,3,false);property(77,3,false);
    property(70,3,false);property(71,3,false);property(78,3,false);property(79,3,false);
    detailMessage(text::SettingsUnknown);
}
void renderDetail(unsigned index){
    property(71,3,true);property(78,3,true);
    selected=index;const npm::uicatalog::Row& row=catalog.rows[index];app->updateModel(40,npm::uicatalog::name(row));
    const bool known=row.version!="unknown",lastRun=lastRunVersion(row);
    app->updateModel(47,bmw::TextID(lastRun?text::LastRun:known?text::Version:text::VersionUnknown));
    if(known)app->updateModel(41,(lastRun?row.version.substr(9):row.version).c_str());
    property(70,3,known);
    app->updateModel(42,bmw::TextID(row.kind==4?text::Adopted:(row.kind==3 || row.kind==npm::uicatalog::NativePackage)?text::Managed:text::Unmanaged));
    property(79,3,row.source==2);
    app->updateModel(5,bmw::TextID(text::LoadNow));app->updateModel(44,row.autostart==1);
    settingsAvailability();
    if(selected==controlIndex && lastControlText!=text::None)detailMessage(lastControlText,lastControlCode);
    else detailMessage(row.kind==0?text::AdoptHint:row.enabled==2||row.autostart==2?text::SettingsUnknown:text::None);
}
bool openRow(void* slot,const bmw::Parcel&) try {
    if(!app || !catalogReady || failed || !slot)return false;
    unsigned index=*static_cast<unsigned*>(slot);if(index>=catalog.rows.size())return false;
    renderDetail(index);
    app->triggerEvent(50);return true;
}catch(...){callbackFailed();return false;}
bool refresh() {
    if(child>0 || readerPending || controlPending || controlChild>0 || failed)return false;
    refreshRequested=false;
    unlink(dirtyCatalog);
    std::string log = settings.file("manager.log");
    npm::path(log);
    int flags=O_WRONLY|O_CREAT|O_APPEND|O_NONBLOCK;
#ifdef O_NOFOLLOW
    flags|=O_NOFOLLOW;
#endif
    int fd = open(log.c_str(),flags,0600);
    if (fd < 0) { listMessage(text::ListUnavailable,"PM010"); return false; }
    struct stat metadata;
    if(fstat(fd,&metadata)!=0 || !S_ISREG(metadata.st_mode) || metadata.st_uid!=geteuid() ||
       metadata.st_nlink!=1 || (metadata.st_mode&07777)!=0600 || metadata.st_size>1024*1024){close(fd);listMessage(text::ListUnavailable,"PM010");return false;}
    readerLog=fd;
    uint64_t now=monotonic();if(!now || ++requestSerial==0){readerTrace("NBTPM-READER-2 clock/request unavailable\n");finishReader();return false;}
    char token[33],pid[24];snprintf(pid,sizeof(pid),"%d",(int)getpid());
    snprintf(token,sizeof(token),"%08x%08x%08x%08x",(unsigned)getpid(),(unsigned)(now>>32),(unsigned)now,requestSerial);request=token;
    readerTrace("NBTPM-READER-2 start parent=%s request=%s\n",pid,token);
    try{
        const std::string executable="/fs/sda0/opt/nbtpm/nbtpm";npm::path(executable);struct stat s=npm::regular(executable,2*1024*1024);
        readerTrace("helper mode=%lo uid=%lu links=%lu size=%lu\n",(unsigned long)s.st_mode,(unsigned long)s.st_uid,(unsigned long)s.st_nlink,(unsigned long)s.st_size);
        npm::need(s.st_uid==geteuid() && s.st_nlink==1 && !(s.st_mode&07022) && (s.st_mode&0100),"PM010","Unsafe or nonexecutable inventory helper");
    }catch(const std::exception& e){readerTrace("helper refused: %.400s\n",e.what());finishReader();listMessage(text::ListUnavailable,"PM010");return false;}
    int rc=npmreader::launch(fd,pid,token,child);
    readerTrace("spawn rc=%d (%s) child=%d loader=/boot/lib:/lib:/usr/lib:/fs/sda0/opt/sys/lib\n",rc,rc?strerror(rc):"ok",(int)child);
    if(rc!=0){readerTrace("PM010: plugin reader spawn failed (%d)\n",rc);finishReader();listMessage(text::ListUnavailable,"PM010");return false;}
    readerDeadline=now+20000000000ULL;readerPending=true;
    return true;
}
void poll(void*) try {
    if (!app || !polling) return;
    int outcome=0;bool exited=false;
    if (child > 0) {
        int status = 0; pid_t result = waitpid(child, &status, WNOHANG);
        if (result > 0) {
            child = 0;exited=true;outcome=WIFEXITED(status)?WEXITSTATUS(status):-1;
            readerTrace("reader exited outcome=%d\n",outcome);
        } else if(result<0 && errno!=EINTR){
            readerTrace("reader wait errno=%d; awaiting request-bound snapshot\n",errno);
            if(errno==ECHILD)child=0;else {exited=true;outcome=-1;child=0;}
        }
    }
    if(readerPending){
        bool received=false;
        try{
            const std::string file=settings.file("ui-catalog");npm::path(file);struct stat s=npm::regular(file,npm::uicatalog::MaxFrame);
            npm::need(s.st_uid==geteuid() && (s.st_mode&07777)==0600 && s.st_nlink==1,"PM028","Unsafe UI snapshot");
            npm::uicatalog::Catalog value=npm::uicatalog::decode(npm::read(file,npm::uicatalog::MaxFrame),(unsigned)getpid(),request);
            render(value);received=true;readerTrace("reader snapshot accepted rows=%u omitted=%u\n",unsigned(value.rows.size()),value.omitted);
        }catch(const std::exception& e){if(exited)readerTrace("reader snapshot refused: %.400s\n",e.what());}
        if(received)finishReader();
        else if(exited){readerTrace("reader exited without a snapshot (%d)\n",outcome);failed=true;finishReader();listMessage(text::ListUnavailable);}
        else {uint64_t now=monotonic();if(!now || now>=readerDeadline){
            readerTrace("reader timed out; no kill, restart or automatic retry\n");failed=true;finishReader();listMessage(text::ListTimeout);
        }}
    }
    if(controlChild>0){
        int status=0;pid_t result=waitpid(controlChild,&status,WNOHANG);
        if(result>0 || (result<0 && errno==ECHILD)){
            controlChild=0;controlPending=false;
            bool accepted=false;std::string detail;
            try{
                std::string raw=npm::read(settings.file("plugin-control"),16384);
                if(controlAutostart && controlIndex<catalog.rows.size()){
                    std::string expected="\nNBTPM-PLUGIN-AUTOSTART-1 "+
                        npm::uicatalog::autostartArgument(catalog.rows[controlIndex],controlEnable)+"\n";
                    accepted=("\n"+raw).find(expected)!=std::string::npos;
                    size_t at=raw.rfind("\nPM");
                    if(at!=std::string::npos)++at;
                    else if(raw.compare(0,2,"PM")==0)at=0;
                    if(at!=std::string::npos)detail=raw.substr(at,std::min(size_t(100),raw.find('\n',at)-at));
                }else{
                    accepted=raw.find("\nstatus=complete\n")!=std::string::npos;
                    size_t at=raw.find("status=");if(at!=std::string::npos){size_t end=raw.find('\n',at);detail=raw.substr(at,end==std::string::npos?std::string::npos:end-at);}
                }
            }catch(...){}
            if(accepted && controlIndex<catalog.rows.size()){
                npm::uicatalog::Row& row=catalog.rows[controlIndex];
                if(controlAutostart){
                    row.autostart=controlEnable?1:0;
                    if(selected==controlIndex)app->updateModel(44,controlEnable);
                    controlMessage(text::AutostartSaved);
                }else{
                    controlMessage(controlEnable?text::LoadAccepted:text::UnloadAccepted);
                }
            }else controlMessage(controlAutostart?autostartError(detail):text::RequestFailed,errorCode(detail));
            settingsAvailability();
        }
    }
    if(controlPending){uint64_t now=monotonic();if(!now || now>=controlDeadline){controlPending=false;controlMessage(text::RequestTimeout);}}
    if(!readerPending && !child && !controlPending && !controlChild){
        if(failed || (!listVisible && !detailVisible)){polling=false;return;}
        if(refreshRequested || access(dirtyCatalog,F_OK)==0)refresh();
    }
    app->post(reinterpret_cast<bmw::Runnable*>(&runner), 750);
} catch (...) { callbackFailed(); }
bool adopt(void*,const bmw::Parcel& parcel) try {
    if(!app || !catalogReady || failed || controlPending || controlChild>0 || selected>=catalog.rows.size() || catalog.rows[selected].kind!=0)return false;
    try{npm::uicatalog::adoptExisting(settings,catalog.rows[selected]);}
    catch(const std::exception& e){controlIndex=selected;controlMessage(text::AdoptFailed,errorCode(e.what()));return false;}
    if(controlIndex==selected)lastControlText=text::None;
    return openRow(&rowSlots[selected],parcel);
}catch(...){callbackFailed();return false;}
bool applyToggle(bool enabledControl,const bmw::Parcel&,bool start=false) try {
    if(!app || !catalogReady || failed || controlPending || controlChild>0 || selected>=catalog.rows.size())return false;
    npm::uicatalog::Row& row=catalog.rows[selected];
    try{
        npm::Layout layout(settings.prefix());
        if(readerPending || child>0 || (enabledControl?row.enabled:row.autostart)>1)return false;
        if(enabledControl)npm::uicatalog::requireLoadTarget(layout,row);
        const bool turnOn=enabledControl?start:row.autostart==0;
        std::string output=settings.file("plugin-control");
        if(npm::exists(output))npm::need(unlink(output.c_str())==0,"PM028","Cannot clear the previous plugin request");
        int fd=open(output.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NONBLOCK,0600);
        npm::need(fd>=0,"PM028","Cannot record the plugin request");
        char parent[24];snprintf(parent,sizeof(parent),"%d",(int)getpid());
        int rc;
        if(enabledControl)rc=npmreader::launchPlugin(fd,parent,row.id.c_str(),!turnOn,controlChild);
        else rc=npmreader::launchPluginAction(fd,"plugin-autostart",parent,
                 npm::uicatalog::autostartArgument(row,turnOn).c_str(),controlChild);
        close(fd);
        npm::need(rc==0 && controlChild>0,"PM028",std::string("Cannot start plugin action: ")+strerror(rc));
        controlEnable=turnOn;controlAutostart=!enabledControl;controlIndex=selected;
        controlPending=true;controlDeadline=monotonic()+25000000000ULL;
        settingsAvailability();
        controlMessage(controlAutostart?text::AutostartPending:controlEnable?text::LoadPending:text::UnloadPending);
        if(!polling){polling=true;app->post(reinterpret_cast<bmw::Runnable*>(&runner),750);}return true;
    }catch(const std::exception& e){controlIndex=selected;controlMessage(enabledControl?text::RequestFailed:autostartError(e.what()),errorCode(e.what()));return false;}
}catch(...){callbackFailed();return false;}
bool toggleEnabled(void*,const bmw::Parcel& parcel){return applyToggle(true,parcel,true);}
bool stopPlugin(void*,const bmw::Parcel& parcel){return applyToggle(true,parcel,false);}
bool toggleAutostart(void*,const bmw::Parcel& parcel){return applyToggle(false,parcel);}
__attribute__((unused)) bool unavailable(void*,const bmw::Parcel&) try {return false;}catch(...){return false;}
bool focused(void* state,const bmw::Parcel& p) try {
    bool on=false;p.readBool(on);
    bool visible=listVisible || detailVisible;
    *static_cast<bool*>(state)=on;
    if(on && !visible && app && !failed && !readerPending){
        refreshRequested=true;
        if(!polling){polling=true;app->post(reinterpret_cast<bmw::Runnable*>(&runner),100);}
    }
    return true;
}
catch(...){callbackFailed();return false;}
bool init(bmw::PluginApp* self) try {
    polling=false;listVisible=false;detailVisible=false;catalogReady=false;selected=npm::uicatalog::MaxRows;
    if (failed || !self->onInit()) { failed = true; return false; }
    void** base = reinterpret_cast<void**>(dlsym(RTLD_DEFAULT, "_ZTVN3bmw8RunnableE"));
    if (!base) { failed = true; listMessage(text::HmiUnavailable,"PM002"); return false; }
    bmw::ActionDelegate enableAction;enableAction.object=self;enableAction.stub=&toggleEnabled;self->addHandler(130,enableAction);
    enableAction.stub=&stopPlugin;self->addHandler(133,enableAction);
    bmw::ActionDelegate autostartAction;autostartAction.object=self;autostartAction.stub=&toggleAutostart;self->addHandler(131,autostartAction);
    bmw::ActionDelegate adoptAction;adoptAction.object=self;adoptAction.stub=&adopt;self->addHandler(132,adoptAction);
    for(unsigned i=0;i<npm::uicatalog::MaxRows;++i){rowSlots[i]=i;bmw::ActionDelegate row;row.object=&rowSlots[i];row.stub=&openRow;self->addHandler(320+i,row);}
    bmw::ActionDelegate focus;focus.object=&listVisible;focus.stub=&focused;self->addHandler(10,1,focus);
    focus.object=&detailVisible;self->addHandler(14,1,focus);
    memcpy(runnerVtable, base, sizeof(runnerVtable)); runnerVtable[2] = (void*)&noop;
    runnerVtable[3] = (void*)&noop; runnerVtable[4] = (void*)&poll; runner.vptr = runnerVtable + 2;
    polling = true;
    listMessage(text::None);
    if (!refresh()) { polling = false; failed = true; return false; }
    self->post(reinterpret_cast<bmw::Runnable*>(&runner), 750);return true;
} catch (...) { callbackFailed(); return false; }
void finalize(bmw::PluginApp* self) try { polling = false;finishReader(); app = NULL; self->onFinalize(); }
catch (...) { callbackFailed(); }
void error(bmw::PluginApp*, unsigned, const bmw::BasicString<char>&) try {
    polling = false; failed = true; listMessage(text::HmiUnavailable,"PM002");
} catch (...) { callbackFailed(); }
bmw::PluginApp* create(bmw::IDispatcher& d, const char* name, const bmw::Bundle& p, const bmw::Bundle& c) {
    void* memory = NULL;
    try {
    if (app || failed) return NULL;
    // Must precede the BMW constructor and every vtable read/write.
    if (!npmguard::allowed()) return NULL;
    const char* required[] = { "_ZTVN3bmw8RunnableE", "_ZN3bmw9PluginApp11updateModelEjPKc",
        "_ZN3bmw9PluginApp6onInitEv", "_ZN3bmw9PluginApp12triggerEventEj", "_ZN3bmw9PluginApp10onFinalizeEv",
        "_ZN3bmw9PluginApp11updateModelEjb", "_ZN3bmw9PluginApp11updateModelEjRKNS_7ImageIDE",
        "_ZN3bmw9PluginApp11updateModelEjRKNS_6TextIDE", "_ZN3bmw6TextIDC1Ej",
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
