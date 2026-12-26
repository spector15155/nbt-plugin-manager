"""Real filesystem transactions with synthetic HMI identity; no vehicle or remounts."""
from pathlib import Path
import hashlib, os, re, subprocess, tempfile, unittest, zipfile

ROOT=Path(__file__).resolve().parents[1]
DRIVER=r'''
#include <unistd.h>
inline void fixtureSync(){}
#define sync fixtureSync
#include "fs.hpp"
static bool zeroRamLinks=false;
static bool qnxRamLinks=false;
int ramLstat(const char* p,struct stat* s){int rc=::lstat(p,s);if(!rc && strstr(p,"/dev/shmem/")){if(zeroRamLinks)s->st_nlink=0;if(qnxRamLinks)s->st_nlink=2;}return rc;}
int ramFstat(int fd,struct stat* s){
    int rc=::fstat(fd,s);char file[64],target[1024]={0};snprintf(file,sizeof(file),"/proc/self/fd/%d",fd);
    ssize_t count=readlink(file,target,sizeof(target)-1);
    if(!rc && count>0 && strstr(target,"/dev/shmem/")){if(zeroRamLinks)s->st_nlink=0;if(qnxRamLinks)s->st_nlink=3;}
    return rc;
}
#define lstat ramLstat
#define fstat ramFstat
#include "store_install.hpp"
#include <iostream>
static std::string mode;
static unsigned observations=0;
uint64_t inactive(unsigned,uint64_t start,uint64_t,uint64_t){
    ++observations;
    npm::need(mode!="mapped-at-unload" || observations<3,"PM029","Mapped after preparation");
    npm::need(mode!="mapped" && mode!="unresolved" && mode!="review-mapped","PM029","Synthetic mapped/incomplete observation");
    return mode=="changed" && start?start+1:1000000000ULL;
}
uint64_t livePrecheck(unsigned,uint64_t start,uint64_t,uint64_t){
    return start?start:1000000000ULL;
}
int main(int argc,char**argv){
    if(argc!=3)return 2;
    mode=argv[2];
    umask(0077); // Same private creation mask as the Android RAM launcher.
    zeroRamLinks=mode=="ram-zero-links";
    qnxRamLinks=mode=="ram-qnx-links";
    try{
        if(mode=="review-only" || mode=="review-mapped"){uint64_t start=0;bool old=false;std::cout<<npm::reviewStore(npm::Layout(argv[1]),123,inactive,start,old)<<" "<<start<<" "<<old<<"\n";return 0;}
        if(mode=="recover-preparation"){
            npm::StoreInstall recovered(npm::Layout(argv[1]),std::string(32,'b'),123,inactive,0,true);
            return 0;
        }
        npm::StoreInstall install(npm::Layout(argv[1]),std::string(32,'a'),123,inactive,
                mode=="mapped" && getenv("NBTPM_TEST_LIVE")?livePrecheck:0);
        if(install.isCurrent()){std::cout<<"CURRENT\n";return 0;}
        if(mode=="preflight-only"){std::cout<<"CHECKED\n";return 0;}
        if(mode=="fail-prepare-mount"){setenv("NBTPM_FAIL","writable-readonly",1);setenv("NBTPM_FAIL_PATH","/fs/sda0",1);}
        if(mode=="fail-prepared-readonly"){setenv("NBTPM_FAIL","readonly-query",1);setenv("NBTPM_FAIL_PATH","/fs/sda0",1);setenv("NBTPM_FAIL_NTH","2",1);}
        install.begin();
        if(mode=="prepare-only"){std::cout<<"PREPARED\n";return 0;}
        if(mode=="fail-publication"){setenv("NBTPM_FAIL","rename",1);setenv("NBTPM_FAIL_PATH","new-plugin",1);}
        if(mode=="fail-readonly"){setenv("NBTPM_FAIL","readonly-query",1);setenv("NBTPM_FAIL_PATH","/fs/sda0",1);}
        install.beforeUnload();install.afterUnload();install.handoff();std::cout<<"INSTALLED\n";return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
'''
@unittest.skipUnless((ROOT/'build/ui-preview/manager.zip').is_file() and (ROOT/'build/ui-preview/previous-manager.zip').is_file(), 'Pinned old/new integration kits required; see docs/UI_UPGRADE.md')
class StoreInstallTests(unittest.TestCase):
 @classmethod
 def setUpClass(cls):
    cls.temp=tempfile.TemporaryDirectory();cls.addClassCleanup(cls.temp.cleanup)
    folder=Path(cls.temp.name);src=folder/'install.cpp';src.write_text(DRIVER);cls.binary=folder/'install'
    subprocess.run(['g++','-std=c++98','-DNBTPM_HOST','-Wall','-Wextra','-Werror','-Wno-deprecated-declarations','-I',str(ROOT/'src'),str(src),'-lcrypto','-o',str(cls.binary)],check=True)
    with zipfile.ZipFile(ROOT/'build/ui-preview/manager.zip') as z:cls.new={n:z.read(n) for n in z.namelist()}
    with zipfile.ZipFile(ROOT/'build/ui-preview/previous-manager.zip') as z:cls.old={n:z.read(n) for n in z.namelist()}
    pins=re.findall(r'"([0-9a-f]{64})"',(ROOT/'src/store_baseline.hpp').read_text().split('recentStoreHashes')[0])
    names=['libNpmManager.so','NpmManager.manifest','NpmManager.xml','NpmManager_ALL_Texts.zip','NpmManager_ALL_Images.zip','nbtpm','nbtpm-inspect','nbtpm-boot-guard','bootstrap.npm']
    assert [hashlib.sha256(cls.old[n]).hexdigest() for n in names]==pins,'previous-manager.zip must be the exact compiled baseline, not an older kit'
    cls.digest=hashlib.sha256(cls.new['bootstrap.npm']).hexdigest()
 def fixture(self,old=True,kit=None):
    oldkit=self.old if kit is None else kit
    temp=tempfile.TemporaryDirectory();self.addCleanup(temp.cleanup);r=Path(temp.name)
    for p in ['fs/sda0/opt/hmi/ID5/data/ro/Plugins/NbtAad','fs/sda0/opt/hmi/ID5/bin','fs/sda0/opt/hmi/ID5/lib','var/opt/nbtpm','dev/shmem','mnt']:(r/p).mkdir(parents=True,exist_ok=True)
    (r/'var/opt/nbtpm').chmod(0o700)
    hashes=[]
    for n in ['bin/HmiMain3D','lib/libAppFramework.A.so','lib/libCoreFramework.A.so']:
        data=n.encode();(r/'fs/sda0/opt/hmi/ID5'/n).write_bytes(data);hashes.append(hashlib.sha256(data).hexdigest())
    fp=hashlib.sha256(('\n'.join(hashes)+'\n').encode()).hexdigest()
    (r/'fs/sda0/opt/hmi/ID5/data/ro/Plugins/NbtAad/NbtAad.manifest').write_text('stock')
    for name,data in self.new.items():
        p=r/('dev/shmem/npm-'+'a'*32+'-'+name);p.write_bytes(data);p.chmod(0o600)
        claim=p.with_name(p.name+'.claim');claim.write_text('NBTPM-PROBE-1 '+'a'*32+' '+hashlib.sha256(data).hexdigest()+' '+str(len(data))+'\n');claim.chmod(0o600)
    if old:
        plugin=r/'fs/sda0/opt/hmi/ID5/data/ro/Plugins/NpmManager';plugin.mkdir();helper=r/'fs/sda0/opt/nbtpm';helper.mkdir()
        for name,data in oldkit.items():
            p=(plugin if name.startswith(('libNpm','Npm')) else helper)/name;p.write_bytes(data);p.chmod(0o755 if name in ['libNpmManager.so','nbtpm','nbtpm-inspect','nbtpm-boot-guard'] else 0o600 if name=='bootstrap.npm' else 0o644)
        settings=r/'var/opt/nbtpm'
        state={'boot-trial':fp+'\n'+hashlib.sha256(oldkit['NpmManager.manifest']).hexdigest()+'\n'+hashlib.sha256(oldkit['libNpmManager.so']).hexdigest()+'\n',
          'hmi-attempt':fp+'\n','boot-attempt':'NBTPM-BOOT-ATTEMPT-1 '+fp+' 1000\n','registered-start-attempt':'retained old journal\n','device.conf':'NBTPM-DEVICE-1 '+fp+' deny-local-packages\n'}
        for name,data in state.items():p=settings/name;p.write_text(data);p.chmod(0o600)
    return r
 def run_install(self,r,mode='normal',ok=True):
    result=subprocess.run([str(self.binary),str(r),mode],capture_output=True,text=True,timeout=20)
    self.assertEqual(result.returncode,0 if ok else 1,result.stderr);return result
 def logged_earlier_unload(self,r,started='999999999',library='404a6939f90acd3e57aa27887cc71cd46205afbc4fdf164395aeb401b0f21abd'):
    settings=r/'var/opt/nbtpm';fp=(settings/'boot-trial').read_text().splitlines()[0]
    frame='NBTPM-STORE-UNLOAD-1\n'+fp+'\n40dc2a49ba6145e8f928514d3b5b56ce407ede15f38924f7dbb1f2c38424e8e9\n'+library+'\n262200\n'+started+'\n'
    attempt=settings/'store-unload-attempt';attempt.write_text(frame);attempt.chmod(0o600);return attempt
 def test_pre_upgrade_unload_from_supplied_log_is_retained_after_later_hmi(self):
    r=self.fixture();attempt=self.logged_earlier_unload(r);before=attempt.read_bytes()
    self.run_install(r,'review-only');self.assertEqual(attempt.read_bytes(),before)
    self.run_install(r);self.assertEqual(attempt.read_bytes(),before)
 def test_pre_upgrade_unload_still_rejects_same_or_newer_hmi_and_unknown_pairs(self):
    for started,library in [('1000000000','404a6939f90acd3e57aa27887cc71cd46205afbc4fdf164395aeb401b0f21abd'),('1000000001','404a6939f90acd3e57aa27887cc71cd46205afbc4fdf164395aeb401b0f21abd'),('999999999','0'*64),('999999999','5e1c76788e4d2ed76b9178e43d1a778e653ad9efd908d127c657de98ee7593d0')]:
        with self.subTest(started=started,library=library):
            r=self.fixture();attempt=self.logged_earlier_unload(r,started,library);before=attempt.read_bytes()
            self.run_install(r,'review-only',False);self.assertEqual(attempt.read_bytes(),before)
 def recent_kit(self):
    path=ROOT/'build/ui-preview/recent-manager.zip'
    if not path.is_file():self.skipTest('Exact 0.1.7 kit required')
    with zipfile.ZipFile(path) as z:return {n:z.read(n) for n in z.namelist()}
 def test_bluetooth_release_upgrades(self):
    import io
    found=False
    for release in ('0.1.14','0.1.20','0.2.0','0.2.1'):
        archive=ROOT/'dist'/('v'+release)/'components.zip'
        if not archive.is_file():continue
        with self.subTest(release=release):
            with zipfile.ZipFile(archive) as outer, zipfile.ZipFile(io.BytesIO(outer.read('store/manager.zip'))) as z:
                kit={n:z.read(n) for n in z.namelist()}
            if kit==self.new:continue
            found=True
            root=self.fixture(kit=kit)
            settings,history,intent=self.completed_installation(root,kit)
            self.run_install(root,'review-only')
            self.run_install(root)
            self.assertEqual((history/'completed-install-attempt').read_text(),intent)
            self.assertIn(self.digest,(settings/'store-install-attempt').read_text())
    if not found:self.skipTest('Prior release archives unavailable')
 def test_delivered_018_kit_upgrades_without_removal(self):
    path=ROOT/'build/ui-preview/release-018-manager.zip'
    if not path.is_file():self.skipTest('Exact 0.1.8 kit required')
    with zipfile.ZipFile(path) as z:kit={n:z.read(n) for n in z.namelist()}
    if hashlib.sha256(kit['bootstrap.npm']).hexdigest()==self.digest:self.skipTest('Build the successor kit first')
    root=self.fixture(kit=kit)
    settings,history,intent=self.completed_installation(root,kit)
    self.run_install(root,'review-only')
    self.run_install(root)
    self.assertEqual((history/'completed-install-attempt').read_text(),intent)
    self.assertIn(self.digest,(settings/'store-install-attempt').read_text())
 def test_delivered_019_kit_upgrades_without_removal(self):
    path=ROOT/'build/ui-preview/release019-manager.zip'
    if not path.is_file():self.skipTest('Exact 0.1.9 kit required')
    with zipfile.ZipFile(path) as z:kit={n:z.read(n) for n in z.namelist()}
    root=self.fixture(kit=kit)
    settings,history,intent=self.completed_installation(root,kit)
    self.run_install(root,'review-only')
    self.run_install(root)
    self.assertEqual((history/'completed-install-attempt').read_text(),intent)
    self.assertIn(self.digest,(settings/'store-install-attempt').read_text())
 def test_delivered_0110_kit_upgrades_without_removal(self):
    path=ROOT/'build/ui-preview/release-0110-manager.zip'
    if not path.is_file():self.skipTest('Exact 0.1.10 kit required')
    with zipfile.ZipFile(path) as z:kit={n:z.read(n) for n in z.namelist()}
    root=self.fixture(kit=kit)
    settings,history,intent=self.completed_installation(root,kit)
    self.run_install(root,'review-only')
    self.run_install(root)
    self.assertEqual((history/'completed-install-attempt').read_text(),intent)
    self.assertIn(self.digest,(settings/'store-install-attempt').read_text())
 def test_delivered_0111_kit_upgrades_without_removal(self):
    path=ROOT/'build/ui-preview/release-0111-manager.zip'
    if not path.is_file():self.skipTest('Exact 0.1.11 kit required')
    with zipfile.ZipFile(path) as z:kit={n:z.read(n) for n in z.namelist()}
    root=self.fixture(kit=kit)
    settings,history,intent=self.completed_installation(root,kit)
    self.run_install(root,'review-only')
    self.run_install(root)
    self.assertEqual((history/'completed-install-attempt').read_text(),intent)
    self.assertIn(self.digest,(settings/'store-install-attempt').read_text())
 def test_recent_predecessor_completed_history_upgrades_and_retains_backup(self):
    kit=self.recent_kit();r=self.fixture(kit=kit)
    settings,history,intent=self.completed_installation(r,kit)
    for name in ('previous-store-autostart','previous-store-autostart-attempt'):
        file=history/name;file.write_text('retained private prior autostart history\n');file.chmod(0o600)
    self.run_install(r,'review-only')
    self.run_install(r)
    self.assertEqual((history/'completed-install-attempt').read_text(),intent)
    backup=r/('fs/sda0/opt/nbtpm-store-'+'a'*32+'/old-plugin/libNpmManager.so')
    self.assertEqual(backup.read_bytes(),kit['libNpmManager.so'])
    self.assertEqual((r/'fs/sda0/opt/nbtpm/nbtpm').read_bytes(),self.new['nbtpm'])
 def test_recent_predecessor_preserves_historical_unload_and_accepts_autostart_field(self):
    r=self.fixture(kit=self.recent_kit());attempt=self.logged_earlier_unload(r);prior=attempt.read_bytes()
    manifest=r/'fs/sda0/opt/hmi/ID5/data/ro/Plugins/NpmManager/NpmManager.manifest'
    manifest.write_bytes(manifest.read_bytes().replace(b'<autoStart>no</autoStart>',b'<autoStart>yes</autoStart>'))
    self.run_install(r,'review-only');self.run_install(r)
    self.assertEqual(attempt.read_bytes(),prior)
 def test_mixed_predecessors_and_mismatched_trial_or_intent_are_refused(self):
    kit=self.recent_kit()
    for case in ('mixed','trial','intent'):
        with self.subTest(case=case):
            r=self.fixture(kit=kit);settings=r/'var/opt/nbtpm'
            if case=='mixed':(r/'fs/sda0/opt/nbtpm/nbtpm').write_bytes(self.old['nbtpm'])
            elif case=='trial':
                trial=settings/'boot-trial';trial.write_text(trial.read_text().replace(hashlib.sha256(kit['libNpmManager.so']).hexdigest(),hashlib.sha256(self.old['libNpmManager.so']).hexdigest()))
            else:self.completed_installation(r,self.old)
            self.run_install(r,ok=False)
            self.assertEqual((r/'fs/sda0/opt/hmi/ID5/data/ro/Plugins/NpmManager/libNpmManager.so').read_bytes(),kit['libNpmManager.so'])
            self.assertFalse((settings/'hmi-arm').exists())
 def test_upgrade_keeps_old_files_and_attempt_and_publishes_paired_ui(self):
    r=self.fixture();previous=(r/'var/opt/nbtpm/hmi-attempt').read_bytes();self.run_install(r)
    history=r/('var/opt/nbtpm/store-install-'+self.digest[:16]);self.assertEqual((history/'previous-hmi-attempt').read_bytes(),previous)
    self.assertTrue((history/'load-intent').is_file());self.assertTrue((r/'var/opt/nbtpm/registered-start-attempt').is_file())
    self.assertFalse((r/'var/opt/nbtpm/hmi-attempt').exists());self.assertTrue((r/'var/opt/nbtpm/hmi-arm').is_file())
    self.assertEqual((r/'fs/sda0/opt/nbtpm/nbtpm').read_bytes(),self.new['nbtpm'])
    self.assertEqual((r/('fs/sda0/opt/nbtpm-store-'+'a'*32+'/old-plugin/libNpmManager.so')).read_bytes(),self.old['libNpmManager.so'])
    self.assertFalse((r/'var/opt/nbtpm/volume-uncertain').exists())
 def test_fresh_install_creates_profile_and_one_trial(self):
    r=self.fixture(False);self.run_install(r)
    self.assertTrue((r/'var/opt/nbtpm/device.conf').is_file());self.assertTrue((r/'var/opt/nbtpm/boot-attempt').is_file())
    self.assertIn(b'<autoStart>no</autoStart>',(r/'fs/sda0/opt/hmi/ID5/data/ro/Plugins/NpmManager/NpmManager.manifest').read_bytes())
 def completed_installation(self,r,kit=None):
    oldkit=self.old if kit is None else kit
    settings=r/'var/opt/nbtpm';old_digest=hashlib.sha256(oldkit['bootstrap.npm']).hexdigest()
    old_history=settings/('store-install-'+old_digest[:16]);old_history.mkdir(mode=0o700)
    intent='NBTPM-STORE-INSTALL-1\n'+old_digest+'\n'+'b'*32+'\n'
    p=settings/'store-install-attempt';p.write_text(intent);p.chmod(0o600)
    frame='NBTPM-STORE-INSTALL-1\n'+'b'*32+'\n'+old_digest+'\n'
    for phase in ['preparing','prepared','publishing','files-installed','trial-issued','load-intent']:
        p=old_history/phase;p.write_text(frame);p.chmod(0o600)
    for marker in ['boot-trial','boot-attempt','hmi-attempt']:
        p=old_history/('previous-'+marker);p.write_bytes((settings/marker).read_bytes());p.chmod(0o600)
    return settings,old_history,intent
 def test_completed_old_installation_intent_is_preserved_before_new_kit_upgrade(self):
    r=self.fixture();settings,old_history,intent=self.completed_installation(r)
    before={p.name:p.read_bytes() for p in old_history.iterdir()};old_attempt=(settings/'hmi-attempt').read_bytes()
    result=self.run_install(r);self.assertIn('NBTPM-STORE-PREVIOUS-1',result.stderr)
    self.assertEqual((old_history/'completed-install-attempt').read_text(),intent)
    for name,data in before.items():self.assertEqual((old_history/name).read_bytes(),data)
    history=settings/('store-install-'+self.digest[:16]);self.assertTrue((history/'load-intent').is_file())
    self.assertEqual((history/'previous-hmi-attempt').read_bytes(),old_attempt)
    self.assertIn(self.digest,(settings/'store-install-attempt').read_text())
 def test_archival_alone_does_not_reset_trial_and_next_explicit_install_can_continue(self):
    r=self.fixture();settings,old_history,intent=self.completed_installation(r)
    before={name:(settings/name).read_bytes() for name in ['boot-trial','boot-attempt','hmi-attempt']}
    self.run_install(r,'preflight-only')
    for name,data in before.items():self.assertEqual((settings/name).read_bytes(),data)
    self.assertFalse((settings/'hmi-arm').exists());self.assertFalse((settings/'store-install-attempt').exists())
    self.assertEqual((old_history/'completed-install-attempt').read_text(),intent)
    self.run_install(r)
 def test_completed_history_needs_all_matching_phases_and_private_metadata(self):
    cases=['missing-'+p for p in ['preparing','prepared','publishing','files-installed','trial-issued','load-intent']]
    cases+=['wrong-phase','wrong-intent','extra-record','unsafe-history','symlink','hardlink','partial-prior-trial','volume-uncertain','active-arm','readonly-failed','archive-rename-failed']
    for case in cases:
        with self.subTest(case=case):
            r=self.fixture();settings,old_history,intent=self.completed_installation(r)
            if case.startswith('missing-'):(old_history/case[8:]).unlink()
            elif case=='wrong-phase':(old_history/'load-intent').write_text('another operation')
            elif case=='wrong-intent':(settings/'store-install-attempt').write_text(intent.replace('b'*32,'c'*32))
            elif case=='extra-record':(old_history/'unknown').write_text('extra')
            elif case=='unsafe-history':old_history.chmod(0o777)
            elif case=='symlink':p=old_history/'load-intent';p.unlink();p.symlink_to(old_history/'preparing')
            elif case=='hardlink':os.link(old_history/'load-intent',r/'extra-link')
            elif case=='partial-prior-trial':(old_history/'previous-hmi-attempt').unlink()
            elif case in ['volume-uncertain','active-arm']:
                p=settings/('hmi-arm' if case=='active-arm' else case);p.write_text('stop');p.chmod(0o600)
            env=dict(os.environ)
            if case=='readonly-failed':env.update(NBTPM_FAIL='readonly-query',NBTPM_FAIL_PATH='/fs/sda0')
            elif case=='archive-rename-failed':env.update(NBTPM_FAIL='rename',NBTPM_FAIL_PATH='store-install-attempt')
            result=subprocess.run([str(self.binary),str(r),'normal'],env=env,capture_output=True,text=True,timeout=20)
            self.assertEqual(result.returncode,1,result.stderr)
            self.assertTrue((settings/'store-install-attempt').exists());self.assertTrue((settings/'hmi-attempt').exists())
            self.assertFalse((old_history/'completed-install-attempt').exists())
            self.assertFalse((settings/('store-install-'+self.digest[:16])).exists())
            self.assertEqual((r/'fs/sda0/opt/nbtpm/nbtpm').read_bytes(),self.old['nbtpm'])
 def failed_preparation(self,r,complete=False):
    self.run_install(r,'fail-prepared-readonly' if complete else 'fail-prepare-mount',False)
    settings=r/'var/opt/nbtpm';history=settings/('store-install-'+self.digest[:16])
    # Reproduce the previous app's distinct operation. The next attempt always
    # uses a new random ID; all previous records must agree exactly.
    for p in [settings/'store-install-attempt',settings/'volume-uncertain',history/'preparing']:
        p.write_bytes(p.read_bytes().replace(b'a'*32,b'b'*32))
    if complete:(r/('fs/sda0/opt/nbtpm-store-'+'a'*32)).rename(r/('fs/sda0/opt/nbtpm-store-'+'b'*32))
    return settings,history
 def test_mount_failure_before_staging_is_archived_without_resetting_old_trial(self):
    r=self.fixture();settings,history=self.failed_preparation(r)
    old_trial=(settings/'hmi-attempt').read_bytes();self.run_install(r)
    archive=settings/('store-aborted-'+'b'*32)
    self.assertTrue((archive/'preparing').is_file());self.assertTrue((archive/'attempt').is_file());self.assertTrue((archive/'volume-uncertain').is_file())
    self.assertTrue((archive/'aborted-before-unload').is_file())
    self.assertEqual((history/'previous-hmi-attempt').read_bytes(),old_trial)
    self.assertTrue((history/'load-intent').is_file())
 def test_explicit_recovery_retains_partial_preparation_and_preserves_old_store(self):
    root=self.fixture();settings,history=self.failed_preparation(root,True)
    staging=root/('fs/sda0/opt/nbtpm-store-'+'b'*32)
    staged=staging/'new-plugin/libNpmManager.so';staged.write_bytes(b'partial')
    trial=(settings/'boot-trial').read_bytes()
    result=subprocess.run([str(self.binary),str(root),'recover-preparation'],capture_output=True,text=True,timeout=10)
    self.assertEqual(result.returncode,0,result.stderr)
    self.assertEqual(staged.read_bytes(),b'partial')
    self.assertEqual((settings/'boot-trial').read_bytes(),trial)
    self.assertFalse((settings/'volume-uncertain').exists())
    self.assertTrue((settings/('store-aborted-'+'b'*32)/'attempt').is_file())
 def test_explicit_recovery_refuses_advanced_preparation(self):
    root=self.fixture();settings,history=self.failed_preparation(root,True)
    (history/'publishing').write_text('test')
    result=subprocess.run([str(self.binary),str(root),'recover-preparation'],capture_output=True,text=True,timeout=10)
    self.assertNotEqual(result.returncode,0)
    self.assertTrue((settings/'volume-uncertain').is_file())
 def test_complete_preparation_is_verified_preserved_and_not_reused(self):
    r=self.fixture();settings,history=self.failed_preparation(r,True)
    staging=r/('fs/sda0/opt/nbtpm-store-'+'b'*32)
    old_trial=(settings/'hmi-attempt').read_bytes()
    before={str(p.relative_to(staging)):p.read_bytes() for p in staging.rglob('*') if p.is_file()}
    result=self.run_install(r)
    self.assertIn('staging_retained=1',result.stderr)
    self.assertEqual(before,{str(p.relative_to(staging)):p.read_bytes() for p in staging.rglob('*') if p.is_file()})
    archive=settings/('store-aborted-'+'b'*32)
    self.assertEqual((archive/'staging-retained').read_text(),str(staging)+'\n')
    self.assertEqual((history/'previous-hmi-attempt').read_bytes(),old_trial)
    self.assertTrue((history/'load-intent').is_file())
 def test_complete_preparation_cannot_hide_modified_partial_or_advanced_state(self):
    for case in ['corrupt-new','corrupt-backup','missing-file','extra-file','extra-dir','symlink','hardlink','permissions','unsafe-dir','phase','mount-failed','journal-write-failed']:
        with self.subTest(case=case):
            r=self.fixture();settings,history=self.failed_preparation(r,True)
            staging=r/('fs/sda0/opt/nbtpm-store-'+'b'*32)
            target=staging/'new-plugin/libNpmManager.so'
            if case=='corrupt-new':target.write_bytes(b'bad')
            elif case=='corrupt-backup':(staging/'old-helper/nbtpm').write_bytes(b'bad')
            elif case=='missing-file':target.unlink()
            elif case=='extra-file':(staging/'new-plugin/extra').write_text('extra')
            elif case=='extra-dir':(staging/'old-plugin').mkdir()
            elif case=='symlink':target.unlink();target.symlink_to(r/'fs/sda0/opt/nbtpm/nbtpm')
            elif case=='hardlink':os.link(target,r/'extra-link')
            elif case=='permissions':target.chmod(0o777)
            elif case=='unsafe-dir':(staging/'new-plugin').chmod(0o777)
            elif case=='phase':p=history/'prepared';p.write_text('advanced');p.chmod(0o600)
            env=dict(os.environ)
            if case=='mount-failed':env.update(NBTPM_FAIL='readonly-query',NBTPM_FAIL_PATH='/fs/sda0')
            elif case=='journal-write-failed':env.update(NBTPM_FAIL='fsync',NBTPM_FAIL_PATH='staging-retained')
            result=subprocess.run([str(self.binary),str(r),'normal'],env=env,capture_output=True,text=True,timeout=20)
            self.assertEqual(result.returncode,1,result.stderr)
            self.assertTrue((settings/'store-install-attempt').exists());self.assertTrue((settings/'volume-uncertain').exists())
            self.assertFalse((settings/('store-aborted-'+'b'*32)).exists());self.assertFalse((settings/'hmi-arm').exists())
            self.assertEqual((r/'fs/sda0/opt/nbtpm/nbtpm').read_bytes(),self.old['nbtpm'])
 def test_partial_preparation_or_advanced_journal_is_never_archived(self):
    for case in ['staging','phase','wrong-intent','wrong-volume','changed-kit','writable','lost-journal','lost-uncertainty','symlink']:
        with self.subTest(case=case):
            r=self.fixture();settings,history=self.failed_preparation(r)
            if case=='staging':(r/('fs/sda0/opt/nbtpm-store-'+'b'*32)).mkdir()
            elif case=='phase':p=history/'prepared';p.write_text('extra');p.chmod(0o600)
            elif case=='wrong-intent':(settings/'store-install-attempt').write_text('wrong')
            elif case=='wrong-volume':(settings/'volume-uncertain').write_text('other operation')
            elif case=='changed-kit':(r/'fs/sda0/opt/nbtpm/nbtpm').write_text('changed')
            elif case=='lost-journal':(history/'preparing').unlink()
            elif case=='lost-uncertainty':(settings/'volume-uncertain').unlink()
            elif case=='symlink':(history/'preparing').rename(history/'elsewhere');(history/'preparing').symlink_to(history/'elsewhere')
            if case=='writable':
                env={**os.environ,'NBTPM_FAIL':'readonly-writable','NBTPM_FAIL_PATH':'/fs/sda0'}
                result=subprocess.run([str(self.binary),str(r),'normal'],env=env,capture_output=True,text=True,timeout=20)
                self.assertEqual(result.returncode,1,result.stderr)
            else:self.run_install(r,ok=False)
            self.assertTrue((settings/'store-install-attempt').is_file());self.assertFalse((settings/('store-aborted-'+'b'*32)).exists())
            self.assertFalse((settings/'hmi-arm').exists())
 def test_interrupted_archival_keeps_a_stop_marker_and_blocks_another_attempt(self):
    for kind,match in [('fsync','aborted-before-unload'),('rename','store-install-'+self.digest[:16]),('rename','store-install-attempt'),('rename','volume-uncertain')]:
        with self.subTest(kind=kind,match=match):
            r=self.fixture();settings,history=self.failed_preparation(r)
            env={**os.environ,'NBTPM_FAIL':kind,'NBTPM_FAIL_PATH':match}
            result=subprocess.run([str(self.binary),str(r),'normal'],env=env,capture_output=True,text=True,timeout=20)
            self.assertEqual(result.returncode,1,result.stderr)
            self.assertTrue((settings/'store-install-attempt').exists() or (settings/'volume-uncertain').exists())
            self.run_install(r,ok=False);self.assertFalse((settings/'hmi-arm').exists())
            self.assertEqual((r/'fs/sda0/opt/nbtpm/nbtpm').read_bytes(),self.old['nbtpm'])
 def test_zero_link_ram_objects_pass_only_the_private_claimed_payload_path(self):
    r=self.fixture();self.run_install(r,'ram-zero-links')
    self.assertEqual((r/'fs/sda0/opt/nbtpm/nbtpm').read_bytes(),self.new['nbtpm'])
 def test_wrong_ram_claim_and_nonprivate_ram_are_refused(self):
    for kind in ['claim','permissions']:
        r=self.fixture();p=r/('dev/shmem/npm-'+'a'*32+'-libNpmManager.so')
        if kind=='claim':p.with_name(p.name+'.claim').write_text('wrong operation\n')
        elif kind=='permissions':p.chmod(0o644)
        self.run_install(r,ok=False);self.assertFalse((r/'var/opt/nbtpm/store-install-attempt').exists())
 def test_qnx_two_link_objects_and_open_reference_changes_are_supported(self):
    r=self.fixture();self.run_install(r,'ram-qnx-links')
    self.assertEqual((r/'fs/sda0/opt/nbtpm/nbtpm').read_bytes(),self.new['nbtpm'])
 def test_ram_alias_is_only_read_and_destination_is_a_new_single_link_file(self):
    r=self.fixture();source=r/('dev/shmem/npm-'+'a'*32+'-libNpmManager.so');alias=r/'dev/shmem/other-link';os.link(source,alias)
    before=alias.read_bytes();self.run_install(r)
    destination=r/'fs/sda0/opt/hmi/ID5/data/ro/Plugins/NpmManager/libNpmManager.so'
    self.assertEqual(alias.read_bytes(),before);self.assertEqual(destination.read_bytes(),before)
    self.assertEqual(destination.stat().st_nlink,1);self.assertNotEqual(destination.stat().st_ino,source.stat().st_ino)
 def test_installed_file_hardlinks_still_block_the_upgrade(self):
    r=self.fixture();os.link(r/'fs/sda0/opt/nbtpm/nbtpm',r/'installed-alias');self.run_install(r,ok=False)
    self.assertFalse((r/'var/opt/nbtpm/store-install-attempt').exists())
 def test_same_version_is_no_op_and_does_not_rearm(self):
    r=self.fixture();self.run_install(r);settings=r/'var/opt/nbtpm';arm=(settings/'hmi-arm').read_bytes();self.assertIn('CURRENT',self.run_install(r).stdout);self.assertEqual((settings/'hmi-arm').read_bytes(),arm)
 def test_live_update_stages_but_preserves_original_files_if_unmap_fails(self):
    root=self.fixture()
    library=root/'fs/sda0/opt/hmi/ID5/data/ro/Plugins/NpmManager/libNpmManager.so'
    original=library.read_bytes()
    tx=root/'fs/sda0/opt'/('nbtpm-store-'+'a'*32)
    result=subprocess.run([str(self.binary),str(root),'mapped'],
                          env={**os.environ,'NBTPM_TEST_LIVE':'1'},capture_output=True,text=True,timeout=10)
    self.assertNotEqual(result.returncode,0)
    self.assertIn('Synthetic mapped/incomplete observation',result.stderr)
    self.assertTrue((tx/'new-plugin/libNpmManager.so').is_file())
    self.assertEqual(library.read_bytes(),original)
 def test_mapped_unresolved_and_changed_process_cannot_publish(self):
    for mode in ['mapped','unresolved','changed']:
        r=self.fixture();self.run_install(r,mode,False);self.assertEqual((r/'fs/sda0/opt/nbtpm/nbtpm').read_bytes(),self.old['nbtpm'])
        if mode!='changed':self.assertFalse((r/'var/opt/nbtpm/store-install-attempt').exists())
 def test_unknown_baseline_and_corrupt_upload_are_refused_before_attempt(self):
    for target in ['fs/sda0/opt/nbtpm/nbtpm','dev/shmem/npm-'+'a'*32+'-NpmManager.xml']:
        r=self.fixture();(r/target).write_bytes(b'bad');self.run_install(r,ok=False);self.assertFalse((r/'var/opt/nbtpm/store-install-attempt').exists())
 def test_disable_and_active_arm_are_never_cleared(self):
    for marker in ['hmi-disabled','hmi-arm','volume-uncertain']:
        r=self.fixture();p=r/'var/opt/nbtpm'/marker;p.write_text('stop\n');p.chmod(0o600);self.run_install(r,ok=False);self.assertEqual(p.read_text(),'stop\n')
 def test_mismatched_checkpoint_and_incomplete_earlier_start_are_refused(self):
    for name in ['boot-attempt','registered-start.next-checkpoint']:
        r=self.fixture();p=r/'var/opt/nbtpm'/name;p.write_text('different\n');p.chmod(0o600)
        self.run_install(r,ok=False);self.assertFalse((r/'var/opt/nbtpm/store-install-attempt').exists())
 def test_interrupted_preparation_blocks_replay_and_preserves_original_trial(self):
    r=self.fixture();old=(r/'var/opt/nbtpm/hmi-attempt').read_bytes();self.run_install(r,'prepare-only');self.run_install(r,ok=False)
    self.assertEqual((r/'var/opt/nbtpm/hmi-attempt').read_bytes(),old);self.assertFalse((r/'var/opt/nbtpm/hmi-arm').exists())
 def test_mapping_after_preparation_blocks_the_unload_boundary(self):
    r=self.fixture();self.run_install(r,'mapped-at-unload',False)
    self.assertEqual((r/'fs/sda0/opt/nbtpm/nbtpm').read_bytes(),self.old['nbtpm'])
    self.assertTrue((r/'var/opt/nbtpm/store-install-attempt').is_file());self.assertFalse((r/'var/opt/nbtpm/hmi-arm').exists())
 def test_publication_failure_keeps_backup_uncertainty_and_never_arms(self):
    r=self.fixture();self.run_install(r,'fail-publication',False)
    self.assertTrue((r/('fs/sda0/opt/nbtpm-store-'+'a'*32+'/old-plugin/libNpmManager.so')).is_file())
    self.assertTrue((r/'var/opt/nbtpm/volume-uncertain').is_file());self.assertFalse((r/'var/opt/nbtpm/hmi-arm').exists())
 def test_unconfirmed_readonly_blocks_launch_and_a_same_version_retry(self):
    r=self.fixture();self.run_install(r,'fail-readonly',False)
    self.assertTrue((r/'var/opt/nbtpm/volume-uncertain').is_file());self.assertFalse((r/'var/opt/nbtpm/hmi-arm').exists())
    self.run_install(r,ok=False)

 def unload_history(self,r,start=500000000):
    state=r/'var/opt/nbtpm';fp=(state/'hmi-attempt').read_text().strip()
    text='NBTPM-STORE-UNLOAD-1\n'+fp+'\n'+hashlib.sha256(self.old['bootstrap.npm']).hexdigest()+'\n'+hashlib.sha256(self.old['libNpmManager.so']).hexdigest()+'\n123\n'+str(start)+'\n'
    file=state/'store-unload-attempt';file.write_text(text);file.chmod(0o600);return file,text
 def test_older_unload_history_is_preserved_after_verified_new_unmapped_hmi(self):
    r=self.fixture();file,text=self.unload_history(r);self.run_install(r)
    self.assertEqual(file.read_text(),text);self.assertTrue((r/'var/opt/nbtpm/hmi-arm').is_file())
 def test_unload_from_same_or_newer_hmi_is_not_ignored(self):
    for start in (1000000000,2000000000):
        r=self.fixture();file,text=self.unload_history(r,start);self.run_install(r,ok=False)
        self.assertEqual(file.read_text(),text);self.assertFalse((r/'var/opt/nbtpm/store-install-attempt').exists())
 def test_history_requires_canonical_identity_metadata_and_paired_observations(self):
    cases=['fingerprint','kit','library','trailing','same-hmi','mode','link','symlink','orphan-result','ack','result']
    for case in cases:
        with self.subTest(case=case):
            r=self.fixture();file,text=self.unload_history(r);state=r/'var/opt/nbtpm'
            if case=='fingerprint':file.write_text(text.replace((state/'hmi-attempt').read_text().strip(),'0'*64))
            elif case=='kit':file.write_text(text.replace(hashlib.sha256(self.old['bootstrap.npm']).hexdigest(),'0'*64))
            elif case=='library':file.write_text(text.replace(hashlib.sha256(self.old['libNpmManager.so']).hexdigest(),'0'*64))
            elif case=='trailing':file.write_text(text+'extra\n')
            elif case=='same-hmi':file.write_text(text.replace('500000000','1000000000'))
            elif case=='mode':file.chmod(0o644)
            elif case=='link':os.link(file,state/'other-history')
            elif case=='symlink':file.rename(state/'other-history');file.symlink_to('other-history')
            elif case=='orphan-result':p=state/'store-unload-result';p.write_text('NBTPM-STORE-UNLOAD-RESULT-1\nunmapped\n21\n20\n');p.chmod(0o600)
            elif case=='ack':p=state/'store-unload-ack';p.write_text('wrong\n');p.chmod(0o600)
            elif case=='result':
                p=state/'store-unload-ack';p.write_text('NBTPM-STORE-UNLOAD-ACK-1\n');p.chmod(0o600)
                p=state/'store-unload-result';p.write_text('NBTPM-STORE-UNLOAD-RESULT-1\nunknown-format\n21\n20\n');p.chmod(0o600)
            self.run_install(r,ok=False);self.assertFalse((state/'store-install-attempt').exists());self.assertEqual((r/'fs/sda0/opt/nbtpm/nbtpm').read_bytes(),self.old['nbtpm'])
 def current_kit(self,r):
    plugin=r/'fs/sda0/opt/hmi/ID5/data/ro/Plugins/NpmManager';helper=r/'fs/sda0/opt/nbtpm'
    for name,data in self.new.items():
        p=(plugin if name.startswith(('libNpm','Npm')) else helper)/name
        p.write_bytes(data);p.chmod(0o755 if name in ['libNpmManager.so','nbtpm','nbtpm-inspect','nbtpm-boot-guard'] else 0o600 if name=='bootstrap.npm' else 0o644)
    return r/'var/opt/nbtpm'/('store-install-'+self.digest[:16])
 def test_current_kit_review_reads_nested_journal_and_writes_nothing(self):
    r=self.fixture();history=self.current_kit(r);history.mkdir(mode=0o700)
    intent=history/'load-intent';intent.write_text('NBTPM-STORE-INSTALL-1\n');intent.chmod(0o600)
    before={str(p.relative_to(r)):p.read_bytes() for p in r.rglob('*') if p.is_file()}
    result=self.run_install(r,'review-only');self.assertIn('already_installed 0 0',result.stdout)
    after={str(p.relative_to(r)):p.read_bytes() for p in r.rglob('*') if p.is_file()};self.assertEqual(before,after)
 def test_current_kit_without_journal_is_incomplete_history(self):
    r=self.fixture();self.current_kit(r)
    before={str(p.relative_to(r)):p.read_bytes() for p in r.rglob('*') if p.is_file()}
    result=self.run_install(r,'review-only',False)
    self.assertIn('PM029: Current kit has incomplete installation history',result.stderr)
    self.assertNotIn('PM025',result.stderr)
    after={str(p.relative_to(r)):p.read_bytes() for p in r.rglob('*') if p.is_file()};self.assertEqual(before,after)
 def test_readonly_review_needs_no_payload_and_does_not_create_files(self):
    r=self.fixture();file,text=self.unload_history(r)
    for p in (r/'dev/shmem').iterdir():p.unlink()
    before={str(p.relative_to(r)):p.read_bytes() for p in r.rglob('*') if p.is_file()}
    result=self.run_install(r,'review-only');self.assertIn('ready 1000000000 1',result.stdout)
    after={str(p.relative_to(r)):p.read_bytes() for p in r.rglob('*') if p.is_file()};self.assertEqual(before,after)
    self.run_install(r,'review-mapped',False);self.assertEqual(file.read_text(),text)
if __name__=='__main__':unittest.main()
