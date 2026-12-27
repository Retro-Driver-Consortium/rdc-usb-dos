# The Windows 3.x communications driver

1. Exit Windows to DOS. Use the package folder containing `RDCUINS.EXE`,
   `RDCUCOMM.DRV` and `RDCUCSV.EXE`. Run `RDCUINS /COMM` and select the Windows installation,
   or use `RDCUINS /COMM /W:C:\WINDOWS` with your Windows folder. The
   communications driver is an opt-in. Windows for Workgroups 3.11 keeps
   its own driver.
2. Check the installer's message. It copies `RDCUCOMM.DRV` and `RDCUCSV.EXE`
   into Windows' `SYSTEM` folder and sets `comm.drv=RDCUCOMM.DRV` in the `[boot]` section of
   `SYSTEM.INI` when that entry is absent or names Windows' own `COMM.DRV`.
   If a different driver is selected, the installer reports it and keeps it.
   Setup stops, before it changes anything, if either source file is missing.
   If a copy in `SYSTEM` is not this installation's, Setup warns and leaves
   the communications driver of that Windows as it was. Run setup with
   `/COMM` again to add the helper to an older driver-only installation.

3. [Check the DOS startup configuration](dos-driver-install.md#running-the-installer)
   and make any required edits before restarting into a configuration that
   loads `RDCUDOS.SYS`. Setup adds the driver only where an XMS driver is loaded:
   to `CONFIG.SYS`, or on FreeDOS to `FDCONFIG.SYS` where that file exists.
4. Start Windows with `WIN /S` for standard mode or, on Windows 3.0,
   `WIN /R` for real mode.

The Windows communications driver serves the PC's serial and BIOS
printer ports in real and standard mode. USB serial is available in
Windows 3.0 real mode and Windows 3.1 standard mode. In 386 enhanced mode
Windows programs get no port from this driver: no serial port of the PC, no
USB serial port and no printer port. Do not use `/COMM` for a Windows you
start in that mode. DOS programs there can use the USB serial ports, where
you choose the serial ports. The installer reports the enhanced-mode limits when it detects
`WIN386.EXE`.

`RDCUDOS.SYS` provides USB serial ports to DOS programs through INT 14h
while the DOS driver is serving USB.

## Switching back or uninstalling

To switch back by hand:

1. Exit Windows to DOS.
2. Restore the original `[boot]`
   line in `SYSTEM.INI` (normally `comm.drv=COMM.DRV`). If the entry was
   absent before setup, remove the added line. Windows' own `COMM.DRV`
   stays in `SYSTEM`. If you use Windows 3.0 real mode, restart DOS before
   you start Windows again.

To remove the RDC USB installation:

1. Exit Windows to DOS.
2. Remove driver lines you gave a menu number in `FDCONFIG.SYS`, and any
   `RDCUWAPI` line you added to `DOSSTART.BAT`. If you added a SHSUCDX or MSCDEX command for `RDCUCD01` by hand, including in
   `DOSSTART.BAT`, remove the whole command if `RDCUCD01` was its only device.
   On a shared command, remove only the USB CD entry and keep the other devices.
   Undo any `LASTDRIVE` change you made in `FDCONFIG.SYS` solely for the USB
   CD drive.
3. Run `RDCUUNI`. Review the proposed changes and confirm when prompted.
   It restores the original communications line or its absence if `RDCUCOMM.DRV` is
   selected. It removes the installed driver and helper once no line names them.
   It keeps a different driver selected since setup.

4. Restart the computer to unload `RDCUDOS.SYS`.

## Known limits

- USB serial is unavailable in Windows 3.0 standard mode
  (`WIN /S`).
  The driver returns `IE_HARDWARE` if Windows asks it to open a USB-only
  COM port in Windows 3.0 standard mode.

- **Windows 3.0 real mode: restart DOS after changing the serial driver.**
  Windows' own `COMM.DRV` can leave stale interrupt vectors behind when
  Windows 3.0 real mode exits. Changing `comm.drv=` to `RDCUCOMM.DRV` and
  starting Windows again without restarting DOS can then end in a hung
  machine on the first interrupt. After switching the serial driver in
  either direction under Windows 3.0 real mode, restart DOS before starting
  Windows. Standard mode is not affected.

## Serial port overrides

The driver reads these existing hardware overrides in `SYSTEM.INI`,
section `[386Enh]`. The installer leaves them as found. Base addresses
use one to four hexadecimal digits without a prefix and are consulted
when the BIOS supplies no base. If COM3 still has no base, it uses `3E8h`.
A base above `FFF8h` prevents use of that port.

The integer reads use two profile defaults, initially -1 and then 0
to distinguish a missing key from an explicit -1. An IRQ of zero or
outside 1 to 15 prevents use of that port. Without an IRQ override,
COM1 uses 4 (3 at BIOS base `2F8h`), COM2 uses 3, COM3 uses 4 (3 on
a detected PS/2), and COM4 uses 3. On Windows 3.1 and later, FIFO
value 0 disables the FIFO and other values or an absent key leave
detection to open.

| Key | Profile default | What it does |
|---|---|---|
| `COM1Base` |  | COM1 base address override |
| `COM2Base` |  | COM2 base address override |
| `COM3Base` |  | COM3 base address override |
| `COM4Base` |  | COM4 base address override |
| `COM1Irq` | -1 / 0 | COM1 interrupt override |
| `COM2Irq` | -1 / 0 | COM2 interrupt override |
| `COM3Irq` | -1 / 0 | COM3 interrupt override |
| `COM4Irq` | -1 / 0 | COM4 interrupt override |
| `COM1FIFO` | -1 / 0 | COM1 FIFO setting |
| `COM2FIFO` | -1 / 0 | COM2 FIFO setting |
| `COM3FIFO` | -1 / 0 | COM3 FIFO setting |
| `COM4FIFO` | -1 / 0 | COM4 FIFO setting |
