# Store installation and updates

APK 0.14.34 has one **Install / update store** action. Store 0.1.3 contains the new installed-plugin browser. ZIP selection remains optional. The app performs the checks itself; no separate upgrade-inspection or permission buttons are required.

## Supported state

- Reviewed HU firmware fingerprint `fbf96a078cfb92ba1dccdd0e1ac98565651a40890ee45450e3fea74df82408f2`.
- Fresh installation, or the exact nine-file 0.1.2 baseline with its matching consumed native trial and deny-local-packages profile.
- Writable settings, no disable/safe-mode/uncertain/pending state or active arm.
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
