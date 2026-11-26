// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
#ifndef NBTPM_COMPANION_CAR_DIAL_HPP
#define NBTPM_COMPANION_CAR_DIAL_HPP

// The car opens a serial link to this phone on its own node. Android Auto can keep the one
// node phone-opened links share. The phone listens under kStoreServiceName.
#include <stddef.h>
#include <stdint.h>
#include <string.h>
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

inline char dialLower(char c) {
    return (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c;
}

// 32 hex digits, ignoring dashes and braces. Empty when it is not a UUID.
inline std::string serviceKey(const std::string& in) {
    std::string hex;
    for (size_t i = 0; i < in.size(); ++i) {
        char c = in[i];
        if (c == '{' || c == '}' || c == '-') continue;
        c = dialLower(c);
        if (!dialHex(c)) return std::string();
        hex += c;
    }
    return hex.size() == 32 ? hex : std::string();
}

inline bool sameStoreService(const std::string& listed) {
    if (listed.size() == sizeof(kStoreServiceName) - 1) {
        bool same = true;
        for (size_t i = 0; i < listed.size(); ++i)
            if (dialLower(listed[i]) != dialLower(kStoreServiceName[i])) same = false;
        if (same) return true;
    }
    std::string key = serviceKey(listed);
    return !key.empty() && key == serviceKey(kStoreServiceUuid);
}

// Prefer the list entry reported by the stack, which may be the name or UUID.
inline std::string matchingService(const std::vector<std::string>& names) {
    for (size_t i = 0; i < names.size(); ++i)
        if (sameStoreService(names[i])) return names[i];
    return std::string();
}

// The service list may omit Android's app-specific record. Limit unlisted
// attempts to a single connected phone and the store's registered service.
inline std::string serviceToDial(const std::vector<std::string>& names, size_t phones,
                                 uint64_t now, uint64_t nextDirectDial) {
    std::string listed = matchingService(names);
    if (!listed.empty()) return listed;
    if (phones == 1 && now >= nextDirectDial) return kStoreServiceName;
    return std::string();
}

inline bool listsStoreService(const std::vector<std::string>& names) {
    return !matchingService(names).empty();
}

inline std::string shownServices(const std::vector<std::string>& names) {
    std::string out;
    size_t n = names.size() < 4 ? names.size() : 4;
    for (size_t i = 0; i < n; ++i) {
        if (i) out += ", ";
        size_t kept = 0;
        for (size_t j = 0; j < names[i].size() && kept < 40; ++j) {
            unsigned char c = (unsigned char)names[i][j];
            out += (c >= 0x20 && c < 0x7f) ? (char)c : '?';
            kept++;
        }
    }
    if (names.size() > 4) out += ", ...";
    return out;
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
    // The car may omit padding after the last string, and padding bytes are not zeros.
    // A string ends at its first NUL. The length still includes that NUL.
    std::string str() {
        uint32_t len = u32();
        if (!ok_) return std::string();
        if (len > 512 || len > left()) { ok_ = false; return std::string(); }
        std::string s;
        for (uint32_t i = 0; i < len && p_[off_ + i]; ++i) s += (char)p_[off_ + i];
        uint32_t padded = (len + 3u) & ~3u;
        off_ += padded < left() ? padded : left();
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
    if (error != 0) return false;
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
    if (!listsStoreService(names) || !sameStoreService("nbtstoredebug")) return 4;
    if (!sameStoreService("F861B20A-C7B1-4CF3-8908-59B049A1B8D0")) return 5;
    if (sameStoreService("HFP") || sameStoreService("00001101-0000-1000-8000-00805F9B34FB")) return 6;
    std::vector<uint8_t> payload;
    const char* uuid = "F861B20A-C7B1-4CF3-8908-59B049A1B8D0";
    const char* mac = "AA:BB:CC:DD:EE:FF";
    uint32_t macLen = uint32_t(strlen(mac)) + 1, uuidLen = uint32_t(strlen(uuid)) + 1;
    uint32_t words[] = {0, macLen};
    for (int w = 0; w < 2; ++w) {
        payload.push_back(uint8_t(words[w])); payload.push_back(uint8_t(words[w] >> 8));
        payload.push_back(uint8_t(words[w] >> 16)); payload.push_back(uint8_t(words[w] >> 24));
        if (w == 1) {
            payload.insert(payload.end(), mac, mac + macLen);
            while (payload.size() & 3) payload.push_back(0xab);
        }
    }
    payload.push_back(1); payload.push_back(0); payload.push_back(0); payload.push_back(0);
    payload.push_back(uint8_t(uuidLen)); payload.push_back(uint8_t(uuidLen >> 8));
    payload.push_back(uint8_t(uuidLen >> 16)); payload.push_back(uint8_t(uuidLen >> 24));
    payload.insert(payload.end(), uuid, uuid + uuidLen);
    std::string address;
    std::vector<std::string> listed;
    if (!parseServiceNames(&payload[0], uint32_t(payload.size()), &address, &listed)) return 7;
    if (address != "AA:BB:CC:DD:EE:FF" || matchingService(listed) != "F861B20A-C7B1-4CF3-8908-59B049A1B8D0") return 8;
    if (serviceToDial(listed, 2, 1, 100) != listed[0]) return 9;
    std::vector<std::string> missing(17, "GATT");
    if (serviceToDial(missing, 1, 100, 100) != kStoreServiceName) return 10;
    if (!serviceToDial(missing, 1, 99, 100).empty()) return 11;
    if (!serviceToDial(missing, 0, 100, 100).empty() ||
        !serviceToDial(missing, 2, 100, 100).empty()) return 12;
    return 0;
}

}  // namespace npm_companion
#endif
