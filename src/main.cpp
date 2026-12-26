// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "engine.hpp"
#include "writable.hpp"
#include "volume.hpp"
#include "operation_lock.hpp"
#include "ui_catalog.hpp"
#ifdef __QNX__
#include "qnx_process.hpp"
#include "vehicle_speed.hpp"
static void annotateRunning(npm::uicatalog::Catalog& catalog,unsigned pid){
    npm::QnxProcess process(pid);
    std::vector<npm::modules::Segment> maps=process.maps();
    std::string names;unsigned unresolved=0;
    for(size_t i=0;i<maps.size();++i){if(!maps[i].elf)continue;std::string path;
        if(!process.name(maps[i].address,path)){++unresolved;continue;}names+="\n"+path;}
    if(unresolved)return;
    for(size_t i=0;i<catalog.rows.size();++i){npm::uicatalog::Row& row=catalog.rows[i];if(row.enabled>1)continue;
        bool loaded=names.find("/"+row.id+"/")!=std::string::npos || names.find("lib"+row.id+".so")!=std::string::npos;
        row.enabled=loaded?1:0;}
}
#endif
#if !defined(NBTPM_HOST) && !defined(NBTPM_LAB)
#error The mutating manager is lab-only. Build nbtpm-inspect for diagnostics.
#endif
#include <map>
#include <spawn.h>
#include <sys/wait.h>
#include <signal.h>
#include <sys/socket.h>
#include <netinet/in.h>
extern char** environ;
using namespace npm;
static Layout layout;
#if defined(NBTPM_PLUGIN_CONTROL)
extern int discoveryMain(int argc, char** argv);
#endif
static std::string ram() { return layout.root + "/dev/shmem/nbtpm"; }
static std::string statusFile() { return layout.settingsRoot.file("status"); }
static bool processAlive(int pid) { return pid > 0 && (kill(pid, 0) == 0 || errno == EPERM); }
static void stopped(const std::string& id) {
#ifndef NBTPM_HOST
    std::string state = layout.root + "/dev/shmem/nbt-aad-state";
    if (exists(state)) {
        std::istringstream in(read(state, 256)); std::string name; int pid = 0, overlay = 0; in >> name >> pid >> overlay;
        need(!processAlive(pid) || overlay == 0, "PM017", "Exit Android Auto projection to iDrive first");
        if (id == "NbtAad") need(!processAlive(pid), "PM017", "Use Android Auto Force Stop before changing its package");
    }
    if (id == "NbtAad") {
        int fd = socket(AF_INET, SOCK_DGRAM, 0); need(fd >= 0, "PM017", "Cannot check Android Auto process");
        struct sockaddr_in a; memset(&a, 0, sizeof(a)); a.sin_family = AF_INET; a.sin_port = htons(52790); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        bool busy = bind(fd, (struct sockaddr*)&a, sizeof(a)) != 0; close(fd);
        need(!busy, "PM017", "Android Auto control port is still occupied");
    }
#else
    (void)id;
#endif
}
static void remount(bool writable) {
#ifdef __QNX__
    char* args[] = { (char*)"/bin/mount", (char*)"-o", (char*)"remount", writable ? (char*)"rw" : (char*)"ro", (char*)"/fs/sda0", NULL };
    pid_t pid; need(posix_spawn(&pid, args[0], NULL, NULL, args, environ) == 0, "PM010", "Cannot start mount");
    int status; pid_t result;
    do { result = waitpid(pid, &status, 0); } while (result < 0 && errno == EINTR);
    need(result == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0, "PM010", "Cannot remount application volume");
#else
    (void)writable;
#endif
}
static void rebootGate() { need(!exists(ram() + ".reboot"), "PM013", "Restart HMI before another mutation"); }
static std::string recoveryTicket() {
    policy(layout);
    std::string tx = reference(layout.state + "/pending"); Snapshot s = snapshot(layout, tx);
    return shaBytes(tx + "\n" + read(layout.state + "/transactions/" + tx + "/snapshot") + read(layout.configPath()));
}
static std::string mountMarker() { return layout.settingsRoot.file("volume-uncertain"); }
struct ApplicationMount {
    void operator()(bool rw) const {
        remount(rw); confirmApplicationVolume(layout.root + "/fs/sda0", !rw);
    }
    void confirmReadOnly() const {
        confirmApplicationVolume(layout.root + "/fs/sda0", true);
        need(unlink(mountMarker().c_str()) == 0, "PM010", "Cannot clear mount uncertainty marker"); sync();
    }
};
struct Mutation {
    std::string action, arg, ticket;
    Mutation(const std::string& a, const std::string& b, const std::string& c) : action(a), arg(b), ticket(c) {}
    void operator()() const {
        if (action == "recover") restore(layout, reference(layout.state + "/pending"));
        else apply(layout, action, arg, ticket);
    }
};
static void perform(const std::string& action, const std::string& arg, const std::string& ticket) {
    need(!exists(mountMarker()), "PM010", "Application volume state uncertain; verify read-only state independently before clearing volume-uncertain");
    std::string id;
    if (action == "recover") {
        need(ticket == recoveryTicket(), "PM009", "Recovery plan changed");
        id = snapshot(layout, reference(layout.state + "/pending")).id;
    } else { rebootGate(); Plan p = plan(layout, action, arg); need(p.token == ticket, "PM009", "Plan changed"); id = p.id; }
    stopped(id);
    // The reboot gate is persisted BEFORE touching the application volume. It also survives
    // a helper crash immediately after commit, when the pending journal may already be gone.
    std::string session = exists(ram() + ".session") ? read(ram() + ".session", 64) : "0\n";
    atomicText(ram() + ".reboot", session);
    writeNew(mountMarker(), "Read-only state must be confirmed before further mutations\n"); sync();
    withWritable(ApplicationMount(), Mutation(action, arg, ticket));
}
struct Candidate { std::string id, folder; };
static std::vector<Candidate> catalog() {
    std::map<std::string, std::string> all;
    std::vector<std::string> registered = entries(layout.state + "/registry");
    std::vector<std::string> history = entries(layout.state + "/history");
    registered.insert(registered.end(), history.begin(), history.end());
    for (unsigned i = 0; i < registered.size(); ++i) { validId(registered[i]); all[registered[i]] = ""; }
    if (exists(layout.plugins + "/NbtAad/NbtAad.manifest")) all["NbtAad"] = "";
    std::vector<std::string> mounts = entries(layout.root + "/mnt");
    for (unsigned i = 0; i < mounts.size(); ++i) if (mounts[i].substr(0,5) == "umass") {
        std::string base = layout.root + "/mnt/" + mounts[i] + "/nbt-packages";
        std::vector<std::string> packages = entries(base);
        for (unsigned j = 0; j < packages.size(); ++j) {
            std::string folder = base + "/" + packages[j]; Package p = loadPackage(folder);
            need(all[p.id].empty(), "PM016", "Duplicate USB package: " + p.id); all[p.id] = folder;
        }
    }
    std::vector<Candidate> out;
    for (std::map<std::string,std::string>::const_iterator it = all.begin(); it != all.end(); ++it) {
        Candidate c; c.id = it->first; c.folder = it->second; out.push_back(c);
    }
    return out;
}
static void status(const std::string& selection, const std::string& detail, const std::string& result) {
    mkdirs(parent(statusFile())); atomicText(statusFile(), selection + "\n" + detail + "\n" + result + "\n");
}
static void cancelTicket() { if (exists(ram() + ".ticket")) need(unlink((ram() + ".ticket").c_str()) == 0, "PM010", "Cannot cancel confirmation"); }
static void ui(const std::string& action, const std::string& parameter,const std::string& request) {
    if(action=="browse"){
        need(!parameter.empty() && parameter.size()<=10 && parameter.find_first_not_of("0123456789")==std::string::npos,
             "PM028","Invalid inventory session");
        int current=atoi(parameter.c_str());need(current>0 && current==getppid(),"PM028","Inventory must be requested by the calling HMI process");
        need(uicatalog::requestId(request),"PM028","Invalid inventory request");
        uicatalog::Catalog listed=uicatalog::collect(layout);
#ifdef __QNX__
        try{annotateRunning(listed,(unsigned)current);}catch(...){}
#endif
        atomicText(layout.settingsRoot.file("ui-catalog"),uicatalog::encode(listed,(unsigned)current,request));return;
    }
    if(action=="plugin-autostart"){
        need(!parameter.empty() && parameter.size()<=10 && parameter.find_first_not_of("0123456789")==std::string::npos,
             "PM028","Invalid HMI session");
        int current=atoi(parameter.c_str());
        need(current>0 && current==getppid(),"PM028","Autostart must be requested by the calling HMI process");
        std::string result=uicatalog::changeAutostart(layout,request);
        printf("%s",result.c_str());return;
    }
    if(action=="plugin-load" || action=="plugin-unload"){
        need(!parameter.empty() && parameter.size()<=10 && parameter.find_first_not_of("0123456789")==std::string::npos,"PM028","Invalid HMI session");
        int current=atoi(parameter.c_str());need(current>0 && current==getppid(),"PM028","PluginLoad must be requested by the calling HMI process");
        uicatalog::Row row;row.id=request;row.source=0;row.enabled=0;row.kind=0;
        uicatalog::requireLoadTarget(layout,row);
#if defined(NBTPM_PLUGIN_CONTROL)
        char* args[]={(char*)"nbtpm",(char*)(action=="plugin-unload"?"plugin-unload":"plugin-load"),(char*)request.c_str(),0};
        discoveryMain(3,args);throw Error("PM028","PluginLoad did not finish");
#else
        throw Error("PM028","PluginLoad helper is not linked into this build");
#endif
    }
    if (action == "init") {
        need(!parameter.empty() && parameter.size() <= 10 && parameter.find_first_not_of("0123456789") == std::string::npos,
             "PM003", "Invalid HMI session");
        int current = atoi(parameter.c_str()); need(current > 0 && current == getppid(), "PM003", "Session must be calling HMI process");
        if (exists(ram() + ".reboot")) {
            int previous = atoi(read(ram() + ".reboot", 64).c_str());
            if (previous > 0 && previous != current && !processAlive(previous)) unlink((ram() + ".reboot").c_str());
        }
        atomicText(ram() + ".session", parameter + "\n"); cancelTicket();
        status("NBT Plugin Manager", "USB packages / managed plugins", exists(layout.state + "/pending") ? "PM011: Recovery required" : "Scan to select a package"); return;
    }
    if (action == "confirm") {
        std::istringstream in(read(ram() + ".ticket", 2048)); std::string op, arg, ticket, extra; long created;
        long now = (long)time(NULL);
        need(bool(in >> created >> op >> arg >> ticket) && !(in >> extra) && now >= created && now - created <= 30,
             "PM009", "Confirmation expired; prepare the action again");
        cancelTicket(); perform(op, arg, ticket);
        status("Operation completed", "Settings and backups retained", "PM013: Restart iDrive now"); return;
    }
    cancelTicket();
    if (action == "recover") {
        std::string ticket = recoveryTicket(); std::ostringstream out; out << time(NULL) << " recover - " << ticket << "\n";
        atomicText(ram() + ".ticket", out.str()); status("Recover interrupted operation", "Restores validated backup files", "Confirm within 30s, vehicle parked"); return;
    }
    std::vector<Candidate> items = catalog(); need(!items.empty(), "PM016", "No managed plugins or USB packages");
    std::string selected = exists(ram() + ".selection") ? read(ram() + ".selection", 128) : "";
    unsigned index = 0; for (unsigned i = 0; i < items.size(); ++i) if (items[i].id + "\n" == selected) index = i;
    if (action == "next") index = (index + 1) % items.size();
    Candidate c = items[index]; atomicText(ram() + ".selection", c.id + "\n");
    std::string detail = "Unmanaged / absent";
    if (exists(layout.registry(c.id))) { Record r = record(layout, c.id); detail = r.package.version + (r.enabled ? " enabled" : " disabled"); }
    if (!c.folder.empty()) detail += " | USB " + loadPackage(c.folder).version;
    if (action == "scan" || action == "next") { status(c.id, detail, "Select an action; no changes yet"); return; }
    rebootGate();
    std::string arg = action == "install" ? c.folder : c.id;
    need(!arg.empty(), "PM016", "No USB update for selected plugin");
    Plan p = plan(layout, action, arg); std::ostringstream out; out << time(NULL) << " " << action << " " << arg << " " << p.token << "\n";
    atomicText(ram() + ".ticket", out.str()); status(c.id, p.summary, "Confirm within 30s, vehicle parked");
}
int main(int argc, char** argv) {
#ifdef __QNX__
    if(argc==2 && !strcmp(argv[1],"vehicle-speed"))vehicle_speed::run();
#endif
    bool uiMode = false;
    try {
#ifdef NBTPM_HOST
        need(argc >= 4 && std::string(argv[1]) == "--root", "PM003", "Host build requires --root SANDBOX");
        std::string root = argv[2]; path(root, true); need(root != "/" && root.size() > 5, "PM003", "Unsafe sandbox root");
        layout = Layout(root); argv += 2; argc -= 2;
#endif
        need(argc >= 2, "PM005", "Commands: fingerprint, inventory, plan ACTION ARG, apply ACTION ARG TOKEN, recover TOKEN, ui ACTION");
        std::string command = argv[1];
        if(command == "capabilities"){puts("NBTPM-MANAGER-2 settings-operation-lock");return 0;}
        if (command == "fingerprint") { printf("%s\n", deviceFingerprint(layout).c_str()); return 0; }
        if (command == "inventory") {
            std::vector<std::string> plugins = entries(layout.plugins);
            for (unsigned i = 0; i < plugins.size(); ++i) {
                bool managed = token(plugins[i]) && exists(layout.state + "/registry/" + plugins[i]);
                printf("%s\t%s\n", plugins[i].c_str(), managed ? "managed" : "unmanaged: read-only");
            }
            return 0;
        }
        OperationLock operation(layout.settingsRoot);
#if defined(NBTPM_PLUGIN_CONTROL) || defined(NBTPM_HOST)
        if(command=="phone-plugin"){
            need(argc==7 && uicatalog::requestId(argv[6]),"PM028","Invalid plugin request");
            std::string action=argv[2],id=argv[3],source=argv[4],version=argv[5];
            uicatalog::Catalog rows=uicatalog::collect(layout);
            for(size_t i=0;i<rows.rows.size();++i){
                uicatalog::Row row=rows.rows[i];
                if(row.id!=id || source!=(row.source==0?"0":"2"))continue;
                need(uicatalog::visible(row) && row.version==version,"PM028","Plugin changed. Refresh the list.");
                need(!exists(layout.state+"/pending") && !exists(mountMarker()),"PM010","Unfinished HU operation");
                if(action=="auto-on" || action=="auto-off"){
                    need(row.kind!=3,"PM028","The package owns this manifest");
                    uicatalog::setAutostart(layout,row,action=="auto-on");
                }else if(action=="start" || action=="stop"){
                    uicatalog::requireLoadTarget(layout,row);
                    char* args[]={(char*)"nbtpm",(char*)(action=="stop"?"plugin-unload":"plugin-load"),argv[3],0};
#ifdef NBTPM_PLUGIN_CONTROL
                    discoveryMain(3,args);
#else
                    (void)args;
#endif
                    throw Error("PM028","No HMI confirmation");
                }else if(row.kind!=3){
                    need(action=="enable" || action=="disable" || action=="remove","PM028","Unknown plugin action");
                    need(row.enabled<2 && !exists(layout.state+"/registry/"+id),"PM028","Unresolved plugin state");
                    const std::string live=uicatalog::liveManifest(layout,row.source,id);
                    const std::string parked=uicatalog::parkedManifest(layout,row.source,id);
                    const std::string from=row.enabled?live:parked,to=row.enabled?parked:live;
                    need(!exists(to),"PM028","Conflicting manifests");
                    path(from);regular(from,16384);
                    stopped(id);
                    uicatalog::AppWrite volume(layout,row.source==0);
                    if(action=="remove"){
                        const std::string folder=parent(live);
                        const std::string archive=parent(parent(folder))+"/nbtpm-removed-"+argv[6];
                        path(folder);path(archive);
                        need(!exists(archive) && fileRename(folder,archive)==0,"PM028","Cannot move plugin to backup");
                    }else{
                        need((action=="enable")==!row.enabled,"PM028","Plugin state changed");
                        path(to);
                        need(fileRename(from,to)==0,"PM028","Cannot change plugin state");
                    }
                    sync();volume.release();puts("restart=0");
                }else{
                    need(row.source==0 && (action=="enable" || action=="disable" || action=="remove"),"PM001","Unsupported package action");
                    rebootGate();
                    Plan update=plan(layout,action,id);
                    perform(action,id,update.token);
                }
                puts("status=complete");return 0;
            }
            throw Error("PM028","Plugin not found. Refresh the list.");
        }
#endif
        if (command == "plan") {
            need(argc == 4, "PM005", "plan ACTION ARG"); rebootGate(); Plan p = plan(layout, argv[2], argv[3]);
            printf("%s\nConfirm token: %s\n", p.summary.c_str(), p.token.c_str()); return 0;
        }
        if (command == "apply") { need(argc == 5, "PM005", "apply ACTION ARG TOKEN (vehicle must be parked)"); perform(argv[2], argv[3], argv[4]); printf("Completed. Restart HMI.\n"); return 0; }
        if (command == "recover") {
            if (argc == 2) { printf("Recovery token: %s\n", recoveryTicket().c_str()); return 0; }
            need(argc == 3, "PM005", "recover [TOKEN]"); perform("recover", "-", argv[2]); return 0;
        }
        if (command == "ui") { need(argc>=3 && argc<=5,"PM005","ui ACTION [PID] [REQUEST]");uiMode=std::string(argv[2])!="plugin-autostart";
            need(std::string(argv[2])!="browse" || argc==5,"PM028","Browse requires a parent and request");
            ui(argv[2],argc>=4?argv[3]:"",argc==5?argv[4]:"");return 0; }
        throw Error("PM005", "Unknown command");
    } catch (const std::exception& e) {
        fprintf(stderr, "%s\n", e.what());
        if (uiMode) try { status("Action not completed", "See LIMITATIONS.md for the PM code", e.what()); } catch (...) {}
        return 1;
    }
}
