// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_COMPANION_PROCESS_TABLE_HPP
#define NBTPM_COMPANION_PROCESS_TABLE_HPP
#include "../src/fs.hpp"
#include <spawn.h>
#include <signal.h>
#include <poll.h>
#include <sys/wait.h>
#include <stdint.h>
namespace npmcompanion {
inline uint64_t nowMs(){struct timespec t;npm::need(clock_gettime(CLOCK_MONOTONIC,&t)==0,"BT006","Monotonic clock unavailable");return uint64_t(t.tv_sec)*1000+t.tv_nsec/1000000;}
inline std::vector<unsigned> parseProcesses(const std::string& text,const std::string& requested){
    npm::need(text.size()<=16384,"BT006","Process output limit");std::istringstream lines(text);std::string line;std::vector<unsigned> pids;
    bool first=true;
    while(std::getline(lines,line)){
        if(line.find_first_not_of(" \r\t")==std::string::npos)continue;
        std::istringstream row(line);std::string pid,name,extra;bool pair=bool(row>>pid>>name) && !(row>>extra);
        if(first && pair && pid=="pid" && name=="name"){first=false;continue;}first=false;
        npm::need(pair && !pid.empty() && pid.size()<=10 && pid.find_first_not_of("0123456789")==std::string::npos,"BT006","Unrecognized process record: "+line.substr(0,160));
        errno=0;unsigned long id=strtoul(pid.c_str(),0,10);npm::need(errno!=ERANGE,"BT006","Process PID overflow");size_t slash=name.rfind('/');if(slash!=std::string::npos)name=name.substr(slash+1);
        npm::need(id>0 && id<=2147483647UL && name==requested,"BT006","Process identity differs");
        if(std::find(pids.begin(),pids.end(),unsigned(id))==pids.end())pids.push_back(unsigned(id));
    }
    return pids;
}
#ifdef __QNX__
inline std::vector<unsigned> processes(const std::string& name){
    npm::need(name=="HmiMain3D" || name=="nbt-aad","BT006","Unsupported process query");
    const char* program=0;const char* paths[]={"/proc/boot/pidin","/bin/pidin","/usr/bin/pidin"};
    for(unsigned i=0;i<3;++i)if(access(paths[i],X_OK)==0){program=paths[i];break;}
    npm::need(program!=0,"BT006","pidin unavailable");
    int descriptors[2];npm::need(pipe(descriptors)==0,"BT006","Cannot create process query pipe");
    int null=open("/dev/null",O_RDWR);if(null<0){close(descriptors[0]);close(descriptors[1]);throw npm::Error("BT006","Cannot open null stream");}
    int map[]={null,descriptors[1],null};inheritance inherited;memset(&inherited,0,sizeof(inherited));inherited.flags=SPAWN_SETSIGMASK|SPAWN_SETSIGDEF;sigemptyset(&inherited.sigmask);sigfillset(&inherited.sigdefault);
    char* args[]={(char*)program,(char*)"-p",(char*)name.c_str(),(char*)"-F",(char*)"%a %n",0};
    char* env[]={(char*)"PATH=/proc/boot:/bin:/usr/bin",(char*)"LC_ALL=C",0};
    pid_t child=spawn(program,3,map,&inherited,args,env);close(null);close(descriptors[1]);
    if(child<0){close(descriptors[0]);throw npm::Error("BT006","Cannot inspect process table");}
    fcntl(descriptors[0],F_SETFL,O_NONBLOCK);std::string output;uint64_t deadline=nowMs()+3000;bool done=false;
    try{
        while(!done){
            npm::need(nowMs()<deadline,"BT006","Process query timed out");pollfd p={descriptors[0],POLLIN,0};int ready=poll(&p,1,100);
            if(ready<0 && errno==EINTR)continue;npm::need(ready>=0,"BT006","Process query poll failed");if(!ready)continue;
            char buffer[1024];ssize_t n=::read(descriptors[0],buffer,sizeof(buffer));
            if(n<0 && (errno==EINTR || errno==EAGAIN))continue;npm::need(n>=0,"BT006","Process query read failed");
            if(!n)done=true;else {npm::need(output.size()+n<=16384,"BT006","Process output limit");output.append(buffer,n);}
        }
        int status=0;pid_t got;
        do{got=waitpid(child,&status,WNOHANG);if(!got){npm::need(nowMs()<deadline,"BT006","Process query completion timed out");usleep(1000);}}while(!got || (got<0 && errno==EINTR));
        npm::need(got==child && WIFEXITED(status) && WEXITSTATUS(status)==0,"BT006","Process query failed");
    }catch(...){close(descriptors[0]);waitpid(child,0,WNOHANG);throw;}
    close(descriptors[0]);return parseProcesses(output,name);
}
#endif
}
#endif
