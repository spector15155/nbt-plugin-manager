# NBT Store Manager

NBT Store Manager runs on BMW NBT Evo head units with iDrive 5 or 6. It adds a Store screen to iDrive where you can browse installed plugins, check their versions and start or stop them independently of autostart. A companion agent connects the head unit to NBT Store on Android over Bluetooth.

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

The [release tool](tools/release.py) builds the QNX components on Windows. The Android app downloads a single signed kit from [GitHub Releases](https://github.com/spector15155/nbt-store-manager/releases). The release tag versions the whole kit. The Store and agent keep their own versions.

Use Python 3.10+ with `cryptography`, QNX SDP 6.5 and the existing RSA-2048 agent key outside the workspace. The default key path is `~/.nbt-store/agent-signing.pem`. Set `NBT_AGENT_SIGNING_KEY` to override it. The Android app must trust the matching public key.

### Publish a pre-release

Use a clean checkout and push the release commit first. Sign in with GitHub CLI. Run the following from the repository root to publish a **public** pre-release.

```powershell
python tools/release.py --prerelease
```

The script picks the next numeric tag from local builds, GitHub tags, drafts and releases. For example, `v0.1.9` becomes `v0.1.10`. Each new kit increments the agent version to satisfy its update check. The Store version changes when its signed kit identity changes. Review and commit any regenerated installer pins before publishing.

To build and test without uploading, run `python tools/release.py --prerelease --dry-run`. It reads GitHub metadata and writes a numbered directory under `dist/`. That number is reserved locally. To publish that exact test build, specify its number explicitly, for example `python tools/release.py 0.1.3 --prerelease`. A rebuild with different bytes stops before upload.

### Test and promote

1. Enable **Tools → Include unstable releases** in NBT Store. Download the pre-release, check the versions in **Manage HU** and test the installation.
2. Keep the corresponding `dist/v0.1.3/` directory. The promotion command downloads the three release assets and compares them with your local copies.
3. Substitute the version you tested and run the following command.

```powershell
python tools/release.py 0.1.3 --promote
```

This marks the same release as stable and latest without rebuilding, replacing assets or changing the tag. Add `--dry-run` to check the files without changing GitHub.

For private testing, use `python tools/release.py 0.1.3` to build locally, then import the signed `.nbtkit` in Tools. The optional `--draft` command creates an unpublished GitHub draft. Android never lists drafts.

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
