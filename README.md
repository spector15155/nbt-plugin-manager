# NBT Plugin Manager

NBT Plugin Manager runs on BMW NBT Evo head units with iDrive 5 or 6. It adds a Store screen to iDrive where you can browse installed plugins, check their versions and enable or disable them. A companion agent connects the head unit to NBT Store on Android over Bluetooth.

> [!WARNING]
> The HMI and package installer are experimental. Store and agent startup do not require a specific firmware hash. The ID5 filesystem layout, ARM ELF binaries and compatible DSI interfaces are still required. These checks cannot guarantee ABI compatibility. Read the [bench requirements](docs/SAFETY.md) and [recovery procedure](docs/RECOVERY.md) before testing on hardware.

## Build the diagnostic tool

On Windows, install Python 3.9 or later and a licensed copy of QNX SDP 6.5. From the repository root, point the build script at your SDK directory.

```powershell
./build.ps1 -Sdk C:/QNX650
```

The default build produces `build/nbtpm-inspect` and a diagnostic ZIP in `dist/`. Start with the [read-only commands](docs/DIAGNOSTICS.md) to inspect a unit. The ZIP contains no installer or HMI binaries.

## Build the Store and package tools

```powershell
./build.ps1 -Sdk C:/QNX650 -LabBuild
```

The additional binaries go into `build/lab/`. Keep the HMI and its helper from the same build when preparing a kit for the Android app. See [Store installation and upgrades](docs/UI_UPGRADE.md).

| Component | Source | Guide |
| --- | --- | --- |
| Store screen and startup guard | [hmi](hmi/) | [iDrive interface](docs/UI.md) |
| Package validation, installation and rollback | [src](src/) | [Package format and CLI](docs/LAB.md) |
| Bluetooth agent and file transfers | [companion](companion/) | [Bluetooth updates](docs/BLUETOOTH_UPDATES.md) |

## Release the Store and Bluetooth agent

The [release tool](tools/release.py) builds the QNX components on Windows. The Android app downloads a single signed kit from [GitHub Releases](https://github.com/spector15155/nbt-plugin-manager/releases). The release tag versions the whole kit. The Store and agent keep their own versions.

Use Python 3.10+ with `cryptography`, QNX SDP 6.5 and the existing RSA-2048 agent key outside the workspace. The default key path is `~/.nbt-store/agent-signing.pem`. Set `NBT_AGENT_SIGNING_KEY` to override it. The Android app must trust the matching public key.

```powershell
python tools/release.py 0.1.2
```

This builds the HMI, generates installer pins, rebuilds the helpers and agent, verifies the kit and writes `dist/v0.1.2/`. The directory contains `manifest.json`, `manifest.sig` and `components.zip`. Reusing a version with different bytes fails. Before release, bump the component versions for changed binaries. A changed installer also changes the agent that embeds it.

Copy only `nbt-store-0.1.2.nbtkit` to your Android phone. Open **Tools → Import test kit (.nbtkit)** and select it. Check the versions in **Manage HU** and test installation before publishing. The test file contains the same signed manifest, signature and ZIP as the public release. The draft command checks that the rebuilt files match the tested kit byte for byte.

Review the generated pins, commit the intended changes and push the release commit. With GitHub CLI authenticated and a clean checkout, prepare a draft from the same commit.

```powershell
python tools/release.py 0.1.2 --draft
```

Review the draft and publish it as a stable release when ready. Android follows the latest stable release. Keep all three asset names unchanged. Never replace a published kit under the same tag.

## Manage plugins

The package engine supports five-file `Npm*` PluginApps and the six-file `NbtAad` Android Auto package. If Android Auto is already installed, adopt the existing installation before updating it. Adoption lets the manager track files it did not install.

The manager records each operation so it can recover from an interrupted update. Factory plugins and `NpmManager` are protected from ordinary plugin operations. Packages cannot supply install scripts or pull in dependencies.

If an operation stops, save the error code and check the [PM error guide](docs/LIMITATIONS.md) before retrying. Recovery after a power loss still needs hardware testing.

## Run the host tests

Use Linux or WSL with GNU Make, g++, Python 3.9+ and OpenSSL development headers.

```sh
make test
```

The archive tests use `tests/fixtures/aa-1.9.117.nbtpkg`, which is excluded from Git. To use a local copy elsewhere, set `NBTPKG_AA_SAMPLE` to its full path before running the tests.

The suite simulates failures in temporary directories. It does not exercise the QNX loader, mount the head unit's filesystem or reproduce a power cut.

## References and licensing

[tom-pryor/nbtapps](https://github.com/tom-pryor/nbtapps) served as a reference for Bluetooth communication. The Android Auto package layout follows [NBT-AAD](https://github.com/Sq00ky/Supra-iDrive6-Android-Auto).

See [LICENSE.md](LICENSE.md) and [NOTICE.md](NOTICE.md) for terms and credits.
