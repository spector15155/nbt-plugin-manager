// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBT_GAP_WAKE_HPP
#define NBT_GAP_WAKE_HPP
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <errno.h>

namespace npm_companion {
// A pipe keeps a notification sent between inspecting state and entering poll.
// Coalescing is safe: the actual events are processed under the GAP mutex.
class GapWake {
    int fd[2];
    GapWake(const GapWake&);
    GapWake& operator=(const GapWake&);
public:
    GapWake(){
        fd[0]=fd[1]=-1;
        if(pipe(fd))return;
        for(int i=0;i<2;++i){
            if(fcntl(fd[i],F_SETFL,O_NONBLOCK)<0 || fcntl(fd[i],F_SETFD,FD_CLOEXEC)<0){
                close(fd[0]);close(fd[1]);fd[0]=fd[1]=-1;break;
            }
        }
    }
    ~GapWake(){if(fd[0]>=0){close(fd[0]);close(fd[1]);}}
    int writer()const{return fd[1];}
    static void signal(int output){
        int saved=errno;
        if(output>=0){char b=1;while(write(output,&b,1)<0 && errno==EINTR){}}
        errno=saved;
    }
    void notify()const{signal(fd[1]);}
    void wait(int ms)const{
        if(ms==0)return;
        if(fd[0]<0){usleep(500000);return;}
        pollfd event={fd[0],POLLIN,0};
        if(poll(&event,1,ms)>0){
            char bytes[128];while(read(fd[0],bytes,sizeof(bytes))>0){}
        }
    }
};
}
#endif
