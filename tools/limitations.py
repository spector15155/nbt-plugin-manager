#!/usr/bin/env python3
"""Render the tracked restrictions; LIMITATIONS.json is the source of truth."""
import json
from pathlib import Path
root = Path(__file__).resolve().parents[1]
items = json.loads((root / "docs/LIMITATIONS.json").read_text(encoding="utf-8"))
lines = ["# Limitations", "", "PM codes are stable error and task identifiers.", "",
         "`enforced`: the stated guard exists. `partial`: incomplete. Other statuses describe unsupported features or design limits.", "",
         "See [LIMITATIONS.json](LIMITATIONS.json) for enforcement details, exit criteria, and validation references.", "",
         "Generated with `python tools/limitations.py`. Edit the JSON source, then regenerate.", "",
         "| Code | Restriction | Status |", "| --- | --- | --- |"]
for item in items:
    lines.append(f"| {item['id']} | {item['title']} | {item['status']} |")
(root / "docs/LIMITATIONS.md").write_bytes(("\n".join(lines) + "\n").encode("utf-8"))
