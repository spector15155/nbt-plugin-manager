// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_START_GUARD_HPP
#define NBTPM_START_GUARD_HPP
#include "../src/engine.hpp"
#include "approved_profiles.hpp"
#include "../src/store_autostart.hpp"
#ifdef __QNX__
#include "../src/qnx_process.hpp"
#endif
namespace npmguard {
// No BMW methods are called by this gate. A successful attempt stays latched.
// One-time starts retain their original evidence and use StoreSessionStart for
// a later inactive HMI. Persistent user opt-in has a separate once-per-boot gate.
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
        fingerprint != npm::storeJournalIdentity(l)) return false;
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
        std::string fingerprint = npm::storeJournalIdentity(l);
        if (!npmApprovedHmiProfile(fingerprint)) return false;
#ifdef __QNX__
        if(!npm::exists(l.settingsRoot.file("hmi-arm")) && npm::exists(l.settingsRoot.file("store-autostart"))){
            npm::QnxProcess hmi((unsigned)getpid());npm::modules::Identity hmiId=hmi.identity();
            return npm::acquireStoreAutostart(l,fingerprint,npm::storeBootSession(l),hmiId.pid,hmiId.started);
        }
#endif
        return acquire(l, true, (long)time(NULL));
    } catch (...) { return false; }
}
}
#endif
