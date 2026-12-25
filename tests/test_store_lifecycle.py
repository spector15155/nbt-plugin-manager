"""Explicit autostart/removal on real fixture files; no car, DSI or real remount."""
from pathlib import Path
import hashlib
import os
import subprocess
import tempfile
import unittest
import zipfile
import test_store_install as fixtures

ROOT = Path(__file__).resolve().parents[1]
DRIVER = r'''
#include <unistd.h>
inline void fixtureSync(){}
#define sync fixtureSync
#include "store_lifecycle.hpp"
#include "store_install.hpp"
#include <iostream>
static std::string mode;
static uint64_t inactive(unsigned,uint64_t started,uint64_t,uint64_t){npm::need(mode!="mapped","PM036","Store is loaded");return started?started:1000000000ULL;}
int main(int argc,char** argv){
 if(argc!=4)return 2;
 mode=argv[2];umask(0077);
 try{
  npm::Layout layout(argv[1]);
  if(mode=="autostart-status"){std::cout<<npm::readStoreAutostart(layout);return 0;}
  if(mode=="receipt"){std::cout<<npm::storeReceiptArtifacts(layout,argv[3],npm::previousStoreHashes[8]);return 0;}
  if(mode.find("check-")==0 && mode!="check-removal"){
   std::cout<<npm::confirmedStoreLifecycle(layout,argv[3],mode.substr(6));return 0;
  }
  if(mode=="boot-id"){std::cout<<npm::storeBootSession(layout)<<"\n";return 0;}
  if(mode=="auto-first"||mode=="auto-repeat"||mode=="auto-next"){
   npm::acquireStoreAutostart(layout,npm::storeJournalIdentity(layout),std::string(32,mode=="auto-next"?'2':'1'),mode=="auto-first"?123:124,2000000000ULL);return 0;
  }
  if(mode=="reinstall"){
   npm::StoreInstall task(layout,std::string(32,'a'),123,&inactive);task.begin();task.beforeUnload();task.afterUnload();task.handoff();return 0;
  }
  npm::StoreLifecycle task(layout,argv[3],123,&inactive);
  if(mode=="check-removal"){task.checkRemoval();return 0;}
  if(mode=="remove"||mode=="mapped")task.remove();else std::cout<<task.setAutostart(mode=="enable")<<"\n";
  return 0;
 }catch(const std::exception& error){std::cerr<<error.what()<<"\n";return 1;}
}
'''


class StoreLifecycleTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.temp.cleanup)
        source = Path(cls.temp.name) / 'lifecycle.cpp'
        source.write_text(DRIVER)
        cls.binary = Path(cls.temp.name) / 'lifecycle'
        subprocess.run(['g++', '-std=c++98', '-DNBTPM_HOST', '-Wall', '-Wextra', '-Werror',
                        '-Wno-deprecated-declarations', '-I', str(ROOT/'src'), str(source), '-lcrypto',
                        '-o', str(cls.binary)], check=True)
        with zipfile.ZipFile(ROOT/'build/ui-preview/manager.zip') as archive:
            cls.new = {name: archive.read(name) for name in archive.namelist()}
        with zipfile.ZipFile(ROOT/'build/ui-preview/previous-manager.zip') as archive:
            cls.old = {name: archive.read(name) for name in archive.namelist()}

    def fixture(self, current=True):
        root = fixtures.StoreInstallTests.fixture(self)
        if current:
            for name, data in self.new.items():
                folder = 'fs/sda0/opt/hmi/ID5/data/ro/Plugins/NpmManager' if name.startswith(('libNpm', 'Npm')) else 'fs/sda0/opt/nbtpm'
                path = root/folder/name
                path.write_bytes(data)
            settings = root/'var/opt/nbtpm'
            fp = (settings/'boot-trial').read_text().splitlines()[0]
            (settings/'boot-trial').write_text(fp+'\n'+hashlib.sha256(self.new['NpmManager.manifest']).hexdigest()+'\n'+hashlib.sha256(self.new['libNpmManager.so']).hexdigest()+'\n')
        return root

    def invoke(self, root, action, ok=True, operation=None):
        operation = operation or os.urandom(16).hex()
        result = subprocess.run([str(self.binary), str(root), action, operation], capture_output=True, text=True, timeout=15)
        self.assertEqual(result.returncode, 0 if ok else 1, result.stderr)
        return operation, result.stdout

    def test_independent_store_and_agent(self):
        root = self.fixture()
        marker = root/'fs/sda1/opt/nbtpm-bt/autostart'
        marker.parent.mkdir(parents=True,exist_ok=True)
        manifest = root/'fs/sda0/opt/hmi/ID5/data/ro/Plugins/NpmManager/NpmManager.manifest'
        def verify(store,agent):
            self.assertEqual(self.invoke(root,'autostart-status')[1].splitlines()[2],'on' if store else 'off')
            self.assertEqual(marker.exists(),agent)
            self.assertEqual(b'<autoStart>yes</autoStart>' in manifest.read_bytes(),store)
        verify(False,False)
        marker.touch()
        verify(False,True)
        self.invoke(root,'enable')
        verify(True,True)
        marker.unlink()
        verify(True,False)
        marker.touch()
        self.invoke(root,'disable')
        verify(False,True)
        marker.unlink()
        verify(False,False)

    def test_explicit_enable_disable_and_repeated_setting(self):
        root = self.fixture()
        manifest = root/'fs/sda0/opt/hmi/ID5/data/ro/Plugins/NpmManager/NpmManager.manifest'
        original = manifest.read_bytes()
        self.invoke(root, 'enable')
        self.assertIn(b'<autoStart>yes</autoStart>', manifest.read_bytes())
        self.assertEqual(self.invoke(root, 'enable')[1].strip(), 'already_enabled')
        self.invoke(root, 'disable')
        self.assertEqual(manifest.read_bytes(), original)
        self.assertFalse((root/'var/opt/nbtpm/store-autostart').exists())

    def test_old_library_requires_store_update_for_autostart(self):
        root = self.fixture(False)
        self.invoke(root, 'enable', False)
        self.assertFalse((root/'var/opt/nbtpm/store-autostart').exists())

    def test_autostart_readback_checks_manifest_and_grant(self):
        root = self.fixture()
        settings = root/'var/opt/nbtpm'
        before = sorted(settings.iterdir())
        self.assertEqual(self.invoke(root, 'autostart-status')[1].splitlines()[2], 'off')
        self.assertEqual(sorted(settings.iterdir()), before)
        self.invoke(root, 'enable')
        self.assertEqual(self.invoke(root, 'autostart-status')[1].splitlines()[2], 'on')
        (settings/'store-autostart').write_text('invalid grant')
        self.assertEqual(self.invoke(root, 'autostart-status')[1].splitlines()[2], 'unknown')

    def test_removal_is_read_only_until_confirmed_and_archives_enabled_autostart(self):
        root = self.fixture()
        settings = root/'var/opt/nbtpm'
        before = sorted(settings.iterdir())
        self.invoke(root, 'check-removal')
        self.assertEqual(sorted(settings.iterdir()), before)
        self.invoke(root, 'enable')
        self.invoke(root, 'check-removal')
        self.assertTrue((settings/'store-autostart').exists())
        op,_=self.invoke(root,'remove')
        self.assertTrue((settings/('store-lifecycle-'+op)/'store-autostart').exists())
        self.assertFalse((settings/'store-autostart').exists())

    def test_receipt_checks_original_operation_and_current_state(self):
        root = self.fixture()
        enabled, _ = self.invoke(root, 'enable')
        self.invoke(root, 'check-enable', operation=enabled)
        self.invoke(root, 'check-disable', False, enabled)
        self.invoke(root, 'check-enable', False)
        disabled, _ = self.invoke(root, 'disable')
        self.invoke(root, 'check-disable', operation=disabled)
        self.invoke(root, 'check-enable', False, enabled)
        removed, _ = self.invoke(root, 'remove')
        self.invoke(root, 'check-remove', operation=removed)
        self.invoke(root, 'check-remove', False)
        marker = root/f'var/opt/nbtpm/store-lifecycle-{removed}/complete'
        marker.unlink()
        self.invoke(root, 'check-remove', False, removed)

    def test_recent_store_disable_and_remove_use_its_own_pins(self):
        path=ROOT/'build/ui-preview/recent-manager.zip'
        if not path.is_file():self.skipTest('Exact 0.1.7 kit required')
        with zipfile.ZipFile(path) as z:kit={n:z.read(n) for n in z.namelist()}
        root=fixtures.StoreInstallTests.fixture(self,kit=kit)
        self.invoke(root,'enable',False)
        manifest=root/'fs/sda0/opt/hmi/ID5/data/ro/Plugins/NpmManager/NpmManager.manifest'
        manifest.write_bytes(manifest.read_bytes().replace(b'<autoStart>no</autoStart>',b'<autoStart>yes</autoStart>'))
        self.invoke(root,'disable')
        self.assertIn(b'<autoStart>no</autoStart>',manifest.read_bytes())
        self.invoke(root,'remove')
        self.assertFalse(manifest.parent.exists())
        self.assertFalse((root/'fs/sda0/opt/nbtpm').exists())

    def test_agent_entry_survives_store_upgrade(self):
        root = self.fixture(False)
        marker=root/'fs/sda1/opt/nbtpm-bt/autostart'
        marker.parent.mkdir(parents=True,exist_ok=True)
        marker.touch()
        self.invoke(root,'reinstall')
        manifest=root/'fs/sda0/opt/hmi/ID5/data/ro/Plugins/NpmManager/NpmManager.manifest'
        self.assertIn(b'<autoStart>no</autoStart>', manifest.read_bytes())
        self.assertEqual(self.invoke(root,'autostart-status')[1].splitlines()[2],'off')
        self.assertTrue(marker.exists())

    def test_upgrade_archives_old_autostart_pair_and_can_enable_current_store(self):
        path=ROOT/'build/ui-preview/recent-manager.zip'
        if not path.is_file():self.skipTest('Exact 0.1.7 kit required')
        with zipfile.ZipFile(path) as z:kit={n:z.read(n) for n in z.namelist()}
        self.check_upgrade_autostart(kit)

    def test_upgrade_from_stable_014_preserves_store_setting(self):
        import io
        path=ROOT/'dist/v0.1.14/components.zip'
        if not path.is_file():self.skipTest('Stable 0.1.14 release assets required')
        with zipfile.ZipFile(path) as assets:
            with zipfile.ZipFile(io.BytesIO(assets.read('store/manager.zip'))) as z:
                kit={n:z.read(n) for n in z.namelist()}
        self.check_upgrade_autostart(kit)

    def check_upgrade_autostart(self,kit):
        root=fixtures.StoreInstallTests.fixture(self,kit=kit)
        settings=root/'var/opt/nbtpm';fp=(settings/'hmi-attempt').read_text().strip()
        grant='NBTPM-STORE-AUTOSTART-1\n'+fp+'\n'+hashlib.sha256(kit['libNpmManager.so']).hexdigest()+'\n'+hashlib.sha256(kit['NpmManager.manifest']).hexdigest()+'\n'+'b'*32+'\n'
        attempt='NBTPM-STORE-AUTOSTART-ATTEMPT-1\n'+hashlib.sha256(grant.encode()).hexdigest()+'\n'+'9'*32+'\n123\n1000000000\n'
        for name,data in [('store-autostart',grant),('store-autostart-attempt',attempt)]:
            file=settings/name;file.write_text(data);file.chmod(0o600)
        manifest=root/'fs/sda0/opt/hmi/ID5/data/ro/Plugins/NpmManager/NpmManager.manifest'
        manifest.write_bytes(manifest.read_bytes().replace(b'<autoStart>no</autoStart>',b'<autoStart>yes</autoStart>'))
        self.invoke(root,'reinstall')
        history=settings/('store-install-'+hashlib.sha256(self.new['bootstrap.npm']).hexdigest()[:16])
        self.assertEqual((history/'previous-store-autostart').read_text(),grant)
        self.assertEqual((history/'previous-store-autostart-attempt').read_text(),attempt)
        self.assertTrue((settings/'store-autostart').exists())
        self.assertNotEqual((settings/'store-autostart').read_text(),grant)
        self.assertEqual(self.invoke(root,'autostart-status')[1].splitlines()[2],'on')
        self.assertFalse((settings/'store-autostart-attempt').exists())
        self.invoke(root,'enable');self.invoke(root,'auto-first');self.invoke(root,'auto-next')

    def test_receipt_review_distinguishes_completed_other_operation(self):
        root = self.fixture(False)
        settings, history, _ = fixtures.StoreInstallTests.completed_installation(self, root)
        self.assertIn('history=complete_other_'+'b'*32, self.invoke(root, 'receipt')[1])
        same = subprocess.run([str(self.binary), str(root), 'receipt', 'b'*32], capture_output=True, text=True, check=True)
        self.assertIn('history=present\n', same.stdout)
        (history/'load-intent').unlink()
        self.assertIn('history=present\n', self.invoke(root, 'receipt')[1])

    def test_autostart_after_firmware_change(self):
        root = self.fixture()
        self.invoke(root, 'enable')
        (root/'fs/sda0/opt/hmi/ID5/lib/libAppFramework.A.so').write_bytes(b"updated framework")
        self.invoke(root, 'auto-first')
        self.invoke(root, 'auto-repeat', False)

    def test_autostart_once_per_hu_boot_and_history_retained(self):
        root = self.fixture()
        self.invoke(root, 'enable')
        self.invoke(root, 'auto-first')
        self.invoke(root, 'auto-repeat', False)
        attempt = (root/'var/opt/nbtpm/store-autostart-attempt').read_bytes()
        self.invoke(root, 'auto-next')
        archived = list((root/'var/opt/nbtpm').glob('store-autostart-retired-*'))
        self.assertEqual(len(archived), 1)
        self.assertEqual(archived[0].read_bytes(), attempt)

    def test_volatile_boot_identity_survives_hmi_restart_and_changes_on_cold_boot(self):
        root = self.fixture()
        first = self.invoke(root, 'boot-id')[1]
        self.assertEqual(self.invoke(root, 'boot-id')[1], first)
        (root/'dev/shmem/nbtpm-store-boot').unlink()
        self.assertNotEqual(self.invoke(root, 'boot-id')[1], first)

    def test_autostart_rejects_changed_library_manifest_disable_and_safe_mode(self):
        for case in ('library', 'manifest', 'disabled', 'safe-mode', 'grant-permissions'):
            with self.subTest(case=case):
                root = self.fixture()
                self.invoke(root, 'enable')
                settings = root/'var/opt/nbtpm'
                folder = root/'fs/sda0/opt/hmi/ID5/data/ro/Plugins/NpmManager'
                if case == 'library': (folder/'libNpmManager.so').write_bytes(b'changed')
                elif case == 'manifest': (folder/'NpmManager.manifest').write_bytes((folder/'NpmManager.manifest').read_bytes().replace(b'<name>NpmManager</name>', b'<name>Changed</name>'))
                elif case == 'disabled': (settings/'hmi-disabled').write_text('disabled')
                elif case == 'grant-permissions': (settings/'store-autostart').chmod(0o666)
                else:
                    (root/'mnt/umass0').mkdir()
                    (root/'mnt/umass0/NBT_SAFE_MODE').write_text('stop')
                self.invoke(root, 'auto-first', False)
                self.assertFalse((settings/'store-autostart-attempt').exists())

    def test_remove_program_files_preserves_other_plugins_and_metadata(self):
        root = self.fixture()
        self.invoke(root, 'enable')
        disabled, _ = self.invoke(root, 'disable')
        registry = root/'fs/sda0/opt/nbtpm/registry'
        registry.mkdir()
        (registry/'other-plugin').write_text('keep metadata')
        other = root/'fs/sda0/opt/hmi/ID5/data/ro/Plugins/Other'
        other.mkdir()
        (other/'plugin.txt').write_text('keep plugin')
        operation, _ = self.invoke(root, 'remove')
        self.assertFalse((root/'fs/sda0/opt/hmi/ID5/data/ro/Plugins/NpmManager').exists())
        self.assertFalse((root/'fs/sda0/opt/nbtpm').exists())
        self.assertEqual((other/'plugin.txt').read_text(), 'keep plugin')
        self.assertEqual((root/'fs/sda0/opt/hmi/ID5/data/ro/Plugins/NbtAad/NbtAad.manifest').read_text(), 'stock')
        self.assertEqual((root/f'fs/sda0/opt/nbtpm-removed-{operation}-helper/registry/other-plugin').read_text(), 'keep metadata')
        history = root/f'var/opt/nbtpm/store-lifecycle-{operation}'
        self.assertTrue((history/'boot-trial').is_file())
        self.assertTrue((root/f'var/opt/nbtpm/store-lifecycle-{disabled}/store-autostart').is_file())
        self.invoke(root, 'reinstall')
        self.assertTrue((root/'fs/sda0/opt/hmi/ID5/data/ro/Plugins/NpmManager/NpmManager.manifest').is_file())

    def test_removal_refuses_mapped_unknown_and_extra_files(self):
        for case in ('mapped', 'unknown', 'extra', 'symlink'):
            with self.subTest(case=case):
                root = self.fixture()
                folder = root/'fs/sda0/opt/hmi/ID5/data/ro/Plugins/NpmManager'
                if case == 'unknown': (folder/'libNpmManager.so').write_bytes(b'unknown')
                elif case == 'extra': (folder/'user-file').write_text('keep')
                elif case == 'symlink':
                    (folder/'NpmManager.xml').unlink()
                    (folder/'NpmManager.xml').symlink_to(root/'var/opt/nbtpm/device.conf')
                self.invoke(root, 'mapped' if case == 'mapped' else 'remove', False)
                self.assertTrue((folder/'libNpmManager.so').exists())
                self.assertTrue((root/'fs/sda0/opt/nbtpm/nbtpm').exists())


if __name__ == '__main__':
    unittest.main()
