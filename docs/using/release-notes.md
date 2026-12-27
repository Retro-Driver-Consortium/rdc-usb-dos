# Release notes

The first release of the Retro Driver Consortium USB drivers for DOS and Windows 1 to 3 includes the driver, installer and tools, and the drivers for Windows 3.x in 386 enhanced mode.

RDC USB DOS is at the alpha stage. Expect bugs, and back up your data first.

## Driver and tools

- the DOS device driver `RDCUDOS.SYS` with its core image `RDCUCORE.BIN`, and the CD device `RDCUCD.SYS` for MSCDEX and SHSUCDX;
- the DOS programs `RDCUTRDO.EXE` (the driver's status, the USB tree and safe removal), `RDCUBNCH.EXE` (the disk read benchmark), `RDCUXFER.EXE` (your own control, bulk and interrupt transfers to a USB device), `RDCUSERP.EXE` (lists USB serial ports and shows or changes their configured rates), and `RDCUMKB.EXE` (the maker of a start floppy or partition) with `RDCUBOOT.BIN` and `RDCUCORE.BIN`;
- the Windows 3.x mouse driver `RDCUMOUS.DRV`, the wheel helper `RDCUWHL.EXE` and the opt-in communications driver `RDCUCOMM.DRV` with its service task `RDCUCSV.EXE`.
- the USB Tree in three versions: `RDCUTR16.EXE` for Windows 3.x, `RDCUTR12.EXE` for Windows 1.0x and 2.x, and `RDCUTRFS.EXE` for DOS.
- the sound drivers `RDCUSND.DRV` and `RDCUBEEP.DRV`, the sound test program `RDCUATST.EXE`, the mixer `RDCUMIX.EXE` and the camera program `RDCUCAM.EXE`.
- `RDCUWAPI.COM`, for programs written for WINUSB's programming interface;
- `SETUP.EXE`, which takes your choices in Windows 3.0, 3.1 and 3.11 and starts the installer;
- the installer `RDCUINS.EXE` and the uninstaller `RDCUUNI.EXE`, with the group maker `RDCUGRP.EXE`, and the installation file `OEMSETUP.INF` for Windows Setup.

## The systems

- MS-DOS 5.0 to 8.0 and FreeDOS. MS-DOS 7.x as the MS-DOS mode of an installed Windows 95 or 98 is served, and the driver hands the controllers to Windows before it starts. Windows ME has no MS-DOS mode, and its start loads no real-mode driver from `CONFIG.SYS`; with Windows ME, MS-DOS 8.0 started from the Windows ME start disk is served.
- Windows 1.0x and 2.x in real mode.
- Windows 3.0 in real and standard mode, and Windows 3.1 in standard mode.
- Windows 3.0 and 3.1 in 386 enhanced mode, and Windows for Workgroups 3.11: USB keyboards, mice, disks, sticks and CD and DVD drives work there, through `RDCUW30.386` (Windows 3.0) or `RDCUENH.386`. USB sound, MIDI and cameras work there too where you choose those parts, and serial ports, where chosen, for DOS programs. See [Windows in 386 enhanced mode](dos-driver-limits.md#windows-in-386-enhanced-mode).
- This release has no native Windows 95 driver. For Windows 95 and later, and Windows NT, use rdc-usb-windows.

### What works on which system

<!-- matrix -->

| Feature | DOS | Windows 1 and 2 | 3.0 real | 3.0 standard | 3.1 standard | 3.0 enhanced | 3.1 and 3.11 enhanced |
|---|---|---|---|---|---|---|---|
| Keyboards | Yes | Yes | Yes | Yes | Yes | Yes | Yes |
| Mice | Yes | Part <sup>1</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> |
| Mouse wheel | Yes | Part <sup>2</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> |
| Tablets | Yes | Part <sup>4</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> |
| Disks and sticks | Yes | Yes | Yes | Yes | Yes | Yes <sup>5</sup> | Yes <sup>5</sup> |
| UAS drives | Yes <sup>6</sup> | Yes <sup>6</sup> | Yes <sup>6</sup> | Yes <sup>6</sup> | Yes <sup>6</sup> | No <sup>5</sup> | No <sup>5</sup> |
| CD and DVD drives | Yes <sup>7</sup> | Yes <sup>7</sup> | Yes <sup>7</sup> | Yes <sup>7</sup> | Yes <sup>7</sup> | Yes <sup>7</sup> | Yes <sup>7</sup> |
| Starting from a USB disk | Yes | Yes | Yes | Yes | Yes | No <sup>8</sup> | No <sup>8</sup> |
| Safe removal | Yes | Yes | Yes | Yes | Yes | Yes | Yes |
| Serial ports | Yes | Part <sup>4</sup> | Yes <sup>9</sup> | Part <sup>4</sup> | Yes <sup>9</sup> | Part <sup>4</sup> | Part <sup>4</sup> |
| Sound | Yes <sup>10</sup> | Part <sup>4</sup> | Part <sup>11</sup> | Part <sup>11</sup> | Yes <sup>11</sup> | Part <sup>16</sup> | Yes <sup>16</sup> |
| MIDI | Yes | Part <sup>4</sup> | Part <sup>11</sup> | Part <sup>11</sup> | Yes <sup>11</sup> | Part <sup>16</sup> | Yes <sup>16</sup> |
| Cameras | Yes | Part <sup>4</sup> | Yes | Yes | Yes | Yes | Yes |
| Thunderbolt and USB4 docks | Yes <sup>12</sup> | Yes <sup>12</sup> | Yes <sup>12</sup> | Yes <sup>12</sup> | Yes <sup>12</sup> | No | No |
| Your own USB transfers | Yes | Part <sup>4</sup> | Yes | Yes | Yes | No | No |
| WINUSB programs' interface | Part <sup>15</sup> | Part <sup>4</sup> | Part <sup>15</sup> | Part <sup>15</sup> | Part <sup>15</sup> | Part <sup>13</sup> | Part <sup>13</sup> |
| USB Tree | Yes | Yes | Yes | Yes | Yes | Yes | Yes |
| WINAUDIO/AUDIOWIN sound on a USB device | Yes | Part <sup>4</sup> | Part <sup>4</sup> | No <sup>14</sup> | Yes | No | No |

1. Windows 2.03's pointer follows a USB mouse; Windows 1.04 shows none with only a USB mouse.
2. The wheel types cursor keys.
3. With RDCUMOUS.DRV and, for the wheel, RDCUWHL.EXE. Setup can set both up.
4. For DOS programs only.
5. Over Bulk-Only. A drive that has only UAS is not served in this mode.
6. At high speed, on EHCI and xHCI controllers.
7. Load RDCUCD.SYS and MSCDEX or SHSUCDX in DOS, before Windows starts.
8. Windows is not started in this mode from a USB disk the driver serves.
9. With the communications driver (Setup's /COMM).
10. For programs written for this driver. Sound Blaster programs need WINAUDIO/AUDIOWIN.
11. Wave and MIDI: standard mode, Windows 3.1 or 3.0 with the Multimedia Extensions (/STD). Else 3.0 has beeps, synthesizer voices and, in real mode, system sounds.
12. The USB devices on the dock only.
13. The driver's status, the USB tree, disks and safe removal.
14. WINAUDIO/AUDIOWIN cannot run Windows 3.0 in standard mode.
15. Through RDCUWAPI.COM, without WINUSB's transfer and raw write calls.
16. With the Sound and MIDI part chosen in Setup. Windows 3.0 needs the Multimedia Extensions.

Serial ports, sound, MIDI, cameras, Thunderbolt and USB4, your own transfers and Bluetooth are parts you choose in Setup.

<!-- /matrix -->

## What the driver does

- **USB controllers.** UHCI, OHCI, EHCI and xHCI, with hubs and support for plugging in or removing devices while the driver runs.
- **USB input in DOS.** A USB keyboard types as a PS/2 keyboard does, with the lock keys' lights, the repeat rate set through INT 16h and Alt+Print Screen as SysRq. A USB mouse moves the pointer and scrolls with its wheel through INT 33h, with its speed set by `/SPEED:n`; a tablet or a USB touch screen is served through the same interface. A PS/2 keyboard and mouse on the same controller keep working; the driver does not drive them.
- **USB sticks and disks as DOS drives.** Up to four USB storage devices at a time, counting disks, sticks and CD and DVD drives together.
  - The driver reads MBR, extended and GPT partitions. DOS can mount FAT12 and FAT16, and can also mount FAT32 on MS-DOS 7.1, 8.0 and FreeDOS. Other recognized volumes can get a letter and label without DOS mounting their file systems. Drive letters are limited to the slots the driver reserves.
  - The driver handles sticks with 4,096-byte sectors and respects write protection. It notices when a card reader's medium is inserted, changed or removed, usually within a few seconds.
  - Safe removal writes the caches before stopping the device.
- **UAS drives.** The DOS driver prefers USB Attached SCSI (UAS) at high speed on EHCI and xHCI when the interface and available memory allow it.
  - A drive with a usable Bulk-Only interface can fall back to Bulk-Only when the driver can safely select it.
  - At other speeds, including SuperSpeed, and on other controllers, the driver uses Bulk-Only where the drive offers it. A UAS-only drive at SuperSpeed is unsupported.
- **A USB disk the BIOS numbered.** The driver takes it over and keeps its BIOS disk calls and its DOS letter working, where it can match the disk to what the BIOS read at boot. The disk DOS itself started from can be taken over too. For a blank disk without a boot signature, see the matching requirements under "Known limitations".
- **USB CD and DVD drives for MSCDEX and SHSUCDX,** through `RDCUCD.SYS`.
- **A log and the switches.** The log goes to port `E9h` by default. `/COM1` redirects it to COM1 and `/S` also writes it to the screen. The driver has a debug level and a quiet start. `/RTC` looks at the devices more often; `/POOL:n` sets the memory the devices take; a switch leaves one controller type, a named controller or a kind of device alone. The rest are in [The switches of the DOS driver](dos-driver-switches.md).
- **Suspend and standby.** In DOS, the driver stops its controllers before an APM suspend or standby and starts them again after it.
- **A restart.** When the driver sees Ctrl+Alt+Del through the BIOS keyboard intercept, or a program calls INT 19h, the driver asks its USB disks to flush their caches before stopping its controllers and handing them back to the BIOS. Use Ctrl+Alt+Del to restart. See [Restarting the computer](dos-driver-limits.md#restarting-the-computer) for limits on other restart methods.
- **Windows 1.0x and 2.x in real mode.** The keyboard, the sticks as drives and the wheel as cursor keys work, and the USB mouse is served through INT 33h. Windows 2.03's own pointer can follow a USB mouse already connected at boot or plugged in later. The DOS driver sends packets when Windows has registered a handler and enabled the BIOS pointing device.
- **Windows 3.0 in real and standard mode, and Windows 3.1 in standard mode.** The mouse driver `RDCUMOUS.DRV` moves Windows' pointer with a USB mouse (and with a PS/2 mouse and its three buttons beside it), and its wheel helper `RDCUWHL.EXE` scrolls the window under the pointer or starts autoscroll. The USB Tree `RDCUTR16.EXE` shows the driver and its controllers, the disks and partitions, the tree and the log, stops a storage device for removal, saves a report and sets the pointer speed.
- **USB sound and cameras in DOS and Windows 3.x real and standard mode.** USB audio playback and recording, MIDI input and output and mixer controls in DOS and, with `RDCUSND.DRV`, in Windows 3.1 and Windows 3.0 with the Multimedia Extensions in standard mode (Windows 3.0 without them has beeps, system sounds and voice calls); pictures and video from USB cameras. In 386 enhanced mode they work where you choose those parts. See [Sound in DOS and in Windows 3.x](sound.md) and [USB cameras in DOS and in Windows 3.x](cameras.md).
- **The installer and the uninstaller.** `RDCUINS.EXE` copies the files, updates `CONFIG.SYS` and makes the applicable Windows changes. When CD support is enabled, Setup updates an existing MSCDEX line in `AUTOEXEC.BAT` or adds one if it finds `MSCDEX.EXE`. Setup skips that edit when it detects Windows 95, 98 or ME from the DOS startup disk. Setup saves the original files. `RDCUUNI.EXE` undoes the installation and preserves an existing USB boot setup unless you undo it separately.
- **The DOS tool and the benchmark.** `RDCUTRDO.EXE` shows the driver's state, the tree, a device's descriptors, the controllers, the input devices, the disks, partitions and drive letters, and the log, and stops a storage device for removal. `RDCUBNCH.EXE` reads a disk, a disk of the driver raw, or a new file, and says how fast.
- **Your own USB transfers.** `RDCUXFER.EXE` sends control, bulk and interrupt
  transfers to USB devices that no class driver serves. It also supports queued
  reads and measures bulk throughput. It needs interface 0.9 or later in major 0.
  `RDCUDOS.SYS` publishes interface 0.13. Use `/XFERPOOL:n` to set how much
  memory the driver reserves for transfers.
- **WINUSB's programs on this driver.** `RDCUWAPI.COM` lets DOS and Windows 3.x programs written for WINUSB's programming interface work with this driver.
- **Starting DOS from a USB disk the BIOS cannot start.** `RDCUMKB.EXE` makes a start floppy or a small partition. `RDCUBOOT.BIN` finds the USB disk, serves it as the BIOS's first hard disk and starts DOS from it. `RDCUDOS.SYS` attempts to take over the disk as it loads. If it cannot match or serve drive `80h`, the driver does not install, and the loader may be unable to resume serving the disk. [Starting DOS from a USB disk](dos-boot.md) has the details and the limits.
- **USB serial ports.** The driver serves up to two USB serial ports through the BIOS and FOSSIL functions of INT 14h. It supports CDC ACM, FTDI, PL2303, CP210x and CH34x devices. In Windows 3.x real and standard mode, the [Windows 3.x communications driver](win3-comm.md) serves the PC serial and BIOS printer ports in those modes, and USB serial ports through `RDCUCSV.EXE` in Windows 3.1 standard mode and Windows 3.0 real mode. In 386 enhanced mode USB serial ports work for DOS programs, where you choose the serial ports.
- **Thunderbolt and USB4.** The driver finds supported host interfaces, works with firmware or its own connection manager, and handles PCI Express hot plug.
  - `/NOTB` leaves host interfaces alone. `/PCIHP` watches eligible PCI Express hot-plug ports even when the driver serves no Thunderbolt or USB4 host.
  - `/NOTBPCIE` and `/NOTBUSB` prevent the driver's connection manager from creating PCI Express and USB3 tunnels, respectively. Firmware can still create tunnels. See [Thunderbolt and USB4 docks in DOS](thunderbolt.md) for supported devices.

## Before you install

- A 386 or later with PCI and an XMS driver; DOS 5.0 to 8.0 or FreeDOS. DOS before 5.0 and Windows/386 2.x are not carried.
- The driver keeps 3,840 KB of extended memory for its pool by default, less with sound and cameras both left out, and takes 1,536 to 6,720 KB with `/POOL:n` ([The switches of the DOS driver](dos-driver-switches.md); [Known limits of the DOS driver](dos-driver-limits.md), "How many controllers and devices").
- Load the driver after the XMS driver and after the memory manager, in `CONFIG.SYS` (or `FDCONFIG.SYS` if FreeDOS uses it) ([Known limits of the DOS driver](dos-driver-limits.md), "Memory managers loaded or changed after the driver").
- The USB Tree's log and mouse speed are available in Windows 3.0 real or standard mode and Windows 3.1 standard mode. In 386 enhanced mode the USB Tree shows the devices and stops a storage device for removal. See [The Windows 3.x mouse driver and the wheel helper](win3-mouse.md) and [The USB Tree for Windows 3.x](usb-tree.md).
- An installed Windows 95 or 98: put `RDCUDOS.SYS` in `IOS.INI`'s `[SafeList]` (`RDCUINS /DOS` writes it) so that Windows keeps its own disk access and shows no performance warning ([Known limits of the DOS driver](dos-driver-limits.md), "Windows started from DOS"). Windows ME loads no real-mode driver from `CONFIG.SYS`, so the driver is not loaded there.
- Starting DOS from a USB disk: about 7 MB of memory for the loader alone and 11 MB with the driver at its default pool, a USB disk of 512-byte sectors, and a start floppy or partition of 512-byte sectors ([Starting DOS from a USB disk](dos-boot.md)).

## Installing

Extract the whole archive with its folders to a hard disk. In Windows 3.x, run `SETUP.EXE` in the top folder of the download ([Installing from Windows 3.x](dos-driver-install.md#installing-from-windows-3x)). In DOS:

1. Exit Windows to DOS and remove any other DOS USB driver. Change to the `DOS` folder of the download.
2. Run `RDCUINS.EXE`. Use `/STD` to set up the mouse driver, wheel helper and sound drivers for Windows 3.0 in real or standard mode or Windows 3.1 in standard mode. If you also start that installation in 386 enhanced mode, leave `/STD` off and choose the Sound and MIDI part. The mouse for 386 enhanced mode is set up without it, except where Setup keeps your mouse driver ([386 enhanced mode](dos-driver-install.md#386-enhanced-mode)).

   - Use `/COMM` to set up the communications driver and its service task.
   - Use `/DOS` to add the driver to eligible `CONFIG.SYS` configurations when Setup detects Windows 95, 98 or ME from the DOS startup disk. For Windows ME, start the computer from a DOS startup disk first and run Setup from there.
   - Use `/WAPI` to load `RDCUWAPI.COM` from `AUTOEXEC.BAT` if the program is available. Setup skips the edit when it detects Windows 95, 98 or ME from the DOS startup disk.
   - Use `/O` to pass switches to the driver.

3. Follow the Setup prompts. Setup adds the driver's line to eligible `CONFIG.SYS` configurations that load an XMS driver, after any V86 memory manager and earlier block device drivers. If Setup detects Windows 95, 98 or ME from the DOS startup disk, it adds the line only with `/DOS`. If Setup offers to make a floppy or partition start from a USB disk, choose whether to make one.
4. On FreeDOS, Setup writes to `FDCONFIG.SYS` and `FDAUTO.BAT` where they exist. If Setup says it wrote nothing, add a `DEVICE` line for the installed `RDCUDOS.SYS` yourself, after the XMS driver, any V86 memory manager and earlier block device drivers. Leave VCPI enabled if you use a V86 memory manager. See [Installing and removing the DOS driver](dos-driver-install.md#running-the-installer).
5. For USB CD or DVD drives in the MS-DOS mode of Windows 95 or 98, load MSCDEX in `DOSSTART.BAT` with `/D:RDCUCD01` and use `/L:` to select a drive letter past those reserved for USB disks. See [USB CD and DVD drives in DOS](dos-cd-drives.md).
6. Restart into a DOS configuration that loads the driver. On Windows ME, boot from the DOS startup disk again. Start Windows 3.0 with `WIN /R` for real mode or `WIN /S` for standard mode, and Windows 3.1 with `WIN /S` for standard mode.

To remove the driver:

1. Exit Windows. Remove `RDCUDOS.SYS` and `RDCUCD.SYS` lines you gave a menu number in `FDCONFIG.SYS`, and lines you added by hand in a menu block of `CONFIG.SYS`. Undo any `LASTDRIVE` change you made there solely for the USB CD drive. Remove hand-added MSCDEX or SHSUCDX lines for `RDCUCD01` from the startup batch file where you added them (`AUTOEXEC.BAT`, `FDAUTO.BAT` or `DOSSTART.BAT`). If a command also serves other CD drives, remove only the `RDCUCD01` device option and leave the other devices in place.
   Remove any `RDCUWAPI.COM` command you added by hand to `DOSSTART.BAT`.
2. Run `RDCUUNI.EXE` from DOS.
3. Review the changes it lists and confirm removal.
4. Restart the computer to unload the driver.

[Installing and removing the DOS driver](dos-driver-install.md) has the switches and what each program changes.

## Using it

- [The DOS tool](dos-tool.md): the driver's state, the tree, descriptors, the controllers, the input devices, the disks and partitions, the drive letters and the log, and safe removal.
- [The USB Tree for Windows 3.x](usb-tree.md): the same views in a window, a report to save, and the mouse speed.
- [The Windows 3.x mouse driver and the wheel helper](win3-mouse.md): the pointer, the wheel and autoscroll, and the helper's settings in `WIN.INI`.
- [USB CD and DVD drives in DOS](dos-cd-drives.md): the DOS startup entries and how to assign CD drive letters past the reserved ones.
- [The disk read benchmark](dos-benchmark.md): a drive, a disk of the driver raw, or a file written and read back.
- [WINUSB's programs on this driver](winusb-interface.md): what a WINUSB program finds through `RDCUWAPI.COM`, and what it does not.
- [Starting DOS from a USB disk](dos-boot.md): the maker, the loader and its settings file.
- [Sound in DOS and in Windows 3.x](sound.md) and [USB cameras in DOS and in Windows 3.x](cameras.md) cover the programs and settings.

## Settings

See [Using the drivers](README.md) for the switches and settings for the driver, installer, Windows tools, DOS tools, CD device and USB boot loader.

## Reporting a problem

1. To show the log kept in memory, run `RDCUTRDO /L`. To show the export with the log counts, run `RDCUTRDO /X`. Programs can read that export through function `0042h`.
2. Use the other views in [The DOS tool](dos-tool.md) to show the driver state, USB tree, descriptors, controllers, input devices, disks, partitions, drive letters and Thunderbolt or USB4 host interfaces.
3. In Windows 3.x, use the USB Tree's Save report command to write the views and log to a text file in real or standard mode. In 386 enhanced mode, the report has a refusal in the Event log section. See [The USB Tree for Windows 3.x](usb-tree.md).

The log goes to port `E9h` by default. `/COM1` sends it to the first serial port, `/S` also writes it on the text screen, `/D` adds detail, and `/Q` quiets the driver while it loads. See [The switches of the DOS driver](dos-driver-switches.md).

## Known limitations

The DOS driver's limits are in [Known limits of the DOS driver](dos-driver-limits.md), the loader's in [Starting DOS from a USB disk](dos-boot.md), and a dock's in [Thunderbolt and USB4 docks in DOS](thunderbolt.md). These are the limits a user meets first.

Not in this release:

- **386 enhanced mode:** Windows programs get no serial or printer port with `/COMM`.
- **386 enhanced mode:** Windows cannot be started from a USB disk that the driver serves.
- **386 enhanced mode:** do not use `FORMAT`, `DISKCOPY` or similar programs on USB drives.
- **386 enhanced mode:** USB may not work after a suspend until you leave Windows or restart the computer.
- **386 enhanced mode:** a USB controller card plugged in while Windows runs is not used until Windows ends.
- **Windows 95:** there is no Windows 95 driver in this release. The DOS driver serves the MS-DOS mode of an installed Windows 95 or 98 and hands the controllers to Windows when it starts. Windows ME has no MS-DOS mode; with Windows ME, only MS-DOS 8.0 started from the Windows ME start disk is served. The later Windows 95 Plug and Play VxD will support USB controllers, input and storage, sound, and USB serial ports through VCOMM.
- **Thunderbolt and USB4 dock limitations.** The driver does not serve dock NVMe drives, other non-USB PCI Express functions or UHCI controllers behind a tunnel. It does not provide DisplayPort output, host-to-host links, NVM upgrades or Secure Connect. See [Thunderbolt and USB4 docks in DOS](thunderbolt.md) for hardware and firmware requirements.
- **PS/2 keyboards and mice, touchpads over I2C, SMBus and PS/2, NVMe drives, PCI SD card readers and PCI relocation** are left out of the driver: it does not drive that hardware itself. A PS/2 keyboard and mouse keep working in DOS. The Windows mouse driver `RDCUMOUS.DRV` reads a PS/2 mouse through the BIOS.

Known problems:

- **Memory:** the driver needs a PC with 8 MB or more. A disk cache such as SMARTDRV and other programs that use extended memory need more on top. For USB in Windows 3.x 386 enhanced mode the PC should have 16 MB of memory. With less, Windows may start without USB, depending on the Windows version, the USB controllers, the parts you chose and the disk cache. USB normally works again in DOS after you leave Windows, except with `/WIN` ([memory](dos-driver-limits.md#how-much-memory-the-driver-needs)).
- Some USB 2.0 cameras may give no picture, most often in Windows 3.x 386 enhanced mode.
- **Windows 1.04** draws no pointer when `Microsoft Mouse (Bus or Serial)` is selected and only a USB mouse is connected.
- **On Windows 3.0** the fourth and fifth mouse buttons do nothing. On Windows 3.1 they type Alt+Left and Alt+Right when the wheel helper's `RdcUsbXButtons` setting is on, as it is by default ([The Windows 3.x mouse driver and the wheel helper](win3-mouse.md)).
- **A pool too small for the devices** refuses what does not fit: a controller or a device is left unserved, or a transfer fails. A larger pool can be given with `/POOL:n` ([Known limits of the DOS driver](dos-driver-limits.md), "How many controllers and devices").
- **The driver's tables** hold at most 16 USB controllers and 64 devices, and at most four storage devices at a time; a fifth disk gets no letter until one is unplugged ([Known limits of the DOS driver](dos-driver-limits.md)).
- **A USB controller whose registers are above 4 GB** is left alone: its devices are not served by the driver, and the log and the screen say so ([Known limits of the DOS driver](dos-driver-limits.md)).
- **No safe conventional-memory buffer for BIOS disk reads.** If a high load falls back to the driver's own buffer and the BIOS disk reads fail, the driver cannot take over the disk. Its BIOS-assigned letters can fail if the driver takes its controller. For an unread USB boot disk, the driver leaves the boot controller group to the BIOS if it can isolate the group. Otherwise it leaves all controllers to the BIOS and does not install.
  1. Replace `DEVICEHIGH=` with `DEVICE=` on the driver's line in the active boot configuration (`FDCONFIG.SYS` if FreeDOS uses it, otherwise `CONFIG.SYS`).
  2. Restart the computer.

  See [No safe conventional-memory buffer for BIOS disk reads](dos-driver-limits.md#no-safe-conventional-memory-buffer-for-bios-disk-reads).
- **A blank USB disk that the BIOS numbered.** With no boot signature, the driver can match the disk only if the BIOS identifies it as USB and exactly one USB disk matches both the sector count reported by the BIOS and the contents of the sectors read through the BIOS. The driver also checks whether any other BIOS disk could have the same sector count and leaves the disk to the BIOS if so. On a BIOS that does not identify USB disks, `FDISK` may lose access once the driver takes over the controller.
  1. To prepare such a disk, start DOS without the driver, or use a BIOS that identifies the disk as USB.
  2. Partition the disk before loading the driver on the original BIOS. A boot signature lets the driver compare the disk with what the BIOS read.

- **Removing a stick while DOS is writing to it, or before the driver stops it,** can lose data still held by DOS or a disk cache.
  1. Close all files on the device's drives.
  2. Stop the device with `RDCUTRDO /E d:` or the USB Tree's Safe removal command.
  3. Unplug it only when the tool says it can be removed safely. A DOS prompt alone does not show whether the caches are empty.

  The tool refuses before flushing if the device holds the drive DOS started from or if it cannot rule that out. The driver also refuses any USB device with a BIOS disk it serves, including one DOS did not start from, before flushing the device's caches or stopping it. This operation cannot flush DOS buffers for BIOS drives. `SMARTDRV /C` cannot make DOS independent of its start disk. If removal is refused for any of these reasons, leave the device connected until shutdown.

  If a cache flush fails, data may still be unwritten. The driver stops the device's drives only after every cache has been flushed. If stopping a drive fails, earlier drives on that device may already be stopped. Leave the device connected and retry `/E` or Safe removal. If the drive letter has disappeared, retry `/E` with the device's decimal ID from the USB tree.

  See [The DOS tool](dos-tool.md) and [The USB Tree for Windows 3.x](usb-tree.md).

- **A memory manager that starts the processor in virtual 8086 mode with its VCPI service turned off (`NOVCPI`)** is a limit, not a configuration the installer refuses: `RDCUDOS.SYS` then does not install, and the computer must be restarted with VCPI on. A disk the boot loader serves answers "not ready" once such a manager starts ([Known limits of the DOS driver](dos-driver-limits.md)).
- **A copy to or from a stick** that a suspend or standby interrupts may fail; let a copy finish before the computer sleeps.
- If you change USB sticks while Windows runs, drive letters can be different afterwards. Close all files before you change a stick, and check with DIR before you copy.
- If two USB sticks were written from the same image, do not swap them while the computer sleeps or while Windows starts.

## Licensing

The code of this repository is under the GNU General Public License version 2 or later (`LICENSE`); its documents are under the Creative Commons Attribution 4.0 International License (`LICENSE-docs.md`). rdc-usb-core, whose controller cores are built into the driver, is under the Mozilla Public License 2.0 (`README.md`, "Licence").

## In the text manual

The package's text manuals, the files of `MANUALS`, are assembled from these blocks (`scripts/rdcu-manual.py`); edit its text here.

<!-- MANUAL INSTALL.TXT 1 -->
```text
The systems
-----------

The DOS driver needs DOS 5.0 or later, a 386 or later with PCI, and
an XMS driver.

The driver needs a PC with 8 MB of memory or more in DOS. A disk cache such
as SMARTDRV and other programs that use extended memory need more on top.
For USB in Windows 3.x 386 enhanced mode the PC should have 16 MB of memory.
With less, Windows may start without USB, depending on the Windows version,
the USB controllers, the parts you chose and the disk cache. USB normally
works again in DOS after you leave Windows, except with /WIN.

What works on which system:

<!-- matrix text -->
                        DOS     Win     3.0     3.0     3.1     3.0     3.1+
                                1, 2    real    std     std     enh     enh
-------------------------------------------------------------------------------
Keyboards               Yes     Yes     Yes     Yes     Yes     Yes     Yes
Mice                    Yes     Part 1  Yes 3   Yes 3   Yes 3   Yes 3   Yes 3
Mouse wheel             Yes     Part 2  Yes 3   Yes 3   Yes 3   Yes 3   Yes 3
Tablets                 Yes     Part 4  Yes 3   Yes 3   Yes 3   Yes 3   Yes 3
Disks and sticks        Yes     Yes     Yes     Yes     Yes     Yes 5   Yes 5
UAS drives              Yes 6   Yes 6   Yes 6   Yes 6   Yes 6   No 5    No 5
CD and DVD drives       Yes 7   Yes 7   Yes 7   Yes 7   Yes 7   Yes 7   Yes 7
Start from a USB disk   Yes     Yes     Yes     Yes     Yes     No 8    No 8
Safe removal            Yes     Yes     Yes     Yes     Yes     Yes     Yes
Serial ports            Yes     Part 4  Yes 9   Part 4  Yes 9   Part 4  Part 4
Sound                   Yes 10  Part 4  Part 11 Part 11 Yes 11  Part 16 Yes 16
MIDI                    Yes     Part 4  Part 11 Part 11 Yes 11  Part 16 Yes 16
Cameras                 Yes     Part 4  Yes     Yes     Yes     Yes     Yes
Thunderbolt/USB4 docks  Yes 12  Yes 12  Yes 12  Yes 12  Yes 12  No      No
Own USB transfers       Yes     Part 4  Yes     Yes     Yes     No      No
WINUSB programs         Part 15 Part 4  Part 15 Part 15 Part 15 Part 13 Part 13
USB Tree                Yes     Yes     Yes     Yes     Yes     Yes     Yes
WINAUDIO/AUDIOWIN sound Yes     Part 4  Part 4  No 14   Yes     No      No

 1. Windows 2.03's pointer follows a USB mouse; Windows 1.04 shows none with
    only a USB mouse.
 2. The wheel types cursor keys.
 3. With RDCUMOUS.DRV and, for the wheel, RDCUWHL.EXE. Setup can set both up.
 4. For DOS programs only.
 5. Over Bulk-Only. A drive that has only UAS is not served in this mode.
 6. At high speed, on EHCI and xHCI controllers.
 7. Load RDCUCD.SYS and MSCDEX or SHSUCDX in DOS, before Windows starts.
 8. Windows is not started in this mode from a USB disk the driver serves.
 9. With the communications driver (Setup's /COMM).
10. For programs written for this driver. Sound Blaster programs need
    WINAUDIO/AUDIOWIN.
11. Wave and MIDI: standard mode, Windows 3.1 or 3.0 with the Multimedia
    Extensions (/STD). Else 3.0 has beeps, synthesizer voices and, in real
    mode, system sounds.
12. The USB devices on the dock only.
13. The driver's status, the USB tree, disks and safe removal.
14. WINAUDIO/AUDIOWIN cannot run Windows 3.0 in standard mode.
15. Through RDCUWAPI.COM, without WINUSB's transfer and raw write calls.
16. With the Sound and MIDI part chosen in Setup. Windows 3.0 needs the
    Multimedia Extensions.

Serial ports, sound, MIDI, cameras, Thunderbolt and USB4, your own transfers
and Bluetooth are parts you choose in Setup.
<!-- /matrix text -->

If Windows does not start after you install the Bluetooth stack, remove the
line device=BTWUART.386 from the [386Enh] section of SYSTEM.INI. A USB
adapter does not need it.


```
<!-- /MANUAL -->
