# Installed-plugin browser

The new main screen contains installed third-party plugins with icons. Selecting a row opens that plugin's settings. Back returns to the list. System plugins and the store itself have no catalog entry or settings page. It uses stock icon-bearing menu buttons and checkbox components found in the exported SecurityMenu and ActiveSeating resources. Native menu scrolling and focus still need HU verification.

The separate helper reads the two known Plugins roots and excludes both PluginsCoded trees. Only the current supported third-party namespaces (NbtAad and Npm*), excluding the reserved NpmManager* namespace, are eligible; other names require explicit classification. The encoder, decoder and renderer also reject protected entries, including cached rows marked as managed. The HMI thread consumes a bounded, private snapshot tied to its process ID. Names, duplicate identities and malformed frames are checked; symlinks are not followed. At most 32 eligible rows are displayed, with unreadable/overflow entries reported. Deliberately excluded system/store entries are not counted as omissions. Third-party plugins without a dedicated icon use the built-in generic icon. Unknown versions and startup settings remain unknown.

Enabled means an installed manifest is available to the loader, not that the plugin is currently running. Existing autostart settings are displayed without modification. Both checkboxes are disabled in this view-only build. Management adapters, adoption and successful startup verification must be connected before settings become editable. Store self-modification remains blocked by the package engine too.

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

APK 0.14.34 bundles the paired UI/core as store 0.1.3-dev. **Install / update store** handles compatibility, inactive-state checks, backup, publication and one trial launch. Autostart remains off, and settings stay read-only. See [installation details and limits](UI_UPGRADE.md). The new transaction and native UI are not yet verified on the HU.

APK 0.14.42 bundles that kit. Dynamic row and status text uses `raDataModel`, and the Media entry previews the installed-plugin screen. The kit digest is `89784b201939d0dbe67db58e91809a751faed1e6d247a073ac7fc0647573d48b`. The installer accepts the already installed 0.1.3 kit (`77f984ac57564ab078f85c62b7c0369e9de40ff21ad4ecfba69c0a9724551c07`) as the previous baseline.
