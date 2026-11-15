// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_RAM_PAYLOAD_HPP
#define NBTPM_RAM_PAYLOAD_HPP
#include "fs.hpp"
namespace npm {
// Only the installer's flat, privately claimed RAM objects use these rules.
// Installed files and settings retain the ordinary single-link policy.
inline bool privateRamStat(const struct stat& s,unsigned size){
    bool type=S_ISREG(s.st_mode);
#ifdef S_TYPEISSHM
    type=type || S_TYPEISSHM(&s);
#endif
    // RAM reference counts are diagnostic, not a disk hard-link policy. These
    // inputs are read-only; their exact bytes are bound to the operation/hash.
    return type && s.st_uid==geteuid() && (s.st_mode&07777)==0600 &&
        s.st_size>0 && (unsigned long long)s.st_size==size && size>0 && size<=1024*1024;
}
inline bool sameRamStat(const struct stat& a,const struct stat& b){
    return a.st_dev==b.st_dev && a.st_ino==b.st_ino && a.st_mode==b.st_mode && a.st_uid==b.st_uid &&
        a.st_gid==b.st_gid && a.st_size==b.st_size;
}
inline std::string ramMetadata(const std::string& p,const struct stat& s){
    std::ostringstream out;out<<"RAM metadata: "<<p<<" mode="<<std::oct<<(unsigned long)s.st_mode<<std::dec
        <<" uid="<<s.st_uid<<" euid="<<geteuid()<<" gid="<<s.st_gid<<" links="<<s.st_nlink<<" size="<<s.st_size
        <<" device="<<s.st_dev<<" inode="<<s.st_ino;return out.str();
}
inline std::string privateRamRead(const std::string& p,unsigned size){
    // A claim adds '.claim', which can exceed the general 64-byte token limit.
    // Its basename is generated below; never accept an arbitrary RAM path.
    std::string folder=parent(p),leaf=p.substr(p.rfind('/')+1);
    need(folder.size()>=10 && folder.substr(folder.size()-10)=="/dev/shmem" && leaf.size()>37 && leaf.substr(0,4)=="npm-" && leaf[36]=='-' &&
        leaf.substr(4,32).find_first_not_of("0123456789abcdef")==std::string::npos,"PM029","Not a fixed installer RAM path");
    std::string payload=leaf.substr(37);if(payload.size()>6 && payload.substr(payload.size()-6)==".claim")payload.resize(payload.size()-6);
    const char* allowed[]={"libNpmManager.so","NpmManager.manifest","NpmManager.xml","NpmManager_ALL_Texts.zip","NpmManager_ALL_Images.zip","nbtpm","nbtpm-inspect","nbtpm-boot-guard","bootstrap.npm"};
    bool known=false;for(unsigned i=0;i<9;++i)if(payload==allowed[i])known=true;
    need(known,"PM029","Unknown installer RAM payload name");
    path(folder,true);struct stat before;memset(&before,0,sizeof(before));
    need(lstat(p.c_str(),&before)==0,"PM029","Cannot inspect RAM payload: "+p);
    fprintf(stderr,"%s\n",ramMetadata(p,before).c_str());
    need(privateRamStat(before,size),"PM029",ramMetadata(p,before)+"; expected private root-owned RAM data and the pinned size");
    int flags=O_RDONLY|O_NONBLOCK;
#ifdef O_NOFOLLOW
    flags|=O_NOFOLLOW;
#endif
    int fd=open(p.c_str(),flags);need(fd>=0,"PM029","Cannot open private RAM object");
    std::string data;bool ok=true;struct stat opened,after,named;
    memset(&opened,0,sizeof(opened));memset(&after,0,sizeof(after));memset(&named,0,sizeof(named));
    if(fstat(fd,&opened)!=0 || !sameRamStat(before,opened) || !privateRamStat(opened,size)){ok=false;fprintf(stderr,"Opened %s\n",ramMetadata(p,opened).c_str());}
    char buf[8192];ssize_t count=0;
    while(ok && (count=fileRead(fd,buf,sizeof(buf),p))!=0){
        if(count<0 && errno==EINTR)continue;
        if(count<0 || (unsigned long)count>size-data.size()){ok=false;break;}data.append(buf,count);
    }
    if(fstat(fd,&after)!=0 || !sameRamStat(before,after) || data.size()!=size)ok=false;
    if(close(fd)!=0)ok=false;
    if(lstat(p.c_str(),&named)!=0 || !sameRamStat(before,named))ok=false;
    need(ok,"PM029","RAM object changed or read failed: "+p);return data;
}
inline std::string verifiedRamPayload(const std::string& root,const std::string& operation,
                                     const std::string& name,const std::string& digest,unsigned size){
    need(operation.size()==32 && operation.find_first_not_of("0123456789abcdef")==std::string::npos && token(name) && hex(digest),"PM029","Invalid RAM payload identity");
    const std::string ram=root+"/dev/shmem";path(ram,true);
    std::string file=ram+"/npm-"+operation+"-"+name;
    std::ostringstream claim;claim<<"NBTPM-PROBE-1 "<<operation<<" "<<digest<<" "<<size<<"\n";
    need(privateRamRead(file+".claim",unsigned(claim.str().size()))==claim.str(),"PM029","RAM claim differs from the operation and pinned payload");
    std::string data=privateRamRead(file,size);need(shaBytes(data)==digest,"PM029","RAM payload differs from the pinned kit: "+name);return data;
}
}
#endif
