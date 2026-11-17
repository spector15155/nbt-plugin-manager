// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
#ifndef NBTPM_COMPANION_GAP_SERVICE_STATE_HPP
#define NBTPM_COMPANION_GAP_SERVICE_STATE_HPP

#include <stdint.h>
#include <stddef.h>
#include <string>
#include <vector>

namespace npm_companion {

static const char kDebugServiceName[] = "NbtStoreDebug";
static const char kDebugServiceUuid[] = "f861b20a-c7b1-4cf3-8908-59b049a1b8d0";
static const uint32_t kGapServiceRequest = 0x80000009;
static const uint32_t kGapServiceRequestComplete = 0x8000000a;
static const uint32_t kGapServiceRequestError = 0x8000000b;

struct NodeIdentity {
    std::string path;
    uint64_t device;
    uint64_t inode;
    NodeIdentity() : device(0), inode(0) {}
    NodeIdentity(const std::string& p, uint64_t d, uint64_t i) : path(p), device(d), inode(i) {}
    bool operator==(const NodeIdentity& o) const {
        return path == o.path && device == o.device && inode == o.inode;
    }
};

struct Candidate {
    NodeIdentity node;
    std::string address;
    Candidate() {}
    Candidate(const NodeIdentity& n, const std::string& a) : node(n), address(a) {}
};

enum State { Idle, Registering, Waiting, CandidateReady, Failed, Stopping, Stopped };
static const uint64_t kInitialPhoneWindowMs = 120000;
static const uint64_t kRearmPhoneWindowMs = 30000;
static const uint64_t kRequestCompleteWindowMs = 15000;
static const uint64_t kCompleteNodeWindowMs = 3000;

inline std::string normalizeAddress(const std::string& value) {
    std::string out;
    for (size_t i = 0; i < value.size(); ++i) {
        const char c = value[i];
        if (c == ':' || c == '-' || c == '.') continue;
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return std::string();
        out += (c >= 'A' && c <= 'F') ? char(c - 'A' + 'a') : c;
    }
    return out.size() == 12 ? out : std::string();
}

inline bool isDebugService(const std::string& value) {
    if (value == kDebugServiceName) return true;
    if (value.size() != 36) return false;
    for (size_t i = 0; i < value.size(); ++i) {
        char a = value[i], b = kDebugServiceUuid[i];
        if (a >= 'A' && a <= 'F') a = char(a - 'A' + 'a');
        if (a != b) return false;
    }
    return true;
}

// Pure correlation state. It intentionally does not open or inspect a device descriptor.
class GapServiceState {
public:
    GapServiceState() : state_(Idle), deadlineMs_(0), completeAtMs_(0), haveRequest_(false), complete_(false), candidateTaken_(false) {}

    bool begin(uint64_t nowMs, const std::string& expectedAddress) {
        if (state_ != Idle) return fail("service lease can only start once");
        expectedAddress_ = expectedAddress.empty() ? std::string() : normalizeAddress(expectedAddress);
        if (!expectedAddress.empty() && expectedAddress_.empty()) return fail("expected phone address is invalid");
        state_ = Registering;
        deadlineMs_ = nowMs + 15000;
        return true;
    }

    bool registrationResult(bool ok, uint64_t nowMs) {
        if (state_ != Registering) return fail("unexpected registration response");
        if (!ok) return fail("Bluetooth service registration failed");
        state_ = Waiting;
        deadlineMs_ = nowMs + kInitialPhoneWindowMs;
        return true;
    }

    bool rearm(uint64_t nowMs, const std::string& expectedAddress) {
        if (state_ != CandidateReady || !candidateTaken_) return fail("rearm requires a handed-off candidate whose stream has ended");
        const std::string normalized = normalizeAddress(expectedAddress);
        if (normalized.empty() || expectedAddress_.empty() || normalized != expectedAddress_)
            return fail("rearm phone does not match the pinned lease address");
        state_ = Waiting;
        deadlineMs_ = nowMs + kRearmPhoneWindowMs;
        haveRequest_ = false; complete_ = false; candidateTaken_ = false; completeAtMs_ = 0;
        requestAddress_.clear(); candidateAddress_.clear(); error_.clear(); candidate_ = Candidate();
        return true;
    }

    bool event(uint32_t id, const std::string& address, const std::string& service, uint64_t nowMs) {
        if (state_ != Waiting) return fail("service event outside candidate window");
        if (nowMs > deadlineMs_) return fail("phone service request timed out");
        const std::string normalized = normalizeAddress(address);
        if (normalized.empty()) return fail("phone service event has invalid address");
        if (service.empty() || !isDebugService(service)) return fail("competing or unidentified Bluetooth service event");
        if (id == kGapServiceRequestError) return fail("Bluetooth service request was refused");
        if (id == kGapServiceRequest) {
            if (haveRequest_ || complete_) return fail("competing phone service request");
            if (!expectedAddress_.empty() && expectedAddress_ != normalized) return fail("request came from an unpinned phone");
            haveRequest_ = true;
            requestAddress_ = normalized;
            requestAtMs_ = nowMs;
            return true;
        }
        if (id == kGapServiceRequestComplete) {
            if (!haveRequest_ || complete_) return fail("service completion has no unique matching request");
            if (requestAddress_ != normalized || nowMs < requestAtMs_ || nowMs - requestAtMs_ > kRequestCompleteWindowMs)
                return fail("service completion does not match the request");
            complete_ = true;
            completeAtMs_ = nowMs;
            candidateAddress_ = normalized;
            if (expectedAddress_.empty()) expectedAddress_ = normalized;
            return true;
        }
        return fail("unexpected Bluetooth event");
    }

    bool observeNodes(const std::vector<NodeIdentity>& nodes, uint64_t nowMs) {
        if (state_ != Waiting) return state_ == CandidateReady;
        if (nowMs > deadlineMs_) return fail("no unique service link appeared before timeout");
        if (nodes.size() > 1) return fail("multiple SPP nodes appeared during the debug lease");
        if (complete_ && nowMs > completeAtMs_ + kCompleteNodeWindowMs)
            return fail("no unique SPP node appeared within 3 seconds of service completion");
        if (nodes.empty()) return true;
        if (!complete_) return fail("SPP node appeared without a completed matching service request");
        if (candidateTaken_) return fail("SPP node changed after candidate handoff");
        candidate_ = Candidate(nodes[0], candidateAddress_);
        state_ = CandidateReady;
        return true;
    }

    bool takeCandidate(Candidate& out) {
        if (state_ != CandidateReady || candidateTaken_) return false;
        out = candidate_;
        candidateTaken_ = true;
        return true;
    }

    bool timeout(uint64_t nowMs) {
        if ((state_ == Registering || state_ == Waiting) && nowMs > deadlineMs_)
            return fail(state_ == Registering ? "registration timed out" : "service link timed out");
        return state_ != Failed;
    }

    void stopping() { if (state_ != Stopped) state_ = Stopping; }
    void stopped() { state_ = Stopped; }
    bool fail(const std::string& why) { error_ = why; state_ = Failed; return false; }
    State state() const { return state_; }
    const std::string& error() const { return error_; }
    const Candidate& candidate() const { return candidate_; }
    uint64_t deadlineMs() const { return deadlineMs_; }

private:
    State state_;
    uint64_t deadlineMs_;
    uint64_t completeAtMs_;
    bool haveRequest_;
    bool complete_;
    bool candidateTaken_;
    uint64_t requestAtMs_;
    std::string expectedAddress_, requestAddress_, candidateAddress_, error_;
    Candidate candidate_;
};

} // namespace npm_companion
#endif
