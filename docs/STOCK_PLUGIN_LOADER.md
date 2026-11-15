# Stock plugin loader review

The downloaded firmware already checks several plugin errors. These checks are useful, but do not establish crash isolation or automatic recovery.

Inputs: `nbt-firmware-review-20261114-170145.zip` and `nbt-startup-review-20261115-071617.zip`, collected from the user's HU. `HmiMain3D` SHA-256: `fe770d1957fdfcd250d1f8cf7fba0e9a7c25e8c053e59f04f3274055fedda935`. Findings apply to these binaries only. Review used QNX ARM objdump locally; no firmware or plugin was executed.

## Current one-shot result and guard fix

The 17:12 log confirms successful guard arm/gate on the actual HU, followed by one correlated ErrorAck with payload `4e500100`. The pinned loader's duplicate-registration branch returns internal error 2, which this handler maps to ErrorAck 1/detail 0 before the start call. A manifest with `autoStart=no` can already have a registry entry. The simple PluginLoad route therefore cannot start such an entry by loading it again. See [REGISTERED_PLUGIN_START.md](REGISTERED_PLUGIN_START.md) for the exact control flow and pending state snapshot. No unload, marker reset or retry is enabled by this finding.

The 16:41 log on APK 0.14.30 reaches the guard but `arm` fails with PM016 before any trial or HMI arm is written. The old lock was `/dev/shmem/nbtpm.lock`. QNX 6.5's [RAM-filesystem documentation](https://www.qnx.com/developers/docs/6.5.0SP1.update/com.qnx.doc.neutrino_user_guide/fsystems.html) excludes file locking; Linux temporary-tree tests did not reproduce that platform restriction. The old composite error cannot distinguish type, metadata and fcntl failures.

Guard and CLI now share `OperationLock` on `operation.lock` in the checked physical settings root. It requires a private, empty, single-link regular file and a writable settings volume, uses nonblocking record locking, pins identity and keeps the inode rather than unlinking it. Failure blocks the operation with path/phase/errno, never bypasses locking or falls back to RAM. The guard advertises `NBTPM-GUARD-2 settings-operation-lock`; Android refuses the older protocol before arm creation.

The updated RAM permission helper reports mount and lock diagnostics without creating or acquiring a lock. An absent arm in an otherwise unlatched installed layout is `permission_missing`, not a PM003 exception or startup approval. Private state, USB stop and read-only-volume refusals remain enforced. The new guard and manager are bundled as 0.1.2-dev; the PluginApp library is unchanged. Real-HU validation of this lock path is pending.

`nbt-session-20261115-132250.log.txt` (APK 0.14.27) supplies the actual alias bytes: `readlink_result=9 errno=0 bytes_hex=2f66732f7364613100`. That is the approved `/fs/sda1` target plus one counted NUL. The resolver now accepts exactly either eight path bytes or those nine bytes, without following any additional alias or accepting other targets/trailing data. Tests inject the observed result into the real resolver and verify the physical state path, malformed-target rejection and failure errno. The log confirms zero DSI registrations/load requests and completed RAM cleanup; it does not confirm store startup.

In `nbt-session-20261115-124541.log.txt` (APK 0.14.26), guard status failed with PM025 and no arm was written. The older Start action nevertheless sent one PluginLoad. Its reply had operation 9 and was recorded as `unexpected_payload`. This is not evidence that NpmManager initialized. The current compiled profile list contains the supplied HU fingerprint; this code update adds no profile and does not qualify UI startup or recovery.

APK 0.14.27 requires a successful installed-guard status before uploading the load helper. The native sender also checks permission immediately before send: the private unexpired arm, matching boot checkpoint, firmware profile, installed manifest/library hashes, trial identity and stop markers. It sends no PluginLoad on denial, never rearms, and leaves arm consumption to the HMI constructor gate. A timeout exits without a retry; unregister is submitted only from the DSI callback thread. Server cleanup after a timeout remains unconfirmed.

The same pinned RAM helper has a separate `permission-check` mode. It runs before vendor-library loading or DSI attachment and performs no persistent writes. Android exposes it as **Check start permission**. PM025 includes the readlink return value, errno and bounded target bytes. The older installed guard need not be replaced to run this diagnostic; allowing a trial with the fixed resolver requires replacing the installed guard and library too.

The pinned PluginLoad proxy at `0x022df650` delegates operations 9 and 10 to the generic decoder at `0x02191bdc`. Operation 9 reads a UInt16 handle (`0x021962cc`), a UByte error (`0x02195d84`) and up to 20 detail bytes (`0x02195fa4`). Writer `0x021935d4` emits the same handle/error layout. The parser requires the current endpoints, fixed big-endian handle `0x4e50` and exact body length; it reports ErrorAck separately from ResultAck and logs at most 32 correlated payload bytes. Generic Error operation 15 is also a failure. The 12:45 log did not capture the body. The 17:12 log does: its exact response matches the duplicate-registration branch reviewed above. Synthetic tests alone did not supply that live evidence.

## Confirmed control flow

Addresses below are ELF virtual addresses, not live ASLR addresses. Function names are inferred from referenced strings unless exported.

| Path | Evidence | Handling |
| --- | --- | --- |
| Manifest parsing, `0x024f5340` | XML load failure, missing `<plugin>`, empty name, missing UI description or library field | Logs the error and returns failure. This does not prove the XML parser handles every malformed input. |
| Optional permission callback, `0x024f5658` | Calls a supplied callback and checks its Boolean result; false leads to `Error: Plugin is not allowed` | A policy hook exists. This alone proves neither signatures nor a persistent crash blacklist. |
| Dynamic library load, `0x024f5db4` | Checks `DynamicLibrary::isLoaded()`, then the result of `DynamicLibrary::load()` | Load failure produces `Error: Unable to load dynamic link library` and returns failure. `libCoreFramework.A.so` implements the wrapper at `0x132d8` as a direct `dlopen` call with flags `0x202`, followed by a null-handle check. |
| Entry lookup, `0x024f5ed8` | Looks up `pluginAppInfo`; checks the result and words at offsets 16 and 20 | Missing entry or null create/destroy pointers produce an error and return failure. The inspected sequence does not validate arbitrary pointer targets or the complete plugin ABI. |
| Factory call, `0x024f3ce4` | Calls the entry's create pointer in the HMI process; checks the returned object for null | Null instance follows an error path. The plugin executes before this result can be checked. |
| Start, `0x024f3a04` | Calls the instance's virtual start method; checks its Boolean result | False produces `ManagedPluginApp: start failed`, restores the managed state and returns false. |
| `bmw::PluginApp::init()`, library address `0x5094` | Direct virtual call to `onInit()` at vtable offset 88 | No local timeout, signal boundary or process isolation surrounds this call. |

The reviewed loader cleanup paths call `__cxa_end_cleanup`; these are unwind cleanup paths, not evidence of catching and safely ignoring every C++ exception.

## What remains unproven

- A valid ELF with non-null entry pointers can still crash, corrupt memory, block a thread or fail in a library constructor. A successful load or start return cannot certify its later behavior.
- No persistent per-plugin crash counter, quarantine decision before the next scan, automatic rollback, or surviving SSH recovery path has been established in the reviewed path.
- Signal imports alone do not prove protection: two `_setjmp` sites are in PNG read/write paths. The located `sigaction` site installs signal 17 (QNX `SIGUSR2`), not a demonstrated plugin `SIGSEGV` boundary.
- The first archive contains three files, not the whole HU. The November 15 archive adds `libhmiplugin.so` and `starter.cfg`; findings are below. The `DynamicLibrary` wrapper was located in `libCoreFramework.A.so` and inspected. This report does not claim that recovery is absent everywhere on the HU.

## Stock supervision follow-up (2026-11-14)

The HU does have stock supervision. In this exact `HmiMain3D`, exported `CSvcPlatformDSI::onWatchdogTimer()` occupies `0x024d8650..0x024d8800`. At `0x024d86f4` it calls the veneer at `0x025a0108`, whose literal target is `0x00211990`, the imported `bio_probe_beat`. The same binary imports `bio_probe_create` and contains `HBWATCHDOG2`, `SvcDSI watchdog`, probe-creation and heartbeat-failure messages. This confirms a heartbeat path; it does not identify a per-plugin crash blacklist or the supervisor's configured recovery policy on this HU.

A broader string/symbol review also found camera video watchdogs and two kinds of quarantine. `CHmiStateTree` quarantine concerns state-tree node lifecycle; `CRemoteHmiIds` quarantine concerns UI containers waiting for disposal. The A4A blacklisting service concerns connected gadgets and Bluetooth/Wi-Fi identities. These are not evidence of native library crash quarantine.

Public primary evidence agrees with stock supervision but does not establish selective native-plugin recovery:

- [NBT-AAD issue 84](https://github.com/Sq00ky/Supra-iDrive6-Android-Auto/issues/84): a vehicle owner reports recurring resets during Android Auto autostart and watchdog activity against a media process. This concerns the daemon/media interaction, not a controlled native PluginApp crash test. It demonstrates that a reboot need not remove the triggering condition.
- [NBT-AAD's boot guard](https://github.com/Sq00ky/Supra-iDrive6-Android-Auto/blob/main/milestone-7/rhmiapp/boot_guard.hpp) and the local `rhmiapp/nbt_aad_app.cpp` implement their own persistent autostart counter. This guards daemon autostart, not arbitrary failures during initial loading of `libNbtAad.so`.
- [Legacy loader notes](https://github.com/Sq00ky/Supra-iDrive6-Android-Auto/blob/main/milestone-7/plugin/plugin_abi.hpp) describe compiler-string checks, required pointers and start/stop error states in `libhmiplugin.so`. They describe the separate `hmiplugins/*.xml` framework and a previously examined firmware; they are not fresh verification of this HU's PluginApp loader or a sandbox guarantee.
- [QNX 6.5 dlopen documentation](https://www.qnx.com/developers/docs/6.5.0SP1.update/com.qnx.doc.neutrino_lib_ref/d/dlopen.html) specifies loading into the calling process. The inspected PluginApp factory and callbacks are direct calls in HMI, not a separate protected process per plugin.

The three-file export did not contain the stock watchdog/supervisor executable, startup configuration or this HU's `libhmiplugin.so`. The November 15 export supplies the latter two; watchdog escalation and any startup fallback still require qualification. Do not deliberately provoke a failure on the sole HU.

The manager should reuse stock supervision and add package-level records, rollback and selective disabling where the stock system does not provide it. Its present one-shot trial policy is a project lab restriction, not a BMW requirement or evidence of automatic fault detection.

## Manual-start follow-up

The generated manager manifest and Android bundled `manager.zip` already specify `<autoStart>no</autoStart>`. This flag must not be confused with the Android Auto daemon's separate autostart checkbox.

In this HMI, `0x024f3710` parses `config/autoStart`, accepting `true` or `yes`. Manifest parsing stores the result at managed-object offset 108 (`0x024f565c`). The autostart loop at `0x024f1494` checks that byte at `0x024f14c0` and skips `0x024f1400` when it is zero. The latter routine calls library initialization (`0x024f1428`), instance creation (`0x024f143c`) and start (`0x024f144c`) in order. Thus the reviewed automatic-start path respects `no` before entering the library-load chain; it is not merely a request to hide the page.

Another caller reaches the same start routine at `0x0025ff4c` through veneer `0x0060b338`. Its enclosing routine `0x0025f918..0x0026012c` references `CDevHMIControl.cpp`, `onPluginLoad_startResultAck`, `Loading plug-in`, `Starting plug-in` and `Plug-in loaded successfully`. It builds a `/Plugins/... .manifest` path, invokes the manager load path and starts the resulting managed object. This establishes a stock explicit load/start control path while HMI is running. Its transport, request schema, permissions and safe invocation from Android remain unqualified; the routine is not itself a shell command. It does not establish that clicking an iDrive menu entry can start an app whose autostart is off. Static branch review does not prove that no other subsystem can request an app, that startup requests are never restored, or that the actual loaded mapping remains absent until the manual action.

A manual trial is a useful first target mode: verify that the library remains unmapped after ordinary boot, trigger exactly one explicit startup request without enabling persistent autostart, and qualify the next boot with no request replay. Keep the existing firmware/startup gates closed until that route is reviewed. Reboot alone cannot undo persistent file changes made by a plugin operation.

### Request decoder findings

These findings describe the same pinned HMI binary. They are not an approved command or a working sender.

| Field | Evidence |
| --- | --- |
| Service | `CStbHMIControl` constructor at `0x024ad8b0` supplies FBlock `0xCF`. Its initialization registers `PluginLoad` as function `0xC32` at `0x024ac578..0x024ac584`. |
| Operation | Decoder at `0x024a646c` accepts operation `6` (StartResultAck); operation `7` has a separate abort path. |
| Arguments | Operation 6 reads a UInt16 sender handle, a tagged string of at most 255 characters, then a byte restricted to `0..1`. It checks the end of the message before dispatching. |
| Plugin name | The tagged-string reader at `0x021a157c` supports tag `2` followed by NUL-terminated UTF-8. The intended client must fix the name to `NpmManager`. |
| Location | The handler selects one of two plugin roots. The proposed store request uses location `0` (RO), matching the installed manager path. |
| Reply | Proxy decoder at `0x022df650` accepts operation `0xD` (ResultAck), reads a UInt16 handle and a result byte, then checks the message end. The handler emits result `0` on success. |

The first export only exposed an imported UInt16 reader. The follow-up below verifies its big-endian implementation. The live HMI address/instance, service discovery, DSI transport ABI and access policy still require qualification. Do not guess a destination or broadcast a load request. Existing Android SSH access does not establish permission to call this service.

The next startup export includes fixed candidates for `libhmicom.so`, `libsys_dsi_colibry.cpp-ne.so.8` and `libimp_sys_most_base_nbt.so.11`, plus process and directory information. Missing files are reported rather than followed through arbitrary references. No request is sent by that export.

A sender must discover the exact service, allow only this plugin and location, correlate the reply handle, stop on network changes and distinguish a timeout from a confirmed refusal. It must not retry an uncertain request, replay it after reconnect/boot, change `autoStart`, or expose arbitrary FBlock/function/payload inputs. A success acknowledgement alone cannot establish UI health or recovery. Native construction also requires an approved firmware profile and private one-shot permission.

## Startup export follow-up (2026-11-15)

The startup archive is complete (`archive_complete=true`), with four captured files and fourteen unavailable candidates. All exported hashes match its manifest. This checks internal integrity, not publisher authenticity. Missing optional candidates are not evidence of a damaged ZIP.

| Captured file | SHA-256 |
| --- | --- |
| `libhmiplugin.so` | `970b90a02fc818ed1f061f3fd49d9d28e90cc1b5c7599627e9cdb52f20a89137` |
| `libhmicom.so` | `6ca9f5c1bb4b975d032947510da1b1ab4fffc3baeb3ca13e4d7d808ab29de2e4` |
| `libsys_dsi_colibry.cpp-ne.so.8` | `adec5e17c4f4f4826de2eeee2aa2f3c5bf27de7e8edc3e107b79fa2ca6a88c10` |
| Redacted `starter.cfg` | `14e4dd9120f8afce52e126537df7a466161b01caeef04a7f69c9bcf9fa887cbe` |

### Actual supervisor configuration

The HMI process entry names `/opt/hmi/bin/zipped/HmiMain3D`, configures `-c=DSI,MOSTSubSystem`, and sets `OnTerminate=IGNORE_ALL`, `MaxProcessRestarts=0`, `FinalAction=IGNORE` and `Shutdown=IGNORE`. These are the configuration values, not a runtime test of the starter's policy interpreter. This entry cannot be cited as evidence that starter will relaunch HMI or quarantine a failed plugin. Other supervisors may still act.

The process snapshot shows `/bin/watchdog5-omap -s smon=HBWATCHDOG2 -p v850channel=/dev/ipc/ipc26,v850cycle=8000`, matching the starter configuration. The binary was absent from the previous guessed paths; it was not collected from `/bin` in this archive. The `8000` argument is recorded without inferring a reset deadline or escalation policy from it.

HMI's memory snapshot lists `libNbtAad.so`; no complete `libNpmManager.so` name was found. This is one bounded, non-atomic snapshot with shortened library names. It does not establish a boot guarantee or prove that the manager was never mapped.

### Legacy plugin framework

This exact `libhmiplugin.so` exports `PluginFramework::LibraryCheck::isValid` at `0x0001e6e0`. Its sixteen bytes decode to push, `mov r0,#1`, frame setup and return. It always returns true; it is not a signature or safety check. `DynamicLibraryPluginProxy::loadInternal` at `0x0001e3ec` calls that check before using library-load and entry-lookup results.

`MakeUnusableCommand::run` at `0x00024b9c` waits for usage to finish, checks state, then invokes stop/unload. It operates on an existing proxy object; this is not evidence of a persistent blacklist that survives a crash or reboot. This is the legacy plugin framework, separate from the PluginApp manager under review.

### DSI client boundary

The collected DSI library has the expected connection, client, notification and stream symbols. `CDSIClient`'s constructor at `0x0002c714` initializes its channel at `+0x130`, TCP member at `+0x138` and IPC descriptor at `+0x140`. The library's `handleDataResponse` at `0x0002c2bc` dispatches through vtable offset `0x1c`. Its exported client vtable at `0x00048458` has size `0x28`: two ABI header words and eight function slots. A future adapter must preserve the header and exact table size; copying 32 slots from this export would read beyond the table. These static observations do not qualify a live client or every object size/callback contract.

`libhmicom.so` still imports `readUInt16` and `writeUInt16`; it does not define them. Its dependencies include `libhmibase.so`, present in the directory inventory but not selected by APK 0.14.10. The inventory also identifies the actual MOST library as `libimp_sys_most_base_nbt.cpp-ne.so.17`, rather than the earlier `.so.11` candidate. APK 0.14.11 selects these exact files and the observed watchdog path. Request integer encoding, current MOST marshalling, live service discovery and permission checks remain pending; no manual load command has been sent.

### Second export and subscription-only adapter

`nbt-startup-review-20261115-073346.zip` supplies both missing libraries; its exported hashes match. `libhmibase.so` SHA-256 is `14d7681c9aa012d91c6ae5192c1dbbdb0b2c1f293f38382383d9ebe485503bfa`. `readUInt16` at `0x0003a77c` reads two bytes and combines `byte[0]<<8 | byte[1]`; `writeUInt16` at `0x0003a8ac` stores the high byte first. This establishes big-endian in the HMI payload, separately from the little-endian DSI envelope.

The actual MOST library's SHA-256 is `63f534151854b50e9a8fd4cdd19f4d8837828d6c9a15ee9097dc97d609f3bc8f`. Its response decoder at `0x0012d984` identifies communication state, registry and device ID as attributes `C0000000`, `C0000001` and `C0000002`. Registry decoding at `0x0012d630` uses a count followed by entries of two UInt16 values. This agrees with the workspace reference's 4.5 interface; the independent implementation does not import that project's code or runtime files.

The DSI constructor at `0x0003d23c` wraps an externally supplied buffer, placing its extent at `+4`, data pointer at `+16` and initial cursor **16** at `+12`. This representation differs from the live IPC receive path; it must not be assumed for every callback. The UInt32/UInt16 readers at `0x00028c24` and `0x00028c94` check the allocated extent, not necessarily the bytes actually received. `DSI::toString(ResultType)` at `0x0003dd34` identifies `0x202` as `RESULT_DATA_OK`.

The 08:39 session confirms dynamic loading, client construction, DSI attachment and the notification path. The first device-ID update had result type `0x202`, no stream error, capacity **128** and cursor **0**. The old adapter rejected it using the wrong constructor model. In `CDSIIStream::receive` at `0x0003b29c`, the result header is read separately at `+0x40`; `0x0003b4cc` stores the payload length at `+8`. `setCapacity` at `0x0003d00c` grows the allocation (minimum 128), while `reset` at `0x0003d0cc` resets cursor and used length to zero. Thus this owned IPC representation has capacity at `+4`, actual received payload length at `+8`, cursor `0` at `+12` and a payload-only pointer at `+16`.

Android 0.14.16 pins the corrected native adapter. It decodes only the observed IPC representation, checking `used <= capacity`, bounded capacity/length, result type, zero error and zero cursor. It does not treat allocator padding as payload or guess a fallback for the borrowed-buffer constructor. The version-2 result frame distinguishes `last_capacity` from `last_size` (actual payload bytes). Rejected, bounded attribute payloads include at most 32 prefix bytes on stderr for further diagnosis; no bytes are read when stream metadata fails validation.

Connection completion paths call client vtable slot 3 (`connectViaMessagePassing`, `finalizeOnTcp` and `finalizeConnectRequestIPC`); `detachInterface` calls slot 4, and `handleDataResponse` calls slot 7. The adapter preserves both ABI header words and all eight slots and replaces only those three callbacks.

`src/manual_protocol.hpp` implements only the fixed `NpmManager`/RO load payload and a correlated final-reply parser, plus bounded attribute/registry decoders. Host tests cover the actual IPC field offsets, capacity 128 with a two-byte payload, padding exclusion, unsupported cursors, oversized lengths, all 65,536 handles, byte order, fixed name/location, truncated/oversized registries, broadcast rejection, duplicates and unrelated/malformed replies. This codec does not send a request or confer startup permission.

`src/manual_discovery.cpp` is a separate experimental executable, built with `make build/lab/nbtpm-manual-discovery`. It pins the DSI and MOST binaries, creates a DSI client and subscribes only to the three attributes. It has no output-stream/request sender, MOST client/controller registration, plugin loader, engine, guard or file-write path. Its process timeout starts before hashing/loading and terminates the helper after about twenty seconds. Runtime callbacks and dependency availability still need target qualification; a normal process exit is not evidence that plugin startup or recovery works.

Android 0.14.12 explicitly stages this pinned dynamic diagnostic in private RAM names, verifies readback, runs `discover` once and exports its structured result through the session log. It does not start this check automatically. Unknown remote completion or a changed connection suppresses RAM cleanup and any retry. No launcher has been enabled and the native HMI approval list is unchanged. Watchdog collection was refused because `/bin` or the candidate is a symlink; this is recorded without following it and does not block the service-discovery check.

The 08:27 session on November 15 confirms that the pinned discovery executable ran on `hu-omap`, checked both library hashes and exited with confirmed RAM cleanup. It stopped at `dlopen` with `Library cannot be found`; no client constructors, DSI attachment, subscriptions or plugin-load requests were reached. Android 0.14.15 adds the fixed system-library search path for this process and stderr loader tracing. The log does not yet qualify the live DSI adapter or identify a specific missing dependency.

### Successful live discovery (2026-11-15 08:54 UTC)

`nbt-session-20261115-085428.log.txt`, APK 0.14.16, reports a complete version-2 discovery frame from the pinned probe `6df61c64eff0da75aa46e798b8662abae027f8f27f1cd82586df2e103aea184f`. DSI attached, all three attributes were decoded and RAM cleanup was confirmed. The snapshot contains local MOST device `0x2000`, raw communication state `1`, a 440-byte registry payload in a 512-byte buffer, and one HMIControl candidate: address `0x201B`, instance `1` (FBlock `0xCF`). This address is an observation, not a configuration constant; discover it afresh for each connection.

The report explicitly records zero plugin-load requests and `startup_approved=0`. It qualifies the subscribe-only discovery path on this library pair and this HU, not the send path, permission to invoke `PluginLoad`, PluginApp construction, UI health or recovery after reboot. No firmware approval entry is added.

Keep communication state `1` as a raw observed value. `CHBDeviceBase::onMostCommunicationState` at `0x0008aa6c` selects its notification path when the value equals `1`. `CHBMOSTClientImpl::isCommunicationOk` at `0x00109a54` compares two private fields to `1` and `2`; that sequence alone does not prove that the raw `C0000000` attribute must equal `2`. Map both fields before using them as a command-readiness gate. Discovery completion is independent of that future gate.

Do not turn this discovery result into an automatic load, reuse its address after reconnect, or infer constructor/recovery approval from it.

### Outgoing DSI check (APK 0.14.17 and 0.14.18)

`PluginLoad/GetInterface` is not a qualified metadata query. The pinned HMI decoder at `0x024a646c` accepts only operations 6 and 7; other operations reach the error path at `0x024a659c`. In the MOST library, the default `CHBFunctionHandler::onGetInterface` at `0x0009d17c` branches to the same unsupported-operation routine as the other default handlers. These are separate layers, not proof of an implemented loader-interface response. The HMI's exported `CHMIVersionInfo` vtable at `0x039de2b0` points to a getter decoder at `0x024a9654`: operation 1, a byte argument and an end check, followed by virtual dispatch to the response writer at `0x024a9940`. Its request/reply transport is not yet enabled or qualified.

Before sending any MOST message, the separate `nbtpm-manual-registration` build checks the outgoing DSI path. It uses the same pinned library pair, callback ABI, fresh attribute discovery and process deadline. Its only outgoing service requests are `0xF` (fixed `NbtPmTransportCheck` trace label) and `0x10` (unregister this registration). The existing subscription-only APK asset is retained unchanged. Neither variant is part of the default production or lab bundle.

Evidence in the pinned MOST library: `registerMOSTClientExt` at `0x00125f94` constructs request F; `fromDSI` dispatches F through `0x0012cd38` to a string decoder. `CDSIOStream::write(CHBString)` at `0x0012e4e4` writes a UInt32 byte count including NUL and the bytes, without trailing string padding. Response `0x80000000` at `0x0012dab0` decodes UInt32 client ID and UInt16 device address. `unregisterMOSTClientExt` at `0x00125f1c` builds request `0x10` with zero payload and uses its argument as the registration sequence, not as a client-ID payload. No unregister acknowledgement has been established.

The DSI stream request constructor at `0x0003c104` accepts an explicit sequence. The pinned `setNotification` at `0x0002bd5c` establishes the client channel/party offsets and the constructor/send/destructor calling pattern. The helper uses request type `0x100`, command 7, a private fixed sequence `0x4e504d31` and an aligned 0x200-byte stream buffer. It checks stream error and actual written length before sending. In APK 0.14.18, direct registration replies require ID `0x80000000`, the matching sequence, `RESULT_OK` (`0x200`), cursor zero, bounded actual received bytes and exactly six payload bytes. Attribute replies separately require `RESULT_DATA_OK` (`0x202`). Refusal, unexpected replies, send failures and timeout cannot produce success. Accepted registration is followed once by unregister submission with the same sequence and empty payload; this is not confirmation of removal.

`nbt-session-20261115-093654.log.txt` confirms fresh discovery, request F submission (`send_rc=0`) and its direct reply: sequence `1313885489`, type `512`, capacity `128`, used `6`, cursor `0`, error `0`. The old helper reused the attribute decoder and refused type `0x200` before decoding the body. Consequently client acceptance is unknown, `registered_client=4294967295` is only its default value, and no unregister was submitted. Temporary RAM files were removed. The current HMIControl candidate was `0x2023`/instance 1, differing from the earlier `0x201B` snapshot; neither address is a stored command destination.

The pinned DSI `toString(ResultType)` at `0x0003dd34` confirms `0x200=RESULT_OK` and `0x202=RESULT_DATA_OK`. APK 0.14.18 fixes only the direct registration decoder. Host regression tests use the observed metadata with explicitly synthetic payloads (the live payload was not logged), exercise the actual callback through unregister submission, and reject wrong types, sequence, cursor, length, capacity and stream errors. The original Android failure frame remains a failure fixture.

`nbt-session-20261115-094922.log.txt` on APK 0.14.18 confirms `status=complete` with the same pinned probe `9824b0afcaad2c1ea9ce2c010979c360583826a12c50011672fb699d778a3a10`. Request F and its correlated RESULT_OK reply succeeded. The decoded client ID is `93`; its assigned device address is `8285` (`0x205D`). Request `0x10` used the same sequence with an empty payload and returned `send_rc=0`. Private RAM cleanup was confirmed. This establishes registration acceptance and unregister submission on this HU/library pair; it does not establish server removal or any MOST message round trip.

The device-ID attribute is still `8192` (`0x2000`), while HMIControl is `8227` (`0x2023`)/instance 1. Preserve these separately from the assigned client address. A future sender must qualify its source-address/routing contract using the current registration response, not substitute the attribute or synthesize an address from the client ID. Neither this client ID nor either endpoint may be reused after reconnect. The successful frame is retained in the Android parser fixtures and tested with the assigned client address distinct from the attribute. No plugin load was requested and native firmware approval remains unchanged.

Registration modifies temporary server state. It is not a read-only collector or a guarantee against vendor-library/server faults. No MOST message, device/controller registration, communication-control change, PluginLoad, autostart change or firmware approval is sent. Android stages only the pinned helper and exports its result; it does not retry after uncertain completion.

### HMIVersionInfo getter (offline, 2026-11-15)

The same pinned `HmiMain3D` identifies the non-activating getter. `CStbHMIControl`'s constructor at `0x024ad8b0` passes FBlock `0xCF`. The `CHMIVersionInfo` constructors at `0x024a5f68` and `0x024a5fa8` load the vtable through the single GOT slot `0x039edf24` and run on the member at `this+0x4C4`. The registration call at `0x024ac26c` binds that member to function `0xC04` with flag `0`, the same flag used for `PluginLoad` `0xC32`. This is the function id for this binary. It is not a stored command and it does not select the live address or instance.

Vtable `0x039de2b0` places the request decoder at slot 6 (`0x024a9654`) and the response writer at slot 15 (`0x024a9940`, offset 60). The decoder reads the UInt16 at message offset 0 and the operation at offset 8. Only operation `1` continues. Any other operation reports error `0xB`. Helper `0x02190f3c` reads one UByte in `0..255` into the caller's output, then a second UByte. The second byte must be `0`; otherwise the decoder reports error `0xF`. The matching writer `0x02190fdc` emits that same pair: the value, then `0x00`. The following end check reports error `0xA` when unread bytes remain. The only payload that passes the decoder and selects the string reply is therefore `00 00`. A nonzero first byte also passes the decoder. The writer then sends Status immediately and does not walk the string list. The first route probe sends `01 00` for that reason.

On success the decoder calls the writer with that value and the UInt16 from message offset 0. The writer opens operation `0xC` (Status). Value `0` then writes the strings at `this+48`, using the count at `this+44` and the existing tagged-string writer with a 200-byte limit. A nonzero value sends Status with the byte pair and no strings. The proxy decoder at `0x022e4094` accepts Status the same way and accepts operation `0xF` as the error status. The version writer's send uses mode 0 of `0x021933c0`, which stores that echoed UInt16 at internal message offset 2 before the transport virtual call.

That UInt16 is the first field of the service stream, not the MOST tag. Parser `0x0219c064` reads a big-endian UInt16 into message offset 0, a second UInt16 into offset 2, two bytes, then one UInt16 whose low four bits are the operation and whose upper twelve bits are the function id, then one more byte. Writer `0x0219bf5c` emits the same order. For this getter the packed word is `0xC041`. The DSI handler at `0x024d90e4` takes that first halfword from the big-endian value at frame offset 4. When the marker at frame offset 11 is `0x12`, the same halfword is the address passed to listener registration. The echoed value is therefore that device address. The MOST tag for a plain device-address target remains 0 and is not this field.

`DSIWriteMessageType` at `0x0012e420` and `DSIWriteMessageHeaderType` at `0x0012e284` confirm the little-endian envelope: transmission type, variant, then destination, source, FBlock, instance, function, operation, three pad bytes, tag, and the payload. `requestProcessMessage` at `0x00125e98` is DSI request `0x2` with the client id and that message. `informationProcessMessage` at `0x0010c1b8` uses variant tag `2` for a received message. `isTransmissionStatus` at `0x00121d0c` requires that tag and a variant value from 4 through 9. `isCtrlMsg` is true for transmission types 0 and 4. `isAsyncMsg` is true for types 1, 2 and 3. Segmented receive traffic is transmission type 1 with values 19 through 21.

The vendor send path uses the other variant. `CHBFunctionBase`'s constructor at `0x00095fa8` stores transmission type 0 and TX control 0. `sendMessage` at `0x00095634` copies those fields into the message and forces variant tag 1. `setUseAsynchChannel(bool)` writes that boolean into the type field and 0 into TX control, so the async setting is type 1. No caller in this library enables it, and the HMI getter does not read the transmission type. The default non-async send is therefore type 0, variant tag 1 and variant value 0. A Get must not reuse the receive-side tag 2. `notificationGet` builds a different message, function id 1 with operation `0xC`, and is not the `0xC04` request.

Destination and source are fixed by these helpers. `getDeviceId` at `0x0011fab0` returns the low 16 bits of the target, and `notificationGet` stores that as the destination. `getOwnDeviceId` at `0x0008a5c4` reads the UInt16 at offset 38 of the object stored at `CHBDeviceBase+148`. The device constructor at `0x0008f448` stores its `CHBMOSTClientImpl` argument there. `responseMOSTClient` at `0x0010acb4` writes the registration reply's device address to `CHBMOSTClientImpl+38`, stores the client id at offset 280, and then subscribes to attribute `0xC0000000`. The source address is therefore the address assigned at registration. It is not the device-id attribute and not the client id.

`getReturnAdressId` at `0x0008b33c` returns `target >> 16` unless the low 16 bits are an external address, in which case it returns the low 16 bits of the registration client id at `CHBMOSTClientImpl+280`. `isExtMostAddress` at `0x00121dc8` is false for 0, true when the high nibble is 0, true for `0xFFFF`, and false otherwise. The observed HMIControl addresses `0x201B` and `0x2023` are not external. A target whose high half is 0 therefore produces tag 0, which is also the value `sendMessage` leaves from the zeroed `MessageType` constructor. That is the vendor MOST tag for a plain device address. It is still a different field from the service-layer UInt16 echoed at internal offset 2. A reply whose MOST tag is 0 is not by itself correlation.

`componentConnected` at `0x0010cf48` subscribes to information `0x80000001` through `0x80000007`, then attributes `0xC0000002` and `0xC0000003`, and `0xC0000001` when the member at offset 120 is present. A Status arrives as information `0x80000001`. The current registration helper does not subscribe to it, so it cannot observe this reply. The post-registration `0xC0000000` subscription is also absent from that helper.

`isCommunicationOk` at `0x00109a54` reads the `CDSYSMOSTServerProxy` stored at `CHBMOSTClientImpl+28`. `CDSYSMOSTServerClientBase::C2` at `0x00129844` stores the proxy returned by `createProxy` at that offset. `processEvent` at `0x00126afc` stores the `0xC0000000` payload word at proxy offset 128. The same `RESULT_DATA_OK` path (`0x202`) then calls imported `setStates` with data-state `2`. Offset 160 is the `DataStateType` the proxy constructor passes to `CHBRegisterProxyBase`. The required pair is therefore communication-state word `1` and data-state `2` from that update. The observed attribute value `1` is the first word. The discovery helper does not apply this proxy update, so the stored value alone does not show that `setStates` ran.

`CDSYSMOSTServerStub::informationProcessMessage` sends information `0x80000001` only after its subscriber lookup returns a listener. With no listener it returns without a message. `CDSIClient::setNotification` is the DSI request that records that listener: request type `0x101`, command 7, and the update id. `registerMOSTClientExt` itself registers local listeners, then sends request `0xF`; it does not put the update ids in that payload. The 11:24 log sent one Get and saw no `0x80000001` after subscribing before registration. The 11:42 log then showed `0x80000001` arriving as `RESULT_OK` (`0x200`), not attribute type `0x202`. The version helper accepts only `0x200`, correlates source, destination, function and payload, and does not log the other messages on that information. It subscribes once, after registration is accepted, and then sends one `processMessage` for function `0xC04` with payload `01 00`. It accepts one correlated Status or error and submits unregister once. It does not retry, broadcast, or send PluginLoad. The 11:51 log on APK 0.14.21 completed one such Get: Status operation `12`, source `8227`, destination `8285`, one unregister and confirmed RAM cleanup. A Status does not approve store launch. The firmware approval list is unchanged.

### Reproduce the archive review

```sh
python tools/review_startup.py ../nbt-startup-review-20261115-071617.zip --output build/startup-review.json
python tests/test_startup_review.py
```

The tool accepts a bounded fixed inventory, verifies exported hashes, reads selected XML policy fields and checks the pinned legacy `LibraryCheck` instructions. It never extracts archive paths, executes binaries, sends commands or changes the native firmware approval list. Unknown binary hashes do not inherit the pinned code finding. Missing files and unavailable facts remain explicit.

## Store admission for this HMI (2026-11-15)

The route check does not admit the store. The pinned `HmiMain3D` entry lookup at `0x024f5ed8` accepts `pluginAppInfo` only when the symbol exists and the words at offsets 16 and 20 are both non-null. It does not read the version, name or RHMI fields in that sequence. `hmi/manager.cpp` exports exactly that layout: major `1`, minor `0`, name `Plugin Manager`, vendor `NBT-PM`, RHMI `1`, then `create` and `destroy`. `onInit` remains the virtual call at offset 88, and the manager writes its init function at that slot.

Refusal before plugin code runs is still a loader failure: missing symbol, null `create` or `destroy`, a false permission callback (`Plugin is not allowed`), `dlopen` failure, or a null instance. `create` itself returns null unless the compiled profile and one-shot guard permit construction. That null return is reached only after `dlopen`, so static initialization of the library still runs inside HMI. `onInit` then calls `PluginApp::onInit()` directly, with no timeout or separate process. A false start result restores the managed state; it does not undo a crash inside the call.

`docs/SAFETY.md` records the bench checklist. Binary fingerprints and vtable layout are recorded, but independent recovery while HMI is down, power loss and a real init failure have not been run. The current trial profile and manual sender do not establish those properties.

## Consequence for this project

Use the stock error handling for ordinary loader refusals. Keep package validation, firmware qualification and independent recovery for failures after plugin code starts. Do not test crash recovery by deliberately crashing this sole HU. This review does not establish a safe startup trial; the next check diagnoses permission without sending PluginLoad.
