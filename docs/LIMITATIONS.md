# Limitations

PM codes are stable error and task identifiers.

`enforced`: the stated guard exists. `partial`: incomplete. Other statuses describe unsupported features or design limits.

See [LIMITATIONS.json](LIMITATIONS.json) for enforcement details, exit criteria, and validation references.

Generated with `python tools/limitations.py`. Edit the JSON source, then regenerate.

| Code | Restriction | Status |
| --- | --- | --- |
| PM001 | Factory plugins and unmanaged files are protected | enforced |
| PM002 | Exact firmware profile; no claim of universal ID5/ID6 support | enforced |
| PM003 | Bounded flat packages and paths without symlinks | enforced |
| PM004 | SHA-256 protects integrity, not publisher identity | enforced |
| PM005 | Only PluginApp and Android Auto; no install scripts or hmiplugins | enforced |
| PM006 | Dependency resolution and shared libraries unsupported | enforced |
| PM007 | Unsigned local packages require an explicit administrator profile | enforced |
| PM008 | Manager cannot install, disable or overwrite itself | enforced |
| PM009 | External file changes invalidate plans and rollback | enforced |
| PM010 | Target paths, permissions and remount must be tested on HU | enforced |
| PM011 | No independent boot-time recovery if HMI cannot start | partial |
| PM012 | Resource limits; backups are retained without automatic garbage collection | enforced |
| PM013 | One mutation per HMI session; multi-file updates are not globally atomic | enforced |
| PM014 | Numeric versions only; downgrades use rollback | enforced |
| PM015 | Identical package or state is a no-op | enforced |
| PM016 | One operation and one candidate per package ID | partial |
| PM017 | Parked-state confirmation is manual; Android Auto must be stopped | partial |
| PM018 | General remote package management is unavailable | partial |
| PM019 | Native plugins are not sandboxed | architectural |
| PM020 | HMI UX/ABI and bootstrap are experimental | partial |
| PM021 | Only a read-only diagnostic release may be used before bench qualification | enforced |
| PM022 | HMI lab startup is one-shot, not production autostart | enforced |
| PM023 | File metadata support is limited to mode, UID and GID | partial |
| PM024 | Independent one-shot recovery gate has no qualified boot integration | partial |
| PM025 | Native settings-root alias support requires target qualification | partial |
| PM026 | Manual startup of an already registered PluginApp is incomplete | partial |
| PM027 | Bluetooth companion transport is not qualified | partial |
| PM028 | Installed-plugin UI is a bounded, view-only preview | partial |
| PM029 | The fixed store installer still needs target and interruption qualification | partial |
| PM030 | Live store unload is an unqualified one-time experiment | partial |
| PM031 | QNX RAM inputs use verified bytes rather than disk link-count semantics | partial |
| PM032 | Only verified preparation failures before unload can be archived | partial |
| PM033 | Completed install intents are archived only for the pinned baseline | partial |
| PM034 | Inventory child launch and asynchronous result collection need target verification | partial |
| PM035 | Manual store start is explicit and once per new HMI instance | partial |
| PM036 | Compact HMI resource and reader lifecycle budget needs target verification | partial |
