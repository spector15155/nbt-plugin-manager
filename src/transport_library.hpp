#pragma once
#include "fs.hpp"
#include "../hmi/approved_profiles.hpp"
namespace npm {
// Some factory images expose non-POSIX ownership or write bits. Only accept
// those files when the complete bytes match the reviewed library at that path.
inline bool reviewedTransport(const std::string& file,const std::string& digest) {
    return (file=="/fs/sda0/opt/sys/lib/libsys_dsi_colibry.cpp-ne.so.8" &&
            digest=="adec5e17c4f4f4826de2eeee2aa2f3c5bf27de7e8edc3e107b79fa2ca6a88c10") ||
           (file=="/fs/sda0/opt/sys/lib/libimp_sys_most_base_nbt.cpp-ne.so.17" &&
            digest=="63f534151854b50e9a8fd4cdd19f4d8837828d6c9a15ee9097dc97d609f3bc8f");
}
inline void requireTransportLibrary(const char* file,const char* code) {
    path(file);
    struct stat st=regular(file,16*1024*1024);
    if(st.st_uid!=0 || (st.st_mode&07022)){
        std::string digest=sha(file,16*1024*1024);
        std::ostringstream detail;
        detail<<"Unrecognized transport library "<<file<<" uid="<<st.st_uid
              <<" mode="<<std::oct<<(st.st_mode&07777)<<" sha256="<<digest;
        need(reviewedTransport(file,digest),code,detail.str());
    }
    need(npmprofile::library(file),code,"Incompatible transport library");
}
}
