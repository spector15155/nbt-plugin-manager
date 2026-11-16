# Store installation and updates

APK 0.14.34 has one **Install / update store** action. Store 0.1.3 contains the new installed-plugin browser. ZIP selection remains optional. The app performs the checks itself; no separate upgrade-inspection or permission buttons are required.

## Supported state

- Reviewed HU firmware fingerprint `fbf96a078cfb92ba1dccdd0e1ac98565651a40890ee45450e3fea74df82408f2`.
- Fresh installation, or the exact nine-file 0.1.3 baseline already installed on this HU, with its matching consumed native trial and deny-local-packages profile. APK 0.14.42 carries this baseline. The previous trial record must match that installed kit, not the older 0.1.2 library hash. APK 0.14.34 still accepts only the previous 0.1.2 files.
- Writable settings, no disable/safe-mode/pending state or active arm. An uncertain state blocks installation except for the narrowly validated preparation failures described below.
- No mapped store library in a stable, fully resolved HMI procfs snapshot. Incomplete coverage fails closed. `autoStart=no` skips the reviewed automatic library-load path; an earlier manual launch remains mapped until restart.
- The selected ZIP must match the new kit digest compiled into the APK-pinned installer. Unknown builds cannot enter this adapter.

## Automatic operation

1. Validate the local kit and SSH node; identify one HMI PID.
2. Transfer bounded files to private RAM claims and verify their complete readback.
3. Check firmware, old/new kit, process identity, module coverage, startup markers and locks.
4. Acquire the shared settings lock and persist a one-time installation intent. Copy and verify the new files on the application volume, then restore read-only mode.
5. Recheck inactivity immediately before one stock NpmManager/RO unload request. For an existing registration, require ResultAck(0). Only a fresh install may accept the correlated missing-entry ErrorAck(4), with the reviewed detail format.
6. Recheck state. Preserve the old plugin directory and helper files under `/fs/sda0/opt/nbtpm-store-OPERATION`; publish the complete new plugin directory and paired helpers, verify hashes and restore the application volume read-only.
7. Archive the matching previous trial under the private settings history. Keep the old registered-start journal. Issue one new kit-bound trial/checkpoint/60-second arm. Release the shared lock before one stock load request so the UI helper can run.
8. Save native results and cleanup status in the Android session log. Do not retry on error, timeout, ambiguous reply or connection change. HMI is never restarted by the installer.

Each directory/file publication uses rename with durable phase records. This is not an atomic transaction across both filesystems or proof of power-loss recovery. An interruption can leave a missing store or partially replaced helpers; backups and stop markers remain. Recovery after such an interruption requires review, not automatic reinstall. Active unload is unsupported.

A matching installed version is a no-op only when the load-intent journal is present and there is no uncertain/pending state. It does not request a second launch or prove the previous launch succeeded. General plugin changes and new firmware/builds remain unsupported by this fixed adapter.

## Validation

Host transaction tests cover fresh install, pinned upgrade, preservation, no-op, mapped/changed/incomplete observations, late mapping before unload, interrupted preparation and failed publication. Android tests cover all nine verified payload transfers, one native execution, reply correlation, kit matching and unknown completion. QNX compilation and APK checks do not qualify runtime UI behavior, procfs behavior, DSI missing-entry handling or power-loss recovery on this HU. Vehicle verification remains outstanding.

Native transaction integration tests use the real pinned kits. Before replacing the old Android asset, retain its 0.1.2 `manager.zip` as `build/ui-preview/previous-manager.zip`; build the new kit as `build/ui-preview/manager.zip`. These integration tests skip if either kit is unavailable. Module-policy tests need only a host compiler and OpenSSL.

## RAM precheck fix: APK 0.14.37

The 21:38 session on 0.14.36 stopped at `registered_preflight` with `Unsafe installation file` on the first RAM library payload. The log does not record the offending stat fields; the exact uid/mode/link value cannot be established from that message. All current attempts report zero DSI registration/unload/load, no publication/journal confirmation and confirmed RAM cleanup. No failed operation in that interval reached the native installation transaction.

RAM input now has a separate policy: only fixed flat installer names under /dev/shmem, root owner, mode 0600, zero or one link, pinned size, matching operation/size/hash claim, descriptor/path identity before and after reading, and SHA-256. Only regular files and QNX shared-memory objects are eligible. Installed files and settings keep the single-link policy. The copy uses the verified bytes to create an ordinary destination; general filesystem primitives are not relaxed. Native logs include actual stat fields and module snapshot counts/digests/identity on rejection. Target metadata acceptance still needs checking.

QNX documents /dev/shmem as a shared-memory object filesystem with name-special objects, rather than an ordinary disk filesystem: [QNX filesystem guide](https://qnx.com/developers/docs/6.3.2/neutrino/user_guide/fsystems.html). The QNX 6.5 SDK stat definitions distinguish S_TYPEISSHM from regular files. The source of the original rejection remains an inference until the new metadata log is collected.

## Confirmed RAM counter: APK 0.14.38

The current part of `nbt-session-20261115-221547.log.txt` on APK 0.14.37 records the first claim as `mode=100600 uid=0 euid=0 gid=0 links=2 size=118 device=1`. Only the link-count rule rejected it. The attempt again stopped in the constructor, before registration, unload/load or publication; RAM cleanup was confirmed.

The read-only RAM validator no longer treats the reported link/reference count as a disk hard-link security property or requires it to remain unchanged across open. Device/inode, owner/group, type/mode, size, fixed operation claim and content hashes are still checked. It never chmods or edits a payload/alias, and publication creates new ordinary single-link destination files. Installed files and private settings keep their single-link requirement. Tests cover a pathname count of 2, descriptor count of 3, unchanged RAM alias bytes, independent destination inodes, and refusal of an installed-file hardlink. This is confined to the installer RAM input path.

The [QNX system architecture guide](https://qnx.com/developers/docs/6.4.1/neutrino/sys_arch/fsys.html) describes the RAM namespace as a limited process-manager filesystem without ordinary hard/soft-link support. The captured HU count establishes the compatibility issue; the read-only verified-byte design avoids relying on that count for integrity. Acceptance beyond this check still needs a target run.

## Early preparation failure: APK 0.14.39

The current 0.14.38 attempt in `nbt-session-20261115-223748.log.txt` passes all RAM checks and observes a stable HMI with no store mapping. It stops at `unload_permission`, with zero plugin unload/load requests and no published files. DSI client registration succeeded. `persistent_writes_requested=1` means settings journals may already exist even though `journal_written=0` (the latter is set only after `begin()` returns). Mount utilities report invalid arguments; the terminal exception was lost when the log entry was cut off. This is a local preparation refusal, not a recorded HMI unload denial.

The installer now uses QNX's documented `mount -uw /fs/sda0` and `mount -ur /fs/sda0`, with no root-volume, other-volume, unmount or fresh-mount fallback. It logs utility exit status and observed mount flags; `statvfs` must confirm the requested mode. See [QNX mount](https://qnx.com/developers/docs/6.5.0SP1.update/com.qnx.doc.neutrino_utilities/m/mount.html).

On an explicit new installation action, a previous preparation can be archived only when all nine installed old files, firmware, inactive process, previous trial and device profile still match. Under the shared lock, the old intent, sole `preparing` journal and uncertainty record must identify the same kit and operation; both old and new staging directories must be absent, and the application volume must already be read-only. Those records move to private `store-aborted-OLD_OPERATION` history before a new transaction. No trial permission or native attempt is cleared. A fresh install, extra/missing phase, partial copy, changed file, unknown writable state or interrupted archival is refused. No DSI request can have been reached through this installer without first creating the staging directory; that is the boundary used here.

Android keeps the beginning and end of oversized log entries and exposes `Registered start refused` errors in the result. Tests cover the unchanged early-abort path, altered/missing records, existing staging, writable mode, and failures at each archival step. QNX/APK builds and host tests do not establish target remount or installation success; another HU run is required.

## Retained complete preparation: APK 0.14.40

The 22:51 attempt on 0.14.39 stops in preflight because `/fs/sda0/opt/nbtpm-store-9aea9000fb1d4f1199e18a0c151a1cd5` exists. No DSI client registration or unload/load was sent in this attempt. The folder belongs to the previous 0.14.38 operation. Its existence establishes that the previous operation progressed past the RW check into preparation; its contents and current mount flags are not in this log. The earlier inference that no staging directory had been created was incorrect. The 0.14.39 recovery intentionally refused this state.

The new adapter accepts an existing preparation only when it is complete: exactly `new-plugin`, `new-helper`, and `old-helper`, containing the nine pinned new files and four pinned old helper copies. All files must have the expected hashes, modes, root ownership and single-link metadata. Directories must be root-owned with mode 0700; new subdirectories may also be 0755 (the private launcher umask can reduce the original mkdir mode). There must still be only the matching `preparing` phase and uncertainty record, with all installed old files, previous trial, firmware and profile unchanged. A `prepared` or later phase, `old-plugin`, missing/extra/changed file, unsafe metadata or partial copy is refused.

Only after those checks may the adapter restore and verify the application volume read-only, then repeat process/file checks under the shared lock. It leaves the old preparation directory untouched and archives a `staging-retained` reference alongside the old records. A new operation copies fresh verified RAM inputs into a different private directory; it never reuses or executes the retained files. Failure to verify RO or finish archival keeps the stop state. This does not resume an unload/load attempt or qualify power-loss recovery.

Local tests reproduce failure after all preparation copies and before RO confirmation. They check preserved old staging bytes, separate new publication, missing/corrupt/extra files, bad backups, symlinks/hardlinks, directory/file permissions, an advanced journal, RO-query failure and archival-write failure. Actual retained contents, QNX RO remount and the new UI still need verification on the HU.
