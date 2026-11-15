// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_WRITABLE_HPP
#define NBTPM_WRITABLE_HPP
#include "fs.hpp"
namespace npm {
// The persistent marker is written before calling this function. Clear it only after RO succeeds.
template<class Mount, class Operation> void withWritable(Mount mount, Operation operation) {
    std::string primary;
    try { mount(true); operation(); }
    catch (const std::exception& e) { primary = e.what(); }
    catch (...) { primary = "Unknown mutation/remount exception"; }
    try { mount(false); mount.confirmReadOnly(); }
    catch (const std::exception& e) {
        throw Error("PM010", (primary.empty() ? "Operation finished" : primary) +
                    "; READ-ONLY RESTORE FAILED: " + e.what() + "; mutations remain blocked");
    }
    catch (...) { throw Error("PM010", primary + "; READ-ONLY RESTORE FAILED: unknown exception; mutations remain blocked"); }
    // Read-only confirmation is part of restoration, including when the operation already failed.
    if (!primary.empty()) throw Error("PM010", primary);
}
}
#endif
