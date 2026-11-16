// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_UI_CATALOG_HPP
#define NBTPM_UI_CATALOG_HPP
#include "engine.hpp"
namespace npm { namespace uicatalog {
enum { MaxRows=32, MaxFrame=16384 };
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
inline bool visible(const Row& row){return (row.source==0 || row.source==2) && thirdPartyId(row.id) && (row.kind==0 || row.kind==3);}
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
inline Catalog collect(const Layout& layout) {
    const char* roots[]={"/fs/sda0/opt/hmi/ID5/data/ro/Plugins","/fs/sda0/opt/hmi/ID5/data/ro/PluginsCoded",
        "/fs/sda1/opt/hmi/data/ID5/Plugins","/fs/sda1/opt/hmi/data/ID5/PluginsCoded"};
    Catalog out;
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
                if(!exists(manifest)){++out.omitted;continue;}
                path(manifest);regular(manifest,16384);
                row.autostart=startup(read(manifest,16384));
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
    return std::string(r.kind==3?"Managed plugin":"Not managed")+
        " | "+(r.enabled==1?"Enabled":r.enabled==0?"Disabled":"State unknown")+" | Version: "+r.version;
}
inline const char* note(const Row& r){return r.autostart==2?"Autostart state unavailable. Settings are locked.":
    r.kind==0?"Management requires a supported adapter and explicit adoption.":"Startup verification and settings controls are not available in this UI build.";}
} }
#endif
