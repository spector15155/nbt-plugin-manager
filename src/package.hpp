// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_PACKAGE_HPP
#define NBTPM_PACKAGE_HPP
#include "fs.hpp"
namespace npm {
struct File { std::string name, hash; unsigned long size; };
struct Package { std::string id, version, firmware, type; std::vector<File> files; };
inline void validId(const std::string& id) {
    need(token(id) && id.size() <= 40 && (id == "NbtAad" || (id.size() > 3 && id.substr(0,3) == "Npm" &&
         id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") == std::string::npos)),
         "PM001", "Only NbtAad and the Npm* third-party namespace are managed");
    need(id != "NpmManager", "PM008", "Manager self-modification is blocked");
}
inline std::vector<std::string> names(const std::string& id) {
    validId(id); std::vector<std::string> n;
    if (id == "NbtAad") n.push_back("nbt-aad");
    n.push_back("lib" + id + ".so"); n.push_back(id + ".manifest"); n.push_back(id + ".xml");
    n.push_back(id + "_ALL_Texts.zip"); n.push_back(id + "_ALL_Images.zip"); return n;
}
inline unsigned long version(const std::string& s) {
    unsigned a, b, c; char tail;
    need(sscanf(s.c_str(), "%u.%u.%u%c", &a, &b, &c, &tail) == 3 && a < 1000 && b < 1000 && c < 1000 &&
         s.find_first_not_of("0123456789.") == std::string::npos, "PM014", "Version must be numeric major.minor.patch (0..999)");
    return a * 1000000UL + b * 1000UL + c;
}
inline std::string encode(const Package& p) {
    std::ostringstream o; o << "NBTPM-PACKAGE-1\n" << p.id << " " << p.version << " " << p.type << "\n"
        << p.firmware << "\nrequires 0\n";
    for (unsigned i = 0; i < p.files.size(); ++i) o << p.files[i].hash << " " << p.files[i].size << " " << p.files[i].name << "\n";
    return o.str();
}
inline Package decode(const std::string& data) {
    need(data.size() <= 16384, "PM003", "Manifest too large");
    std::istringstream in(data); std::string magic, dependencyTag, count; Package p;
    need(bool(in >> magic >> p.id >> p.version >> p.type >> p.firmware >> dependencyTag >> count), "PM003", "Truncated manifest");
    need(magic == "NBTPM-PACKAGE-1", "PM003", "Unsupported package format"); validId(p.id); version(p.version);
    need(p.type == (p.id == "NbtAad" ? "android-auto" : "pluginapp"), "PM005", "Unsupported plugin type or adapter");
    need(hex(p.firmware), "PM002", "Exact firmware fingerprint required");
    need(dependencyTag == "requires" && count == "0", "PM006", "Dependencies are not implemented");
    std::vector<std::string> expected = names(p.id);
    unsigned long total = 0;
    for (unsigned i = 0; i < expected.size(); ++i) {
        File f; std::string size;
        need(bool(in >> f.hash >> size >> f.name) && f.name == expected[i] && hex(f.hash) && !size.empty() &&
             size.size() < 10 && size.find_first_not_of("0123456789") == std::string::npos, "PM003", "Invalid file entry");
        f.size = strtoul(size.c_str(), NULL, 10);
        need(f.size > 0 && f.size <= MAX_FILE, "PM012", "File exceeds 32 MiB"); total += f.size; p.files.push_back(f);
    }
    need(total <= 128UL * 1024 * 1024, "PM012", "Package exceeds 128 MiB");
    std::string extra; need(!(in >> extra), "PM005", "Extra files/hooks are unsupported"); return p;
}
inline void verifyFile(const std::string& path, const File& f) {
    need((unsigned long)regular(path).st_size == f.size && sha(path) == f.hash, "PM004", "Hash/size mismatch: " + f.name);
}
inline Package loadPackage(const std::string& dir) {
    path(dir, true); Package p = decode(read(dir + "/package.npm"));
    std::vector<std::string> found = entries(dir), expected = names(p.id); expected.push_back("package.npm");
    std::sort(expected.begin(), expected.end()); need(found == expected, "PM005", "Package contains unexpected files/directories");
    for (unsigned i = 0; i < p.files.size(); ++i) {
        std::string file = dir + "/" + p.files[i].name; verifyFile(file, p.files[i]);
        bool executable = p.files[i].name == "nbt-aad", library = p.files[i].name == "lib" + p.id + ".so";
        if (executable || library) {
            unsigned char h[20]; FILE* f = fopen(file.c_str(), "rb"); need(f != NULL, "PM010", "Cannot read ELF");
            size_t n = fread(h, 1, sizeof(h), f); fclose(f);
            need(n == 20 && !memcmp(h, "\177ELF\1\1\1", 7) && h[18] == 40 && h[19] == 0 &&
                h[17] == 0 && h[16] == (executable ? 2 : 3), "PM002", "Expected QNX ARM ELF32 LE executable/library");
        }
    }
    return p;
}
}
#endif
