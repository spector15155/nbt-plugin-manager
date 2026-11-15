# Experimental store unload

APK 0.14.36 exposes **Activity > Show advanced diagnostics > Test live unload of store**. This is an optional live experiment, separate from installation and cleanup. It can crash or restart HMI. It is not a production enable/disable feature and has no re-enable action.

## Operator steps

1. Connect ENET SSH with the pinned store already loaded. A fresh boot with the store unopened is not a loaded-state control; the test will refuse that state.
2. Leave the store and open a stock iDrive screen. Keep the vehicle parked and power stable.
3. Select Test live unload of store and confirm one experimental unload.
4. Wait for the result, check whether the HU remains usable, and export Save session log. Do not repeat or clear markers on an unknown result.

## Fixed scope

The APK-pinned separate-process helper accepts only `unload-store HMI_PID`, verifies the reviewed firmware and complete old 0.1.2 or new 0.1.3 store kit, requires a matching consumed native trial and a stable fully resolved positive module snapshot, and checks stop/pending/safe-mode state. It acquires the shared settings lock and writes `store-unload-attempt` before one stock NpmManager/RO PluginUnload. The loaded process is rechecked after the journal is persisted and immediately before sending. The fixed transport rejects every load path in this build.

Only one correlated ResultAck(0) is accepted. Then the helper records `store-unload-ack` and observes fresh HMI procfs snapshots for at least 20 seconds. It reports `unmapped`, `still_mapped` or `unconfirmed`, plus PID/start time, kit/library hashes, sample count and elapsed time. Full coverage and stable identity are required for either definitive mapping result. Missing coverage, process replacement and exceptions cannot establish safe unloading. `store-unload-result` retains the completed observation if it can be written.

No plugin file, startup arm, trial checkpoint or prior attempt is deleted or changed. No application-volume remount, HMI restart, load or retry is sent. The durable unload attempt blocks repeats and new file-install transactions; it is not erased by restart. Existing one-shot startup restrictions also remain. Do not remove these records to force a reload.

## Firmware evidence and residual risk

Pinned `libAppFramework.A.so`: base `PluginApp::onFinalize()` at `0x50fc` is empty. Framework stop/handler teardown clears the MessageList. Queued Messages hold raw Runnable pointers; clearing destroys the messages without calling their Runnable callbacks. This cancels queued posts, but does not establish completion of a callback that is already executing.

The dispatcher releases its lock before invoking the dequeued handler. Its removeHandler path does not show a join/wait. Pinned HmiMain3D unload calls the stop path through `0x0025d924 -> 0x0060b568 -> 0x024f1358`, then registry removal/destruction at `0x024f1100`/`0x024f118c`. An explicit wait for an in-flight callback has not been established. The DynamicLibrary::free import alone does not prove destruction/dlclose ordering.

The store has a self-reposting Runnable. Concurrent finalization could race with that callback. Neither the stock success reply nor 20 seconds without an observed restart proves memory safety, future stability or safe reloading. No guessed cancellation API, dispatcher patch or HU code change is introduced by this test.

## Validation

Host tests exercise the real state/journal and observation code with synthetic procfs and time, including a positive mapped control, absent/still-mapped results, changed HMI identity, unresolved names, retained unknown attempts and both pinned kits. `tests/test_store_unload_transport.py` exercises the production transport/decoder with fake lifecycle callbacks, proving one unload, no load/renewal, rejection of a direct load call and no observation after an error or wrong handle. Android tests exercise verified RAM transfer, one execution, no-load declarations, reply correlation and unknown completion. The helper compiles with QNX 6.5; live unloading remains unqualified until the vehicle result is reviewed. Tests require the pinned integration kits described in UI_UPGRADE.md.

## Supplied 21:38 session

`nbt-session-20261115-213856.log.txt` on APK 0.14.36 reports a loaded-state precheck refusal, zero unload requests and no confirmed unload journal. This is not an observed live-unload failure. The selected HMI PID was 262200 before the refused test and before the subsequent refused installation. Its process start time and the rejected module snapshot were not printed, so absence, incomplete coverage and map churn cannot be distinguished from that report. APK 0.14.37 logs both snapshots, identity/coverage/presence and the actual native rejection reason, and reports an unconfirmed test as an operation failure. Do not infer that a refused test created a journal; any journal that was created remains untouched.
