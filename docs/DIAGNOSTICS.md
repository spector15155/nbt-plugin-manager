# Diagnostics

`nbtpm-inspect` is a standalone QNX ARMv7LE executable. It reads files and prints results; it does not load into HMI, install packages, remount volumes, or control processes.

The diagnostic ZIP contains this executable, documentation, and `SHA256SUMS`. It is not a BMW USB update and does not run automatically from USB.

## Commands

If running on a HU, use an existing SSH connection and place the executable in RAM, for example `/dev/shmem/nbtpm-inspect`. Copying it and setting executable permissions are separate manual steps.

```sh
/dev/shmem/nbtpm-inspect status
/dev/shmem/nbtpm-inspect inventory
/dev/shmem/nbtpm-inspect fingerprint
```

| Command | Output |
| --- | --- |
| `status` | Presence of startup, pending-transaction, and mount-uncertainty markers |
| `inventory` | Plugin directory names |
| `fingerprint` | Combined SHA-256 fingerprint of HmiMain3D and both framework libraries |

Other commands are rejected. A fingerprint identifies files; it does not approve firmware compatibility. `status` reports markers without clearing them.

If paths or runtime libraries are missing, stop and report the error. Do not replace system libraries or remount volumes to make diagnostics work.

For source builds, see the project README. For deployment limits, see [SAFETY.md](SAFETY.md).
