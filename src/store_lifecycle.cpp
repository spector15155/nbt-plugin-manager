// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "store_lifecycle.hpp"
#include "qnx_process.hpp"
static uint64_t inactive(unsigned pid,uint64_t started,uint64_t device,uint64_t inode){
    npm::QnxProcess process(pid);
    npm::modules::Observation observation=npm::modules::inspect(process,pid,device,inode);
    npm::modules::describe(observation,"store-remove-inactive");
    const std::string presence=npm::modules::presence(observation);
    npm::need(presence!="present","PM036","Store is loaded. Restart the HU normally and leave the store closed.");
    npm::need(presence=="not_observed"&&(!started||started==observation.before.started),"PM036","Could not confirm that the store is unloaded. Check again after the HU finishes starting.");
    return observation.before.started;
}
int main(int argc,char** argv){
    try{
        if(argc==2 && !strcmp(argv[1],"check-store-autostart")){
            fputs(npm::readStoreAutostart(npm::Layout()).c_str(),stdout);
            return 0;
        }
        npm::need(argc==4||argc==5,"PM036","Expected action, operation and HMI PID");
        std::string action=argv[1],operation=argv[2],kit,status="complete";unsigned pid=0;char extra;
        if(action=="check-store-lifecycle"){
            npm::need(argc==4,"PM036","Expected receipt action");
            std::string receipt=argv[3];
            kit=npm::confirmedStoreLifecycle(npm::Layout(),operation,receipt);
            action=receipt=="enable"?"enable-store-autostart":receipt=="disable"?"disable-store-autostart":"remove-store";
        }else{
            std::istringstream number(argv[3]);npm::need(bool(number>>pid)&&!(number>>extra)&&pid>0,"PM036","Invalid HMI PID");
            if(action=="review-store-receipt"){
                npm::need(argc==5,"PM036","Expected original package identity");
                std::string report=npm::storeReceiptArtifacts(npm::Layout(),operation,argv[4]);fputs(report.c_str(),stdout);return 0;
            }
            if(action=="check-store-removal"){
                npm::need(argc==4,"PM036","Expected removal check arguments");
                npm::StoreLifecycle task(npm::Layout(),operation,pid,&inactive);task.checkRemoval();
                printf("NBTPM-STORE-REMOVAL-READY-1\n%s\n",task.installedKit().c_str());return 0;
            }
            npm::need((argc==4&&(action=="enable-store-autostart"||action=="disable-store-autostart"||action=="remove-store")) ||
                      (argc==5&&(action=="remove-store"||action=="enable-store-autostart"||action=="disable-store-autostart")),"PM036","Unknown store action");
            npm::StoreLifecycle task(npm::Layout(),operation,pid,&inactive);
            if(argc==5)npm::need(task.installedKit()==argv[4],"PM036","Store changed after the readiness check. Check readiness again.");
            if(action=="remove-store")task.remove();else status=task.setAutostart(action=="enable-store-autostart");
            kit=task.installedKit();
        }
        printf("NBTPM-STORE-LIFECYCLE-1\noperation=%s\naction=%s\nkit=%s\nstatus=%s\nfiles_removed=%u\nautostart=%s\nEND-NBTPM-STORE-LIFECYCLE\n",operation.c_str(),action.c_str(),kit.c_str(),status.c_str(),action=="remove-store"?9u:0u,action=="enable-store-autostart"?"on":"off");
        return 0;
    }catch(const std::exception& error){fprintf(stderr,"%s\n",error.what());return 36;}
}
