# The DOS driver's settings file

## Setting the driver's options

1. Open `RDCUSBD.INI` in the directory that holds `RDCUDOS.SYS`. The
   driver reads the file when it loads. A setting that is not specified
   takes the default of the core or the driver. This applies when the
   file is missing or skipped, or when a key is absent, commented out
   or invalid.
2. Find the setting under `[RdcUsb]`. Remove the first semicolon on its
   line and enter the value after the equals sign. For example, to
   select a pointer speed of 150 percent, use:

   ```
   [RdcUsb]
   RdcUsbDosPointerSpeed=150
   ```

   Use decimal numbers or hexadecimal numbers with a `0x` prefix.
   A flag is on-only. Set it to `1` to turn it on. A flag set to `0`
   is logged and has no effect. Comment out the line to turn the
   file's flag off.
3. Save the file and restart the computer. A switch on the
   `DEVICE=` line takes precedence over a file value, which takes
   precedence over the default. See the [DOS driver switches](dos-driver-switches.md).
4. To skip the file for a startup, add `/NOINI` to the driver's
   `DEVICE=` line. The other switches still apply.
5. Run `RDCUTRDO /L` to see which file the driver tried to read and
   where settings came from. An error line identifies the file line
   and what the driver used. An out-of-range value for a setting that
   clamps to its limits uses the nearer bound. An unknown key is
   ignored. The log keeps up to 64 file diagnostics, including when
   `/Q` suppresses them on screen.

The calibration of a touch screen is not in this file. `RDCULAPC.EXE` keeps it in `RDCULAP.INI`: see [Built-in touch pads, touch screens and keyboards](dos-builtin-devices.md#calibration).

## Setting values during Setup

Give `RDCUINS /SET:Name=value` before `/O`. Repeat `/SET` for each
setting to write. Setup checks the name and value and refuses keys
answered by the driver or reserved for test builds. For an invalid pair,
it prints `Invalid setting: <Name>=<value> (<reason>)` and exits without
making changes. A flag is set by `1`.

## Keys

<!-- BEGIN GENERATED KEYS -->

### Controllers

| Key | Default | Range | Switch | What it does |
|---|---|---|---|---|
| `RdcUsbXhciCommandTimeoutMs` | 5000 | 1000 to 60000 | `/XHCITO:n` | Sets the xHCI command timeout in milliseconds. |
| `RdcUsbIsoQueueMs` | 320 | 0 to 4294967295 | - | Requests isochronous queue capacity in milliseconds per pipe. Zero uses the core's usual queue. |
| `RdcUsbXhciPacketAlign` | 1 | 0 to 4294967295 | `/XPALIGN:n` | Ends xHCI bulk and interrupt transfers on a whole packet burst where the transfer ring wraps. 0 is off, 1 is on for the Renesas uPD720201 and uPD720202 only, and 2 is on for every xHCI controller, at the user's own risk. A value above 2 is read as 1. |
| `RdcUsbXhciDoorbellReadback` | 1 | 0 to 4294967295 | `/XDBREAD:n` | Reads an xHCI endpoint doorbell back after each write to it. 0 is off, 1 is on for the Renesas uPD720201 and uPD720202 only, and 2 is on for every xHCI controller, at the user's own risk. A value above 2 is read as 1. |
| `RdcUsbHubMultiTt` | 0 | 0 to 1 | `/MULTITT` | Uses a separate transaction translator for each port of a capable high-speed hub behind EHCI. |
| `RdcUsbIsoBeforeInterrupt` | 1 | 0 to 1 | - | For a sound device behind a USB 2.0 hub on an EHCI controller. At 1, recording may be sent before a keyboard or mouse of the same hub when no other place is free. At 0, such a recording does not start. |
| `RdcUsbUsb3Hubs` | 1 | 0 to 1 | - | Uses the SuperSpeed part of USB 3 hubs at 1 and serves only their USB 2 part at 0. |
| `RdcUsbVendorConfig` | 1 | 0 to 1 | - | At 1, prefers a later vendor-specific configuration when the first is CDC networking. |
| `RdcUsbDisableControllers` | 0 | 0 to 15 | `/NOUHCI`, `/NOOHCI`, `/NOEHCI`, `/NOXHCI` | Adds the bits for the controller types left to the BIOS: 1 UHCI, 2 OHCI, 4 EHCI and 8 xHCI. |
| `RdcUsbUseInterrupts` | 1 | 0, 1 | `/IRQ`, `/POLL` | 1 uses controller interrupts alongside polling; 0 polls only. |
| `RdcUsbDosControllers` | (empty) | 1 to 95 characters with a list | `/HC:list` | Serves the listed PCI locations, up to sixteen in bb:dd.f form separated by commas. |
| `RdcUsbDosSkipControllers` | (empty) | 1 to 95 characters with a list | `/NOHC:list` | Leaves the listed PCI locations to the BIOS, up to sixteen in bb:dd.f form separated by commas. |
| `RdcUsbDosNoRoute` | 0 | 0 to 1 | `/NOROUTE` | Leaves Intel xHCI port routing as the BIOS set it. |
| `RdcUsbDosNoTb` | 0 | 0 to 1 | `/NOTB` | Leaves Thunderbolt and USB4 host interfaces without a connection manager handle. |
| `RdcUsbDosNoTbPcie` | 0 | 0 to 1 | `/NOTBPCIE` | Prevents the driver's connection manager from creating PCI Express tunnels. |
| `RdcUsbDosNoTbUsb` | 0 | 0 to 1 | `/NOTBUSB` | Prevents the driver's connection manager from creating USB3 tunnels. |
| `RdcUsbDosPciHotplug` | 0 | 0 to 1 | `/PCIHP` | Watches eligible PCI Express hot-plug ports even without a Thunderbolt or USB4 host. |

### Memory

| Key | Default | Range | Switch | What it does |
|---|---|---|---|---|
| `RdcUsbDosPoolKB` | 3840 | 1536 to 6592 | `/POOL:n` | Reserves extended memory for USB controllers and devices, in KB rounded down to a multiple of 4. |
| `RdcUsbDosXferPoolKB` | 128 | 128 to 256 | `/XFERPOOL:n` | Reserves generic USB transfer buffers, in KB rounded down to a multiple of 4. |

### Storage

| Key | Default | Range | Switch | What it does |
|---|---|---|---|---|
| `RdcUsbDosReserveDrives` | 2 | 1 to 16 | `/R:n` | Reserves DOS drive letters for USB disks. By default, the driver may reserve more for partitions present at startup. |
| `RdcUsbDosNoMsc` | 0 | 0 to 1 | `/NOMSC` | Leaves USB mass storage devices alone. |
| `RdcUsbDosNoUas` | 0 | 0 to 1 | `/NOUAS` | Do not use UAS. Every USB disk works the older way (Bulk-Only). A drive that can only do UAS does not work then. |
| `RdcUsbDosBotDrive` | 0 | 0 to 4294967295 | `/BOTID:n` | Do not use UAS for this drive model. Give its vendor and product number, four digits each. The driver's log shows them when a drive fails with UAS. A drive that supports only UAS then does not work. In this file: 0x and eight hexadecimal digits, vendor first. |
| `RdcUsbDosUasBiosDisks` | 0 | 0 to 1 | `/UASBIOS` | Allow UAS at USB 3 speed also for a disk the BIOS already uses. Without this switch, such a disk works the older way. |
| `RdcUsbStorageMaxDisks` | 4 | 1 to 8 | - | Sets the number of USB storage unit slots. |
| `RdcUsbStorageMaxTransferKB` | 0 | 0 to 4294967295 | - | Limits the size of a storage transfer in KB. Zero uses the transport's normal limit. |
| `RdcUsbUasNoAtaPassThrough` | 0 | 0 to 1 | - | Disables ATA PASS-THROUGH on USB Attached SCSI at 1. |
| `RdcUsbUasFastReset` | 0 | 0 to 1 | - | Enables faster escalation to a device reset on USB Attached SCSI at 1. |
| `RdcUsbUasMaxCommands` | 0 | 0 to 4294967295 | - | Caps the USB Attached SCSI command queue depth. Zero adds no cap. |
| `RdcUsbUasFixedTag` | 0 | 0 to 1 | - | Uses a fixed USB Attached SCSI command tag at 1. |
| `RdcUsbDosNvme` | 0 | 0 to 1 | `/NVME` | Serve NVMe drives in Thunderbolt and USB4 docks. |

In Windows 3.x 386 enhanced mode a UAS drive is used with UAS as in DOS, with the same `RdcUsbUas` settings; a disk DOS served over Bulk-Only stays on it there.

### Input

| Key | Default | Range | Switch | What it does |
|---|---|---|---|---|
| `RdcUsbDosPointerSpeed` | 100 | 25 to 400 | `/SPEED:n` | Sets pointer speed as a percentage. |
| `RdcUsbDosNoHid` | 0 | 0 to 1 | `/NOHID` | Leaves USB keyboards, mice and tablets alone. |
| `RdcUsbDosNoKbc` | 0 | 0 to 1 | `/NOKBC` | Leaves the keyboard controller's input path alone. |
| `RdcUsbHidReportWheel` | 1 | 0 to 1 | - | Reports mouse wheel movement at 1. |
| `RdcUsbHidMouseInterval` | 0 | 0 to 4294967295 | - | Overrides the mouse polling interval in milliseconds, 1 to 32. A larger value is taken as 32. For a high-speed mouse the value is rounded up to 1, 2, 4, 8, 16 or 32. Zero uses the normal interval. |
| `RdcUsbHidTouchHoldTime` | 900 | 0 to 4294967295 | - | Sets the touch hold time in milliseconds. |

### Serial

| Key | Default | Range | Switch | What it does |
|---|---|---|---|---|
| `RdcUsbDosNoSerial` | 0 | 0 to 1 | `/NOSER` | Leaves USB serial devices alone. |
| `RdcUsbDosComBase` | 1 | 1 to 8 | `/COM:n` | Starts assigning USB serial ports at this COM number. |
| `RdcUsbSerialRxTransfers` | 2 | 1 to 16 | - | Sets the number of receive transfers per USB serial port. |
| `RdcUsbSerialRxSize` | 1024 | 64 to 16384 | - | Sets the size in bytes of a USB serial receive transfer. |

### Parts

| Key | Default | Range | Switch | What it does |
|---|---|---|---|---|
| `RdcUsbDosNoSound` | 0 | 0 to 1 | `/NOSND` | Leaves USB sound and MIDI devices alone. |
| `RdcUsbDosNoCamera` | 0 | 0 to 1 | `/NOCAM` | Leaves USB cameras alone. |
| `RdcUsbDosNoXfer` | 0 | 0 to 1 | `/NOXFER` | Reserves no transfer buffers, so programs cannot make USB transfers of their own. |
| `RdcUsbDosNoBt` | 0 | 0 to 1 | `/NOBT` | Leaves the Bluetooth bridge for Windows off. |

### Timing

| Key | Default | Range | Switch | What it does |
|---|---|---|---|---|
| `RdcUsbDosNoRtcCheck` | 0 | 0 to 1 | `/NORTCCHK` | Disables the real-time clock check for a sped-up timer on processors without a time stamp counter. |
| `RdcUsbDosRtc` | 0 | 0, 1, 2 | `/RTC`, `/RTC:A`, `/RTC:C`, `/NORTC` | 1 adds polls on the real-time clock. 2 does the same and calls the BIOS handler only when it may have work. Zero, written here, leaves them off even for a polled controller. |

### Windows

| Key | Default | Range | Switch | What it does |
|---|---|---|---|---|
| `RdcUsbDosWinVxd` | 0 | 0, 30, 31 | `/WINVXD:30`, `/WINVXD:31` | Selects the companion for Windows 3.0 or 3.1x. Zero leaves the companion unselected. |
| `RdcUsbDosNoVxd` | 0 | 0 to 1 | `/NOVXD` | Suppresses loading the enhanced-mode companion. |
| `RdcUsbDosWin` | 0 | 0 to 1 | `/WIN` | Leaves USB service off in DOS and requires an enhanced-mode companion and conventional memory. |

### Logging

| Key | Default | Range | Switch | What it does |
|---|---|---|---|---|
| `RdcUsbDebugLevel` | 2 | 0 to 4 | `/D` | Sets the driver's debug level. The switch sets level 3. |
| `RdcUsbDosQuiet` | 0 | 0 to 1 | `/Q` | Suppresses routine startup messages. |
| `RdcUsbDosVerbose` | 0 | 0 to 1 | `/V` | Prints additional startup messages. |
| `RdcUsbDosLogCom1` | 0 | 0 to 1 | `/COM1` | Sends the log to the first serial port instead of the debug port. |
| `RdcUsbDosLogScreen` | 0 | 0 to 1 | `/S` | Also writes the log on the text screen. |

### Tests

| Key | Default | Range | Switch | What it does |
|---|---|---|---|---|
| `RdcUsbOhciOutPackets` | 0 | 0 to 4294967295 | - | Limits the packets queued at once for an OHCI OUT transfer. Zero leaves the budget unlimited. |
| `RdcUsbTestEject` | 1 | 0 to 1 | - | Enables USB safe removal through the DOS eject call in a test build. |
| `RdcUsbTestSyncFail` | 0 | 0 to 65535 | - | Selects a removal step in the low byte and its delay in seconds in the high byte. A zero delay injects a failure. |

The test keys appear in the template for test builds.

The driver supplies these values itself and ignores them in the file.

- `RdcUsbMaxPciBus`. The driver answers with the last PCI bus the BIOS reports, or a later one a hot-plugged device was found on.
- `RdcUsbAmdSmbusRev`. The host contract supplies the AMD SMBus revision or leaves discovery to the core.
- `RdcUsbXhciExtendedTbc`. The driver leaves xHCI Extended TBC off.

<!-- END GENERATED KEYS -->
