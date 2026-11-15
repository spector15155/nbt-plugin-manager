# Firmware review

Offline review of `nbt-firmware-review-20261114-170145.zip`, exported by Android 0.14.7.

Firmware fingerprint: `fbf96a078cfb92ba1dccdd0e1ac98565651a40890ee45450e3fea74df82408f2`.

[Machine-readable findings](firmware-reviews/fbf96a078cfb92ba1dccdd0e1ac98565651a40890ee45450e3fea74df82408f2.json) are evidence only. No firmware profile was approved.

## Confirmed offline

- All three archive file sizes and SHA-256 hashes match the preceding HU report and the archive metadata.
- The eleven source-contract symbols are exported, including the PluginApp constructor and BasicString constructor/copy/destructor.
- PluginApp's primary table has the expected 34-slot boundary. Destructor slots 0/1 and callback slots 21/22/23 match the declarations used by the plugin.
- Runnable's 20-byte table has its two header words, destructor slots and pure-virtual run slot at the expected positions.
- The reviewed plugin hash matches the installed `libNpmManager.so`: `c8ebba69ff46a81caee86a8771966ae489527757012ae2afcc89f457ed50fea3`.

The installed build has no imported PluginApp constructor: its empty compiled approval list allows optimization of the creation path. A missing-symbol count for that binary does not cover the future enabled path. The review tool checks the source contract separately.

## Stock loader checks

[Stock plugin loader review](STOCK_PLUGIN_LOADER.md) records existing manifest, load, entry-point, factory and start-result checks. They do not establish crash isolation or automatic recovery.

## Remaining blockers

1. **Native settings paths (implemented; target validation pending):** `src/settings.hpp` now resolves the exact owned `/var -> /fs/sda1` alias to a physical settings directory. Profile, HMI markers, helper status/logs and boot guard use it. Generic `path()` still rejects every symlink. Alias/volume/private-directory identity changes stop the operation. Host tests pass; the installed HU binaries still predate this fix. Track target qualification as PM025.
2. **Runtime binding:** the plugin requests `libcrypto.so.1`, while the supplied HMI mapping shows `libcrypto.so.2`. This does not prove `.so.1` is absent; the successful diagnostic executable requests it too. Availability, symbol interposition and dependencies inside HMI remain unqualified. Do not copy or replace system libraries as a workaround.
3. **ABI execution:** symbol names and selected vtable entries do not prove object storage size, calling conventions, exception/runtime compatibility or menu behavior. Reaudit the actual rebuilt binary once the creation path is retained.
4. **Independent recovery:** the guard is not wired before every HMI scan or restart. Its quarantine/remount behavior and access during HMI failure remain unqualified.

The firmware allowlist stays empty. Native alias support needs target validation; independent pre-HMI recovery still needs implementation and qualification before a startup trial. These binaries are sufficient for further offline analysis; repeating the same HU report is unnecessary.

## Reproduce

Run from this repository with QNX ARM objdump available:

```sh
python tools/review_firmware.py firmware-review.zip --plugin build/lab/NpmManager/libNpmManager.so --out build/firmware-review.json
python tests/test_review_firmware.py
```

Use `--objdump PATH` if the SDK is not at `C:/QNX650` and `QNX_HOST` is unset. The tool reads fixed archive members, validates hashes/ELF headers, and runs objdump locally. It does not execute firmware, contact a HU, modify approvals or install anything. The proprietary input binaries remain outside tracked source files.
