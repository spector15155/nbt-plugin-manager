"""Bounded inventory, per-HMI snapshots and the production browse command on temporary files."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT=Path(__file__).resolve().parents[1]
DRIVER=r'''
#include "ui_catalog.hpp"
#include <iostream>
extern "C" void sync(void) throw() {} // Keep real fsync and file locks; avoid WSL global FUSE sync stalls.
int main(int argc,char**argv){
 try{
    if(argc==2 && std::string(argv[1])=="decode"){
        std::string raw,line;while(std::getline(std::cin,line))raw+=line+"\n";
        npm::uicatalog::Catalog c=npm::uicatalog::decode(raw,123,std::string(32,'b'));std::cout<<c.rows.size();return 0;
    }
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
 def test_production_browse_is_parent_bound_and_does_not_modify_plugins(self):
    path=self.plugin('NpmDemo',auto='yes');before=path.read_bytes()
    result=subprocess.run([str(self.manager),'--root',str(self.root),'ui','browse',str(os.getpid()),'b'*32],capture_output=True,text=True,timeout=10)
    self.assertEqual(result.returncode,0,result.stderr);raw=(self.settings/'ui-catalog').read_text();self.assertIn(f'\n{os.getpid()} '+ 'b'*32+' 1 0\n',raw)
    self.assertEqual(path.read_bytes(),before)
    result=subprocess.run([str(self.manager),'--root',str(self.root),'ui','browse','1','b'*32],capture_output=True,text=True,timeout=10)
    self.assertNotEqual(result.returncode,0);self.assertEqual((self.settings/'ui-catalog').read_text(),raw)

if __name__=='__main__':unittest.main()
