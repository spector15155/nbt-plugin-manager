// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_READER_SPAWN_HPP
#define NBTPM_READER_SPAWN_HPP
#include <spawn.h>
#include <signal.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <string.h>
namespace npmreader {
inline int launch(int log,const char* parent,const char* request,pid_t& child){
    child=0;int input=open("/dev/null",O_RDONLY);if(input<0)return errno;
    char* args[]={(char*)"/fs/sda0/opt/nbtpm/nbtpm",(char*)"ui",(char*)"browse",(char*)parent,(char*)request,0};
    // No HMI loader overrides, preloads, debug output targets or control options.
    char* env[]={(char*)"PATH=/proc/boot:/bin:/usr/bin:/sbin:/usr/sbin",
        (char*)"LD_LIBRARY_PATH=/boot/lib:/lib:/usr/lib:/fs/sda0/opt/sys/lib",(char*)"LC_ALL=C",0};
    int rc=0;
#ifdef __QNX__
    int fds[]={input,log,log};struct inheritance inherited;memset(&inherited,0,sizeof(inherited));
    inherited.flags=SPAWN_SETSIGDEF|SPAWN_SETSIGMASK;
    sigfillset(&inherited.sigdefault);sigemptyset(&inherited.sigmask);
    pid_t spawned=spawn(args[0],3,fds,&inherited,args,env);
    if(spawned<0)rc=errno;else child=spawned;
#else
    posix_spawn_file_actions_t actions;rc=posix_spawn_file_actions_init(&actions);
    if(!rc){
        rc=posix_spawn_file_actions_adddup2(&actions,input,0);
        if(!rc)rc=posix_spawn_file_actions_adddup2(&actions,log,1);
        if(!rc)rc=posix_spawn_file_actions_adddup2(&actions,log,2);
        if(!rc && input>2)rc=posix_spawn_file_actions_addclose(&actions,input);
        if(!rc && log>2)rc=posix_spawn_file_actions_addclose(&actions,log);
        if(!rc)rc=posix_spawn(&child,args[0],&actions,0,args,env);
        posix_spawn_file_actions_destroy(&actions);
    }
#endif
    close(input);if(rc)child=0;return rc;
}
inline int launchPluginAction(int output,const char* action,const char* parent,const char* argument,pid_t& child){
    child=0;int input=open("/dev/null",O_RDONLY);if(input<0)return errno;
    char* args[]={(char*)"/fs/sda0/opt/nbtpm/nbtpm",(char*)"ui",(char*)action,(char*)parent,(char*)argument,0};
    char* env[]={(char*)"PATH=/proc/boot:/bin:/usr/bin:/sbin:/usr/sbin",
        (char*)"LD_LIBRARY_PATH=/boot/lib:/lib:/usr/lib:/fs/sda0/opt/sys/lib",(char*)"LC_ALL=C",0};
    int rc=0;
#ifdef __QNX__
    int fds[]={input,output,output};struct inheritance inherited;memset(&inherited,0,sizeof(inherited));
    inherited.flags=SPAWN_SETSIGDEF|SPAWN_SETSIGMASK;
    sigfillset(&inherited.sigdefault);sigemptyset(&inherited.sigmask);
    pid_t spawned=spawn(args[0],3,fds,&inherited,args,env);
    if(spawned<0)rc=errno;else child=spawned;
#else
    posix_spawn_file_actions_t actions;rc=posix_spawn_file_actions_init(&actions);
    if(!rc){
        rc=posix_spawn_file_actions_adddup2(&actions,input,0);
        if(!rc)rc=posix_spawn_file_actions_adddup2(&actions,output,1);
        if(!rc)rc=posix_spawn_file_actions_adddup2(&actions,output,2);
        if(!rc && input>2)rc=posix_spawn_file_actions_addclose(&actions,input);
        if(!rc && output>2)rc=posix_spawn_file_actions_addclose(&actions,output);
        if(!rc)rc=posix_spawn(&child,args[0],&actions,0,args,env);
        posix_spawn_file_actions_destroy(&actions);
    }
#endif
    close(input);if(rc)child=0;return rc;
}
inline int launchPlugin(int output,const char* parent,const char* id,bool unload,pid_t& child){
    return launchPluginAction(output,unload?"plugin-unload":"plugin-load",parent,id,child);
}
}
#endif
