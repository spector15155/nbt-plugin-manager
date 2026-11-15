#!/usr/bin/env python3
"""Review a phone startup export offline. Never executes inputs or approves startup."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import xml.etree.ElementTree as ET
import zipfile


MAX_BINARY = 16 * 1024 * 1024
MAX_TEXT = 512 * 1024
MAX_TOTAL = 66 * 1024 * 1024
FACTS = {"entry_processes", "processes", "hmi_memory", "startup_inventory"}
FILES = {
    "/fs/sda0/opt/hmi/ID5/lib/libhmiplugin.so": "binary",
    "/fs/sda0/opt/hmi/ID5/lib/libhmiremoting.so": "binary",
    "/fs/sda0/opt/sys/bin/watchdog5-omap": "binary",
    "/proc/boot/watchdog5-omap": "binary",
    "/bin/watchdog5-omap": "binary",
    "/fs/sda0/opt/sys/bin/NBTPathology": "binary",
    "/proc/boot/NBTPathology": "binary",
    "/fs/sda0/opt/hmi/ID5/lib/libhmicom.so": "binary",
    "/fs/sda0/opt/hmi/ID5/lib/libhmibase.so": "binary",
    "/fs/sda0/opt/sys/lib/libsys_dsi_colibry.cpp-ne.so.8": "binary",
    "/fs/sda0/opt/sys/lib/libimp_sys_most_base_nbt.so.11": "binary",
    "/fs/sda0/opt/sys/lib/libimp_sys_most_base_nbt.cpp-ne.so.17": "binary",
    **{path: "text" for path in (
        "/fs/sda0/opt/sys/etc/starter.cfg", "/fs/sda0/etc/starter.cfg",
        "/fs/sda0/opt/sys/etc/WatchdogHandler.cfg", "/fs/sda0/etc/WatchdogHandler.cfg",
        "/fs/sda0/opt/sys/etc/NBTPathology.cfg", "/fs/sda0/opt/sys/etc/ProcessStarter.cfg",
        "/fs/sda0/opt/hmi/ID5/bin/start_hmi.sh", "/fs/sda0/opt/hmi/bin/start_hmi.sh",
        "/fs/sda0/opt/conn/bin/start_webserver.sh",
    )},
}
STATUSES = {
    "captured", "absent", "unsafe_symlink", "unexpected_type", "unavailable",
    "metadata_unavailable", "metadata_refused", "unexpected_elf",
    "unexpected_text_encoding", "unexpected_text_nul",
}
PLUGIN_PATH = "/fs/sda0/opt/hmi/ID5/lib/libhmiplugin.so"
PLUGIN_HASH = "970b90a02fc818ed1f061f3fd49d9d28e90cc1b5c7599627e9cdb52f20a89137"
DSI_PATH = "/fs/sda0/opt/sys/lib/libsys_dsi_colibry.cpp-ne.so.8"
DSI_HASH = "adec5e17c4f4f4826de2eeee2aa2f3c5bf27de7e8edc3e107b79fa2ca6a88c10"
BASE_PATH = "/fs/sda0/opt/hmi/ID5/lib/libhmibase.so"
BASE_HASH = "14d7681c9aa012d91c6ae5192c1dbbdb0b2c1f293f38382383d9ebe485503bfa"
MOST_PATH = "/fs/sda0/opt/sys/lib/libimp_sys_most_base_nbt.cpp-ne.so.17"
MOST_HASH = "63f534151854b50e9a8fd4cdd19f4d8837828d6c9a15ee9097dc97d609f3bc8f"


def need(condition, message):
    if not condition:
        raise ValueError(message)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def arm_elf(data):
    need(len(data) >= 52 and data[:6] == b"\x7fELF\x01\x01" and data[18:20] == b"\x28\0",
         "Expected ARM ELF32 LE binary")


def read_archive(path):
    """Keep entries in memory; archive paths are never filesystem destinations."""
    with zipfile.ZipFile(path) as archive:
        entries = archive.infolist()
        names = [item.filename for item in entries]
        need(len(entries) <= 64 and len(set(names)) == len(names), "Duplicate or excessive ZIP entries")
        need(all(not item.is_dir() and not item.flag_bits & 1 and
                 0 <= item.file_size <= MAX_BINARY for item in entries), "Unsupported ZIP entry")
        need(sum(item.file_size for item in entries) <= MAX_TOTAL, "Archive size limit exceeded")
        need("review.json" in names and names[-1] == "review.json", "Missing final completion manifest")
        need(archive.getinfo("review.json").file_size <= 128 * 1024, "Oversized review manifest")
        report = json.loads(archive.read("review.json"))
        need(isinstance(report, dict), "Invalid review manifest")
        need(report.get("schema") == "NBTPM-STARTUP-REVIEW-1" and
             report.get("archive_complete") is True and report.get("read_only_collection") is True and
             report.get("hu_writes_requested") is False and report.get("recovery_verified") is False,
             "Unsupported or incomplete startup review")
        records = report.get("records")
        need(isinstance(records, list) and 4 <= len(records) <= 40, "Invalid record inventory")
        used = {"review.json"}
        seen = set()
        data = {}
        for record in records:
            need(isinstance(record, dict), "Invalid startup record")
            kind = record.get("kind")
            key = record.get("name") if kind == "fact" else record.get("path")
            need(isinstance(kind, str) and isinstance(key, str), "Invalid startup candidate")
            need((kind == "fact" and key in FACTS) or (kind == "file" and key in FILES),
                 "Unknown startup candidate")
            need((kind, key) not in seen, "Duplicate startup record")
            seen.add((kind, key))
            status = record.get("status")
            need(isinstance(status, str) and status in STATUSES, "Unknown startup status")
            if "entry" not in record:
                need(kind == "file" and status != "captured", "Missing captured entry")
                continue
            entry = record["entry"]
            need(isinstance(entry, str), "Invalid archive path")
            expected = "facts/" + key + ".txt" if kind == "fact" else None
            if kind == "file":
                suffix = key.rsplit("/", 1)[1] + (".txt" if FILES[key] == "text" else "")
                need(re.fullmatch(r"files/[0-9]{2}-" + re.escape(suffix), entry) is not None,
                     "Unexpected archive path")
                need(status == "captured", "Uncaptured file has an entry")
            else:
                need(entry == expected and status in {"captured", "unavailable"}, "Unexpected fact entry")
            need(entry in names and entry not in used, "Missing or reused archive entry")
            used.add(entry)
            binary = kind == "file" and FILES[key] == "binary"
            need(archive.getinfo(entry).file_size <= (MAX_BINARY if binary else MAX_TEXT), "Entry size limit exceeded")
            raw = archive.read(entry)
            need(record.get("export_sha256") == digest(raw), "Export hash mismatch: " + entry)
            if kind == "file":
                need(type(record.get("export_size")) is int and record["export_size"] == len(raw), "Export size mismatch")
                source_size = record.get("source_size")
                need(type(source_size) is int and 0 <= source_size <= (MAX_BINARY if binary else MAX_TEXT // 2),
                     "Invalid source size")
                need(isinstance(record.get("source_sha256"), str) and
                     re.fullmatch(r"[0-9a-f]{64}", record["source_sha256"]), "Invalid source hash")
                if binary:
                    need(record.get("text_redaction_applied") is False and source_size == len(raw) and
                         record["source_sha256"] == digest(raw), "Binary source mismatch")
            if binary:
                arm_elf(raw)
            else:
                need(b"\0" not in raw, "NUL in startup text")
                raw.decode("utf-8", "strict")
            # Failed fact output is retained in the archive but cannot support findings.
            if status == "captured":
                data[(kind, key)] = raw
        need(used == set(names), "Unreferenced archive entry")
        need(all(("fact", name) in seen for name in FACTS), "Missing fact record")
        return report, data


def read_va(data, address, size):
    """Read a file-backed ELF load segment, never map or execute it."""
    arm_elf(data)
    start = struct.unpack_from("<I", data, 28)[0]
    width, count = struct.unpack_from("<HH", data, 42)
    need(width == 32 and count <= 128 and start + width * count <= len(data), "Invalid ELF program headers")
    for i in range(count):
        kind, offset, va, _, file_size, _, _, _ = struct.unpack_from("<8I", data, start + i * width)
        if kind == 1 and va <= address and address + size <= va + file_size:
            offset += address - va
            need(offset + size <= len(data), "ELF segment exceeds file")
            return data[offset:offset + size]
    raise ValueError("Address is not file-backed")


def starter_policy(raw):
    text = raw.decode("utf-8", "strict")
    need("<!DOCTYPE" not in text.upper() and "<!ENTITY" not in text.upper(), "XML declarations refused")
    root = ET.fromstring(text)
    need(root.tag == "DynamicConfig", "Unexpected startup configuration")
    processes = root.findall(".//Process")
    need(len(processes) <= 512, "Excessive process inventory")
    result = []
    for process in processes:
        name = process.findtext("Name", "")
        if name not in {"/opt/hmi/bin/zipped/HmiMain3D", "/bin/watchdog5-omap", "/opt/sys/bin/most"}:
            continue
        item = {"path": name}
        for key in ("Number", "OnTerminate", "MaxProcessRestarts", "FinalAction", "Shutdown"):
            value = process.findtext(key)
            if value is not None:
                need(len(value) <= 80, "Oversized policy value")
                item[key] = value
        # Do not echo arbitrary process arguments or shell text from the export.
        if name.endswith("HmiMain3D"):
            args = process.findtext("Args", "").split()
            item["configured_dsi_most_connector"] = "-c=DSI,MOSTSubSystem" in args
        result.append(item)
    return result


def review(path):
    source, data = read_archive(path)
    result = {
        "schema": "NBTPM-STARTUP-OFFLINE-REVIEW-1",
        "input_integrity_checked": True,
        "publisher_authenticity_verified": False,
        "inputs_executed": False,
        "startup_approved": False,
        "recovery_verified": False,
        "app_version": source.get("app_version"),
        "files": [{"path": key, "sha256": digest(raw)} for (kind, key), raw in data.items() if kind == "file"],
        "unavailable": [{"path": item.get("path", item.get("name")), "status": item["status"]}
                        for item in source["records"] if item["status"] != "captured"],
    }
    policies = []
    for config in ("/fs/sda0/opt/sys/etc/starter.cfg", "/fs/sda0/etc/starter.cfg"):
        raw = data.get(("file", config))
        if raw is not None:
            policies.append({"source": config, "processes": starter_policy(raw)})
    result["startup_policies"] = policies
    mapping = data.get(("fact", "hmi_memory"))
    result["mapping_snapshot"] = {
        "available": mapping is not None,
        "manager_name_observed": bool(mapping and re.search(rb"(?<![A-Za-z0-9_])libNpmManager\.so(?![A-Za-z0-9_.])", mapping)),
        "absence_proves_unloaded": False,
        "boot_behavior_verified": False,
    }
    plugin = data.get(("file", PLUGIN_PATH))
    result["legacy_library_check"] = {"reviewed_binary_match": bool(plugin and digest(plugin) == PLUGIN_HASH)}
    if result["legacy_library_check"]["reviewed_binary_match"]:
        expected = bytes.fromhex("00482de90100a0e304b08de20088bde8")
        need(read_va(plugin, 0x1e6e0, 16) == expected, "Pinned LibraryCheck code mismatch")
        result["legacy_library_check"].update({"address": "0x0001e6e0", "returns_true_unconditionally": True,
                                               "proves_native_plugin_safety": False})
    dsi = data.get(("file", DSI_PATH))
    most = data.get(("file", MOST_PATH))
    base = data.get(("file", BASE_PATH))
    result["hmi_uint16_encoding"] = {"reviewed_binary_match": bool(base and digest(base) == BASE_HASH)}
    if result["hmi_uint16_encoding"]["reviewed_binary_match"]:
        # The pinned readUInt16 combines byte[0]<<8 with byte[1]. writeUInt16 stores high then low.
        need(read_va(base,0x3a7b4,20) == bytes.fromhex("10205be50100a0e30f305be5023483e1b030c4e1"),
             "Pinned UInt16 reader mismatch")
        need(read_va(base,0x3a8c4,12) == bytes.fromhex("07104be54114a0e108104be5"),
             "Pinned UInt16 writer mismatch")
        result["hmi_uint16_encoding"]["payload_byte_order"] = "big_endian"
    result["dsi_transport"] = {
        "reviewed_binary_match": bool(dsi and digest(dsi) == DSI_HASH),
        "reviewed_most_binary_match": bool(most and digest(most) == MOST_HASH),
        "live_service_address_verified": False,
        "runtime_client_qualified": False,
        "manual_load_enabled": False,
    }
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("--output", type=Path, help="Write the JSON report as UTF-8")
    args = parser.parse_args()
    try:
        output = json.dumps(review(args.archive), indent=2) + "\n"
        if args.output:
            need(args.output.resolve() != args.archive.resolve(), "Output must not overwrite the archive")
            args.output.write_text(output, encoding="utf-8")
        else:
            print(output, end="")
    except (ValueError, KeyError, TypeError, UnicodeError, ET.ParseError, zipfile.BadZipFile, OSError) as error:
        parser.exit(1, "Startup review refused: " + str(error) + "\n")


if __name__ == "__main__":
    main()
