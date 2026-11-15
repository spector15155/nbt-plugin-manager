// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Read-only recovery diagnostics. No engine, BMW ABI, spawn, mount or state-writing commands.
#include "settings.hpp"
#include "volume.hpp"
#include <sys/utsname.h>
using namespace npm;
static const char* mode(const std::string& volume) {
    path(volume, true); unsigned long flags;
    return VolumeFlags()(volume, flags) ? ((flags & ST_RDONLY) ? "ro" : "rw") : "unavailable";
}
static const char* marker(const std::string& p) {
    path(p); struct stat s;
    if (lstat(p.c_str(), &s) != 0) { need(errno == ENOENT, "PM025", "Cannot inspect recovery marker"); return "absent"; }
    return S_ISREG(s.st_mode) && s.st_uid == geteuid() && !(s.st_mode & 0077) && s.st_nlink == 1 &&
        s.st_size > 0 && s.st_size <= 16384 ? "present" : "unsafe";
}
int main(int argc,char** argv) {
    try {
        std::string root;
#ifdef NBTPM_HOST
        need(argc == 4 && std::string(argv[1]) == "--root", "PM025", "Host probe requires --root SANDBOX probe");
        root = argv[2]; path(root, true); need(root != "/" && root.size() > 5, "PM025", "Unsafe sandbox root");
        argv += 2; argc -= 2;
#else
        need(geteuid() == 0, "PM025", "Root required for recovery diagnostics");
#endif
        need(argc == 2 && std::string(argv[1]) == "probe", "PM025", "This diagnostic executable accepts only probe");
        struct utsname os; need(uname(&os) == 0, "PM025", "Cannot identify runtime");
#ifndef NBTPM_HOST
        need(std::string(os.sysname) == "QNX" && (std::string(os.nodename) == "hu-omap" || std::string(os.nodename).find("hu-omap.") == 0), "PM025", "Expected QNX hu-omap");
#endif
        SettingsRoot settings(root);
        std::string base = settings.base();
        const char* names[] = { "device.conf", "boot-trial", "boot-attempt", "hmi-arm", "hmi-attempt", "hmi-disabled", "volume-uncertain" };
        std::string states[7];
        for (unsigned i = 0; i < 7; ++i) states[i] = marker(settings.file(names[i]));
        std::string pending = marker(root + "/fs/sda0/opt/nbtpm/pending");
        std::string appMode = mode(root + "/fs/sda0");
        std::string settingsMode = mode(base);
        // Complete the snapshot before its header: errors must not look like a successful frame.
        settings.base();
        puts("NBTPM-RECOVERY-PROBE-1");
#ifdef NBTPM_HOST
        puts("node=host-fixture");
#else
        printf("node=%s\n",os.nodename);
#endif
        puts("diagnostic_only=1"); puts("persistent_writes=0"); puts("hmi_started=0");
        printf("application_volume=%s\nsettings_volume=%s\n",appMode.c_str(),settingsMode.c_str());
        for (unsigned i = 0; i < 7; ++i) printf("%s=%s\n",names[i],states[i].c_str());
        printf("pending=%s\n",pending.c_str());
        puts("boot_order_verified=0"); puts("recovery_verified=0");
        puts("END-NBTPM-RECOVERY-PROBE"); return 0;
    } catch (const std::exception& e) { fprintf(stderr,"%s\n",e.what()); return 1; }
}
