// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
#include "../companion/gap_service_state.hpp"
#include "../companion/car_dial.hpp"

#include <assert.h>
#include <stdio.h>

using namespace npm_companion;

static const char* const kUuid = "f861b20a-c7b1-4cf3-8908-59b049a1b8d0";
static const char* const kName = "NbtStoreDebug";
static const char* const kAddress = "aa:bb:cc:dd:ee:ff";

static void outboundRegistrationFallback() {
    GapServiceState service;
    assert(!service.beginDialCheck());
    assert(service.begin(10, ""));
    assert(service.beginDialCheck());
    assert(service.state()==CheckingDial);
    assert(!service.beginDialCheck());
    service.confirmDialCheck();
    assert(service.state()==DialReady);
    Candidate inbound;
    assert(!service.takeCandidate(inbound));

    GapServiceState stopping;
    assert(stopping.begin(10, ""));
    assert(stopping.beginDialCheck());
    stopping.stopping();
    stopping.confirmDialCheck();
    assert(stopping.state()==Stopping);
    stopping.stopped();
    stopping.confirmDialCheck();
    assert(stopping.state()==Stopped);
}

static void successfulCorrelation() {
    GapServiceState s; assert(s.begin(10, "")); assert(s.registrationResult(true, 20));
    std::vector<NodeIdentity> none; assert(s.observeNodes(none, 21));
    assert(s.event(kGapServiceRequest, kAddress, kUuid, 22));
    assert(s.event(kGapServiceRequestComplete, "AABBCCDDEEFF", kName, 23));
    std::vector<NodeIdentity> one(1, NodeIdentity("/dev/btspp0", 4, 99));
    assert(s.observeNodes(one, 24));
    Candidate c; assert(s.takeCandidate(c)); assert(c.node == one[0]); assert(c.address == "aabbccddeeff");
    assert(!s.takeCandidate(c));
}

static void expectedPhoneAndUuidCase() {
    GapServiceState s; assert(s.begin(0, "AA-BB-CC-DD-EE-FF")); assert(s.registrationResult(true, 1));
    assert(s.event(kGapServiceRequest, kAddress, "NBTSTOREDEBUG", 2));
    assert(s.state() == Waiting); // another name is ignored; the lease stays up
    GapServiceState ok; assert(ok.begin(0, "AA-BB-CC-DD-EE-FF")); assert(ok.registrationResult(true, 1));
    std::string upper = kUuid; for (size_t i=0;i<upper.size();++i) if (upper[i]>='a'&&upper[i]<='f') upper[i]-=32;
    assert(ok.event(kGapServiceRequest, kAddress, upper, 2));
    assert(ok.event(kGapServiceRequestComplete, kAddress, upper, 3));
}

static void otherTrafficStaysUp() {
    GapServiceState wrong; assert(wrong.begin(0, "")); assert(wrong.registrationResult(true, 1));
    assert(wrong.event(kGapServiceRequest, kAddress, "SPP", 2));
    assert(wrong.state() == Waiting);
    assert(wrong.event(kGapServiceRequest, kAddress, kUuid, 3));

    GapServiceState wrongPhone; assert(wrongPhone.begin(0, "11:22:33:44:55:66")); assert(wrongPhone.registrationResult(true, 1));
    assert(wrongPhone.event(kGapServiceRequest, kAddress, kUuid, 2));
    assert(wrongPhone.state() == Waiting);
    assert(wrongPhone.event(kGapServiceRequest, "11:22:33:44:55:66", kUuid, 3));

    GapServiceState noRequest; assert(noRequest.begin(0, "")); assert(noRequest.registrationResult(true, 1));
    assert(noRequest.event(kGapServiceRequestComplete, kAddress, kUuid, 2));
    assert(noRequest.state() == Waiting);

    GapServiceState competing; assert(competing.begin(0, "")); assert(competing.registrationResult(true, 1));
    assert(competing.event(kGapServiceRequest, kAddress, kUuid, 2));
    assert(competing.event(kGapServiceRequest, "11:22:33:44:55:66", kUuid, 3));
    assert(competing.event(kGapServiceRequestComplete, kAddress, kUuid, 4));
    std::vector<NodeIdentity> one(1, NodeIdentity("/dev/btspp0", 1, 2));
    assert(competing.observeNodes(one, 5));
    Candidate kept; assert(competing.takeCandidate(kept));

    GapServiceState earlyNode; assert(earlyNode.begin(0, "")); assert(earlyNode.registrationResult(true, 1));
    std::vector<NodeIdentity> held(1, NodeIdentity("/dev/btspp0", 7, 8));
    earlyNode.rememberBaseline(held);
    assert(earlyNode.observeNodes(held, 2));
    assert(earlyNode.state() == Waiting);

    GapServiceState two; assert(two.begin(0, "")); assert(two.registrationResult(true, 1));
    assert(two.event(kGapServiceRequest, kAddress, kUuid, 2)); assert(two.event(kGapServiceRequestComplete, kAddress, kUuid, 3));
    std::vector<NodeIdentity> many; many.push_back(NodeIdentity("/dev/btspp0",1,2)); many.push_back(NodeIdentity("/dev/btspp1",1,3));
    assert(two.observeNodes(many, 4));
    assert(two.state() == Waiting);
    Candidate none; assert(!two.takeCandidate(none));

    GapServiceState refused; assert(refused.begin(0, "")); assert(refused.registrationResult(true, 1));
    assert(refused.event(kGapServiceRequest, kAddress, kUuid, 2));
    assert(refused.event(kGapServiceRequestError, kAddress, kUuid, 3));
    assert(refused.state() == Waiting);
    assert(refused.event(kGapServiceRequest, kAddress, kUuid, 4));
}

static void invalidInputsAndTimeouts() {
    GapServiceState invalid; assert(!invalid.begin(0, "not a MAC"));
    assert(normalizeAddress("AA:BB-CC.DD:EE:FF") == "aabbccddeeff");
    assert(normalizeAddress("aa:bb:cc:dd:ee") == "");
    assert(isDebugService(kName)); assert(isDebugService(kUuid)); assert(!isDebugService("NbtStoreDebug2"));

    GapServiceState reg; assert(reg.begin(0, "")); assert(!reg.timeout(15001)); assert(reg.state() == Failed);
    GapServiceState lease; assert(lease.begin(0, "")); assert(lease.registrationResult(true, 1));
    assert(lease.timeout(120002)); assert(lease.state() == Waiting);
}

static void longInitialWindowAndRearm() {
    GapServiceState s; assert(s.begin(0, "")); assert(s.registrationResult(true, 1));
    // SDP registration may precede ENET bootstrap and the user's phone UI by well over 30 seconds.
    assert(s.event(kGapServiceRequest, kAddress, kUuid, 100000));
    assert(s.event(kGapServiceRequestComplete, kAddress, kUuid, 115000));
    std::vector<NodeIdentity> node(1, NodeIdentity("/dev/btspp0", 9, 44));
    assert(s.observeNodes(node, 118000)); // exactly 3 seconds after Complete is permitted
    Candidate c; assert(s.takeCandidate(c));
    assert(s.rearm(120000, "AA-BB-CC-DD-EE-FF"));
    assert(s.event(kGapServiceRequest, kAddress, kUuid, 130000));
    assert(s.event(kGapServiceRequestComplete, kAddress, kUuid, 130001));
    node[0] = NodeIdentity("/dev/btspp1", 9, 45);
    assert(s.observeNodes(node, 133001));
    assert(s.takeCandidate(c) && c.node.path == "/dev/btspp1");
    assert(!s.rearm(154000, "11:22:33:44:55:66"));

    GapServiceState late; assert(late.begin(0, "")); assert(late.registrationResult(true, 1));
    assert(late.event(kGapServiceRequest, kAddress, kUuid, 2));
    assert(late.event(kGapServiceRequestComplete, kAddress, kUuid, 3));
    std::vector<NodeIdentity> already(1, NodeIdentity("/dev/btspp0", 1, 1));
    late.rememberBaseline(already);
    assert(late.observeNodes(already, 3004)); // held node, no new node within 3 seconds
    assert(late.state() == Waiting);
    Candidate stale; assert(!late.takeCandidate(stale));
    std::vector<NodeIdentity> both = already; both.push_back(node[0]);
    assert(late.extraNodes(both));
    assert(!late.extraNodes(already));
}

int main() {
    assert(serviceRequestMessage(0x200, 0x80000009));
    assert(serviceRequestMessage(0x200, 0x8000000a));
    assert(serviceRequestMessage(0x200, 0x8000000b));
    assert(serviceRequestMessage(0x204, 0x80000009));
    assert(!serviceRequestMessage(0x202, 0x80000009));
    assert(!serviceRequestMessage(0x200, 0x80000028));
    assert(sppNodeMissing(ENOENT));
    assert(sppNodeMissing(ENODEV));
    assert(!sppNodeMissing(EACCES));
    assert(!sppNodeMissing(EIO));
    assert(npm_companion::carDialSelfCheck() == 0);
    outboundRegistrationFallback();
    successfulCorrelation(); expectedPhoneAndUuidCase(); otherTrafficStaysUp(); invalidInputsAndTimeouts(); longInitialWindowAndRearm();
    puts("gap service state tests passed");
    return 0;
}
