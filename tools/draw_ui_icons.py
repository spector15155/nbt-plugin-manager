#!/usr/bin/env python3
"""Render original vector menu glyphs. Optional regeneration tool: requires Pillow."""
from pathlib import Path
import xml.etree.ElementTree as E
from PIL import Image, ImageDraw

ROOT=Path(__file__).resolve().parents[1]/'assets'/'ui'
W,H,S=64,56,4
ICONS={
 'store': [('rect',(13,18,51,48),6,None,'#e7edf3',3),('line',(23,19,23,14,28,8,36,8,41,14,41,19),0,None,'#e7edf3',3),('line',(23,33,30,40,43,27),0,None,'#36b9ee',4)],
 'android-auto': [('poly',(32,7,53,46,32,36,11,46),0,'#e7edf3',None,0),('poly',(32,19,40,36,32,32,24,36),0,'#36b9ee',None,0)],
 'plugin': [('rect',(12,15,46,46),5,None,'#e7edf3',3),('circle',(23,8,35,20),0,'#36b9ee',None,0),('circle',(40,24,54,38),0,'#36b9ee',None,0),('line',(21,33,28,40,38,27),0,None,'#e7edf3',3)],
 'system': [('circle',(13,9,51,47),0,None,'#aeb9c4',3),('circle',(25,21,39,35),0,None,'#aeb9c4',3),('line',(32,3,32,9),0,None,'#aeb9c4',4),('line',(32,47,32,53),0,None,'#aeb9c4',4),('line',(7,28,13,28),0,None,'#aeb9c4',4),('line',(51,28,57,28),0,None,'#aeb9c4',4)]}

def render(name,shapes):
    root=E.Element('svg',xmlns='http://www.w3.org/2000/svg',viewBox='0 0 64 56',width='64',height='56')
    image=Image.new('RGBA',(W*S,H*S),(0,0,0,0));draw=ImageDraw.Draw(image)
    for kind,coords,radius,fill,stroke,width in shapes:
        style={'fill':fill or 'none','stroke':stroke or 'none','stroke-width':str(width),'stroke-linecap':'round','stroke-linejoin':'round'};scaled=tuple(n*S for n in coords)
        if kind=='rect':
            x,y,right,bottom=coords;E.SubElement(root,'rect',x=str(x),y=str(y),width=str(right-x),height=str(bottom-y),rx=str(radius),**style)
            draw.rounded_rectangle(scaled,radius=radius*S,fill=fill,outline=stroke,width=width*S)
        elif kind=='circle':
            x,y,right,bottom=coords;E.SubElement(root,'ellipse',cx=str((x+right)/2),cy=str((y+bottom)/2),rx=str((right-x)/2),ry=str((bottom-y)/2),**style)
            draw.ellipse(scaled,fill=fill,outline=stroke,width=width*S)
        else:
            points=list(zip(coords[::2],coords[1::2]));E.SubElement(root,'polygon' if kind=='poly' else 'polyline',points=' '.join(f'{x},{y}' for x,y in points),**style)
            pts=[(x*S,y*S) for x,y in points]
            if kind=='poly':draw.polygon(pts,fill=fill)
            else:draw.line(pts,fill=stroke,width=width*S,joint='curve')
    E.indent(root);(ROOT/(name+'.svg')).write_bytes(E.tostring(root,encoding='utf-8',xml_declaration=True))
    image.resize((W,H),Image.Resampling.LANCZOS).save(ROOT/(name+'.png'))

if __name__=='__main__':
    ROOT.mkdir(parents=True,exist_ok=True)
    for name,shapes in ICONS.items():render(name,shapes)
    print(ROOT)
