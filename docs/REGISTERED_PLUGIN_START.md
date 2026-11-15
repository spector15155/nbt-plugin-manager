# Registered PluginApp startup: 2026-11-15

Input: `nbt-session-20261115-171243.log.txt`, APK 0.14.31, and the existing exported HMI with SHA-256 `fe770d1957fdfcd250d1f8cf7fba0e9a7c25e8c053e59f04f3274055fedda935`. This review reads local files only. No firmware, plugin or request is executed.

## Observed result

Settings report writable (`readonly=0`). The installed guard advertises the new settings-lock protocol. `arm` and `gate` return success, producing `ARMED` and `TRIAL_ALLOWED`. The subsequent installed status is:

```text
trial=1 attempt=1 disabled=0 manifest=1 usb_stop=0 hmi_arm=1
```

The native permission check passes and one PluginLoad is sent. HMI replies with operation 9, payload `4e500100`: matching handle `4e50`, error byte `01`, detail byte `00`. One unregister is submitted and RAM cleanup is confirmed. There is no successful store-start acknowledgement or post-request state/mapping snapshot in this log.

## Pinned control-flow evidence

| Address | Finding |
| --- | --- |
| `0x024f2180` | App-manager load entry; `0x024f21dc` parses the supplied manifest before checking existing entries. |
| `0x024f22f0..0x024f2334` | Compares the new parsed entry with registered entries. An equality branch at `0x024f2320` reaches the duplicate path. |
| `0x024f2338`, `0x024f24e8` | Duplicate path loads the string `Found plugin already present: ` through the GOT (`0x039e7930 + 0xff727ce4 = 0x0310f614`). |
| `0x024f248c` | The duplicate path returns internal load error 2. The normal registration path returns 0 at `0x024f2498`; manifest parse failure returns 1 at `0x024f22c0`. |
| `0x0025fcdc` | PluginLoad handler calls that load entry through veneer `0x0060b4a0`, whose target is `0x024f2180`. |
| `0x0025fcf0` | Internal error 2 branches to `0x0025fd7c`, then loads response error 1 at `0x0025fdf0`. |
| `0x0025ffd0..0x0025ffd8` | Supplies detail byte 0 and calls `0x021951a0`. |
| `0x021951a0..0x02195208` | Packs that one-byte detail and calls the generic ErrorAck writer. |
| `0x021935d4..0x02193650` | Emits operation 9, sender handle, error byte and detail bytes. |

The live response matches the duplicate-registration branch. This is a firmware-specific interpretation, not a global definition of MOST error 1. It is not evidence that the native library initialized or that HMI consumed the arm.

`autoStart=no` does not guarantee absence from the app manager's registry. The current PluginLoad handler performs load, lookup, then start. It exits on a duplicate load before reaching its start call at `0x0025ff4c`. The previous plan treated a disabled autostart manifest as sufficient for a later plain PluginLoad; that assumption is not valid for an already registered entry.

## Candidate route and next evidence

The existing-entry start routine is at `0x024f1400`, called by the successful PluginLoad path through veneer `0x0060b338`. It examines the managed entry's state, performs the necessary load/init steps, and reaches the start transition at `0x024f1468`. It returns success immediately for state 5. This confirms an internal start path, not an externally callable SSH/MOST command that directly selects it.

The unload handler's stop veneer `0x0060b568` targets `0x024f1358`. That path can invoke a virtual method on the entry's object at offset 104 and runs the managed stop/cleanup routines. The removal veneer `0x0060a918` targets `0x024f1100`: it removes the pointer from the registry vector and invokes the entry's virtual destructor at `0x024f118c`. It therefore performs real object lifecycle work, not just a registry-list edit.

Preferred order for implementation: qualify a direct start request for the existing entry if a supported external route is found. Otherwise qualify a fixed NpmManager-only unload/load sequence with an observed inactive entry, a current one-shot permission and a confirmed unload reply before the load. A timeout or unknown completion must stop, not trigger a fallback or retry. Existing trial markers must not be silently refreshed or cleared. Neither route is implemented by this offline review.

The binary has a PluginUnload handler referencing `onPluginUnload_startResultAck` at string `0x02bf4564`. It looks up the entry, calls a stop path through `0x0060b568` with argument 1, then a removal path through `0x0060a918`. Thus it cannot yet be described as a harmless metadata-only removal. Only the load and unload handler names were found in this string review; that is not proof that no other start route exists.

No unload request, automatic unload/reload fallback, alternate plugin name, manifest move, guard reset or firmware change is added by this review. Before selecting a route, collect **Install > Check store > Save check report** on the existing APK. Its HMI PID/memory observations and marker states are needed to distinguish a registry entry from a mapped library and a consumed HMI arm. No fresh firmware ZIP is required.

Keep the one-shot evidence. A repeated PluginLoad against the same registration will not fix this condition. A mapped library alone also does not prove that onInit completed. The current manual-start route remains incomplete until the registered-entry lifecycle is qualified.

## Supplied check report: historical snapshot

`nbt-store-check-20261115-173303.txt` is the correct report type, but its header records collection at `2026-11-15T16:26:49.863453Z` on APK `0.14.29-dev`. That collection is also present in the previous-process history of the 17:12 session log. The export filename does not establish collection time.

This earlier snapshot matches all nine files against the older selected kit, observes the same HMI PID `262200` before and after the memory query, and has no NpmManager line in the filtered mappings. All arm/trial/attempt markers are absent. Filtered mappings do not prove absence from memory, and these observations precede the successful arm/gate and duplicate-registration response at 17:12.

Do not infer that the later trial markers disappeared, or authorize another trial from this report. Collect **Check store** again on the current APK, wait for completion, then export **Save check report**. The new report must have a `Started UTC` after `2026-11-15T17:12:21Z`; merely saving the retained snapshot again is insufficient. No repeat start, marker reset, reinstall or HU restart is required to collect it.

## Current snapshot: 18:14 UTC

`nbt-store-check-20261115-181450.txt` was collected from `18:14:04Z` to `18:14:46Z` on APK `0.14.31-dev`. All five plugin files and four diagnostic files match kit manifest `5ce4fa876be10691126ea097bc2c411e666e92ba2e06980d94f4cd1f4eee2340`. HMI PID `241720` is unchanged across this snapshot. This does not establish continuity from the earlier load request or rule out a restart between reports.

The settings markers are `boot-trial=present`, `boot-attempt=present`, `hmi-arm=present`, `hmi-attempt=absent`, `hmi-disabled=absent`; pending, uncertain-volume and bootstrap-lock markers are absent. The filtered mapping list includes `libNbtAad.so` but no `libNpmManager.so`. Manager log and status are absent. No constructor-gate acquisition or successful initialization is established. The observations are consistent with refusal before the start path; they are not proof of an inactive registry entry or absence of a mapped library.

The report does not read arm contents or its issue time. Marker presence alone cannot establish a valid 60-second permission. Do not reuse it or reset it based on this report. The final report sentence claiming that the compiled firmware gate remains closed is obsolete wording, not a measurement of the installed approval list.

No further identical check or firmware export is needed for the current investigation. The remaining work is the registered-entry lifecycle, rather than copying files or repairing the settings lock. A candidate sequence must qualify PluginUnload request/reply correlation and completion, stop on refusal or unknown completion, and handle the existing reserved trial explicitly before any fresh load permission. The current APK has no such operation.

Additional offline review confirms that the unload handler sends success at `0x0025d974` only after stop (`0x0025d924`) and registry removal/destruction (`0x0025d930`) return. A missing entry follows ErrorAck code 4 at `0x0025d904`, not success. The handler ignores the stop routine's return value, so a success reply must not be described as a separate health check. It neither changes the manifest nor repairs one-shot markers. These facts do not qualify arbitrary plugin unloads as harmless.

## Implemented explicit trial: APK 0.14.32

The separate `nbtpm-registered-start` RAM build accepts only `registered-start`. It pins this firmware fingerprint, all five reviewed store files and the installed initialization helper, not arbitrary plugins. It requires an expired, matching boot-trial/checkpoint/arm and refuses a native-attempt, stop marker, transaction, installation lock or previous registered-start journal.

Before any PluginUnload it writes and fsyncs `registered-start-attempt`, retaining the old trial, arm and checkpoint, then retires only the expired arm. This permanent journal blocks replay after success, refusal or interruption. The request is fixed to NpmManager/RO, function `0xc33`, operation 6 and BE handle `0x4e55`. ErrorAck, missing entry, wrong handle, timeout or disconnect never authorize a load. The ordinary load-only RAM build also refuses the journal.

The registration table assigns `0xc33` at `0x024ac594`, immediately after PluginLoad `0xc32`. The unload handler has the same source/handle/string/location argument layout. Its success veneer `0x0060ab00` targets `0x024a79b8`, which creates operation 13 at `0x024a79ec`, writes a UInt16 handle at `0x024a7a10`, then a UByte result at `0x024a7a2c`. The unload reply decoder therefore requires the matching endpoints, function, handle and exact three-byte ResultAck body with result zero.

Only a successful correlated unload can replace the checkpoint atomically and publish a new 60-second arm. The original trial identity remains unchanged; boot-attempt is never absent. Permission and installed identities are rechecked before the single load. The shared operation lock is explicitly released before sending load because onInit spawns a CLI that needs it. The native 90-second overall deadline does not extend the arm lifetime.

Android exposes **Start registered store once**, explains the lifecycle operation before confirmation and verifies the full native frame. It does not infer UI health from acknowledgements. A confirmed unload/load sequence triggers an automatic read-only post-start snapshot; reports and journal remain available for review. No installed HU file replacement, manifest move, remount, HMI restart or autostart change is required. Successful target initialization and independent recovery remain unqualified.

Local validation: `tests/test_registered_start.py` exercises real temporary files and record locks with fake DSI callbacks, including unload rejection, disconnect, wrong handle, native-attempt appearance, persistence failures and replay. A child process acquires the lock during the fake load to check the CLI handoff. File fsync is real; global sync is stubbed for the WSL test only. Android `tests/test_registered_store_start.py` exercises strict frame validation and the production SSH transfer/cleanup controller with a synthetic endpoint.

## First confirmed target UI opening: 18:46 UTC

Input: `nbt-session-20261115-184658.log.txt`, APK 0.14.32. The native frame returns `status=complete`, exactly two MOST messages, one unload ResultAck(0) and one load ResultAck(0). Both replies correlate with freshly discovered HMIControl `8219`, instance 1, and registered device `8285`; the target differs from the earlier failed trial, so it must not be hardcoded. Trial renewal and journal writes are reported. RAM cleanup is confirmed.

The automatic snapshot observes HMI PID `262200` on both sides of the memory query, `libNpmManager.so` mapped at `0x797bb000`, `hmi-attempt=present`, `hmi-arm=absent` and the retained boot/registered-start markers. All nine installed files still match. Pending, uncertain-volume and disable markers are absent. This establishes guard acquisition and loading for this trial, not continuity from the older process or general stability.

The user separately confirms both the menu entry and opening the store screen with its buttons. Record UI opening as user-confirmed. The snapshot at 18:46:30..34 has an empty manager log and no status file; it may precede activation/completion of the CLI init path. Button handling, CLI completion, installation of other plugins, subsequent boots and independent recovery are not confirmed. The next limited check is Scan on the existing screen followed by a fresh read-only store check. Do not reset markers or replay the registered-start operation.
