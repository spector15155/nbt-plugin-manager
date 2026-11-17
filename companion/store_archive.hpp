// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_COMPANION_STORE_ARCHIVE_HPP
#define NBTPM_COMPANION_STORE_ARCHIVE_HPP
#include "zip.hpp"
#include "../src/store_install_pins.hpp"
namespace npmcompanion {
struct HashSink {
    SHA256_CTX context;unsigned total;
    HashSink():total(0){SHA256_Init(&context);}
    void write(const void* p,unsigned n){npm::need(n<=npm::MAX_FILE-total,"BT005","Member limit exceeded");SHA256_Update(&context,p,n);total+=n;}
    std::string finish(){unsigned char bytes[32];SHA256_Final(bytes,&context);char hex[65];for(unsigned i=0;i<32;++i)sprintf(hex+i*2,"%02x",bytes[i]);return hex;}
};
inline void validateStoreArchive(const std::string& file){
    FlatZip zip(file);std::vector<std::string> actual,expected;
    for(size_t i=0;i<zip.entries().size();++i)actual.push_back(zip.entries()[i].name);
    for(unsigned i=0;i<9;++i)expected.push_back(npm::storeNames[i]);
    std::sort(actual.begin(),actual.end());std::sort(expected.begin(),expected.end());npm::need(actual==expected,"BT008","Store ZIP must contain the exact pinned nine files");
    for(unsigned i=0;i<9;++i){const ZipEntry& entry=zip.entry(npm::storeNames[i]);npm::need(entry.size==npm::storeSizes[i],"BT008","Store member size differs");HashSink sink;zip.stream(entry,sink);npm::need(sink.finish()==npm::storeHashes[i],"BT008","Store member hash differs");}
    npm::need(npm::shaBytes(zip.text("bootstrap.npm",16384))==npm::storeKitDigest,"BT008","Store kit differs");
    npm::need(zip.text("NpmManager.manifest",16384).find("<autoStart>no</autoStart>")!=std::string::npos,"BT008","Store autostart must remain off");
}
}
#endif
