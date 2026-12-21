"""Prepare a signed NBT Store release locally. No network access unless --draft is set."""
import argparse
import hashlib
import json
import os
import shutil
import sys
import tempfile
from pathlib import Path
import re
import subprocess
import zipfile

from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import padding, rsa

ROOT = Path(__file__).resolve().parents[1]
FILES = (
    "companion/agent.bin", "companion/agent.sig",
    "manual/discovery.bin", "manual/load.bin", "manual/registered.bin",
    "manual/registration.bin", "manual/version.bin", "recovery/probe.bin",
    "store-install/installer.bin", "store-lifecycle/lifecycle.bin",
    "store-unload/unload.bin", "store/manager.zip",
)
LIMIT = 64 * 1024 * 1024




REPO = "spector15155/nbt-plugin-manager"
DOMAIN = b"NBT-STORE-RELEASE-1\n"
HELPERS = {
    "manual/discovery": "manual-discovery", "manual/load": "manual-load",
    "manual/registration": "manual-registration", "manual/registered": "registered-start",
    "manual/version": "manual-version", "recovery/probe": "recovery-probe",
    "store-install/installer": "store-install", "store-lifecycle/lifecycle": "store-lifecycle",
    "store-unload/unload": "store-unload",
}


def metadata(stem):
    folder, name = stem.split("/")
    return folder + "/" + (name if folder == "manual" and name != "discovery" else "metadata") + ".properties"


FILES += tuple(map(metadata, HELPERS)) + (
    "companion/metadata.properties", "store/metadata.properties", "store-install/kit.sha256",
    "companion/MBEDTLS-LICENSE.txt", "store/LICENSE.md", "store/NOTICE.md",
)


def properties(path):
    return dict(line.split("=", 1) for line in path.read_text().splitlines() if "=" in line)


def check_assets(assets, public):
    store = properties(assets / "store/metadata.properties")
    agent = properties(assets / "companion/metadata.properties")
    kit = (assets / "store-install/kit.sha256").read_text().strip()
    with zipfile.ZipFile(assets / "store/manager.zip") as archive:
        if digest(archive.read("bootstrap.npm")) != kit or kit != store["manifest.sha256"]:
            raise ValueError("Manager kit mismatch")
    if digest((assets / "store/manager.zip").read_bytes()) != store["archive.sha256"]:
        raise ValueError("Manager ZIP mismatch")
    for stem in [*HELPERS, "companion/agent"]:
        info = properties(assets / metadata(stem))
        data = (assets / (stem + ".bin")).read_bytes()
        if info["sha256"] != digest(data) or int(info["size"]) != len(data):
            raise ValueError(f"Stale metadata for {stem}")
    installer = (assets / "store-install/installer.bin").read_bytes()
    if kit.encode() not in installer or digest(installer) != agent["installer.sha256"]:
        raise ValueError("Installer, agent and manager must come from the same build")
    message = f"NBT-AGENT-1\n{agent['version']}\n{agent['sha256']}\n".encode()
    public.verify((assets / "companion/agent.sig").read_bytes(), message, padding.PKCS1v15(), hashes.SHA256())
    return store["version"], agent["version"]


def build(assets, sdk):
    host = sdk / "host/win32/x86"
    env = dict(os.environ, QNX_HOST=host.as_posix(), QNX_TARGET=(sdk / "target/qnx6").as_posix(),
               PATH=str(host / "usr/bin") + os.pathsep + os.environ["PATH"])
    def run(*cmd):
        subprocess.run(cmd, check=True, env=env, cwd=ROOT)
    make = host / "usr/bin/make.exe"
    py = sys.executable
    (ROOT / "build/lab").mkdir(exist_ok=True, parents=True)
    run(py, "tools/resources.py", "--output", "build/ui-preview/NpmManager")
    run(make, "-B", "build/nbtpm-inspect", "build/ui-preview/nbtpm",
        "build/ui-preview/NpmManager/libNpmManager.so", "build/lab/nbtpm-boot-guard")
    run(py, "tools/store_install_kit.py")
    run(make, "-B", *["build/lab/nbtpm-" + value for value in HELPERS.values()])
    if not (ROOT / "build/companion-tls/target/armv7/libnbt_companion_tls.a").exists():
        run(py, "tools/build_companion_tls.py")
    assets.mkdir(parents=True)
    run(py, "tools/build_companion.py", "--android-root", assets.parents[3])
    for stem, target in HELPERS.items():
        data = (ROOT / "build/lab" / ("nbtpm-" + target)).read_bytes()
        binary = assets / (stem + ".bin")
        binary.parent.mkdir(exist_ok=True)
        binary.write_bytes(data)
        kind = "PROBE" if stem == "recovery/probe" else "TRANSPORT"
        (assets / metadata(stem)).write_bytes(
            f"NBTPM-{kind}-ASSET-1\nsha256={digest(data)}\nsize={len(data)}\n".encode())
    store = assets / "store"
    store.mkdir()
    for name in ("NOTICE.md", "LICENSE.md"):
        shutil.copyfile(ROOT / name, store / name)
    archive = store / "manager.zip"
    shutil.copyfile(ROOT / "build/ui-preview/manager.zip", archive)
    with zipfile.ZipFile(archive) as kit:
        pin = digest(kit.read("bootstrap.npm"))
    (assets / "store-install/kit.sha256").write_bytes((pin + "\n").encode())
    from store_install_kit import STORE_VERSION
    (store / "metadata.properties").write_bytes(
        f"version={STORE_VERSION}\narchive.sha256={digest(archive.read_bytes())}\nmanifest.sha256={pin}\n".encode())

def digest(data):
    return hashlib.sha256(data).hexdigest()


def validate_version(version):
    if not re.fullmatch(r"(?:0|[1-9][0-9]{0,3})(?:\.(?:0|[1-9][0-9]{0,3})){2}", version):
        raise ValueError("Expected a stable version such as 1.2.3")
    return version


def make_bundle(assets, output, version, private_key):
    validate_version(version)
    if not isinstance(private_key, rsa.RSAPrivateKey) or private_key.key_size != 2048:
        raise ValueError("Use the RSA-2048 agent signing key")
    store, agent = check_assets(assets, private_key.public_key())
    output.mkdir(parents=True, exist_ok=False)
    archive = output / "components.zip"
    total = 0
    with zipfile.ZipFile(archive, "x", zipfile.ZIP_STORED) as package:
        for name in FILES:
            source = assets / name
            total += source.stat().st_size
            if not source.stat().st_size or total > LIMIT or not source.resolve().is_relative_to(assets.resolve()):
                raise ValueError(f"Invalid asset: {name}")
            data = source.read_bytes()
            if name == "store/manager.zip":
                with zipfile.ZipFile(source) as kit:
                    if not kit.namelist() or kit.testzip():
                        raise ValueError("Damaged Store kit")
            package.writestr(zipfile.ZipInfo(name), data)
    payload = archive.read_bytes()
    manifest = json.dumps(dict(format=1, store=store, agent=agent, version=version, size=len(payload),
                               sha256=digest(payload)), sort_keys=True, separators=(",", ":")).encode()
    signature = private_key.sign(DOMAIN + manifest, padding.PKCS1v15(), hashes.SHA256())
    (output / "manifest.json").write_bytes(manifest)
    (output / "manifest.sig").write_bytes(signature)
    # Same framing as the Android offline cache. The test file never goes to GitHub.
    (output / f"nbt-store-{version}.nbtkit").write_bytes(
        len(manifest).to_bytes(2, "big") + manifest + signature + payload)
    return archive

def verify_bundle(folder, version, public_key):
    raw = (folder / "manifest.json").read_bytes()
    public_key.verify((folder / "manifest.sig").read_bytes(), DOMAIN + raw, padding.PKCS1v15(), hashes.SHA256())
    data = (folder / "components.zip").read_bytes()
    info = json.loads(raw)
    if info != dict(format=1, store=info["store"], agent=info["agent"], version=validate_version(version), size=len(data), sha256=digest(data)):
        raise ValueError("Bundle digest, version or size mismatch")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("version", type=validate_version)
    parser.add_argument("--assets", type=Path, help="Local validation of a previously built asset directory")
    parser.add_argument("--sdk", type=Path, default=Path("C:/QNX650"))
    parser.add_argument("--draft", action="store_true")
    args = parser.parse_args()
    args.key = Path(os.environ.get("NBT_AGENT_SIGNING_KEY", Path.home()/".nbt-store/agent-signing.pem"))
    if args.draft and args.assets:
        parser.error("Drafts require a fresh build")
    tag = "v" + args.version
    if args.key.resolve().is_relative_to(ROOT.parent):
        parser.error("Keep the private signing key outside the workspace")
    if args.draft:
        gh = shutil.which("gh") or str(Path(os.getenv("ProgramFiles", "C:/Program Files")) / "GitHub CLI/gh.exe")
        if not Path(gh).is_file():
            parser.error("Install GitHub CLI and run gh auth login first")
        if subprocess.check_output(["git", "status", "--porcelain"], cwd=ROOT):
            parser.error("Commit the release changes before preparing a draft")
        head = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
        subprocess.run([gh, "api", f"repos/{REPO}/commits/{head}", "--silent"], check=True, cwd=ROOT)
    key = serialization.load_pem_private_key(args.key.read_bytes(), password=None)
    public = key.public_key()
    output = ROOT / "dist" / tag
    output.parent.mkdir(exist_ok=True)
    names = ("manifest.json", "manifest.sig", "components.zip")
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        assets = args.assets or Path(tmp) / "app/src/main/assets"
        if not args.assets:
            build(assets, args.sdk.resolve())
        staged = Path(tmp) / "release"
        make_bundle(assets, staged, args.version, key)
        verify_bundle(staged, args.version, public)
        if output.exists():
            if any((output / name).read_bytes() != (staged / name).read_bytes() for name in names):
                parser.error(f"{output} contains a different build. Choose a new release version.")
            test_file = f"nbt-store-{args.version}.nbtkit"
            if not (output / test_file).exists():
                (staged / test_file).rename(output / test_file)
            elif (output / test_file).read_bytes() != (staged / test_file).read_bytes():
                parser.error("Local test kit differs from the release. Refusing to draft.")
        else:
            staged.rename(output)
    print(f"Verified {output}")
    if args.draft:
        if subprocess.check_output(["git", "status", "--porcelain"], cwd=ROOT) or (
                subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip() != head):
            parser.error("Build changed the checkout. Review generated pins and commit before drafting.")
        subprocess.run([gh, "release", "create", tag, "--repo", REPO,
                        "--draft", "--target", head, "--generate-notes",
                        *[str(output / name) for name in names]],
                       cwd=ROOT, check=True)


if __name__ == "__main__":
    main()
