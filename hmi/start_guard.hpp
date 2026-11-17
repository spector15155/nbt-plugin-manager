// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_START_GUARD_HPP
#define NBTPM_START_GUARD_HPP
#include "../src/engine.hpp"
#include "approved_profiles.hpp"
namespace npmguard {
// No BMW methods are called by this gate. A successful attempt stays latched.
// Only the explicit fixed StoreSessionStart path may archive its evidence after
// proving a later inactive HMI instance. No boot-time or same-session retry.
inline bool ready(const npm::Layout& l, bool reviewedProfile, long now, std::string* checkedFingerprint = 0) {
    if (!reviewedProfile) return false;
    std::string base = l.settings() + "/";
    if (npm::exists(base + "hmi-disabled") || npm::exists(base + "hmi-attempt")) return false;
    std::string arm = base + "hmi-arm";
    npm::path(arm); struct stat st = npm::regular(arm, 256);
    if (st.st_uid != geteuid() || (st.st_mode & 0077) || st.st_nlink != 1) return false;
    std::istringstream in(npm::read(arm, 256));
    std::string magic, fingerprint, extra; long issued;
    if (!(in >> magic >> fingerprint >> issued) || (in >> extra) || magic != "NBTPM-HMI-1" ||
        issued <= 0 || issued > 2147483647L || now < issued || now - issued > 60) return false;
    const std::string checkpoint = base + "boot-attempt";
    if (!npm::exists(checkpoint)) return false;
    npm::path(checkpoint); struct stat checked = npm::regular(checkpoint, 256);
    if (checked.st_uid != geteuid() || (checked.st_mode & 0077) || checked.st_nlink != 1) return false;
    std::istringstream boot(npm::read(checkpoint, 256));
    std::string bootMagic, bootFingerprint; long bootIssued;
    if (!(boot >> bootMagic >> bootFingerprint >> bootIssued) || (boot >> extra) ||
        bootMagic != "NBTPM-BOOT-ATTEMPT-1" || bootFingerprint != fingerprint || bootIssued != issued ||
        fingerprint != npm::deviceFingerprint(l)) return false;
    if (checkedFingerprint) *checkedFingerprint = fingerprint;
    return true;
}
inline bool acquire(const npm::Layout& l, bool reviewedProfile, long now) {
    std::string fingerprint;
    if (!ready(l, reviewedProfile, now, &fingerprint)) return false;
    npm::writeNew(l.settingsRoot.file("hmi-attempt"), fingerprint + "\n"); // Recheck pinned root; O_EXCL, failure denies startup.
    sync();
    if (unlink(l.settingsRoot.file("hmi-arm").c_str()) != 0) return false;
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
