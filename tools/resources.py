#!/usr/bin/env python3
"""Generate the installed-plugin browser. Does not install resources or alter NbtAad."""
from pathlib import Path
import argparse
import zipfile
import xml.etree.ElementTree as E

ROOT=Path(__file__).resolve().parents[1]
ROWS=8
IMAGES={55001:'store',55002:'android-auto',55003:'plugin',55004:'system'}
def properties(node,**values):
    container=E.SubElement(node,'properties')
    for key,value in values.items():E.SubElement(container,'property',id=key.removeprefix('p'),value=str(value).lower())

def generate(out):
    out=Path(out);out.mkdir(parents=True,exist_ok=True)
    root=E.Element('pluginApps')
    app=E.SubElement(root,'pluginApp',applicationType='Custom',applicationWeight='190',entryButtonFocusID='32754',insertAfterFocusID='2270',insertStateID='20',text='NBT Store')
    E.SubElement(app,'entryButton',action='5',id='1',model='3',imageModel='4',previewModel='13')
    actions=E.SubElement(app,'actions');E.SubElement(actions,'hmiAction',id='5',target='10')
    models=E.SubElement(app,'models');E.SubElement(models,'textIdModel',id='3',textId='1');E.SubElement(models,'imageIdModel',id='4',imageId='55001')
    E.SubElement(models,'raPreviewModel',id='13',modelType='StatePreview',previewState='10')
    # No on-screen Back on plugin details: iDrive controller / parentId handles return.
    for model,text in ((5,2),(6,3),(7,7),(8,5),(9,6)):E.SubElement(models,'textIdModel',id=str(model),textId=str(text))
    E.SubElement(models,'raDataModel',id='11')
    events=E.SubElement(app,'events');E.SubElement(events,'focusEvent',id='50',target='14')
    states=E.SubElement(app,'hmiStates');home=E.SubElement(states,'hmiState',id='10',text='Installed plugins',textModel='3')
    components=E.SubElement(home,'components');E.SubElement(components,'label',id='12',model='11',text='Reading installed plugins...')
    for i in range(ROWS):
        E.SubElement(actions,'raAction',id=str(100+i))
        E.SubElement(models,'raDataModel',id=str(20+i));E.SubElement(models,'imageIdModel',id=str(30+i),imageId='55003')
        row=E.SubElement(components,'button',id=str(60+i),model=str(20+i),imageModel=str(30+i),action=str(100+i))
        properties(row,p1=False,p3=False)
    for action,component,model in ((120,68,8),(121,69,9)):
        E.SubElement(actions,'raAction',id=str(action));button=E.SubElement(components,'button',id=str(component),model=str(model),action=str(action));properties(button,p1=False,p3=False)
    for model in (40,41,42,45,46):E.SubElement(models,'raDataModel',id=str(model))
    for model in (43,44):E.SubElement(models,'raBoolModel',id=str(model))
    state=E.SubElement(states,'hmiState',id='14',parentId='10',text='Plugin settings',textModel='40');detail=E.SubElement(state,'components')
    for component,model in ((70,41),(71,42),(74,45),(75,46)):E.SubElement(detail,'label',id=str(component),model=str(model))
    for action,component,model,text_model,text in ((130,72,43,5,'Enabled'),(131,73,44,6,'Autostart')):
        E.SubElement(actions,'raAction',id=str(action));checkbox=E.SubElement(detail,'checkbox',id=str(component),action=str(action),model=str(model),textModel=str(text_model),text=text);properties(checkbox,p1=False)
    E.SubElement(actions,'raAction',id='132')
    adopt=E.SubElement(detail,'button',id='77',action='132',model='7',text='Adopt');properties(adopt,p1=False,p3=False)
    E.indent(root);(out/'NpmManager.xml').write_bytes(E.tostring(root,encoding='utf-8',xml_declaration=True))
    (out/'NpmManager.manifest').write_text('''<?xml version="1.0" encoding="utf-8"?>
<plugin><name>NpmManager</name><type>App</type><file>{pluginDir}/NpmManager</file>
<config><autoStart>no</autoStart><dependencies><pluginAppConnector><type>Etch</type><id>210</id><asyncCallbacks>yes</asyncCallbacks></pluginAppConnector></dependencies>
<parameters><DescFile>{pluginDir}/NpmManager.xml</DescFile><TextDBFile>{pluginDir}/NpmManager_ALL_Texts.zip</TextDBFile><ImageDBFile>{pluginDir}/NpmManager_ALL_Images.zip</ImageDBFile></parameters></config></plugin>
''',encoding='utf-8')
    groups=(('Texts',{lang+'.txt':('100000='+lang+'\n1=NBT Store\n2=Enabled\n3=Autostart\n5=Previous page\n6=Next page\n7=Adopt\n').encode() for lang in ('en-UK','en-US','de','es-ES','es-US','fr-FR','fr-CA','it','pt','ru')}),
            ('Images',{str(id)+'.png':(ROOT/'assets/ui'/f'{name}.png').read_bytes() for id,name in IMAGES.items()}))
    for suffix,files in groups:
        with zipfile.ZipFile(out/f'NpmManager_ALL_{suffix}.zip','w') as z:
            for name,raw in files.items():
                info=zipfile.ZipInfo(name,(2026,1,1,0,0,0));info.compress_type=zipfile.ZIP_DEFLATED;z.writestr(info,raw)
    return out

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--output',type=Path,default=ROOT/'build/lab/NpmManager')
    print(generate(parser.parse_args().output))
