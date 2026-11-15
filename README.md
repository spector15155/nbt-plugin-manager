# NBT Plugin Manager

Experimental plugin manager for NBT Evo ID5/ID6. Builds independently with QNX SDP 6.5.

**The default release is read-only diagnostics.** The package manager and HMI are lab-only, have not been validated on hardware, and must not be installed on a working HU without a tested recovery path. The HMI firmware allowlist is empty.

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

Factory plugins and `NpmManager` are protected. Install scripts, dependencies, shared-library packages, network uploads, and automatic updates are unsupported.

## Layout

| Path | Contents |
| --- | --- |
| `src/` | Diagnostic CLI and lab transaction engine |
| `hmi/` | Experimental BMW HMI integration and startup guard |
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
