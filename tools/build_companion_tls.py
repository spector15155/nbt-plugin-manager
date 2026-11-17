#!/usr/bin/env python3
"""Fetch a verified Mbed TLS LTS release and cross-build a QNX ARM library."""
from __future__ import annotations

import argparse
import hashlib
import os
import pathlib
import shutil
import shlex
import subprocess
import sys
import tarfile
import urllib.request

VERSION = "3.6.7"
SHA256 = "a7e8bcbec0e6f761b4af24f25677626b35f762f68eef79c08677a363212d11f6"
URL = f"https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-{VERSION}/mbedtls-{VERSION}.tar.bz2"
ROOT = pathlib.Path(__file__).resolve().parents[1]
BUILD = ROOT / "build" / "companion-tls"


def verified_download(destination: pathlib.Path) -> pathlib.Path:
    destination.parent.mkdir(parents=True, exist_ok=True)
    if destination.exists() and hashlib.sha256(destination.read_bytes()).hexdigest() == SHA256:
        return destination
    partial = destination.with_suffix(destination.suffix + ".part")
    try:
        with urllib.request.urlopen(URL, timeout=60) as response, partial.open("wb") as out:
            shutil.copyfileobj(response, out)
        actual = hashlib.sha256(partial.read_bytes()).hexdigest()
        if actual != SHA256:
            raise RuntimeError(f"Mbed TLS archive SHA-256 mismatch: {actual}")
        partial.replace(destination)
        return destination
    finally:
        if partial.exists():
            partial.unlink()


def safe_extract(archive: pathlib.Path, destination: pathlib.Path) -> pathlib.Path:
    destination.mkdir(parents=True, exist_ok=True)
    expected = destination / f"mbedtls-{VERSION}"
    if (expected / "library").is_dir():
        return expected
    with tarfile.open(archive, "r:bz2") as tf:
        root = destination.resolve()
        for member in tf.getmembers():
            target = (destination / member.name).resolve()
            if root not in target.parents and target != root:
                raise RuntimeError(f"unsafe path in source archive: {member.name}")
            if member.issym() or member.islnk():
                raise RuntimeError(f"unexpected link in source archive: {member.name}")
        tf.extractall(destination)
    if not (expected / "library").is_dir():
        raise RuntimeError("official source archive did not contain expected library tree")
    return expected


def run(args: list[str], cwd: pathlib.Path) -> None:
    try:
        subprocess.run(args, cwd=str(cwd), check=True)
    except subprocess.CalledProcessError:
        print("failed:", subprocess.list2cmdline(args), file=sys.stderr)
        raise


def build_host_server(source: pathlib.Path) -> pathlib.Path:
    """Build a loopback-only native TLS fixture using local gcc or WSL gcc."""
    companion = ROOT / "companion"
    fixture = ROOT / "tests" / "native_tls_server.cpp"
    host_out = BUILD / "host"
    host_out.mkdir(parents=True, exist_ok=True)
    library = host_out / "libnbt_companion_tls.a"
    executable = host_out / "native_tls_server"
    stamp = host_out / ".host-build.sha256"
    source_digest = hashlib.sha256(
        (SHA256 + hashlib.sha256((companion / "tls_stream.cpp").read_bytes()).hexdigest() +
         hashlib.sha256(fixture.read_bytes()).hexdigest()).encode("ascii")).hexdigest()
    if executable.is_file() and stamp.is_file() and stamp.read_text(encoding="ascii").strip() == source_digest:
        return executable
    if os.name == "nt":
        wsl = shutil.which("wsl.exe")
        if not wsl:
            raise SystemExit("WSL is required for the native TLS host test on Windows")

        def wsl_path(path: pathlib.Path) -> str:
            return subprocess.check_output([wsl, "--exec", "wslpath", "-a", str(path)],
                                           text=True, encoding="utf-8").strip()

        src_linux = wsl_path(source)
        companion_linux = wsl_path(companion)
        fixture_linux = wsl_path(fixture)
        out_linux = wsl_path(host_out)
        script = host_out / "build_native_tls_server.sh"
        script.write_text("""#!/usr/bin/env bash
set -euo pipefail
src=""" + shlex.quote(src_linux) + """
companion=""" + shlex.quote(companion_linux) + """
fixture=""" + shlex.quote(fixture_linux) + """
out=""" + shlex.quote(out_linux) + """
mkdir -p "$out/obj"
while IFS= read -r -d '' file; do
  name=${file#"$src/library/"}
  name=$(printf '%s' "$name" | tr '/' '_')
  gcc -O2 -std=c99 -I"$src/include" -I"$src/library" -c "$file" -o "$out/obj/$name.o"
done < <(find "$src/library" -type f -name '*.c' -print0)
g++ -O2 -std=c++98 -I"$src/include" -I"$src/library" -I"$companion" \
  -c "$companion/tls_stream.cpp" -o "$out/obj/tls_stream.cpp.o"
ar rcs "$out/libnbt_companion_tls.a" "$out"/obj/*.o
g++ -O2 -std=c++98 -I"$src/include" -I"$src/library" -I"$companion" \
  "$fixture" "$out/libnbt_companion_tls.a" -o "$out/native_tls_server"
""", encoding="utf-8", newline="\n")
        run([wsl, "--exec", "bash", wsl_path(script)], ROOT)
    else:
        cc = shutil.which("gcc")
        cxx = shutil.which("g++")
        ar = shutil.which("ar")
        if not cc or not cxx or not ar:
            raise SystemExit("gcc, g++, and ar are required to build the native TLS host test")
        objects = []
        objdir = host_out / "obj"
        objdir.mkdir(exist_ok=True)
        for src_file in sorted((source / "library").rglob("*.c")):
            obj = objdir / (src_file.relative_to(source / "library").as_posix().replace("/", "_") + ".o")
            run([cc, "-O2", "-std=c99", "-I" + str(source / "include"), "-I" + str(source / "library"),
                 "-c", str(src_file), "-o", str(obj)], ROOT)
            objects.append(str(obj))
        tls_obj = objdir / "tls_stream.cpp.o"
        run([cxx, "-O2", "-std=c++98", "-I" + str(source / "include"), "-I" + str(source / "library"),
             "-I" + str(companion), "-c", str(companion / "tls_stream.cpp"), "-o", str(tls_obj)], ROOT)
        objects.append(str(tls_obj))
        run([ar, "rcs", str(library)] + objects, ROOT)
        run([cxx, "-O2", "-std=c++98", "-I" + str(source / "include"), "-I" + str(source / "library"),
             "-I" + str(companion), str(fixture), str(library), "-o", str(executable)], ROOT)
    stamp.write_text(source_digest + "\n", encoding="ascii")
    return executable


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qnx-root", type=pathlib.Path,
                        default=pathlib.Path(os.environ.get("QNX650", r"C:\QNX650")))
    parser.add_argument("--variant", default="gcc_ntoarmv7le",
                        help="QNX qcc variant (default: gcc_ntoarmv7le)")
    parser.add_argument("--clean", action="store_true", help="remove only this ignored build directory")
    parser.add_argument("--host", action="store_true", help="build loopback host server fixture instead of QNX ARM archive")
    args = parser.parse_args()
    qnx = args.qnx_root.resolve()
    if args.clean and BUILD.exists():
        if ROOT not in BUILD.resolve().parents:
            raise RuntimeError("refusing to clean build path outside workspace")
        shutil.rmtree(BUILD)
    host_bin = qnx / "host" / "win32" / "x86" / "usr" / "bin"
    qcc, archiver, ranlib = (host_bin / n for n in ("qcc.exe", "arm-unknown-nto-qnx6.5.0eabi-ar.exe",
                                                     "arm-unknown-nto-qnx6.5.0eabi-ranlib.exe"))
    if not all(p.is_file() for p in (qcc, archiver, ranlib)):
        raise SystemExit(f"QNX650 qcc/ar/ranlib not found under {host_bin}")
    source_archive = verified_download(BUILD / "downloads" / f"mbedtls-{VERSION}.tar.bz2")
    source = safe_extract(source_archive, BUILD / "deps")
    if args.host:
        print(f"Built host TLS fixture {build_host_server(source)}")
        return 0
    out = BUILD / "target" / "armv7"
    objects = out / "obj"
    objects.mkdir(parents=True, exist_ok=True)
    include_dirs = [source / "include", source / "library"]
    common = [str(qcc), f"-V{args.variant}", "-O2", "-fno-strict-aliasing",
              "-Wc,-std=gnu99"]
    for include in include_dirs:
        common.append("-I" + str(include))

    sources = sorted((source / "library").rglob("*.c"))
    if not sources:
        raise RuntimeError("no Mbed TLS C sources found")
    compiled = []
    for index, src in enumerate(sources, 1):
        if index == 1 or index % 20 == 0 or index == len(sources):
            print(f"Compiling Mbed TLS source {index}/{len(sources)}", flush=True)
        obj = objects / (src.relative_to(source / "library").as_posix().replace("/", "_") + ".o")
        run(common + ["-c", str(src), "-o", str(obj)], ROOT)
        compiled.append(str(obj))
    tls_src = ROOT / "companion" / "tls_stream.cpp"
    tls_obj = objects / "tls_stream.o"
    cpp_common = [str(qcc), f"-V{args.variant}", "-O2", "-fno-strict-aliasing"]
    for include in include_dirs:
        cpp_common.append("-I" + str(include))
    run(cpp_common + ["-I" + str(ROOT / "companion"),
                  "-c", str(tls_src), "-o", str(tls_obj)], ROOT)
    compiled.append(str(tls_obj))
    library = out / "libnbt_companion_tls.a"
    if library.exists():
        library.unlink()
    run([str(archiver), "rcs", str(library)] + compiled, ROOT)
    run([str(ranlib), str(library)], ROOT)
    print(f"Built {library}")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except subprocess.CalledProcessError as exc:
        print(f"build command failed with status {exc.returncode}", file=sys.stderr)
        raise SystemExit(exc.returncode)
