// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
#ifndef NBTPM_COMPANION_CAR_DIAL_HPP
#define NBTPM_COMPANION_CAR_DIAL_HPP

// The car opens a serial link to this phone on its own node. Android Auto can keep the one
// node phone-opened links share. The phone listens under kStoreServiceName.
#include <stddef.h>
#include <stdint.h>
#include <string>
#include <vector>

namespace npm_companion {

static const char kStoreServiceName[] = "NbtStoreDebug";
static const char kStoreServiceUuid[] = "f861b20a-c7b1-4cf3-8908-59b049a1b8d0";
static const char kCarDialDevice[] = "BtCtrl";
static const char kCarDialInstance[] = "nbtstore";
static const char kCarDialNode[] = "/dev/nbtstore";
static const uint32_t kReqDeviceListGet = 0x13;
static const uint32_t kReqServiceListQuery = 0x19;
static const uint32_t kReqServiceConnect = 0x1a;
static const uint32_t kRspDeviceListGet = 0x80000028;
static const uint32_t kRspServiceListQuery = 0x8000002e;
static const uint32_t kRspServiceConnect = 0x8000002f;
static const uint32_t kInfDeviceListChanged = 0x80000001;
static const uint32_t kMostPhones = 32;

inline bool dialHex(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

// Empty unless twelve hex digits. The stack wants AA:BB:CC:DD:EE:FF.
inline std::string colonAddress(const std::string& in) {
    std::string hex;
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] == ':' || in[i] == '-' || in[i] == '.') continue;
        if (!dialHex(in[i])) return std::string();
        char c = in[i];
        if (c >= 'a' && c <= 'f') c = char(c - 'a' + 'A');
        hex += c;
    }
    if (hex.size() != 12) return std::string();
    std::string out;
    for (int i = 0; i < 6; ++i) {
        if (i) out += ':';
        out += hex[i * 2];
        out += hex[i * 2 + 1];
    }
    return out;
}

// 2 connected, 3 service connected. In range is not enough to dial.
inline bool phoneConnected(uint32_t connection) { return connection == 2 || connection == 3; }

inline bool listsStoreService(const std::vector<std::string>& names) {
    for (size_t i = 0; i < names.size(); ++i)
        if (names[i] == kStoreServiceName || names[i] == kStoreServiceUuid) return true;
    return false;
}

class DialReader {
public:
    DialReader(const uint8_t* p, uint32_t n) : p_(p), n_(p ? n : 0), off_(0), ok_(true) {}
    bool ok() const { return ok_; }
    uint32_t left() const { return off_ > n_ ? 0 : n_ - off_; }
    uint32_t u32() {
        if (!ok_ || left() < 4) { ok_ = false; return 0; }
        uint32_t v = uint32_t(p_[off_]) | uint32_t(p_[off_ + 1]) << 8 | uint32_t(p_[off_ + 2]) << 16 | uint32_t(p_[off_ + 3]) << 24;
        off_ += 4;
        return v;
    }
    std::string str() {
        uint32_t len = u32();
        if (!ok_ || !len || len > 240 || len > left() || p_[off_ + len - 1] != 0) { ok_ = false; return std::string(); }
        std::string s(reinterpret_cast<const char*>(p_ + off_), len - 1);
        off_ += len;
        if (left() && (off_ & 3)) {
            uint32_t pad = 4 - (off_ & 3);
            if (pad > left()) off_ = n_;
            else off_ += pad;
        }
        return s;
    }
private:
    const uint8_t* p_;
    uint32_t n_, off_;
    bool ok_;
};

struct SeenPhone { std::string address; uint32_t connection; };

inline bool readNameList(DialReader& r, std::vector<std::string>* out) {
    uint32_t n = r.u32();
    if (!r.ok() || n > kMostPhones) return false;
    for (uint32_t i = 0; i < n; ++i) {
        std::string s = r.str();
        if (!r.ok()) return false;
        if (out) out->push_back(s);
    }
    return true;
}

inline bool readNumbers(DialReader& r, std::vector<uint32_t>* out) {
    uint32_t n = r.u32();
    if (!r.ok() || n > kMostPhones) return false;
    for (uint32_t i = 0; i < n; ++i) out->push_back(r.u32());
    return r.ok();
}

// Reply: error, then the five lists. Inform: the five lists, then one u32.
inline bool parsePhones(const uint8_t* p, uint32_t n, bool reply, std::vector<SeenPhone>* out) {
    DialReader r(p, n);
    if (reply) {
        uint32_t error = r.u32();
        if (!r.ok() || error != 0) return false;
    }
    std::vector<std::string> addresses;
    std::vector<uint32_t> classes, security, connection;
    if (!readNameList(r, 0) || !readNameList(r, &addresses) || !readNumbers(r, &classes) || !readNumbers(r, &security) || !readNumbers(r, &connection))
        return false;
    if (addresses.size() != connection.size()) return false;
    for (size_t i = 0; i < addresses.size(); ++i) {
        std::string address = colonAddress(addresses[i]);
        if (!address.empty() && phoneConnected(connection[i])) {
            SeenPhone phone; phone.address = address; phone.connection = connection[i];
            out->push_back(phone);
        }
    }
    return true;
}

inline bool parseServiceNames(const uint8_t* p, uint32_t n, std::string* address, std::vector<std::string>* names) {
    DialReader r(p, n);
    uint32_t error = r.u32();
    if (!r.ok()) return false;
    if (error != 0 && r.left() == 0) return true;
    *address = colonAddress(r.str());
    return r.ok() && !address->empty() && readNameList(r, names);
}

inline bool parseCarConnect(const uint8_t* p, uint32_t n, std::string* address, std::string* service, uint32_t* error) {
    DialReader r(p, n);
    *address = colonAddress(r.str());
    *service = r.str();
    *error = r.u32();
    return r.ok() && !address->empty();
}

inline int carDialSelfCheck() {
    if (colonAddress("aa:bb:cc:dd:ee:ff") != "AA:BB:CC:DD:EE:FF") return 1;
    if (colonAddress("aabbccddeeff") != "AA:BB:CC:DD:EE:FF") return 2;
    if (!colonAddress("zz").empty() || phoneConnected(1) || !phoneConnected(2)) return 3;
    std::vector<std::string> names; names.push_back("HFP"); names.push_back(kStoreServiceName);
    if (!listsStoreService(names)) return 4;
    return 0;
}

}  // namespace npm_companion
#endif
