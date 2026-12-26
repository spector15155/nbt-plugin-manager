"""Resource references, bounded icon assets and the locked settings navigation contract."""
from pathlib import Path
import importlib.util
import struct
import tempfile
import unittest
import zipfile
import xml.etree.ElementTree as E

ROOT=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location('ui_resources',ROOT/'tools/resources.py');resources=importlib.util.module_from_spec(spec);spec.loader.exec_module(resources)
class UiResourcesTests(unittest.TestCase):
 def setUp(self):
    self.temp=tempfile.TemporaryDirectory();self.addCleanup(self.temp.cleanup);self.out=Path(self.temp.name)
    resources.generate(self.out);self.xml=E.parse(self.out/'NpmManager.xml').getroot()
 def test_dynamic_text_uses_data_models_and_the_entry_previews_its_screen(self):
    self.assertIsNone(self.xml.find('.//raStringModel'))
    self.assertEqual(len(self.xml.findall('.//raDataModel')),36)
    entry=self.xml.find('.//entryButton');self.assertEqual(entry.get('previewModel'),'13')
    preview=self.xml.find('.//raPreviewModel');self.assertEqual(preview.get('modelType'),'StatePreview');self.assertEqual(preview.get('previewState'),'10')
    self.assertIsNotNone(self.xml.find('.//hmiState[@id="10"]'))
 def test_main_screen_contains_only_installed_rows_and_status(self):
    home=self.xml.find('.//hmiState[@id="10"]');components=home.find('components')
    self.assertEqual(len(components.findall('button')),resources.ROWS);self.assertEqual(len(components.findall('label')),2)
    actions={x.get('id'):x for x in self.xml.find('.//actions')};states={x.get('id') for x in self.xml.findall('.//hmiState')}
    models={x.get('id') for x in self.xml.find('.//models')}
    for row in components.findall('button[@imageModel]'):
        self.assertIn(row.get('model'),models);self.assertIn(row.get('imageModel'),models)
        self.assertEqual(actions[row.get('action')].tag,'raAction')
        self.assertEqual(row.find('./properties/property[@id="3"]').get('value'),'false')
 def test_each_plugin_has_parent_navigation_and_two_locked_settings(self):
    states=self.xml.findall('.//hmiState');self.assertEqual(len(states),2)
    for page in states[1:]:
        self.assertEqual(page.get('parentId'),'10');checks=page.findall('./components/checkbox');self.assertEqual(len(checks),1)
        self.assertEqual([x.get('text') for x in checks],['Start with iDrive'])
        self.assertEqual(page.find('./components/button[@id="72"]').get('model'),'5')
        for check in checks:self.assertEqual(check.find('./properties/property[@id="1"]').get('value'),'false')
        adopt=page.find('./components/button[@id="77"]');self.assertEqual(adopt.get('action'),'132');self.assertEqual(adopt.get('text'),'Enable management')
        self.assertEqual(adopt.find('./properties/property[@id="1"]').get('value'),'false')
        self.assertEqual(adopt.find('./properties/property[@id="3"]').get('value'),'false')
    self.assertEqual(E.parse(self.out/'NpmManager.manifest').findtext('./config/autoStart'),'no')
 def test_model_and_component_ids_are_unique_and_icons_exist(self):
    for elements in (list(self.xml.find('.//models')),list(self.xml.find('.//actions')),self.xml.findall('.//components/*')):
        ids=[x.get('id') for x in elements];self.assertEqual(len(ids),len(set(ids)))
    with zipfile.ZipFile(self.out/'NpmManager_ALL_Images.zip') as z:
        self.assertIsNone(z.testzip());self.assertEqual(set(z.namelist()),{'55001.png','55002.png','55003.png','55004.png'})
        for name in z.namelist():
            raw=z.read(name);self.assertLess(len(raw),65536);self.assertEqual(raw[:8],b'\x89PNG\r\n\x1a\n');self.assertEqual(struct.unpack('>II',raw[16:24]),(64,56))
 def test_resources_are_reproducible(self):
    before={p.name:p.read_bytes() for p in self.out.iterdir()};resources.generate(self.out)
    self.assertEqual(before,{p.name:p.read_bytes() for p in self.out.iterdir()})
 def test_hmi_resource_budget_uses_one_shared_detail_page_and_small_ids(self):
    self.assertLessEqual(len(list(self.xml.find('.//models'))),81)
    self.assertEqual(self.xml.find('.//button[@id="76"]').get('action'),'133')
    self.assertLess((self.out/'NpmManager.xml').stat().st_size,16384)
    for elements in (list(self.xml.find('.//models')),list(self.xml.find('.//actions')),self.xml.findall('.//components/*')):
        self.assertLess(max(int(x.get('id')) for x in elements),352)
    self.assertEqual(self.xml.find('.//focusEvent[@id="50"]').get('target'),'14')

if __name__=='__main__':unittest.main()
