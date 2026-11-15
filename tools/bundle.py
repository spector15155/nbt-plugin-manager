#!/usr/bin/env python3
from pathlib import Path
import hashlib
import time
import zipfile
ROOT = Path(__file__).resolve().parents[1]
dest = ROOT / "dist"
dest.mkdir(exist_ok=True)
archive = dest / ("nbtpm-diagnostics-" + time.strftime("%Y%m%d-%H%M%S") + ".zip")
files = {"nbtpm-inspect": ROOT / "build/nbtpm-inspect", "README.md": ROOT / "docs/DIAGNOSTICS.md"}
for name in ("SAFETY.md", "LIMITATIONS.md", "LIMITATIONS.json", "RECOVERY.md"):
    files[name] = ROOT / "docs" / name
for name in ("LICENSE.md", "NOTICE.md"):
    files[name] = ROOT / name
files["licenses/OpenSSL.txt"] = ROOT / "licenses/OpenSSL.txt"
hashes = []
with zipfile.ZipFile(archive, "x", zipfile.ZIP_DEFLATED) as z:
    for name, path in files.items():
        data = path.read_bytes()
        z.writestr(name, data)
        hashes.append(hashlib.sha256(data).hexdigest() + "  " + name)
    z.writestr("SHA256SUMS", "\n".join(hashes) + "\n")
with zipfile.ZipFile(archive) as z:
    assert not any(n.endswith(('.so', '.manifest', '.xml')) or n in ('nbtpm', 'nbtpm-boot-guard') for n in z.namelist())
    assert z.testzip() is None
    for line in z.read("SHA256SUMS").decode().splitlines():
        digest, name = line.split("  ", 1)
        assert hashlib.sha256(z.read(name)).hexdigest() == digest
print(archive)
