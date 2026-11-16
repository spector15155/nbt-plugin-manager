# Store updates over Bluetooth

Status: design and read-only diagnostics. No store Bluetooth receiver, enrollment or wireless installer is shipped. ENET remains the working update path.

## Proposed connection

Use a dedicated Bluetooth Classic RFCOMM service, with its own 128-bit UUID and service name. Android downloads and verifies a kit, then transfers it to a separate HU agent. The agent owns inventory, staging, compatibility checks and the existing transaction. HMI is a client of that backend; the agent must keep working when the store screen is closed or HMI restarts.

Android provides secure `createRfcommSocketToServiceRecord(UUID)` with SDP lookup. Android 12+ requires the Bluetooth connect permission. Pairing is transport access, not permission to install. Enroll the intended phone over the existing authenticated ENET connection and pin the HU identity. Use a reviewed authenticated transport with per-phone credentials; a candidate is mutually authenticated TLS over RFCOMM streams (Android SSLEngine and an independently qualified QNX TLS implementation). Cipher/library compatibility, key storage and revocation need tests before any install endpoint is exposed. Do not invent a custom cipher or fall back to plaintext or pairing-only authorization.

Primary Android references: [connection API](https://developer.android.com/develop/connectivity/bluetooth/connect-bluetooth-devices), [BluetoothDevice](https://developer.android.com/reference/android/bluetooth/BluetoothDevice).

## What local sources establish

- `milestone-7/include/bluetooth_manager.hpp` identifies `BSS_GAP.SGBluetoothGap` version 35.0, SppUuidRegister request 0x2e and response 0x80000043. `src/bluetooth_manager.cpp` encodes the service name, two UUID strings and service type. These primitives exist; a second independent service has not been tested.
- `milestone-7/src/main.cpp` scans shared `/dev/btsppN` links and reads their initial traffic to classify Android Auto and BMW Apps. Link numbers depend on connection order. Publishing another UUID alone cannot prevent that reader from consuming a store connection.
- Incoming ServiceRequest callbacks in the current code identify an address/service but do not establish an exclusive mapping to a device node. No verified store-specific node, descriptor handoff or non-consuming ownership query has been found in these sources.
- The supplied firmware review contains HMI and framework binaries, not a complete Connectivity implementation. It cannot establish the missing ownership API or autonomous agent startup route.

Do not start a store agent that scans, opens, peeks or drains unknown btspp nodes. First prove the service-to-descriptor mapping. If the stock API cannot provide isolated ownership, the alternative is a deliberate shared-link broker with explicit routing for NBT-AAD and the store. That requires a separate change to NBT-AAD and coexistence tests; this project does not silently install such a patch.

## Initial setup

1. ENET installs a pinned agent and enrolls one phone, with credentials stored privately on both devices. Show the enrolled HU fingerprint in the phone app.
2. Start the agent explicitly outside HMI. First enable only authenticated status/inventory; verify that unrelated Bluetooth links are untouched.
3. Qualify a supervised agent lifecycle that survives HMI restart. Persistent HU-boot startup needs its own reviewed hook; none is enabled by this design or the current installer. Without it, a full HU power cycle loses the manually started service and ENET is still needed to start it again.
4. Test a bounded file transfer with installation disabled, then a pinned store update on the reviewed firmware.

## Update flow in Android

Settings > Update store selects the bundled kit or ZIP. The app shows the enrolled HU, installed kit digest, offered digest and a confirmed live status. Downloading uses the phone's internet; HU internet is unnecessary.

1. Offer the exact kit manifest, total byte count and operation ID. The HU checks its firmware, supported adapter, quota/free space and that the phone is authorized.
2. Transfer into a private inbox on the writable settings volume. Bound frame length, package size, file count and outstanding data. Offsets and chunk hashes identify already accepted data. A disconnect may resume transfer, never replay installation.
3. Verify the entire kit and all files on HU. Arbitrary scripts, executable commands, caller-supplied paths, factory plugins and unknown packages are refused. SHA-256 establishes byte identity; publisher authorization is a separate signature/pinned-catalog policy.
4. Query whether the store library is mapped. Closing its screen does not unload it. If mapped, retain the verified download and ask for a normal HMI restart. The independent agent must survive that restart. With autostart off, verify the new HMI identity and complete absence of the store mapping before mutation.
5. Acquire the existing operation lock and run the same pinned backup/publication/RO/trial rules as ENET. Bluetooth cannot reset attempts or bypass stop markers. Installation decisions and journals belong on HU, not the phone.
6. Return the durable operation result. After a disconnect, query that operation ID. Unknown completion is not permission to send commit again. A load acknowledgement is not proof that the new UI initialized; confirm a fresh UI-ready/inventory heartbeat separately.

Suggested application operations: STATUS, INVENTORY, OFFER_STORE, WRITE_CHUNK, VERIFY_TRANSFER, COMMIT_STORE and GET_OPERATION. These are protocol requirements, not currently implemented commands. Each needs a versioned bounded schema, request ID and explicit error states. Credentials/private keys and raw package payloads must not enter session logs.

## Recovery boundary

The updater must run outside the library it replaces. Preserve the previous kit and all phase records. Disconnection before commit leaves an incomplete/verified inbox, not a partially installed application. A failure during publication retains the existing stop state; do not automatically reinstall or restore from an unverified state.

Automatic crash rollback is a separate feature. It needs an independent supervisor that can distinguish HMI death from a timeout, prove that no process maps the new library, restore one exact verified backup and intervene before the next HMI plugin load. No such pre-HMI hook is qualified here. Bluetooth makes delivery convenient; it does not supply that recovery mechanism.

## Next evidence and tests

APK 0.14.44 extends Read manager logs with bounded manager/helper/interpreter metadata, the request-bound UI snapshot, and metadata for local and hu-jacinto btspp0..7. It does not open/read a Bluetooth stream, register a UUID, pair a phone or change a service. Node presence is not ownership or an idle link.

Next obtain a read-only Connectivity service/ownership API review, then qualify isolated status exchange. Test Android Auto startup/reconnect, calls, media, two phones, arbitrary connection order, sleep/wake and agent termination. Before enabling updates, test authorization failures, corrupt/oversized input, low space, Bluetooth loss at every phase, duplicate commit, HMI restart and power loss. Existing native/UI tests do not qualify any Bluetooth transport.
