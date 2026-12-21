"""Prepare a signed NBT Store release locally. Use --prerelease --dry-run to build without publishing."""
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


def build(assets, sdk, prior=None):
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
    if prior:
        env["NBT_BUILD_AGENT_VERSION"] = increment(number(prior[1].removesuffix("-dev"))) + "-dev"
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
    if prior:
        STORE_VERSION = prior[0] if pin == prior[2] else increment(number(prior[0].removesuffix("-dev"))) + "-dev"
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



ASSETS = ("manifest.json", "manifest.sig", "components.zip")
BASELINE = (0, 1, 2)


def number(version):
    return tuple(map(int, validate_version(version).split(".")))


def increment(v):
    major, minor, patch = v
    if patch >= 999:
        minor, patch = minor + 1, -1
    if minor > 999:
        major, minor = major + 1, 0
    if major > 999:
        raise ValueError("Component version range exhausted")
    return f"{major}.{minor}.{patch+1}"


def versions(tags):
    for tag in tags:
        if tag.startswith("v"):
            try:
                yield number(tag[1:])
            except ValueError:
                continue


def next_version(tags):
    return increment(max([BASELINE, *versions(tags)]))


def cli(*args):
    gh = shutil.which("gh") or str(Path(os.getenv("ProgramFiles", "C:/Program Files")) / "GitHub CLI/gh.exe")
    if not Path(gh).is_file():
        raise SystemExit("Install GitHub CLI and run gh auth login first")
    return subprocess.check_output([gh, *args], cwd=ROOT, text=True, encoding="utf-8").strip()


def remote_tags():
    # A tag or a draft reserves its number, but may have no downloadable kit.
    rows = cli("api", f"repos/{REPO}/releases?per_page=100", "--paginate",
               "--jq", '.[] | [.tag_name, .draft, ([.assets[] | select(.state=="uploaded") | .name] | join(","))] | @tsv')
    reserved = cli("api", f"repos/{REPO}/tags?per_page=100", "--paginate", "--jq", ".[].name").splitlines()
    complete = []
    for row in rows.splitlines():
        tag, draft, files = (row.split("\t") + ["", ""])[:3]
        reserved.append(tag)
        if draft == "false" and set(ASSETS).issubset(files.split(",")):
            complete.append(tag)
    return reserved, complete


def download_release(tag, directory):
    cli("release", "download", tag, "--repo", REPO, "--dir", str(directory),
        *[arg for name in ASSETS for arg in ("--pattern", name)])


def promote(version, dry_run):
    tag = "v" + version
    info = json.loads(cli("release", "view", tag, "--repo", REPO,
                          "--json", "isDraft,isPrerelease,tagName"))
    if info != {"isDraft": False, "isPrerelease": True, "tagName": tag}:
        raise SystemExit("Only a published pre-release can be promoted")
    tested = ROOT / "dist" / tag
    with tempfile.TemporaryDirectory() as tmp:
        download_release(tag, tmp)
        for name in ASSETS:
            local = tested / name
            if not local.is_file() or local.read_bytes() != (Path(tmp) / name).read_bytes():
                raise SystemExit(f"Missing or different tested asset: {local}")
    if not dry_run:
        print(cli("release", "edit", tag, "--repo", REPO, "--prerelease=false", "--latest"))
    print(f"{tag}: all three assets match the local build")


def prior_components(folder, version, public):
    verify_bundle(folder, version, public)
    data = json.loads((folder / "manifest.json").read_bytes())
    with zipfile.ZipFile(folder / "components.zip") as z:
        pin = z.read("store-install/kit.sha256").decode().strip()
    return data["store"], data["agent"], pin


def previous_build(dist, version, tags, public):
    candidates = [v for v in versions(tags) if v < number(version)]
    default = ("0.1.16-dev", "0.2.26-dev", "9b9dce9d368ed034ae069286794d4bfdeac605e4224e0d43fddbb1c32447ec99")
    if not candidates or max(candidates) < BASELINE:
        return default
    previous = ".".join(map(str, max(candidates)))
    folder = dist / ("v" + previous)
    if folder.is_dir():
        return prior_components(folder, previous, public)
    if max(candidates) == BASELINE:
        return default
    with tempfile.TemporaryDirectory() as tmp:
        download_release("v" + previous, tmp)
        return prior_components(Path(tmp), previous, public)


def clean_head():
    if subprocess.check_output(["git", "status", "--porcelain"], cwd=ROOT):
        raise SystemExit("Commit changes and push the release commit before publishing")
    return subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("version", nargs="?", type=validate_version)
    parser.add_argument("--assets", type=Path, help="Local validation of a previously built asset directory")
    parser.add_argument("--sdk", type=Path, default=Path("C:/QNX650"))
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--draft", action="store_true")
    mode.add_argument("--prerelease", action="store_true", help="Publish a test build, choosing the next tag if omitted")
    mode.add_argument("--promote", action="store_true", help="Mark the exact tested pre-release as stable")
    parser.add_argument("--dry-run", action="store_true", help="Perform checks and build without writing to GitHub")
    args = parser.parse_args()
    if args.assets and (args.draft or args.prerelease or args.promote):
        parser.error("Publishing requires a fresh build")
    if not args.version and not args.prerelease:
        parser.error("Specify a version or use --prerelease for automatic numbering")
    if args.promote:
        return promote(args.version, args.dry_run)
    dist = ROOT / "dist"
    remote, published = remote_tags() if args.prerelease or args.draft else ([], [])
    local = [p.name for p in dist.glob("v*") if (p / "manifest.json").is_file()]
    tags = local + remote
    version = args.version or next_version(tags)
    tag = "v" + version
    print(f"Preparing {tag}", flush=True)
    publishing = (args.draft or args.prerelease) and not args.dry_run
    if publishing:
        if tag in remote:
            parser.error(f"{tag} already exists on GitHub")
        if args.prerelease and any(v >= number(version) for v in versions(remote)):
            parser.error("Pre-release must be newer than existing remote versions")
        head = clean_head()
        cli("api", f"repos/{REPO}/commits/{head}", "--silent")
    key_path = Path(os.environ.get("NBT_AGENT_SIGNING_KEY", Path.home()/".nbt-store/agent-signing.pem"))
    if key_path.resolve().is_relative_to(ROOT.parent):
        parser.error("Keep the private signing key outside the workspace")
    key = serialization.load_pem_private_key(key_path.read_bytes(), password=None)
    public = key.public_key()
    output = dist / tag
    dist.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=dist) as tmp:
        assets = args.assets or Path(tmp) / "app/src/main/assets"
        if not args.assets:
            prior = previous_build(dist, version, local + published, public) if number(version) > BASELINE else None
            build(assets, args.sdk.resolve(), prior)
        staged = Path(tmp) / "release"
        make_bundle(assets, staged, version, key)
        verify_bundle(staged, version, public)
        if output.exists():
            if any((output / name).read_bytes() != (staged / name).read_bytes() for name in ASSETS):
                parser.error(f"{output} contains a different build. Choose a new release version.")
            test_file = f"nbt-store-{version}.nbtkit"
            if not (output / test_file).exists():
                (staged / test_file).rename(output / test_file)
            elif (output / test_file).read_bytes() != (staged / test_file).read_bytes():
                parser.error("Local test kit differs from the release. Refusing to publish.")
        else:
            staged.rename(output)
    print(f"Verified {output}")
    if publishing:
        if clean_head() != head:
            parser.error("HEAD changed during the build")
        flags = ["--draft"] if args.draft else ["--prerelease", "--latest=false"]
        print(cli("release", "create", tag, "--repo", REPO, *flags, "--target", head,
                  "--generate-notes", *[str(output / name) for name in ASSETS]))


if __name__ == "__main__":
    main()
