// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_STOCK_SSH_HPP
#define NBTPM_STOCK_SSH_HPP
#include "process_table.hpp"
namespace npmcompanion {
// No caller-supplied command, configuration, credentials or service endpoint.
inline std::string stockSshScript(){return
    "PATH=/proc/boot:/bin:/usr/bin:/sbin:/usr/sbin:/opt/os/bin:/opt/sys/bin; export PATH\n"
    "LD_LIBRARY_PATH=/boot/lib:/lib:/usr/lib:/opt/os/lib:/opt/sys/lib; export LD_LIBRARY_PATH\n"
    "LC_ALL=C; export LC_ALL\n"
    "running() {\n"
    "  pidin -p sshd -F '%a %n' 2>/dev/null | (\n"
    "    found=1\n"
    "    while read -r pid name rest; do\n"
    "      case \"$pid\" in ''|*[!0-9]*|0) continue ;; esac\n"
    "      case \"$name\" in sshd|*/sshd) found=0 ;; esac\n"
    "    done\n"
    "    exit \"$found\"\n"
    "  )\n"
    "}\n"
    "if running; then echo 'Stock SSH server is already running.'; exit 0; fi\n"
    "server=$(command -v sshd 2>/dev/null)\n"
    "if [ -z \"$server\" ]; then for p in /usr/sbin/sshd /proc/boot/sshd /opt/sys/bin/sshd /opt/os/bin/sshd; do if [ -x \"$p\" ]; then server=$p; break; fi; done; fi\n"
    "[ -n \"$server\" ] && [ -x \"$server\" ] || { echo 'Stock sshd was not found.'; exit 1; }\n"
    "\"$server\" </dev/null >/dev/null 2>&1 || { echo 'Stock sshd refused to start; check its existing configuration and host keys.'; exit 1; }\n"
    "sleep 1\n"
    "running || { echo 'sshd was launched but its running state could not be confirmed.'; exit 1; }\n"
    "echo 'Stock SSH server started with its existing configuration and credentials.'\n";
}
struct SshCommandResult {int code;std::string output;SshCommandResult():code(-1){} };
inline SshCommandResult runSshCommand(bool jacinto){
    int channel[2];npm::need(pipe(channel)==0,"BT012","Cannot read SSH start result");
    fcntl(channel[0],F_SETFD,FD_CLOEXEC);fcntl(channel[1],F_SETFD,FD_CLOEXEC);
    int null=open("/dev/null",O_RDWR);if(null<0){close(channel[0]);close(channel[1]);throw npm::Error("BT012","Null stream unavailable");}
    std::string script=stockSshScript();const char* program="/bin/sh";
    const char* on[]={"/proc/boot/on","/bin/on","/usr/bin/on"};if(jacinto){program=0;for(unsigned i=0;i<3;++i)if(access(on[i],X_OK)==0){program=on[i];break;}}
    if(!program){close(null);close(channel[0]);close(channel[1]);throw npm::Error("BT012","QNX remote-node launcher unavailable");}
    char* local[]={(char*)program,(char*)"-c",(char*)script.c_str(),0};
    char* remote[]={(char*)program,(char*)"-f",(char*)"/net/hu-jacinto",(char*)"/bin/sh",(char*)"-c",(char*)script.c_str(),0};
    char* env[]={(char*)"PATH=/proc/boot:/bin:/usr/bin:/sbin:/usr/sbin",(char*)"LD_LIBRARY_PATH=/boot/lib:/lib:/usr/lib:/fs/sda0/opt/sys/lib",(char*)"LC_ALL=C",0};
    pid_t child=-1;
#ifdef __QNX__
    int map[]={null,channel[1],channel[1]};inheritance inherited;memset(&inherited,0,sizeof(inherited));inherited.flags=SPAWN_SETSIGMASK|SPAWN_SETSIGDEF;sigemptyset(&inherited.sigmask);sigfillset(&inherited.sigdefault);
    child=spawn(program,3,map,&inherited,jacinto?remote:local,env);
#else
    posix_spawn_file_actions_t files;posix_spawn_file_actions_init(&files);posix_spawn_file_actions_adddup2(&files,null,0);posix_spawn_file_actions_adddup2(&files,channel[1],1);posix_spawn_file_actions_adddup2(&files,channel[1],2);
    if(posix_spawn(&child,program,&files,0,jacinto?remote:local,env)!=0)child=-1;posix_spawn_file_actions_destroy(&files);
#endif
    close(null);close(channel[1]);if(child<0){close(channel[0]);throw npm::Error("BT012","Cannot launch stock SSH start command");}
    fcntl(channel[0],F_SETFL,O_NONBLOCK);SshCommandResult result;uint64_t deadline=nowMs()+7000;bool eof=false,done=false;int status=0;
    try{while(!eof || !done){
        npm::need(nowMs()<deadline,"BT012","SSH start result timed out; its state is unknown");
        if(!eof){pollfd p={channel[0],POLLIN,0};int ready=poll(&p,1,100);if(ready<0 && errno==EINTR)continue;npm::need(ready>=0,"BT012","Cannot read SSH start result");if(ready){char b[512];ssize_t n=::read(channel[0],b,sizeof(b));if(n<0 && (errno==EAGAIN || errno==EINTR))continue;npm::need(n>=0 && result.output.size()+std::max(ssize_t(0),n)<=4096,"BT012","SSH start response limit");if(!n)eof=true;else result.output.append(b,n);}}
        else usleep(10000);
        if(!done){pid_t got=waitpid(child,&status,WNOHANG);npm::need(got>=0 || errno==EINTR,"BT012","SSH start completion unknown");done=got==child;}
    }}catch(...){close(channel[0]);kill(child,SIGTERM);waitpid(child,0,WNOHANG);throw;}
    close(channel[0]);result.code=WIFEXITED(status)?WEXITSTATUS(status):-1;return result;
}
inline std::string startStockSsh(){
    SshCommandResult jacinto,omap;
    try{jacinto=runSshCommand(true);}catch(const std::exception& e){jacinto.output=e.what();}
    try{omap=runSshCommand(false);}catch(const std::exception& e){omap.output=e.what();}
    std::string report="hu-jacinto (ENET entry): "+jacinto.output+"\nhu-omap: "+omap.output;
    if(report.size()>7600)report.resize(7600);
    npm::need(jacinto.code==0 || omap.code==0,"BT012",report);
    return report+"\nNo external activation service was contacted. SSH network reachability must be checked from the client.";
}
}
#endif
