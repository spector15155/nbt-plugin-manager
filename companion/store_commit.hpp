// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_COMPANION_STORE_COMMIT_HPP
#define NBTPM_COMPANION_STORE_COMMIT_HPP
#include "store_archive.hpp"
#include "install_result.hpp"
#include "process_table.hpp"
#include "../src/ram_payload.hpp"
#include "companion_installer_blob.hpp" // generated under build/; never a caller-provided executable
#include <map>
namespace npmcompanion {
struct OwnedRam {
    struct File {std::string path;dev_t device;ino_t inode;};std::vector<File> files;
    int create(const std::string& path,mode_t mode){
        npm::path(path);int fd=open(path.c_str(),O_WRONLY|O_CREAT|O_EXCL,mode);npm::need(fd>=0,"BT009","Cannot reserve private installer RAM");struct stat s;
        if(fstat(fd,&s)!=0){close(fd);struct stat named;if(lstat(path.c_str(),&named)==0 && S_ISREG(named.st_mode) && named.st_uid==geteuid()){File record;record.path=path;record.device=named.st_dev;record.inode=named.st_ino;files.push_back(record);}throw npm::Error("BT009","Cannot verify reserved RAM identity");}
        File record;record.path=path;record.device=s.st_dev;record.inode=s.st_ino;files.push_back(record);
        if(!npm::setMetadata(fd,mode,geteuid(),getegid())){close(fd);throw npm::Error("BT009","Cannot verify reserved RAM metadata");}
        return fd;
    }
    static void writeAll(int fd,const void* data,unsigned size){unsigned done=0;while(done<size){ssize_t n=::write(fd,(const char*)data+done,size-done);if(n<0 && errno==EINTR)continue;npm::need(n>0,"BT009","RAM write failed");done+=unsigned(n);}}
    void file(const std::string& path,const std::string& data,mode_t mode){int fd=create(path,mode);try{writeAll(fd,data.data(),unsigned(data.size()));}catch(...){close(fd);throw;}npm::need(close(fd)==0,"BT009","RAM close failed");}
    bool clean(){
        std::vector<File> remaining;
        for(size_t i=0;i<files.size();++i){
            struct stat s;
            if(lstat(files[i].path.c_str(),&s)!=0){if(errno!=ENOENT)remaining.push_back(files[i]);continue;}
            if(s.st_dev!=files[i].device || s.st_ino!=files[i].inode || s.st_uid!=geteuid()){remaining.push_back(files[i]);continue;}
            if(unlink(files[i].path.c_str())!=0 && errno!=ENOENT)remaining.push_back(files[i]);
        }
        files.swap(remaining);return files.empty();
    }
    void reportRemaining(const char* state)const{
        for(size_t i=0;i<files.size();++i)fprintf(stderr,"NBTPM-BT-RAM-RETAINED state=%s path=%s device=%llu inode=%llu\n",state,
            files[i].path.c_str(),(unsigned long long)files[i].device,(unsigned long long)files[i].inode);
    }
};
struct RamSink {
    int fd;explicit RamSink(int handle):fd(handle){}
    void write(const void* data,unsigned size){OwnedRam::writeAll(fd,data,size);}
};
inline InstallResult installFrame(const std::string& raw){return parseInstallResult(raw);}
#ifdef __QNX__
inline std::string runFixedHelper(const std::string& executable,char** args,bool& started,bool& terminal,bool captureErrors){
        int channel[2];npm::need(pipe(channel)==0,"BT009","Cannot create installer output channel");int null=open("/dev/null",O_RDWR);if(null<0){close(channel[0]);close(channel[1]);throw npm::Error("BT009","Null stream unavailable");}
        char* env[]={(char*)"PATH=/proc/boot:/bin:/usr/bin:/sbin:/usr/sbin",(char*)"LD_LIBRARY_PATH=/boot/lib:/lib:/usr/lib:/fs/sda0/opt/sys/lib",(char*)"LC_ALL=C",0};
        int map[]={null,channel[1],captureErrors?channel[1]:2};inheritance inherited;memset(&inherited,0,sizeof(inherited));inherited.flags=SPAWN_SETSIGMASK|SPAWN_SETSIGDEF;sigemptyset(&inherited.sigmask);sigfillset(&inherited.sigdefault);
        pid_t child=spawn(executable.c_str(),3,map,&inherited,args,env);close(null);close(channel[1]);
        if(child<0){close(channel[0]);throw npm::Error("BT009","Cannot start fixed installer");}started=true;
        fcntl(channel[0],F_SETFL,O_NONBLOCK);std::string output;uint64_t deadline=nowMs()+120000;bool eof=false;int status=0;pid_t reaped=0;
        try{
            while(!eof || !reaped){
                npm::need(nowMs()<deadline,"BT009","Installer completion unknown; no replay");
                if(!eof){pollfd p={channel[0],POLLIN,0};int ready=poll(&p,1,100);if(ready<0 && errno==EINTR)continue;npm::need(ready>=0,"BT009","Installer output unavailable");if(ready){char data[2048];ssize_t n=::read(channel[0],data,sizeof(data));if(n<0 && (errno==EINTR || errno==EAGAIN))continue;npm::need(n>=0 && output.size()+std::max(ssize_t(0),n)<=16384,"BT009","Installer output bounds");if(!n)eof=true;else output.append(data,n);}}
                else usleep(10000);
                if(!reaped){reaped=waitpid(child,&status,WNOHANG);npm::need(reaped>=0 || errno==EINTR,"BT009","Installer result unavailable");if(reaped<0)reaped=0;}
            }
        }catch(...){close(channel[0]);throw;}
        close(channel[0]);terminal=true;
        if(reaped!=child || !WIFEXITED(status) || WEXITSTATUS(status)!=0)
            throw npm::Error("BT009",captureErrors && !output.empty()?output.substr(0,320):"HU helper exited without confirmation");
        return output;
}
inline std::string commitStore(const OfferData& offer,const std::string& archive){
    validateStoreArchive(archive);std::vector<unsigned> hmi=processes("HmiMain3D");npm::need(hmi.size()==1,"BT009","Exactly one HMI is required");
    OwnedRam ram;bool started=false,terminal=false;std::string executable="/dev/shmem/nbtpm-bt-installer-"+offer.operation;
    try{
        FlatZip zip(archive);
        for(unsigned i=0;i<9;++i){
            std::string path="/dev/shmem/npm-"+offer.operation+"-"+npm::storeNames[i];std::ostringstream claim;claim<<"NBTPM-PROBE-1 "<<offer.operation<<" "<<npm::storeHashes[i]<<" "<<npm::storeSizes[i]<<"\n";
            ram.file(path+".claim",claim.str(),0600);int fd=ram.create(path,0600);RamSink sink(fd);
            try{zip.stream(zip.entry(npm::storeNames[i]),sink);}catch(...){close(fd);throw;}
            npm::need(close(fd)==0,"BT009","RAM payload close failed");npm::verifiedRamPayload("",offer.operation,npm::storeNames[i],npm::storeHashes[i],npm::storeSizes[i]);
        }
        npm::need(npm::shaBytes(std::string((const char*)npmBtInstaller,npmBtInstallerSize))==npmBtInstallerSha,"BT009","Embedded installer differs");
        ram.file(executable,std::string((const char*)npmBtInstaller,npmBtInstallerSize),0700);
        std::string pid;{std::ostringstream s;s<<hmi[0];pid=s.str();}
        char* args[]={(char*)executable.c_str(),(char*)"install-store-live",(char*)offer.operation.c_str(),(char*)pid.c_str(),0};
        std::string output=runFixedHelper(executable,args,started,terminal,false);
        InstallResult frame=installFrame(output);bool cleaned=ram.clean();
        if(!cleaned)ram.reportRemaining("terminal");
        std::string cleanup=cleaned?"RAM cleanup confirmed":"WARNING: RAM cleanup incomplete; do not retry or remove the retained paths manually";
        if(frame.status=="already_installed")return "already_installed\nNo launch replayed\n"+cleanup+"\n";
        if(frame.status=="complete")return "complete\nStore files installed and trial launch acknowledged; UI health remains unverified\n"+cleanup+"\n";
        return "failed\n"+frame.stage+" / "+frame.status+"\nInspect ENET session diagnostics before another installation\n"+cleanup+"\n";
    }catch(...){
        if(!started || terminal){if(!ram.clean())ram.reportRemaining(terminal?"terminal-error":"before-start");}
        else ram.reportRemaining("unknown-completion; retained because installer may still use inputs");
        throw;
    }
}
#endif
}
#endif
