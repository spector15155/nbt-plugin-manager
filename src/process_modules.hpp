// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_PROCESS_MODULES_HPP
#define NBTPM_PROCESS_MODULES_HPP
#include "fs.hpp"
#include <stdint.h>
namespace npm { namespace modules {
enum { MaxMaps=4096, MaxPath=512 };
struct Identity { unsigned pid;uint64_t started,base;Identity():pid(0),started(0),base(0){} };
struct Segment {
    uint64_t address,size,offset,device,inode;unsigned flags;bool elf;
    Segment():address(0),size(0),offset(0),device(0),inode(0),flags(0),elf(false){}
};
struct Snapshot {
    unsigned total,elf,resolved,unresolved,pathMatches,inodeMatches;std::string digest,storePath;
    Snapshot():total(0),elf(0),resolved(0),unresolved(0),pathMatches(0),inodeMatches(0){}
};
inline bool safeName(const std::string& value){
    if(value.empty() || value.size()>MaxPath)return false;
    for(size_t i=0;i<value.size();++i)if((unsigned char)value[i]<32 || (unsigned char)value[i]>126)return false;
    return true;
}
inline bool hmiName(const std::string& value){return safeName(value) && value.substr(value.rfind('/')==std::string::npos?0:value.rfind('/')+1)=="HmiMain3D";}
inline bool same(const Identity& a,const Identity& b){return a.pid && a.pid==b.pid && a.started && a.started==b.started && a.base==b.base;}
inline bool ordered(const Segment& a,const Segment& b){return a.address<b.address;}
// API implementations must perform only read-only process inspection.
template<class Api> Snapshot scan(Api& api,uint64_t storeDevice,uint64_t storeInode){
    std::vector<Segment> maps=api.maps();need(!maps.empty() && maps.size()<=MaxMaps,"PM029","Invalid process map count");
    std::sort(maps.begin(),maps.end(),ordered);Snapshot out;out.total=unsigned(maps.size());std::ostringstream canonical;
    for(size_t i=0;i<maps.size();++i){const Segment& s=maps[i];
        bool inodeMatch=storeInode && s.inode==storeInode && s.device==storeDevice;
        if(inodeMatch)++out.inodeMatches;
        if(!s.elf)continue;
        ++out.elf;
        need(s.size && s.address<=0xffffffffULL && s.size<=0x100000000ULL-s.address,"PM029","Invalid ELF mapping range");
        std::string name;bool resolved=api.name(s.address,name) && safeName(name);
        if(resolved)++out.resolved;else{++out.unresolved;name="unresolved";}
        bool pathMatch=resolved && name.find("NpmManager")!=std::string::npos;
        if(pathMatch){++out.pathMatches;if(out.storePath.empty())out.storePath=name;}
        canonical<<s.address<<":"<<s.size<<":"<<s.flags<<":"<<s.offset<<":"<<s.device<<":"<<s.inode<<":"<<name<<"\n";
    }
    out.digest=shaBytes(canonical.str());return out;
}
struct Observation { Identity before,after;Snapshot first,second;bool processStable,mapsStable;std::string executable,executableAfter;Observation():processStable(false),mapsStable(false){} };
template<class Api> Observation inspect(Api& api,unsigned pid,uint64_t device,uint64_t inode){
    Observation out;out.before=api.identity();out.executable=api.executable();
    need(out.before.pid==pid && out.before.started && hmiName(out.executable),"PM029","The selected process is not an identified HMI");
    out.first=scan(api,device,inode);out.second=scan(api,device,inode);out.after=api.identity();
    out.executableAfter=api.executable();out.processStable=same(out.before,out.after) && out.executableAfter==out.executable;
    out.mapsStable=out.first.elf && out.first.elf==out.second.elf && out.first.digest==out.second.digest;
    return out;
}
inline const char* presence(const Observation& o){
    if(o.first.pathMatches || o.first.inodeMatches || o.second.pathMatches || o.second.inodeMatches)return "present";
    if(o.processStable && o.mapsStable && !o.first.unresolved && !o.second.unresolved)return "not_observed";
    return "unknown";
}
inline void describe(const Observation& o,const char* phase){
    fprintf(stderr,"NBTPM-MODULE-CHECK-1 phase=%s pid=%u start_ns=%llu after_pid=%u after_start_ns=%llu process_stable=%u maps_stable=%u presence=%s\n",
        phase,o.before.pid,(unsigned long long)o.before.started,o.after.pid,(unsigned long long)o.after.started,o.processStable?1:0,o.mapsStable?1:0,presence(o));
    const Snapshot* snapshots[]={&o.first,&o.second};
    for(unsigned i=0;i<2;++i){const Snapshot& s=*snapshots[i];fprintf(stderr,"snapshot=%u maps=%u elf=%u resolved=%u unresolved=%u path_matches=%u inode_matches=%u digest=%s\n",
        i+1,s.total,s.elf,s.resolved,s.unresolved,s.pathMatches,s.inodeMatches,s.digest.c_str());}
    fprintf(stderr,"executable=%s after_executable=%s\n",o.executable.c_str(),o.executableAfter.c_str());
}
} }
#endif
