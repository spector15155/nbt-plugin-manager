#!/usr/bin/env python3
"""Build a flat, bounded NBTPM package from trusted PluginApp release files."""
import argparse
import hashlib
from pathlib import Path
import re
import shutil
import tempfile
import xml.etree.ElementTree as ET
import zipfile

def names(identifier):
    if identifier == "NpmManager" or not (identifier == "NbtAad" or re.fullmatch(r"Npm[A-Za-z0-9]+", identifier)):
        raise ValueError("PM001/PM008: only NbtAad and Npm* add-ons; manager is reserved")
    if len(identifier) > 40:
        raise ValueError("PM003: identifier too long")
    return (["nbt-aad"] if identifier == "NbtAad" else []) + [
        f"lib{identifier}.so", f"{identifier}.manifest", f"{identifier}.xml",
        f"{identifier}_ALL_Texts.zip", f"{identifier}_ALL_Images.zip"]

def build(identifier, version, fingerprint, plugin, daemon, output):
    files = names(identifier)
    if not re.fullmatch(r"[0-9]{1,3}\.[0-9]{1,3}\.[0-9]{1,3}", version):
        raise ValueError("PM014: use major.minor.patch, components 0..999")
    if not re.fullmatch(r"[0-9a-f]{64}", fingerprint):
        raise ValueError("PM002: exact device fingerprint required")
    output, plugin = Path(output), Path(plugin)
    if output.exists():
        raise ValueError("PM009: output already exists")
    blobs = []
    for name in files:
        source = Path(daemon) if name == "nbt-aad" and daemon else plugin / name
        if source.is_symlink() or not source.is_file() or not 0 < source.stat().st_size <= 32 * 1024 * 1024:
            raise ValueError(f"PM003: missing/linked/oversized file {source}")
        data = source.read_bytes()
        if name.endswith(".so") or name == "nbt-aad":
            kind = 2 if name == "nbt-aad" else 3
            if (len(data) < 20 or data[:7] != b"\x7fELF\x01\x01\x01" or
                int.from_bytes(data[16:18], "little") != kind or int.from_bytes(data[18:20], "little") != 40):
                raise ValueError(f"PM002: not ARM ELF32 LE: {name}")
        elif name.endswith(".manifest"):
            root = ET.fromstring(data)
            expected = {"name": identifier, "type": "App", "file": "{pluginDir}/" + identifier,
                        "config/parameters/DescFile": "{pluginDir}/" + identifier + ".xml",
                        "config/parameters/TextDBFile": "{pluginDir}/" + identifier + "_ALL_Texts.zip",
                        "config/parameters/ImageDBFile": "{pluginDir}/" + identifier + "_ALL_Images.zip"}
            if any(root.findtext(key) != value for key, value in expected.items()):
                raise ValueError("PM005: unexpected PluginApp manifest paths/type")
        elif name.endswith(".xml"):
            root = ET.fromstring(data)
            if root.tag != "pluginApps":
                raise ValueError("PM005: expected PluginApp XML")
            for app in root.findall("pluginApp"):
                for section in ("actions", "models"):
                    nodes = app.find(section)
                    if nodes is not None:
                        ids = [n.get("id") for n in nodes]
                        if len(ids) != len(set(ids)):
                            raise ValueError("PM005: duplicate HMI identifiers")
        elif name.endswith(".zip"):
            with zipfile.ZipFile(source) as z:
                if sum(i.file_size for i in z.infolist()) > 32 * 1024 * 1024 or z.testzip():
                    raise ValueError("PM004: resource archive invalid/too large")
        blobs.append(data)
    if sum(map(len, blobs)) > 128 * 1024 * 1024:
        raise ValueError("PM012: package exceeds 128 MiB")
    lines = ["NBTPM-PACKAGE-1", f"{identifier} {version} " + ("android-auto" if identifier == "NbtAad" else "pluginapp"), fingerprint, "requires 0"]
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".npm-package-", dir=output.parent) as tmp:
        stage = Path(tmp) / "payload"
        stage.mkdir()
        for name, data in zip(files, blobs):
            (stage / name).write_bytes(data)
            lines.append(f"{hashlib.sha256(data).hexdigest()} {len(data)} {name}")
        (stage / "package.npm").write_text("\n".join(lines) + "\n", encoding="ascii")
        shutil.move(str(stage), str(output))
    return output

if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--id", required=True)
    p.add_argument("--version", required=True)
    p.add_argument("--firmware", required=True, help="Output of nbtpm fingerprint on the target HU")
    p.add_argument("--plugin", required=True, type=Path)
    p.add_argument("--daemon", type=Path)
    p.add_argument("--output", required=True, type=Path)
    a = p.parse_args()
    try:
        print(build(a.id, a.version, a.firmware, a.plugin, a.daemon, a.output))
    except (ValueError, OSError, ET.ParseError, zipfile.BadZipFile) as e:
        p.exit(1, f"{e}\n")
