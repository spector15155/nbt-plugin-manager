#!/usr/bin/env python3
"""Generate the installed-plugin browser. Does not install resources or alter NbtAad."""
from pathlib import Path
import argparse
import json
import re
import zipfile
import xml.etree.ElementTree as E

ROOT=Path(__file__).resolve().parents[1]
ROWS=8
IMAGES={55001:'store',55002:'android-auto',55003:'plugin',55004:'system'}
LANGUAGES={'en-UK':'English (UK)','en-US':'English (US)','de':'Deutsch',
           'es-ES':'Espanol','es-US':'Espanol (US)','fr-FR':'Francais','fr-CA':'Francais (CA)',
           'it':'Italiano','pt':'Portugues','ru':'Russian','pl':'Polski','hu':'Hungarian','tr':'Turkce'}
TEXT_LINE=re.compile(r'NBT_TEXT\((\w+), (\d+), ("[^"]*"), ("[^"]*")\)')

def read_texts():
    texts={}
    for line in (ROOT/'hmi/manager_texts.inc').read_text(encoding='utf-8').splitlines():
        name,number,english,russian=TEXT_LINE.fullmatch(line).groups()
        texts[name]=(number,json.loads(english),json.loads(russian))
    return texts

def properties(node,**values):
    container=E.SubElement(node,'properties')
    for key,value in values.items():E.SubElement(container,'property',id=key.removeprefix('p'),value=str(value).lower())

def generate(out):
    out=Path(out);out.mkdir(parents=True,exist_ok=True)
    texts=read_texts()
    root=E.Element('pluginApps')
    app=E.SubElement(root,'pluginApp',applicationType='Custom',applicationWeight='190',entryButtonFocusID='32754',insertAfterFocusID='2270',insertStateID='20',text='NBT Store')
    E.SubElement(app,'entryButton',action='5',id='1',model='3',imageModel='4',previewModel='13')
    actions=E.SubElement(app,'actions');E.SubElement(actions,'hmiAction',id='5',target='10')
    models=E.SubElement(app,'models')
    def text_model(model,name):
        E.SubElement(models,'textIdModel',id=str(model),textId=texts[name][0])
    text_model(3,'Store');E.SubElement(models,'imageIdModel',id='4',imageId='55001')
    E.SubElement(models,'raPreviewModel',id='13',modelType='StatePreview',previewState='10')
    # No on-screen Back on plugin details: iDrive controller / parentId handles return.
    for model,name in ((5,'LoadNow'),(6,'Autostart'),(7,'AddToManager'),(8,'Previous'),(9,'Next'),
                       (11,'ReadingPlugins'),(15,'InstalledPlugins'),(42,'Unmanaged'),(45,'AdoptHint'),
                       (47,'VersionUnknown'),(48,'UserPartition')):text_model(model,name)
    E.SubElement(models,'raDataModel',id='14')
    events=E.SubElement(app,'events');E.SubElement(events,'focusEvent',id='50',target='14')
    states=E.SubElement(app,'hmiStates');home=E.SubElement(states,'hmiState',id='10',text=texts['InstalledPlugins'][1],textModel='15')
    components=E.SubElement(home,'components');E.SubElement(components,'label',id='12',model='11',text=texts['ReadingPlugins'][1])
    properties(E.SubElement(components,'label',id='13',model='14'),p3=False)
    for i in range(ROWS):
        E.SubElement(actions,'raAction',id=str(100+i))
        E.SubElement(models,'raDataModel',id=str(20+i));E.SubElement(models,'imageIdModel',id=str(30+i),imageId='55003')
        row=E.SubElement(components,'button',id=str(60+i),model=str(20+i),imageModel=str(30+i),action=str(100+i))
        properties(row,p1=False,p3=False)
    for action,component,model in ((120,68,8),(121,69,9)):
        E.SubElement(actions,'raAction',id=str(action));button=E.SubElement(components,'button',id=str(component),model=str(model),action=str(action));properties(button,p1=False,p3=False)
    for model in (40,41,46):E.SubElement(models,'raDataModel',id=str(model))
    for model in (43,44):E.SubElement(models,'raBoolModel',id=str(model))
    state=E.SubElement(states,'hmiState',id='14',parentId='10',text='Plugin settings',textModel='40');detail=E.SubElement(state,'components')
    for component,model,visible in ((78,47,True),(70,41,False),(71,42,True),(79,48,False)):
        properties(E.SubElement(detail,'label',id=str(component),model=str(model)),p3=visible)
    for action,component,model,caption,name in ((130,72,43,5,'LoadNow'),(131,73,44,6,'Autostart')):
        E.SubElement(actions,'raAction',id=str(action));checkbox=E.SubElement(detail,'checkbox',id=str(component),action=str(action),model=str(model),textModel=str(caption),text=texts[name][1]);properties(checkbox,p1=False)
    E.SubElement(actions,'raAction',id='132')
    adopt=E.SubElement(detail,'button',id='77',action='132',model='7',text=texts['AddToManager'][1]);properties(adopt,p1=False,p3=False)
    for component,model in ((74,45),(75,46)):
        properties(E.SubElement(detail,'label',id=str(component),model=str(model)),p3=False)
    E.indent(root);(out/'NpmManager.xml').write_bytes(E.tostring(root,encoding='utf-8',xml_declaration=True))
    (out/'NpmManager.manifest').write_text('''<?xml version="1.0" encoding="utf-8"?>
<plugin><name>NpmManager</name><type>App</type><file>{pluginDir}/NpmManager</file>
<config><autoStart>no</autoStart><dependencies><pluginAppConnector><type>Etch</type><id>210</id><asyncCallbacks>yes</asyncCallbacks></pluginAppConnector></dependencies>
<parameters><DescFile>{pluginDir}/NpmManager.xml</DescFile><TextDBFile>{pluginDir}/NpmManager_ALL_Texts.zip</TextDBFile><ImageDBFile>{pluginDir}/NpmManager_ALL_Images.zip</ImageDBFile></parameters></config></plugin>
''',encoding='utf-8')
    groups=(('Texts',{lang+'.txt':('100000='+display+'\n'+''.join(
                number+'='+(russian if lang=='ru' else english)+'\n' for number,english,russian in texts.values())).encode('utf-8')
                for lang,display in LANGUAGES.items()}),
            ('Images',{str(id)+'.png':(ROOT/'assets/ui'/f'{name}.png').read_bytes() for id,name in IMAGES.items()}))
    for suffix,files in groups:
        with zipfile.ZipFile(out/f'NpmManager_ALL_{suffix}.zip','w') as z:
            for name,raw in files.items():
                info=zipfile.ZipInfo(name,(2026,1,1,0,0,0));info.compress_type=zipfile.ZIP_DEFLATED;z.writestr(info,raw)
    return out

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--output',type=Path,default=ROOT/'build/lab/NpmManager')
    print(generate(parser.parse_args().output))
