// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_STORE_MANIFEST_HPP
#define NBTPM_STORE_MANIFEST_HPP
#include "fs.hpp"
namespace npm {
inline std::string canonicalStoreManifest(std::string data){
    const std::string yes="<autoStart>yes</autoStart>",no="<autoStart>no</autoStart>";
    size_t at=data.find("<autoStart>");
    need(at!=std::string::npos && data.find("<autoStart>",at+1)==std::string::npos,"PM036","Invalid store autostart field");
    if(data.compare(at,yes.size(),yes)==0)data.replace(at,yes.size(),no);
    else need(data.compare(at,no.size(),no)==0,"PM036","Unsupported store autostart value");
    return data;
}
inline std::string storeFileDigest(const std::string& file,unsigned index){
    return index==1?shaBytes(canonicalStoreManifest(read(file,4096))):sha(file);
}
}
#endif
