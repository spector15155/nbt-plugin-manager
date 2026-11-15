// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_QNX_PROCESS_HPP
#define NBTPM_QNX_PROCESS_HPP
#include "process_modules.hpp"
#include <sys/procfs.h>
#include <sys/mman.h>
#include <devctl.h>
#include <stddef.h>
namespace npm {
class QnxProcess {
    int fd;unsigned debugFailures;
    QnxProcess(const QnxProcess&);QnxProcess& operator=(const QnxProcess&);
    bool debug(unsigned command,uint64_t address,std::string& path){
        struct Packet {procfs_debuginfo info;char extra[modules::MaxPath+1];} packet;
        memset(&packet,0xff,sizeof(packet));packet.info.vaddr=address;
        int rc=devctl(fd,command,&packet,sizeof(packet),0);
        if(rc!=EOK){if(debugFailures++<4)fprintf(stderr,"procfs debug query: command=%u address=%llu result=%d errno=%d\n",command,(unsigned long long)address,rc,errno);return false;}
        const char* begin=reinterpret_cast<const char*>(&packet)+offsetof(procfs_debuginfo,path);
        size_t available=sizeof(packet)-offsetof(procfs_debuginfo,path);const char* end=static_cast<const char*>(memchr(begin,0,available));
        if(!end || size_t(end-begin)>modules::MaxPath){if(debugFailures++<4)fprintf(stderr,"procfs debug query: unterminated or overlong name at address=%llu\n",(unsigned long long)address);return false;}
        path.assign(begin,end);bool valid=modules::safeName(path);
        if(!valid && debugFailures++<4)fprintf(stderr,"procfs debug query: empty or non-ASCII name at address=%llu\n",(unsigned long long)address);
        return valid;
    }
public:
    explicit QnxProcess(unsigned pid):fd(-1),debugFailures(0){char path[64];snprintf(path,sizeof(path),"/proc/%u/as",pid);fd=open(path,O_RDONLY|O_NONBLOCK);if(fd<0)fprintf(stderr,"procfs read-only open failed: pid=%u errno=%d\n",pid,errno);need(fd>=0,"PM029","Cannot open HMI procfs read-only");}
    ~QnxProcess(){if(fd>=0)close(fd);}
    modules::Identity identity(){procfs_info info;memset(&info,0,sizeof(info));need(devctl(fd,DCMD_PROC_INFO,&info,sizeof(info),0)==EOK,"PM029","Cannot read process identity");
        modules::Identity result;result.pid=unsigned(info.pid);result.started=info.start_time;result.base=info.base_address;return result;}
    std::string executable(){std::string path;need(debug(DCMD_PROC_MAPDEBUG_BASE,0,path),"PM029","Cannot identify process executable");return path;}
    std::vector<modules::Segment> maps(){
        std::vector<procfs_mapinfo> raw(modules::MaxMaps);memset(&raw[0],0,raw.size()*sizeof(raw[0]));int count=0;
        int rc=devctl(fd,DCMD_PROC_MAPINFO,&raw[0],raw.size()*sizeof(raw[0]),&count);
        if(rc!=EOK || count<=0 || count>modules::MaxMaps)fprintf(stderr,"procfs map query: result=%d count=%d capacity=%u errno=%d\n",rc,count,unsigned(raw.size()),errno);
        need(rc==EOK && count>0 && count<=modules::MaxMaps,
             "PM029","Process mappings unavailable or exceed diagnostic limit");
        std::vector<modules::Segment> result;
        for(int i=0;i<count;++i){const procfs_mapinfo& m=raw[i];modules::Segment s;s.address=m.vaddr;s.size=m.size;s.offset=m.offset;s.device=m.dev;s.inode=m.ino;s.flags=m.flags;s.elf=(m.flags&MAP_ELF)!=0;result.push_back(s);}return result;
    }
    bool name(uint64_t address,std::string& path){return debug(DCMD_PROC_MAPDEBUG,address,path);}
};
}
#endif
