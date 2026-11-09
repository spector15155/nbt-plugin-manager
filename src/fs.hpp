// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
// Filesystem primitives adapted from this workspace's USB updater; standalone copy.
#ifndef NBTPM_FS_HPP
#define NBTPM_FS_HPP
#include <openssl/sha.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#include <algorithm>
namespace npm {
const unsigned long MAX_FILE = 32UL * 1024 * 1024;
struct Error : std::runtime_error {
    std::string code;
    Error(const std::string& c, const std::string& s) : std::runtime_error(c + ": " + s), code(c) {}
    virtual ~Error() throw() {}
};
inline void need(bool ok, const char* code, const std::string& why) { if (!ok) throw Error(code, why); }
inline bool exists(const std::string& p) {
    struct stat s; if (lstat(p.c_str(), &s) == 0) return true;
    need(errno == ENOENT, "PM003", "Cannot inspect " + p); return false;
}
// Fault controls do not exist in target binaries. Match operation and destination substring.
inline bool ioFault(const char* op, const std::string& p) {
#ifdef NBTPM_HOST
    const char* kind = getenv("NBTPM_FAIL"); const char* match = getenv("NBTPM_FAIL_PATH");
    if (kind && !strcmp(kind, op) && (!match || p.find(match) != std::string::npos)) {
        static unsigned hits = 0; ++hits;
        const char* nth = getenv("NBTPM_FAIL_NTH");
        if (hits >= (nth ? (unsigned)atoi(nth) : 1U)) { errno = ENOSPC; return true; }
    }
#else
    (void)op; (void)p;
#endif
    return false;
}
inline ssize_t fileWrite(int fd, const void* data, size_t size, const std::string& p) {
    if (ioFault("write", p)) return -1;
    if (ioFault("partial-write", p)) {
        static bool prefixWritten = false;
        if (prefixWritten) return -1;
        prefixWritten = true; size = 1;
    }
    if (ioFault("short-write", p) && size > 1) size = 1;
    return ::write(fd, data, size);
}
inline ssize_t fileRead(int fd, void* data, size_t size, const std::string& p) {
    if (ioFault("source-read", p)) { errno = ENODEV; return -1; }
    return ::read(fd, data, size);
}
inline int fileSync(int fd, const std::string& p) { return ioFault("fsync", p) ? -1 : fsync(fd); }
inline int fileRename(const std::string& from, const std::string& to) {
    return ioFault("rename", from) ? -1 : rename(from.c_str(), to.c_str());
}
inline bool setMetadata(int fd, mode_t mode, uid_t uid, gid_t gid) {
    struct stat s;
    // Ownership first: chown may clear mode bits.
    if (fstat(fd, &s) != 0) return false;
    if ((s.st_uid != uid || s.st_gid != gid) && fchown(fd, uid, gid) != 0) return false;
    return fchmod(fd, mode) == 0 && fstat(fd, &s) == 0 &&
        s.st_uid == uid && s.st_gid == gid && (s.st_mode & 07777) == mode;
}
inline bool token(const std::string& s) {
    return !s.empty() && s.size() <= 64 && s != "." && s != ".." &&
        s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") == std::string::npos;
}
inline bool hex(const std::string& s) { return s.size() == 64 && s.find_first_not_of("0123456789abcdef") == std::string::npos; }
inline struct stat regular(const std::string& p, unsigned long limit = MAX_FILE) {
    struct stat s;
    need(lstat(p.c_str(), &s) == 0 && S_ISREG(s.st_mode) && s.st_size > 0 &&
         (unsigned long long)s.st_size <= limit, "PM003", "Expected bounded regular file: " + p);
    return s;
}
// Walk every existing component. No symlink, '.' or '..' is permitted in any input path.
inline void path(const std::string& p, bool parentsOnly = false) {
    need(!p.empty() && p[0] == '/' && p.find("//") == std::string::npos, "PM003", "Expected absolute path");
    size_t end = 1;
    while (end <= p.size()) {
        size_t next = p.find('/', end); if (next == std::string::npos) next = p.size();
        std::string component = p.substr(end, next - end);
        need(token(component), "PM003", "Unsafe path component");
        std::string current = p.substr(0, next);
        struct stat s;
        if (lstat(current.c_str(), &s) == 0) {
            need(!S_ISLNK(s.st_mode), "PM003", "Symlink rejected: " + current);
            if (next != p.size() || parentsOnly) need(S_ISDIR(s.st_mode), "PM003", "Not a directory: " + current);
        } else need(errno == ENOENT, "PM003", "Cannot inspect path: " + current);
        if (next == p.size()) break;
        end = next + 1;
    }
}
inline void mkdirs(const std::string& p) {
    path(p, true);
    for (size_t i = 1; i <= p.size(); ++i) if (i == p.size() || p[i] == '/') {
        std::string sub = p.substr(0, i);
        if (mkdir(sub.c_str(), 0755) != 0) need(errno == EEXIST, "PM010", "Cannot create " + sub);
    }
}
inline std::string parent(const std::string& p) { return p.substr(0, p.rfind('/')); }
inline std::string shaBytes(const std::string& data) {
    unsigned char out[32]; SHA256((const unsigned char*)data.data(), data.size(), out);
    char h[65]; for (unsigned i = 0; i < 32; ++i) sprintf(h + 2*i, "%02x", out[i]); return h;
}
inline std::string sha(const std::string& p, unsigned long limit = MAX_FILE) {
    path(p); regular(p, limit);
    FILE* f = fopen(p.c_str(), "rb"); need(f != NULL, "PM010", "Cannot read " + p);
    SHA256_CTX c; SHA256_Init(&c); unsigned char buf[16384], out[32]; size_t n; unsigned long total = 0;
    while ((n = fread(buf, 1, sizeof(buf), f)) != 0) {
        total += (unsigned long)n;
        if (total > limit) { fclose(f); throw Error("PM003", "File grew"); }
        SHA256_Update(&c, buf, n);
    }
    bool ok = !ferror(f); fclose(f); need(ok, "PM010", "Read failed"); SHA256_Final(out, &c);
    char h[65]; for (unsigned i = 0; i < 32; ++i) sprintf(h + 2*i, "%02x", out[i]); return h;
}
inline std::string read(const std::string& p, unsigned long max = 16384) {
    path(p); regular(p, max);
    FILE* f = fopen(p.c_str(), "rb"); need(f != NULL, "PM010", "Cannot read " + p);
    std::string out; char buffer[4096]; size_t n;
    while ((n = fread(buffer, 1, sizeof(buffer), f)) != 0) {
        if (out.size() + n > max) { fclose(f); throw Error("PM003", "Input grew beyond limit"); }
        out.append(buffer, n);
    }
    bool ok = !ferror(f); fclose(f); need(ok, "PM010", "Read failed"); return out;
}
inline void writeNew(const std::string& p, const std::string& data, mode_t mode = 0600,
                     uid_t uid = geteuid(), gid_t gid = getegid()) {
    path(p); int fd = open(p.c_str(), O_WRONLY | O_CREAT | O_EXCL, mode);
    need(fd >= 0, "PM010", "Cannot create " + p);
    size_t pos = 0; bool ok = true;
    while (pos < data.size()) {
        ssize_t n = fileWrite(fd, data.data() + pos, data.size() - pos, p);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { ok = false; break; } pos += (size_t)n;
    }
    if (!setMetadata(fd, mode, uid, gid) || fileSync(fd, p) != 0) ok = false;
    if (close(fd) != 0) ok = false;
    need(ok, "PM010", "Cannot persist " + p);
}
inline void atomicText(const std::string& p, const std::string& data) {
    path(p); std::string temp = p + ".writing";
    if (exists(temp)) need(unlink(temp.c_str()) == 0, "PM010", "Cannot clear scratch file");
    writeNew(temp, data);
    need(rename(temp.c_str(), p.c_str()) == 0, "PM010", "Cannot rename " + p); sync();
}
inline void copyFile(const std::string& from, const std::string& to, mode_t mode,
                     uid_t uid = geteuid(), gid_t gid = getegid()) {
    path(from); path(to); regular(from);
    int input = open(from.c_str(), O_RDONLY); need(input >= 0, "PM010", "Cannot open " + from);
    int output = open(to.c_str(), O_WRONLY | O_CREAT | O_EXCL, mode);
    if (output < 0) { close(input); throw Error("PM010", "Cannot create " + to); }
    char buf[16384]; ssize_t n; bool ok = true; unsigned long total = 0;
    while (ok && (n = fileRead(input, buf, sizeof(buf), from)) != 0) {
        if (n < 0) { if (errno == EINTR) continue; ok = false; break; }
        total += (unsigned long)n; if (total > MAX_FILE) { ok = false; break; }
        ssize_t pos = 0;
        while (pos < n) {
            ssize_t w = fileWrite(output, buf + pos, n - pos, to);
            if (w < 0 && errno == EINTR) continue;
            if (w <= 0) { ok = false; break; } pos += w;
        }
    }
    if (!setMetadata(output, mode, uid, gid) || fileSync(output, to) != 0) ok = false;
    if (close(output) != 0) ok = false;
    close(input); need(ok, "PM010", "Copy failed");
}
inline std::vector<std::string> entries(const std::string& folder) {
    path(folder); std::vector<std::string> out;
    DIR* d = opendir(folder.c_str()); if (!d) { need(errno == ENOENT, "PM010", "Cannot list " + folder); return out; }
    struct dirent* e; while ((e = readdir(d))) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) {
        need(out.size() < 512, "PM012", "Too many entries"); out.push_back(e->d_name);
    }
    closedir(d); std::sort(out.begin(), out.end()); return out;
}
}
#endif
