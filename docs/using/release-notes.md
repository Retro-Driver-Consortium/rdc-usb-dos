# Release notes for 0.1.1.0

The [0.1.0.0 release notes](release-notes-0.1.0.0.md) cover the previous release.

## What is new

- **Built-in touch pads, touch screens and pointing sticks.** A second driver, `RDCULAP.SYS`, serves them in DOS and in Windows 3.x. In 386 enhanced mode, gestures work on Synaptics touch pads; other built-in PS/2 pads work there as a plain mouse. Setup installs it as an optional part. Serial touch screens work with its `/SERIAL` switch, and `RDCULAPC.EXE` calibrates a touch screen. Serial touch screens do not work in Windows 3.x 386 enhanced mode; they work in DOS and in Windows' real and standard mode. See [Built-in touch pads, touch screens and keyboards](dos-builtin-devices.md).
- **Keyboards built into a laptop on I2C** that the PC itself does not type are typed by `RDCULAP.SYS` with its `/I2CKBD` switch, in DOS and in Windows 3.x.
- **UAS drives at USB 3 speed (SuperSpeed)** in DOS, on xHCI controllers, where the controller and the drive can do it and there is enough memory. A drive that can also work the older way stays on it where the BIOS uses the disk, or may use it, unless you give `/UASBIOS`.
- **UAS drives in Windows 3.x 386 enhanced mode.** The USB port of a disk that DOS served the older way (Bulk-Only) normally stays on it until Windows ends.
- **Three switches for UAS:** `/NOUAS`, `/BOTID:vvvv:pppp` and `/UASBIOS`. See [The switches of the DOS driver](dos-driver-switches.md).

- **Thunderbolt and USB4 docks in Windows 3.1 and 3.11 386 enhanced mode.** The USB devices on a dock work there when the dock is connected before Windows starts. See [known limits](dos-driver-limits.md#windows-in-386-enhanced-mode).
- **NVMe drives in Thunderbolt and USB4 docks,** with the `/NVME` switch, in DOS and in Windows 3.1 and 3.11 386 enhanced mode. An NVMe drive inside the computer is not served.
- **Setup in Windows 3.x** now installs, updates and removes the driver itself, in its window. An update and a removal are finished when the computer restarts, which it then does twice. On some computers Setup still works in DOS. See [Installing from Windows 3.x](dos-driver-install.md#installing-from-windows-3x).
- **A new installation** starts with the optional parts the computer can use ticked. "Let DOS programs use other USB devices" starts clear.

## What is fixed

- On some PCs, files at the very end of a USB stick that the BIOS had numbered at the start could not be read or written, and DOS said "General failure". With 0.1.0.0, if that happens and the PC can start without the stick, plug it in after DOS has started.
- Shift, Ctrl or Alt could stay down when you typed on the PC's own keyboard while a USB keyboard or wheel sent keys.
- Safe removal could say that a disk was safe to remove although a write to it had failed earlier. Where the driver still has the failure on record, the next removal now fails once and says so.
- After a stick was pulled out, DOS could end a copy as if it had succeeded although data was not written. In DOS, when the driver throws such data away, it now says "Drive D: was changed. Some data was not written." In a graphics mode the message can come later.
- The hot-plug button of a PCI Express slot could turn the slot off although a disk's data had not been written. The press is now refused where the driver knows of it. What DOS or a disk cache still holds is not known to it. Close your files before you press the button. If you use a disk cache, have it write its data first (with SMARTDRV: `SMARTDRV /C`).
- A program that restarted MS-DOS through the BIOS (INT 19h) could fail to get back to the prompt with `STACKS=` on. It now usually does, but not always with EMM386.
- In Windows 3.x 386 enhanced mode, some USB 2.0 cameras gave no picture, and the driver reported too little memory. Picture sizes that need more than the memory or the USB connection allows are still refused.

- On FreeDOS with `DEVICEHIGH=`, the PC could stop with "exception 06" while the driver loaded. The driver now usually says that there is too little upper memory and is not loaded. With 0.1.0.0, or if the PC still stops, use `DEVICE=` on the line of `RDCUDOS.SYS` in `FDCONFIG.SYS`.
- A program that read or wrote a disk through the BIOS disk calls (INT 13h) with its data above 1 MB could have memory overwritten, or wrong data written to the disk, without an error.
- The end of a sound could be cut off when a program stopped as soon as the last buffer was done, or when Windows ended.
<!-- Waits for the core with the standstill fix: "After the computer had stood still for a moment, USB devices could be lost until a restart." -->

## When you update from 0.1.0.0

Run Setup from the new download over the installed version. There is no need to remove the old one first.

- No switch or setting was removed or renamed.
- The largest `/POOL:n` is now 6592 KB. A larger number is taken as 6592.
- A UAS drive now uses UAS in more places. If a drive that also works the older way gives trouble, use `/NOUAS` or `/BOTID:vvvv:pppp`.
- Setup has new names for two parts: "Let DOS programs use other USB devices" and "Bridge to Bluetooth App".

## The systems

### What works on which system

<!-- matrix -->

| Feature | DOS | Windows 1 and 2 | 3.0 real | 3.0 standard | 3.1 standard | 3.0 enhanced | 3.1 and 3.11 enhanced |
|---|---|---|---|---|---|---|---|
| Keyboards | Yes | Yes | Yes | Yes | Yes | Yes | Yes |
| Mice | Yes | Part <sup>1</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> |
| Mouse wheel | Yes | Part <sup>2</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> |
| Tablets | Yes | Part <sup>4</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> |
| Disks and sticks | Yes | Yes | Yes | Yes | Yes | Yes <sup>5</sup> | Yes <sup>5</sup> |
| UAS drives | Yes <sup>6</sup> | Yes <sup>6</sup> | Yes <sup>6</sup> | Yes <sup>6</sup> | Yes <sup>6</sup> | Yes <sup>6</sup> | Yes <sup>6</sup> |
| CD and DVD drives | Yes <sup>7</sup> | Yes <sup>7</sup> | Yes <sup>7</sup> | Yes <sup>7</sup> | Yes <sup>7</sup> | Yes <sup>7</sup> | Yes <sup>7</sup> |
| Starting from a USB disk | Yes | Yes | Yes | Yes | Yes | No <sup>8</sup> | No <sup>8</sup> |
| Safe removal | Yes | Yes | Yes | Yes | Yes | Yes | Yes |
| Serial ports | Yes | Part <sup>4</sup> | Yes <sup>9</sup> | Part <sup>4</sup> | Yes <sup>9</sup> | Part <sup>4</sup> | Part <sup>4</sup> |
| Sound | Yes <sup>10</sup> | Part <sup>4</sup> | Part <sup>11</sup> | Part <sup>11</sup> | Yes <sup>11</sup> | Part <sup>16</sup> | Yes <sup>16</sup> |
| MIDI | Yes | Part <sup>4</sup> | Part <sup>11</sup> | Part <sup>11</sup> | Yes <sup>11</sup> | Part <sup>16</sup> | Yes <sup>16</sup> |
| Cameras | Yes | Part <sup>4</sup> | Yes | Yes | Yes | Yes | Yes |
| Thunderbolt and USB4 docks | Yes <sup>12</sup> | Yes <sup>12</sup> | Yes <sup>12</sup> | Yes <sup>12</sup> | Yes <sup>12</sup> | No | Yes <sup>17</sup> |
| Your own USB transfers | Yes | Part <sup>4</sup> | Yes | Yes | Yes | No | No |
| WINUSB programs' interface | Part <sup>15</sup> | Part <sup>4</sup> | Part <sup>15</sup> | Part <sup>15</sup> | Part <sup>15</sup> | Part <sup>13</sup> | Part <sup>13</sup> |
| USB Tree | Yes | Yes | Yes | Yes | Yes | Yes | Yes |
| WINAUDIO/AUDIOWIN sound on a USB device | Yes | Part <sup>4</sup> | Part <sup>4</sup> | No <sup>14</sup> | Yes | No | No |

1. Windows 2.03's pointer follows a USB mouse; Windows 1.04 shows none with only a USB mouse.
2. The wheel types cursor keys.
3. With RDCUMOUS.DRV and, for the wheel, RDCUWHL.EXE. Setup can set both up.
4. For DOS programs only.
5. The port of a disk that DOS served the older way (Bulk-Only) normally stays so.
6. At USB 2.0 speed on EHCI and xHCI controllers, at USB 3 speed on xHCI controllers.
7. Load RDCUCD.SYS and MSCDEX or SHSUCDX in DOS, before Windows starts.
8. Windows is not started in this mode from a USB disk the driver serves.
9. With the communications driver (Setup's /COMM).
10. For programs written for this driver. Sound Blaster programs need WINAUDIO/AUDIOWIN.
11. Wave and MIDI: standard mode, Windows 3.1 or 3.0 with the Multimedia Extensions (/STD). Else 3.0 has beeps, synthesizer voices and, in real mode, system sounds.
12. The USB devices on the dock, and with /NVME its NVMe drives.
13. The driver's status, the USB tree, disks and safe removal.
14. WINAUDIO/AUDIOWIN cannot run Windows 3.0 in standard mode.
15. Through RDCUWAPI.COM, without WINUSB's transfer and raw write calls.
16. With the Sound and MIDI part chosen in Setup. Windows 3.0 needs the Multimedia Extensions.
17. As note 12, with the dock connected before Windows starts.

Serial ports, sound, MIDI, cameras, Thunderbolt and USB4, access to other USB devices for DOS programs, and the bridge to a Bluetooth app (BTWIN) are parts you choose in Setup.

<!-- /matrix -->

## Known limitations

[Known limits of the DOS driver](dos-driver-limits.md) lists what the driver does not do and what to do instead. The limits of built-in devices are in [their page](dos-builtin-devices.md#limits).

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
UAS drives              Yes 6   Yes 6   Yes 6   Yes 6   Yes 6   Yes 6   Yes 6
CD and DVD drives       Yes 7   Yes 7   Yes 7   Yes 7   Yes 7   Yes 7   Yes 7
Start from a USB disk   Yes     Yes     Yes     Yes     Yes     No 8    No 8
Safe removal            Yes     Yes     Yes     Yes     Yes     Yes     Yes
Serial ports            Yes     Part 4  Yes 9   Part 4  Yes 9   Part 4  Part 4
Sound                   Yes 10  Part 4  Part 11 Part 11 Yes 11  Part 16 Yes 16
MIDI                    Yes     Part 4  Part 11 Part 11 Yes 11  Part 16 Yes 16
Cameras                 Yes     Part 4  Yes     Yes     Yes     Yes     Yes
Thunderbolt/USB4 docks  Yes 12  Yes 12  Yes 12  Yes 12  Yes 12  No      Yes 17
Own USB transfers       Yes     Part 4  Yes     Yes     Yes     No      No
WINUSB programs         Part 15 Part 4  Part 15 Part 15 Part 15 Part 13 Part 13
USB Tree                Yes     Yes     Yes     Yes     Yes     Yes     Yes
WINAUDIO/AUDIOWIN sound Yes     Part 4  Part 4  No 14   Yes     No      No

 1. Windows 2.03's pointer follows a USB mouse; Windows 1.04 shows none with
    only a USB mouse.
 2. The wheel types cursor keys.
 3. With RDCUMOUS.DRV and, for the wheel, RDCUWHL.EXE. Setup can set both up.
 4. For DOS programs only.
 5. The port of a disk that DOS served the older way (Bulk-Only) normally stays
    so.
 6. At USB 2.0 speed on EHCI and xHCI controllers, at USB 3 speed on xHCI
    controllers.
 7. Load RDCUCD.SYS and MSCDEX or SHSUCDX in DOS, before Windows starts.
 8. Windows is not started in this mode from a USB disk the driver serves.
 9. With the communications driver (Setup's /COMM).
10. For programs written for this driver. Sound Blaster programs need
    WINAUDIO/AUDIOWIN.
11. Wave and MIDI: standard mode, Windows 3.1 or 3.0 with the Multimedia
    Extensions (/STD). Else 3.0 has beeps, synthesizer voices and, in real
    mode, system sounds.
12. The USB devices on the dock, and with /NVME its NVMe drives.
13. The driver's status, the USB tree, disks and safe removal.
14. WINAUDIO/AUDIOWIN cannot run Windows 3.0 in standard mode.
15. Through RDCUWAPI.COM, without WINUSB's transfer and raw write calls.
16. With the Sound and MIDI part chosen in Setup. Windows 3.0 needs the
    Multimedia Extensions.
17. As note 12, with the dock connected before Windows starts.

Serial ports, sound, MIDI, cameras, Thunderbolt and USB4, access to other USB
devices for DOS programs, and the bridge to a Bluetooth app (BTWIN) are parts
you choose in Setup.
<!-- /matrix text -->

If Windows does not start after you install BTWIN, remove the line
device=BTWUART.386 from the [386Enh] section of SYSTEM.INI. A USB adapter
does not need it.


```
<!-- /MANUAL -->
