// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_ENGINE_HPP
#define NBTPM_ENGINE_HPP
#include "package.hpp"
#include "settings.hpp"
namespace npm {
struct Layout {
    std::string root, state, plugins, aa;
    mutable SettingsRoot settingsRoot;
    explicit Layout(const std::string& r = "") : root(r), state(r + "/fs/sda0/opt/nbtpm"),
        plugins(r + "/fs/sda0/opt/hmi/ID5/data/ro/Plugins"), aa(r + "/fs/sda0/opt/aa"),
        settingsRoot(r) {}
    std::string settings() const { return settingsRoot.base(); }
    std::string configPath() const { return settingsRoot.file("device.conf"); }
    std::string registry(const std::string& id) const { validId(id); return state + "/registry/" + id; }
    std::string history(const std::string& id) const { validId(id); return state + "/history/" + id; }
    std::vector<std::string> slots(const std::string& id) const {
        std::vector<std::string> n = names(id), out;
        for (unsigned i = 0; i < n.size(); ++i) out.push_back(n[i] == "nbt-aad" ? aa + "/nbt-aad" : plugins + "/" + id + "/" + n[i]);
        out.push_back(state + "/disabled/" + id + ".manifest");
        out.push_back(registry(id)); out.push_back(history(id)); return out;
    }
};
struct Record { bool enabled; Package package; };
inline Record record(const Layout& l, const std::string& id) {
    std::string data = read(l.registry(id)); size_t line = data.find('\n');
    need(line != std::string::npos && (data.substr(0,line) == "enabled" || data.substr(0,line) == "disabled"), "PM009", "Invalid registry record");
    Record r; r.enabled = data.substr(0,line) == "enabled"; r.package = decode(data.substr(line + 1));
    need(r.package.id == id, "PM009", "Registry identity mismatch"); return r;
}
inline std::string deviceFingerprint(const Layout& l) {
    // All three exact binaries matter; a marketing name such as ID6 is not an ABI guarantee.
    const char* files[] = { "/fs/sda0/opt/hmi/ID5/bin/HmiMain3D",
        "/fs/sda0/opt/hmi/ID5/lib/libAppFramework.A.so", "/fs/sda0/opt/hmi/ID5/lib/libCoreFramework.A.so" };
    std::string hashes;
    for (unsigned i = 0; i < 3; ++i) hashes += sha(l.root + files[i], 128UL * 1024 * 1024) + "\n";
    return shaBytes(hashes);
}
// The profile field identifies one Store installation and its journals. Older
// kits initialized it from the then-current firmware. Never compare a persisted
// identity to a later firmware build when starting or updating the Store.
inline std::string storeJournalIdentity(const Layout& l) {
    const std::string file=l.configPath();
    if (!exists(file)) return deviceFingerprint(l);
    path(file);
    struct stat st=regular(file,4096);
    need(st.st_uid==geteuid() && !(st.st_mode&0022) && st.st_nlink==1,"PM002","Unsafe Store profile");
    std::string raw=read(file,4096),magic,id,mode;
    std::istringstream input(raw);
    need(bool(input>>magic>>id>>mode) && hex(id) &&
         raw=="NBTPM-DEVICE-1 "+id+" deny-local-packages\n","PM002","Invalid Store profile");
    return id;
}
inline std::string policy(const Layout& l) {
    need(exists(l.configPath()), "PM002", "Device profile missing; inventory only");
    std::istringstream in(read(l.configPath())); std::string magic, fingerprint, local, extra;
    need(bool(in >> magic >> fingerprint >> local) && magic == "NBTPM-DEVICE-1" && hex(fingerprint) && !(in >> extra), "PM002", "Invalid device profile");
    need(local == "allow-local-packages", "PM007", "Local unsigned packages are disabled; review device profile first");
#ifdef __QNX__
    struct stat s = regular(l.configPath()); need(s.st_uid == 0 && !(s.st_mode & 0022), "PM007", "Profile must be root-owned, not group/world writable");
#endif
    need(deviceFingerprint(l) == fingerprint, "PM002", "Device firmware differs from approved profile"); return fingerprint;
}
inline std::string imageHash(const std::vector<std::string>& slots, unsigned count) {
    std::string s;
    for (unsigned i = 0; i < count; ++i) {
        path(slots[i]);
        if (exists(slots[i])) { struct stat st = regular(slots[i]); std::ostringstream o;
            o << (st.st_mode & 07777) << ":" << st.st_uid << ":" << st.st_gid;
            s += sha(slots[i]) + ":" + o.str() + "\n"; }
        else s += "absent\n";
    }
    return shaBytes(s);
}
inline void checkOwned(const Layout& l, const Record& r) {
    std::vector<std::string> slots = l.slots(r.package.id);
    for (unsigned i = 0; i < r.package.files.size(); ++i) {
        const File& f = r.package.files[i]; bool manifest = f.name == r.package.id + ".manifest";
        std::string dest = manifest && !r.enabled ? slots[r.package.files.size()] : slots[i];
        verifyFile(dest, f);
        if (manifest) need(!exists(r.enabled ? slots[r.package.files.size()] : slots[i]), "PM009", "Duplicate active/disabled manifest");
    }
    std::vector<std::string> files = entries(l.plugins + "/" + r.package.id), allowed;
    for (unsigned i = 0; i < r.package.files.size(); ++i) {
        std::string name = r.package.files[i].name;
        if (name != "nbt-aad" && (r.enabled || name != r.package.id + ".manifest")) allowed.push_back(name);
    }
    std::sort(allowed.begin(), allowed.end());
    need(files == allowed, "PM009", "Plugin folder changed outside the manager; reconcile manually");
}
struct Image {
    bool present; std::string source, text, expected; mode_t mode; uid_t uid; gid_t gid;
    Image() : present(false), mode(0644), uid(geteuid()), gid(getegid()) {}
};
inline Image fromFile(const std::string& p) {
    Image i; i.present = exists(p); if (i.present) { path(p); i.source = p; struct stat s = regular(p);
        need(!(s.st_mode & 07000) && s.st_nlink == 1, "PM003", "Special modes or hard links are unsupported: " + p);
        i.mode = s.st_mode & 0777; i.uid = s.st_uid; i.gid = s.st_gid; i.expected = sha(p); } return i;
}
inline Image fromText(const std::string& s) { Image i; i.present = true; i.text = s; i.expected = shaBytes(s); i.mode = 0600; return i; }
inline bool sameImage(const Image& a, const Image& b) {
    return a.present == b.present && (!a.present ||
        (a.expected == b.expected && a.mode == b.mode && a.uid == b.uid && a.gid == b.gid));
}
// Only recovery may inspect an empty live file. Package inputs and backups remain nonempty.
inline Image recoveryImage(const std::string& p) {
    path(p);
    if (!exists(p)) return Image();
    struct stat st;
    need(lstat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode) && st.st_nlink == 1 &&
         !(st.st_mode & 07000) && st.st_size >= 0 &&
         (unsigned long long)st.st_size <= MAX_FILE, "PM003", "Unsafe recovery destination: " + p);
    if (st.st_size != 0) return fromFile(p);
    Image i; i.present = true; i.source = p; i.mode = st.st_mode & 0777;
    i.uid = st.st_uid; i.gid = st.st_gid; i.expected = shaBytes(""); return i;
}
struct Snapshot { std::string id; std::vector<Image> images; std::vector<File> files; };
inline Snapshot snapshot(const Layout& l, const std::string& txn) {
    need(token(txn) && txn.substr(0,3) == "tx-", "PM011", "Invalid transaction reference");
    std::string dir = l.state + "/transactions/" + txn;
    std::istringstream in(read(dir + "/snapshot")); Snapshot s; std::string magic; unsigned count;
    need(bool(in >> magic >> s.id >> count) && magic == "NBTPM-SNAPSHOT-2", "PM011", "Invalid or legacy snapshot (ownership required)");
    std::vector<std::string> slots = l.slots(s.id); need(count == slots.size(), "PM011", "Incomplete snapshot");
    for (unsigned i = 0; i < count; ++i) {
        unsigned index, present, mode; unsigned long long uid, gid; File f;
        need(bool(in >> index >> present >> mode >> uid >> gid >> f.size >> f.hash) && index == i && present <= 1 && mode <= 0777 &&
             uid < (unsigned long long)(uid_t)-1 && gid < (unsigned long long)(gid_t)-1,
             "PM011", "Invalid snapshot entry");
        Image item; item.present = present != 0; item.mode = mode; item.uid = (uid_t)uid; item.gid = (gid_t)gid;
        if (present) {
            need(hex(f.hash) && f.size > 0 && f.size <= MAX_FILE, "PM011", "Invalid backup metadata");
            std::ostringstream name; name << dir << "/old-" << i; item.source = name.str(); f.name = item.source;
            verifyFile(item.source, f);
            item.expected = f.hash;
        } else need(f.hash == "-" && f.size == 0, "PM011", "Invalid absent entry");
        s.images.push_back(item); s.files.push_back(f);
    }
    std::string extra; need(!(in >> extra), "PM011", "Unexpected snapshot entries"); return s;
}
inline void restore(const Layout& l, const std::string& txn, int fault = -1) {
    Snapshot snap = snapshot(l, txn); std::vector<std::string> slots = l.slots(snap.id);
    // Reject unsafe destinations before changing any live file.
    for (unsigned i = 0; i < slots.size(); ++i) recoveryImage(slots[i]);
    for (unsigned i = 0; i < slots.size(); ++i) {
        path(slots[i]);
        if (!sameImage(recoveryImage(slots[i]), snap.images[i])) {
        if (snap.images[i].present) {
            mkdirs(parent(slots[i])); std::string tmp = slots[i] + ".npm-restore";
            path(tmp); if (exists(tmp)) need(unlink(tmp.c_str()) == 0, "PM010", "Cannot clear recovery scratch");
            const Image& im = snap.images[i];
            copyFile(im.source, tmp, im.mode, im.uid, im.gid); verifyFile(tmp, snap.files[i]);
            need(fileRename(tmp, slots[i]) == 0, "PM011", "Cannot restore file");
        } else if (exists(slots[i])) need(unlink(slots[i].c_str()) == 0, "PM011", "Cannot restore absence");
        }
#ifdef NBTPM_HOST
        if (fault == (int)i) _exit(89);
#else
        (void)fault;
#endif
    }
    sync(); need(unlink((l.state + "/pending").c_str()) == 0, "PM011", "Cannot clear pending transaction"); sync();
}
inline std::string reference(const std::string& file) {
    std::istringstream in(read(file, 128)); std::string v, extra;
    need(bool(in >> v) && token(v) && v.substr(0,3) == "tx-" && !(in >> extra), "PM011", "Invalid transaction reference"); return v;
}
struct Plan { std::string action, argument, id, token, summary; std::vector<Image> desired; };
inline Plan plan(const Layout& l, const std::string& action, const std::string& arg) {
    std::string firmware = policy(l);
    need(!exists(l.state + "/pending"), "PM011", "Recover pending transaction first");
    Plan p; p.action = action; p.argument = arg;
    Package incoming;
    if (action == "install") { incoming = loadPackage(arg); p.id = incoming.id; need(incoming.firmware == firmware, "PM002", "Package targets a different firmware"); }
    else { p.id = arg; validId(p.id); }
    std::vector<std::string> slots = l.slots(p.id);
    for (unsigned i = 0; i < slots.size(); ++i) p.desired.push_back(fromFile(slots[i]));
    unsigned n = names(p.id).size(); bool registered = exists(l.registry(p.id)); Record current;
    if (registered) { current = record(l, p.id); checkOwned(l, current); }
    if (action == "install") {
        if (registered) {
            need(current.package.firmware == firmware, "PM002", "Registered package has a different firmware profile");
            if (encode(current.package) == encode(incoming)) throw Error("PM015", "Already installed; backup unchanged");
            need(version(incoming.version) > version(current.package.version), "PM014", "Use rollback for downgrades; version must increase");
        } else {
            need(p.id != "NbtAad", "PM001", "Adopt the existing Android Auto installation first");
            for (unsigned i = 0; i <= n; ++i) need(!exists(slots[i]), "PM001", "Refusing to take over unmanaged files");
            need(entries(l.plugins + "/" + p.id).empty(), "PM001", "Existing plugin directory is unmanaged");
        }
        bool enabled = !registered || current.enabled;
        for (unsigned i = 0; i <= n; ++i) p.desired[i] = Image();
        for (unsigned i = 0; i < n; ++i) {
            bool manifest = incoming.files[i].name == p.id + ".manifest";
            unsigned slot = manifest && !enabled ? n : i;
            p.desired[slot] = fromFile(arg + "/" + incoming.files[i].name);
            p.desired[slot].expected = incoming.files[i].hash;
            p.desired[slot].mode = incoming.files[i].name == "nbt-aad" ? 0755 : 0644;
            // USB ownership is irrelevant. Preserve the installed owner, or use the manager's identity.
            Image owner = fromFile(slots[slot]);
            p.desired[slot].uid = owner.uid; p.desired[slot].gid = owner.gid;
        }
        p.desired[n + 1] = fromText(std::string(enabled ? "enabled\n" : "disabled\n") + encode(incoming));
        p.summary = p.id + ": install " + incoming.version;
    } else if (action == "adopt") {
        need(p.id == "NbtAad" && !registered, "PM001", "Only existing unregistered Android Auto can be adopted");
        Package adopted; adopted.id = p.id; adopted.type = "android-auto"; adopted.version = "0.0.0"; adopted.firmware = firmware;
        std::vector<std::string> ns = names(p.id);
        for (unsigned i = 0; i < n; ++i) { File f; f.name = ns[i]; f.size = (unsigned long)regular(slots[i]).st_size; f.hash = sha(slots[i]); adopted.files.push_back(f); }
        Record r; r.enabled = true; r.package = adopted; checkOwned(l, r);
        p.desired[n + 1] = fromText("enabled\n" + encode(adopted));
        p.summary = "NbtAad: adopt current files as baseline 0.0.0";
    } else if (action == "disable" || action == "enable" || action == "remove") {
        need(registered, "PM001", "Unmanaged plugins are read-only");
        if (action == "remove") { for (unsigned i = 0; i <= n + 1; ++i) p.desired[i] = Image(); }
        else {
            bool enable = action == "enable"; need(current.enabled != enable, "PM015", "Already in requested state");
            if (enable) need(current.package.firmware == firmware, "PM002", "Disabled package targets a different firmware");
            unsigned manifest = p.id == "NbtAad" ? 2 : 1;
            p.desired[enable ? manifest : n] = p.desired[enable ? n : manifest];
            p.desired[enable ? n : manifest] = Image();
            p.desired[n + 1] = fromText(std::string(enable ? "enabled\n" : "disabled\n") + encode(current.package));
        }
        p.summary = p.id + ": " + action + " (user settings retained)";
    } else if (action == "rollback") {
        need(exists(l.history(p.id)), "PM011", "No rollback snapshot");
        std::string tx = reference(l.history(p.id)); Snapshot snap = snapshot(l, tx);
        need(snap.id == p.id, "PM011", "Snapshot belongs to another package");
        if (snap.images[n + 1].present) {
            std::string oldRecord = read(snap.images[n + 1].source);
            size_t newline = oldRecord.find('\n');
            need(newline != std::string::npos && decode(oldRecord.substr(newline + 1)).firmware == firmware,
                 "PM002", "Rollback package targets a different firmware");
        }
        need(read(l.state + "/transactions/" + tx + "/after", 128) == imageHash(slots, slots.size() - 1) + "\n",
             "PM009", "Files changed since this transaction; refusing rollback");
        p.desired = snap.images; p.summary = p.id + ": restore previous transaction";
    } else throw Error("PM005", "Unsupported operation");
    std::string source;
    if (action == "install") source = encode(incoming);
    p.token = shaBytes(action + "\n" + arg + "\n" + firmware + "\n" + read(l.configPath()) +
                       imageHash(slots, slots.size()) + "\n" + source);
    return p;
}
inline void transact(const Layout& l, const Plan& p, int fault = -1) {
    std::vector<std::string> slots = l.slots(p.id);
    need(slots.size() == p.desired.size(), "PM011", "Invalid change set");
    unsigned long long required = 2UL * 1024 * 1024;
    for (unsigned i = 0; i < slots.size(); ++i) {
        path(slots[i]); if (exists(slots[i])) required += 2ULL * regular(slots[i]).st_size;
        if (p.desired[i].present) required += p.desired[i].source.empty() ? p.desired[i].text.size() : regular(p.desired[i].source).st_size;
    }
    std::string volume = l.root + "/fs/sda0"; struct statvfs space;
    need(!ioFault("space", volume) && statvfs(volume.c_str(), &space) == 0 && (unsigned long long)space.f_bavail * space.f_frsize >= required,
         "PM012", "Insufficient staging/backup/recovery space");
    mkdirs(l.state + "/transactions");
    std::string tx, dir;
    for (unsigned i = 0; i < 1000; ++i) {
        std::ostringstream s; s << "tx-" << time(NULL) << "-" << getpid() << "-" << i;
        dir = l.state + "/transactions/" + s.str();
        if (mkdir(dir.c_str(), 0700) == 0) { tx = s.str(); break; }
        need(errno == EEXIST, "PM010", "Cannot allocate transaction");
    }
    need(!tx.empty(), "PM010", "Cannot allocate unique transaction");
    std::vector<Image> desired = p.desired; desired.back() = fromText(tx + "\n");
    std::ostringstream meta; meta << "NBTPM-SNAPSHOT-2 " << p.id << " " << slots.size() << "\n";
    std::vector<std::string> staged(slots.size()), hashes(slots.size());
    std::vector<bool> changed(slots.size());
    struct stat device; need(stat(volume.c_str(), &device) == 0, "PM010", "Cannot stat application volume");
    for (unsigned i = 0; i < slots.size(); ++i) {
        mkdirs(parent(slots[i])); struct stat st;
        need(stat(parent(slots[i]).c_str(), &st) == 0 && st.st_dev == device.st_dev, "PM013", "All transaction paths must share a filesystem");
        std::ostringstream num; num << i;
        changed[i] = !sameImage(fromFile(slots[i]), desired[i]);
        if (exists(slots[i])) {
            st = regular(slots[i]); std::string before = sha(slots[i]);
            copyFile(slots[i], dir + "/old-" + num.str(), st.st_mode & 0777);
            need(sha(dir + "/old-" + num.str()) == before, "PM004", "Backup mismatch");
            meta << i << " 1 " << (st.st_mode & 0777) << " " << st.st_uid << " " << st.st_gid << " " << st.st_size << " " << before << "\n";
        } else meta << i << " 0 0 0 0 0 -\n";
        if (changed[i] && desired[i].present) {
            staged[i] = dir + "/new-" + num.str();
            hashes[i] = desired[i].expected;
            if (desired[i].source.empty()) writeNew(staged[i], desired[i].text, desired[i].mode, desired[i].uid, desired[i].gid);
            else copyFile(desired[i].source, staged[i], desired[i].mode, desired[i].uid, desired[i].gid);
            need(sha(staged[i]) == hashes[i], "PM004", "Staging mismatch");
        }
    }
    // Revalidate against the plan after staging, before any live file is changed.
    need(plan(l, p.action, p.argument).token == p.token, "PM009", "Source or installation changed during staging");
    writeNew(dir + "/snapshot", meta.str()); sync(); writeNew(l.state + "/pending", tx + "\n"); sync();
    try {
        for (unsigned i = 0; i < slots.size(); ++i) {
            need(fault != (int)i, "PM010", "Injected commit failure");
            if (changed[i]) {
            if (desired[i].present) {
                need(fileRename(staged[i], slots[i]) == 0, "PM010", "Commit rename failed");
                need(sha(slots[i]) == hashes[i], "PM004", "Installed hash mismatch");
            } else if (exists(slots[i])) need(unlink(slots[i].c_str()) == 0, "PM010", "Commit removal failed");
            }
#ifdef NBTPM_HOST
            if (fault == 100 + (int)i) _exit(88);
#endif
        }
        writeNew(dir + "/after", imageHash(slots, slots.size() - 1) + "\n"); sync();
        need(unlink((l.state + "/pending").c_str()) == 0, "PM011", "Cannot commit journal"); sync();
    } catch (const std::exception& primary) {
        try { restore(l, tx); }
        catch (const std::exception& recovery) { throw Error("PM011", std::string(primary.what()) + "; recovery failed: " + recovery.what()); }
        catch (...) { throw Error("PM011", std::string(primary.what()) + "; recovery failed: unknown exception"); }
        throw;
    } catch (...) { restore(l, tx); throw; }
}
inline void apply(const Layout& l, const std::string& action, const std::string& arg, const std::string& ticket, int fault = -1) {
    Plan p = plan(l, action, arg); need(hex(ticket) && ticket == p.token, "PM009", "Plan changed; review and confirm again"); transact(l, p, fault);
}
}
#endif
