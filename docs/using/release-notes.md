# Release notes for 0.1.2.0

The [0.1.1.0 release notes](release-notes-0.1.1.0.md) cover the previous release.

## What is new

- **Disks larger than 2 TB.** Every partition DOS can use gets a drive letter, wherever it lies on the disk. Before, only partitions in the first 2 TB got one. See [known limits](dos-driver-limits.md) for the partitions DOS can use.
- **Sound behind a USB 2.0 hub.** On an EHCI controller, a USB sound device behind a USB 2.0 hub now plays and records when a keyboard or a mouse is on the same hub. Before, the driver refused it and the device stayed silent.
- **Setup in DOS** shows the name of each file while it copies.
- The USB Tree shows the address of each device on its bus.
- A new setting for `RDCUSBD.INI`, `RdcUsbIsoBeforeInterrupt`. Leave it out unless a keyboard or mouse behind a USB 2.0 hub misses input while you record. Then set it to 0. See [the settings file](dos-settings-file.md).

## What is fixed

- A partition table that belongs to another disk could give a drive letter to a partition that lies past the end of the disk. Such a partition gets no letter now, and the driver says so when it starts.
- Keys from a barcode scanner, or another device that types very fast, could get lost.
- A USB controller that stops answering, or does not stop when it should, no longer keeps its access to the computer's memory. Before, this was so only in some modes.
- Setup could give a CD drive a letter that another disk driver takes when the computer starts again.
- Removing the driver could delete files that another product still used.
- Setup in DOS shows its full screens again. In 0.1.1.0, most PCs got plain text questions instead.
- Fixed: DOS could stop at a restart in QEMU with a USB 3 controller and a USB keyboard.

## When you update from 0.1.1.0

Run Setup from the new download over the installed version. There is no need to remove the old one first. No switch or setting was removed or renamed.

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
