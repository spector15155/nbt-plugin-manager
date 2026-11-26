// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "store_lifecycle.hpp"
#include "qnx_process.hpp"
static uint64_t inactive(unsigned pid,uint64_t started,uint64_t device,uint64_t inode){
    npm::QnxProcess process(pid);
    npm::modules::Observation observation=npm::modules::inspect(process,pid,device,inode);
    npm::modules::describe(observation,"store-remove-inactive");
    npm::need(!strcmp(npm::modules::presence(observation),"not_observed")&&(!started||started==observation.before.started),"PM036","Store is loaded or HMI module coverage is incomplete. Disable autostart, restart HU normally, and leave the store closed before removal.");
    return observation.before.started;
}
int main(int argc,char** argv){
    try{
        npm::need(argc==4||argc==5,"PM036","Expected action, operation and HMI PID");
        std::string action=argv[1],operation=argv[2];unsigned pid=0;char extra;
        std::istringstream number(argv[3]);npm::need(bool(number>>pid)&&!(number>>extra)&&pid>0,"PM036","Invalid HMI PID");
        if(action=="review-store-receipt"){npm::need(argc==5,"PM036","Expected original package identity");std::string report=npm::storeReceiptArtifacts(npm::Layout(),operation,argv[4]);fputs(report.c_str(),stdout);return 0;}
        npm::need(argc==4&&(action=="enable-store-autostart"||action=="disable-store-autostart"||action=="remove-store"),"PM036","Unknown store action");
        npm::StoreLifecycle task(npm::Layout(),operation,pid,&inactive);std::string status="complete";
        if(action=="remove-store")task.remove();else status=task.setAutostart(action=="enable-store-autostart");
        printf("NBTPM-STORE-LIFECYCLE-1\noperation=%s\naction=%s\nkit=%s\nstatus=%s\nfiles_removed=%u\nautostart=%s\nEND-NBTPM-STORE-LIFECYCLE\n",operation.c_str(),action.c_str(),task.installedKit().c_str(),status.c_str(),action=="remove-store"?9u:0u,action=="enable-store-autostart"?"on":"off");
        return 0;
    }catch(const std::exception& error){fprintf(stderr,"%s\n",error.what());return 36;}
}
