# Diagnostics

`nbtpm-inspect` is a standalone QNX ARMv7LE executable. It reads files and prints results; it does not load into HMI, install packages, remount volumes, or control processes.

The diagnostic ZIP contains this executable, documentation, and `SHA256SUMS`. It is not a BMW USB update and does not run automatically from USB.

## Commands

If running on a HU, use an existing SSH connection and place the executable in RAM, for example `/dev/shmem/nbtpm-inspect`. Copying it and setting executable permissions are separate manual steps.

```sh
/dev/shmem/nbtpm-inspect status
/dev/shmem/nbtpm-inspect inventory
/dev/shmem/nbtpm-inspect fingerprint
/dev/shmem/nbtpm-inspect capabilities
/dev/shmem/nbtpm-inspect readonly
```

| Command | Output |
| --- | --- |
| `status` | Presence of startup, pending-transaction, and mount-uncertainty markers |
| `inventory` | Plugin directory names |
| `fingerprint` | Combined SHA-256 fingerprint of HmiMain3D and both framework libraries |
| `capabilities` | Exact protocol line `NBTPM-INSPECT-2 fingerprint readonly` |
| `readonly` | `APP_VOLUME_READ_ONLY` only when `statvfs` confirms `/fs/sda0` has `ST_RDONLY` set |

Other commands are rejected. `readonly` fails if the mount flags cannot be read or the application volume is writable. A fingerprint identifies files; it does not approve firmware compatibility. `status` reports markers without clearing them.

If paths or runtime libraries are missing, stop and report the error. Do not replace system libraries or remount volumes to make diagnostics work.

For source builds, see the project README. For deployment limits, see [SAFETY.md](SAFETY.md).

Status reads use the native `SettingsRoot` resolver. A real `/var` directory or the exact owned `/var -> /fs/sda1` alias is supported. Other aliases, nested links and untrusted/replaced state directories fail with PM025/PM003 instead of being reported absent. The printed marker labels stay under `/var/opt/nbtpm`; file access uses the checked physical path. No directories or markers are created by status collection.
