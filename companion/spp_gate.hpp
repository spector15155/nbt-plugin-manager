// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
#ifndef NBTPM_COMPANION_SPP_GATE_HPP
#define NBTPM_COMPANION_SPP_GATE_HPP

#include <errno.h>
#include <string>

namespace npm_companion {

// Every phone-opened serial link on this head unit is the same node. The media
// process opens that node and consumes the first bytes unless something in front
// of the path refuses it. ENOENT tells the opener to continue to the next server.
// EACCES stops that open. An empty program name is never refused.
inline std::string sppProgramBase(const std::string& path) {
    std::string::size_type slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

inline int sppGateAnswer(const std::string& program) {
    if (program == "NBTMediaMainApp") return EACCES;
    return ENOENT;
}

// Attaches in front of /dev/btspp0 on the head unit. This process does not set
// the self flag, so its own lookups of the path reach the stack's node.
class SppGate {
public:
    SppGate();
    ~SppGate();
    bool attach(const char* path, std::string* error);
    void detach();

private:
    struct Impl;
    Impl* impl_;
    SppGate(const SppGate&);
    SppGate& operator=(const SppGate&);
};

}  // namespace npm_companion
#endif
