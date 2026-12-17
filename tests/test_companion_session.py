"""Production dispatcher with private files, commit failures and process lock contention."""
from pathlib import Path
import os,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
DRIVER=r'''
#include <unistd.h>
inline void fixtureSync(){}
#define sync fixtureSync
#include "companion/session.hpp"
#include "companion/lease_lock.hpp"
#include <assert.h>
#include <iostream>
struct Runtime: npmcompanion::Runtime {
 unsigned commits;bool fail;Runtime():commits(0),fail(false){}
 npmcompanion::RuntimeStatus status(){npmcompanion::RuntimeStatus s;s.firmware=std::string(64,'f');s.seconds=20;return s;}
 npm::uicatalog::Catalog inventory(){return npm::uicatalog::Catalog();}
 void validateArchive(const npmcompanion::OfferData&,const std::string&){}
 std::string commit(const npmcompanion::OfferData&,const std::string&){++commits;if(fail)throw npm::Error("BT009","unknown outcome");return "complete\nAcknowledged\n";}
 void stop(){}
};
std::string identity(const npmcompanion::OfferData& o){npmcompanion::Writer w;w.text(o.operation);w.text(o.digest);w.number(o.size);w.text(o.kind);w.text(o.app);w.text(o.version);return w.data;}
npmcompanion::Frame call(npmcompanion::Session& session,unsigned id,unsigned type,const std::string& data){npmcompanion::Frame f;f.id=id;f.type=type;f.data=data;return session.dispatch(f);}
int main(int argc,char** argv){try{
 assert(argc==3);npm::Layout layout(argv[1]);
 if(std::string(argv[2])!="session"){
   npmcompanion::LeaseLock lease(layout.settingsRoot);npm::OperationLock operation(layout.settingsRoot);
   std::cout<<"LOCKED"<<std::endl;if(std::string(argv[2])=="hold"){std::string line;std::getline(std::cin,line);}return 0;
 }
 npmcompanion::Inbox box(layout,std::string(32,'b'));Runtime runtime;npmcompanion::Session session(std::string(32,'b'),box,runtime);
 npmcompanion::OfferData o;o.operation=std::string(32,'a');o.kind="store";o.app="NpmManager";o.version="0.1.5";o.size=3;o.digest=npm::shaBytes("abc");
 npmcompanion::Frame result=call(session,1,npmcompanion::Status,"");assert(result.flags==1);npmcompanion::Reader state(result.data);assert(state.number()==0 && state.text(20)=="OK PING" && state.text(32)==std::string(32,'b'));
 bool refused=false;try{call(session,1,npmcompanion::Status,"");}catch(const npm::Error&){refused=true;}assert(refused);
 result=call(session,2,npmcompanion::Offer,identity(o));assert(result.flags==1);
 // An incomplete archive cannot produce commit intent or invoke the runtime.
 result=call(session,3,npmcompanion::Commit,identity(o));assert(result.flags==3 && runtime.commits==0);
 npmcompanion::Writer chunk;chunk.data=identity(o);chunk.number(0);chunk.bytes("abc");assert(call(session,4,npmcompanion::Chunk,chunk.data).flags==1);
 assert(call(session,5,npmcompanion::Verify,identity(o)).flags==1);
 runtime.fail=true;assert(call(session,6,npmcompanion::Commit,identity(o)).flags==3 && runtime.commits==1);
 assert(box.state(o).find("unknown\nInstaller error: BT009: unknown outcome")==0);
 runtime.fail=false;assert(call(session,7,npmcompanion::Commit,identity(o)).flags==3 && runtime.commits==1);
 result=call(session,8,npmcompanion::Operation,identity(o));npmcompanion::Reader operation(result.data);assert(operation.number()==0 && operation.text(20)=="OK");assert(operation.bytes(8192)==box.state(o));operation.end();
 assert(call(session,9,npmcompanion::Apply,"").flags==3 && runtime.commits==1);
 // Changed bytes under an accepted operation ID do not start another transfer.
 o.digest=std::string(64,'f');assert(call(session,10,npmcompanion::Offer,identity(o)).flags==3);
 result=call(session,11,npmcompanion::Ping,"");assert(result.flags==1);
 npmcompanion::Reader pong(result.data);assert(pong.number()==0 && pong.text(20)=="OK");pong.end();
 assert(call(session,12,npmcompanion::Ping,"junk").flags==3);
 return 0;
 }catch(const std::exception& error){std::cerr<<error.what();return 1;}}
'''
class CompanionSessionTests(unittest.TestCase):
 @classmethod
 def setUpClass(cls):
  cls.temp=tempfile.TemporaryDirectory();cls.addClassCleanup(cls.temp.cleanup);folder=Path(cls.temp.name);source=folder/'test.cpp';source.write_text(DRIVER);cls.binary=folder/'test'
  subprocess.run(['g++','-std=c++98','-DNBTPM_HOST','-Wall','-Wextra','-Werror','-Wno-deprecated-declarations','-I',str(ROOT),str(source),'-lcrypto','-o',str(cls.binary)],check=True)
 def setUp(self):
  self.sandbox=tempfile.TemporaryDirectory();self.addCleanup(self.sandbox.cleanup);self.root=Path(self.sandbox.name);self.settings=self.root/'var/opt/nbtpm';self.settings.mkdir(parents=True,mode=0o700)
 def run_agent(self,action):return subprocess.run([str(self.binary),str(self.root),action],capture_output=True,text=True,timeout=10)
 def test_commit_failure_stays_unknown_and_cannot_replay(self):
  result=self.run_agent('session');self.assertEqual(result.returncode,0,result.stderr)
 def test_one_agent_per_hu_and_transaction_lock_is_independent(self):
  process=subprocess.Popen([str(self.binary),str(self.root),'hold'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
  try:
   self.assertEqual(process.stdout.readline().strip(),'LOCKED');lock=self.settings/'bt-agent.lock';inode=lock.stat().st_ino
   result=self.run_agent('once');self.assertEqual(result.returncode,1);self.assertIn('Another temporary Bluetooth agent',result.stderr)
   process.communicate('stop\n',timeout=10);self.assertEqual(self.run_agent('once').returncode,0);self.assertEqual(lock.stat().st_ino,inode)
  finally:
   if process.poll() is None:process.kill()
   process.communicate()
 def test_unsafe_lock_is_retained_and_refused(self):
  lock=self.settings/'bt-agent.lock';outside=self.root/'keep';outside.write_text('keep');lock.symlink_to(outside)
  self.assertEqual(self.run_agent('once').returncode,1);self.assertEqual(outside.read_text(),'keep');lock.unlink()
  for content,mode in [(b'',0o644),(b'foreign',0o600)]:
   lock.write_bytes(content);lock.chmod(mode);self.assertEqual(self.run_agent('once').returncode,1);self.assertEqual(lock.read_bytes(),content);lock.unlink()
  outside.chmod(0o600);os.link(outside,lock);self.assertEqual(self.run_agent('once').returncode,1)
if __name__=='__main__':unittest.main()
