// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_COMPANION_NBTPKG_INSTALL_HPP
#define NBTPM_COMPANION_NBTPKG_INSTALL_HPP
#include "nbtpkg_manifest.hpp"
#include "inbox.hpp"
#include "../src/volume.hpp"
#include "../src/operation_lock.hpp"
#ifdef __QNX__
#include <spawn.h>
#include <sys/wait.h>
extern char** environ;
#endif
namespace npmcompanion {

inline std::string nbtpkgResolve(const npm::Layout& layout,const std::string& dest){
    if(dest.compare(0,7,"${app}/")==0) return layout.aa+"/"+dest.substr(7);
    if(dest.compare(0,8,"${data}/")==0){
        std::string physical=layout.settingsRoot.base(); // .../opt/nbtpm
        // ${data} is /var/opt/aa on the same volume as /var/opt/nbtpm.
        size_t cut=physical.rfind("/nbtpm");
        npm::need(cut!=std::string::npos,"BT011","Cannot resolve ${data}");
        return physical.substr(0,cut)+"/aa/"+dest.substr(8);
    }
    if(dest.compare(0,11,"${plugins}/")==0) return layout.plugins+"/"+dest.substr(11);
    if(dest.compare(0,15,"${var_plugins}/")==0){
        std::string parent=layout.root+"/fs/sda1/opt/hmi/ID5/data/rw/Plugins";
        npm::path(parent,true);
        struct stat s;
        npm::need(lstat(parent.c_str(),&s)==0 && S_ISDIR(s.st_mode),"BT011","stock-mismatch: ${var_plugins} parent missing");
        return parent+"/"+dest.substr(15);
    }
    throw npm::Error("BT011","modifies-system: unresolved destination");
}

inline mode_t nbtpkgMode(const std::string& mode){
    return mode_t(strtoul(mode.c_str(),0,8));
}

inline void nbtpkgMkParents(const std::string& path){
    size_t at=1;
    while(at<path.size()){
        size_t next=path.find('/',at); if(next==std::string::npos) break;
        std::string dir=path.substr(0,next);
        npm::path(dir,true);
        if(mkdir(dir.c_str(),0755)!=0) npm::need(errno==EEXIST,"BT011","Cannot create destination directory");
        at=next+1;
    }
}

inline std::string nbtpkgNormalizeManifest(const std::string& data){
    std::string out=data;
    size_t pos=0;
    while((pos=out.find("<autoStart>yes</autoStart>",pos))!=std::string::npos)
        out.replace(pos,26,"<autoStart>no</autoStart>");
    return out;
}

struct FileSink {
    int fd; explicit FileSink(int handle):fd(handle){}
    void write(const void* data,unsigned size){
        unsigned done=0;
        while(done<size){
            ssize_t n=::write(fd,(const char*)data+done,size-done);
            if(n<0 && errno==EINTR) continue;
            npm::need(n>0,"BT011","Write failed");
            done+=unsigned(n);
        }
    }
};

inline void nbtpkgMountApp(const npm::Layout& layout,bool rw){
#ifdef __QNX__
    char* args[]={(char*)"/bin/mount",rw?(char*)"-uw":(char*)"-ur",(char*)"/fs/sda0",0};
    pid_t child; npm::need(posix_spawn(&child,args[0],0,0,args,environ)==0,"BT011","Cannot remount application volume");
    int result=0; pid_t got; do{ got=waitpid(child,&result,0);}while(got<0 && errno==EINTR);
    npm::need(got==child && WIFEXITED(result),"BT011","Remount completion unknown");
    struct statvfs flags; npm::need(statvfs((layout.root+"/fs/sda0").c_str(),&flags)==0,"BT011","Cannot inspect remount");
    if(bool(flags.f_flag&ST_RDONLY)==!rw) return;
#endif
    npm::confirmApplicationVolume(layout.root+"/fs/sda0",!rw);
}

inline std::string nbtpkgIdHash(const std::string& id){
    unsigned char d[32]; SHA256((const unsigned char*)id.data(),id.size(),d);
    char hex[17]; for(unsigned i=0;i<8;++i) sprintf(hex+i*2,"%02x",d[i]); hex[16]=0;
    return hex;
}

inline std::string commitNbtpkg(const OfferData& offer,const std::string& archive){
#ifdef __QNX__
    npm::need(offer.kind=="nbtpkg","BT011","Not an nbtpkg offer");
    NbtpkgPlan plan=validateNbtpkgArchive(archive);
    npm::need(plan.id==offer.app && plan.version==offer.version,"BT011","Offer identity differs from manifest");
    npm::Layout layout;
    npm::OperationLock lock(layout.settingsRoot);
    std::string staging=layout.root+"/fs/sda0/opt/nbtpm-nbtpkg-"+offer.operation;
    std::string journal=layout.settings()+"/nbtpkg-install-"+nbtpkgIdHash(plan.id);
    std::string registryDir=layout.settings()+"/nbtpkg-registry";
    std::string registry=registryDir+"/"+nbtpkgIdHash(plan.id);
    bool mounted=false;
    try{
        npm::path(registryDir,true); if(mkdir(registryDir.c_str(),0700)!=0) npm::need(errno==EEXIST,"BT011","Cannot create registry");
        std::vector<std::string> previousDests;
        if(npm::exists(registry)){
            std::string previous=npm::read(registry,65536);
            std::istringstream pin(previous); std::string magic, oldId, oldVer, oldDigest, oldOp, line;
            if(std::getline(pin,magic) && magic=="NBTPM-NBTPKG-1" && std::getline(pin,oldId) && oldId==plan.id){
                std::getline(pin,oldVer); std::getline(pin,oldDigest); std::getline(pin,oldOp);
                while(std::getline(pin,line)){
                    if(line.compare(0,7,"serial ")==0 || line.compare(0,5,"link ")==0) continue;
                    if(!line.empty()) previousDests.push_back(line);
                }
            }
        }
        {
            std::vector<std::string> rows=npm::entries(registryDir);
            for(size_t i=0;i<rows.size();++i){
                std::string otherPath=registryDir+"/"+rows[i];
                if(otherPath==registry || !npm::exists(otherPath)) continue;
                std::string body=npm::read(otherPath,65536);
                std::istringstream in(body); std::string magic, otherId;
                if(!(in>>magic>>otherId) || magic!="NBTPM-NBTPKG-1" || otherId==plan.id) continue;
                for(size_t s=0;s<plan.serialServices.size();++s){
                    std::string needle=std::string("serial ")+plan.serialServices[s].name+" ";
                    npm::need(body.find(needle)==std::string::npos,"BT011","serialServices conflict: "+plan.serialServices[s].name);
                }
            }
        }
        npm::path(staging,true); npm::need(!npm::exists(staging),"BT011","Staging already exists");
        nbtpkgMountApp(layout,true); mounted=true;
        npm::need(mkdir(staging.c_str(),0700)==0,"BT011","Cannot create staging");
        NbtpkgZip zip(archive);
        for(size_t i=0;i<plan.placements.size();++i){
            const NbtpkgPlacement& p=plan.placements[i];
            std::string staged=staging+"/payload-"+nbtpkgIdHash(p.archivePath);
            int fd=open(staged.c_str(),O_WRONLY|O_CREAT|O_EXCL,0600);
            npm::need(fd>=0,"BT011","Cannot stage member");
            FileSink sink(fd);
            try{ zip.stream(zip.entry(p.archivePath),sink);}catch(...){ close(fd); throw; }
            npm::need(close(fd)==0,"BT011","Stage close failed");
        }
        // Publish placements.
        for(size_t i=0;i<plan.placements.size();++i){
            const NbtpkgPlacement& p=plan.placements[i];
            std::string staged=staging+"/payload-"+nbtpkgIdHash(p.archivePath);
            std::string dest=nbtpkgResolve(layout,p.dest);
            if(!dest.empty() && dest[dest.size()-1]=='/') continue;
            nbtpkgMkParents(dest);
            std::string data;
            {
                int fd=open(staged.c_str(),O_RDONLY); npm::need(fd>=0,"BT011","Cannot read staged member");
                struct stat s; npm::need(fstat(fd,&s)==0,"BT011","Cannot stat staged member");
                data.resize((size_t)s.st_size);
                unsigned done=0; while(done<data.size()){ ssize_t n=::read(fd,&data[0]+done,data.size()-done); if(n<0&&errno==EINTR) continue; npm::need(n>0,"BT011","Read staged failed"); done+=unsigned(n);}
                close(fd);
            }
            if(p.archivePath.size()>=9 && p.archivePath.substr(p.archivePath.size()-9)==".manifest")
                data=nbtpkgNormalizeManifest(data);
            std::string tmp=dest+".nbtpm-new";
            int out=open(tmp.c_str(),O_WRONLY|O_CREAT|O_EXCL,nbtpkgMode(p.mode));
            npm::need(out>=0,"BT011","Cannot publish member");
            FileSink sink(out);
            try{ sink.write(data.data(),unsigned(data.size())); }catch(...){ close(out); unlink(tmp.c_str()); throw; }
            npm::need(close(out)==0 && rename(tmp.c_str(),dest.c_str())==0,"BT011","Cannot finalize member");
            chmod(dest.c_str(),nbtpkgMode(p.mode));
        }
        for(size_t i=0;i<plan.links.size();++i){
            std::string path=nbtpkgResolve(layout,plan.links[i].path);
            nbtpkgMkParents(path);
            unlink(path.c_str());
            npm::need(symlink(plan.links[i].target.c_str(),path.c_str())==0,"BT011","Cannot create package link");
        }
        // Drop previous same-id destinations that this plan no longer owns.
        for(size_t i=0;i<previousDests.size();++i){
            bool keep=false;
            for(size_t j=0;j<plan.placements.size();++j) if(plan.placements[j].dest==previousDests[i]){ keep=true; break; }
            for(size_t j=0;j<plan.links.size();++j) if(plan.links[j].path==previousDests[i]){ keep=true; break; }
            if(keep) continue;
            try{
                std::string path=nbtpkgResolve(layout,previousDests[i]);
                unlink(path.c_str());
            }catch(...){}
        }
        // Registry and journal under settings volume (writable).
        npm::path(journal,true); if(mkdir(journal.c_str(),0700)!=0) npm::need(errno==EEXIST,"BT011","Cannot create journal");
        std::ostringstream record;
        record<<"NBTPM-NBTPKG-1\n"<<plan.id<<"\n"<<plan.version<<"\n"<<offer.digest<<"\n"<<offer.operation<<"\n";
        for(size_t i=0;i<plan.placements.size();++i) record<<plan.placements[i].dest<<"\n";
        for(size_t i=0;i<plan.links.size();++i) record<<"link "<<plan.links[i].path<<" -> "<<plan.links[i].target<<"\n";
        for(size_t i=0;i<plan.serialServices.size();++i) record<<"serial "<<plan.serialServices[i].name<<" "<<plan.serialServices[i].program<<"\n";
        {
            std::string path=registry+".tmp";
            int fd=open(path.c_str(),O_WRONLY|O_CREAT|O_EXCL,0600); npm::need(fd>=0,"BT011","Cannot write registry");
            FileSink sink(fd); sink.write(record.str().data(),unsigned(record.str().size()));
            npm::need(close(fd)==0 && rename(path.c_str(),registry.c_str())==0,"BT011","Cannot publish registry");
        }
        {
            std::string path=journal+"/load-intent";
            int fd=open(path.c_str(),O_WRONLY|O_CREAT|O_TRUNC,0600); npm::need(fd>=0,"BT011","Cannot write journal");
            FileSink sink(fd); std::string body="NBTPM-NBTPKG-INSTALL-1\n"+offer.operation+"\n"+offer.digest+"\n";
            sink.write(body.data(),unsigned(body.size())); npm::need(close(fd)==0,"BT011","Journal close failed");
        }
        sync();
        nbtpkgMountApp(layout,false); mounted=false;
        // Best-effort staging cleanup.
        for(size_t i=0;i<plan.placements.size();++i){
            std::string staged=staging+"/payload-"+nbtpkgIdHash(plan.placements[i].archivePath);
            unlink(staged.c_str());
        }
        rmdir(staging.c_str());
        std::string result="complete\nnbtpkg "+plan.id+" "+plan.version+" installed\n";
        if(plan.needsReboot) result+="HMI restart required; this agent does not restart HMI\n";
        if(!plan.serialServices.empty()) result+="serialServices recorded for package programs\n";
        return result;
    }catch(...){
        if(mounted){ try{ nbtpkgMountApp(layout,false);}catch(...){} }
        throw;
    }
#else
    (void)offer; (void)archive;
    throw npm::Error("BT011","nbtpkg install requires QNX");
#endif
}

} // namespace
#endif
