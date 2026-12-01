#!/usr/bin/env python3
"""Package the paired UI build and generate exact installer pins. No target access."""
from pathlib import Path
import hashlib, json, zipfile

ROOT = Path(__file__).resolve().parents[1]
NAMES = ['libNpmManager.so', 'NpmManager.manifest', 'NpmManager.xml',
         'NpmManager_ALL_Texts.zip', 'NpmManager_ALL_Images.zip',
         'nbtpm', 'nbtpm-inspect', 'nbtpm-boot-guard', 'bootstrap.npm']

def build():
    files = {}
    for name in NAMES[:-1]:
        source = ROOT / ('build/ui-preview/NpmManager/' + name if name.startswith(('libNpm', 'Npm'))
                         else 'build/ui-preview/nbtpm' if name == 'nbtpm'
                         else 'build/nbtpm-inspect' if name == 'nbtpm-inspect'
                         else 'build/lab/' + name)
        files[name] = source.read_bytes()
    assert b'<autoStart>no</autoStart>' in files['NpmManager.manifest']
    order = ['nbtpm-inspect', 'nbtpm', 'nbtpm-boot-guard'] + NAMES[:5]
    manifest = 'NBTPM-BOOTSTRAP-1\n' + ''.join(
        f'file {name} {len(files[name])} {hashlib.sha256(files[name]).hexdigest()}\n' for name in order)
    files['bootstrap.npm'] = manifest.encode('ascii')
    digest = hashlib.sha256(files['bootstrap.npm']).hexdigest()
    output = ROOT / 'build/ui-preview/manager.zip'
    with zipfile.ZipFile(output, 'w', compression=zipfile.ZIP_STORED) as z:
        for name in ['bootstrap.npm'] + order:
            info = zipfile.ZipInfo(name, date_time=(2026, 1, 1, 0, 0, 0))
            z.writestr(info, files[name])
    header = '#ifndef NBTPM_STORE_INSTALL_PINS_HPP\n#define NBTPM_STORE_INSTALL_PINS_HPP\nnamespace npm {\n'
    header += f'const char* const storeKitDigest="{digest}";\n'
    header += 'const char* const storeNames[]={'+','.join(json.dumps(n) for n in NAMES)+'};\n'
    header += 'const unsigned storeSizes[]={'+','.join(str(len(files[n])) for n in NAMES)+'};\n'
    header += 'const char* const storeHashes[]={'+','.join(json.dumps(hashlib.sha256(files[n]).hexdigest()) for n in NAMES)+'};\n}\n#endif\n'
    (ROOT/'src/store_install_pins.hpp').write_text(header, newline='\n')
    print('Store 0.1.12-dev:', digest, output)

if __name__ == '__main__': build()
