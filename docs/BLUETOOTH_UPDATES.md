# Bluetooth companion

APK 0.14.46 adds an experimental RAM-only HU agent and a phone catalog. QNX compilation and native/Java TLS tests pass. Bluetooth registration, link ownership, throughput and updates have not been tested on this HU.

## Start a debug session

1. Android Auto may stay connected. Keep the vehicle parked with stable power. Stop Android Auto only when a store install has previously run out of memory.
2. In phone Settings, open ENET setup and connect SSH as before.
3. Press **Start temporary Bluetooth agent**. The app transfers its pinned agent and the phone's public certificate to HU RAM, verifies the bytes and starts one 20-minute lease.
4. Return to the catalog, select the paired HU and connect Bluetooth. The first connection must begin within two minutes of service registration.
5. Refresh HU inventory. Export the session log after testing.

There is no boot hook or autostart. A HU restart loses the agent; ENET is needed to start another session. The phone's private key stays in AndroidKeyStore. A fresh HU key is created in memory for each lease; its public certificate is pinned over authenticated ENET SSH. No private key is written to HU storage.

## Standalone transport restriction

The fixed service is `NbtStoreDebug`, UUID `f861b20a-c7b1-4cf3-8908-59b049a1b8d0`. It uses `BSS_GAP.SGBluetoothGap` 35.0.

NBT-AAD holds the one phone-opened `/dev/btspp0` stream for its session. This agent leaves that node alone. The phone listens as `NbtStoreDebug`. The car then dials that service through `BtCtrl` / `nbtstore`, and the agent opens `/dev/nbtstore` when it appears. A phone-opened node is still accepted when it is new for this lease. Nodes already held at start, and GAP traffic for other services, do not end the lease. The agent never peeks at an unknown stream.

This is controlled debug correlation, not proof of exclusive ownership. Calls, media, BMW Apps and other stock readers may still compete. Production coexistence needs a verified descriptor handoff or a reviewed shared-link broker. Deregistration is attempted only for this service after confirmed registration; its target behavior remains unverified.

After a phone-opened link closes, that new node must disappear before the same phone can open another. A car-opened `/dev/nbtstore` link can be dialled again while Android Auto keeps `/dev/btspp0`. There are at most eight connections per lease. Reconnect never replays a commit.

## Authentication and bounds

- Secure Android RFCOMM plus mutual TLS 1.2. The HU uses a separately built, hash-pinned Mbed TLS 3.6.7; it does not use the SDK's old OpenSSL for TLS. No plaintext or pairing-only fallback.
- Exact enrolled client certificate and HU certificate pins. Deadlines use a monotonic clock; phone cancellation closes the raw Bluetooth socket.
- Frames: 64 KiB; chunks: 32 KiB; archive: 32 MiB; expanded ZIP: 128 MiB. Flat ZIPs only, no links, scripts, extra members or caller paths.
- One agent per HU uses `bt-agent.lock` on the checked settings filesystem. Installation uses the separate existing operation lock.
- Private inboxes retain evidence. At most eight offers per session, 32 retained inboxes and 128 MiB of reserved archive data. Free space is checked before accepting another offer. There is no automatic deletion.

## Store update

Settings accepts the bundled manager kit or a local ZIP. The app sends the original archive, checks the complete transfer on HU, then asks for one explicit commit. Only the exact nine-file kit compiled into the agent is installable. Selecting another valid ZIP does not qualify that build.

The agent runs outside HMI and invokes the same embedded, pinned installer as ENET. Firmware, installed baseline, inactive store mapping, stop markers, backup, read-only remount and trial rules remain enforced. Closing the store screen does not unload its library. If it was opened, restart HMI normally and leave the store unopened before updating.

Both phone and HU save operation intent before commit. A lost response means query the same operation, never resend installation automatically. An expired lease or HU restart may require ENET diagnostics to resolve the result. A load acknowledgement is not proof of a healthy UI.

## App catalog

The phone reads stable releases from [spector15155/nbt-store-plugins](https://github.com/spector15155/nbt-store-plugins), downloads on its own Internet connection and verifies the GitHub asset size/SHA-256 and package contents. It does not rebuild an archive. HU Internet is unnecessary. No published releases means an empty catalog.

App installation, update, removal and editable autostart remain unavailable. The existing device profile still denies unsigned local packages. The native catalog validator recognizes the reviewed `aa` and `aa-tile` shapes, but does not install them: firmware binding, existing-plugin adoption, manifest normalization to `autoStart=no` and program lifecycle need supported transaction adapters. A paired or enrolled phone does not bypass these restrictions.

## Next target test

First test registration, authenticated status/inventory and stopping the agent with Android Auto left connected. Save the phone session log on success or failure. Confirm the agent log shows the car dial and `/dev/nbtstore`, and that hands-free audio still works. Only then qualify transfer and the pinned store transaction on hardware. Automatic rollback and power-loss recovery remain unqualified; this agent does not supply them.

The 0.14.45 target failure occurred before service registration: `BT006: Unrecognized process record` on the QNX `pid name` header. 0.14.46 accepts only that exact optional first header and still rejects other malformed rows. One retained agent executable blocks another bootstrap upload until a normal HU restart, bounding repeated failed-start RAM use.
