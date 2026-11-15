// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_REGISTERED_START_HPP
#define NBTPM_REGISTERED_START_HPP
#include "../hmi/start_guard.hpp"
#include "operation_lock.hpp"
namespace npm {
// Narrow recovery of an expired, reserved trial of this exact store build.
// The permanent journal prevents replay, including after process death.
class RegisteredStart {
    Layout layout;
    OperationLock operation;
    std::string trial, arm, checkpoint, fp;
    bool begun, renewed;
    RegisteredStart(const RegisteredStart&);
    RegisteredStart& operator=(const RegisteredStart&);
    std::string file(const char* name) const { return layout.settingsRoot.file(name); }
    std::string privateRead(const char* name, unsigned limit) const {
        std::string p=file(name);path(p);struct stat s=regular(p,limit);
        need(s.st_uid==geteuid() && (s.st_mode&07777)==0600 && s.st_nlink==1,"PM026","Unsafe registered-start state");
        return read(p,limit);
    }
    void stops() const {
        const char* denied[]={"hmi-disabled","hmi-attempt","volume-uncertain"};
        for(unsigned i=0;i<3;++i)need(!exists(file(denied[i])),"PM026","Stop or native-attempt marker blocks registered start");
        need(!exists(layout.state+"/pending"),"PM026","Pending transaction blocks registered start");
        need(!exists(parent(layout.settings())+"/nbtpm-bootstrap.lock") &&
             !exists(layout.state+"-plugin.lock"),"PM026","Installation lock blocks registered start");
        std::vector<std::string> mounts=entries(layout.root+"/mnt");
        for(size_t i=0;i<mounts.size();++i)if(mounts[i].substr(0,5)=="umass"){
            std::string p=layout.root+"/mnt/"+mounts[i]+"/NBT_SAFE_MODE";path(p);
            need(!exists(p),"PM022","USB safe mode blocks registered start");
        }
    }
    void candidate() const {
        const std::string folder=layout.plugins+"/NpmManager/";
        const char* names[]={"NpmManager.manifest","libNpmManager.so","NpmManager.xml","NpmManager_ALL_Texts.zip","NpmManager_ALL_Images.zip"};
        const char* hashes[]={"f1ebeb58de1442dd86a4735d73453e51e8d9025b00c01db23de772efa9c10094",
            "4d37427d55d0787cc80a1dc57e0fa47c90851c673d02f2cccb25561293b5f40b",
            "0240cf5d7b7ed6a54f9daa44182a531458e244d799536588e77f3a9b82803c6d",
            "6e36f79a496d22c1449cf91ef4f92a6f96b2777306eccaa1c4f7ef8129b41562",
            "1c6a6feb00be25e3842e6ea67ffea2ed35428e4103cf79ac36aa7480b3e9e654"};
        for(unsigned i=0;i<5;++i){
            std::string p=folder+names[i];path(p);struct stat s=regular(p,1024*1024);
            need(s.st_uid==geteuid() && s.st_nlink==1 && !(s.st_mode&07022),
                 "PM026","Registered start is restricted to the reviewed store files");
#ifndef NBTPM_HOST
            need(sha(p)==hashes[i],"PM026","Registered start requires the pinned store build");
#endif
        }
        (void)hashes;
        const std::string core=layout.state+"/nbtpm";path(core);struct stat coreState=regular(core,2*1024*1024);
        need(coreState.st_uid==geteuid() && coreState.st_nlink==1 && !(coreState.st_mode&07022) && (coreState.st_mode&0100),
             "PM026","Unsafe initialization helper");
#ifndef NBTPM_HOST
        need(sha(core)=="9b6c81c96b362600f1f8ba178dd522506d6359ecd448bba94cae4e090d1eb730",
             "PM026","Initialization helper differs from the reviewed installed kit");
#endif
        need(deviceFingerprint(layout)==fp,"PM026","Firmware changed during registered start");
        need(privateRead("boot-trial",4096)==trial,"PM026","Trial identity changed");
        stops();
    }
public:
    explicit RegisteredStart(const Layout& l):layout(l),operation(l.settingsRoot),begun(false),renewed(false){
        fp=deviceFingerprint(layout);
#ifndef NBTPM_HOST
        need(fp=="fbf96a078cfb92ba1dccdd0e1ac98565651a40890ee45450e3fea74df82408f2" && npmApprovedHmiProfile(fp),
             "PM026","Registered-start lifecycle is not reviewed for this firmware");
#else
        need(!layout.root.empty(),"PM026","Host fixture root required");
#endif
        need(!exists(file("registered-start-attempt")) && !exists(file("registered-start.next-checkpoint")),
             "PM026","Registered start was already attempted; preserve its journal, no retry");
        trial=privateRead("boot-trial",4096);arm=privateRead("hmi-arm",256);checkpoint=privateRead("boot-attempt",256);
        const std::string folder=layout.plugins+"/NpmManager/";
        need(trial==fp+"\n"+sha(folder+"NpmManager.manifest")+"\n"+sha(folder+"libNpmManager.so")+"\n",
             "PM026","Reserved trial does not match installed files");
        std::istringstream a(arm),b(checkpoint);std::string am,bm,af,bf,extra;long at=0,bt=0,now=(long)time(NULL);
        need(bool(a>>am>>af>>at) && !(a>>extra) && bool(b>>bm>>bf>>bt) && !(b>>extra) &&
             am=="NBTPM-HMI-1" && bm=="NBTPM-BOOT-ATTEMPT-1" && af==fp && bf==fp && at==bt &&
             at>0 && now>at && now<=2147483647L && now-at>60,
             "PM026","Requires a matching expired arm/checkpoint; no active permission is replaced");
        candidate();
    }
    void begin() {
        need(!begun,"PM026","Registered start cannot be replayed");candidate();
        need(privateRead("hmi-arm",256)==arm && privateRead("boot-attempt",256)==checkpoint,
             "PM026","Reserved permission changed");
        std::string journal="NBTPM-REGISTERED-ATTEMPT-1\n"+trial+arm+checkpoint;
        writeNew(file("registered-start-attempt"),journal);sync();begun=true;
        need(privateRead("registered-start-attempt",8192)==journal,"PM026","Cannot verify attempt journal");
        need(privateRead("hmi-arm",256)==arm,"PM026","Arm changed before retirement");
        need(unlink(file("hmi-arm").c_str())==0,"PM026","Cannot retire expired arm");sync();
        stops();
    }
    // Called only after one correlated PluginUnload ResultAck(0).
    void afterUnload() {
        need(begun && !renewed,"PM026","Unexpected unload transition");candidate();
        need(!exists(file("hmi-arm")) && privateRead("boot-attempt",256)==checkpoint,
             "PM026","State changed after unload; no permission issued");
        long now=(long)time(NULL);need(now>0 && now<=2147483647L,"PM026","Invalid permission clock");
        std::ostringstream b,a;b<<"NBTPM-BOOT-ATTEMPT-1 "<<fp<<" "<<now<<"\n";
        a<<"NBTPM-HMI-1 "<<fp<<" "<<now<<"\n";
        writeNew(file("registered-start.next-checkpoint"),b.str());
        // Replace atomically: boot-attempt is never absent, even on interruption.
        need(rename(file("registered-start.next-checkpoint").c_str(),file("boot-attempt").c_str())==0,
             "PM026","Cannot publish new checkpoint");sync();
        stops();writeNew(file("hmi-arm"),a.str());sync();renewed=true;
    }
    void handoff() {
        need(begun && renewed,"PM026","Cannot hand off without a confirmed unload and new permission");
        stops();
        // onInit spawns the manager CLI, which must acquire this same lock.
        // The permanent journal and boot-attempt remain after releasing it.
        operation.releaseChecked();
    }
};
}
#endif
