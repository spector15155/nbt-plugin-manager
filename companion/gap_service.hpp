// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
#ifndef NBTPM_COMPANION_GAP_SERVICE_HPP
#define NBTPM_COMPANION_GAP_SERVICE_HPP

#include "gap_service_state.hpp"
#include "car_dial.hpp"
#include "gap_wake.hpp"

namespace npm_companion {

struct StartGuard {
    bool storeOnly;
    bool nbtAadAbsent;                 // retained for callers; Android Auto may keep running
    std::string expectedPhoneAddress;  // optional pinned MAC; empty captures the first exact-service Complete
    StartGuard() : storeOnly(false), nbtAadAbsent(false) {}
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
    // Wait up to timeoutMs for one new phone-opened node. Nodes already held when the lease started are ignored.
    bool nextCandidate(Candidate& candidate, int timeoutMs);
    // The car-opened link on /dev/nbtstore, once the phone is listening and the stack has connected it.
    bool pollCarLink(Candidate& out);
    void resumePeer(const std::string& peer,bool authenticated=false);
    void releaseCarLink(bool authenticated=false);
    void waitForWork(int maxMs) const;
    int wakeDescriptor() const;
    void finishPhoneLink(const Candidate& candidate,bool knocked);
    // True when no phone-opened node remains beyond the ones held at start.
    bool settledNodes();
    // Reuse the still-registered service after the prior phone-opened stream closed.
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
