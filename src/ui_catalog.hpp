// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_UI_CATALOG_HPP
#define NBTPM_UI_CATALOG_HPP
#include "engine.hpp"
#include <map>
#ifdef __QNX__
#include <spawn.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
extern char** environ;
#endif
namespace npm { namespace uicatalog {
// Keep native package ownership separate from the legacy plan/perform registry.
// Its manifest controls are the same as those of an adopted plugin on the wire.
enum { MaxRows=32, MaxFrame=16384, NativePackage=5 };
struct Row {
    std::string id, version;
    unsigned source, enabled, autostart, kind;
    Row():version("unknown"),source(0),enabled(2),autostart(2),kind(0){}
};
struct Catalog { std::vector<Row> rows; unsigned omitted; Catalog():omitted(0){} };
inline bool thirdPartyId(const std::string& id) {
    return token(id) && id.size()<=40 && (id=="NbtAad" ||
        (id.size()>3 && id.substr(0,3)=="Npm" && id.substr(0,10)!="NpmManager" &&
         id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")==std::string::npos));
}
inline bool programId(const std::string& id){
    return token(id) && id.size()<=64 && !thirdPartyId(id) && id.find("NpmManager")!=0 &&
           id!="." && id!=".." && id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-")==std::string::npos;
}
inline bool visible(const Row& row){
    if(row.kind==2)return row.source==1 && row.enabled==2 && row.autostart==2 && programId(row.id);
    return (row.source==0 || row.source==2) && thirdPartyId(row.id) && (row.kind==0 || row.kind==3 || row.kind==4 || row.kind==NativePackage);}
inline std::string adoptFileName(const std::string& id){need(thirdPartyId(id),"PM028","Unsafe plugin id");return std::string("adopted-")+id;}
inline bool adopted(const SettingsRoot& settings,const std::string& id){
    std::string path=settings.file(adoptFileName(id));if(!exists(path))return false;
    std::istringstream in(read(path,128));std::string magic,got,extra;
    return bool(in>>magic>>got) && magic=="NBTPM-ADOPT-1" && got==id && !(in>>extra);
}
inline void adoptExisting(SettingsRoot& settings,Row& row){
    need(row.kind==0 && visible(row),"PM028","Only an unmanaged plugin can be adopted");
    atomicText(settings.file(adoptFileName(row.id)),"NBTPM-ADOPT-1\n"+row.id+"\n");
    row.kind=4;
}
// Display only. No XML entities, scripts, image paths or native plugin code are evaluated.
inline unsigned startup(const std::string& xml) {
    if(xml.find("<!")!=std::string::npos)return 2;
    const std::string open="<autoStart>",close="</autoStart>";
    size_t at=xml.find(open);if(at==std::string::npos || xml.find(open,at+open.size())!=std::string::npos)return 2;
    size_t end=xml.find(close,at+open.size());if(end==std::string::npos)return 2;
    std::string value=xml.substr(at+open.size(),end-at-open.size());
    size_t first=value.find_first_not_of(" \r\n\t"),last=value.find_last_not_of(" \r\n\t");
    if(first==std::string::npos)return 2;
    value=value.substr(first,last-first+1);
    return value=="yes"?1:value=="no"?0:2;
}
inline std::string manifestVersion(const std::string& xml) {
    if(xml.find("<!")!=std::string::npos)return "unknown";
    const std::string open="<version>",close="</version>";
    size_t at=xml.find(open),end=xml.find(close);
    if(at==std::string::npos || end==std::string::npos || end<at+open.size() ||
       xml.find(open,at+open.size())!=std::string::npos ||
       xml.find(close,end+close.size())!=std::string::npos)return "unknown";
    std::string value=xml.substr(at+open.size(),end-at-open.size());
    size_t first=value.find_first_not_of(" \r\n\t"),last=value.find_last_not_of(" \r\n\t");
    if(first==std::string::npos)return "unknown";
    value=value.substr(first,last-first+1);
    return value.size()<=64 && token(value) && value.find("last-run.")!=0?value:"unknown";
}
// Package ids and HMI folder names need not match. Index the exact
// manifest placements recorded by commitNbtpkg once per inventory.
typedef std::map<std::string,std::string> PackageVersions;
inline PackageVersions packageVersions(const Layout& l,Catalog* programs=0){
    PackageVersions versions;
    try{
        const std::string dir=l.settings()+"/nbtpkg-registry";
        if(!exists(dir))return versions;
        path(dir);
        std::vector<std::string> files=entries(dir);
        for(size_t i=0;i<files.size();++i)try{
            if(files[i].size()!=16 || files[i].find_first_not_of("0123456789abcdef")!=std::string::npos)continue;
            std::string file=dir+"/"+files[i];path(file);
            struct stat st=regular(file,65536);
            if(st.st_uid!=geteuid() || (st.st_mode&0077) || st.st_nlink!=1)continue;
            std::istringstream input(read(file,65536));
            std::string magic,id,version,digest,op,dest;
            if(!std::getline(input,magic) || magic!="NBTPM-NBTPKG-1" || !std::getline(input,id) ||
               id.empty() || id.size()>64 || shaBytes(id).substr(0,16)!=files[i] ||
               !std::getline(input,version) || version.size()>40 || !token(version) || version=="0.0.0" ||
               !std::getline(input,digest) || !hex(digest) || !std::getline(input,op) || op.size()!=32 ||
               op.find_first_not_of("0123456789abcdef")!=std::string::npos)continue;
            bool hasManifest=false,hasProgram=false,validProgram=true;
            while(std::getline(input,dest)){
                if(dest.compare(0,7,"${app}/")==0){
                    std::string name=dest.substr(7);
                    if(!token(name) || name=="." || name==".." || name.find('/')!=std::string::npos){validProgram=false;continue;}
                    std::string binary=l.aa+"/"+name;
                    if(!exists(binary)){validProgram=false;continue;}
                    path(binary);
                    struct stat executable=regular(binary,32*1024*1024);
                    if(executable.st_uid!=geteuid() || executable.st_nlink!=1 || !(executable.st_mode&0100) ||
                       (executable.st_mode&07022))validProgram=false;
                    hasProgram=true;
                    continue;
                }
                if(dest.compare(0,11,"${plugins}/") && dest.compare(0,15,"${var_plugins}/"))continue;
                hasManifest=true;
                if(!versions.insert(std::make_pair(dest,version)).second)versions[dest]="unknown";
            }
            if(programs && !hasManifest && hasProgram && validProgram && programId(id)){
                Row row;row.id=id;row.version=version;row.kind=2;row.source=1;
                if(programs->rows.size()<MaxRows)programs->rows.push_back(row);else ++programs->omitted;
            }
        }catch(const std::exception&){}
    }catch(const std::exception&){}
    return versions;
}
inline std::string versionLabel(const Row& row) {
    if(row.version.compare(0,9,"last-run.")==0)return "Last run: "+row.version.substr(9);
    return row.version=="unknown"?"Version unavailable":"Version: "+row.version;
}
inline std::string pluginRoot(unsigned source){
    need(source==0 || source==2,"PM028","Plugin root is not configurable");
    return source==0?"/fs/sda0/opt/hmi/ID5/data/ro/Plugins":"/fs/sda1/opt/hmi/data/ID5/Plugins";
}
inline std::string liveManifest(const Layout& layout,unsigned source,const std::string& id){
    need(thirdPartyId(id),"PM028","Unsafe plugin id");
    return layout.root+pluginRoot(source)+"/"+id+"/"+id+".manifest";
}
inline std::string parkedManifest(const Layout& layout,unsigned source,const std::string& id){
    need(thirdPartyId(id),"PM028","Unsafe plugin id");
    if(source==0 && exists(layout.state+"/registry/"+id))return layout.state+"/disabled/"+id+".manifest";
    // Stay on the plugin volume. /var is a different filesystem, so rename would fail.
    return layout.root+pluginRoot(source)+"/"+id+"/"+id+".manifest.disabled";
}
inline void remountApplication(const Layout& layout,bool rw){
#ifdef __QNX__
    char* args[]={(char*)"/bin/mount",rw?(char*)"-uw":(char*)"-ur",(char*)"/fs/sda0",0};
    char* env[]={(char*)"PATH=/proc/boot:/bin:/usr/bin:/sbin:/usr/sbin",
        (char*)"LD_LIBRARY_PATH=/boot/lib:/lib:/usr/lib:/fs/sda0/opt/sys/lib",(char*)"LC_ALL=C",0};
    pid_t child;
    int rc=posix_spawn(&child,args[0],0,0,args,env);
    if(rc!=0)throw Error("PM028",std::string("Cannot launch mount: ")+strerror(rc));
    int result=0;
    pid_t got;
    do{got=waitpid(child,&result,0);}while(got<0 && errno==EINTR);
    int waitError=got<0?errno:0;
    struct statvfs flags;
    need(statvfs((layout.root+"/fs/sda0").c_str(),&flags)==0,"PM028","Cannot inspect /fs/sda0 mount flags");
    if(bool(flags.f_flag&ST_RDONLY)==!rw)return;
    std::ostringstream reason;
    reason<<"/fs/sda0 stayed "<<(rw?"read-only":"writable")<<" (mount";
    if(got==child && WIFEXITED(result))reason<<" exit "<<WEXITSTATUS(result);
    else if(waitError)reason<<" wait errno "<<waitError;
    reason<<")";
    throw Error("PM028",reason.str());
#else
    (void)layout;(void)rw;
#endif
}
struct AppWrite {
    const Layout& layout; bool armed;
    explicit AppWrite(const Layout& l,bool needed):layout(l),armed(false){
        if(!needed)return;
        try{remountApplication(layout,true);armed=true;}
        catch(...){try{remountApplication(layout,false);}catch(...){}throw;}
    }
    ~AppWrite(){if(armed){try{remountApplication(layout,false);}catch(...){}}}
    void release(){if(armed){remountApplication(layout,false);armed=false;}}
};
inline std::string rewriteAutostart(const std::string& xml,bool on){
    need(startup(xml)<2,"PM028","Autostart value is ambiguous");
    const std::string open="<autoStart>",close="</autoStart>";
    size_t at=xml.find(open),end=xml.find(close,at);
    need(at!=std::string::npos && end!=std::string::npos,"PM028","Autostart tag missing");
    std::string next=xml.substr(0,at)+open+(on?"yes":"no")+close+xml.substr(end+close.size());
    need(startup(next)==(on?1u:0u),"PM028","Autostart rewrite failed");
    return next;
}
inline void writeManifest(const std::string& path,const std::string& data,mode_t mode,uid_t uid,gid_t gid){
    std::string temp=path+".nbtpm-new";
    if(exists(temp)) need(unlink(temp.c_str())==0,"PM028","Cannot clear manifest scratch file");
    bool published=false;
    try{
        writeNew(temp,data,0600,uid,gid);
        int fd=open(temp.c_str(),O_RDONLY);need(fd>=0,"PM028","Cannot reopen manifest scratch file");
        bool meta=setMetadata(fd,mode,uid,gid);close(fd);
        need(meta,"PM028","Cannot restore manifest permissions");
        need(fileRename(temp,path)==0,"PM028","Cannot publish plugin manifest");
        published=true;
    }catch(...){if(!published)unlink(temp.c_str());throw;}
}
inline void setAutostart(Layout& layout,Row& row,bool on){
    need(visible(row) && row.autostart<2,"PM028","Autostart cannot be changed");
    std::string live=liveManifest(layout,row.source,row.id),parked=parkedManifest(layout,row.source,row.id);
    bool liveNow=exists(live);std::string path=liveNow?live:parked;
    need(exists(path),"PM028","Plugin manifest is missing");
    npm::path(path);
    struct stat was=regular(path,16384);
    std::string xml=read(path,16384);
    if(startup(xml)==(on?1u:0u)){row.autostart=on?1:0;return;}
    std::string next=rewriteAutostart(xml,on);
    AppWrite volume(layout,row.source==0);
    writeManifest(path,next,was.st_mode&07777,was.st_uid,was.st_gid);
    row.autostart=startup(read(path,16384));row.enabled=liveNow?1:0;
    need(row.autostart==(on?1u:0u),"PM028","Autostart did not stick");
    volume.release();
}
// This argument is passed directly to the parent-bound helper as one argv entry.
inline std::string autostartArgument(const Row& row,bool on){
    return std::string(row.source==0?"0/":"2/")+row.id+(on?"/on":"/off");
}
inline std::string changeAutostart(Layout& layout,const std::string& argument){
    size_t slash=argument.find('/',2);
    need(argument.size()>=6 && slash!=std::string::npos && argument[1]=='/' &&
         (argument[0]=='0'||argument[0]=='2'),"PM028","Invalid autostart selection");
    Row row;
    row.source=argument[0]=='0'?0:2;
    row.id=argument.substr(2,slash-2);
    std::string mode=argument.substr(slash+1);
    need(visible(row) && (mode=="on" || mode=="off"),"PM028","Invalid autostart selection");
    std::string live=liveManifest(layout,row.source,row.id);
    std::string manifest=exists(live)?live:parkedManifest(layout,row.source,row.id);
    path(manifest);regular(manifest,16384);
    row.autostart=startup(read(manifest,16384));
    setAutostart(layout,row,mode=="on");
    return "NBTPM-PLUGIN-AUTOSTART-1 "+autostartArgument(row,row.autostart==1)+"\n";
}
// Files stay where they are. The HMI request is PluginLoad or PluginUnload for this id at the RO location.
inline void requireLoadTarget(const Layout& layout,const Row& row){
    need(visible(row) && row.enabled<2,"PM028","Enabled state cannot be changed");
    need(row.source==0,"PM028","PluginLoad uses the RO plugin location");
    std::string live=liveManifest(layout,row.source,row.id);
    need(exists(live),"PM028","Plugin manifest is missing");
    path(live);regular(live,16384);
}
inline Catalog collect(const Layout& layout) {
    bool settingsReady=false;try{layout.settings();settingsReady=true;}catch(const std::exception&){}
    const char* roots[]={"/fs/sda0/opt/hmi/ID5/data/ro/Plugins","/fs/sda0/opt/hmi/ID5/data/ro/PluginsCoded",
        "/fs/sda1/opt/hmi/data/ID5/Plugins","/fs/sda1/opt/hmi/data/ID5/PluginsCoded"};
    Catalog out;
    const PackageVersions versions=packageVersions(layout,&out);
    for(unsigned source=0;source<4;++source){
        if(source%2)continue; // Factory PluginsCoded trees never enter the user catalog.
        std::vector<std::string> folders=entries(layout.root+roots[source]);
        for(size_t i=0;i<folders.size();++i){
            const std::string id=folders[i],folder=layout.root+roots[source]+std::string("/")+id;
            if(!thirdPartyId(id))continue; // Self and unclassified namespaces are not configurable plugins.
            try {
                need(token(id),"PM028","Unsafe inventory name");path(folder);struct stat directory;
                need(lstat(folder.c_str(),&directory)==0 && S_ISDIR(directory.st_mode),"PM028","Not a plugin directory");
                std::string manifest=folder+"/"+id+".manifest";
                bool live=exists(manifest);std::string recordPath=layout.state+"/registry/"+id;
                Row row;row.id=id;row.source=source;
                if(row.kind==0 && source==0 && exists(recordPath)){
                    try{
                        struct stat s=regular(recordPath,16384);
                        need(s.st_uid==geteuid() && !(s.st_mode&0077) && s.st_nlink==1,"PM028","Untrusted registry record");
                        Record r=record(layout,id);row.kind=3;row.version=r.package.version;
                        if(!r.enabled && !live){manifest=layout.state+"/disabled/"+id+".manifest";row.enabled=0;}
                    }catch(const std::exception&){row.kind=0;row.version="unknown";}
                }
                if(row.kind==0 && settingsReady){try{if(adopted(layout.settingsRoot,id))row.kind=4;}catch(const std::exception&){}}
                if(!live){std::string parked=parkedManifest(layout,source,id);if(exists(parked)){manifest=parked;row.enabled=0;}}
                if(!exists(manifest)){++out.omitted;continue;}
                path(manifest);regular(manifest,16384);
                std::string xml=read(manifest,16384);
                row.autostart=startup(xml);
                std::string dest=std::string(source==0?"${plugins}/":"${var_plugins}/")+id+"/"+id+".manifest";
                PackageVersions::const_iterator pkg=versions.find(dest);
                if(pkg!=versions.end() && pkg->second!="unknown"){
                    row.version=pkg->second;
                    if(row.kind!=3)row.kind=NativePackage;
                }
                if(row.version=="unknown" || row.version=="0.0.0")row.version=manifestVersion(xml);
                if(row.version=="0.0.0")row.version="unknown";
                if(live)row.enabled=1;
                if(out.rows.size()==MaxRows){++out.omitted;continue;}
                out.rows.push_back(row);
            } catch(const std::exception&) {++out.omitted;}
        }
    }
    return out;
}
inline bool requestId(const std::string& id){return id.size()==32 && id.find_first_not_of("0123456789abcdef")==std::string::npos;}
inline std::string encode(const Catalog& catalog,unsigned session,const std::string& request) {
    need(session>0 && requestId(request) && catalog.rows.size()<=MaxRows,"PM028","Invalid UI snapshot");
    std::ostringstream out;out<<"NBTPM-UI-CATALOG-2\n"<<session<<" "<<request<<" "<<catalog.rows.size()<<" "<<catalog.omitted<<"\n";
    for(size_t i=0;i<catalog.rows.size();++i){const Row& r=catalog.rows[i];
        need(visible(r) && token(r.version) && r.enabled<3 && r.autostart<3,"PM028","Invalid or protected UI row");
        out<<r.source<<" "<<r.id<<" "<<r.enabled<<" "<<r.autostart<<" "<<r.kind<<" "<<r.version<<"\n";
    }
    out<<"END-NBTPM-UI-CATALOG\n";need(out.str().size()<=MaxFrame,"PM028","UI snapshot too large");return out.str();
}
inline Catalog decode(const std::string& raw,unsigned session,const std::string& request) {
    need(raw.size()<=MaxFrame,"PM028","UI snapshot too large");
    std::istringstream in(raw);std::string magic,extra,actualRequest;unsigned actual=0,count=0;Catalog out;
    need(bool(in>>magic>>actual>>actualRequest>>count>>out.omitted) && magic=="NBTPM-UI-CATALOG-2" && actual==session && session>0 &&
         requestId(request) && actualRequest==request && count<=MaxRows && out.omitted<=4096,
         "PM028","Invalid or stale UI snapshot");
    std::vector<std::string> keys;
    for(unsigned i=0;i<count;++i){Row r;
        need(bool(in>>r.source>>r.id>>r.enabled>>r.autostart>>r.kind>>r.version) && token(r.id) && token(r.version) &&
             visible(r) && r.enabled<3 && r.autostart<3,"PM028","Invalid or protected UI row");
        std::ostringstream key;key<<r.source<<":"<<r.id;
        need(std::find(keys.begin(),keys.end(),key.str())==keys.end(),"PM028","Duplicate UI row");keys.push_back(key.str());out.rows.push_back(r);
    }
    need(bool(in>>magic) && magic=="END-NBTPM-UI-CATALOG" && !(in>>extra),"PM028","Incomplete UI snapshot");return out;
}
inline const char* name(const Row& r){return r.id=="NbtAad"?"Android Auto":r.id.c_str();}
inline unsigned icon(const Row& r){return r.id=="NbtAad"?55002:55003;}
inline std::string summary(const Row& r){
    if(r.kind==2)return "Installed program | "+versionLabel(r);
    return std::string(r.kind==4?"Adopted":(r.kind==3 || r.kind==NativePackage)?"Managed plugin":"Not managed")+
        " | "+(r.enabled==1?"Enabled":r.enabled==0?"Disabled":"State unknown")+" | "+versionLabel(r);
}
inline const char* note(const Row& r){return r.enabled==2||r.autostart==2?"This setting cannot be read, so it stays locked.":
    "Enabled sends PluginLoad or PluginUnload. Plugin files stay in place.";}
} }
#endif
