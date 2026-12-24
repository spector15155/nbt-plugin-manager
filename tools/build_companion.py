#!/usr/bin/env python3
"""Build the temporary and installed Bluetooth agent bundled in the APK."""
from pathlib import Path
import argparse,hashlib,os,subprocess,struct
ROOT=Path(__file__).resolve().parents[1]
ANDROID=ROOT.parent/'nbt-workbench-android'
BUILD=ROOT/'build/companion';BUILD.mkdir(parents=True,exist_ok=True)
VERSION=os.environ.get("NBT_BUILD_AGENT_VERSION","0.2.26-dev")

def signing_key():
    from cryptography.hazmat.primitives import serialization
    from cryptography.hazmat.primitives.asymmetric import rsa
    path=Path(os.environ.get("NBT_AGENT_SIGNING_KEY",Path.home()/".nbt-store"/"agent-signing.pem")).resolve()
    if path.is_relative_to(ROOT.parent):
        raise ValueError("Keep the agent signing key outside the workspace")
    key=serialization.load_pem_private_key(path.read_bytes(),password=None)
    if not isinstance(key,rsa.RSAPrivateKey) or key.key_size!=2048:
        raise ValueError("Expected RSA-2048 agent signing key")
    public=key.public_key().public_bytes(serialization.Encoding.DER,serialization.PublicFormat.PKCS1)
    (BUILD/"agent_release_key.hpp").write_text("static const unsigned char releaseKey[]={"+
        ",".join(map(str,public))+"};\n",encoding="ascii")
    return key

def main():
    from cryptography.hazmat.primitives import hashes
    from cryptography.hazmat.primitives.asymmetric import padding
    key=signing_key()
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
    entry=BUILD/'libNpmManagerAgent.so'
    # This library loads inside HmiMain3D. Use the same ABI as NpmManager.
    subprocess.run([str(sdk/'usr/bin/qcc.exe'),'-Vgcc_ntoarmv7le_gpp','-O2','-D_QNX_SOURCE',
        '-fno-exceptions','-fno-rtti',
        '-march=armv7-a','-mfpu=vfpv3','-mfloat-abi=softfp','-fPIC','-shared',
        '-Wl,-soname,libNpmManagerAgent.so','-o',str(entry),str(ROOT/'hmi/agent_entry.cpp'),'-lang-c++'],
        env=environment,check=True)
    raw_entry=entry.read_bytes()
    if (not raw_entry.startswith(b'\x7fELF') or b'pluginAppInfo' not in raw_entry or
            b'libcpp.so' in raw_entry or b'/fs/sda1/opt/nbtpm-bt/agent\0' not in raw_entry or len(raw_entry)>262144):
        raise ValueError('Invalid Bluetooth startup module')
    (BUILD/'agent_entry_blob.hpp').write_text('static const unsigned char agentEntryBlob[]={\n'+
        '\n'.join(','.join(map(str,raw_entry[i:i+32]))+',' for i in range(0,len(raw_entry),32))+'\n};\n',encoding='ascii')
    tls=ROOT/'build/companion-tls/target/armv7/libnbt_companion_tls.a'
    if not tls.is_file():raise RuntimeError('Build tools/build_companion_tls.py first')
    with (BUILD/'phone_helpers.hpp').open('w',encoding='ascii',newline='\n') as h:
        for name,path,marker in [('Unload','lab/nbtpm-store-unload',b'NBTPM-STORE-UNLOAD-1'),
                                 ('Lifecycle','lab/nbtpm-store-lifecycle',b'NBTPM-STORE-LIFECYCLE-1')]:
            blob=(ROOT/'build'/path).read_bytes()
            if marker not in blob or len(blob)>1024*1024: raise ValueError('Invalid '+name)
            h.write('static const unsigned char phone'+name+'[]={\n')
            for i in range(0,len(blob),32): h.write(','.join(map(str,blob[i:i+32]))+',\n')
            h.write('};\n')
    output=BUILD/'nbtpm-companion' 
    import re
    if not re.fullmatch(r"[0-9]{1,3}\.[0-9]{1,3}\.[0-9]{1,3}-dev", VERSION):
        raise ValueError("Invalid agent build version")
    (BUILD/"agent_build_version.hpp").write_text(
        f'static const char kInstalledAgentVersion[]="{VERSION}";\n', encoding="ascii", newline="\n")
    command=[str(sdk/'usr/bin/qcc.exe'),'-Vgcc_ntoarmv7le_cpp','-O2','-Wall','-D_QNX_SOURCE','-DNBTPM_COMPANION_LAB','-DNBTPM_AGENT_BUILD_VERSION','-march=armv7-a','-mfpu=vfpv3','-mfloat-abi=softfp','-I'+str(BUILD),'-I'+str(ROOT/'companion'),'-o',str(output),str(ROOT/'companion/agent.cpp'),str(ROOT/'companion/gap_service.cpp'),str(tls),'-lcrypto','-lz','-lsocket','-lang-c++']
    subprocess.run(command,env=environment,check=True)
    raw=output.read_bytes();assert raw[:7]==b'\x7fELF\x01\x01\x01' and struct.unpack_from('<HH',raw,16)==(2,40)
    assert len(raw)<=8*1024*1024,'Agent exceeds explicit RAM upload budget'
    for token in [VERSION.encode(),b'NBTPMB01',b'NbtStoreDebug',b'NBTPM-BT-LEASE-1',b'/dev/nbtstore',b'BtCtrl',digest.encode()]:assert token in raw,token
    if not (args.android_root/'app/src/main').is_dir():
        print('Built temporary agent:',output,'(pass --android-root to export APK assets)');return
    assets=args.android_root/'app/src/main/assets/companion';assets.mkdir(parents=True,exist_ok=True)
    message=("NBT-AGENT-1\n"+VERSION+"\n"+hashlib.sha256(raw).hexdigest()+"\n").encode("ascii")
    signature=key.sign(message,padding.PKCS1v15(),hashes.SHA256())
    key.public_key().verify(signature,message,padding.PKCS1v15(),hashes.SHA256())
    (assets/'agent.sig').write_bytes(signature)
    (assets/'agent.bin').write_bytes(raw)
    (assets/'metadata.properties').write_text('NBTPM-COMPANION-ASSET-1\nversion='+VERSION+'\nsha256='+hashlib.sha256(raw).hexdigest()+'\nsize='+str(len(raw))+'\ninstaller.sha256='+digest+'\nservice.uuid=f861b20a-c7b1-4cf3-8908-59b049a1b8d0\nmax.lease.seconds=1800\ninstalled.enrollment=true\n',encoding='ascii',newline='\n')
    sources=list((ROOT/'build/companion-tls').glob('**/mbedtls-3.6.7/LICENSE'))
    if not sources:raise RuntimeError('Mbed TLS license missing; no redistributable agent asset')
    (assets/'MBEDTLS-LICENSE.txt').write_bytes(sources[0].read_bytes())
    print('Bluetooth companion asset:',len(raw),hashlib.sha256(raw).hexdigest())
if __name__=='__main__':main()
