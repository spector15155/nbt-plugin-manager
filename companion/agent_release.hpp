#ifndef NBT_AGENT_RELEASE_HPP
#define NBT_AGENT_RELEASE_HPP
#include "agent_release_key.hpp"
#include <openssl/rsa.h>
#include <openssl/sha.h>
#include <openssl/objects.h>
namespace npmcompanion {
inline unsigned releaseNumber(const std::string& version){
    unsigned major,minor,patch;
    char extra;
    if(sscanf(version.c_str(),"%3u.%3u.%3u-dev%c",&major,&minor,&patch,&extra)!=3)return 0;
    std::ostringstream canonical;
    canonical<<major<<"."<<minor<<"."<<patch<<"-dev";
    if(canonical.str()!=version)return 0;
    return major*1000000+minor*1000+patch;
}
inline bool authenticRelease(const std::string& version,const std::string& digest,const std::string& signature){
    if(signature.size()!=256)return false;
    const unsigned char* cursor=releaseKey;
    RSA* key=d2i_RSAPublicKey(NULL,&cursor,sizeof(releaseKey));
    if(!key)return false;
    const std::string message="NBT-AGENT-1\n"+version+"\n"+digest+"\n";
    unsigned char hash[SHA256_DIGEST_LENGTH];
    SHA256((const unsigned char*)message.data(),message.size(),hash);
    int ok=RSA_verify(NID_sha256,hash,sizeof(hash),(unsigned char*)signature.data(),signature.size(),key);
    RSA_free(key);
    return ok==1;
}
}
#endif
