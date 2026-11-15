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

The Android APK still contains the verified 0.1.2 kit. It is not updated with these files. Its registered-start launcher pins the old build and must not be used to install or start this preview. A reviewed upgrade/trial path preserving previous attempt evidence is still required; no guard reset, replacement of live files or startup-policy change is performed by this work.
