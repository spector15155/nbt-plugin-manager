#!/usr/bin/env python3
"""Create an offline, interactive layout preview from an exported plugin inventory."""
from pathlib import Path
import argparse,base64,json,re,zipfile
import xml.etree.ElementTree as E

ROOT=Path(__file__).resolve().parents[1]
PREFIXES=('files/fs/sda0/opt/hmi/ID5/data/ro/Plugins/','files/fs/sda0/opt/hmi/ID5/data/ro/PluginsCoded/',
          'files/fs/sda1/opt/hmi/data/ID5/Plugins/','files/fs/sda1/opt/hmi/data/ID5/PluginsCoded/')
NAMES={'NbtAad':'Android Auto'}
def third_party(identifier):
    return identifier=='NbtAad' or bool(re.fullmatch(r'Npm[A-Za-z0-9]{1,37}',identifier)) and not identifier.startswith('NpmManager')
def inventory(archive):
    rows=[]
    with zipfile.ZipFile(archive) as z:
        for source,prefix in enumerate(PREFIXES):
            if source%2:continue
            for info in sorted(z.infolist(),key=lambda x:x.filename):
                if not info.filename.startswith(prefix) or not info.filename.endswith('.manifest'):continue
                parts=info.filename[len(prefix):].split('/')
                if len(parts)!=2 or not re.fullmatch(r'[A-Za-z0-9_.-]{1,64}',parts[0]) or parts[1]!=parts[0]+'.manifest':continue
                if not third_party(parts[0]):continue
                if info.file_size>16384:continue
                try:xml=E.fromstring(z.read(info))
                except E.ParseError:continue
                identifier=parts[0];kind='Not managed'
                auto=xml.findtext('./config/autoStart','').strip()
                rows.append(dict(id=identifier,name=NAMES.get(identifier,identifier)+(' (user)' if source>=2 else ''),version='unknown',kind=kind,enabled=True,autostart=auto=='yes',autoKnown=auto in ('yes','no'),icon='android-auto' if identifier=='NbtAad' else 'plugin'))
    return rows[:32]

HTML=r'''<!doctype html><html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>NBT Store — installed-plugin browser preview</title><style>
*{box-sizing:border-box}body{margin:0;background:#11151b;color:#edf2f7;font:17px 'Segoe UI',Arial,sans-serif;padding:38px 24px}main{max-width:1160px;margin:auto}.caption{font-size:13px;color:#97a6b5;margin:0 0 16px;line-height:1.6}.screen{background:linear-gradient(110deg,#05080b,#121920);border:1px solid #344353;border-radius:8px;min-height:480px;overflow:hidden;box-shadow:0 16px 70px #0007}.bar{height:83px;display:flex;align-items:center;justify-content:space-between;padding:0 40px;border-bottom:1px solid #334252}.bar h1{font-size:27px;font-weight:500;margin:0}.sub{color:#9aabbc;font-size:15px}.list{height:346px;overflow-y:auto;padding:10px 28px;scrollbar-color:#66839b #17212b;scrollbar-width:thin}.row{width:100%;display:flex;align-items:center;gap:22px;min-height:82px;background:none;color:inherit;border:1px solid transparent;border-bottom-color:#29333d;text-align:left;padding:10px 18px;font:25px inherit;cursor:pointer;border-radius:3px}.row span{font-size:25px}.row img{width:64px;height:56px}.row .arrow{margin-left:auto;color:#71899b;font-size:30px}.row:hover,.row:focus-visible{background:linear-gradient(90deg,#174566,#0a2336);border-color:#38b4ee;outline:none}.bottom{font-size:13px;color:#8296a8;padding:14px 40px}.back{border:0;background:none;color:#a6c9df;font:16px inherit;cursor:pointer;padding:10px 0}.detail{padding:22px 40px 24px;min-height:346px}.info{display:flex;justify-content:space-between;color:#9dacba;font-size:16px;margin-bottom:18px}.setting{display:flex;align-items:center;justify-content:space-between;padding:17px 2px;border-bottom:1px solid #2a3640;font-size:24px;color:#a6b0bb}.setting input{appearance:none;width:27px;height:27px;border:2px solid #697888;border-radius:3px;background:#111d27;margin:0 12px}.setting input:checked:after{content:'✓';display:block;color:#7799b0;text-align:center;font-size:25px;line-height:22px}.reason{color:#879bab;font-size:16px;line-height:1.55;max-width:780px;margin-top:25px}.empty{padding:40px;color:#a0b0bc}.tip{margin-top:16px;font-size:13px;color:#8b9ba9}button:focus-visible{outline:2px solid #38b4ee;outline-offset:3px}@media(max-width:600px){body{padding:20px 10px}.bar{padding:0 20px}.bar h1{font-size:22px}.list{padding:8px}.row{gap:12px}.row span{font-size:21px}.detail{padding:18px 20px}.info{display:block;line-height:1.8}.bottom{padding:14px 20px}}
</style><main><p class="caption">LAYOUT PREVIEW · exported inventory, not a live HU connection<br>The native version uses stock iDrive menu controls. This preview illustrates navigation; exact spacing and focus follow the car's theme.</p><section class="screen"><header class="bar"><h1 id="title">NBT Store</h1><span class="sub" id="count"></span><button class="back" id="back" hidden>‹ Installed plugins</button></header><div id="view"></div><footer class="bottom" id="footer"></footer></section><p class="tip">Click a plugin or use ↑ / ↓ and Enter. Back / Escape returns to the list. Settings are locked in this view-only build.</p></main>
<script>const rows=__ROWS__,icons=__ICONS__;let selected=0,details=false;const $=id=>document.getElementById(id);
function list(restore=false){details=false;$('title').textContent='NBT Store';$('back').hidden=true;$('count').hidden=false;$('count').textContent=rows.length+' installed plugins';const box=document.createElement('div');box.className='list';
rows.forEach((row,i)=>{const button=document.createElement('button');button.className='row';button.tabIndex=i===selected?0:-1;button.setAttribute('aria-label',row.name);const image=document.createElement('img');image.src=icons[row.icon];image.alt='';const text=document.createElement('span');text.textContent=row.name;const arrow=document.createElement('span');arrow.className='arrow';arrow.textContent='›';button.append(image,text,arrow);button.onclick=()=>{selected=i;open(row)};button.onfocus=()=>selected=i;box.append(button)});
if(!rows.length){box.textContent='No readable installed plugins';box.classList.add('empty')}$('view').replaceChildren(box);$('footer').textContent='Select a plugin to view its settings';if(restore)queueMicrotask(()=>focusRow(selected));}
function focusRow(i){const buttons=[...document.querySelectorAll('.row')];if(!buttons.length)return;selected=(i+buttons.length)%buttons.length;buttons.forEach((b,n)=>b.tabIndex=n===selected?0:-1);buttons[selected].focus();buttons[selected].scrollIntoView({block:'nearest'});}
function open(row){details=true;$('title').textContent=row.name;$('back').hidden=false;$('count').hidden=true;const page=document.createElement('div');page.className='detail';const info=document.createElement('div');info.className='info';const version=document.createElement('span');version.textContent='Version: '+row.version;const kind=document.createElement('span');kind.textContent=row.kind;info.append(version,kind);page.append(info);
for(const [name,on,known] of [['Enabled',row.enabled,true],['Autostart',row.autostart,row.autoKnown]]){if(!known)continue;const label=document.createElement('label');label.className='setting';const text=document.createElement('span');text.textContent=name;const input=document.createElement('input');input.type='checkbox';input.checked=on;input.disabled=true;label.append(text,input);page.append(label)}const note=document.createElement('p');note.className='reason';note.textContent='Management requires a supported adapter and explicit adoption.';page.append(note);$('view').replaceChildren(page);$('footer').textContent='Displayed settings are unchanged. Autostart verification remains required.';}
$('back').onclick=()=>list(true);document.addEventListener('keydown',e=>{if(details&&(e.key==='Escape'||e.key==='ArrowLeft')){e.preventDefault();list(true)}else if(!details&&(e.key==='ArrowDown'||e.key==='ArrowUp')){e.preventDefault();focusRow(selected+(e.key==='ArrowDown'?1:-1))}});list();</script></html>'''

def generate(archive,out):
    icons={name:'data:image/svg+xml;base64,'+base64.b64encode((ROOT/'assets/ui'/f'{name}.svg').read_bytes()).decode() for name in ('store','android-auto','plugin','system')}
    data=HTML.replace('__ROWS__',json.dumps(inventory(archive)).replace('<','\\u003c')).replace('__ICONS__',json.dumps(icons))
    out=Path(out);out.parent.mkdir(parents=True,exist_ok=True);out.write_text(data,encoding='utf-8');return out
if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('archive',type=Path);parser.add_argument('--output',type=Path,default=ROOT/'build/ui-preview/store-preview.html')
    args=parser.parse_args();print(generate(args.archive,args.output))
