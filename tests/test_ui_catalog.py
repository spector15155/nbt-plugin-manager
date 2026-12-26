"""Bounded inventory, per-HMI snapshots and the production browse command on temporary files."""
import os
import hashlib
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT=Path(__file__).resolve().parents[1]
DRIVER=r'''
#include "ui_catalog.hpp"
#include "manual_protocol.hpp"
#include <iostream>
extern "C" void sync(void) throw() {} // Keep real fsync and file locks; avoid WSL global FUSE sync stalls.
int main(int argc,char**argv){
 try{
    if(argc==2 && std::string(argv[1])=="decode"){
        std::string raw,line;while(std::getline(std::cin,line))raw+=line+"\n";
        npm::uicatalog::Catalog c=npm::uicatalog::decode(raw,123,std::string(32,'b'));std::cout<<c.rows.size();return 0;
    }
    if(argc==4 || argc==5){
        npm::Layout l(argv[2]);npm::uicatalog::Row row;row.id=argv[3];row.source=0;row.kind=0;row.enabled=1;row.autostart=1;
        if(std::string(argv[1])=="disable" || std::string(argv[1])=="disable2" || std::string(argv[1])=="enable"){
            if(std::string(argv[1])=="disable2")row.source=2;
            npm::uicatalog::requireLoadTarget(l,row);
            std::cout<<(std::string(argv[1])=="enable"?"PluginLoad ":"PluginUnload ")<<row.id<<"\n";return 0;}
        else if(std::string(argv[1])=="autostart" && argc==5)npm::uicatalog::setAutostart(l,row,std::string(argv[4])=="yes");
        else return 2;
        std::cout<<row.enabled<<" "<<row.autostart<<"\n";return 0;
    }
    if(argc==2 && std::string(argv[1])=="payload"){
        std::vector<uint8_t> store=npm::manual::loadPayload(0x4e50),named=npm::manual::pluginPayload(0x4e50,"NpmManager",0);
        std::vector<uint8_t> other=npm::manual::pluginPayload(0x4e50,"NbtAad",0);
        std::vector<uint8_t> unload=npm::manual::unloadQuery(17,8227,8285,1),load=npm::manual::loadQuery(17,8227,8285,1);
        std::vector<uint8_t> patched=load;patched[22]=uint8_t(npm::manual::Unload);patched[23]=uint8_t(npm::manual::Unload>>8);patched[36]=uint8_t(npm::manual::UnloadHandle>>8);patched[37]=uint8_t(npm::manual::UnloadHandle);
        if(store!=named || other==store || unload==load || unload.empty() || load.empty() || patched!=unload)return 3;
        std::string text(other.begin(),other.end());if(text.find("NbtAad")==std::string::npos)return 4;
        std::cout<<"payload-ok\n";return 0;}
    npm::Layout l(argv[1]);std::cout<<npm::uicatalog::encode(npm::uicatalog::collect(l),123,std::string(32,'b'));return 0;
 }catch(const std::exception&e){std::cerr<<e.what();return 1;}
}
'''
SYNC=r'''#include <unistd.h>
extern "C" void sync(void) throw() {}
'''
class UiCatalogTests(unittest.TestCase):
 @classmethod
 def setUpClass(cls):
    cls.build=tempfile.TemporaryDirectory();cls.addClassCleanup(cls.build.cleanup);folder=Path(cls.build.name)
    driver=folder/'driver.cpp';driver.write_text(DRIVER);cls.binary=folder/'driver'
    flags=['g++','-std=c++98','-Wall','-Wextra','-Werror','-Wno-deprecated-declarations','-I',str(ROOT/'src')]
    subprocess.run(flags+[str(driver),'-lcrypto','-o',str(cls.binary)],check=True)
    sync=folder/'sync.cpp';sync.write_text(SYNC);cls.manager=folder/'nbtpm'
    subprocess.run(flags+['-DNBTPM_HOST',str(ROOT/'src/main.cpp'),str(sync),'-lcrypto','-o',str(cls.manager)],check=True)
 def setUp(self):
    self.temp=tempfile.TemporaryDirectory();self.addCleanup(self.temp.cleanup);self.root=Path(self.temp.name)
    self.roots=[self.root/p for p in ('fs/sda0/opt/hmi/ID5/data/ro/Plugins','fs/sda0/opt/hmi/ID5/data/ro/PluginsCoded','fs/sda1/opt/hmi/data/ID5/Plugins','fs/sda1/opt/hmi/data/ID5/PluginsCoded')]
    for path in self.roots:path.mkdir(parents=True)
    self.settings=self.root/'var/opt/nbtpm';self.settings.mkdir(parents=True,mode=0o700)
    (self.root/'fs/sda0/opt/nbtpm').mkdir(parents=True)
 def plugin(self,id,source=0,auto='no'):
    folder=self.roots[source]/id;folder.mkdir()
    manifest=folder/(id+'.manifest');manifest.write_text(f'<plugin><name>{id}</name><config><autoStart>{auto}</autoStart></config></plugin>');return manifest
 def collect(self):
    return subprocess.run([str(self.binary),str(self.root)],check=True,capture_output=True,text=True,timeout=10).stdout
 def decode(self,text):
    return subprocess.run([str(self.binary),'decode'],input=text,capture_output=True,text=True)
 def test_only_third_party_plugins_are_listed_and_existing_autostart_is_observed(self):
    for id,source,auto in [('NbtAad',0,'yes'),('NpmManager',0,'no'),('ActiveSeating',1,'yes'),('NpmExternal',2,'no')]:self.plugin(id,source,auto)
    out=self.collect();self.assertIn('0 NbtAad 1 1 0 unknown',out);self.assertIn('2 NpmExternal 1 0 0 unknown',out)
    self.assertNotIn('NpmManager',out);self.assertNotIn('ActiveSeating',out)
    self.assertIn(('123 '+'b'*32+' 2 0\n'),out);self.assertEqual(self.decode(out).stdout,'2');self.assertFalse((self.settings/'ui-catalog').exists())
 def test_system_trees_and_store_namespace_are_not_catalog_entries(self):
    for id,source in [('NpmCoded',1),('NpmUserCoded',3),('ActiveSeating',0),('SecurityMenu',2),('NpmManager',2),('NpmManagerPreview',0)]:self.plugin(id,source)
    self.assertIn(('123 '+'b'*32+' 0 0\n'),self.collect())
 def test_cached_protected_rows_are_rejected_even_if_marked_managed(self):
    self.plugin('NpmDemo');frame=self.collect()
    for protected in ('NpmManager','NpmManagerPreview','ActiveSeating','SecurityMenu'):
        self.assertNotEqual(self.decode(frame.replace('NpmDemo',protected)).returncode,0)
    self.assertNotEqual(self.decode(frame.replace('0 NpmDemo','1 NpmDemo')).returncode,0)
    self.assertNotEqual(self.decode(frame.replace('1 0 0 unknown','1 0 2 unknown')).returncode,0)
 def test_unknown_or_ambiguous_autostart_is_not_reported_off(self):
    p=self.plugin('NpmDemo');p.write_text('<plugin><autoStart>yes</autoStart><autoStart>no</autoStart></plugin>')
    self.assertIn('NpmDemo 1 2',self.collect())
    p.write_text('<!DOCTYPE plugin><plugin><autoStart>no</autoStart></plugin>');self.assertIn('NpmDemo 1 2',self.collect())
 def test_links_and_nonplugin_files_are_not_followed(self):
    self.plugin('NpmGood');outside=self.root/'outside';outside.mkdir();(outside/'NpmLink.manifest').write_text('<plugin/>')
    (self.roots[0]/'NpmLink').symlink_to(outside,target_is_directory=True)
    (self.roots[0]/'regular-file').write_text('not a directory')
    out=self.collect();self.assertIn(('123 '+'b'*32+' 1 1\n'),out);self.assertNotIn('0 NpmLink',out)
 def test_duplicate_names_in_different_roots_have_distinct_rows(self):
    self.plugin('NpmDemo',0);self.plugin('NpmDemo',2)
    out=self.collect();self.assertIn('0 NpmDemo',out);self.assertIn('2 NpmDemo',out);self.assertEqual(self.decode(out).stdout,'2')
 def test_overflow_is_bounded_and_reported(self):
    for i in range(35):self.plugin(f'Npm{i:02d}')
    out=self.collect();self.assertIn(('123 '+'b'*32+' 32 3\n'),out);self.assertEqual(self.decode(out).stdout,'32')
 def test_stale_duplicate_incomplete_or_oversized_frames_are_rejected(self):
    self.plugin('NpmDemo');out=self.collect()
    prefix='123 '+'b'*32+' '
    variants=[out.replace(prefix,'124 '+'b'*32+' '),out.replace('b'*32,'c'*32),out.replace(prefix+'1',prefix+'33'),out.replace('END-NBTPM-UI-CATALOG',''),out+'garbage',out.replace(prefix+'1',prefix+'2').replace('END-NBTPM','0 NpmDemo 1 0 0 unknown\nEND-NBTPM'),'X'*16385]
    for raw in variants:self.assertNotEqual(self.decode(raw).returncode,0)
 def test_enable_requests_plugin_load_without_moving_files(self):
    path=self.plugin('NpmDemo',auto='yes');library=path.parent/'libNpmDemo.so';library.write_bytes(b'not-a-real-elf')
    manifest,binary=path.read_bytes(),library.read_bytes()
    payload=subprocess.run([str(self.binary),'payload'],check=True,capture_output=True,text=True,timeout=10)
    self.assertEqual(payload.stdout.strip(),'payload-ok')
    disabled=subprocess.run([str(self.binary),'disable',str(self.root),'NpmDemo'],check=True,capture_output=True,text=True,timeout=10)
    self.assertEqual(disabled.stdout.strip(),'PluginUnload NpmDemo');self.assertEqual(path.read_bytes(),manifest);self.assertEqual(library.read_bytes(),binary)
    changed=subprocess.run([str(self.binary),'autostart',str(self.root),'NpmDemo','no'],check=True,capture_output=True,text=True,timeout=10)
    self.assertEqual(changed.stdout.strip(),'1 0');self.assertTrue(path.exists());self.assertIn('<autoStart>no</autoStart>',path.read_text());self.assertIn('<name>NpmDemo</name>',path.read_text())
    self.assertEqual(library.read_bytes(),binary)
    enabled=subprocess.run([str(self.binary),'enable',str(self.root),'NpmDemo'],check=True,capture_output=True,text=True,timeout=10)
    self.assertEqual(enabled.stdout.strip(),'PluginLoad NpmDemo');self.assertEqual(library.read_bytes(),binary)
    path.write_text('<plugin><autoStart>yes</autoStart><autoStart>no</autoStart></plugin>')
    refused=subprocess.run([str(self.binary),'autostart',str(self.root),'NpmDemo','no'],capture_output=True,text=True,timeout=10)
    self.assertNotEqual(refused.returncode,0);self.assertIn('autoStart>yes</autoStart><autoStart>no',path.read_text())
    user=self.plugin('NpmUser',2,auto='yes');userBytes=user.read_bytes()
    moved=subprocess.run([str(self.binary),'disable2',str(self.root),'NpmUser'],capture_output=True,text=True,timeout=10)
    self.assertNotEqual(moved.returncode,0);self.assertEqual(user.read_bytes(),userBytes)
 def test_adoption_marks_the_plugin_without_changing_its_files(self):
    path=self.plugin('NpmDemo',auto='yes');before=path.read_bytes()
    path.write_text(path.read_text().replace('</plugin>','<version>1.7.4</version></plugin>'));before=path.read_bytes()
    marker=self.settings/'adopted-NpmDemo';marker.write_text('NBTPM-ADOPT-1\nNpmDemo\n')
    out=self.collect();self.assertIn('0 NpmDemo 1 1 4 1.7.4',out);self.assertEqual(path.read_bytes(),before)
    self.assertEqual(self.decode(out).returncode,0)
 def test_package_version_uses_exact_manifest_placement_for_all_plugins(self):
    registry=self.settings/'nbtpkg-registry';registry.mkdir(mode=0o700)
    for name,pkg,version in [('NbtAad','aa','1.9.76'),('NpmDemo','some.package','2.1.0-dev')]:
        manifest=self.plugin(name)
        manifest.write_text(manifest.read_text().replace('</plugin>','<version>0.0.0</version></plugin>'))
        receipt=registry/hashlib.sha256(pkg.encode()).hexdigest()[:16]
        receipt.write_text('\n'.join(['NBTPM-NBTPKG-1',pkg,version,'a'*64,'b'*32,'${plugins}/'+name+'/'+name+'.manifest','']))
        receipt.chmod(0o600)
        self.assertIn('0 '+name+' 1 0 5 '+version,self.collect())
        self.assertEqual(self.decode(self.collect()).returncode,0)
    self.plugin('NpmDemo',2)
    self.assertIn('2 NpmDemo 1 0 0 unknown',self.collect())
    receipt.chmod(0o666)
    self.assertIn('0 NpmDemo 1 0 0 unknown',self.collect())
 def test_program_registry_is_visible_but_not_an_hmi_control_target(self):
    registry=self.settings/'nbtpkg-registry';registry.mkdir(mode=0o700)
    folder=self.root/'fs/sda0/opt/aa';folder.mkdir()
    program=folder/'aa-tile';program.write_bytes(b'fixture');program.chmod(0o755)
    receipt=registry/hashlib.sha256(b'aa-tile').hexdigest()[:16]
    receipt.write_text('\n'.join(['NBTPM-NBTPKG-1','aa-tile','5.0.0','a'*64,'b'*32,'\x24{app}/aa-tile','']))
    receipt.chmod(0o600)
    out=self.collect()
    self.assertIn('1 aa-tile 2 2 2 5.0.0',out)
    self.assertEqual(self.decode(out).stdout,'1')
    self.assertNotEqual(self.decode(out.replace('1 aa-tile 2','1 aa-tile 1')).returncode,0)
    program.unlink()
    self.assertNotIn('aa-tile',self.collect())
 def test_missing_package_version_uses_manifest_not_ram_log(self):
    manifest=self.plugin('NbtAad')
    log=self.root/'dev/shmem/nbt-aad-app.log';log.parent.mkdir(parents=True)
    log.write_text('---- nbt-aad-app RAM log (test) ----\n  Build: rhmiapp-44 (test)\n')
    self.assertIn('0 NbtAad 1 0 0 unknown',self.collect())
    manifest.write_text(manifest.read_text().replace('</plugin>','<version>1.8.67</version></plugin>'))
    self.assertIn('0 NbtAad 1 0 0 1.8.67',self.collect())
 def test_phone_plugin_actions_are_scoped_to_observed_row(self):
    live=self.plugin('NpmDemo')
    other=self.plugin('NpmDemo',2)
    def action(verb,version='unknown',name='NpmDemo'):
        return subprocess.run([str(self.manager),'--root',str(self.root),'phone-plugin',verb,name,'0',version,'f'*32],capture_output=True,text=True,timeout=10)
    self.assertNotEqual(action('remove','1.2').returncode,0)
    self.assertNotEqual(action('remove',name='NpmManager').returncode,0)
    self.assertNotEqual(action('unrecognized').returncode,0)
    for verb in ['auto-on','disable','enable','auto-off','remove']:
        result=action(verb)
        self.assertEqual(result.returncode,0,result.stderr)
        self.assertEqual(live.exists(),verb not in ('disable','remove'))
        self.assertTrue(other.exists())
    self.assertTrue((self.roots[0].parent/('nbtpm-removed-'+'f'*32)/live.name).is_file())
 def test_production_autostart_changes_only_the_selected_manifest(self):
    ro=self.plugin('NpmDemo',0,auto='yes');user=self.plugin('NpmDemo',2,auto='yes')
    before=ro.read_bytes();pid=str(os.getpid())
    command=[str(self.manager),'--root',str(self.root),'ui','plugin-autostart']
    result=subprocess.run(command+[pid,'2/NpmDemo/off'],check=True,capture_output=True,text=True,timeout=10)
    self.assertIn('NBTPM-PLUGIN-AUTOSTART-1 2/NpmDemo/off',result.stdout)
    self.assertIn('<autoStart>no</autoStart>',user.read_text())
    self.assertEqual(ro.read_bytes(),before)
    for args in [('1','0/NpmDemo/off'),(pid,'1/NpmDemo/off'),(pid,'0/NpmManager/on'),(pid,'0/NpmDemo/invalid')]:
        result=subprocess.run(command+list(args),capture_output=True,text=True,timeout=10)
        self.assertNotEqual(result.returncode,0)
        self.assertNotIn('NBTPM-PLUGIN-AUTOSTART-1',result.stdout)
    self.assertEqual(ro.read_bytes(),before)
 def test_production_browse_is_parent_bound_and_does_not_modify_plugins(self):
    path=self.plugin('NpmDemo',auto='yes');before=path.read_bytes()
    result=subprocess.run([str(self.manager),'--root',str(self.root),'ui','browse',str(os.getpid()),'b'*32],capture_output=True,text=True,timeout=10)
    self.assertEqual(result.returncode,0,result.stderr);raw=(self.settings/'ui-catalog').read_text();self.assertIn(f'\n{os.getpid()} '+ 'b'*32+' 1 0\n',raw)
    self.assertEqual(path.read_bytes(),before)
    result=subprocess.run([str(self.manager),'--root',str(self.root),'ui','browse','1','b'*32],capture_output=True,text=True,timeout=10)
    self.assertNotEqual(result.returncode,0);self.assertEqual((self.settings/'ui-catalog').read_text(),raw)

if __name__=='__main__':unittest.main()
