# RealtekBluetoothFirmware

![Build](https://github.com/Nguyen12345tt/RealtekBluetoothFirmware/actions/workflows/main.yml/badge.svg)

**RealtekBluetoothFirmware** is an open-source macOS Kernel Extension (`kext`) suite created by **Nguyen12345tt** that uploads Realtek Bluetooth USB firmware at boot to enable native Bluetooth in macOS (OpenCore / Hackintosh).

It is built upon the USB/HCI kext skeleton of [IntelBluetoothFirmware](https://github.com/lshbluesky/IntelBluetoothFirmware) (`zxystd`, `lshbluesky`) and implements the Realtek firmware parsing and download protocol from Linux's `drivers/bluetooth/btrtl.c` (`EPatch v1`, `EPatch v2`, and raw firmware + config blobs from `linux-firmware`).

---

## Supported Hardware

Supports internal M.2/PCIe combo card USB Bluetooth controllers as well as external USB Bluetooth adapters across **115+ OEM `VID:PID` pairs** (Realtek `0x0BDA`, ASUS, AzureWave, Foxconn, Lite-On, Toshiba, TP-Link, Edimax, D-Link, Mercusys, etc.):

- **Bluetooth 4.0 / 4.1 / 4.2:** `RTL8723A`, `RTL8723B`, `RTL8723D`, `RTL8761A`, `RTL8821A`, `RTL8821C` / `RTL8821CE`, `RTL8822B`
- **Bluetooth 5.0 / 5.1 / 5.2 / 5.3 / 5.4:** `RTL8761BU`, `RTL8761CU`, `RTL8822CU` / `RTL8822CE`, `RTL8851BU`, `RTL8852AU`, `RTL8852BU` / `RTL8852BE`, `RTL8852BTU` / `RTL8852BE-VT`, `RTL8852CU` / `RTL8852CE`, `RTL8922AU`

Key features:
- Automatic warm-reboot recovery from Windows/Linux (`0xFC66` vendor firmware drop when stale RAM patch is detected).
- Full support for **EPatch v1 (`Realtech`)**, **EPatch v2 (`RTBTCore`)** prioritized subsection parsing, security key ID matching (`0xFC61`), and optional/mandatory `rtl*_config.bin` payloads.
- USB interface validation (`0xE0/0x01/0x01` + Interrupt IN endpoint check) to avoid false matches on composite non-Bluetooth Realtek USB devices.

---

## Kext Components

1. **`RealtekBluetoothFirmware.kext`** *(Required on all macOS versions)*
   - Matches Realtek Bluetooth USB controllers, uploads the matching firmware and config payload over HCI (`0xFC20`), and hands the initialized device off to the macOS Bluetooth stack.

2. **`RealtekBTPatcher.kext`** *(Recommended — requires `Lilu.kext`)*
   - Enables USB idle suspend (`rtbtidle=2000` ms by default) on the Bluetooth USB interface and IN pipes so laptop CPUs can enter deep package C-states when Bluetooth is idle.
   - Injects `HCI_LE_Set_Random_Address` (`0x2005`) prior to `HCI_LE_Set_Scan_Parameters` (`0x200B`) on macOS 12+ when `Own_Address_Type` is random, with optional extended BLE event workarounds via `-rtbtlefix`.

3. **`RealtekBluetoothInjector.kext`** *(macOS 11 Big Sur and earlier ONLY)*
   - Codeless personality injector for `BroadcomBluetoothHostControllerUSBTransport` on macOS 11 and older.
   - **Do NOT enable on macOS 12 Monterey or newer.** On macOS 12+, use **`BlueToolFixup.kext`** from [BrcmPatchRAM](https://github.com/acidanthera/BrcmPatchRAM) instead.

---

## Installation (OpenCore)

### macOS 12 Monterey – macOS 26 Tahoe

1. **Kext Load Order** (`config.plist -> Kernel -> Add`):
   1. `Lilu.kext`
   2. `RealtekBluetoothFirmware.kext`
   3. `BlueToolFixup.kext` *(from [acidanthera/BrcmPatchRAM](https://github.com/acidanthera/BrcmPatchRAM))*
   4. `RealtekBTPatcher.kext` *(recommended)*

   > [!WARNING]
   > Do **NOT** enable `RealtekBluetoothInjector.kext` on macOS 12 Monterey or newer.

2. **Required NVRAM Variables** (`config.plist -> NVRAM -> Add -> 7C436110-AB2A-4BBB-A880-FE41995C9F82`, and also list both keys under `NVRAM -> Delete` if needed):
   - `bluetoothExternalDongleFailed` (`Data`): `00`
   - `bluetoothInternalControllerInfo` (`Data`): `0000000000000000000000000000`

3. **USB Port Mapping & ACPI Notes:**
   - Map your USB ports properly so total active ports per controller do not exceed macOS's 15-port limit, and set the internal Bluetooth port (e.g. `HS10`) connector type to **`Internal` (`255`)**.
   - On some OEM laptops (such as HP/Lenovo) that power down the internal M.2 Bluetooth USB line unless Windows `_OSI` is reported, include `SSDT-XOSI` + `_OSI` to `XOSI` rename in OpenCore, and disable **Fast Startup** in Windows when dual-booting.

### macOS 11 Big Sur and Earlier

1. `Lilu.kext` *(required if using `RealtekBTPatcher.kext`)*
2. `RealtekBluetoothFirmware.kext`
3. `RealtekBluetoothInjector.kext`
4. `RealtekBTPatcher.kext` *(optional)*

---

## Boot Arguments

| Boot Argument | Description |
|---|---|
| `-rtbtfwoff` | Disable `RealtekBluetoothFirmware.kext` |
| `-rtbtcompatoff` | Disable `RealtekBTPatcher.kext` |
| `-rtbtcompatdbg` | Enable debug logging in `RealtekBTPatcher.kext` |
| `-rtbtcompatbeta` | Enable `RealtekBTPatcher.kext` on unsupported/beta macOS versions |
| `rtbtidle=<ms>` | Set USB idle suspend timeout in milliseconds (default: `2000`, `0` to disable) |
| `-rtbtlefix` | Enable BLE HID workarounds on macOS 12+ (Monterey – Tahoe): single-event `LE Data Length Change` injection and `LE Create Connection Cancel` completion repair |

> See [docs/RTL8821CE-LE-HID-Tahoe.md](docs/RTL8821CE-LE-HID-Tahoe.md) for technical details on the single-event `LE Data Length Change` fix and cancel-complete repair (verified on `RTL8821CE` under macOS Tahoe).

---

## Troubleshooting & Logs

Verify that the required kexts are loaded:

```bash
kextstat | grep -i -E "Lilu|Realtek|BlueToolFixup"
```

Check firmware upload logs from the most recent boot:

```bash
log show --last boot --info --predicate 'process == "kernel" AND (sender CONTAINS "Realtek" OR eventMessage CONTAINS "RealtekBluetoothFirmware" OR eventMessage CONTAINS "RealtekBTPatcher") AND NOT (eventMessage CONTAINS "Sandbox")'
```

Verify that the USB controller has `RealtekFirmwareLoaded = Yes` in IORegistry:

```bash
ioreg -r -c IOUSBHostDevice -l | grep -E "RealtekFirmwareLoaded|fw_name|hw_info|rom_version"
```

---

## Building from Source

1. Clone the repository and fetch [MacKernelSDK](https://github.com/acidanthera/MacKernelSDK):
   ```bash
   git clone https://github.com/Nguyen12345tt/RealtekBluetoothFirmware.git
   cd RealtekBluetoothFirmware
   git clone --depth=1 https://github.com/acidanthera/MacKernelSDK.git
   ```
2. Place a debug build of `Lilu.kext` (containing `Contents/Resources/Headers` and `Library/plugin_start.cpp`) in the project root directory to build `RealtekBTPatcher`.
3. Build with Xcode:
   ```bash
   chmod +x scripts/fw_gen.sh
   xcodebuild -project RealtekBluetoothFirmware.xcodeproj -alltargets -configuration Release
   ```

---

## Credits

- **Nguyen12345tt** — Author and maintainer of `RealtekBluetoothFirmware`.
- **[Emilelu](https://github.com/Emilelu)** — macOS Tahoe `IOUSBHostIOSource` routing, single-event `LE Data Length Change` BLE HID fix, and `LE Create Connection Cancel` completion repair (`-rtbtlefix`).
- **[OpenIntelWireless / IntelBluetoothFirmware](https://github.com/OpenIntelWireless/IntelBluetoothFirmware)** (`zxystd`, `qcwap`) & **[lshbluesky/IntelBluetoothFirmware](https://github.com/lshbluesky/IntelBluetoothFirmware)** (`lshbluesky`) — Original macOS USB/HCI firmware loader & patcher kext architecture on which this project is modeled.
- **[Linux Kernel](https://github.com/torvalds/linux)** (`drivers/bluetooth/btrtl.c`, `btusb.c`) & **`linux-firmware`** — Realtek Bluetooth protocol implementation and official `rtl_bt` firmware binaries.
- **[Acidanthera](https://github.com/acidanthera)** — `Lilu`, `BrcmPatchRAM` (`BlueToolFixup`), and `MacKernelSDK`.

---

## License

- Kext source code: **[GPL-3.0-only](LICENSE)**
- Embedded Realtek firmware binaries (`RealtekBluetoothFirmware/fw/`): distributed under the terms of **[LICENCE.rtlwifi_firmware.txt](LICENCE.rtlwifi_firmware.txt)** from `linux-firmware`.
