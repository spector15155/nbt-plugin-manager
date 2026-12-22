// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
#ifndef NBTPM_COMPANION_CATALOG_ARCHIVE_HPP
#define NBTPM_COMPANION_CATALOG_ARCHIVE_HPP

#include "zip.hpp"
#include <ctype.h>

namespace npmcompanion {

enum CatalogAdapter { CatalogAndroidAuto, CatalogAaTileProgram };

struct CatalogArchiveResult {
    CatalogAdapter adapter;
    std::string releaseId, packageId, version;
    bool firmwareDeferred;
    bool requiresFirmwareBinding;
    bool requiresManifestNormalization;
    CatalogArchiveResult() : adapter(CatalogAndroidAuto), firmwareDeferred(true),
        requiresFirmwareBinding(true), requiresManifestNormalization(false) {}
};

struct CatalogFileRecord { std::string name, digest; unsigned long size; };

inline bool catalogHash(const std::string& h) { return h.size() == 64 && h.find_first_not_of("0123456789abcdef") == std::string::npos; }
inline bool catalogVersion(const std::string& v) {
    unsigned parts = 0; size_t begin = 0;
    while (begin < v.size()) {
        size_t end = v.find('.', begin); if (end == std::string::npos) end = v.size();
        std::string part = v.substr(begin, end - begin);
        if (part.empty() || part.size() > 3 || part.find_first_not_of("0123456789") != std::string::npos ||
            strtoul(part.c_str(), NULL, 10) > 999) return false;
        ++parts; begin = end + 1;
    }
    return parts == 3 && v[v.size() - 1] != '.';
}

inline std::vector<std::string> catalogLines(const std::string& text) {
    npm::need(!text.empty() && text[text.size() - 1] == '\n' && text.find('\r') == std::string::npos,
              "BT011", "package.npm must use canonical LF lines");
    std::vector<std::string> lines; size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find('\n', pos); npm::need(end != std::string::npos, "BT011", "Truncated package.npm");
        lines.push_back(text.substr(pos, end - pos)); pos = end + 1;
    }
    npm::need(!lines.empty(), "BT011", "package.npm terminator missing");
    for (size_t i = 0; i < lines.size(); ++i)
        npm::need(!lines[i].empty(), "BT011", "package.npm contains a blank record");
    return lines;
}

inline std::vector<std::string> catalogWords(const std::string& line) {
    std::istringstream in(line); std::vector<std::string> out; std::string word;
    while (in >> word) out.push_back(word);
    return out;
}

inline bool xmlTagValue(const std::string& xml, const std::string& tag, std::string& value) {
    const std::string open = "<" + tag + ">", close = "</" + tag + ">";
    size_t at = xml.find(open);
    if (at == std::string::npos || xml.find(open, at + open.size()) != std::string::npos) return false;
    size_t end = xml.find(close, at + open.size());
    if (end == std::string::npos || xml.find(close, end + close.size()) != std::string::npos) return false;
    value = xml.substr(at + open.size(), end - at - open.size());
    while (!value.empty() && isspace((unsigned char)value[0])) value.erase(value.begin());
    while (!value.empty() && isspace((unsigned char)value[value.size() - 1])) value.erase(value.size() - 1);
    return true;
}

inline bool elfArm32(const unsigned char* h, size_t n, unsigned type) {
    return h && n >= 52 && h[0] == 0x7f && h[1] == 'E' && h[2] == 'L' && h[3] == 'F' &&
        h[4] == 1 && h[5] == 1 && h[6] == 1 && h[16] == type && h[17] == 0 &&
        h[18] == 40 && h[19] == 0 && h[20] == 1 && h[21] == 0 && h[22] == 0 && h[23] == 0;
}

struct CatalogMemberSink {
    SHA256_CTX context;
    unsigned long total;
    std::string prefix;
    unsigned prefixLimit;
    CatalogMemberSink(unsigned prefixBytes = 0) : total(0), prefixLimit(prefixBytes) { SHA256_Init(&context); }
    void write(const void* bytes, unsigned size) {
        npm::need(size <= npm::MAX_FILE - total, "BT011", "Catalog member exceeds limit");
        SHA256_Update(&context, bytes, size); total += size;
        if (prefix.size() < prefixLimit) {
            unsigned keep = (unsigned)std::min((size_t)size, (size_t)prefixLimit - prefix.size());
            prefix.append((const char*)bytes, keep);
        }
    }
    std::string finish() {
        unsigned char digest[32]; SHA256_Final(digest, &context); char hex[65];
        for (unsigned i = 0; i != 32; ++i) sprintf(hex + i * 2, "%02x", digest[i]);
        hex[64] = 0; return hex;
    }
};

inline CatalogArchiveResult validateCatalogArchive(const std::string& archivePath,
                                                    const std::string& releaseId,
                                                    const std::string& releaseVersion,
                                                    unsigned long expectedAssetSize,
                                                    const std::string& expectedAssetSha256) {
    npm::need(releaseId == "aa" || releaseId == "aa-tile", "BT011", "Only reviewed aa and aa-tile catalog adapters are accepted");
    npm::need(catalogVersion(releaseVersion), "BT011", "Invalid catalog version");
    npm::need(catalogHash(expectedAssetSha256) && expectedAssetSize > 0 && expectedAssetSize <= MaxArchive,
              "BT011", "Missing or invalid release asset size/SHA-256 pin");
    struct stat outer = npm::regular(archivePath, MaxArchive);
    npm::need((unsigned long)outer.st_size == expectedAssetSize && npm::sha(archivePath, MaxArchive) == expectedAssetSha256,
              "BT011", "Release archive size or SHA-256 differs from catalog pin");

    FlatZip zip(archivePath);
    const std::string manifest = zip.text("package.npm", 16384);
    std::vector<std::string> lines = catalogLines(manifest);
    npm::need(lines.size() >= 5 && lines[0] == "NBTPM-PACKAGE-1" && lines[2] == "firmware deferred" && lines[3] == "requires 0",
              "BT011", "Unsupported package.npm or firmware policy");
    std::vector<std::string> identity = catalogWords(lines[1]);
    npm::need(identity.size() == 3 && catalogVersion(identity[1]) && identity[1] == releaseVersion,
              "BT011", "Package identity/version does not match release");

    CatalogArchiveResult result;
    result.releaseId = releaseId; result.version = releaseVersion; result.firmwareDeferred = true;
    result.requiresFirmwareBinding = true;
    std::vector<std::string> expected;
    if (releaseId == "aa") {
        npm::need(identity[0] == "NbtAad" && identity[2] == "android-auto", "BT011", "aa release must be the NbtAad android-auto package");
        result.adapter = CatalogAndroidAuto; result.packageId = "NbtAad";
        expected.push_back("nbt-aad"); expected.push_back("libNbtAad.so"); expected.push_back("NbtAad.manifest");
        expected.push_back("NbtAad.xml"); expected.push_back("NbtAad_ALL_Texts.zip"); expected.push_back("NbtAad_ALL_Images.zip");
    } else {
        npm::need(identity[0] == "aa-tile" && identity[2] == "program", "BT011", "aa-tile release must be the aa-tile program package");
        result.adapter = CatalogAaTileProgram; result.packageId = "aa-tile"; expected.push_back("aa-tile");
    }
    if (releaseId == "aa" && lines.size() == expected.size() + 5) expected.push_back("kombi-player");
    npm::need(lines.size() == expected.size() + 4, "BT011", "Package file record count is not exact");
    std::vector<CatalogFileRecord> records;
    unsigned long expanded = 0;
    for (size_t i = 0; i < expected.size(); ++i) {
        std::vector<std::string> row = catalogWords(lines[i + 4]);
        npm::need(row.size() == 3 && row[2] == expected[i] && catalogHash(row[0]) &&
            !row[1].empty() && row[1].size() <= 9 && row[1].find_first_not_of("0123456789") == std::string::npos,
            "BT011", "Invalid package file record");
        CatalogFileRecord record; record.name = row[2]; record.digest = row[0]; record.size = strtoul(row[1].c_str(), NULL, 10);
        npm::need(record.size > 0 && record.size <= npm::MAX_FILE && (row[1] == "0" || row[1][0] != '0'),
                  "BT011", "Catalog member size is invalid");
        expanded += record.size; npm::need(expanded <= 128UL * 1024 * 1024, "BT011", "Expanded catalog package too large");
        records.push_back(record);
    }
    npm::need(zip.entries().size() == records.size() + 1, "BT011", "Archive has missing or unexpected members");
    for (size_t i = 0; i < records.size(); ++i) {
        const CatalogFileRecord& record = records[i];
        const ZipEntry& entry = zip.entry(record.name);
        npm::need(entry.size == record.size, "BT011", "Catalog member size differs: " + record.name);
        unsigned prefixBytes = (record.name == "nbt-aad" || record.name == "kombi-player" || record.name == "aa-tile" || record.name == "libNbtAad.so") ? 52 :
            (record.name == "NbtAad.manifest" ? 1024 * 1024 : 0);
        CatalogMemberSink sink(prefixBytes); zip.stream(entry, sink);
        npm::need(sink.total == record.size && sink.finish() == record.digest, "BT011", "Catalog member SHA-256 differs: " + record.name);
        if (record.name == "nbt-aad" || record.name == "kombi-player" || record.name == "aa-tile")
            npm::need(elfArm32((const unsigned char*)sink.prefix.data(), sink.prefix.size(), 2), "BT011", "Program must be ARM ELF32 little-endian executable");
        else if (record.name == "libNbtAad.so")
            npm::need(elfArm32((const unsigned char*)sink.prefix.data(), sink.prefix.size(), 3), "BT011", "Plugin library must be ARM ELF32 little-endian shared object");
        else if (record.name == "NbtAad.manifest") {
            std::string v;
            npm::need(sink.total <= 1024 * 1024 && xmlTagValue(sink.prefix, "name", v) && v == "NbtAad",
                      "BT011", "NbtAad manifest identity is invalid");
            npm::need(xmlTagValue(sink.prefix, "type", v) && v == "App" &&
                      xmlTagValue(sink.prefix, "file", v) && v == "{pluginDir}/NbtAad" &&
                      xmlTagValue(sink.prefix, "DescFile", v) && v == "{pluginDir}/NbtAad.xml" &&
                      xmlTagValue(sink.prefix, "TextDBFile", v) && v == "{pluginDir}/NbtAad_ALL_Texts.zip" &&
                      xmlTagValue(sink.prefix, "ImageDBFile", v) && v == "{pluginDir}/NbtAad_ALL_Images.zip",
                      "BT011", "NbtAad manifest file paths are invalid");
            npm::need(xmlTagValue(sink.prefix, "autoStart", v) && (v == "yes" || v == "no"),
                      "BT011", "NbtAad manifest must have one yes/no autoStart setting");
            result.requiresManifestNormalization = v == "yes";
        }
    }
    npm::need(npm::sha(archivePath, MaxArchive) == expectedAssetSha256,
              "BT011", "Release archive changed while its members were being validated");
    return result;
}

} // namespace npmcompanion
#endif
