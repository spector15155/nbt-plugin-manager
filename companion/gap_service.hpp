// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
#ifndef NBTPM_COMPANION_GAP_SERVICE_HPP
#define NBTPM_COMPANION_GAP_SERVICE_HPP

#include "gap_service_state.hpp"

namespace npm_companion {

struct StartGuard {
    bool nbtAadAbsent;                 // caller must prove this from the target process table; unknown means false
    std::string expectedPhoneAddress;  // optional pinned MAC; empty captures the first exact-service Complete
    StartGuard() : nbtAadAbsent(false) {}
};

struct RearmGuard {
    bool nbtAadAbsent;                 // caller must prove this again for every reconnect
    bool previousStreamClosed;         // caller owns the candidate stream and must report its close
    std::string expectedPhoneAddress;  // must equal the address captured by the first lease
    RearmGuard() : nbtAadAbsent(false), previousStreamClosed(false) {}
};

// Manual, standalone diagnostic lease. This never opens, reads, or writes a /dev/btspp node.
class GapService {
public:
    GapService();
    ~GapService();
    bool start(const StartGuard& guard);
    bool registered() const;
    // Wait up to timeoutMs for the single correlated node. The initial phone window is 120s; node must appear
    // within 3s after a matching ServiceRequestComplete. Returns false on timeout or terminal failure.
    bool nextCandidate(Candidate& candidate, int timeoutMs);
    // Reuse the still-registered service for another link after the prior stream closed. Requires NBT-AAD absent,
    // caller-confirmed previous stream close, all btspp nodes absent, and the same captured phone address.
    bool rearm(const RearmGuard& guard);
    // Attempts deregistration of only NbtStoreDebug, on a fresh DSI connection, and waits at most 2 seconds.
    void stop();
    std::string lastError() const;
    State state() const;

private:
    struct Impl;
    Impl* impl_;
    GapService(const GapService&);
    GapService& operator=(const GapService&);
};

} // namespace npm_companion
#endif
