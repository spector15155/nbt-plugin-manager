// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_COMPANION_INBOX_HPP
#define NBTPM_COMPANION_INBOX_HPP
#include "protocol.hpp"
#include "../src/engine.hpp"
namespace npmcompanion {
struct OfferData {
    std::string operation,digest,kind,app,version;unsigned size;
    OfferData():size(0){}
    std::string encode()const{
        npm::need(operationId(operation) && npm::hex(digest) && size>0 && size<=MaxArchive &&
            (kind=="agent" || kind=="store" || kind=="plugin" || kind=="nbtpkg") && npm::token(app) && app.size()<=64 && npm::token(version) && version.size()<=40,"BT002","Invalid transfer offer");
        npm::need(kind!="store" || app=="NpmManager","BT002","Store offer identity differs");
        if(kind=="agent"){
            npm::need(app=="NbtCompanion" && size>256 && size<=8*1024*1024+256,
                      "BT002","Invalid signed agent package");
        }
        if(kind=="plugin"){
            npm::need(app.substr(0,10)!="NpmManager","BT002","Store cannot be offered as a plugin");
            if(app!="aa-tile")npm::validId(app);
            npm::version(version);
        }
        if(kind=="nbtpkg"){
            npm::need(app.find('.')!=std::string::npos || app.substr(0,3)=="Npm" || app=="NbtAad" || app=="aa-tile","BT002","nbtpkg id refused");
            npm::need(app.substr(0,10)!="NpmManager","BT002","Store cannot be offered as nbtpkg");
        }
        std::ostringstream s;s<<"NBTPM-BT-OFFER-1\n"<<operation<<"\n"<<digest<<"\n"<<size<<"\n"<<kind<<"\n"<<app<<"\n"<<version<<"\n";return s.str();
    }
};
class Inbox {
    npm::Layout layout;std::string base;
    static void privateDirectory(const std::string& p){
        npm::path(p,true);struct stat s;npm::need(lstat(p.c_str(),&s)==0 && S_ISDIR(s.st_mode) && s.st_uid==geteuid() && (s.st_mode&07777)==0700,"BT002","Untrusted inbox directory");
    }
    static void make(const std::string& p){
        npm::path(p,true);if(mkdir(p.c_str(),0700)!=0)npm::need(errno==EEXIST,"BT002","Cannot create inbox directory");privateDirectory(p);
    }
    static struct stat privateFile(const std::string& p,unsigned maximum){
        npm::path(p);struct stat s;npm::need(lstat(p.c_str(),&s)==0 && S_ISREG(s.st_mode) && s.st_uid==geteuid() && s.st_nlink==1 &&
            (s.st_mode&07777)==0600 && s.st_size>=0 && (uint64_t)s.st_size<=maximum,"BT002","Unsafe inbox file");return s;
    }
    static void closeFile(int fd,bool ok){int saved=errno;int rc=close(fd);errno=saved;npm::need(ok && rc==0,"BT002","Inbox I/O failed");}
    void quota(unsigned incoming)const{
        // Retain interrupted/committed evidence, but do not grow without bound
        // across new leases. Cleanup is explicit; reconnect cannot reset quota.
        std::vector<std::string> sessions=npm::entries(layout.settings());uint64_t reserved=incoming;unsigned count=0;
        for(size_t i=0;i<sessions.size();++i){
            if(sessions[i].substr(0,9)!="bt-inbox-")continue;
            npm::need(operationId(sessions[i].substr(9)),"BT002","Unrecognized inbox directory");
            npm::need(++count<=32,"BT002","Retained debug inbox limit; review over ENET");
            std::string dir=layout.settings()+"/"+sessions[i];privateDirectory(dir);std::vector<std::string> operations=npm::entries(dir);
            npm::need(operations.size()<=8,"BT002","Inbox operation count differs");
            for(size_t j=0;j<operations.size();++j){
                npm::need(operations[j].substr(0,3)=="op-" && operationId(operations[j].substr(3)),"BT002","Unrecognized inbox operation");
                std::string op=dir+"/"+operations[j];privateDirectory(op);privateFile(op+"/offer",1024);
                std::istringstream in(npm::read(op+"/offer",1024));std::string magic,id,digest,size;
                npm::need(bool(std::getline(in,magic)) && bool(std::getline(in,id)) && bool(std::getline(in,digest)) && bool(std::getline(in,size)) && magic=="NBTPM-BT-OFFER-1" && id==operations[j].substr(3) && npm::hex(digest) && !size.empty() && size.size()<=8 && size.find_first_not_of("0123456789")==std::string::npos,"BT002","Retained offer is malformed");
                unsigned long bytes=strtoul(size.c_str(),0,10);npm::need(bytes>0 && bytes<=MaxArchive,"BT002","Retained offer size differs");reserved+=bytes;
            }
        }
        npm::need(reserved<=128ULL*1024*1024,"BT002","Retained debug inbox quota reached; review over ENET");
    }
    std::string folder(const std::string& operation)const{npm::need(operationId(operation),"BT002","Invalid operation ID");return base+"/op-"+operation;}
    std::string checked(const OfferData& o)const{
        std::string dir=folder(o.operation);privateDirectory(base);privateDirectory(dir);
        privateFile(dir+"/offer",1024);npm::need(npm::read(dir+"/offer",1024)==o.encode(),"BT002","Transfer identity changed");return dir;
    }
public:
    Inbox(const npm::Layout& l,const std::string& session):layout(l){
        npm::need(operationId(session),"BT002","Invalid session ID");base=layout.settings()+"/bt-inbox-"+session;make(base);
    }
    unsigned offset(const OfferData& o)const{std::string dir=checked(o);return unsigned(privateFile(dir+"/archive",o.size).st_size);}
    std::string archive(const OfferData& o)const{return checked(o)+"/archive";}
    unsigned begin(const OfferData& o){
        std::string encoded=o.encode(),dir=folder(o.operation);
        privateDirectory(base);
        if(npm::exists(dir)){checked(o);return offset(o);}
        npm::need(npm::entries(base).size()<8,"BT002","Session transfer count exceeded");
        quota(o.size);
        struct statvfs space;npm::need(statvfs(base.c_str(),&space)==0 && !(space.f_flag&ST_RDONLY) && space.f_frsize>0 &&
            uint64_t(space.f_bavail)*space.f_frsize>=uint64_t(o.size)+2*1024*1024,"BT002","Insufficient inbox space");
        make(dir);npm::writeNew(dir+"/offer",encoded);npm::writeNew(dir+"/archive",std::string());return 0;
    }
    unsigned chunk(const OfferData& o,unsigned position,const std::string& bytes){
        npm::need(!bytes.empty() && bytes.size()<=MaxChunk && position<=o.size && bytes.size()<=o.size-position,"BT002","Chunk bounds refused");
        std::string dir=checked(o),file=dir+"/archive";struct stat before=privateFile(file,o.size);unsigned current=unsigned(before.st_size);
        npm::need(position<=current,"BT002","Transfer has a gap");bool duplicate=position<current;
        npm::need(!duplicate || bytes.size()<=current-position,"BT002","Overlap cannot append bytes");
        npm::need(duplicate || !npm::exists(dir+"/verified"),"BT002","Verified data is immutable");
        int flags=duplicate?O_RDONLY:(O_WRONLY|O_APPEND);
#ifdef O_NOFOLLOW
        flags|=O_NOFOLLOW;
#endif
        int fd=open(file.c_str(),flags);npm::need(fd>=0,"BT002","Cannot open inbox data");struct stat opened;bool ok=fstat(fd,&opened)==0 && opened.st_dev==before.st_dev && opened.st_ino==before.st_ino && opened.st_size==before.st_size;
        size_t done=0;char buffer[MaxChunk];
        if(duplicate && ok){ok=lseek(fd,position,SEEK_SET)==(off_t)position;while(ok && done<bytes.size()){
            ssize_t n=::read(fd,buffer+done,bytes.size()-done);if(n<0 && errno==EINTR)continue;if(n<=0){ok=false;break;}done+=n;
        }ok=ok && std::string(buffer,done)==bytes;}
        else while(ok && done<bytes.size()){
            ssize_t n=npm::fileWrite(fd,bytes.data()+done,bytes.size()-done,file);if(n<0 && errno==EINTR)continue;if(n<=0){ok=false;break;}done+=n;
        }
        if(ok && !duplicate)ok=npm::fileSync(fd,file)==0;
        closeFile(fd,ok);return offset(o);
    }
    void verify(const OfferData& o){
        std::string dir=checked(o);npm::need(offset(o)==o.size && npm::sha(dir+"/archive",MaxArchive)==o.digest,"BT003","Complete archive hash differs");
        std::string marker=o.digest+"\n";
        if(npm::exists(dir+"/verified")){privateFile(dir+"/verified",128);npm::need(npm::read(dir+"/verified",128)==marker,"BT003","Verification record differs");}
        else npm::writeNew(dir+"/verified",marker);
    }
    void commitIntent(const OfferData& o){
        verify(o);std::string dir=checked(o);
        npm::need(!npm::exists(dir+"/commit-intent"),"BT004","Commit already requested; query operation result");
        npm::writeNew(dir+"/commit-intent",o.encode());sync();
    }
    std::string state(const OfferData& o)const{
        std::string dir=checked(o);
        if(npm::exists(dir+"/result")){privateFile(dir+"/result",8192);return npm::read(dir+"/result",8192);}
        if(npm::exists(dir+"/commit-intent"))return "unknown\nCommit intent exists; never resend automatically\n";
        return npm::exists(dir+"/verified")?"verified\n":"receiving\n";
    }
    void result(const OfferData& o,const std::string& result){
        std::string dir=checked(o);privateFile(dir+"/commit-intent",1024);
        npm::need(result.size()>0 && result.size()<=8192,"BT004","Invalid operation result");npm::writeNew(dir+"/result",result);
    }
};
}
#endif
