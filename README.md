# NBT Plugin Manager

Store 0.1.8-dev can start the explicitly enrolled installed Bluetooth agent from its existing startup path. Agent 0.2.0-dev also retains the temporary RAM mode and adds local stock-SSH startup plus installed-agent management. See [installed-agent setup](../nbt-workbench-android/docs/BLUETOOTH_AGENT.md). These paths have host-test and build coverage; physical HU behavior remains unverified.

Experimental plugin manager for NBT Evo ID5/ID6. Builds independently with QNX SDP 6.5.

The [installed-plugin browser](docs/UI.md) has icon rows and read-only settings pages. Its paired HMI/helper kit is bundled with the Android installer.

The [Bluetooth companion](docs/BLUETOOTH_UPDATES.md) is a temporary RAM-only lab agent with ENET enrollment, authenticated inventory and one pinned store-update adapter. Hardware qualification is pending. Optional installed-agent startup is described above; a general remote plugin installer is unsupported.

**The default release is read-only diagnostics.** The package manager and HMI are lab-only. Native UI startup and recovery remain unqualified. The compiled firmware list contains an explicit trial profile; a matching fingerprint alone does not verify startup or recovery. A private expiring one-shot permission is also required.

## Build

Requires Windows, a licensed QNX SDP 6.5 installation, and Python 3.9+.

```powershell
./build.ps1 -Sdk C:/QNX650
```

Produces `build/nbtpm-inspect` and a diagnostic ZIP in `dist/`.
To also compile the lab binaries into `build/lab/`:

```powershell
./build.ps1 -Sdk C:/QNX650 -LabBuild
```

Lab binaries are excluded from the ZIP. SDK files and licenses are not bundled.

## Test

On Linux or WSL with g++, Python 3.9+, and OpenSSL development headers:

```sh
make test
```

Tests use temporary files and simulated failures. They do not run mount commands or validate the HU filesystem, loader, or power-loss behavior.

## Scope

The lab engine supports install, update, enable, disable, remove, rollback, and interrupted-operation recovery. It accepts five-file `Npm*` PluginApp packages and a six-file `NbtAad` adapter. Existing Android Auto must be explicitly adopted first.

Factory plugins and `NpmManager` are protected by the general package engine. Install scripts, dependencies, shared-library packages, general network package installation and automatic updates are unsupported. The separate store updater accepts only its compiled kit.

## Layout

| Path | Contents |
| --- | --- |
| `src/` | Diagnostic CLI and lab transaction engine |
| `hmi/` | Experimental BMW HMI integration and startup guard |
| `companion/` | Temporary authenticated Bluetooth agent and bounded transfer protocol |
| `assets/` | Menu icon |
| `tools/` | Packaging, resources, rescue, and documentation tools |
| `tests/` | Host tests and failure injection |
| `docs/` | Usage, safety, and restriction catalog |
| `build/`, `dist/` | Generated files; ignored by Git |

## Documentation

- [Development plan](docs/PLAN.md): pending startup verification and autostart policy.
- [Diagnostics](docs/DIAGNOSTICS.md): available read-only commands.
- [Lab workflow](docs/LAB.md): package format, profiles, and CLI.
- [Safety](docs/SAFETY.md): safeguards, known gaps, and bench requirements.
- [Recovery gate](docs/RECOVERY.md): independent one-shot lab gate, USB stop marker, and missing boot integration.
- [Firmware review](docs/FIRMWARE_REVIEW.md): offline findings from the exported HU binaries and remaining startup blockers.
- [Limitations](docs/LIMITATIONS.md): stable PM error codes and development tasks.

See [LICENSE.md](LICENSE.md) and [NOTICE.md](NOTICE.md) for license and attribution.
