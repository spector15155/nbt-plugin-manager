# Development plan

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
