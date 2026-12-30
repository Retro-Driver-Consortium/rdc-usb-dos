# The switches of the DOS driver

The switches' names are WINUSB's, kept so that a user of WINUSB finds them; `/NORTCCHK`, `/POOL:n`, `/MULTITT`, `/HC:`, `/NOHC:`, `/IRQ` and `/POLL`, which WINUSB has no switch for, have names of this driver's own.

1. Open the startup file that loads the driver: `CONFIG.SYS`
   (or `FDCONFIG.SYS` if FreeDOS uses it). Find the line for `RDCUDOS.SYS`.
2. Add the switches after the driver name. Start each switch with `/`.

   ```
   DEVICE=C:\RDCU\RDCUDOS.SYS /R:4 /SPEED:150
   ```

3. Save the startup file and restart the computer to load the new switches.

See [the DOS settings file](dos-settings-file.md) for entering the same options in
`RDCUSBD.INI`. Switches override values from the file.

Capitals and small letters are the same. A switch the driver does not know is passed over without a message.

| Switch | What it does | INI key |
|---|---|---|
| `/R:n` | Reserves `n` drive letters for USB disks, 1 to 16. Without it the driver reserves two, or more when the removable USB disks present when the computer starts have more partitions, as far as the drive letters up to Z allow. A USB disk plugged in later gets one of the reserved letters for each of its partitions, those DOS cannot read included, while there are any. A reserved letter with no disk is hidden: DOS answers `Invalid drive specification` for it until a disk is plugged in | `RdcUsbDosReserveDrives` |
| `/SPEED:n` | The pointer speed of USB mice, in percent, 25 to 400; 100 without the switch. `/SPEED:50` halves the pointer's motion, `/SPEED:200` doubles it. A value outside 25 to 400 is taken as the nearest of the two. The wheel and the buttons are not changed. `/SPEED:` with no number is passed over | `RdcUsbDosPointerSpeed` |
| `/XHCITO:n` | Sets the xHCI command timeout in milliseconds, from 1,000 through 60,000. The default is 5,000 ms. The last decimal value wins, and a value outside the range selects the default. Missing or non-decimal values are ignored. `/V` logs the effective timeout at loading | `RdcUsbXhciCommandTimeoutMs` |
| `/XPALIGN:n` | Sets whether an xHCI controller ends its bulk and interrupt transfers on a whole packet burst where the transfer ring wraps. 0 is off, 1 is on for the Renesas uPD720201 and uPD720202 only, and 2 is on for every xHCI controller, at the user's own risk. The default is 1. The driver passes any decimal value up to 4294967295 to its xHCI code, which reads a value above 2 as 1 and logs it. The last decimal value wins. Missing or non-decimal values are ignored | `RdcUsbXhciPacketAlign` |
| `/XDBREAD:n` | Sets whether the driver reads an xHCI endpoint doorbell back after each write to it. 0 is off, 1 is on for the Renesas uPD720201 and uPD720202 only, and 2 is on for every xHCI controller, at the user's own risk. The default is 1. The driver passes any decimal value up to 4294967295 to its xHCI code, which reads a value above 2 as 1 and logs it. The last decimal value wins. Missing or non-decimal values are ignored | `RdcUsbXhciDoorbellReadback` |
| `/NOHID` | USB keyboards, mice and tablets are not served. USB disks are | `RdcUsbDosNoHid` |
| `/NOKBC` | The driver writes no keys or mouse data to the keyboard controller: no USB keyboard types in DOS and no USB mouse sends PS/2 mouse data, while the devices stay attached. A program that uses the driver's INT 33h mouse still gets the mouse. For a computer where the driver's use of the keyboard controller disturbs the built-in keyboard | `RdcUsbDosNoKbc` |
| `/NOMSC` | USB disks and sticks are not served. USB keyboards and mice are. A USB disk the BIOS serves stays the BIOS's where the BIOS says which controller it is on ("What the switches that leave devices alone do not do", below) | `RdcUsbDosNoMsc` |
| `/NOUAS` | Do not use UAS. Every USB disk works the older way (Bulk-Only). A drive that can only do UAS does not work then. | `RdcUsbDosNoUas` |
| `/BOTID:n` | Do not use UAS for this drive model. Give its vendor and product number, four digits each. The driver's log shows them when a drive fails with UAS. A drive that supports only UAS then does not work. Written `/BOTID:vvvv:pppp`; the digits are hexadecimal. In the settings file the two numbers are written as one: `0x` and eight hexadecimal digits, the vendor's four first. | `RdcUsbDosBotDrive` |
| `/UASBIOS` | Allow UAS at USB 3 speed also for a disk the BIOS already uses. Without this switch, such a disk works the older way. | `RdcUsbDosUasBiosDisks` |
| `/NOSER` | Leave CDC ACM, FTDI, PL2303, CP210x and CH34x devices alone, making otherwise unclaimed devices available to `RDCUXFER`, which needs a driver built with the interface it requires. `/NOSER` alone does not free conventional memory: the serial code and buffers, about 5 KB, stay resident unless `/WIN` is given or interrupts are off (`/POLL` or `RdcUsbUseInterrupts=0`) | `RdcUsbDosNoSerial` |
| `/NOSND` | Leaves USB sound and MIDI devices alone; `WINAUDIO`/`AUDIOWIN` gets no USB sound | `RdcUsbDosNoSound` |
| `/NOCAM` | Leaves USB cameras alone | `RdcUsbDosNoCamera` |
| `/NOXFER` | Reserves no transfer buffers, so programs such as `RDCUXFER` cannot make USB transfers of their own | `RdcUsbDosNoXfer` |
| `/NOBT` | Leaves the Bluetooth bridge for Windows off | `RdcUsbDosNoBt` |
| `/COM:n` | Start assigning the two USB serial ports at COM number `n`, one digit from 1 through 8. The default is 1. The driver skips numbers that the BIOS serial table already uses for COM1 to COM4. Programs use the assigned numbers through INT 14h. [RDCUSERP.EXE](dos-serial-view.md) lists the assignments. The BIOS serial table stays unchanged, so software that discovers ports from that table does not see these ports. `/COM1` controls the log | `RdcUsbDosComBase` |
| `/NOUHCI` | The driver leaves every UHCI controller (USB 1.1) to the computer's BIOS: it does not take it over, reset it or start it, and does not serve the devices plugged into it. The other controllers are served | `RdcUsbDisableControllers` |
| `/NOOHCI` | The same for every OHCI controller (USB 1.1) | `RdcUsbDisableControllers` |
| `/NOEHCI` | The same for every EHCI controller (USB 2.0) | `RdcUsbDisableControllers` |
| `/NOXHCI` | The same for every xHCI controller (USB 3) | `RdcUsbDisableControllers` |
| `/NOROUTE` | Leave Intel xHCI port routing as found. By default an eligible xHCI controller this driver owns takes its switchable ports from EHCI. | `RdcUsbDosNoRoute` |
| `/HC:list` | The driver serves only the USB controllers named in the list and leaves every other to the BIOS. The list names each controller by its PCI location, `bb:dd.f` (bus, device and function, in hexadecimal, as the driver's log and the DOS tool's `/H` write them), separated by commas with no space: `/HC:00:14.0` or `/HC:00:1d.7,00:1a.7`. At most sixteen locations, and the list at most 95 characters ("The switches that name controllers", below) | `RdcUsbDosControllers` |
| `/NOHC:list` | The driver leaves the USB controllers named in the list, in the same form, and serves the others: `/NOHC:00:1d.7` | `RdcUsbDosSkipControllers` |
| `/Q` | Quiet: while it loads the driver prints only error messages. Without `/Q` it prints its name, the USB controllers and devices it found, and the drive letters it reserved | `RdcUsbDosQuiet` |
| `/V` | Verbose: while it loads the driver also prints the details of how it loaded (the memory it took, the way it switches the processor, its self-test, its address) | `RdcUsbDosVerbose` |
| `/D` | The driver's log holds more: the debug lines of its USB code as well. The log goes where `/COM1` and `/S` say. On an xHCI controller the core does not read this setting, so the core's own log lines stay at its default verbosity; the driver's own debug lines are still added ("The settings the xHCI core reads", below) | `RdcUsbDebugLevel` |
| `/COM1` | The driver's log is sent to the first serial port (COM1, port `3F8h`) at 115,200 bits a second, 8 data bits, no parity, 1 stop bit, for another computer to record. Use it only on a computer that has that port | `RdcUsbDosLogCom1` |
| `/S` | The driver's log is also written on the text screen, as it happens, for finding where a computer stops. It writes over whatever program is on the screen | `RdcUsbDosLogScreen` |
| `/RTC` | Adds USB polls between the usual BIOS timer ticks, about eighteen per second. On a computer with a time stamp counter the RTC can offer up to 256 extra polls per second, subject to the driver's time budget. On a computer without one, extra polls are offered about 16 ms apart, up to four per BIOS tick. In either case, extra polls run only when DOS can be entered safely. It uses the periodic interrupt of the computer's real-time clock, and puts the clock back as it found it when the computer is restarted with Ctrl+Alt+Del and when Windows starts in 386 enhanced mode. The BIOS's own handler of that interrupt is called every time it comes. Without the switch the driver uses the real-time clock's interrupt only while a controller is polled, or for a moment after a USB interrupt that arrived while DOS could not be entered, and not with `/NORTC` or `/NORTCCHK` (on a 386 or a 486 it still reads the clock's time, see `/NORTCCHK`). `/RTC:A` is the same as `/RTC`. `/RTC:C` is `/RTC` with the BIOS's handler called only while it may have work to do (a wait or an alarm it was asked for), for a computer whose BIOS is found not to bear being called on every interrupt; on other computers use `/RTC` | `RdcUsbDosRtc` |
| `/XFERPOOL:n` | Reserve n KB for generic USB transfer buffers (128 to 256 KB, default 128 KB). Decimal values are clamped to that range and rounded down to a multiple of 4 KB. The last valid value wins. Where this memory does not fit beside the pool, as at `/POOL:6592`, the driver may do without it. | `RdcUsbDosXferPoolKB` |
| `/POOL:n` | The size of the memory the driver keeps for its USB controllers and devices, in KB, 1536 to 6592. Without the switch it is 3840; with sound and cameras both left out it is 1536 on a computer with no USB 3 (xHCI) controller and 2560 with one, and stays 3840 with two or more or with `/PCIHP` (Thunderbolt and USB4, unless left out, count as one more controller). The driver takes it from extended memory (XMS) while it loads, with its own code. A value outside 1536 to 6592 is taken as the nearest of the two, and one that is not a multiple of 4 is rounded down to one. A larger pool is for more USB devices than the default serves, a smaller one for fewer (see [Known limits of the DOS driver](dos-driver-limits.md), "How many controllers and devices"). `/POOL:` with no number is passed over | `RdcUsbDosPoolKB` |
| `/NORTCCHK` | On a computer without a time stamp counter (a 386 or a 486) the driver reads the time of the computer's real-time clock at most once every 30 seconds, to see whether a program made the timer run faster (`dos-driver-limits.md`, "A program that speeds up the timer"). `/NORTCCHK` turns that check off: the driver then does not read the clock chip at all (without `/RTC`), so it leaves the NMI mask and the chip's selected register as the BIOS or a program set them, and it no longer writes to its log that the timer ran faster. The log says at the start that the check is off. On a computer with a time stamp counter there is no such check. On every computer the switch also does what `/NORTC` does: no extra polls on the real-time clock unless `/RTC` is given | `RdcUsbDosNoRtcCheck` |
| `/MULTITT` | A high-speed USB hub (USB 2.0) that has a transaction translator for each of its ports is put into its setting with a translator per port when the driver finds it, so that the full- and low-speed devices behind it (keyboards, mice, USB 1.1 disks) each use their own port's translator instead of sharing one for the whole hub. Without the switch every hub runs with one translator, the default. A hub that refuses the setting stays on one translator. Only hubs behind an EHCI controller are concerned; a hub with one translator is not changed. It is rdc-usb-core's setting `RdcUsbHubMultiTt`: 0 without the switch, 1 with it. On an xHCI controller the core does not read this setting, so the switch has no effect there: an xHCI hub's translator is chosen from the hub's own descriptor ("The settings the xHCI core reads", below) | `RdcUsbHubMultiTt` |
| `/WINVXD:n` | Selects a companion VxD for the enhanced-mode handover. Use `/WINVXD:30` for Windows 3.0 or `/WINVXD:31` for Windows 3.1x. Load the driver with `DEVICE=` for this; loaded high, it stops and restarts around Windows as without a selector. Setup adds the switch itself. Without a selector the DOS driver stops for enhanced mode and restarts on return. | `RdcUsbDosWinVxd` |
| `/NOVXD` | Keep the DOS driver's normal USB service and its stop and restart on the enhanced-mode broadcasts. Suppress loading the companion VxD, even with a selector. | `RdcUsbDosNoVxd` |
| `/WIN` | Turns off USB service in DOS and requires an image selector and a handover block in conventional memory. The DOS driver reads the PCI inventory, reserves empty DOS drive slots and leaves USB service off in DOS. It offers eligible controllers at enhanced-mode startup and leaves USB service off when DOS resumes. If the block lies outside conventional memory, as when `DEVICEHIGH` loads the driver into upper memory, or if `/NOVXD` is given, the driver displays an error and refuses to initialize before accessing USB controllers. | `RdcUsbDosWin` |
| `/IRQ` | The driver uses USB controller interrupts alongside polling. This is the default; the switch is accepted so that older lines keep working. It can share a level-triggered PCI interrupt with another device and passes interrupts from that device to the previous handler. If it gives up a shared interrupt, it disables INTx on its USB controllers and polls them while the PIC line stays open for the other device. A controller that can't be used by interrupt is polled, with the extra polls of `/RTC`. See [the limits](dos-driver-limits.md#shared-pci-interrupts-irq) | `RdcUsbUseInterrupts` |
| `/POLL` | The driver uses no controller's interrupt. It polls the controllers, with the extra polls of `/RTC` | `RdcUsbUseInterrupts` |
| `/NORTC` | The driver does not use the real-time clock's interrupt unless `/RTC` is given. A polled controller is then served about eighteen times a second. Under a program that halts the processor inside DOS, such as FreeDOS's FDAPM, keys can be lost, also where the controller's interrupt is used | `RdcUsbDosRtc` |
| `/NOTB` | Leaves Thunderbolt and USB4 host interfaces without a connection manager handle. With `/PCIHP`, the driver still watches eligible PCI Express hot-plug ports | `RdcUsbDosNoTb` |
| `/NOTBPCIE` | Prevents the driver's connection manager from creating new PCI Express tunnels. USB3 tunnelling remains available. A firmware connection manager can still create PCI Express tunnels | `RdcUsbDosNoTbPcie` |
| `/NOTBUSB` | Prevents the driver's connection manager from creating USB3 tunnels. PCI Express tunnelling remains available, including for a Thunderbolt 3 dock's xHCI controller | `RdcUsbDosNoTbUsb` |
| `/NVME` | Serve NVMe drives in Thunderbolt and USB4 docks. Without it the driver leaves them alone, and `/NOTB` and `/NOTBPCIE` leave them alone too | `RdcUsbDosNvme` |
| `/NOINI` | Skips reading `RDCUSBD.INI` for this startup. | - |
| `/PCIHP` | Watches up to 16 hot-plug-capable PCI Express ports even if the driver serves no Thunderbolt or USB4 host. An xHCI, EHCI or OHCI controller plugged into a watched port can be started after loading | `RdcUsbDosPciHotplug` |

The driver logs the Thunderbolt and PCI Express hot-plug switches given at loading.

### Selecting an enhanced-mode companion

1. Load the DOS driver in conventional memory with `DEVICE=`.
2. Use `/WINVXD:30` with `RDCUW30.386` for Windows 3.0, or `/WINVXD:31` with
   `RDCUENH.386` for Windows 3.1x. Use a separate launch configuration for
   each Windows version.
3. Put the selected file beside the DOS driver on media Windows can read
   while DOS USB service is stopped. Put the Windows loader on media
   Windows can read then as well. Unless you use `/NOVXD`, the driver
   refuses enhanced-mode startup if it serves either drive or cannot
   determine whether it serves the companion's drive.

With the companion, USB keyboards, disks, CD drives and, where
`RDCUMOUS.DRV` is the mouse driver, mice work in 386
enhanced mode ([what works there](dos-driver-limits.md#windows-in-386-enhanced-mode)).
Where the driver cannot be sure that it is safe to take the controllers
back after Windows, USB stays off until the computer is restarted.

The switches of `RDCULAP.SYS`, the driver for built-in touch pads and touch screens, are in [its own page](dos-builtin-devices.md#switches-of-rdculapsys).

## The settings the xHCI core reads

The driver hands rdc-usb-core's settings table to every controller core, one entry per setting, and each core checks the whole table and reads the entries it uses. Of the entries a key or switch sets, the xHCI core reads four: `RdcUsbXhciCommandTimeoutMs`, the command timeout, which `/XHCITO:n` can set; `RdcUsbXhciPacketAlign` and `RdcUsbXhciDoorbellReadback`, which `/XPALIGN:n` and `/XDBREAD:n` can set (the table above); and `RdcUsbIsoQueueMs`, described below. It also checks `RdcUsbXhciExtendedTbc`, which the driver leaves unset. The core defaults to 5,000 ms when the timeout is unspecified. It reads none of the others: `RdcUsbDebugLevel` (written by `/D`) and `RdcUsbHubMultiTt` (written by `/MULTITT`) do not reach it, so on an xHCI controller `/D` does not raise the core's log verbosity and `/MULTITT` does not choose a hub's translator; `RdcUsbMaxPciBus` is the host's own discovery and `RdcUsbOhciOutPackets` is the OHCI test build's.

`RdcUsbIsoQueueMs` in `RDCUSBD.INI` requests 320 ms of isochronous queue
capacity per pipe by default. OHCI and xHCI size their queues from this request,
and so does EHCI for high-speed devices. UHCI, and EHCI for full-speed devices
behind a hub, keep their usual queue. The actual capacity depends on the
endpoint, the controller and the memory left in the driver's pool (`/POOL:n`).
Where the pool is short, xHCI and EHCI try their usual queue and OHCI refuses
the pipe. The driver's
`RdcUsbXhciExtendedTbc` setting is absent, so the core leaves Extended TBC off.

## The driver's log

The driver keeps a log of what it does: the controllers it starts, each device plugged in or unplugged, each error. Without a switch the log goes to debug port `E9h`. `/COM1` sends it to the first serial port in place of that; `/S` also writes it on the text screen; `/D` puts more into it. The lines the driver prints while it loads are in the log whichever of `/Q` and `/V` is set, except with `/COM1`, where those lines stay on port `E9h` and only the rest of the log is sent to the serial port.

The USB serial port assignment line is omitted with `/Q`.

```
RDCUDOS: USB serial ports as COM2 COM3
```

With `/Q` the lines that say a USB controller was left alone (a controller whose registers are above 4 GB, of a type `/NOUHCI`, `/NOOHCI`, `/NOEHCI` or `/NOXHCI` leaves, or one `/HC:`, `/NOHC:` or `/NOMSC` leaves) are not printed; they are in the log.

## The switches that leave a controller type to the BIOS

`/NOUHCI`, `/NOOHCI`, `/NOEHCI` and `/NOXHCI` do what WINUSB's switches of these names do: the controllers of that type stay the BIOS's, with the devices on them. A USB keyboard or a USB disk the BIOS serves on such a controller goes on working as the BIOS serves it; a device plugged into it after the driver has loaded is served by nobody. Windows 3.x in 386 enhanced mode may read such a USB disk wrongly. To prevent this, add `DEVICE=C:\DOS\SMARTDRV.EXE /DOUBLE_BUFFER` to CONFIG.SYS. Several may be given together. While it loads, the driver says which controllers it left.

```
RDCUDOS: xHCI at 00:14.0: left to the BIOS (/NOXHCI)
```

A list that cannot be read is named in the message with its own switch
(`/HC:` or `/NOHC:`).

During normal DOS USB startup, if no USB controller starts, the driver says `RDCUDOS: no USB controller started` and does not stay in memory. If it is watching PCI Express hot-plug ports, it stays in memory and says `RDCUDOS: no USB controller started; PCI Express hot plug watched`. An EHCI controller and the UHCI or OHCI controllers that share its ports are of different types: `dos-driver-limits.md`, "An EHCI controller and its companions".

## The switches that name controllers

`/HC:` and `/NOHC:` name individual controllers. Use them to choose which controllers this driver serves and which stay with the BIOS. A controller left so is not taken: the driver writes nothing to it, does not take it from the BIOS and does not serve the devices on it. While it loads, the driver says each one it left.

```
RDCUDOS: xHCI at 00:14.0: left alone (/NOHC)
RDCUDOS: EHCI at 00:1a.7: left alone (not named by /HC)
```

An EHCI controller and the UHCI or OHCI controllers on the same PCI device (its companions, which share its ports) are served or left together. A list that names the EHCI controller names them all, and `/HC:` naming one of the companions serves the EHCI controller and all its companions. `/NOHC:` naming a companion and not its EHCI controller is not obeyed: the driver serves them all and says so in its log.

A controller that both `/HC:` and `/NOHC:` name, itself or through its EHCI controller, is left. Either switch given twice is read as one list, the second joined to the first.

A list the driver cannot read (a location not of the form `bb:dd.f`, a space inside the list, a comma too many, more than sixteen locations, more than 95 characters, or the switch with no list) makes the driver take no USB controller at all, since it cannot know which ones were meant: it says `RDCUDOS: /NOHC: its list cannot be read; no USB controller taken` and does not stay in memory. A location where there is no USB controller is passed over, with a line in the log.

## USB Attached SCSI settings

The USB Attached SCSI settings are in the Storage table in
[the DOS settings file](dos-settings-file.md).

## Another DOS USB driver

1. Remove WINUSB or any other DOS USB driver before running Setup. Setup
   refuses a known driver with exit code 5 and names the file where it found
   the entry.
2. Use `/HC:` and `/NOHC:` to select the controllers the driver takes from
   the BIOS.

## What the switches that leave devices alone do not do

`/NOHID`, `/NOKBC` and `/NOMSC` do what WINUSB's switches of these names do: they leave the devices alone, not the controller. The driver takes every USB controller it serves from the computer's BIOS, with these switches as without them. A USB keyboard or mouse that the BIOS itself served before the driver loaded stops working when the driver loads, and with `/NOHID` or `/NOKBC` nothing serves it afterwards: use a keyboard the computer has without USB, or do not set the switch.

With `/NOMSC` a USB disk that was plugged in when the computer started and that the BIOS serves is different where the BIOS says which controller it is on (the EDD 3.0 device path of its disk, which some BIOSes give): that controller and its companions are left to the BIOS, so that the disk and its letter go on working through the BIOS, and the devices on that controller are not served by this driver. The driver's log says which BIOS disk named which controller. Where the BIOS says nothing of the kind, the same holds as for the other switches: a USB disk that DOS gave a letter through the BIOS stops working once the driver has loaded, and the log says that the BIOS named no controller. The letters the driver reserves (two, or the number of `/R:n`) are still reserved with `/NOMSC`, and hidden, since no disk ever comes to them; `/R:1` keeps them to one.

## In the text manual

The package's text manuals, the files of `MANUALS`, are assembled from these blocks (`scripts/rdcu-manual.py`); edit its text here.

<!-- MANUAL SWITCHES.TXT 1 -->
```text
The switches of the DOS driver
------------------------------

  1. Put switches after RDCUDOS.SYS in CONFIG.SYS or, if FreeDOS uses
     it, FDCONFIG.SYS. Start each switch with "/".

     DEVICE=C:\RDCU\RDCUDOS.SYS /R:4 /SPEED:150

  2. Restart to load the new switches.

Capitals and small letters are the same. A switch the driver does not
know is passed over without a message.

/R:n
  Reserves n drive letters for USB disks, 1 to 16. Without it the driver
  reserves two, and more when the USB disks present when the computer
  starts have more partitions. A USB disk plugged in later gets one of the
  reserved letters for each of its partitions, those DOS cannot read
  included, while there are any. A reserved letter with no disk is hidden:
  DOS answers "Invalid drive specification" for it until a disk is plugged
  in.

/SPEED:n
  The pointer speed of USB mice, in percent, 25 to 400; 100 without the
  switch. /SPEED:50 halves the pointer's motion, /SPEED:200 doubles it. A
  value outside 25 to 400 is taken as the nearest of the two. The wheel and
  the buttons are not changed. /SPEED: with no number is passed over.

/XHCITO:n
  Sets the xHCI command timeout in milliseconds, from 1,000 through
  60,000. The default is 5,000 ms. The last decimal value wins, and a
  value outside the range selects the default. Missing or non-decimal
  values are ignored. /V logs the effective timeout at loading.

/XPALIGN:n
  Ends xHCI bulk and interrupt transfers on a whole packet burst where
  the transfer ring wraps. 0 is off, 1 (the default) is on for the
  Renesas uPD720201 and uPD720202 only, and 2 is on for every xHCI
  controller, at your own risk. A value above 2 is read as 1. The last
  decimal value wins. In RDCUSBD.INI the key is RdcUsbXhciPacketAlign.

/XDBREAD:n
  Reads an xHCI endpoint doorbell back after each write to it. 0, 1 and
  2 are as for /XPALIGN:n, and 1 is the default. In RDCUSBD.INI the key
  is RdcUsbXhciDoorbellReadback.

/NOHID
  USB keyboards, mice and tablets are not served. USB disks are.
  Generic transfers to HID interfaces are also unavailable with /NOHID.
  Boot keyboard interfaces are never eligible for generic transfers.

/NOKBC
  The driver writes no keys or mouse data to the keyboard controller: no
  USB keyboard types in DOS and no USB mouse sends PS/2 mouse data, while
  the devices stay attached; programs using the driver's INT 33h mouse still
  get it. For a computer where the driver's use of the keyboard controller
  disturbs the built-in keyboard.

/NOMSC
  USB disks and sticks are not served. USB keyboards and mice are. A USB
  disk the BIOS serves stays the BIOS's where the BIOS says which
  controller it is on (see "What the switches that leave devices alone do
  not do").

/NOUAS
  Do not use UAS. Every USB disk works the older way (Bulk-Only). A drive
  that can only do UAS does not work then.

/BOTID:vvvv:pppp
  Do not use UAS for this drive model. Give its vendor and product number,
  four digits each. The driver's log shows them when a drive fails with
  UAS. A drive that supports only UAS then does not work.
  The digits are hexadecimal. In RDCUSBD.INI the two numbers are written
  as one: 0x and eight hexadecimal digits, the vendor's four first
  (RdcUsbDosBotDrive).

/UASBIOS
  Allow UAS at USB 3 speed also for a disk the BIOS already uses. Without
  this switch, such a disk works the older way.

/NOUHCI
  The driver leaves every UHCI controller (USB 1.1) to the computer's BIOS:
  it does not take it over, reset it or start it, and does not serve the
  devices plugged into it. The other controllers are served.

/NOOHCI
  The same for every OHCI controller (USB 1.1).

/NOEHCI
  The same for every EHCI controller (USB 2.0).

/NOXHCI
  The same for every xHCI controller (USB 3).

/NOROUTE
  Leave Intel xHCI port routing as found. By default an eligible xHCI
  controller this driver owns takes its switchable ports from EHCI.

/HC:list
  The driver serves only the USB controllers named in the list and leaves
  every other to the BIOS. The list names each controller by its PCI
  location, bb:dd.f (bus, device and function, in hexadecimal, as the
  driver's log and the DOS tool's /H write them), separated by commas with
  no space: /HC:00:14.0 or /HC:00:1d.7,00:1a.7. At most sixteen locations,
  and the list at most 95 characters (see "The switches that name
  controllers").

/NOHC:list
  The driver leaves the USB controllers named in the list, in the same
  form, and serves the others: /NOHC:00:1d.7.

/Q
  Quiet: while it loads the driver prints only error messages. Without /Q
  it prints its name, the USB controllers and devices it found, and the
  drive letters it reserved.

/V
  Verbose: while it loads the driver also prints the details of how it
  loaded (the memory it took, the way it switches the processor, its
  self-test, its address).

/D
  The driver's log holds more: the debug lines of its USB code as well. The
  log goes where /COM1 and /S say. The xHCI core's own verbosity stays
  at its default.

/COM1
  The driver's log is sent to the first serial port (COM1, port 3F8h) at
  115,200 bits a second, 8 data bits, no parity, 1 stop bit, for another
  computer to record. Use it only on a computer that has that port.

/S
  The driver's log is also written on the text screen, as it happens, for
  finding where a computer stops. It writes over whatever program is on
  the screen.

/RTC
  Adds polls between BIOS ticks (about 18 per second) when DOS can be
  entered safely and the budget allows. With a time stamp counter the RTC
  offers up to 256 extra polls per second. Without one it offers up to four
  per BIOS tick, about 16 ms apart at its usual rate.

  The driver uses the periodic interrupt of the real-time clock and
  puts the clock back as it found it on a Ctrl+Alt+Del restart and when
  Windows starts in 386 enhanced mode. The BIOS's own handler of that
  interrupt is called every time it comes. Without the switch the driver
  uses the real-time clock's interrupt only while a controller is polled,
  or for a moment after a USB interrupt that arrived while DOS could not
  be entered, and not with /NORTC or /NORTCCHK (on a 386 or a 486 it still
  reads the clock's time, see /NORTCCHK).

  /RTC:A is the same as /RTC.
  /RTC:C is /RTC with the BIOS's handler called only while it may have work
  to do (a wait or an alarm it was asked for), for a computer whose BIOS is
  found not to bear being called on every interrupt; on other computers use
  /RTC.

/XFERPOOL:n
  Reserve n KB for generic USB transfer buffers (128 to 256 KB, default
  128 KB). Decimal values are clamped to that range and rounded down to a
  multiple of 4 KB. The last valid value wins.
  At /POOL:6592 the transfer reservation falls back to 0 KB.

/POOL:n
  The size of the memory the driver keeps for its USB controllers and
  devices, in KB, 1536 to 6592. Without the switch it is 3840; with sound
  and cameras both left out it is 1536 on a computer with no USB 3 (xHCI)
  controller and 2560 with one, and stays 3840 with two or more or with
  /PCIHP (Thunderbolt and USB4, unless left out, count as one more
  controller). The driver takes it from extended memory (XMS) while it
  loads, with its own code. A value outside 1536 to 6592 is taken as the
  nearest of the two, and one that is not a multiple of 4 is rounded down
  to one. A larger pool is for more USB devices than the default serves,
  a smaller one for fewer (see LIMITS.TXT, "How many controllers and
  devices"). /POOL: with no number is passed over.

/NORTCCHK
  On a computer without a time stamp counter (a 386 or a 486) the driver
  reads the time of the computer's real-time clock at most once every 30
  seconds, to see whether a program made the timer run faster (see
  LIMITS.TXT, "A program that speeds up the timer, on a computer without
  a time stamp counter"). /NORTCCHK turns that check off: the driver then
  does not read the clock chip at all (without /RTC), so it leaves the
  NMI mask and the chip's selected register as the BIOS or a program set
  them, and it no longer writes to its log that the timer ran faster. The
  log says at the start that the check is off. On a computer with a time
  stamp counter there is no such check. On every computer the switch also
  does what /NORTC does: no extra polls on the real-time clock unless /RTC
  is given.

/MULTITT
  A high-speed USB hub (USB 2.0) that has a transaction translator for each
  of its ports is put into its setting with a translator per port when the
  driver finds it, so that the full- and low-speed devices behind it
  (keyboards, mice, USB 1.1 disks) each use their own port's translator
  instead of sharing one for the whole hub. Without the switch every hub
  runs with one translator, the default. A hub that refuses the setting
  stays on one translator. The switch applies to EHCI hubs. The xHCI
  core chooses a hub's translator from its descriptor. A hub with one
  translator is not changed. The setting RdcUsbHubMultiTt is 0 without
  the switch and 1 with it.

/IRQ
  The driver uses USB controller interrupts alongside polling. This is the
  default; the switch is accepted so that older lines keep working. It can
  share a level-triggered PCI line with another device. Interrupts from
  that device go to the previous handler. If the driver gives up a shared
  interrupt, it disables INTx on its USB controllers and polls them,
  leaving the PIC line open for the other device. A controller that can't
  be used by interrupt is polled, with the extra polls of /RTC.

/POLL
  The driver uses no controller's interrupt. It polls the controllers,
  with the extra polls of /RTC.

/NORTC
  The driver does not use the real-time clock's interrupt unless /RTC is
  given. A polled controller is then served about eighteen times a second.
  Under a program that halts the processor inside DOS, such as FreeDOS's
  FDAPM, keys can be lost, also where the controller's interrupt is used.


```
<!-- /MANUAL -->

<!-- MANUAL SWITCHES.TXT 2 -->
```text
The driver's log
----------------

The driver keeps a log of what it does: the controllers it starts, each
device plugged in or unplugged, each error. Without a switch the log goes
to the debug port E9h. /COM1 sends it to the first serial port instead.
/S also writes it on the text screen. /D puts more into it.

The messages the 16-bit part of RDCUDOS.SYS prints itself go to port
E9h even with /COM1. /Q and /V control what is printed on screen.
RDCUTRDO /L reads the driver's log ring.

With /Q the lines that say a USB controller was left alone (a controller
whose registers are above 4 GB, of a type /NOUHCI, /NOOHCI, /NOEHCI or
/NOXHCI leaves, or one /HC:, /NOHC:, /NOMSC or another USB driver leaves)
are not printed; they are in the log.


```
<!-- /MANUAL -->

<!-- MANUAL SWITCHES.TXT 3 -->
```text
The switches that leave a controller type to the BIOS
-----------------------------------------------------

/NOUHCI, /NOOHCI, /NOEHCI and /NOXHCI do what WINUSB's switches of these
names do: the controllers of that type stay the BIOS's, with the devices on
them. A USB keyboard or a USB disk the BIOS serves on such a controller
goes on working as the BIOS serves it; a device plugged into it after the
driver has loaded is served by nobody. Windows 3.x in 386 enhanced mode may
read such a USB disk wrongly. To prevent this, add
DEVICE=C:\DOS\SMARTDRV.EXE /DOUBLE_BUFFER to CONFIG.SYS. Several may be
given together. While it loads, the driver says which controllers it left:

  RDCUDOS: xHCI at 00:14.0: left to the BIOS (/NOXHCI)

During normal DOS USB startup, if no controller starts, the driver says
"RDCUDOS: no USB controller started" and unloads unless it has a PCI Express
hot-plug port to watch. If so, it adds "; PCI Express hot plug watched".
EHCI and its UHCI or OHCI companions are of different types (see LIMITS.TXT,
"An EHCI controller and its companions").


```
<!-- /MANUAL -->

<!-- MANUAL SWITCHES.TXT 4 -->
```text
The switches that name controllers
----------------------------------

/HC: and /NOHC: name individual controllers. Use them to choose which
controllers this driver serves and which stay with the BIOS. The driver
writes nothing to a controller it leaves to the BIOS and does not
serve the devices on it. While it loads, the driver says each one it left:

  RDCUDOS: xHCI at 00:14.0: left alone (/NOHC)
  RDCUDOS: EHCI at 00:1a.7: left alone (not named by /HC)

An EHCI controller and the UHCI or OHCI controllers on the same PCI device
(its companions, which share its ports) are served or left together. A list
that names the EHCI controller names them all, and /HC: naming one of the
companions serves the EHCI controller and all its companions. /NOHC: naming
a companion and not its EHCI controller is not obeyed: the driver serves
them all and says so in its log.

A controller that both /HC: and /NOHC: name, itself or through its EHCI
controller, is left. Either switch given twice is read as one list, the
second joined to the first.

A list the driver cannot read (a location not of the form bb:dd.f, a space
inside the list, a comma too many, more than sixteen locations, more than
95 characters, or the switch with no list) makes the driver take no USB
controller at all, since it cannot know which ones were meant: it says
"RDCUDOS: /NOHC: its list cannot be read; no USB controller taken" and does
not stay in memory. A location where there is no USB controller is passed
over, with a line in the log.


```
<!-- /MANUAL -->

<!-- MANUAL SWITCHES.TXT 5 -->
```text
What the switches that leave devices alone do not do
----------------------------------------------------

/NOHID, /NOKBC and /NOMSC leave devices alone while the driver still
takes over its controllers. BIOS USB keyboards and mice on those
controllers stop working at load time. With /NOHID or /NOKBC, use a
non-USB keyboard or leave the switch off.

With /NOMSC, the driver leaves a BIOS USB disk's controller and its
companions to the BIOS if the disk's EDD 3.0 device path identifies
the controller. The disk keeps its letter and this driver serves no
devices on that controller. Without that path, the disk stops working
when the driver takes over. The log names the controller for each disk
or says the BIOS named none. Reserved letters stay hidden and empty.
Use /R:1 to reserve just one.

```
<!-- /MANUAL -->
