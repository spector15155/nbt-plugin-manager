// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_SETTINGS_HPP
#define NBTPM_SETTINGS_HPP
#include "fs.hpp"
namespace npm {
// Only /var -> /fs/sda1 is a system alias. All actual I/O uses a checked physical path.
// Resolution is lazy so a host CLI can select its sandbox before any filesystem access.
class SettingsRoot {
    std::string root;
    mutable bool ready;
    mutable std::string pinned;
    mutable struct stat aliasIdentity, volumeIdentity;
    mutable bool statePinned;
    mutable struct stat stateIdentity;
    static bool same(const struct stat& a, const struct stat& b) {
        return a.st_dev == b.st_dev && a.st_ino == b.st_ino && a.st_uid == b.st_uid &&
            a.st_gid == b.st_gid && a.st_mode == b.st_mode;
    }
    static struct stat directory(const std::string& p) {
        path(p, true); struct stat s;
        need(lstat(p.c_str(), &s) == 0 && S_ISDIR(s.st_mode) && s.st_uid == geteuid() &&
             !(s.st_mode & 0002) && (!(s.st_mode & 0020) || s.st_gid == getegid()),
             "PM025", "Untrusted settings volume: " + p);
        return s;
    }
public:
    explicit SettingsRoot(const std::string& r = "") : root(r), ready(false), statePinned(false) {
        memset(&aliasIdentity, 0, sizeof(aliasIdentity)); memset(&volumeIdentity, 0, sizeof(volumeIdentity));
        memset(&stateIdentity, 0, sizeof(stateIdentity));
    }
    std::string base() const {
        if (!root.empty()) path(root, true);
        const std::string logical = root + "/var";
        struct stat alias, volume;
        need(lstat(logical.c_str(), &alias) == 0, "PM025", "Cannot inspect settings root: " + logical);
        std::string physical;
        if (S_ISLNK(alias.st_mode)) {
            need(alias.st_uid == geteuid(), "PM025", "Untrusted system alias owner");
            char target[64]; ssize_t n = readlink(logical.c_str(), target, sizeof(target));
            need(n == 8 && std::string(target, 8) == "/fs/sda1", "PM025", "Unexpected /var alias target");
            physical = root + "/fs/sda1";
            volume = directory(physical);
        } else {
            physical = logical;
            volume = directory(physical);
        }
        const std::string result = physical + "/opt/nbtpm";
        path(result, true);
        struct stat state;
        bool stateExists = lstat(result.c_str(), &state) == 0;
        if (stateExists)
            need(S_ISDIR(state.st_mode) && state.st_uid == geteuid() && !(state.st_mode & 0022),
                 "PM025", "Untrusted manager settings directory");
        else need(errno == ENOENT, "PM025", "Cannot inspect manager settings directory");
        if (statePinned)
            need(stateExists && same(state, stateIdentity), "PM025", "Manager settings directory changed during this operation");
        else if (stateExists) { stateIdentity = state; statePinned = true; }
        if (ready)
            need(result == pinned && same(alias, aliasIdentity) && same(volume, volumeIdentity),
                 "PM025", "Settings root changed during this operation");
        else { pinned = result; aliasIdentity = alias; volumeIdentity = volume; ready = true; }
        return pinned;
    }
    std::string file(const std::string& name) const {
        need(token(name), "PM025", "Invalid settings filename");
        std::string result = base() + "/" + name;
        path(result); // Nested directories and final-file symlinks never gain an exception.
        return result;
    }
};
}
#endif
