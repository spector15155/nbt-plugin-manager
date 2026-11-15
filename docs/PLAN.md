# Development plan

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
