// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
#ifndef NBTPM_COMPANION_INSTALL_RESULT_HPP
#define NBTPM_COMPANION_INSTALL_RESULT_HPP

#include "../src/fs.hpp"
#include "../src/store_install_pins.hpp"
#include <map>
#include <set>

namespace npmcompanion {

struct InstallResult {
    std::map<std::string, std::string> fields;
    std::string status, stage;
    bool freshInstall, filesInstalled;
    InstallResult() : freshInstall(false), filesInstalled(false) {}
};

inline void installRequire(bool ok, const char* reason) {
    npm::need(ok, "BT009", reason);
}

inline unsigned long installNumber(const std::string& value, unsigned long maximum) {
    installRequire(!value.empty() && value.size() <= 10 && value.find_first_not_of("0123456789") == std::string::npos &&
                   !(value.size() > 1 && value[0] == '0'), "Invalid install frame number");
    char* end = NULL;errno=0;unsigned long n = strtoul(value.c_str(), &end, 10);
    installRequire(errno!=ERANGE && end && *end == 0 && n <= maximum, "Install frame number exceeds bounds");
    return n;
}

inline long installSendResult(const std::string& value) {
    installRequire(value == "0" || (!value.empty() && value[0] == '-' && value.size() > 1 && value[1] >= '1' && value[1] <= '9') ||
                   (!value.empty() && value[0] >= '1' && value[0] <= '9'), "Invalid DSI send result");
    for (size_t i = value[0] == '-' ? 1 : 0; i < value.size(); ++i)
        installRequire(value[i] >= '0' && value[i] <= '9', "Invalid DSI send result");
    installRequire(value.size() <= 11, "DSI send result exceeds bounds");
    char* end = NULL;errno=0;long n = strtol(value.c_str(), &end, 10);
    installRequire(errno!=ERANGE && end && *end == 0 && n >= (-2147483647L - 1L) && n <= 2147483647L, "DSI send result exceeds bounds");
    return n;
}

inline std::vector<std::string> installFrameLines(const std::string& raw) {
    installRequire(raw.size() <= 16384 && !raw.empty() && raw[raw.size() - 1] == '\n' && raw.find('\r') == std::string::npos,
                   "Installer frame size or line endings are invalid");
    std::vector<std::string> lines; size_t pos = 0;
    while (pos < raw.size()) {
        size_t end = raw.find('\n', pos); installRequire(end != std::string::npos, "Truncated installer frame");
        lines.push_back(raw.substr(pos, end - pos)); pos = end + 1;
    }
    installRequire(!lines.empty() && !lines.back().empty(), "Empty installer frame line");
    return lines;
}

inline std::string installField(const std::vector<std::string>& lines, size_t& at, const char* key,
                                std::map<std::string, std::string>& fields) {
    installRequire(at < lines.size(), "Installer frame is missing a field");
    std::string prefix = std::string(key) + "=";
    installRequire(lines[at].compare(0, prefix.size(), prefix) == 0, "Installer frame fields are out of order");
    std::string value = lines[at++].substr(prefix.size());
    installRequire(fields.find(key) == fields.end(), "Duplicate installer frame field");
    fields[key] = value; return value;
}

inline bool installOneOf(const std::string& value, const char* const* values, size_t count) {
    for (size_t i = 0; i < count; ++i) if (value == values[i]) return true;
    return false;
}

inline InstallResult parseInstallResult(const std::string& raw) {
    std::vector<std::string> lines = installFrameLines(raw); size_t at = 0;
    installRequire(lines[at++] == "NBTPM-STORE-INSTALL-1", "Installer frame header differs");
    InstallResult result;
    const char* first[] = {"status","stage","attached","subscriptions","device_seen","device","comm_seen","comm",
        "registry_seen","last_id","last_type","last_capacity","last_size","last_cursor","last_error","targets"};
    for (size_t i = 0; i < sizeof(first)/sizeof(first[0]); ++i) installField(lines, at, first[i], result.fields);
    unsigned long targetCount = installNumber(result.fields["targets"], 16);
    std::set<std::string> targets; std::string sole;
    for (unsigned long i = 0; i < targetCount; ++i) {
        installRequire(at < lines.size() && lines[at].compare(0, 7, "target=") == 0, "Missing target row");
        std::string row = lines[at++].substr(7); size_t comma = row.find(',');
        installRequire(comma != std::string::npos && row.find(',', comma + 1) == std::string::npos, "Invalid target row");
        unsigned long address = installNumber(row.substr(0, comma), 65534);
        installNumber(row.substr(comma + 1), 254);
        installRequire(address > 0, "Invalid target address");
        sole = row.substr(0, comma);
        installRequire(targets.insert(sole + "," + row.substr(comma + 1)).second, "Duplicate target row");
    }
    const char* rest[] = {"registration_requests","registration_sequence","registration_send_rc","registration_seen",
        "registered_client","registered_device","unregister_requests","unregister_send_rc","most_messages_requested",
        "load_requests","load_send_rc","load_seen","load_operation","load_result","load_source","load_destination",
        "unload_requests","unload_send_rc","unload_seen","unload_operation","unload_result","unload_source",
        "unload_destination","trial_renewed","journal_written"};
    for (size_t i = 0; i < sizeof(rest)/sizeof(rest[0]); ++i) installField(lines, at, rest[i], result.fields);
    installField(lines, at, "kit_digest", result.fields);
    installField(lines, at, "fresh_install", result.fields);
    installField(lines, at, "files_installed", result.fields);
    installField(lines, at, "persistent_writes_requested", result.fields);
    installField(lines, at, "startup_approved", result.fields);
    installRequire(at + 1 == lines.size() && lines[at] == "END-NBTPM-STORE-INSTALL", "Unexpected installer frame fields or terminator");

    static const char* const statuses[] = {"complete","timeout","clock_failed","callback_mismatch","reattach_refused","detached",
        "invalid_data","invalid_registry","connection_returned","adapter_failed","invalid_registration","registration_refused",
        "registration_send_failed","unregister_send_failed","not_ready","load_refused","load_error","unexpected_payload",
        "load_send_failed","duplicate_reply","duplicate_registration","permission_denied","unload_error","unload_refused","unload_send_failed",
        "already_installed"};
    static const char* const stages[] = {"preflight","registered_preflight","pin_dsi","pin_most","dlopen","symbols","construct","attach",
        "notifications","attributes","register_client","registration_reply","unregister_client","info_subscribe","unload_permission",
        "unload_request","unload_reply","renew_trial","load_permission","load_request","load_reply"};
    result.status = result.fields["status"]; result.stage = result.fields["stage"];
    installRequire(installOneOf(result.status, statuses, sizeof(statuses)/sizeof(statuses[0])), "Unknown store install status");
    installRequire(installOneOf(result.stage, stages, sizeof(stages)/sizeof(stages[0])), "Unknown store install stage");
    installRequire(result.fields["kit_digest"] == npm::storeKitDigest, "Installer kit digest differs");
    installRequire(result.fields["fresh_install"] == "0" || result.fields["fresh_install"] == "1", "Invalid fresh-install declaration");
    installRequire(result.fields["files_installed"] == "0" || result.fields["files_installed"] == "1", "Invalid files-installed declaration");
    result.freshInstall = result.fields["fresh_install"] == "1";
    result.filesInstalled = result.fields["files_installed"] == "1";
    installRequire(result.fields["persistent_writes_requested"] == "1" && result.fields["startup_approved"] == "0",
                   "Invalid persistent-write/startup declaration");

    const char* const flags[] = {"attached","subscriptions","device_seen","comm_seen","registry_seen","registration_requests",
        "registration_seen","unregister_requests","load_requests","load_seen","unload_requests","unload_seen","trial_renewed","journal_written"};
    for (size_t i = 0; i < sizeof(flags)/sizeof(flags[0]); ++i) installNumber(result.fields[flags[i]], 1);
    const char* const bounded[] = {"device","registered_device","load_source","load_destination","unload_source","unload_destination"};
    for (size_t i = 0; i < sizeof(bounded)/sizeof(bounded[0]); ++i) installNumber(result.fields[bounded[i]], 65535);
    installNumber(result.fields["load_operation"], 255); installNumber(result.fields["load_result"], 255);
    installNumber(result.fields["unload_operation"], 255); installNumber(result.fields["unload_result"], 255);
    installNumber(result.fields["comm"], 0xffffffffUL); installNumber(result.fields["last_id"], 0xffffffffUL);
    installNumber(result.fields["last_type"], 0xffffffffUL); installNumber(result.fields["last_capacity"], 8192);
    installNumber(result.fields["last_size"], 0xffffffffUL); installNumber(result.fields["last_cursor"], 0xffffffffUL);
    installNumber(result.fields["last_error"], 0xffffffffUL); installNumber(result.fields["registration_sequence"], 0xffffffffUL);
    installNumber(result.fields["registered_client"], 0xffffffffUL);
    long regSend = installSendResult(result.fields["registration_send_rc"]);
    long unregisterSend = installSendResult(result.fields["unregister_send_rc"]);
    long loadSend = installSendResult(result.fields["load_send_rc"]);
    long unloadSend = installSendResult(result.fields["unload_send_rc"]);
    unsigned long loads = installNumber(result.fields["load_requests"], 1), unloads = installNumber(result.fields["unload_requests"], 1);
    unsigned long loadSeen = installNumber(result.fields["load_seen"], 1), unloadSeen = installNumber(result.fields["unload_seen"], 1);
    unsigned long trial = installNumber(result.fields["trial_renewed"], 1), journal = installNumber(result.fields["journal_written"], 1);
    installRequire(installNumber(result.fields["most_messages_requested"], 2) == loads + unloads && loadSeen <= loads && unloadSeen <= unloads,
                   "Invalid DSI request counts");
    installRequire(result.filesInstalled == (trial == 1), "File publication and trial declarations differ");
    if (loads == 1 && trial != 1) installRequire(false, "Load without renewed trial permission");
    bool unloadOk = unloads == 1 && unloadSend == 0 && unloadSeen == 1 &&
        result.fields["unload_operation"] == "13" && result.fields["unload_result"] == "0";
    if (!unloadOk && result.freshInstall)
        unloadOk = unloads == 1 && unloadSend == 0 && unloadSeen == 1 &&
            result.fields["unload_operation"] == "9" && result.fields["unload_result"] == "4";
    if (loads == 1 || trial == 1)
        installRequire(unloadOk && journal == 1, "Trial/load without a correlated unload and journal");
    if (loads + unloads > 0) {
        installRequire(targetCount == 1 && result.fields["registration_seen"] == "1" &&
            result.fields["registration_requests"] == "1" && regSend == 0 &&
            result.fields["registration_sequence"] == "1313885489" &&
            installNumber(result.fields["registered_client"], 0xffffffffUL) != 0xffffffffUL &&
            installNumber(result.fields["registered_device"], 65534) > 0 && journal == 1,
            "Unverified DSI registration or target baseline");
    }
    for (int i = 0; i < 2; ++i) {
        const char* prefix = i == 0 ? "load" : "unload";
        const char* seenKey = i == 0 ? "load_seen" : "unload_seen";
        if (result.fields[seenKey] == "1")
            installRequire(targetCount == 1 && result.fields[std::string(prefix) + "_source"] == sole &&
                result.fields[std::string(prefix) + "_destination"] == result.fields["registered_device"],
                "Uncorrelated PluginApp reply");
    }
    if (result.status == "complete") {
        installRequire(result.stage == "load_reply" && loads == 1 && loadSend == 0 && loadSeen == 1 && result.fields["load_operation"] == "13" &&
            result.fields["load_result"] == "0" && result.fields["unregister_requests"] == "1" && unregisterSend == 0 &&
            result.fields["comm"] == "1" && result.fields["attached"] == "1" && result.fields["subscriptions"] == "1" &&
            result.fields["device_seen"] == "1" && result.fields["comm_seen"] == "1" && result.fields["registry_seen"] == "1" &&
            result.fields["last_id"] == "2147483649" && result.fields["last_type"] == "512" &&
            result.fields["last_size"] == "35" && installNumber(result.fields["last_capacity"], 8192) >= 35 &&
            result.fields["last_cursor"] == "0" && result.fields["last_error"] == "0" && result.filesInstalled,
            "Incomplete or uncorrelated successful install declaration");
    } else if (result.status == "already_installed") {
        installRequire(result.stage == "registered_preflight" && !result.freshInstall && !result.filesInstalled && targetCount == 0 &&
            loads == 0 && unloads == 0 && loadSeen == 0 && unloadSeen == 0 && trial == 0 && journal == 0 &&
            result.fields["registration_requests"] == "0" && result.fields["registration_seen"] == "0" &&
            result.fields["registered_client"] == "4294967295" && result.fields["registered_device"] == "0" &&
            result.fields["unregister_requests"] == "0" && result.fields["most_messages_requested"] == "0" &&
            result.fields["registration_send_rc"] == "-999" && result.fields["unregister_send_rc"] == "-999" &&
            result.fields["load_send_rc"] == "-999" && result.fields["unload_send_rc"] == "-999" &&
            result.fields["unload_operation"] == "0" && result.fields["unload_result"] == "255" &&
            result.fields["load_operation"] == "0" && result.fields["load_result"] == "255" &&
            result.fields["attached"] == "0" && result.fields["subscriptions"] == "0" && result.fields["device_seen"] == "0" &&
            result.fields["comm_seen"] == "0" && result.fields["registry_seen"] == "0" && result.fields["comm"] == "0" &&
            result.fields["device"] == "0" && result.fields["last_id"] == "0" && result.fields["last_type"] == "0" &&
            result.fields["last_capacity"] == "0" && result.fields["last_size"] == "0" && result.fields["last_cursor"] == "0" &&
            result.fields["last_error"] == "0", "Already-installed result contains a stale action or invalid baseline");
    }
    return result;
}

} // namespace npmcompanion
#endif
