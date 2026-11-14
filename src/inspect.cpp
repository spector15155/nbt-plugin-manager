// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Read-only executable: no engine, HMI ABI, sockets, remount, process control or writes.
#include "settings.hpp"
#include <sys/statvfs.h>
int main(int argc, char** argv) {
    try {
        std::string root;
#ifdef NBTPM_HOST
        npm::need(argc >= 4 && std::string(argv[1]) == "--root", "PM003", "Host inspector requires --root SANDBOX");
        root = argv[2]; npm::path(root, true); argv += 2; argc -= 2;
#endif
        npm::need(argc == 2, "PM021", "Usage: nbtpm-inspect fingerprint | inventory | status | readonly | capabilities");
        std::string command(argv[1]);
        if (command == "capabilities") {
            puts("NBTPM-INSPECT-2 fingerprint readonly");
        } else if (command == "readonly") {
            const std::string volume = root + "/fs/sda0";
            npm::path(volume);
            struct statvfs volume_status;
            npm::need(statvfs(volume.c_str(), &volume_status) == 0, "PM021", "Cannot inspect application volume mount flags");
            npm::need((volume_status.f_flag & ST_RDONLY) != 0, "PM021", "Application volume is not read-only");
            puts("APP_VOLUME_READ_ONLY");
        } else if (command == "fingerprint") {
            const char* paths[] = { "/fs/sda0/opt/hmi/ID5/bin/HmiMain3D", "/fs/sda0/opt/hmi/ID5/lib/libAppFramework.A.so", "/fs/sda0/opt/hmi/ID5/lib/libCoreFramework.A.so" };
            std::string hashes;
            for (unsigned i = 0; i < 3; ++i) hashes += npm::sha(root + paths[i], 128UL * 1024 * 1024) + "\n";
            printf("Fingerprint (NOT an approval): %s\n", npm::shaBytes(hashes).c_str());
        } else if (command == "inventory") {
            std::vector<std::string> files = npm::entries(root + "/fs/sda0/opt/hmi/ID5/data/ro/Plugins");
            for (unsigned i = 0; i < files.size(); ++i) {
                // Escape unexpected directory names instead of emitting terminal control characters.
                for (unsigned j = 0; j < files[i].size(); ++j) {
                    unsigned char c = files[i][j];
                    if (c >= 32 && c < 127) putchar(c); else printf("\\x%02x", c);
                }
                printf("\tread-only inventory\n");
            }
        } else if (command == "status") {
            printf("Diagnostic build. No mutations or HMI installation available.\n");
            const char* paths[] = { "/var/opt/nbtpm/hmi-disabled", "/var/opt/nbtpm/hmi-attempt",
                "/fs/sda0/opt/nbtpm/pending", "/var/opt/nbtpm/volume-uncertain" };
            npm::SettingsRoot settings(root);
            for (unsigned i = 0; i < sizeof(paths)/sizeof(paths[0]); ++i) {
                std::string logical(paths[i]);
                std::string actual = i == 2 ? root + logical : settings.file(logical.substr(logical.rfind('/') + 1));
                npm::path(actual);
                printf("%s: %s\n", paths[i], npm::exists(actual) ? "present" : "absent");
            }
        } else throw npm::Error("PM021", "Diagnostic build refuses this command");
        return 0;
    } catch (const std::exception& e) { fprintf(stderr, "%s\n", e.what()); return 1; }
}
