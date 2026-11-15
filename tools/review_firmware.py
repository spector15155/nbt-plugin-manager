#!/usr/bin/env python3
"""Offline firmware/PluginApp contract review. Never executes inputs or approves a firmware profile."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import tempfile
import threading
import zipfile

FILES = {
    "HmiMain3D": "/fs/sda0/opt/hmi/ID5/bin/HmiMain3D",
    "libAppFramework.A.so": "/fs/sda0/opt/hmi/ID5/lib/libAppFramework.A.so",
    "libCoreFramework.A.so": "/fs/sda0/opt/hmi/ID5/lib/libCoreFramework.A.so",
}
# Include the source's constructor path even when the closed gate lets the compiler remove it.
CONSTRUCTOR = "_ZN3bmw9PluginAppC1ERNS_11IDispatcherENS_11BasicStringIcEEjjNS_20RHMIInterfaceVersionERKNS_6BundleES8_"
REQUIRED = (
    CONSTRUCTOR, "_ZN3bmw11BasicStringIcEC1EPKc", "_ZN3bmw11BasicStringIcEC1ERKS1_",
    "_ZN3bmw11BasicStringIcED1Ev", "_ZN3bmw9PluginApp10addHandlerEjRKNS_8DelegateIbRKNS_6ParcelEvvvEE",
    "_ZN3bmw9PluginApp4postEPNS_8RunnableEj", "_ZN3bmw9PluginApp11updateModelEjPKc",
    "_ZN3bmw9PluginApp6onInitEv", "_ZN3bmw9PluginApp10onFinalizeEv",
    "_ZN3bmw9PluginApp11updateModelEjb", "_ZN3bmw9PluginApp11updateModelEjRKNS_7ImageIDE",
    "_ZN3bmw9PluginApp11setPropertyEjjRKNS_6ParcelE", "_ZN3bmw7ImageIDC1Ej",
    "_ZN3bmw6ParcelC1Eb", "_ZN3bmw6ParcelD1Ev", "_ZNK3bmw6Parcel8readBoolERb",
    "_ZN3bmw9PluginApp10addHandlerEjjRKNS_8DelegateIbRKNS_6ParcelEvvvEE",
    "_ZTVN3bmw9PluginAppE", "_ZTVN3bmw8RunnableE",
)
APP_SLOTS = {0: "_ZN3bmw9PluginAppD1Ev", 1: "_ZN3bmw9PluginAppD0Ev",
             21: "_ZN3bmw9PluginApp7onErrorEjRKNS_11BasicStringIcEE",
             22: "_ZN3bmw9PluginApp6onInitEv", 23: "_ZN3bmw9PluginApp10onFinalizeEv"}
RUN_SLOTS = {0: "_ZN3bmw8RunnableD1Ev", 1: "_ZN3bmw8RunnableD0Ev", 2: "__cxa_pure_virtual"}
MAX_FILE, MAX_TOTAL = 128 * 1024 * 1024, 256 * 1024 * 1024


def need(condition, message):
    if not condition:
        raise ValueError(message)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def elf(data):
    need(len(data) >= 52 and data[:6] == b"\x7fELF\x01\x01" and data[18:20] == b"\x28\0", "Expected ARM ELF32 LE input")


def read_archive(path):
    """Read fixed members into data, never use archive member names as filesystem destinations."""
    with zipfile.ZipFile(path) as archive:
        members = archive.infolist()
        expected = ["firmware/" + name for name in FILES]
        need(sorted(info.filename for info in members) == sorted(expected + ["review.json"]), "Unexpected, missing or duplicate ZIP member")
        need(all(0 < info.file_size <= (128 * 1024 if info.filename == "review.json" else MAX_FILE) for info in members), "ZIP member size refused")
        need(sum(info.file_size for info in members) <= MAX_TOTAL + 128 * 1024, "Archive total size refused")
        review = json.loads(archive.read("review.json"))
        need(review.get("schema") == "NBTPM-FIRMWARE-REVIEW-1" and review.get("archive_complete") is True, "Incomplete or unsupported firmware review archive")
        need(review.get("archive_files") == expected, "Unexpected archive file inventory")
        records = review.get("hu_report", {}).get("firmware", [])
        need(len(records) == 3 and [item.get("path") for item in records] == list(FILES.values()), "Unexpected firmware record inventory")
        data = {}
        for (name, _), record in zip(FILES.items(), records):
            raw = archive.read("firmware/" + name)
            elf(raw)
            need(record.get("status") == "ok" and record.get("size") == len(raw) and record.get("sha256") == digest(raw), "Firmware size/hash mismatch: " + name)
            data[name] = raw
        fingerprint = digest(("\n".join(digest(raw) for raw in data.values()) + "\n").encode("ascii"))
        need(review["hu_report"].get("fingerprint") == fingerprint, "Firmware fingerprint mismatch")
        return data, fingerprint


class Objdump:
    def __init__(self, executable):
        self.executable = str(executable)

    def run(self, path, *arguments):
        process = subprocess.Popen([self.executable, *arguments, str(path)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        timer = threading.Timer(45, process.kill)
        timer.start()
        output = bytearray()
        try:
            while True:
                chunk = process.stdout.read(65536)
                if not chunk:
                    break
                need(len(output) + len(chunk) <= 32 * 1024 * 1024, "objdump output limit exceeded")
                output.extend(chunk)
            need(process.wait(timeout=5) == 0, "objdump failed or exceeded its deadline")
            return output.decode("utf-8", "replace")
        finally:
            timer.cancel()
            if process.poll() is None:
                process.kill()
            process.wait(timeout=5)
            process.stdout.close()


def symbols(text):
    result = {}
    for line in text.splitlines():
        fields = line.split()
        if not fields or not re.fullmatch(r"[0-9a-fA-F]{8}", fields[0]):
            continue
        section = next((i for i, field in enumerate(fields) if field.startswith(".") or field in ("*UND*", "*ABS*")), None)
        if section is None or len(fields) < section + 3:
            continue
        result[fields[-1]] = {"address": int(fields[0], 16), "section": fields[section], "size": int(fields[section + 1], 16)}
    return result


def relocations(text):
    result = {}
    for line in text.splitlines():
        match = re.fullmatch(r"\s*([0-9a-fA-F]{8})\s+R_ARM_ABS32\s+(\S+)\s*", line)
        if match:
            result[int(match[1], 16)] = match[2]
    return result


def memory_dump(text):
    result = {}
    for line in text.splitlines():
        fields = line.split()
        if not fields or not re.fullmatch(r"[0-9a-fA-F]{4,8}", fields[0]):
            continue
        address = int(fields[0], 16)
        for field in fields[1:5]:
            if not re.fullmatch(r"[0-9a-fA-F]{8}", field):
                break
            for value in bytes.fromhex(field):
                result[address] = value
                address += 1
    return result


def table_review(table, relocation, memory, slot_targets, primary_slots, secondary=False):
    if table is None or table["section"] == "*UND*":
        return {"matches": False, "issue": "vtable not exported"}
    base = table["address"]
    slots = {str(slot): {"expected": target, "observed": relocation.get(base + 8 + 4 * slot)}
             for slot, target in slot_targets.items()}
    header = bytes(memory.get(base + i, 255) for i in range(4))
    size_ok = table["size"] >= (primary_slots + 2) * 4
    secondary_ok = True
    if secondary:
        start = base + (primary_slots + 2) * 4
        secondary_ok = bytes(memory.get(start + i, 0) for i in range(4)) == struct.pack("<i", -4)
    return {"matches": size_ok and header == b"\0\0\0\0" and secondary_ok and all(item["expected"] == item["observed"] for item in slots.values()),
            "symbol_size": table["size"], "primary_slots_checked": primary_slots, "slots": slots,
            "offset_to_top_zero": header == b"\0\0\0\0", "secondary_header_matches": secondary_ok if secondary else None}


def analyze(paths, plugin, fingerprint, dumper):
    tables = {name: symbols(dumper.run(path, "-T")) for name, path in paths.items()}
    providers = {symbol: [name for name, table in tables.items() if symbol in table and table[symbol]["section"] != "*UND*"] for symbol in REQUIRED}
    app = "libAppFramework.A.so"
    core = "libCoreFramework.A.so"
    app_review = table_review(tables[app].get("_ZTVN3bmw9PluginAppE"), relocations(dumper.run(paths[app], "-R")),
                              memory_dump(dumper.run(paths[app], "-s", "-j", ".data.rel.ro")), APP_SLOTS, 34, secondary=True)
    run_review = table_review(tables[core].get("_ZTVN3bmw8RunnableE"), relocations(dumper.run(paths[core], "-R")),
                              memory_dump(dumper.run(paths[core], "-s", "-j", ".data.rel.ro")), RUN_SLOTS, 3)
    imported = symbols(dumper.run(plugin, "-T"))
    undefined = sorted(name for name, value in imported.items() if value["section"] == "*UND*")
    dependencies = re.findall(r"^\s*NEEDED\s+(\S+)\s*$", dumper.run(plugin, "-p"), re.MULTILINE)
    return {
        "schema": "NBTPM-OFFLINE-ABI-1", "firmware_fingerprint": fingerprint,
        "firmware_sha256": {name: digest(Path(path).read_bytes()) for name, path in paths.items()},
        "plugin_sha256": digest(Path(plugin).read_bytes()),
        "static_contract_checks_match": all(providers.values()) and app_review["matches"] and run_review["matches"],
        "native_compatibility_verified": False, "recovery_verified": False, "profile_approved": False,
        "required_source_symbol_providers": providers, "plugin_app_vtable": app_review, "runnable_vtable": run_review,
        "constructor_import_present_in_plugin": CONSTRUCTOR in undefined,
        "plugin_undefined_symbols": undefined, "plugin_needed_libraries": dependencies,
        "runtime_dependency_resolution_verified": False, "object_storage_size_verified": False,
        "notes": ["Source contract checks include constructor/string calls even if a closed gate removed them from the installed binary.",
                  "Vtable symbol sizes include secondary groups; the primary table copy is 2 header words plus 34 slots.",
                  "Symbol availability and selected table entries do not prove ABI calling conventions, object size, loader binding or runtime behavior.",
                  "No binary input was executed, no HU was contacted, and no approval/arm/boot file was changed."]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("--plugin", type=Path, required=True)
    parser.add_argument("--objdump", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    need(args.out.suffix.lower() == ".json", "Review output must be a JSON report")
    need(args.out.resolve() not in (args.archive.resolve(), args.plugin.resolve()), "Review output cannot replace an input")
    candidate = args.objdump or shutil.which("ntoarm-objdump") or Path(os.environ.get("QNX_HOST", "C:/QNX650/host/win32/x86")) / "usr/bin/ntoarm-objdump.exe"
    need(Path(candidate).is_file(), "QNX ARM objdump not found; use --objdump")
    need(args.plugin.is_file() and args.plugin.stat().st_size <= MAX_FILE, "Plugin file missing or oversized")
    elf(args.plugin.read_bytes())
    data, fingerprint = read_archive(args.archive)
    with tempfile.TemporaryDirectory(prefix="nbtpm-firmware-review-") as temporary:
        paths = {}
        for name, raw in data.items():
            paths[name] = Path(temporary) / name
            paths[name].write_bytes(raw)
        report = analyze(paths, args.plugin, fingerprint, Objdump(candidate))
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_bytes((json.dumps(report, indent=2) + "\n").encode("utf-8"))
    print("Static source-contract checks: " + ("match" if report["static_contract_checks_match"] else "do not match"))
    print("Firmware: " + fingerprint)
    print("Report: " + str(args.out))
    print("Profile remains unapproved; runtime compatibility and recovery are unverified.")


if __name__ == "__main__":
    main()
