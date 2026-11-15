// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_VOLUME_HPP
#define NBTPM_VOLUME_HPP
#include "fs.hpp"
namespace npm {
struct VolumeFlags {
    bool operator()(const std::string& volume, unsigned long& flags) const {
        struct statvfs state;
        if (statvfs(volume.c_str(), &state) != 0) return false;
        flags = state.f_flag; return true;
    }
};
template<class Query> void requireVolumeMode(const std::string& volume, bool readOnly, Query query) {
    path(volume, true); unsigned long flags = 0;
    need(query(volume, flags), "PM010", "Cannot inspect application volume mount flags");
    need(bool(flags & ST_RDONLY) == readOnly, "PM010",
         readOnly ? "Application volume is not read-only" : "Application volume is still read-only");
}
inline void requireVolumeMode(const std::string& volume, bool readOnly) {
    requireVolumeMode(volume, readOnly, VolumeFlags());
}
#ifdef NBTPM_HOST
// Host mutations operate on temporary ordinary directories, never actual remounts.
struct FixtureVolumeFlags {
    bool readOnly;
    explicit FixtureVolumeFlags(bool ro) : readOnly(ro) {}
    bool operator()(const std::string& volume, unsigned long& flags) const {
        if (ioFault(readOnly ? "readonly-query" : "writable-query", volume)) return false;
        flags = readOnly ? ST_RDONLY : 0;
        if (ioFault(readOnly ? "readonly-writable" : "writable-readonly", volume)) flags ^= ST_RDONLY;
        return true;
    }
};
#endif
inline void confirmApplicationVolume(const std::string& volume, bool readOnly) {
#ifdef NBTPM_HOST
    requireVolumeMode(volume, readOnly, FixtureVolumeFlags(readOnly));
#else
    requireVolumeMode(volume, readOnly);
#endif
}
}
#endif
