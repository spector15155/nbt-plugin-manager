# NBT Plugin Manager

NBT Plugin Manager runs on BMW NBT Evo head units with iDrive 5 or 6. It adds a Store screen to iDrive where you can browse installed plugins, check their versions and enable or disable them. A companion agent connects the head unit to NBT Store on Android over Bluetooth.

> [!WARNING]
> The HMI and package installer are experimental. A matching firmware profile alone does not establish that startup or recovery will work on your unit. Read the [bench requirements](docs/SAFETY.md) and [recovery procedure](docs/RECOVERY.md) before testing on hardware.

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
