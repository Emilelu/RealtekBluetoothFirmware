# RTL8821CE LE HID fix (macOS Tahoe)

RealtekBTPatcher's `-rtbtlefix` path was originally a two-event, duplicate-command
workaround. This page describes the single-event variant now shipped in
`RealtekBTPatcher.cpp` for macOS Tahoe (26.x) on RTL8821CE (`0BDA:B00A`).

## What it fixes

1. **BLE HID pairing stalls at `LE_READY_WAIT_FOR_LENGTH`.** `bluetoothd` waits for an
   `LE Data Length Change` (LE Meta subevent 0x07) that the RTL8821CE never emits; the
   ready state never leaves `LE_READY_WAIT_FOR_LENGTH`, SMP pairing never starts and
   the link drops (reason 722). On the first real `LE Read Remote Features Complete`
   (LE Meta 0x04) one 13-byte synthetic `LE Data Length Change` is appended to the
   same transfer, with the connection handle copied from that event
   (`data[2..3]`). **Do not inject `LE PHY Update Complete` (0x0C) on macOS 26.7.3** —
   the controller re-runs PHY negotiation and soft-resets the Bluetooth stack.
2. **Bluetooth power-off / toggle hang (`stackWillStop` timeout).** After a successful
   `LE Create Connection Cancel` Command Complete (0x0E, opcode 0x200E, status 0) the
   controller may not send the `LE Connection Complete` (status 0x02) that
   `LeConnectionManager` expects; it stays in `Cancelled(3)`, `stackWillStop` times out
   after 5 s and `bluetoothd` loops on `Bluetooth error - restarting { reason=141 }`.
   Append a synthetic 21-byte `LE Connection Complete` (status 0x02, handle 0) to the
   same Command Complete transfer.
3. **Credit: LE Data Packet Length Extension bit.** Clear bit 5 in the
   `LE Read Local Supported Features` Command Complete so `bluetoothd` does not wait
   for a Data Length Change at all.

The fix is gated by the existing `-rtbtlefix` boot argument (same as before).

## What changed

- `RealtekBTPatcher/RealtekBTPatcher.hpp` — declare the three `IOUSBHostIOSource::io`
  overload hooks and their saved addresses (`newIOSourceIOCompletion`,
  `newIOSourceIORjj`, `newIOSourceIOBundled`), add `bundledAction` to
  `AsyncOwnerData`, add `_iosSourceCompletionRouted`.
- `RealtekBTPatcher/RealtekBTPatcher.cpp` — on macOS Tahoe route the three
  `IOUSBHostIOSource::io` overloads (IOUSBHostPipe::io may tail-jump into them),
  add `rewriteHciEvent()` for the single-event injection / cancel-complete repair /
  EDL-bit clear, add `resetLeGate()` on LE Create Connection / Cancel, HCI Reset,
  HCI Disconnection Complete and LE Connection Complete, and stop duplicating the
  `LE Read Remote Features` command (`remoteReadSCount = 1` instead of `+= 2`).

## Test notes (from the original IntelBTPatcher-based fork)

HP 15s-dy0xxx / Intel i7-8565U / RTL8821CE (USB `0BDA:B00A`) / macOS Tahoe 26.7.3
(25G342) / Lilu 1.7.3 — BLE HID pairing and Bluetooth power toggling work.
More evidence: `Emilelu/RealtekBTPatcher` v2.6.2 (`docs/Bluetooth-Power-Off-Hang-2026-12-21.md`,
`CHANGES.md`), and OpenIntelWireless/IntelBluetoothFirmware issue #514.

This port is adapted from `Emilelu/RealtekBTPatcher` (IntelBTPatcher based) to this
repository's `RealtekBTPatcher`. The earlier attempt to submit it was
OpenIntelWireless/IntelBluetoothFirmware PR #521 (wrong repository, closed).