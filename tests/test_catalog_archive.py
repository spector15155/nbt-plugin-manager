"""Host tests for strict catalog archive parsing; no archive member is installed or executed."""
from pathlib import Path
import hashlib
import io
import struct
import subprocess
import tempfile
import unittest
import zipfile

ROOT = Path(__file__).resolve().parents[1]


def elf(kind):
    data = bytearray(52)
    data[:7] = b"\x7fELF\x01\x01\x01"
    struct.pack_into("<H", data, 16, kind)
    struct.pack_into("<H", data, 18, 40)
    struct.pack_into("<I", data, 20, 1)
    return bytes(data)


def plugin_manifest(auto_start):
    return ("<?xml version=\"1.0\"?><plugin><name>NbtAad</name><type>App</type>"
            "<file>{pluginDir}/NbtAad</file><config><autoStart>" + auto_start + "</autoStart>"
            "<parameters><DescFile>{pluginDir}/NbtAad.xml</DescFile>"
            "<TextDBFile>{pluginDir}/NbtAad_ALL_Texts.zip</TextDBFile>"
            "<ImageDBFile>{pluginDir}/NbtAad_ALL_Images.zip</ImageDBFile>"
            "</parameters></config></plugin>").encode()


def package(release_id="aa", auto_start="no", bad_elf=False, extra=False, kind_override=None):
    if release_id == "aa":
        files = {
            "nbt-aad": elf(3 if bad_elf else 2),
            "libNbtAad.so": elf(3),
            "NbtAad.manifest": plugin_manifest(auto_start),
            "NbtAad.xml": b"<?xml version='1.0'?><pluginApps><pluginApp/></pluginApps>",
            "NbtAad_ALL_Texts.zip": b"nested-text-resource-archive",
            "NbtAad_ALL_Images.zip": b"nested-image-resource-archive",
        }
        package_id, kind, version = "NbtAad", kind_override or "android-auto", "1.9.38"
    elif release_id == "aa-tile":
        files = {"aa-tile": elf(2)}
        package_id, kind, version = "aa-tile", kind_override or "program", "5.0.0"
    else:
        files = {"libNpmDemo.so": elf(3), "NpmDemo.manifest": b"m", "NpmDemo.xml": b"x",
                 "NpmDemo_ALL_Texts.zip": b"t", "NpmDemo_ALL_Images.zip": b"i"}
        package_id, kind, version = "NpmDemo", kind_override or "pluginapp", "1.2.3"
    rows = [f"{hashlib.sha256(data).hexdigest()} {len(data)} {name}" for name, data in files.items()]
    manifest = (f"NBTPM-PACKAGE-1\n{package_id} {version} {kind}\nfirmware deferred\nrequires 0\n" +
                "\n".join(rows) + "\n").encode()
    items = [("package.npm", manifest)] + list(files.items())
    if extra:
        items.append(("surprise.txt", b"extra"))
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w", compression=zipfile.ZIP_DEFLATED) as archive:
        for name, data in items:
            archive.writestr(name, data)
    return out.getvalue()


class CatalogArchiveTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.temp.cleanup)
        cls.binary = Path(cls.temp.name) / "catalog-archive"
        subprocess.run([
            "g++", "-std=c++98", "-Wall", "-Wextra", "-Werror", "-Wno-deprecated-declarations",
            "-I", str(ROOT), str(ROOT / "tests/test_catalog_archive.cpp"), "-lz", "-lcrypto",
            "-o", str(cls.binary)
        ], check=True)

    def run_archive(self, blob, release_id, accepted=True, expected_version=None, digest_override=None):
        version = expected_version or ("1.9.38" if release_id == "aa" else "5.0.0")
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "release.zip"
            path.write_bytes(blob)
            path.chmod(0o600)
            digest = digest_override or hashlib.sha256(blob).hexdigest()
            result = subprocess.run([str(self.binary), str(path), release_id, version,
                                     str(len(blob)), digest], capture_output=True, text=True, timeout=10)
            self.assertEqual(result.returncode, 0 if accepted else 1, result.stderr)
            return result.stdout

    def test_android_auto_requires_manifest_normalization_and_firmware_binding(self):
        result = self.run_archive(package("aa", "yes"), "aa")
        self.assertIn("package=NbtAad", result)
        self.assertIn("needs_firmware_binding=1", result)
        self.assertIn("needs_manifest_normalization=1", result)
        no_start = self.run_archive(package("aa", "no"), "aa")
        self.assertIn("needs_manifest_normalization=0", no_start)

    def test_tile_program_is_supported_but_firmware_binding_is_deferred(self):
        result = self.run_archive(package("aa-tile"), "aa-tile")
        self.assertIn("package=aa-tile", result)
        self.assertIn("needs_firmware_binding=1", result)

    def test_generic_package_and_unsafe_shapes_are_rejected(self):
        self.run_archive(package("demo"), "demo", accepted=False)
        self.run_archive(package("aa", bad_elf=True), "aa", accepted=False)
        self.run_archive(package("aa", extra=True), "aa", accepted=False)
        self.run_archive(package("aa", kind_override="program"), "aa", accepted=False)
        valid = package("aa")
        self.run_archive(valid, "aa", accepted=False, digest_override="0" * 64)
        self.run_archive(valid, "aa", accepted=False, expected_version="1.9.39")


if __name__ == "__main__":
    unittest.main()
