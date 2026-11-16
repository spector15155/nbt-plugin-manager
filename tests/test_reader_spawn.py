"""Exercise the production QNX branch with a capture-only spawn; no child or HU."""
from pathlib import Path
import subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
DRIVER=r'''
#include <spawn.h>
#include <signal.h>
#include <unistd.h>
#include <errno.h>
#include <assert.h>
#include <string.h>
#include <stdlib.h>
struct inheritance {unsigned flags;sigset_t sigdefault,sigmask;};
#define SPAWN_SETSIGDEF 1
#define SPAWN_SETSIGMASK 2
unsigned calls=0;bool deny=false;
pid_t spawn(const char* path,int count,const int* map,const inheritance* flags,char* const* args,char* const* env){
 ++calls;assert(!strcmp(path,"/fs/sda0/opt/nbtpm/nbtpm") && count==3 && map[0]>=0 && map[1]==19 && map[2]==19);
 assert(flags->flags==3 && sigismember(&flags->sigdefault,SIGTERM)==1 && sigismember(&flags->sigmask,SIGTERM)==0);
 assert(!strcmp(args[1],"ui") && !strcmp(args[2],"browse") && !strcmp(args[3],"123"));
 assert(!strcmp(args[4],"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb") && !args[5]);
 assert(!strcmp(env[0],"PATH=/proc/boot:/bin:/usr/bin:/sbin:/usr/sbin"));
 assert(!strcmp(env[1],"LD_LIBRARY_PATH=/boot/lib:/lib:/usr/lib:/fs/sda0/opt/sys/lib"));
 assert(!strcmp(env[2],"LC_ALL=C") && !env[3]);
 if(deny){errno=EACCES;return -1;}return 456;
}
#define __QNX__
#include "hmi/reader_spawn.hpp"
int main(){
 setenv("LD_PRELOAD","/untrusted.so",1);setenv("DL_DEBUG","libs",1);
 pid_t child=999;assert(npmreader::launch(19,"123","bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb",child)==0 && child==456);
 deny=true;assert(npmreader::launch(19,"123","bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb",child)==EACCES && child==0);
 assert(calls==2);return 0;
}
'''
class ReaderSpawnTests(unittest.TestCase):
 def test_qnx_spawn_has_explicit_streams_signals_and_clean_loader_environment(self):
  with tempfile.TemporaryDirectory() as temp:
   source=Path(temp)/'spawn.cpp';source.write_text(DRIVER);binary=Path(temp)/'spawn'
   subprocess.run(['g++','-std=c++98','-Wall','-Wextra','-Werror','-I',str(ROOT),str(source),'-o',str(binary)],check=True)
   subprocess.run([str(binary)],check=True,timeout=10)
if __name__=='__main__':unittest.main()
