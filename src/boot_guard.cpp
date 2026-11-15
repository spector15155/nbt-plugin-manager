// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Independent, one-shot LAB gate. No boot hook is installed by this program.
#include "settings.hpp"
#include "writable.hpp"
#include "volume.hpp"
#include "../hmi/approved_profiles.hpp"
#include <spawn.h>
#include <sys/wait.h>
#if !defined(NBTPM_HOST) && !defined(NBTPM_LAB)
#error The boot gate is lab-only.
#endif
extern char** environ;
using namespace npm;
static std::string root;
static SettingsRoot settings;
static std::string base() { return settings.base() + "/"; }
static std::string manifest() { return root + "/fs/sda0/opt/hmi/ID5/data/ro/Plugins/NpmManager/NpmManager.manifest"; }
static std::string saved() { return root + "/fs/sda0/opt/nbtpm/quarantine/NpmManager.manifest"; }
static void privateFile(const std::string& file) {
    path(file); struct stat s = regular(file, 4096);
    need(s.st_uid == geteuid() && !(s.st_mode & 0077) && s.st_nlink == 1,
         "PM011", "Unsafe guard state: " + file);
}
static void checkBase() {
    path(parent(base() + "state"), true); struct stat s;
    need(stat(base().c_str(), &s) == 0 && s.st_uid == geteuid() && !(s.st_mode & 0022),
         "PM011", "Guard state directory must exist and not be writable by other users");
}
static std::string fingerprint() {
    const char* files[] = { "/fs/sda0/opt/hmi/ID5/bin/HmiMain3D",
        "/fs/sda0/opt/hmi/ID5/lib/libAppFramework.A.so", "/fs/sda0/opt/hmi/ID5/lib/libCoreFramework.A.so" };
    std::string data;
    for (unsigned i = 0; i < 3; ++i) data += sha(root + files[i], 128UL * 1024 * 1024) + "\n";
    return shaBytes(data);
}
static void approved() {
#ifndef NBTPM_HOST
    need(geteuid() == 0, "PM011", "Root required");
    need(npmApprovedHmiProfile(fingerprint()), "PM002", "No bench-qualified pre-HMI recovery profile; target writes blocked");
#endif
}
static std::string identity() {
    std::string folder = parent(manifest());
    return fingerprint() + "\n" + sha(manifest()) + "\n" + sha(folder + "/libNpmManager.so") + "\n";
}
static bool usbStop() {
    std::vector<std::string> mounts = entries(root + "/mnt");
    for (unsigned i = 0; i < mounts.size(); ++i) if (mounts[i].substr(0,5) == "umass") {
        std::string flag = root + "/mnt/" + mounts[i] + "/NBT_SAFE_MODE";
        path(flag); if (exists(flag)) return true; // Marker only; never execute USB content.
    }
    return false;
}
static void mountVolume(bool rw) {
#ifdef __QNX__
    char* args[] = { (char*)"/bin/mount", (char*)"-o", (char*)"remount", rw ? (char*)"rw" : (char*)"ro", (char*)"/fs/sda0", NULL };
    pid_t pid; need(posix_spawn(&pid, args[0], NULL, NULL, args, environ) == 0, "PM010", "Cannot start mount");
    int status; pid_t result;
    do { result = waitpid(pid, &status, 0); } while (result < 0 && errno == EINTR);
    need(result == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0, "PM010", "Remount failed");
#else
    (void)rw;
#endif
}
struct Mount {
    void operator()(bool rw) const {
        mountVolume(rw); confirmApplicationVolume(root + "/fs/sda0", !rw);
    }
    void confirmReadOnly() const {
        confirmApplicationVolume(root + "/fs/sda0", true);
        need(unlink((base() + "volume-uncertain").c_str()) == 0, "PM010", "Cannot clear mount marker"); sync();
    }
};
struct Quarantine {
    void operator()() const {
        std::string source = manifest(), destination = saved();
        path(source); path(destination);
        need(!exists(destination), "PM011", "Quarantine already occupied; preserve both versions for inspection");
        struct stat s = regular(source, 65536);
        need(s.st_nlink == 1 && s.st_uid == geteuid() && !(s.st_mode & 0022), "PM011", "Unsafe manager manifest");
        std::string expected = sha(source);
        mkdirs(parent(destination));
        struct stat directory;
        need(stat(parent(destination).c_str(), &directory) == 0 && s.st_dev == directory.st_dev &&
             directory.st_uid == geteuid() && !(directory.st_mode & 0022),
             "PM011", "Quarantine must be trusted and on the same filesystem");
        // link() publishes without replacing a destination created after the check.
        // An interruption can leave both names: the gate must then refuse loading.
        need(!ioFault("link", source) && link(source.c_str(), destination.c_str()) == 0,
             "PM011", "Cannot publish quarantine without replacing an existing file");
        sync(); need(sha(destination) == expected, "PM011", "Quarantine verification failed");
        struct stat live = regular(source, 65536), copy = regular(destination, 65536);
        need(live.st_dev == copy.st_dev && live.st_ino == copy.st_ino && sha(source) == expected,
             "PM011", "Manifest changed during quarantine");
        need(unlink(source.c_str()) == 0, "PM011", "Cannot remove manager from loader path"); sync();
    }
};
static int disable(const std::string& reason) {
    // Latch first. A failure after this point never silently grants another trial.
    if (!exists(base() + "hmi-disabled")) writeNew(base() + "hmi-disabled", reason + "\n");
    sync();
    if (!exists(manifest())) {
        need(!exists(base() + "volume-uncertain"), "PM010", "Manifest absent but volume state uncertain");
        puts("DISABLED: manager manifest absent; no restart attempted"); return 20;
    }
    need(!exists(base() + "volume-uncertain"), "PM010", "Volume state uncertain; stop before HMI startup");
    writeNew(base() + "volume-uncertain", "Boot quarantine in progress\n"); sync();
    withWritable(Mount(), Quarantine());
    puts("DISABLED: only NpmManager manifest quarantined; no restart attempted"); return 20;
}
int main(int argc, char** argv) {
    try {
        int first = 1;
#ifdef NBTPM_HOST
        need(argc >= 4 && std::string(argv[1]) == "--root", "PM011", "Host guard requires --root TEST_DIRECTORY");
        root = argv[2]; path(root, true); need(root.size() > 1, "PM011", "Refusing host root"); first = 3;
#endif
        need(argc == first + 1, "PM011", "Usage: nbtpm-boot-guard status|arm|gate|disable");
        std::string action = argv[first];
        need(action == "status" || action == "arm" || action == "gate" || action == "disable", "PM011", "Unknown action");
        settings = SettingsRoot(root);
        checkBase();
        const char* states[] = { "boot-trial", "boot-attempt", "hmi-disabled", "hmi-attempt", "volume-uncertain", "hmi-arm" };
        for (unsigned i = 0; i < sizeof(states)/sizeof(states[0]); ++i) if (exists(base() + states[i])) privateFile(base() + states[i]);
        if (action == "status") {
            printf("trial=%d attempt=%d disabled=%d manifest=%d usb_stop=%d hmi_arm=%d\n", exists(base()+"boot-trial"),
                   exists(base()+"boot-attempt"), exists(base()+"hmi-disabled"), exists(manifest()), usbStop(), exists(base()+"hmi-arm"));
            return 0;
        }
        approved();
        // Same advisory lock as the transaction CLI. No concurrent quarantine/install.
        std::string lockPath = root + "/dev/shmem/nbtpm.lock"; path(lockPath);
        int flags = O_RDWR | O_CREAT;
#ifdef O_NOFOLLOW
        flags |= O_NOFOLLOW;
#endif
        int fd = open(lockPath.c_str(), flags, 0600);
        struct stat st; struct flock lock; memset(&lock, 0, sizeof(lock)); lock.l_type = F_WRLCK; lock.l_whence = SEEK_SET;
        need(fd >= 0 && fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == geteuid() && st.st_nlink == 1 &&
             !(st.st_mode & 0077) && fcntl(fd, F_SETLK, &lock) == 0, "PM016", "Guard/manager lock unavailable");
        if (action == "disable") return disable("Manual guard disable");
        if (action == "gate") {
            if (exists(base()+"hmi-disabled") || usbStop() || exists(base()+"boot-attempt") || exists(base()+"hmi-attempt")) return disable("Safe mode or previous one-shot trial");
            need(!exists(base()+"volume-uncertain"), "PM010", "Uncertain volume; refuse HMI permission");
            need(exists(base()+"boot-trial"), "PM011", "No armed trial; refuse HMI permission");
            std::string candidate = identity();
            if (read(base()+"boot-trial", 4096) != candidate) return disable("Candidate or firmware changed");
            need(!exists(base()+"hmi-arm"), "PM011", "Existing HMI arm blocks handoff; never overwrite it");
            time_t clock = time(NULL);
            need(clock > 0 && (unsigned long long)clock <= 2147483647ULL, "PM022", "Clock is outside the HMI arm range");
            std::ostringstream checkpoint; checkpoint << "NBTPM-BOOT-ATTEMPT-1 " << candidate.substr(0, 64) << " " << (long)clock << "\n";
            writeNew(base()+"boot-attempt", checkpoint.str()); sync(); // Persist before publishing the HMI handoff.
            std::ostringstream arm; arm << "NBTPM-HMI-1 " << candidate.substr(0, 64) << " " << (long)clock << "\n";
            writeNew(base()+"hmi-arm", arm.str()); sync();
            puts("TRIAL_ALLOWED: HMI arm issued for at most 60s; no HMI started, existing firmware gate still applies"); return 0;
        }
        need(!exists(base()+"hmi-disabled") && !exists(base()+"boot-attempt") && !exists(base()+"boot-trial") &&
             !exists(base()+"hmi-attempt") && !exists(base()+"hmi-arm") && !exists(base()+"volume-uncertain") && !usbStop(),
             "PM011", "Trial blocked; never clear crash/disable markers automatically");
        writeNew(base()+"boot-trial", identity()); sync(); puts("ARMED: no HMI started or boot file changed"); return 0;
    } catch (const std::exception& e) { fprintf(stderr, "%s\n", e.what()); return 30; }
}
