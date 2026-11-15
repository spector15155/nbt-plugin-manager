// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_MANUAL_PROTOCOL_HPP
#define NBTPM_MANUAL_PROTOCOL_HPP
#include <stdint.h>
#include <stddef.h>
#include <vector>
namespace npm { namespace manual {
// HMIControl/PluginLoad in the reviewed HMI. No arbitrary plugin or location input.
enum { FBlock = 0xcf, Load = 0xc32, StartResultAck = 6, ResultAck = 13, MaxRegistry = 1024 };
inline uint16_t le16(const uint8_t* p) { return uint16_t(p[0] | (uint16_t(p[1]) << 8)); }
inline uint32_t le32(const uint8_t* p) { return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24); }
struct IncomingStream {
    uint32_t capacity, used, cursor, address, type, id, sequence, error;
};
inline bool incomingStream(const uint8_t* object, size_t bytes, IncomingStream& view) {
    if (!object || bytes < 0x54) return false;
    view.capacity=le32(object+4);view.used=le32(object+8);view.cursor=le32(object+12);
    view.address=le32(object+16);view.type=le32(object+0x44);view.id=le32(object+0x48);
    view.sequence=le32(object+0x4c);view.error=le32(object+0x50);return true;
}
// registerMOSTClientExt has one fixed trace label. The string length includes NUL;
// CDSIOStream::write(CHBString) does not add trailing alignment bytes.
inline std::vector<uint8_t> registrationPayload() {
    static const char label[]="NbtPmTransportCheck";
    std::vector<uint8_t> p(4,0);p[0]=sizeof(label);
    p.insert(p.end(),label,label+sizeof(label));return p;
}
inline bool registrationReply(const uint8_t* p,size_t n,uint32_t& client,uint16_t& address) {
    if(!p || n!=6)return false;
    client=le32(p);address=le16(p+4);
    return client==0xffffffffU || (address && address!=0xffff);
}
inline bool registrationResponse(const IncomingStream& view,const uint8_t* raw,uint32_t sequence,
                                 uint32_t& client,uint16_t& address) {
    client=0xffffffffU;address=0;
    // The live direct information reply is RESULT_OK (0x200), not an attribute
    // RESULT_DATA_OK (0x202). Accept only this fixed correlated six-byte reply.
    if(view.id!=0x80000000U || view.sequence!=sequence || view.type!=0x200 || view.error ||
       view.cursor || view.used!=6 || view.capacity<6 || view.capacity>8192)return false;
    return registrationReply(raw,6,client,address);
}
inline bool attributePayload(const uint8_t* raw, uint32_t capacity, uint32_t used, uint32_t cursor,
                             uint32_t type, uint32_t error, const uint8_t*& p, size_t& n) {
    p=0;n=0;
    // receive() owns a payload-only buffer: +4 capacity, +8 bytes received, +12 cursor=0.
    // The separate constructor that wraps a result header uses another representation;
    // it is intentionally not accepted by this IPC discovery adapter.
    if (!raw || error || type != 0x202 || cursor != 0 || !used || used > capacity ||
        used > 4 + 4*MaxRegistry || capacity > 8192) return false;
    p=raw;n=used;return true;
}
inline std::vector<uint8_t> loadPayload(uint16_t handle) {
    static const char name[] = "NpmManager";
    std::vector<uint8_t> p;
    p.push_back(uint8_t(handle >> 8)); p.push_back(uint8_t(handle));
    p.push_back(2); // Tagged UTF-8, NUL terminated.
    p.insert(p.end(), name, name + sizeof(name)); p.push_back(0); // RO location.
    return p;
}
struct Target {
    uint16_t address; uint8_t instance;
    Target(uint16_t a = 0, uint8_t i = 0): address(a), instance(i) {}
};
inline bool registry(const uint8_t* p, size_t n, std::vector<Target>& targets) {
    targets.clear();
    if (!p || n < 4) return false;
    uint32_t count = le32(p);
    if (count > MaxRegistry || n != 4 + size_t(count) * 4) return false;
    std::vector<Target> found;
    for (uint32_t i = 0; i < count; ++i) {
        uint16_t address = le16(p + 4 + i * 4), key = le16(p + 6 + i * 4);
        if ((key >> 8) != FBlock) continue;
        if (!address || address == 0xffff || (key & 255) == 255) return false;
        Target t(address, uint8_t(key)); bool duplicate = false;
        for (size_t j = 0; j < found.size(); ++j)
            if (found[j].address == t.address && found[j].instance == t.instance) duplicate = true;
        if (!duplicate) found.push_back(t);
        if (found.size() > 16) return false;
    }
    targets.swap(found); return true;
}
enum Reply { Unrelated, Success, Refused, Malformed };
// A timeout has no success meaning. A caller must also correlate its DSI session/sequence.
inline Reply loadReply(const Target& target, uint16_t ourAddress, uint16_t handle,
                       uint16_t source, uint16_t destination, unsigned fblock, unsigned instance,
                       unsigned function, unsigned operation, const uint8_t* p, size_t n) {
    if (!target.address || target.address == 0xffff || target.instance == 255 || !ourAddress || ourAddress == 0xffff)
        return Malformed;
    if (source != target.address || destination != ourAddress || fblock != FBlock ||
        instance != target.instance || function != Load) return Unrelated;
    if (!p || n < 2) return Malformed;
    if (uint16_t((uint16_t(p[0]) << 8) | p[1]) != handle) return Unrelated;
    if (operation != ResultAck) return Malformed; // Processing/error semantics not yet qualified.
    if (n != 3) return Malformed;
    return p[2] == 0 ? Success : Refused;
}
} }
#endif
