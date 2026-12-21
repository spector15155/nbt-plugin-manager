#pragma once
#include "fs.hpp"
#include "../hmi/approved_profiles.hpp"
namespace npm {
inline void requireTransportLibrary(const char* file,const char* code) {
    path(file);
    struct stat st=regular(file,16*1024*1024);
    need(st.st_uid==0 && !(st.st_mode&07022),code,"Unsafe transport library metadata");
    need(npmprofile::library(file),code,"Incompatible transport library");
}
}
