# Independent recovery gate (lab only)

`nbtpm-boot-guard` runs outside HMI. It borrows the one-shot startup and USB-stop ideas from the locally inspected `nbt-aa-tile`, alongside the staged-write and backup principles used by `nbt-aad-usb-tools`. It is independently implemented.

It is not installed at boot. The target firmware allowlist remains empty, so target mutations are blocked. The diagnostic ZIP excludes this executable. No car tests have been performed.

## Behavior

- `status`: read state and USB stop markers. Does not change files or mounts.
- `arm`: record exact firmware, manager manifest and library hashes for one lab trial. Does not start HMI or change its boot scripts.
- `gate`: consume the trial persistently and issue a matching private HMI arm before returning `TRIAL_ALLOWED`. A second invocation, an existing disable flag, changed candidate hashes, or a USB stop marker requests quarantine instead.
- `disable`: persist `hmi-disabled`, then move only `NpmManager.manifest` into the existing manager quarantine directory on the same filesystem. No binary, factory plugin or boot script is changed. No restart is requested.

USB stop marker: `<USB>/NBT_SAFE_MODE`. The guard reads the marker's presence only; it never executes USB content. The USB volume must already be mounted when the gate runs.

This is deliberately a one-shot trial even after apparent success. There is no timer-based acceptance, automatic re-arm, or deletion of crash/disable markers. Existing HMI firmware and arm checks still apply independently. There is no automatic backup restoration or general third-party-package recovery yet.

Exit codes: `0` is command success (for `gate`, one trial permitted); `20` means manager disabled; `30` means error or permission refused. An eventual startup integration must distinguish these states. It must never continue into a candidate load after code 30. A disabled result may allow stock HMI only after manifest absence is verified.

Guard state is under `/var/opt/nbtpm`. Quarantine is `/fs/sda0/opt/nbtpm/quarantine/NpmManager.manifest`. Existing quarantine files are never overwritten. The existing manager advisory lock is shared; source paths, state ownership and permissions are checked. RW/RO handling uses the manager's persistent `volume-uncertain` convention. An error preserves disable state and recovery evidence.

Quarantine uses same-filesystem hard-link publication without replacement, verifies the published file, then removes the loader name. An interruption may leave both names: automatic retry then refuses the occupied quarantine, and startup must stop for inspection. Hard-link support and directory-entry durability require target qualification. Native remount success now also requires statvfs mode verification, with a final ST_RDONLY check before clearing uncertainty. The real QNX driver and durability behavior remain unqualified. File checks still have races against actors that ignore the manager lock.

## Integration still required

Do not copy the tile's delayed launcher hook as an HMI recovery mechanism. Its separate process starts after Android Auto. Our PluginApp library may already have been loaded or crashed before that time.

Before wiring a hook on a bench HU, prove:

1. The guard runs before every relevant HMI plugin scan, including HMI-only restarts. Startup and quarantine must be serialized against the loader.
2. Its filesystems and dependencies are available even if HMI fails. The launcher must not depend on the manager library.
3. Gate errors prevent candidate loading without preventing stock HMI from recovering. The startup hook itself has a tested independent removal path.
4. The guard still runs after an interrupted trial and loss of power. File and directory durability, actual RO state and USB mount timing are verified on the target.
5. Quarantining the manifest prevents this firmware's loader from loading the library. A marker inside a loaded plugin is not enough.

The guard cannot repair a nonbooting OS, damaged storage, resource starvation that prevents its own execution, or a modified boot path that skips it. It cannot unload an already mapped library. It does not establish that SSH survives HMI failure.

## Reference review

- `nbt-aa-tile/scripts/aa-tile-launcher.sh`: delayed detached process, startup counter, persistent disable/crash markers and USB stop flag. Elapsed time alone does not prove UI health.
- `nbt-aa-tile/scripts/install-boot.sh`: syntax-checks a new boot script and saves the original, but copies over the live script. A backup does not guarantee automatic recovery after interrupted copying.
- `nbt-aad-usb-tools/nbt-aad.sh`: validates and verifies staged files, stops its daemon, renames directories and attempts rollback via shell traps. Traps cannot execute after abrupt power loss or SIGKILL. This is transaction error handling, not independent pre-HMI boot recovery.

## Validation

`python3 tests/test_boot_guard.py` compiles a host executable and uses temporary filesystem trees. Host builds require an explicit `--root TEST_DIRECTORY`; the target has no root override. The tests never mount, reboot, run vehicle software or open a network connection.

These checks establish state transitions and file handling in fixtures, not hardware safety or boot ordering.

## Native settings paths

The native guard, engine and HMI shim share `SettingsRoot` from `src/settings.hpp`. It supports a real `/var` or the exact owned `/var -> /fs/sda1` system alias, then uses the physical `.../opt/nbtpm` path. It refuses other targets, nested links, untrusted ownership/permissions and changed alias/volume/private-directory identities. The general package path guard is unchanged. Host tests exercise the one-shot trial and manifest quarantine through the alias. Target behavior, path-check/open races and before-HMI boot ordering remain unqualified. These changes do not install a boot hook or approve any firmware.

## Guard binary and volume checks

The QNX lab guard is statically linked. Make and build.ps1 run `tools/check_guard_binary.py`, which requires an ARM ELF32 executable and rejects PT_DYNAMIC/PT_INTERP. This removes declared shared-library dependencies from the recovery executable. It does not prove kernel compatibility, filesystem availability, resource-file independence or startup ordering. No boot hook is installed. The HMI library still has separate unresolved runtime-binding qualification; the SDK crypto archive cannot be linked into that shared object because it is not PIC.

The native engine and guard query statvfs after both RW and RO remount commands and recheck ST_RDONLY immediately before removing volume-uncertain. A query error or wrong flag fails the operation. A failure during final confirmation retains the marker and preserves an earlier operation error. Host tests inject mount flags; separate tests exercise actual statvfs on a writable temporary filesystem. They do not perform real mounts. Android bootstrap file installation still has its own remount acknowledgement and is not covered by these native checks.

## One-shot HMI handoff

After candidate verification, `gate` writes and syncs `boot-attempt` as `NBTPM-BOOT-ATTEMPT-1 <fingerprint> <issued>`, then creates private `hmi-arm` as `NBTPM-HMI-1 <fingerprint> <issued>`. It never overwrites an existing arm. It returns permission only after both writes succeed; a failed arm write retains the boot attempt and returns an error. A valid timestamp must fit the signed 32-bit target epoch range.

The HMI creation gate requires both files to be private, single-link regular files with matching fingerprint/time, an arm no older than 60 seconds and the separately compiled firmware approval. It persists `hmi-attempt` before BMW construction and consumes the arm once. A standalone/freshened arm without its matching checkpoint is denied. This connects the two guards but does not prove that an external caller runs before every HMI scan. No HMI process, startup script or boot hook is launched or installed. Host tests pass the actual generated handoff into the actual HMI gate with an explicit test-only reviewed flag; production approval remains closed.

## Separate diagnostic probe

`build/lab/nbtpm-recovery-probe probe` is a static read-only executable, separate from the mutating guard. It checks the actual volume flags and fixed private marker metadata using the same settings-root validation. It has no OpenSSL dependency and no arm, gate, disable or remount command. It does not install a hook or qualify recovery.

Android can run its APK-pinned copy in temporary HU RAM and export the result. Unknown remote execution completion leaves RAM files intact; it never triggers a destructive cleanup or automatic retry. This probe is not part of the installed nine-file manager kit. See the Android project's `docs/RECOVERY_DIAGNOSTICS.md` for the transfer and cleanup contract.

[Stock loader checks](STOCK_PLUGIN_LOADER.md) cover ordinary loader failures on the reviewed firmware. They do not replace the outstanding independent recovery qualification above.
