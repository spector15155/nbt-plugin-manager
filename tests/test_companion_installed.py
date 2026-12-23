"""Installed enrollment, authenticated commands and the real stock-sshd script with inert tools."""
from pathlib import Path
import os, subprocess, tempfile, unittest

ROOT=Path(__file__).resolve().parents[1]
DRIVER=r'''
#define NBTPM_HOST
#define NBTPM_AGENT_BUILD_VERSION
#include "companion/installed_agent.hpp"
#include "companion/session.hpp"
#include "companion/stock_ssh.hpp"
#include <assert.h>
#include <iostream>
struct Runtime: npmcompanion::Runtime {
 int ssh,management;Runtime():ssh(0),management(0){}
 npmcompanion::RuntimeStatus status(){return npmcompanion::RuntimeStatus();}
 npm::uicatalog::Catalog inventory(){return npm::uicatalog::Catalog();}
 void validateArchive(const npmcompanion::OfferData&,const std::string&){}
 std::string commit(const npmcompanion::OfferData&,const std::string&){return "";}
 void stop(){}
 std::string startSsh(){++ssh;return "stock SSH started";}
 npmcompanion::AgentState manageAgent(const std::string& action){++management;npmcompanion::AgentState s;s.installed=action!="remove";s.autostart=action=="enable";s.message=action;return s;}
};
int main(int argc,char** argv){
 if(argc==2 && std::string(argv[1])=="--script"){std::cout<<npmcompanion::stockSshScript();return 0;}
 assert(argc==2);npm::Layout l(argv[1]);
 struct stat emptyLog;memset(&emptyLog,0,sizeof(emptyLog));emptyLog.st_mode=S_IFREG|0600;emptyLog.st_uid=geteuid();assert(npmcompanion::agentLogStat(emptyLog));emptyLog.st_mode=S_IFLNK|0600;assert(!npmcompanion::agentLogStat(emptyLog));
 npmcompanion::AgentConfig c;c.session=std::string(32,'a');c.pin=std::string(64,'b');c.firmware=std::string(64,'c');
 std::string source=l.root+"/source";npm::writeNew(source,"synthetic agent",0700);c.digest=npm::sha(source);
 // A running temporary agent must not be replaced by installation.
 int ready[2];assert(pipe(ready)==0);pid_t child=fork();assert(child>=0);
 if(!child){close(ready[0]);npmcompanion::LeaseLock lock(l.settingsRoot);char b='x';assert(write(ready[1],&b,1)==1);pause();_exit(0);}
 close(ready[1]);char b;assert(read(ready[0],&b,1)==1);close(ready[0]);bool blocked=false;
 try{npmcompanion::installAgent(l,source,c,"phone","server","private");}catch(const npm::Error&){blocked=true;}
 assert(blocked && !npm::exists(npmcompanion::agentHome(l)));kill(child,SIGTERM);waitpid(child,0,0);
 npmcompanion::AgentConfig installed=npmcompanion::installAgent(l,source,c,"phone","server","private");
 assert(installed.session==c.session && !npmcompanion::agentAutostart(l,installed));
 std::string peer(64,'d'),secret(64,'e'),another(64,'f');
 npmcompanion::OwnerBackup owners(l,c);
 assert(owners.owns(c.pin) && !owners.owns(peer));
 bool rejected=false;try{owners.change(peer,true,npm::shaBytes(secret));}catch(const npm::Error&){rejected=true;}assert(rejected);
 owners.change(c.pin,true,npm::shaBytes(secret));
 rejected=false;try{owners.change(peer,false,another);}catch(const npm::Error&){rejected=true;}assert(rejected);
 owners.change(peer,false,secret);
 npmcompanion::OwnerBackup restored(l,c);
 assert(restored.owns(c.pin) && restored.owns(peer) && !restored.owns(another));
 rejected=false;try{restored.change(another,false,secret);}catch(const npm::Error&){rejected=true;}assert(rejected);
 restored.change(peer,true,npm::shaBytes(another));
 std::string home=npmcompanion::agentHome(l);assert(npmcompanion::agentPrivate(home+"/server.key")=="private");
 // Repeated enrollment and a new process retain the installed session and keys.
 c.session=std::string(32,'d');assert(npmcompanion::installAgent(l,source,c,"phone","different","different").session==installed.session);
 c.digest=std::string(64,'f');bool update=false;
 try{npmcompanion::installAgent(l,source,c,"phone","different","different");}
 catch(const npm::Error& e){update=std::string(e.what()).find("BT012:")==0;}
 assert(update && npmcompanion::installedAgent(l).session==installed.session);
 c.pin=std::string(64,'e');bool differentPhone=false;
 try{npmcompanion::installAgent(l,source,c,"other","different","different");}
 catch(const npm::Error& e){differentPhone=std::string(e.what()).find("BT011:")==0;}
 assert(differentPhone && npmcompanion::installedAgent(l).session==installed.session);
 npm::Layout reboot(argv[1]);assert(npmcompanion::installedAgent(reboot).session==installed.session);
 assert(npmcompanion::agentPrivate(home+"/server.pem")=="server");
 assert(!npm::independentAgentEntry(l));
 npmcompanion::setAgentAutostart(l,true);
 npmcompanion::setAgentAutostart(l,true);
 assert(npm::independentAgentEntry(l) && !npm::sharedAgentEntry(l));
 assert(!npm::exists(l.plugins+"/NpmManager"));
 assert(npm::read(npm::agentEntryDir(l)+"/libNpmManagerAgent.so")==std::string("ELF\0X",5));
 assert(npmcompanion::agentAutostart(l,installed));
 // A staged update preserves the enrolled TLS identity and old executable.
 std::string upgradeSource=l.root+"/dev/shmem/next-agent";
 npm::writeNew(upgradeSource,"synthetic successor",0700);
 npmcompanion::AgentConfig nextRequest=installed;
 nextRequest.session=std::string(32,'c');nextRequest.digest=npm::sha(upgradeSource);
 npmcompanion::AgentUpdate trial(l,nextRequest.session);
 npmcompanion::AgentConfig staged=trial.prepare(upgradeSource,nextRequest);
 assert(npmcompanion::installedAgent(l).digest==installed.digest);
 assert(npmcompanion::agentPrivate(trial.stage+"/server.key")=="private");
 assert(npmcompanion::agentAutostartAt(trial.stage,staged));
 trial.activate();
 assert(npmcompanion::installedAgent(l).digest==nextRequest.digest);
 assert(npmcompanion::agentAt(trial.backup).digest==installed.digest);
 trial.restore(nextRequest);
 assert(npmcompanion::installedAgent(l).digest==installed.digest && npmcompanion::agentAutostart(l,installed));
 assert(npmcompanion::agentPrivate(home+"/server.pem")=="server");
 npmcompanion::removeAgentAt(trial.stage);
 // Recover the exact previous directory if the power drops during the swap.
 assert(npm::fileRename(home,trial.backup)==0);
 trial.restore(nextRequest);
 assert(npmcompanion::installedAgent(l).digest==installed.digest);
 assert(npmcompanion::claimAgentBoot(l,installed));assert(!npmcompanion::claimAgentBoot(l,installed));
 assert(unlink((l.root+"/dev/shmem/nbtpm-bt-boot-attempt").c_str())==0);
 npmcompanion::markAgentStopped(l);assert(!npmcompanion::claimAgentBoot(l,installed));
 npmcompanion::clearAgentStop(l);assert(npmcompanion::claimAgentBoot(l,installed));
 npmcompanion::setAgentAutostart(l,false);assert(!npm::exists(npm::agentEntryDir(l)));assert(!npmcompanion::agentAutostart(l,installed));assert(!npmcompanion::claimAgentBoot(l,installed));
 npm::writeNew(home+"/other","leave this alone");blocked=false;try{npmcompanion::removeAgent(l);}catch(const npm::Error&){blocked=true;}
 assert(blocked && npm::exists(home+"/agent") && npm::exists(home+"/server.key"));assert(unlink((home+"/other").c_str())==0);
 npmcompanion::removeAgent(l);assert(!npm::exists(home) && npm::read(source)=="synthetic agent");
 npmcompanion::Inbox inbox(l,std::string(32,'e'));Runtime runtime;npmcompanion::Session session(std::string(32,'e'),inbox,runtime,true);
 npmcompanion::Frame f;f.type=npmcompanion::SshStart;f.id=1;
 npmcompanion::Frame reply=session.dispatch(f);assert(reply.flags==1 && runtime.ssh==1);
 npmcompanion::Writer fields;fields.text("enable");f.type=npmcompanion::AgentManage;f.id=2;f.data=fields.data;
 reply=session.dispatch(f);assert(reply.flags==1 && runtime.management==1);npmcompanion::Reader response(reply.data);assert(response.number()==0);response.text(20);assert(response.number()==1 && response.number()==1);assert(response.text(20)=="enable");response.end();
 f.id=3;f.data+="trailing";reply=session.dispatch(f);assert(reply.flags==3 && runtime.management==1);
 npmcompanion::Writer bad;bad.text("shell");f.id=4;f.data=bad.data;reply=session.dispatch(f);assert(reply.flags==3 && runtime.management==1);
 f.id=5;f.type=npmcompanion::SshStart;reply=session.dispatch(f);assert(reply.flags==3 && runtime.ssh==1);
 bool replay=false;try{session.dispatch(f);}catch(const npm::Error&){replay=true;}assert(replay);
 return 0;
}
'''
class InstalledAgentTests(unittest.TestCase):
 @classmethod
 def setUpClass(cls):
    cls.temp=tempfile.TemporaryDirectory();cls.addClassCleanup(cls.temp.cleanup);cls.folder=Path(cls.temp.name)
    (cls.folder/'agent_build_version.hpp').write_text('static const char kInstalledAgentVersion[]="0.2.34-dev";')
    (cls.folder/'agent_entry_blob.hpp').write_text('static const unsigned char agentEntryBlob[]={69,76,70,0,88};')
    source=cls.folder/'driver.cpp';source.write_text(DRIVER);cls.binary=cls.folder/'driver'
    subprocess.run(['g++','-O2','-std=c++98','-Wall','-Wextra','-Werror','-Wno-deprecated-declarations','-Wno-misleading-indentation','-I',str(cls.folder),'-I',str(ROOT),str(source),'-lcrypto','-o',str(cls.binary)],check=True)
 def test_enrollment_survives_reboot_and_commands_are_correlated(self):
    root=self.folder/'hu';(root/'var/opt/nbtpm').mkdir(parents=True,mode=0o700);(root/'fs/sda1/opt').mkdir(parents=True);(root/'dev/shmem').mkdir(parents=True)
    (root/'fs/sda0/opt/hmi/ID5/data/ro/Plugins').mkdir(parents=True)
    subprocess.run([str(self.binary),str(root)],check=True,timeout=10)
 def script(self,started=False,failed=False):
    with tempfile.TemporaryDirectory() as temp:
        folder=Path(temp);tools=folder/'bin';tools.mkdir();flag=folder/'started';args=folder/'args'
        if started:flag.touch()
        (tools/'pidin').write_text('#!/bin/sh\nif [ -e "$NBT_TEST_STARTED" ]; then printf "pid name\\n42 /usr/sbin/sshd\\n"; fi\n')
        (tools/'sshd').write_text('#!/bin/sh\necho "$#" > "$NBT_TEST_ARGS"\n[ "$NBT_TEST_FAIL" != 1 ] || exit 1\ntouch "$NBT_TEST_STARTED"\n')
        for p in tools.iterdir():p.chmod(0o755)
        script=subprocess.check_output([str(self.binary),'--script'],text=True)
        script=script.replace(script.splitlines()[0],f'PATH={tools}:/usr/bin:/bin; export PATH',1)
        env=dict(os.environ,NBT_TEST_STARTED=str(flag),NBT_TEST_ARGS=str(args),NBT_TEST_FAIL='1' if failed else '0')
        result=subprocess.run(['/bin/sh','-c',script],env=env,text=True,capture_output=True,timeout=5)
        return result,args.read_text().strip() if args.exists() else None,flag.exists()
 def test_stock_ssh_already_running_does_not_start_another_server(self):
    result,args,started=self.script(started=True);self.assertEqual(result.returncode,0,result.stderr);self.assertIsNone(args);self.assertTrue(started)
 def test_stock_ssh_keeps_existing_configuration_and_credentials(self):
    result,args,started=self.script();self.assertEqual(result.returncode,0,result.stderr);self.assertEqual(args,'0');self.assertTrue(started)
 def test_stock_ssh_failure_is_not_reported_as_success(self):
    result,args,started=self.script(failed=True);self.assertNotEqual(result.returncode,0);self.assertIn('refused',result.stdout);self.assertFalse(started)
if __name__=='__main__':unittest.main()
