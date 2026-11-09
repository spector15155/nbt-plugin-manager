# Lab workflow

The engine and HMI are experimental. There is no supported installation procedure yet. Use a separate bench HU with tested independent recovery. See [SAFETY.md](SAFETY.md).

## Device profile

The lab engine expects these files under `/fs/sda0/opt/hmi/ID5/`:

- `bin/HmiMain3D`
- `lib/libAppFramework.A.so`
- `lib/libCoreFramework.A.so`
- Plugins under `data/ro/Plugins/`

A missing or different path requires an adapter. Symlinks are rejected.

The profile is `/var/opt/nbtpm/device.conf`, owned by root with mode `0600`:

```text
NBTPM-DEVICE-1 <fingerprint> deny-local-packages
```

`allow-local-packages` enables trusted unsigned packages in the lab engine. It does not unlock the HMI firmware allowlist. Packages must match the current firmware fingerprint.

## USB packages

Each package is a flat directory at `<USB>/nbt-packages/<name>/`. Only one candidate per package ID may be connected.

A `NpmDemo` package contains:

```text
package.npm
libNpmDemo.so
NpmDemo.manifest
NpmDemo.xml
NpmDemo_ALL_Texts.zip
NpmDemo_ALL_Images.zip
```

`NbtAad` also includes `nbt-aad`. Its daemon and plugin files must come from the same release.

Build a package on the computer using an exact firmware fingerprint:

```powershell
python tools/package.py --id NbtAad --version 1.9.38 --firmware <fingerprint> --plugin downloads/release --daemon downloads/nbt-aad --output E:/nbt-packages/android-auto
```

The packager checks XML, resource references, ZIP integrity, file names, sizes, and basic ELF headers. The native installer currently checks fewer details; see [SAFETY.md](SAFETY.md).

## Operations

The lab CLI uses `plan ACTION ARG`, then `apply ACTION ARG TOKEN`. `ARG` is a package directory for `install`, or a package ID for other actions. Actions are `install`, `adopt`, `enable`, `disable`, `remove`, and `rollback`.

Plans become invalid when source files, installed files, or the profile change. Existing Android Auto must be adopted before updating; adoption records its baseline as `0.0.0`.

In the lab UI, scan USB, select a package, prepare an action, and confirm within 30 seconds. The vehicle must be parked and Android Auto stopped. Parked state is not checked automatically.

Each mutation requires an HMI restart before another mutation. The engine does not restart HMI automatically. Settings outside the managed file list are retained.

## Recovery and state

| Path | Purpose |
| --- | --- |
| `/fs/sda0/opt/nbtpm/` | Registry, disabled manifests, history, and transaction backups |
| `/fs/sda0/opt/nbtpm/pending` | Unfinished transaction; blocks new mutations |
| `/var/opt/nbtpm/status` | Latest UI result |
| `/var/opt/nbtpm/manager.log` | Helper output |
| `/var/opt/nbtpm/volume-uncertain` | RO restoration not confirmed; blocks mutation and recovery |

The lab CLI `recover` prints a recovery token; `recover TOKEN` attempts recovery. `rollback` reverses the last completed transaction if managed files still match its recorded result.

Do not remove journals or markers to bypass an error. Backups are retained without automatic cleanup. Snapshot version 1 is rejected because it lacks ownership metadata.
