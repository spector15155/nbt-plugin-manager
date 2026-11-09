// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_START_GUARD_HPP
#define NBTPM_START_GUARD_HPP
#include "../src/engine.hpp"
#include "approved_profiles.hpp"
namespace npmguard {
// No BMW methods are called by this gate. A successful attempt stays latched permanently,
// including after a clean shutdown: this is a one-shot lab trial, not an automatic retry.
inline bool acquire(const npm::Layout& l, bool reviewedProfile, long now) {
    if (!reviewedProfile) return false;
    std::string base = l.root + "/var/opt/nbtpm/";
    if (npm::exists(base + "hmi-disabled") || npm::exists(base + "hmi-attempt")) return false;
    std::string arm = base + "hmi-arm";
    npm::path(arm); struct stat st = npm::regular(arm, 256);
    if (st.st_uid != geteuid() || (st.st_mode & 0077)) return false;
    std::istringstream in(npm::read(arm, 256));
    std::string magic, fingerprint, extra; long issued;
    if (!(in >> magic >> fingerprint >> issued) || (in >> extra) || magic != "NBTPM-HMI-1" ||
        now < issued || now - issued > 60 || fingerprint != npm::deviceFingerprint(l)) return false;
    npm::writeNew(base + "hmi-attempt", fingerprint + "\n"); // O_EXCL; failure denies startup
    sync();
    if (unlink(arm.c_str()) != 0) return false;
    sync();
    return true;
}
inline bool allowed() {
    try {
        const npm::Layout l;
        std::string fingerprint = npm::deviceFingerprint(l);
        if (!npmApprovedHmiProfile(fingerprint)) return false;
        return acquire(l, true, (long)time(NULL));
    } catch (...) { return false; }
}
}
#endif
