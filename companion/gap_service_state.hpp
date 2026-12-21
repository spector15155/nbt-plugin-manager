// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
#ifndef NBTPM_COMPANION_GAP_SERVICE_STATE_HPP
#define NBTPM_COMPANION_GAP_SERVICE_STATE_HPP

#include <stdint.h>
#include <stddef.h>
#include <errno.h>
#include <string>
#include <vector>

namespace npm_companion {

// QNX can report either error while a driver-owned SPP node is absent.
inline bool sppNodeMissing(int error) { return error==ENOENT || error==ENODEV; }

static const char kDebugServiceName[] = "NbtStoreDebug";
static const char kDebugServiceUuid[] = "f861b20a-c7b1-4cf3-8908-59b049a1b8d0";
static const uint32_t kGapServiceRequest = 0x80000009;
static const uint32_t kGapServiceRequestComplete = 0x8000000a;
static const uint32_t kGapServiceRequestError = 0x8000000b;

inline bool serviceRequestMessage(uint32_t type, uint32_t id) {
    return (type == 0x200 || type == 0x204) &&
        (id == kGapServiceRequest || id == kGapServiceRequestComplete || id == kGapServiceRequestError);
}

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

enum State { Idle, Registering, Waiting, CandidateReady, Failed, Stopping, Stopped, CheckingDial, DialReady };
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
        initialAddress_ = expectedAddress_;
        if (!expectedAddress.empty() && expectedAddress_.empty()) return fail("expected phone address is invalid");
        state_ = Registering;
        deadlineMs_ = nowMs + 15000;
        return true;
    }

    bool beginDialCheck() {
        if (state_ != Registering) return false;
        state_ = CheckingDial;
        return true;
    }
    void confirmDialCheck() {
        if (state_ == CheckingDial) state_ = DialReady;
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

    void discardCandidate() {
        if(state_!=CandidateReady || !candidateTaken_)return;
        state_=Waiting;
        haveRequest_=false;complete_=false;candidateTaken_=false;completeAtMs_=0;
        requestAddress_.clear();candidateAddress_.clear();candidate_=Candidate();
        expectedAddress_=initialAddress_;
    }

    // A request can end silently when the phone suspends. Never let it
    // prevent the next request, even if the car stayed awake for hours.
    void expireRequest(uint64_t now){
        if(state_!=Waiting || !haveRequest_)return;
        if(complete_ ? now<=completeAtMs_+kCompleteNodeWindowMs : now<=requestAtMs_+kRequestCompleteWindowMs)return;
        haveRequest_=complete_=false;
        requestAddress_.clear();candidateAddress_.clear();expectedAddress_=initialAddress_;
    }
    bool waitingForNode()const{return state_==Waiting && complete_;}
    bool event(uint32_t id, const std::string& address, const std::string& service, uint64_t nowMs) {
        expireRequest(nowMs);
        // Other profiles, including Android Auto, share this GAP client. Their events stay on the lease.
        if (state_ != Waiting) return true;
        const std::string normalized = normalizeAddress(address);
        if (normalized.empty() || service.empty() || !isDebugService(service)) return true;
        if (id == kGapServiceRequestError) {
            if(normalized!=requestAddress_)return true;
            expectedAddress_=initialAddress_;
            haveRequest_ = false;
            complete_ = false;
            return true;
        }
        if (id == kGapServiceRequest) {
            if (haveRequest_ || complete_) return true;
            if (!expectedAddress_.empty() && expectedAddress_ != normalized) return true;
            haveRequest_ = true;
            requestAddress_ = normalized;
            requestAtMs_ = nowMs;
            return true;
        }
        if (id == kGapServiceRequestComplete) {
            if (!haveRequest_ || complete_) return true;
            if (requestAddress_ != normalized || nowMs < requestAtMs_ || nowMs - requestAtMs_ > kRequestCompleteWindowMs)
                return true;
            complete_ = true;
            completeAtMs_ = nowMs;
            candidateAddress_ = normalized;
            if (expectedAddress_.empty()) expectedAddress_ = normalized;
            return true;
        }
        return true;
    }

    void rememberBaseline(const std::vector<NodeIdentity>& nodes) {
        baseline_.clear();
        for (size_t i = 0; i < nodes.size(); ++i) baseline_.push_back(nodes[i].path);
    }
    bool heldAlready(const std::string& path) const {
        for (size_t i = 0; i < baseline_.size(); ++i) if (baseline_[i] == path) return true;
        return false;
    }
    // True when a node is up that this lease did not already find held, Android Auto's included.
    bool extraNodes(const std::vector<NodeIdentity>& nodes) const {
        for (size_t i = 0; i < nodes.size(); ++i) if (!heldAlready(nodes[i].path)) return true;
        return false;
    }
    bool observeNodes(const std::vector<NodeIdentity>& nodes, uint64_t nowMs) {
        if (state_ != Waiting) return state_ == CandidateReady;
        std::vector<NodeIdentity> fresh;
        for (size_t i = 0; i < nodes.size(); ++i) if (!heldAlready(nodes[i].path)) fresh.push_back(nodes[i]);
        // A request that never grew a new node stayed on a link another program already holds.
        expireRequest(nowMs);
        if (fresh.size() != 1 || !complete_) return true;
        if (candidateTaken_) return fail("SPP node changed after candidate handoff");
        candidate_ = Candidate(fresh[0], candidateAddress_);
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
        // Waiting out a phone-opened node is not fatal: Android Auto may hold that node for the
        // whole lease, and the car-dialled node is a different path.
        if (state_ == Registering && nowMs > deadlineMs_) return fail("registration timed out");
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
    std::string initialAddress_, expectedAddress_, requestAddress_, candidateAddress_, error_;
    Candidate candidate_;
    std::vector<std::string> baseline_;
};

} // namespace npm_companion
#endif
