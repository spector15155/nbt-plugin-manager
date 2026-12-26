// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_STORE_BASELINE_HPP
#define NBTPM_STORE_BASELINE_HPP
#include "engine.hpp"
#include "store_install_pins.hpp"
#include "store_manifest.hpp"
namespace npm {
const char* const previousStoreHashes[]={"5e1c76788e4d2ed76b9178e43d1a778e653ad9efd908d127c657de98ee7593d0","f1ebeb58de1442dd86a4735d73453e51e8d9025b00c01db23de772efa9c10094","bb61afd73102eaaa311066d851938ea3de08a12783d6aee01dc74349d2ea1218","f5a7b7f512914b4e2ae3875a0239bd1c13a1fe5921ff124944435cfa5f0d18fe","e596ad148c8dbd9143283739ed74b2e68397564e9367885f4e1d0dbfc2ea5945","778d21bd739daab647d7b7a668c1fa9e8e91fa6765cc298d86b6cfbe99899364","9944a35072fb8014ff6f99bf06d78d257a11267297622c643d9530c8a4fb2dc4","fbe45b572c0b09aa44898bde29dbd6f34ff02cac19f8f9dbb5639b647cf9f00b","23c486a6458ed0463fc752df8f4d71fa60b3d72fd19c866743ce7388bcf34617"};
// Exact store 0.1.7 shipped in NBT Store APK 0.16.5-dev.
const char* const recentStoreHashes[]={"64d6efe0e9be17a0918492aca0893cb1dc7bb4dfb3d51d039bf2134126da092b","f1ebeb58de1442dd86a4735d73453e51e8d9025b00c01db23de772efa9c10094","3314c5e130444f3f2525fce2df93a18a1e96c50c6a2c7e88f2c996f3ed9ed326","353c8877dcb5fd83320a66499ea181dd2db8fb844f3bbca4be3c7493464cae4e","e596ad148c8dbd9143283739ed74b2e68397564e9367885f4e1d0dbfc2ea5945","2aefbf9f76106c9585245b20ceb1437cf7d46b7bd59f651e0a76008e31dccd1e","668ea13e150e98ed49396f6f524935e5958077243d71f2ea60d25c44942455bd","50ddb8224c964aacee770907e50e99ba8d4336c51ffd2c2d2b1d007c3070cfc4","44769b7356ad5c9e2500e7a591bea981cdea8c18ff65ea54edd154082843d5d3"};
// Exact 0.1.8 kit shipped in NBT Store 0.17.0 and 0.17.1.
const char* const release018StoreHashes[]={"526d76069c88c25a06b0cdd44250a2d0d0363543f613380c8a958d4574b57453","f1ebeb58de1442dd86a4735d73453e51e8d9025b00c01db23de772efa9c10094","3314c5e130444f3f2525fce2df93a18a1e96c50c6a2c7e88f2c996f3ed9ed326","353c8877dcb5fd83320a66499ea181dd2db8fb844f3bbca4be3c7493464cae4e","e596ad148c8dbd9143283739ed74b2e68397564e9367885f4e1d0dbfc2ea5945","2aefbf9f76106c9585245b20ceb1437cf7d46b7bd59f651e0a76008e31dccd1e","668ea13e150e98ed49396f6f524935e5958077243d71f2ea60d25c44942455bd","50ddb8224c964aacee770907e50e99ba8d4336c51ffd2c2d2b1d007c3070cfc4","5311f88a2a472405c78dff6a35c7742ff273b17e74ca21490acaa478bed8d572"};
// Exact 0.1.9 kit shipped in NBT Store 0.17.2 through 0.17.7.
const char* const release019StoreHashes[]={"a5189f4a460a1128a7cf163f0e82990a98ba7be43b76f0a6baea4936fb76cf0d","f1ebeb58de1442dd86a4735d73453e51e8d9025b00c01db23de772efa9c10094","3314c5e130444f3f2525fce2df93a18a1e96c50c6a2c7e88f2c996f3ed9ed326","353c8877dcb5fd83320a66499ea181dd2db8fb844f3bbca4be3c7493464cae4e","e596ad148c8dbd9143283739ed74b2e68397564e9367885f4e1d0dbfc2ea5945","31c278b2fc9725cbacaa27d2ae14b605f86db1d05c5a81556d526d5ea71d9cbc","668ea13e150e98ed49396f6f524935e5958077243d71f2ea60d25c44942455bd","50ddb8224c964aacee770907e50e99ba8d4336c51ffd2c2d2b1d007c3070cfc4","954227beec20008fad15dd02f1b5a46b7e2d99020637f94ce0654933fdb59347"};
// Exact Manager 0.1.10 shipped in NBT Store 0.17.8.
const char* const release0110StoreHashes[]={"32ff93f43df0a1dbe8cf5ec10721c4a31f346f953feaa3a5a5553d4aed23ffa0","f1ebeb58de1442dd86a4735d73453e51e8d9025b00c01db23de772efa9c10094","2a1bc0174b83647e3b13ba7373d180a76e9aef7f566a46e455f343127ba950d2","ab00f10a71d3499160990f22a0afaf1842bc8f7e4db39c222f72bb50b69c4d0f","e596ad148c8dbd9143283739ed74b2e68397564e9367885f4e1d0dbfc2ea5945","31c278b2fc9725cbacaa27d2ae14b605f86db1d05c5a81556d526d5ea71d9cbc","668ea13e150e98ed49396f6f524935e5958077243d71f2ea60d25c44942455bd","50ddb8224c964aacee770907e50e99ba8d4336c51ffd2c2d2b1d007c3070cfc4","00543784ed2a3dc521899723e0e6edbd70b9223086a21d48440870ca3d9d85cb"};
// Exact Manager 0.1.11 shipped in NBT Store 0.17.9.
const char* const release0111StoreHashes[]={"b7f41651aa111ced18e5ed20055397af3b4c09cb3cd5e847edc82c969ce050ff","f1ebeb58de1442dd86a4735d73453e51e8d9025b00c01db23de772efa9c10094","2a1bc0174b83647e3b13ba7373d180a76e9aef7f566a46e455f343127ba950d2","ab00f10a71d3499160990f22a0afaf1842bc8f7e4db39c222f72bb50b69c4d0f","e596ad148c8dbd9143283739ed74b2e68397564e9367885f4e1d0dbfc2ea5945","31c278b2fc9725cbacaa27d2ae14b605f86db1d05c5a81556d526d5ea71d9cbc","668ea13e150e98ed49396f6f524935e5958077243d71f2ea60d25c44942455bd","50ddb8224c964aacee770907e50e99ba8d4336c51ffd2c2d2b1d007c3070cfc4","2450fcb597afa3050a61b4ffbb7e0c653428005c3e48014d360da5f7e2baa66e"};
const char* const release0112StoreHashes[]={"b7f41651aa111ced18e5ed20055397af3b4c09cb3cd5e847edc82c969ce050ff","f1ebeb58de1442dd86a4735d73453e51e8d9025b00c01db23de772efa9c10094","ba411792f12bd4175d9d3a584b9aa72d970bc485b4f906113224d8620976f860","0354dd384828d93415e61aad1c602ad95224078f9f71bef527b5e1d86586f7ae","e596ad148c8dbd9143283739ed74b2e68397564e9367885f4e1d0dbfc2ea5945","31c278b2fc9725cbacaa27d2ae14b605f86db1d05c5a81556d526d5ea71d9cbc","668ea13e150e98ed49396f6f524935e5958077243d71f2ea60d25c44942455bd","50ddb8224c964aacee770907e50e99ba8d4336c51ffd2c2d2b1d007c3070cfc4","fbbc098126b4e8b67dcdc4cd7d9d5acfbb23f3ad8d452b78102ebd9d8a8e9690"};
const char* const release0114StoreHashes[]={"cc04da01f386a7fb134f3dc3ea911359599ab6a13dbb4f891e61db6cda3aaafe","f1ebeb58de1442dd86a4735d73453e51e8d9025b00c01db23de772efa9c10094","25b54b9e47e877e54739827f581046d4f44a8447f53c7a4809055e9425f9a608","b506b0a9d964559443fa66698d6e135ef7ace1c7406522942fb867b6b2a7b166","e596ad148c8dbd9143283739ed74b2e68397564e9367885f4e1d0dbfc2ea5945","14c041caf38574b4c2ae3b726b067b546ec207162a029754a1554afb23b35a2a","668ea13e150e98ed49396f6f524935e5958077243d71f2ea60d25c44942455bd","50ddb8224c964aacee770907e50e99ba8d4336c51ffd2c2d2b1d007c3070cfc4","8e614a16765e0b6a757d41a48362bdf82842de3ffe62b787303e788838486ac2"};
const char* const release0113StoreHashes[]={"9818a073c698aae59e3f58127aaa8b4086ebe36186c52fb7a3548f4a3fcc24c9","f1ebeb58de1442dd86a4735d73453e51e8d9025b00c01db23de772efa9c10094","25b54b9e47e877e54739827f581046d4f44a8447f53c7a4809055e9425f9a608","b506b0a9d964559443fa66698d6e135ef7ace1c7406522942fb867b6b2a7b166","e596ad148c8dbd9143283739ed74b2e68397564e9367885f4e1d0dbfc2ea5945","31c278b2fc9725cbacaa27d2ae14b605f86db1d05c5a81556d526d5ea71d9cbc","668ea13e150e98ed49396f6f524935e5958077243d71f2ea60d25c44942455bd","50ddb8224c964aacee770907e50e99ba8d4336c51ffd2c2d2b1d007c3070cfc4","60a6343207d59b117701de8dc0e1c917a46f4620761e121284ce2ff83e361aeb"};
const char* const release0115StoreHashes[]={"46e2167e91e6cd5b1d66b3f535f6a91c15262ac04c2c4cbdc241b33640bfba2b","f1ebeb58de1442dd86a4735d73453e51e8d9025b00c01db23de772efa9c10094","25b54b9e47e877e54739827f581046d4f44a8447f53c7a4809055e9425f9a608","b506b0a9d964559443fa66698d6e135ef7ace1c7406522942fb867b6b2a7b166","e596ad148c8dbd9143283739ed74b2e68397564e9367885f4e1d0dbfc2ea5945","0349a697ea8638d149ef59b6c0ebea5d63ccbc17ea5e53b62234e7dbd3ab782e","668ea13e150e98ed49396f6f524935e5958077243d71f2ea60d25c44942455bd","71086be71701aca0bee6723fd8b105a08c0efb7d6d7eb48d7bf2eab8620704ea","d6b240ac518dc7d4ca831daed53f69c7bfe759abaaeedde886d1ef19d830c0dc"};
const char* const release0116StoreHashes[]={"eb4486b5529bff54735a633df3675e3138d9c2aad6f8800311688ed10e0d0eee","f1ebeb58de1442dd86a4735d73453e51e8d9025b00c01db23de772efa9c10094","25b54b9e47e877e54739827f581046d4f44a8447f53c7a4809055e9425f9a608","b506b0a9d964559443fa66698d6e135ef7ace1c7406522942fb867b6b2a7b166","e596ad148c8dbd9143283739ed74b2e68397564e9367885f4e1d0dbfc2ea5945","5a695e09726b711b68d09e76f94fc3f35b781e053b9b72a125bbc41544073945","668ea13e150e98ed49396f6f524935e5958077243d71f2ea60d25c44942455bd","83acc5b2f641bb3c9b9a10dc1ae9abff08f5d60bcc8a7d133d0a5e699ecbb107","9b9dce9d368ed034ae069286794d4bfdeac605e4224e0d43fddbb1c32447ec99"};
const char* const release0117StoreHashes[]={"eb4486b5529bff54735a633df3675e3138d9c2aad6f8800311688ed10e0d0eee","f1ebeb58de1442dd86a4735d73453e51e8d9025b00c01db23de772efa9c10094","25b54b9e47e877e54739827f581046d4f44a8447f53c7a4809055e9425f9a608","b506b0a9d964559443fa66698d6e135ef7ace1c7406522942fb867b6b2a7b166","e596ad148c8dbd9143283739ed74b2e68397564e9367885f4e1d0dbfc2ea5945","23b8dbe9c4f5fe6fd855583376ba893688d3f0291fd6331420dfb1e55ea091b3","668ea13e150e98ed49396f6f524935e5958077243d71f2ea60d25c44942455bd","83acc5b2f641bb3c9b9a10dc1ae9abff08f5d60bcc8a7d133d0a5e699ecbb107","521ab89f8f61ab01f381fe0cb3c1d98c0ebcc5da6156ed599b475e961c1fca63"};
const char* const release0119StoreHashes[]={"68b0eb058402718ce324cdec695867a79941486050590d284126cc244f2591f4","f1ebeb58de1442dd86a4735d73453e51e8d9025b00c01db23de772efa9c10094","25b54b9e47e877e54739827f581046d4f44a8447f53c7a4809055e9425f9a608","b506b0a9d964559443fa66698d6e135ef7ace1c7406522942fb867b6b2a7b166","e596ad148c8dbd9143283739ed74b2e68397564e9367885f4e1d0dbfc2ea5945","23b8dbe9c4f5fe6fd855583376ba893688d3f0291fd6331420dfb1e55ea091b3","668ea13e150e98ed49396f6f524935e5958077243d71f2ea60d25c44942455bd","83acc5b2f641bb3c9b9a10dc1ae9abff08f5d60bcc8a7d133d0a5e699ecbb107","aa198a3dc788fea9337014021898f58c1107829f0c65e2a799cffdbd76816fd0"};
const char* const release0120StoreHashes[]={"8144083a7739bafb5db2e9fc507bc15e008d38785c0fd1ccf24f79b7bd40e3d6","f1ebeb58de1442dd86a4735d73453e51e8d9025b00c01db23de772efa9c10094","25b54b9e47e877e54739827f581046d4f44a8447f53c7a4809055e9425f9a608","b506b0a9d964559443fa66698d6e135ef7ace1c7406522942fb867b6b2a7b166","e596ad148c8dbd9143283739ed74b2e68397564e9367885f4e1d0dbfc2ea5945","ec03cd9e1748cc653a615e05b4bba3e53e8f8e2779ed8a25520270b10ec52287","668ea13e150e98ed49396f6f524935e5958077243d71f2ea60d25c44942455bd","83acc5b2f641bb3c9b9a10dc1ae9abff08f5d60bcc8a7d133d0a5e699ecbb107","936312201f7ccff9d790e487665bee65a186a14acdd523ee494dbc0912a11724"};
const char* const release0121StoreHashes[]={"04841304e221ebbdfc5ba34d6fc96d09f19434968cc347effac0c57f96df2cd9","f1ebeb58de1442dd86a4735d73453e51e8d9025b00c01db23de772efa9c10094","25b54b9e47e877e54739827f581046d4f44a8447f53c7a4809055e9425f9a608","b506b0a9d964559443fa66698d6e135ef7ace1c7406522942fb867b6b2a7b166","e596ad148c8dbd9143283739ed74b2e68397564e9367885f4e1d0dbfc2ea5945","903195de2e2356e1cbaa363988a152d339505097701fd0e2a1e6c092dcdcd5e0","668ea13e150e98ed49396f6f524935e5958077243d71f2ea60d25c44942455bd","83acc5b2f641bb3c9b9a10dc1ae9abff08f5d60bcc8a7d133d0a5e699ecbb107","82f7a646a5850e933c68373febf23a16b2d26ad71c21cc04ddc08fa8b440974a"};
const char* const release0122StoreHashes[]={"69cf22fb16f7d6b2a8045e60ff01fd59cd129bfff905acd693d30e5b3483d4cd","f1ebeb58de1442dd86a4735d73453e51e8d9025b00c01db23de772efa9c10094","25b54b9e47e877e54739827f581046d4f44a8447f53c7a4809055e9425f9a608","b506b0a9d964559443fa66698d6e135ef7ace1c7406522942fb867b6b2a7b166","e596ad148c8dbd9143283739ed74b2e68397564e9367885f4e1d0dbfc2ea5945","903195de2e2356e1cbaa363988a152d339505097701fd0e2a1e6c092dcdcd5e0","668ea13e150e98ed49396f6f524935e5958077243d71f2ea60d25c44942455bd","83acc5b2f641bb3c9b9a10dc1ae9abff08f5d60bcc8a7d133d0a5e699ecbb107","4257cff90624c836c495efdd13a9f32974a1385907b1b7cd3a701fea1b1c8853"};
const char* const release0123StoreHashes[]={"9d84d5691ab0ea9c4f04eee860d66c07542261b7598818343cb00a5eb1c11352","f1ebeb58de1442dd86a4735d73453e51e8d9025b00c01db23de772efa9c10094","8095dfb9416efe3a4bf953f7ecf9f796989bf861e70eb95fad76fa5c4e8e678c","b506b0a9d964559443fa66698d6e135ef7ace1c7406522942fb867b6b2a7b166","e596ad148c8dbd9143283739ed74b2e68397564e9367885f4e1d0dbfc2ea5945","8a984bd1f1374b322e91f3caa27e29a5ae9694b77bc0e1e3f4615336e9677e0e","668ea13e150e98ed49396f6f524935e5958077243d71f2ea60d25c44942455bd","83acc5b2f641bb3c9b9a10dc1ae9abff08f5d60bcc8a7d133d0a5e699ecbb107","3e661677246d6258219b7d26d781ace93b8b3335981f5007aa332becac83207b"};
const char* const release0124StoreHashes[]={"6bc2354a26c4b690ca7986967d230e0b2dee82913a5eabd9814b7d82e8330c2e","f1ebeb58de1442dd86a4735d73453e51e8d9025b00c01db23de772efa9c10094","036413e0ad923842b11a72cf218d51774ebfa2ca42a527dfbdcba6e6b7311639","b506b0a9d964559443fa66698d6e135ef7ace1c7406522942fb867b6b2a7b166","e596ad148c8dbd9143283739ed74b2e68397564e9367885f4e1d0dbfc2ea5945","f6dc321db0211c1e2cd46b64a00522f69892379778e620eae2edb0f5a1ca1ebd","668ea13e150e98ed49396f6f524935e5958077243d71f2ea60d25c44942455bd","83acc5b2f641bb3c9b9a10dc1ae9abff08f5d60bcc8a7d133d0a5e699ecbb107","114d6e60f7ee1465d3c82611350bafba86826e50c0127840589cdf3eb31e7d34"};
inline const char* const* storeHashesForKit(const std::string& kit){
    if(kit==storeKitDigest)return storeHashes;
    if(kit==previousStoreHashes[8])return previousStoreHashes;
    if(kit==recentStoreHashes[8])return recentStoreHashes;
    if(kit==release018StoreHashes[8])return release018StoreHashes;
    if(kit==release019StoreHashes[8])return release019StoreHashes;
    if(kit==release0110StoreHashes[8])return release0110StoreHashes;
    if(kit==release0111StoreHashes[8])return release0111StoreHashes;
    if(kit==release0112StoreHashes[8])return release0112StoreHashes;
    if(kit==release0114StoreHashes[8])return release0114StoreHashes;
    if(kit==release0116StoreHashes[8])return release0116StoreHashes;
    if(kit==release0117StoreHashes[8])return release0117StoreHashes;
    if(kit==release0119StoreHashes[8])return release0119StoreHashes;
    if(kit==release0120StoreHashes[8])return release0120StoreHashes;
    if(kit==release0121StoreHashes[8])return release0121StoreHashes;
    if(kit==release0122StoreHashes[8])return release0122StoreHashes;
    if(kit==release0123StoreHashes[8])return release0123StoreHashes;
    if(kit==release0124StoreHashes[8])return release0124StoreHashes;
    if(kit==release0115StoreHashes[8])return release0115StoreHashes;
    if(kit==release0113StoreHashes[8])return release0113StoreHashes;
    need(false,"PM030","Unknown store kit");return 0;
}
inline std::string fixedStorePath(const Layout& l,unsigned i){
    need(i<9,"PM030","Unknown store file");
    return i<5?l.plugins+"/NpmManager/"+storeNames[i]:l.state+"/"+storeNames[i];
}
inline std::string verifiedStoreKit(const Layout& l){
    bool old=true,recent=true,release018=true,release019=true,release0110=true,release0111=true,release0112=true,release0113=true,release0114=true,release0115=true,release0116=true,release0117=true,release0119=true,release0120=true,release0121=true,release0122=true,release0123=true,release0124=true,current=true;
    for(unsigned i=0;i<9;++i){
        std::string p=fixedStorePath(l,i);path(p);struct stat s=regular(p,2*1024*1024);
        need(s.st_uid==geteuid() && s.st_nlink==1 && !(s.st_mode&07022),"PM030","Unsafe store file");
        std::string digest=storeFileDigest(p,i);
        old=old && digest==previousStoreHashes[i];recent=recent && digest==recentStoreHashes[i];
        release018=release018 && digest==release018StoreHashes[i];release019=release019 && digest==release019StoreHashes[i];
        release0110=release0110 && digest==release0110StoreHashes[i];
        release0111=release0111 && digest==release0111StoreHashes[i];
        release0112=release0112 && digest==release0112StoreHashes[i];
        release0114=release0114 && digest==release0114StoreHashes[i];
        release0116=release0116 && digest==release0116StoreHashes[i];
        release0117=release0117 && digest==release0117StoreHashes[i];
        release0119=release0119 && digest==release0119StoreHashes[i];
        release0120=release0120 && digest==release0120StoreHashes[i];
        release0121=release0121 && digest==release0121StoreHashes[i];
        release0122=release0122 && digest==release0122StoreHashes[i];
        release0123=release0123 && digest==release0123StoreHashes[i];
        release0124=release0124 && digest==release0124StoreHashes[i];
        release0115=release0115 && digest==release0115StoreHashes[i];
        release0113=release0113 && digest==release0113StoreHashes[i];
        current=current && digest==storeHashes[i];
    }
    need(old || recent || release018 || release019 || release0110 || release0111 || release0112 || release0113 || release0114 || release0115 || release0116 || release0117 || release0119 || release0120 || release0121 || release0122 || release0123 || release0124 || current,"PM030","Store does not match a pinned old/new kit");
    if(current)return storeKitDigest;
    if(release0111)return release0111StoreHashes[8];
    if(release0112)return release0112StoreHashes[8];
    if(release0114)return release0114StoreHashes[8];
    if(release0116)return release0116StoreHashes[8];
    if(release0117)return release0117StoreHashes[8];
    if(release0119)return release0119StoreHashes[8];
    if(release0120)return release0120StoreHashes[8];
    if(release0121)return release0121StoreHashes[8];
    if(release0122)return release0122StoreHashes[8];
    if(release0123)return release0123StoreHashes[8];
    if(release0124)return release0124StoreHashes[8];
    if(release0115)return release0115StoreHashes[8];
    if(release0113)return release0113StoreHashes[8];
    if(release0110)return release0110StoreHashes[8];
    if(release019)return release019StoreHashes[8];
    if(release018)return release018StoreHashes[8];
    return recent?recentStoreHashes[8]:previousStoreHashes[8];
}
}
#endif
