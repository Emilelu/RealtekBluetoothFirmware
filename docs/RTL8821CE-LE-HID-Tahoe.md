# RTL8821CE LE HID fix (macOS Tahoe)

RealtekBTPatcher's `-rtbtlefix` path was originally a two-event, duplicate-command
workaround. This page describes the single-event variant now shipped in
`RealtekBTPatcher.cpp` for macOS Tahoe (26.x) on RTL8821CE (`0BDA:B00A`).

## What it fixes

1. **BLE HID pairing stalls at `LE_READY_WAIT_FOR_LENGTH`.** `bluetoothd` waits for an
   `LE Data Length Change` (LE Meta subevent 0x07) that the RTL8821CE never emits; the
   ready state never leaves `LE_READY_WAIT_FOR_LENGTH`, SMP pairing never starts and
   the link drops (reason 722). On the first real `LE Read Remote Features Complete`
   (LE Meta 0x04, Status == Success, frame length >= 12) while a read-remote-features
   command is outstanding, one 13-byte synthetic `LE Data Length Change` is appended to
   the same transfer, with the connection handle copied from that event
   (`data[2..3]`). **Do not inject `LE PHY Update Complete` (0x0C) on macOS 26.7.3** —
   the controller re-runs PHY negotiation and soft-resets the Bluetooth stack.
2. **Bluetooth power-off / toggle hang (`stackWillStop` timeout).** After a successful
   `LE Create Connection Cancel` Command Complete (0x0E, opcode 0x200E, status 0) the
   controller may not send the `LE Connection Complete` (status 0x02) that
   `LeConnectionManager` expects; it stays in `Cancelled(3)`, `stackWillStop` times out
   after 5 s and `bluetoothd` loops on `Bluetooth error - restarting { reason=141 }`.
   Append a synthetic 21-byte `LE Connection Complete` (status 0x02, handle 0) to the
   same Command Complete transfer. If the controller subsequently sends its own real
   `LE Connection Complete` (status 0x02), that trailing duplicate is suppressed for a
   short 500 ms protection window. The window intentionally survives an immediately
   following `LE Create Connection` (0x200D) from macOS auto-reconnect (clearing on
   0x200D reopened a race that produced consecutive `Command Disallowed` events and a
   `bluetoothd` restart loop after a manual disconnect); it is cleared when the
   duplicate is consumed, when the window expires, or on HCI Reset (0x0C03).

The `LE Data Packet Length Extension` bit in `LE Read Local Supported Features` is
intentionally left untouched: clearing it would disable 251-byte PDUs on Bluetooth 5.x
Realtek controllers. Single-event `LE Data Length Change` injection alone is sufficient.

The fix is gated by the existing `-rtbtlefix` boot argument (same as before).

## What changed

- `RealtekBTPatcher/RealtekBTPatcher.hpp` — declare the three `IOUSBHostIOSource::io`
  overload hooks and their saved addresses (`newIOSourceIOCompletion`,
  `newIOSourceIORjj`, `newIOSourceIOBundled`), add `bundledAction` to
  `AsyncOwnerData`, add `_iosSourceCompletionRouted`.
- `RealtekBTPatcher/RealtekBTPatcher.cpp` — on macOS Tahoe route the three
  `IOUSBHostIOSource::io` overloads (IOUSBHostPipe::io may tail-jump into them),
  add `rewriteHciEvent()` for the single-event injection and cancel-complete repair,
  add `resetLeGate()` on LE Create Connection / Cancel, HCI Reset,
  HCI Disconnection Complete and LE Connection Complete, and stop duplicating the
  `LE Read Remote Features` command (`remoteReadSCount = 1` instead of `+= 2`).

## Review 6482302198 follow-up (2026-12-23)

- Always wrap Interrupt IN completions while `-rtbtlefix` is enabled and the source is
  the hooked interrupt pipe; `remoteReadSCount > 0` now gates only the 0x3E/0x04
  injection inside `rewriteHciEvent()` (covers 0x2003 during bring-up, pending-cancel
  URBs and pre-queued URBs).
- Completion callbacks require `kIOReturnSuccess` before rewriting; bundled completion
  still calls the original action with null arrays and uses refcounted per-owner state
  instead of one `AsyncOwnerData` allocation per enqueued I/O.
- Dropped the 0x2003 DLE bit-5 clear; added the `hdr->len >= 12 && hdr->data[1] == 0`
  status check before 0x3E/0x04 injection.
- Added trailing duplicate LE Connection Complete (0x3E/0x01 status 0x02) suppression
  after a synthetic cancel-complete injection.
- `resetLeGate()` logs via `DBGLOG`; `newHostDeviceRequest` checks class-request type
  and length before reading an HciCommandHdr; `newAsyncIO` uses a stack
  `IOUSBHostCompletion` and cleans up on error.

## Cancel-complete race fix (2026-12-25)

- Follow-up to the review fix: the duplicate-suppression flag is now kept across an
  immediate `LE Create Connection` (0x200D) for a 500 ms window. Clearing it on 0x200D
  let the controller's delayed real `LE Connection Complete` (status 0x02) through as a
  failed new connection, followed by a burst of status 712 (Command Disallowed) events,
  `Bluetooth error - restarting { reason=654, ... Firmware crashed... }` and a
  `bluetoothd` restart loop until the controller recovered.
- Verified on HP 15s-dy0xxx: manual BLE HID disconnect -> 6 s auto-reconnect cancel ->
  single status 702 completion, no status 712 burst, no `Firmware crashed` / reason 654,
  and `bluetoothd` kept running without restarts.
- Also fixed the descriptor-path HCI length gate regression from 1.0.1: `length` is 0 at
  hook entry on the `IOMemoryDescriptor` path, so parsing is gated on the descriptor
  `readLen` instead.

## Test notes (from the original IntelBTPatcher-based fork)

HP 15s-dy0xxx / Intel i7-8565U / RTL8821CE (USB `0BDA:B00A`) / macOS Tahoe 26.7.3
(25G342) / Lilu 1.7.3 — BLE HID pairing and Bluetooth power toggling work.
More evidence: `Emilelu/RealtekBTPatcher` v2.6.2 (`docs/Bluetooth-Power-Off-Hang-2026-12-21.md`,
`CHANGES.md`), and OpenIntelWireless/IntelBluetoothFirmware issue #514.

This port is adapted from `Emilelu/RealtekBTPatcher` (IntelBTPatcher based) to this
repository's `RealtekBTPatcher`. The earlier attempt to submit it was
OpenIntelWireless/IntelBluetoothFirmware PR #521 (wrong repository, closed).
