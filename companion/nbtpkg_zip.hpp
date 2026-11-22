// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_COMPANION_NBTPKG_ZIP_HPP
#define NBTPM_COMPANION_NBTPKG_ZIP_HPP
#include "zip.hpp"
namespace npmcompanion {

inline bool nbtpkgPathComponent(const std::string& s){
    return !s.empty() && s.size()<=80 && s!="." && s!=".." &&
        s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._+-")==std::string::npos;
}
inline bool nbtpkgArchivePath(const std::string& path){
    if(path.empty() || path.size()>255 || path[0]=='/' || path.find("//")!=std::string::npos) return false;
    size_t begin=0;
    while(begin<=path.size()){
        size_t end=path.find('/',begin); if(end==std::string::npos) end=path.size();
        if(!nbtpkgPathComponent(path.substr(begin,end-begin))) return false;
        if(end==path.size()) break;
        begin=end+1;
    }
    return true;
}

// Flat ZIP that allows nested payload paths used by .nbtpkg archives.
class NbtpkgZip {
    int fd; unsigned long length; std::vector<ZipEntry> files;
    NbtpkgZip(const NbtpkgZip&); NbtpkgZip& operator=(const NbtpkgZip&);
    void at(unsigned long position,void* target,unsigned count){
        npm::need(position<=length && count<=length-position && lseek(fd,position,SEEK_SET)==(off_t)position,"BT011","ZIP offset refused");
        unsigned done=0; while(done<count){ ssize_t n=::read(fd,(char*)target+done,count-done); if(n<0 && errno==EINTR) continue; npm::need(n>0,"BT011","Truncated ZIP"); done+=unsigned(n);}
    }
    static bool offsetOrder(const ZipEntry& a,const ZipEntry& b){ return a.offset<b.offset; }
public:
    explicit NbtpkgZip(const std::string& file):fd(-1),length(0){
        npm::path(file); struct stat s=npm::regular(file,MaxArchive); length=(unsigned long)s.st_size;
        npm::need(s.st_uid==geteuid() && s.st_nlink==1 && (s.st_mode&07777)==0600,"BT011","Unsafe ZIP source");
        fd=open(file.c_str(),O_RDONLY); npm::need(fd>=0,"BT011","Cannot open ZIP");
        try{
            struct stat opened; npm::need(fstat(fd,&opened)==0 && opened.st_dev==s.st_dev && opened.st_ino==s.st_ino && opened.st_size==s.st_size,"BT011","ZIP identity changed");
            npm::need(length>=22,"BT011","ZIP too short"); unsigned char end[22]; at(length-22,end,22);
            npm::need(le32(end)==0x06054b50 && le16(end+4)==0 && le16(end+6)==0 && le16(end+20)==0 && le16(end+8)==le16(end+10),"BT011","ZIP comments/multiple disks are unsupported");
            unsigned count=le16(end+10); uint32_t centralSize=le32(end+12),central=le32(end+16);
            npm::need(count>0 && count<=512 && central<length && centralSize<=length-central && central+centralSize==length-22,"BT011","ZIP directory bounds refused");
            unsigned long cursor=central,total=0; std::vector<std::string> names;
            for(unsigned i=0;i<count;++i){
                unsigned char h[46]; at(cursor,h,46); npm::need(le32(h)==0x02014b50,"BT011","Invalid ZIP directory");
                ZipEntry e; e.flags=le16(h+8); e.method=le16(h+10); e.crc=le32(h+16); e.compressed=le32(h+20); e.size=le32(h+24); e.offset=le32(h+42);
                unsigned nameSize=le16(h+28),extra=le16(h+30),comment=le16(h+32),mode=le32(h+38)>>16;
                npm::need((e.flags&~0x800U)==0 && (e.method==0 || e.method==8) && le16(h+34)==0 && nameSize>0 && nameSize<=255 && comment==0 &&
                    (mode&0170000)!=0120000 && ((mode&0170000)==0 || (mode&0170000)==0100000) && !(mode&07000),"BT011","Unsupported or linked ZIP member");
                std::vector<char> name(nameSize); at(cursor+46,&name[0],nameSize); e.name.assign(&name[0],nameSize);
                bool reserved=e.name=="manifest.json" || e.name=="manifest.sig";
                npm::need((reserved || nbtpkgArchivePath(e.name)) && std::find(names.begin(),names.end(),e.name)==names.end(),"BT011","Unsafe or duplicate ZIP filename");
                names.push_back(e.name);
                bool emptySig=e.name=="manifest.sig" && e.size==64;
                npm::need((e.size>0 || emptySig) && e.size<=npm::MAX_FILE && e.compressed>0 && e.compressed<=MaxArchive && e.offset<central && (e.method!=0 || e.compressed==e.size),"BT011","ZIP member size refused");
                total+=e.size; npm::need(total<=128UL*1024*1024,"BT011","ZIP expansion limit");
                unsigned char local[30]; at(e.offset,local,30);
                npm::need(le32(local)==0x04034b50 && le16(local+6)==e.flags && le16(local+8)==e.method && le32(local+14)==e.crc &&
                    le32(local+18)==e.compressed && le32(local+22)==e.size && le16(local+26)==nameSize && le16(local+28)==0,"BT011","ZIP local/directory mismatch");
                std::vector<char> localName(nameSize); at(e.offset+30,&localName[0],nameSize);
                npm::need(e.name==std::string(&localName[0],nameSize),"BT011","ZIP local filename differs");
                uint64_t finish=uint64_t(e.offset)+30+nameSize+e.compressed; npm::need(finish<=central,"BT011","ZIP payload overlaps directory"); e.end=uint32_t(finish); files.push_back(e);
                cursor+=46+nameSize+extra;
            }
            npm::need(cursor==central+centralSize,"BT011","ZIP directory trailing data");
            std::vector<ZipEntry> order=files; std::sort(order.begin(),order.end(),offsetOrder);
            unsigned boundary=0; for(size_t i=0;i<order.size();++i){ npm::need(order[i].offset==boundary,"BT011","ZIP overlap or hidden data"); boundary=order[i].end; }
            npm::need(boundary==central,"BT011","ZIP hidden payload");
            npm::need(!files.empty() && files[0].name=="manifest.json","BT011","manifest.json must be first");
            if(files.size()>1 && files[1].name=="manifest.sig") npm::need(files[1].size==64,"BT011","manifest.sig must be 64 bytes");
        }catch(...){ close(fd); fd=-1; throw; }
    }
    ~NbtpkgZip(){ if(fd>=0) close(fd); }
    const std::vector<ZipEntry>& entries() const { return files; }
    const ZipEntry& entry(const std::string& name) const {
        for(size_t i=0;i<files.size();++i) if(files[i].name==name) return files[i];
        throw npm::Error("BT011","ZIP member missing: "+name);
    }
    template<class Sink> void stream(const ZipEntry& e,Sink& sink){
        unsigned long position=e.offset+30+e.name.size(); unsigned remaining=e.compressed,produced=0; uLong crc=crc32(0L,Z_NULL,0);
        z_stream state; memset(&state,0,sizeof(state)); bool compressed=e.method==8;
        npm::need(!compressed || inflateInit2(&state,-MAX_WBITS)==Z_OK,"BT011","Cannot initialize ZIP decoder");
        int rc=Z_OK; unsigned char input[16384],output[16384];
        try{
            do{
                unsigned amount=std::min(remaining,unsigned(sizeof(input))); if(amount){ at(position,input,amount); position+=amount; remaining-=amount; }
                if(!compressed){ npm::need(amount>0,"BT011","Truncated stored member"); sink.write(input,amount); crc=crc32(crc,input,amount); produced+=amount; }
                else{
                    state.next_in=input; state.avail_in=amount;
                    do{
                        state.next_out=output; state.avail_out=sizeof(output); rc=inflate(&state,Z_NO_FLUSH);
                        unsigned n=sizeof(output)-state.avail_out; npm::need(n<=e.size-produced,"BT011","ZIP expansion exceeds declared size");
                        if(n){ sink.write(output,n); crc=crc32(crc,output,n); produced+=n; }
                        npm::need(rc==Z_OK || rc==Z_STREAM_END,"BT011","Invalid deflate stream");
                        if(rc==Z_STREAM_END) npm::need(remaining==0 && state.avail_in==0,"BT011","Trailing compressed data");
                    }while(rc!=Z_STREAM_END && (state.avail_in>0 || state.avail_out==0));
                }
                npm::need(produced<=e.size,"BT011","ZIP member exceeds bounds");
                if(!remaining && compressed && rc!=Z_STREAM_END) throw npm::Error("BT011","Incomplete deflate stream");
            }while(remaining);
            npm::need(produced==e.size && uint32_t(crc)==e.crc,"BT011","ZIP CRC/size differs");
        }catch(...){ if(compressed) inflateEnd(&state); throw; }
        if(compressed) inflateEnd(&state);
    }
    struct BytesSink { std::string data; unsigned limit; explicit BytesSink(unsigned n):limit(n){}
        void write(const void* p,unsigned n){ npm::need(n<=limit-data.size(),"BT011","ZIP text limit"); data.append((const char*)p,n); } };
    std::string bytes(const std::string& name,unsigned limit){ const ZipEntry& e=entry(name); npm::need(e.size<=limit,"BT011","ZIP text limit"); BytesSink sink(limit); stream(e,sink); return sink.data; }
};

} // namespace
#endif
