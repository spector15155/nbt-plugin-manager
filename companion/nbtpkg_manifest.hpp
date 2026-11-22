// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_COMPANION_NBTPKG_MANIFEST_HPP
#define NBTPM_COMPANION_NBTPKG_MANIFEST_HPP
#include "nbtpkg_json.hpp"
#include "nbtpkg_zip.hpp"
#include <set>
namespace npmcompanion {

struct NbtpkgContent { std::string path, digest; unsigned long size; };
struct NbtpkgPlacement { std::string archivePath, dest, mode; };
struct NbtpkgLink { std::string path, target; };
struct NbtpkgSerial { std::string name, program; };
struct NbtpkgPlan {
    std::string id, name, version, reboot;
    std::vector<NbtpkgContent> contents;
    std::vector<NbtpkgPlacement> placements;
    std::vector<NbtpkgLink> links;
    std::vector<NbtpkgSerial> serialServices;
    std::vector<std::string> logs;
    bool needsReboot;
    NbtpkgPlan():needsReboot(false){}
};

inline bool nbtpkgOwnDest(const std::string& dest){
    static const char* roots[]={"${app}/","${data}/","${plugins}/","${var_plugins}/"};
    for(unsigned i=0;i<4;++i){
        size_t n=strlen(roots[i]);
        if(dest.size()<=n || dest.compare(0,n,roots[i])!=0) continue;
        std::string rest=dest.substr(n);
        if(!rest.empty() && rest[rest.size()-1]=='/') rest.erase(rest.size()-1);
        return nbtpkgArchivePath(rest);
    }
    return false;
}

inline std::string jsonString(const JsonValue& v,const char* where){
    npm::need(v.kind==JsonValue::String,"BT011",std::string(where)+" must be a string");
    return v.text;
}
inline long long jsonNumber(const JsonValue& v,const char* where){
    npm::need(v.kind==JsonValue::Number,"BT011",std::string(where)+" must be a number");
    return v.number;
}

inline NbtpkgPlan parseNbtpkgManifest(const std::string& text){
    npm::need(!text.empty() && text.size()<=(1u<<20) && !(text.size()>=3 && (unsigned char)text[0]==0xef),"BT011","bad-manifest: size/BOM");
    JsonValue root=parseJson(text);
    npm::need(root.kind==JsonValue::Object,"BT011","manifest must be an object");
    const JsonValue* ver=root.get("manifestVersion");
    npm::need(ver && ver->kind==JsonValue::Number && ver->number==1,"BT011","unsupported-manifest");
    NbtpkgPlan plan;
    plan.id=jsonString(*root.get("id"),"id");
    plan.name=jsonString(*root.get("name"),"name");
    plan.version=jsonString(*root.get("version"),"version");
    npm::need(npm::token(plan.id) && plan.id.size()<=64 && npm::token(plan.version) && plan.version.size()<=40 && !plan.name.empty() && plan.name.size()<=80,"BT011","bad-manifest: identity");
    const JsonValue* contents=root.get("contents");
    npm::need(contents && contents->kind==JsonValue::Array && !contents->items.empty() && contents->items.size()<=256,"BT011","bad-manifest: contents");
    std::set<std::string> contentPaths;
    for(size_t i=0;i<contents->items.size();++i){
        const JsonValue& row=contents->items[i];
        npm::need(row.kind==JsonValue::Object,"BT011","bad-manifest: contents row");
        NbtpkgContent c;
        c.path=jsonString(*row.get("path"),"contents.path");
        c.size=(unsigned long)jsonNumber(*row.get("size"),"contents.size");
        c.digest=jsonString(*row.get("sha256"),"contents.sha256");
        for(size_t j=0;j<c.digest.size();++j) if(c.digest[j]>='A'&&c.digest[j]<='F') c.digest[j]=char(c.digest[j]-'A'+'a');
        npm::need(c.path!="manifest.json" && c.path!="manifest.sig" && nbtpkgArchivePath(c.path) && contentPaths.insert(c.path).second,"BT011","bad-manifest: contents path");
        npm::need(c.size>0 && c.size<=npm::MAX_FILE && npm::hex(c.digest),"BT011","bad-manifest: contents digest/size");
        plan.contents.push_back(c);
    }
    const JsonValue* install=root.get("install");
    JsonValue emptyInstall; emptyInstall.kind=JsonValue::Object;
    if(!install) install=&emptyInstall;
    npm::need(install->kind==JsonValue::Object,"BT011","bad-manifest: install");
    if(install->has("hooks")){
        const JsonValue* hooks=install->get("hooks");
        npm::need(hooks && hooks->kind==JsonValue::Object && hooks->fields.empty(),"BT011","runs-scripts: hooks are refused");
    }
    plan.reboot="none";
    if(install->has("reboot")){
        plan.reboot=jsonString(*install->get("reboot"),"reboot");
        npm::need(plan.reboot=="none" || plan.reboot=="hmi-restart" || plan.reboot=="required","BT011","unsupported-manifest: reboot");
    }
    plan.needsReboot=plan.reboot!="none";
    std::set<std::string> placed;
    const JsonValue* files=install->get("files");
    if(files){
        npm::need(files->kind==JsonValue::Array,"BT011","bad-manifest: files");
        for(size_t i=0;i<files->items.size();++i){
            const JsonValue& row=files->items[i];
            npm::need(row.kind==JsonValue::Object,"BT011","bad-manifest: file row");
            npm::need(!row.has("replaces") || (row.get("replaces")->kind==JsonValue::Array && row.get("replaces")->items.empty()),"BT011","modifies-system: replaces");
            if(row.has("config")){
                const JsonValue* cfg=row.get("config");
                npm::need(cfg->kind==JsonValue::Bool && !cfg->boolean,"BT011","unsupported-manifest: config");
            }
            std::string src=jsonString(*row.get("src"),"src");
            std::string dest=jsonString(*row.get("dest"),"dest");
            std::string mode=row.has("mode")?jsonString(*row.get("mode"),"mode"):"0644";
            npm::need(mode.size()==4 && mode[0]=='0' && mode.find_first_not_of("01234567",1)==std::string::npos,"BT011","bad-manifest: mode");
            bool folder=!src.empty() && src[src.size()-1]=='/';
            npm::need(folder==(!dest.empty() && dest[dest.size()-1]=='/'),"BT011","bad-manifest: folder/file mapping");
            if(folder){
                npm::need(nbtpkgOwnDest(dest),"BT011","modifies-system: destination");
                bool any=false;
                for(size_t c=0;c<plan.contents.size();++c){
                    if(plan.contents[c].path.compare(0,src.size(),src)!=0) continue;
                    any=true;
                    std::string target=dest+plan.contents[c].path.substr(src.size());
                    npm::need(placed.insert(target).second,"BT011","bad-manifest: duplicate dest");
                    NbtpkgPlacement p; p.archivePath=plan.contents[c].path; p.dest=target; p.mode=mode; plan.placements.push_back(p);
                }
                npm::need(any,"BT011","bad-manifest: empty folder");
            } else {
                npm::need(contentPaths.count(src),"BT011","bad-manifest: missing src");
                npm::need(nbtpkgOwnDest(dest),"BT011","modifies-system: destination");
                npm::need(placed.insert(dest).second,"BT011","bad-manifest: duplicate dest");
                NbtpkgPlacement p; p.archivePath=src; p.dest=dest; p.mode=mode; plan.placements.push_back(p);
            }
        }
    }
    const JsonValue* links=install->get("links");
    if(links){
        npm::need(links->kind==JsonValue::Array,"BT011","bad-manifest: links");
        for(size_t i=0;i<links->items.size();++i){
            const JsonValue& row=links->items[i];
            NbtpkgLink link;
            link.path=jsonString(*row.get("path"),"link.path");
            link.target=jsonString(*row.get("target"),"link.target");
            npm::need(nbtpkgOwnDest(link.path) && !link.target.empty() && link.target.size()<=255,"BT011","modifies-system: link");
            npm::need(placed.insert(link.path).second,"BT011","bad-manifest: duplicate link");
            plan.links.push_back(link);
        }
    }
    npm::need(!plan.placements.empty() || !plan.links.empty(),"BT011","bad-manifest: empty install plan");
    const JsonValue* services=install->get("serialServices");
    if(services){
        npm::need(services->kind==JsonValue::Array,"BT011","bad-manifest: serialServices");
        for(size_t i=0;i<services->items.size();++i){
            const JsonValue& row=services->items[i];
            NbtpkgSerial s;
            s.name=jsonString(*row.get("name"),"serial.name");
            s.program=jsonString(*row.get("program"),"serial.program");
            npm::need(npm::token(s.name) && s.name.size()<=32 && !s.program.empty() && s.program.size()<=64,"BT011","bad-manifest: serialServices");
            plan.serialServices.push_back(s);
        }
    }
    const JsonValue* logs=root.get("logs");
    if(logs){
        npm::need(logs->kind==JsonValue::Array,"BT011","bad-manifest: logs");
        for(size_t i=0;i<logs->items.size();++i){
            const JsonValue& row=logs->items[i];
            npm::need(row.kind==JsonValue::Object,"BT011","bad-manifest: log");
            std::string path=jsonString(*row.get("path"),"log.path");
            if(path.compare(0,10,"/dev/shmem/")==0 && path.size()<=120) plan.logs.push_back(path);
        }
    }
    return plan;
}

struct NbtpkgDigestSink {
    SHA256_CTX ctx; unsigned long total, limit;
    explicit NbtpkgDigestSink(unsigned long n):total(0),limit(n){ SHA256_Init(&ctx); }
    void write(const void* p,unsigned n){ npm::need(n<=limit-total,"BT011","member grew"); SHA256_Update(&ctx,p,n); total+=n; }
    std::string finish(){ unsigned char d[32]; SHA256_Final(d,&ctx); char hex[65]; for(unsigned i=0;i<32;++i) sprintf(hex+i*2,"%02x",d[i]); hex[64]=0; return hex; }
};

inline NbtpkgPlan validateNbtpkgArchive(const std::string& archivePath){
    NbtpkgZip zip(archivePath);
    std::string manifestText=zip.bytes("manifest.json",1u<<20);
    NbtpkgPlan plan=parseNbtpkgManifest(manifestText);
    std::set<std::string> members;
    for(size_t i=0;i<zip.entries().size();++i){
        const std::string& name=zip.entries()[i].name;
        if(name=="manifest.json" || name=="manifest.sig") continue;
        members.insert(name);
    }
    npm::need(members.size()==plan.contents.size(),"BT011","bad-archive: member count");
    for(size_t i=0;i<plan.contents.size();++i){
        const NbtpkgContent& c=plan.contents[i];
        npm::need(members.count(c.path),"BT011","bad-archive: missing "+c.path);
        const ZipEntry& e=zip.entry(c.path);
        npm::need(e.size==c.size,"BT011","bad-archive: size "+c.path);
        NbtpkgDigestSink sink(c.size);
        zip.stream(e,sink);
        npm::need(sink.total==c.size && sink.finish()==c.digest,"BT011","bad-archive: SHA-256 "+c.path);
    }
    return plan;
}

} // namespace
#endif
