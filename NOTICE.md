# Attribution

Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD
(https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)

The BMW PluginApp ABI declarations, vtable construction, and placeholder icon derive from NBT-AAD. Filesystem helpers derive from its USB updater work. These are local copies; the build does not depend on another repository.

License: PolyForm Noncommercial 1.0.0; see [LICENSE.md](LICENSE.md).

QNX SDP and the BMW runtime are external dependencies and are not distributed. The HMI library resolves BMW symbols at runtime; successful linking does not establish ABI compatibility.

Recovery design references: `deathwalker80/nbt-aa-tile` (PolyForm Noncommercial 1.0.0) and `Yalozo/nbt-aad-usb-tools` (MIT). Their launcher and installer designs were inspected locally; the boot gate is independently implemented and does not bundle their scripts or binaries.
