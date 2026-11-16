#!/usr/bin/env python3
"""Generate the installed-plugin browser. Does not install resources or alter NbtAad."""
from pathlib import Path
import argparse
import zipfile
import xml.etree.ElementTree as E

ROOT=Path(__file__).resolve().parents[1]
ROWS=32
IMAGES={55001:'store',55002:'android-auto',55003:'plugin',55004:'system'}
def properties(node,**values):
    container=E.SubElement(node,'properties')
    for key,value in values.items():E.SubElement(container,'property',id=key.removeprefix('p'),value=str(value).lower())

def generate(out):
    out=Path(out);out.mkdir(parents=True,exist_ok=True)
    root=E.Element('pluginApps')
    app=E.SubElement(root,'pluginApp',applicationType='Custom',applicationWeight='190',entryButtonFocusID='32754',insertAfterFocusID='2270',insertStateID='20',text='NBT Store')
    E.SubElement(app,'entryButton',action='5',id='1',model='3',imageModel='4',previewModel='13')
    actions=E.SubElement(app,'actions');E.SubElement(actions,'hmiAction',id='5',target='10');E.SubElement(actions,'hmiAction',id='8',target='10')
    models=E.SubElement(app,'models');E.SubElement(models,'textIdModel',id='3',textId='1');E.SubElement(models,'imageIdModel',id='4',imageId='55001')
    E.SubElement(models,'raPreviewModel',id='13',modelType='StatePreview',previewState='10')
    E.SubElement(models,'textIdModel',id='5',textId='2');E.SubElement(models,'textIdModel',id='6',textId='3');E.SubElement(models,'textIdModel',id='7',textId='4');E.SubElement(models,'raDataModel',id='11')
    states=E.SubElement(app,'hmiStates');home=E.SubElement(states,'hmiState',id='10',text='Installed plugins',textModel='3')
    components=E.SubElement(home,'components');E.SubElement(components,'label',id='12',model='11',text='Reading installed plugins...')
    for i in range(ROWS):
        E.SubElement(actions,'hmiAction',id=str(100+i),target=str(1000+i))
        E.SubElement(models,'raDataModel',id=str(200+i));E.SubElement(models,'imageIdModel',id=str(300+i),imageId='55003')
        for base in (500,800,900,1100):E.SubElement(models,'raDataModel',id=str(base+i))
        for base in (600,700):E.SubElement(models,'raBoolModel',id=str(base+i))
        row=E.SubElement(components,'button',id=str(400+i),model=str(200+i),imageModel=str(300+i),action=str(100+i))
        properties(row,p1=False,p3=False)
        state=E.SubElement(states,'hmiState',id=str(1000+i),parentId='10',text='Plugin settings',textModel=str(200+i))
        detail=E.SubElement(state,'components');base=4000+i*4
        E.SubElement(detail,'label',id=str(base),model=str(500+i));E.SubElement(detail,'label',id=str(5000+i),model=str(800+i))
        for action,component,model,text_model,text in ((2000+i*2,base+1,600+i,5,'Enabled'),(2001+i*2,base+2,700+i,6,'Autostart')):
            E.SubElement(actions,'raAction',id=str(action))
            checkbox=E.SubElement(detail,'checkbox',id=str(component),action=str(action),model=str(model),textModel=str(text_model),text=text)
            properties(checkbox,p1=False)
        E.SubElement(detail,'label',id=str(base+3),model=str(900+i));E.SubElement(detail,'label',id=str(6000+i),model=str(1100+i))
        E.SubElement(detail,'button',id=str(7000+i),action='8',model='7',text='Back')
    E.indent(root);(out/'NpmManager.xml').write_bytes(E.tostring(root,encoding='utf-8',xml_declaration=True))
    (out/'NpmManager.manifest').write_text('''<?xml version="1.0" encoding="utf-8"?>
<plugin><name>NpmManager</name><type>App</type><file>{pluginDir}/NpmManager</file>
<config><autoStart>no</autoStart><dependencies><pluginAppConnector><type>Etch</type><id>210</id><asyncCallbacks>yes</asyncCallbacks></pluginAppConnector></dependencies>
<parameters><DescFile>{pluginDir}/NpmManager.xml</DescFile><TextDBFile>{pluginDir}/NpmManager_ALL_Texts.zip</TextDBFile><ImageDBFile>{pluginDir}/NpmManager_ALL_Images.zip</ImageDBFile></parameters></config></plugin>
''',encoding='utf-8')
    groups=(('Texts',{lang+'.txt':('100000='+lang+'\n1=NBT Store\n2=Enabled\n3=Autostart\n4=Back\n').encode() for lang in ('en-UK','en-US','de','es-ES','es-US','fr-FR','fr-CA','it','pt','ru')}),
            ('Images',{str(id)+'.png':(ROOT/'assets/ui'/f'{name}.png').read_bytes() for id,name in IMAGES.items()}))
    for suffix,files in groups:
        with zipfile.ZipFile(out/f'NpmManager_ALL_{suffix}.zip','w') as z:
            for name,raw in files.items():
                info=zipfile.ZipInfo(name,(2026,1,1,0,0,0));info.compress_type=zipfile.ZIP_DEFLATED;z.writestr(info,raw)
    return out

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--output',type=Path,default=ROOT/'build/lab/NpmManager')
    print(generate(parser.parse_args().output))
