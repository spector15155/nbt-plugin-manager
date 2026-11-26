#!/usr/bin/env python3
"""Build the temporary and installed Bluetooth agent bundled in the APK."""
from pathlib import Path
import argparse,hashlib,os,subprocess,struct
ROOT=Path(__file__).resolve().parents[1]
ANDROID=ROOT.parent/'nbt-workbench-android'
BUILD=ROOT/'build/companion';BUILD.mkdir(parents=True,exist_ok=True)
def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--android-root',type=Path,default=ANDROID);args=parser.parse_args()
    installer=(ROOT/'build/lab/nbtpm-store-install').read_bytes()
    assert 52<=len(installer)<=1024*1024 and b'NBTPM-STORE-INSTALL-1' in installer
    digest=hashlib.sha256(installer).hexdigest()
    header=BUILD/'companion_installer_blob.hpp'
    data='\n'.join(','.join(str(v) for v in installer[i:i+32])+',' for i in range(0,len(installer),32))
    header.write_text('#ifndef NBTPM_COMPANION_INSTALLER_BLOB_HPP\n#define NBTPM_COMPANION_INSTALLER_BLOB_HPP\nconst unsigned char npmBtInstaller[]={\n'+data+'\n};\nconst unsigned npmBtInstallerSize='+str(len(installer))+';\nconst char* const npmBtInstallerSha="'+digest+'";\n#endif\n',encoding='ascii',newline='\n')
    sdk=Path(os.environ.get('QNX_HOST','C:/QNX650/host/win32/x86'))
    environment=dict(os.environ,QNX_HOST=str(sdk),QNX_TARGET=os.environ.get('QNX_TARGET','C:/QNX650/target/qnx6'))
    environment['PATH']=str(sdk/'usr/bin')+os.pathsep+environment['PATH']
    tls=ROOT/'build/companion-tls/target/armv7/libnbt_companion_tls.a'
    if not tls.is_file():raise RuntimeError('Build tools/build_companion_tls.py first')
    output=BUILD/'nbtpm-companion'
    command=[str(sdk/'usr/bin/qcc.exe'),'-Vgcc_ntoarmv7le_cpp','-O2','-Wall','-D_QNX_SOURCE','-DNBTPM_COMPANION_LAB','-march=armv7-a','-mfpu=vfpv3','-mfloat-abi=softfp','-I'+str(BUILD),'-I'+str(ROOT/'companion'),'-o',str(output),str(ROOT/'companion/agent.cpp'),str(ROOT/'companion/gap_service.cpp'),str(ROOT/'companion/spp_gate.cpp'),str(tls),'-lcrypto','-lz','-lsocket','-lang-c++']
    subprocess.run(command,env=environment,check=True)
    raw=output.read_bytes();assert raw[:7]==b'\x7fELF\x01\x01\x01' and struct.unpack_from('<HH',raw,16)==(2,40)
    assert len(raw)<=8*1024*1024,'Agent exceeds explicit RAM upload budget'
    for token in [b'NBTPMB01',b'NbtStoreDebug',b'NBTPM-BT-LEASE-1',b'NBTMediaMainApp',b'/dev/nbtstore',b'BtCtrl',digest.encode()]:assert token in raw,token
    if not (args.android_root/'app/src/main').is_dir():
        print('Built temporary agent:',output,'(pass --android-root to export APK assets)');return
    assets=args.android_root/'app/src/main/assets/companion';assets.mkdir(parents=True,exist_ok=True)
    (assets/'agent.bin').write_bytes(raw)
    (assets/'metadata.properties').write_text('NBTPM-COMPANION-ASSET-1\nversion=0.2.2-dev\nsha256='+hashlib.sha256(raw).hexdigest()+'\nsize='+str(len(raw))+'\ninstaller.sha256='+digest+'\nservice.uuid=f861b20a-c7b1-4cf3-8908-59b049a1b8d0\nmax.lease.seconds=1800\ninstalled.enrollment=true\n',encoding='ascii',newline='\n')
    sources=list((ROOT/'build/companion-tls').glob('**/mbedtls-3.6.7/LICENSE'))
    if not sources:raise RuntimeError('Mbed TLS license missing; no redistributable agent asset')
    (assets/'MBEDTLS-LICENSE.txt').write_bytes(sources[0].read_bytes())
    print('Bluetooth companion asset:',len(raw),hashlib.sha256(raw).hexdigest())
if __name__=='__main__':main()
