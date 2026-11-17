# Development plan

## Android companion over Bluetooth

Status: implemented as a temporary lab agent and Android client; target qualification pending. See [Bluetooth companion](BLUETOOTH_UPDATES.md) for exact limits and the first HU test.

- ENET explicitly starts a 20-minute RAM agent and enrolls the phone certificate. No boot hook or autostart. A HU restart requires another ENET start.
- Secure RFCOMM carries mutually authenticated TLS 1.2. Native/Java integration, wrong certificates, deadlines, framing, resumable files and commit replay refusal pass local tests.
- The current standalone transport requires NBT-AAD stopped and no existing btspp nodes. It correlates one exact service/phone/new node; this is not proven production isolation. Qualify service registration, descriptor ownership, disconnect/reconnect and stop on this HU before transfer tests.
- Store updates use the existing pinned native transaction outside HMI. Retain firmware, old baseline, inactive mapping, lock, backup, read-only remount and one-trial restrictions. Unknown commit results are queried, never replayed automatically.
- Next: hardware status/inventory test, unrelated-link checks, bounded transfer, then the pinned store update. Test calls, media, Android Auto, two phones, sleep/wake and termination before designing coexistence or persistent startup.
- Automatic rollback and power-loss recovery remain unavailable. They need a qualified independent supervisor and a safe loader/restore boundary; wireless delivery does not provide either.

## Android catalog

Status: catalog and Settings screen, pinned GitHub release loader, package verification, Bluetooth enrollment/client, store transfer and logs implemented. Plugin mutation adapters remain unavailable.

- The main screen lists the newest stable release per app from `spector15155/nbt-store-plugins`. One tagged release contains one unchanged app ZIP. The phone downloads over its own Internet connection and checks the GitHub asset size/SHA-256 and package contents. No releases means an empty catalog.
- Installed status comes from a confirmed HU inventory and becomes stale on disconnect. Downloading does not grant installation rights. Factory namespaces and the store itself are excluded from plugin controls.
- Settings holds ENET setup, paired HU selection, temporary agent start/stop, bundled/local store kit update and session log export. ENET diagnostics remain available.
- Next: bind deferred package firmware to the reviewed HU, explicitly adopt existing third-party files, implement supported install/update/remove adapters and normalize every installed PluginApp to `autoStart=no`. Do not change the existing deny-local-packages profile silently. `aa` and the `aa-tile` program need separate lifecycle adapters.
- Enable editable autostart only after the matching plugin/version/files/firmware pass the startup check below. Keep installation, running state and startup permission separate.

## HU installed-plugin UI

Status: native browser and offline preview implemented; HU verification and editable settings pending. See [UI.md](UI.md).

Rollout: APK 0.14.34 bundles the paired UI/core and provides one [Install / update store](UI_UPGRADE.md) action. Local transaction/transport checks pass; verify the new flow and UI on the supplied HU. Active unload remains unsupported.

- Replace the main screen's operation buttons with a vertical list of installed plugins, showing icon, name and current state. The full install/update catalog belongs in Android. Use English UI text.
- Support iDrive rotation to move through rows, press to open plugin details and Back to return with the previous selection preserved. Verify scrolling and focus on the actual display.
- Enabled and Autostart checkboxes currently show observed settings and remain disabled. Connect supported management/adoption adapters and the startup check before enabling them; enabling a plugin must not implicitly enable autostart. Keep diagnostics separate.
- Define Enabled separately from Running. If the adapter cannot safely apply a change live, report that it applies after an HMI restart rather than claiming the plugin stopped. Do not stop or restart HMI automatically.
- Populate entries only from classified third-party installed plugins. Exclude factory plugins, PluginsCoded roots and the store itself from both the catalog and settings navigation. Existing third-party plugins require explicit adoption and a supported adapter; discovery does not grant management rights.
- The implementation uses stock icon-bearing menu buttons, as exported by SecurityMenu/ActiveSeating, with HMI navigation actions to per-plugin settings pages. This avoids introducing a custom DataTable selection ABI. Verify native row rendering, scrolling, Back focus and image references on the HU before shipping.
- Use bounded, locally validated icons with a built-in fallback. Keep list/model updates on the HMI thread and slow inventory/package work in the existing helper process. A visual preview is not target validation.

## Start the already registered store

Status: unload/load, arm consumption and UI opening confirmed on the supplied HU with APK 0.14.32. Button actions, continued stability and recovery remain unverified.

The 18:14 UTC check confirms matching installed files and a reserved trial without an HMI-attempt marker. The pinned PluginLoad handler rejects the existing registration before start. See [the evidence](REGISTERED_PLUGIN_START.md).

- The 18:46 session confirms one successful unload and one successful load. The user confirms the menu entry and an open store screen with buttons.
- Correlate each reply with the current service, endpoints, function and handle. Confirm unload completion before any load; errors, disconnects and timeouts stop the sequence without fallback or retry.
- Preserve the existing trial journal. Renewal requires matching expired permission, exact reviewed firmware/files, no native attempt or stop markers and a correlated successful unload. No general reset or replay is exposed.
- Keep autostart off. Verify the CLI/action path next: the automatic snapshot sees the loaded library and consumed arm but no manager status file yet. Do not infer a failed init or a healthy backend from that snapshot alone. Start with Scan and a fresh read-only check; do not change installed plugins during this check.

## Verify startup before allowing autostart

Status: planned; not implemented.

- Install every store-managed PluginApp with `autoStart=no`, even if its package requests `yes`.
- Provide an explicit manual startup check for each plugin.
- Require confirmed loading, completed initialization and a responsive plugin/HMI before marking the check successful. A loader acknowledgement alone is insufficient.
- Allow the user to enable autostart only after that check succeeds. Passing the check must not enable autostart automatically.
- Keep autostart off after a failed, interrupted or inconclusive check.
- Bind the successful result to the plugin version, installed file hashes and HU firmware. Changed plugin files or firmware require a new check before autostart can be enabled. Updates and reinstalls must not bypass this rule.
- Handle other startup mechanisms through explicit adapters; do not silently enable them during installation.
- Expose the verified state and autostart control in both the HU store and Android app.

This task does not change the current firmware, startup or recovery gates. Successful loading does not establish crash isolation or guarantee future stability.

## Live unload experiment

APK 0.14.36 adds an optional, confirmed unload-only test under Android advanced diagnostics. Review the resulting session log and actual HU behavior before calling it a usable disable feature. No reload or permission reset is implemented. See [LIVE_UNLOAD.md](LIVE_UNLOAD.md).
