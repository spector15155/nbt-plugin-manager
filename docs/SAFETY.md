# Safety

Native HMI execution and independent recovery have not been validated on a real HU. Android delivery and read-only collection have one-device evidence; see [FIRMWARE_REVIEW.md](FIRMWARE_REVIEW.md). Use diagnostics only on a working unit without a proven recovery path. Legacy bootstrap archives are unsupported.

## Current safeguards

- Default builds and ZIPs contain diagnostics only. Lab binaries require `-LabBuild`.
- HMI creation requires a compiled approved firmware profile, a matching private arm no older than 60 seconds, its private boot-attempt checkpoint and required framework symbols. The approved profile list is empty.
- A startup-attempt latch is written before BMW construction. It prevents retries after failure or normal shutdown. `hmi-disabled` blocks future attempts.
- Transactions back up files, stage changes, recheck the plan, and record a pending journal before replacing live files. Unchanged live files are skipped.
- Recovery can replace empty, truncated, or missing live files using valid backups. All destinations are checked before restoration; empty backups remain invalid.
- Snapshots preserve mode, UID, and GID. Recovery validates all backups before restoring. Special mode bits and hard links are rejected.
- RO remount is attempted after success or failure, including a failed RW remount. Errors retain both the original and RO failure. `volume-uncertain` blocks further changes until independently resolved.
- A reboot marker blocks another mutation in the same HMI session. The engine cannot modify itself or factory plugins.
- Failed HMI initialization stops actions. Callback C++ exceptions disable actions without re-entering the framework from the exception handler.

## Known gaps

- Native HMI code can crash the host process. Startup guards cannot catch loader faults, SIGSEGV, memory corruption, or an incorrect ABI.
- Native package validation does not yet repeat the packager's XML and ZIP checks. SHA-256 proves integrity, not publisher identity or compatibility.
- Multi-file replacement is not atomic. Manifest ordering and plugin lifecycle checks need further work.
- Native remounts now check statvfs flags, including a final read-only recheck before clearing uncertainty. Actual target driver behavior and power-loss durability remain unqualified; Android bootstrap acknowledgements alone are not this check.
- Path checks and file operations are separate; race-resistant file handling remains unfinished.
- ACLs, extended attributes, and timestamps are not preserved. Backups have no quota or automatic cleanup.
- Host failure tests do not establish real filesystem durability or USB/power-loss behavior. Independent boot recovery is not implemented.

Full restrictions and exit criteria are in [LIMITATIONS.json](LIMITATIONS.json).

## External rescue

`tools/rescue_manager.py` uses an existing SSH connection from the computer. The server key must already be trusted.

```sh
python tools/rescue_manager.py --host <HU-IP> --check --print-command
```

`--print-command` only previews the command. Without it, `--check` checks SSH access and the manager manifest. `--disable-manager` writes the kill flag and quarantines only `NpmManager.manifest`; it does not reboot or stop Android Auto.

Rescue has not been validated on a HU or during HMI failure. A shell trap attempts RO restoration but cannot survive every power or process interruption.

## Before enabling a firmware profile

On a separate bench HU:

1. Verify binary fingerprints, object sizes, vtable layout, symbols, menu resources, and input ownership.
2. Prove independent access and manifest quarantine while HMI is crashed or restarting.
3. Test constructor/init failure, helper failure, permissions, arm expiry, and retry blocking.
4. Verify actual RW/RO transitions, file ownership, required metadata, and runtime dependencies.
5. Test interrupted writes, real power loss, recovery, and recovery interrupted a second time.
6. Record the hardware, firmware, procedure, results, and remaining failures before changing the allowlist.

## Independent lab recovery gate

`nbtpm-boot-guard` adds a separate one-shot trial latch and manager-manifest quarantine, inspired by the tile launcher and USB installer. It is not wired into boot; target writes remain blocked by the empty firmware allowlist. It cannot protect the loader unless a verified caller runs it before every relevant HMI scan. See [RECOVERY.md](RECOVERY.md). Existing guards and hardware restrictions remain in force.
