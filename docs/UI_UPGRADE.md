# Store installation and updates

APK 0.14.46 keeps **Install / update store** and adds **Start installed store once** for a later inactive HMI session. Store 0.1.5 reduces the resource budget and stops idle inventory polling. Turn CarPlay and Android Auto off before either action. The app records system/HMI memory snapshots. ZIP selection remains optional. The app performs the checks itself; no separate upgrade-inspection or permission buttons are required.

## Supported state

- Reviewed HU firmware fingerprint `fbf96a078cfb92ba1dccdd0e1ac98565651a40890ee45450e3fea74df82408f2`.
- Fresh installation, or the exact nine-file 0.1.3 baseline already installed on this HU, with its matching consumed native trial and deny-local-packages profile. APK 0.14.43 also handles the completed installation journal for that pinned baseline. The previous trial record must match that installed kit, not the older 0.1.2 library hash. APK 0.14.34 still accepts only the previous 0.1.2 files.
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

Native transaction integration tests use the real pinned kits. Retain the exact installed baseline `manager.zip` as `build/ui-preview/previous-manager.zip`; build the new kit as `build/ui-preview/manager.zip`. The old archive must match every hash in `src/store_baseline.hpp`; a stale 0.1.2 archive is refused by test setup. These integration tests skip if either kit is unavailable. Module-policy tests need only a host compiler and OpenSSL.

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

## Completed baseline journal: APK 0.14.43

The current attempt in `nbt-session-20261116-082124.log.txt` stops before DSI registration with `Unrecognized previous preparation intent`. The retained history also records the successful 0.14.40 installation of kit `77f984ac57564ab078f85c62b7c0369e9de40ff21ad4ecfba69c0a9724551c07`: files published, one unload/load acknowledged, and application RW/RO modes verified. APK 0.14.42 carries a different kit (`89784b201939d0dbe67db58e91809a751faed1e6d247a073ac7fc0647573d48b`) with corrected data-model resources. Its old preparation-only handler incorrectly treats the completed baseline intent as a failed same-kit operation.

The adapter now distinguishes these states. For the exact installed baseline only, it verifies all nine files, firmware, matching consumed trial and profile, inactive HMI and RO application volume under the shared lock. The baseline intent must match its kit and operation exactly. Its original history must contain matching `preparing`, `prepared`, `publishing`, `files-installed`, `trial-issued` and `load-intent` records, plus either all three previous-trial records or none. Extra, missing, unsafe or mismatched records block the operation.

The old global intent is renamed into that same history as `completed-install-attempt` and synced. No backup, trial, native attempt or phase is deleted. A separate new-kit transaction can then begin. This does not qualify startup health or replay the old launch; the installed library must already be absent from HMI. Same-version no-op behavior and the narrower failed-preparation rules remain unchanged. Incomplete publication, unknown kits and active/uncertain/disabled state still block progress.

Tests cover completed-history archival, preservation of old records, cancellation after archival without rearming, a subsequent explicit installation, each missing phase, changed operation, extra records, unsafe metadata, partial previous-trial history, stop markers, failed RO query and failed rename. The test archive is checked against the compiled baseline to prevent testing against a stale older kit. The new transition and corrected UI resources still need target verification; collection/polling behavior needs manager logs if the screen remains unchanged.

## Inventory reader: APK 0.14.44 / store 0.1.4

Log `nbt-session-20261116-101913.log.txt` confirms kit 89784b20 installation, correlated unload/load success and both RO confirmations. The user then reports the UI cannot start `/opt/nbtpm/nbtpm`; Read manager logs returns an empty file. The previous parent-side spawn failure was never written into that file and omitted its error code, so the exact target failure is not established.

The QNX path now uses native spawn with stdin mapped to /dev/null, stdout/stderr to the validated private log, and explicit signal defaults/mask, following the NBT-AAD daemon launch pattern. Its environment contains only the fixed PATH, known library directories and locale. It inherits no HMI loader overrides or preload/debug-output settings. Metadata and the actual return/error code are logged before the parent closes its log descriptor. The host test captures the QNX branch arguments and an EACCES failure; cross-compilation is not a target success claim.

UI catalog schema 2 binds each response to both HMI PID and a new per-request token. The UI polls that validated response independently of waitpid, because a process-wide HMI reaper may produce ECHILD. An old response cannot satisfy a new request. Waiting ends after 20 seconds with an explicit error; no child kill, restart or automatic retry is issued. Child reaping is best effort, and inactive checks remain mandatory for updates. Core and HMI are rebuilt and distributed as a paired kit; a new library must not be mixed with an old helper.

The pinned baseline is now the exact installed 89784b20 resource kit; the new store has a different digest and version 0.1.4-dev. The successful old installation intent is preserved through the completed-history path. Startup guards, optional unload limits and package restrictions remain. The actual cause of the former spawn refusal and operation of the replacement reader still need a target log.

## Explicit start after HMI restart

The exact current kit can be started without installing files again. The native adapter proves a later HMI start_time than the previous permission, expiry of that permission, complete absence of the store mapping, matching files/firmware/profile and no stop state. It reserves one journal for that HMI instance before a correlated unload. Only then may it archive the old checkpoint/attempt/arm as retained evidence and issue one new permission. No application remount, autostart or automatic retry occurs. A refused, interrupted or unknown attempt cannot be repeated in that HMI instance. This path does not start the old 0.1.4 kit or establish UI health.

## Retained unload history: APK 0.14.50

The `store-unload-attempt` rejection in the November 17 log is now collected with its acknowledgement/result and metadata. `review-store` runs before payload transfer and returns a bounded correlated read-only frame. It does not open DSI, send runtime requests, acquire operation locks, remount volumes or write persistent files. Installation still repeats authoritative checks under its existing transaction rules.

An unload attempt can be historical only if its private root-owned single-link journal exactly identifies the reviewed firmware and old/current pinned store library, and the current positively unmapped HMI has a strictly later start identity. Optional acknowledgement/result records must be canonical and bounded; orphan records, malformed metadata, unknown identities, same/newer recorded HMI and active mappings are refused. The original attempt/ack/result are never removed, archived or rewritten. The unload experiment remains single-use.

This qualification is applied both to installation and the separate current-kit session start. It does not approve old-kit startup, certify recovery or permit a runtime unload retry. A backwards/unavailable process clock fails closed. Physical validation remains pending.

Phone reconciliation distinguishes the exact predecessor from current, mixed and unreadable files with a separate 2 MiB per-file read limit. A matching predecessor alone is insufficient: prior profile/trial/unload identity and absent transaction/current-kit history for the exact phone receipt are required before another explicit precheck. Zero native protocol counters alone do not prove no persistent writes, because constructor preparation may archive history; invalid or lost execution replies remain unknown.
