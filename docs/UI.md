# Installed-plugin browser

Store 0.1.7-dev keeps eight rows per page and one shared detail page. The list shows the page number and total page count. PluginLoad/PluginUnload results update the original requested row even if the user opens another plugin while waiting. Enabled, Autostart and Adopt actions remain locked until the pending helper exits. Errors and timeouts appear on the selected request's detail page as well as the list status. Long detail messages use the two existing text models. Host tests exercise navigation during a pending request, refusal, timeout and the resource budget; HU rendering and runtime behavior remain unverified.

The new main screen contains installed third-party plugins with icons. Selecting a row opens that plugin's settings. Return to the list with the iDrive controller (no on-screen Back button). System plugins and the store itself have no catalog entry or settings page. It uses stock icon-bearing menu buttons and checkbox components found in the exported SecurityMenu and ActiveSeating resources. Native menu scrolling and focus still need HU verification.

The separate helper reads the two known Plugins roots and excludes both PluginsCoded trees. Only the current supported third-party namespaces (NbtAad and Npm*), excluding the reserved NpmManager* namespace, are eligible; other names require explicit classification. The encoder, decoder and renderer also reject protected entries, including cached rows marked as managed. The HMI thread consumes a bounded, private snapshot tied to its process ID. Names, duplicate identities and malformed frames are checked; symlinks are not followed. At most 32 eligible rows are displayed, with unreadable/overflow entries reported. Deliberately excluded system/store entries are not counted as omissions. Third-party plugins without a dedicated icon use the built-in generic icon. Unknown versions and startup settings remain unknown.

Enabled sends one `PluginLoad` or `PluginUnload` for that plugin at the RO location, the same request the phone uses to start the store. The manifest and the plugin library stay where they are. The checkbox follows a running HMI mapping when the inventory can see it, and follows the reply of that one request. A refused, disconnected or timed-out request is not retried. Autostart still rewrites only the single `<autoStart>` tag and takes effect after the next HMI restart. A checkbox stays locked when its value cannot be read. User-volume plugins are not sent, because only location 0 is known. **Adopt** still only writes `adopted-<id>`. Store self-modification remains blocked.

## Build and preview

With the configured QNX toolchain, run `make ui-preview`. This writes the new helper and five PluginApp files under `build/ui-preview`, separately from the known installed kit.

For an interactive desktop layout preview:

```sh
python tools/ui_preview.py PATH_TO_PLUGIN_EXPORT.zip
```

Open `build/ui-preview/store-preview.html`. It uses the exported inventory, supports clicking rows, arrow keys, Enter and Back/Escape, and does not connect to the HU. It illustrates navigation; native spacing and focus follow the vehicle's theme. Browser rendering was not checked through the browser tool because its access host was unavailable. JavaScript syntax, native resources and model behavior are checked locally.

Four original vector icons and their PNG exports are in `assets/ui`. Resource generation uses the checked-in PNGs and Python's standard library. Regenerating the icons with `tools/draw_ui_icons.py` additionally requires Pillow.

## Validation and rollout

`test_ui_catalog.py` checks inventory and session-bound snapshots; `test_ui_resources.py` checks navigation/model/image references and locked controls; `test_ui_hmi.py` exercises the production renderer with fake BMW APIs. Host tests do not validate BMW ABI behavior or target stability. The QNX build and offline checks against the supplied firmware pass; new UI startup is not verified on the HU.

APK 0.14.46 bundles store 0.1.5-dev. It has eight paged icon rows and one shared settings page: 2 HMI states, 32 models and a description below 8 KiB. The previous 0.1.4 description had 33 states and 263 models. The helper is requested once per plugin instance; polling stops after a snapshot, exit or timeout.

The user reports an immediate post-install freeze with a diagnostic-scanner low-memory fault while CarPlay was active. The supplied session logs confirm publication/load acknowledgements but do not contain the actual OOM event. The smaller resource budget and removal of idle polling reduce load; they do not prove the cause or fix. Turn projection off for the next target test and retain the automatic memory snapshots and session log.

Install / update store retains the file transaction and one initial trial. After a later normal HMI restart, Start installed store once may request one explicit trial for this exact kit, preserving old trial records. Autostart and editable settings remain off. See [installation details](UI_UPGRADE.md).
