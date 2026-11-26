// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// One HU reviewed on 2026-11-15. The fingerprint is the sha256 of the three
// file hashes for HmiMain3D, libAppFramework.A.so and libCoreFramework.A.so.
// Explicit starts use a 60-second arm; opt-in autostart has a separate per-boot gate.
// Every other fingerprint stays refused.
#ifndef NBTPM_APPROVED_PROFILES_HPP
#define NBTPM_APPROVED_PROFILES_HPP
inline bool npmApprovedHmiProfile(const std::string& fingerprint) {
    return fingerprint == "fbf96a078cfb92ba1dccdd0e1ac98565651a40890ee45450e3fea74df82408f2";
}
#endif
