"""Real process contention on temporary ordinary files; no vehicle or remount operations."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT=Path(__file__).resolve().parents[1]
DRIVER=r'''
#include "settings.hpp"
#include <iostream>
#include <stdarg.h>
extern "C" int __real_statvfs(const char*,struct statvfs*);
extern "C" int __wrap_statvfs(const char* path,struct statvfs* state){
    int result=__real_statvfs(path,state);
    if(result==0 && getenv("NBTPM_TEST_READONLY"))state->f_flag|=ST_RDONLY;
    return result;
}
int fixtureFcntl(int fd,int command,...) {
    va_list args;va_start(args,command);int result;
    if(command==F_SETLK || command==F_GETLK){
        struct flock* value=va_arg(args,struct flock*);
        if(getenv("NBTPM_TEST_UNSUPPORTED_LOCK")){errno=ENOSYS;result=-1;}
        else result=::fcntl(fd,command,value);
    }else result=::fcntl(fd,command,va_arg(args,int));
    va_end(args);return result;
}
#define fcntl fixtureFcntl
#include "operation_lock.hpp"
#undef fcntl
int main(int argc,char** argv){
 try{
    npm::SettingsRoot settings(argv[1]);
    if(std::string(argv[2])=="inspect"){npm::describeOperationEnvironment(settings,argv[1],std::cout);return 0;}
    npm::OperationLock operation(settings);std::cout<<"LOCKED"<<std::endl;
    if(std::string(argv[2])=="hold"){std::string line;std::getline(std::cin,line);}
    return 0;
 }catch(const std::exception& error){std::cerr<<error.what();return 1;}
}
'''

class OperationLockTests(unittest.TestCase):
 @classmethod
 def setUpClass(cls):
  cls.build=tempfile.TemporaryDirectory();cls.addClassCleanup(cls.build.cleanup)
  source=Path(cls.build.name)/'driver.cpp';source.write_text(DRIVER)
  cls.binary=Path(cls.build.name)/'driver'
  subprocess.run(['g++','-std=gnu++98','-Wno-deprecated-declarations','-I',str(ROOT/'src'),str(source),'-lcrypto','-Wl,--wrap=statvfs','-o',str(cls.binary)],check=True)

 def setUp(self):
  self.temp=tempfile.TemporaryDirectory();self.addCleanup(self.temp.cleanup);self.root=Path(self.temp.name)
  self.base=self.root/'fs/sda1/opt/nbtpm';self.base.mkdir(parents=True,mode=0o700)
  (self.root/'var').symlink_to('/fs/sda1');(self.root/'dev/shmem').mkdir(parents=True)
  self.lock=self.base/'operation.lock'

 def run_lock(self,action='once',**extra):
  env=os.environ.copy();env.pop('NBTPM_TEST_UNSUPPORTED_LOCK',None);env.pop('NBTPM_TEST_READONLY',None);env.update(extra)
  return subprocess.run([str(self.binary),str(self.root),action],capture_output=True,text=True,env=env,timeout=10)

 def test_two_processes_serialize_and_file_is_not_unlinked_on_release(self):
  process=subprocess.Popen([str(self.binary),str(self.root),'hold'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
  try:
   self.assertEqual(process.stdout.readline().strip(),'LOCKED')
   inode=self.lock.stat().st_ino
   result=self.run_lock();self.assertEqual(result.returncode,1);self.assertIn('phase=fcntl_setlk errno=',result.stderr)
   info=self.run_lock('inspect');self.assertIn('held=1 owner_pid='+str(process.pid),info.stdout)
   process.communicate('release\n',timeout=10)
   self.assertEqual(self.run_lock().returncode,0)
   self.assertEqual(self.lock.stat().st_ino,inode);self.assertEqual(self.lock.stat().st_mode&0o777,0o600)
   self.assertEqual(self.lock.read_bytes(),b'');self.assertFalse((self.root/'dev/shmem/nbtpm.lock').exists())
  finally:
   if process.poll() is None:process.kill()
   process.communicate()

 def test_process_death_releases_kernel_lock_without_removing_state(self):
  process=subprocess.Popen([str(self.binary),str(self.root),'hold'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
  try:
   self.assertEqual(process.stdout.readline().strip(),'LOCKED');inode=self.lock.stat().st_ino
   process.kill();process.communicate(timeout=10)
   self.assertEqual(self.run_lock().returncode,0);self.assertEqual(self.lock.stat().st_ino,inode)
  finally:
   if process.poll() is None:process.kill()
   process.communicate()

 def test_inspection_is_read_only_and_unsupported_backend_never_falls_back(self):
  self.assertEqual(self.run_lock('inspect').returncode,0);self.assertFalse(self.lock.exists())
  result=self.run_lock(NBTPM_TEST_UNSUPPORTED_LOCK='1')
  self.assertEqual(result.returncode,1);self.assertIn('phase=fcntl_setlk errno=',result.stderr)
  self.assertFalse((self.root/'dev/shmem/nbtpm.lock').exists())
  self.assertEqual(self.run_lock().returncode,0)

 def test_symlink_hardlink_wrong_mode_and_nonempty_file_are_never_replaced(self):
  outside=self.root/'keep';outside.write_bytes(b'keep')
  self.lock.symlink_to(outside);self.assertEqual(self.run_lock().returncode,1);self.assertEqual(outside.read_bytes(),b'keep');self.lock.unlink()
  os.link(outside,self.lock);self.assertEqual(self.run_lock().returncode,1);self.lock.unlink()
  for data,mode in ((b'data',0o600),(b'',0o644),(b'',0o660),(b'',0o4600)):
   self.lock.write_bytes(data);self.lock.chmod(mode);result=self.run_lock()
   self.assertEqual(result.returncode,1);self.assertIn('metadata_before',result.stderr);self.assertEqual(self.lock.read_bytes(),data);self.lock.unlink()

 def test_readonly_settings_are_reported_before_any_lock_file_is_created(self):
  result=self.run_lock(NBTPM_TEST_READONLY='1');self.assertEqual(result.returncode,1)
  self.assertIn('phase=volume_readonly errno=',result.stderr);self.assertFalse(self.lock.exists())
  result=self.run_lock('inspect',NBTPM_TEST_READONLY='1');self.assertIn('readonly=1',result.stdout)
  self.assertFalse(self.lock.exists())

if __name__=='__main__':unittest.main()
