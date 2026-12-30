==============================================================================
               RDC USB for DOS and Windows 1 to 3  0.1.1.0
   USB drivers for MS-DOS, FreeDOS, Windows 1.0x, 2.x, 3.0, 3.1 and 3.11
==============================================================================

This package is for people running DOS or Windows 1.0x to 3.x on a PC with
USB ports. It contains the Retro Driver Consortium's USB drivers, installer
and tools. One DOS driver, RDCUDOS.SYS, serves UHCI, OHCI, EHCI and xHCI
controllers with USB keyboards, mice, disks, sticks, CD drives and serial
ports. The Windows drivers in this download call into it.

RDC USB DOS is at the alpha stage. Expect bugs, and back up your data
first.

  - MS-DOS 5.0 to 8.0 and FreeDOS, and the MS-DOS mode of Windows 95 and 98.
  - Windows 1.0x and 2.x in real mode, through the DOS mouse interface.
  - Windows 3.0 in real, standard and 386 enhanced mode.
  - Windows 3.1 in standard and 386 enhanced mode.
  - Windows for Workgroups 3.11.
  - With Windows ME, DOS started from a start disk.

The computer needs:

  - a 386 or later processor and a PCI bus;
  - an XMS driver (HIMEM.SYS or another) loaded before RDCUDOS.SYS;
  - 8 MB of memory or more in DOS. For USB in Windows 3.x 386 enhanced mode
    the PC should have 16 MB. With less, Windows may start without USB,
    depending on the Windows version, the USB controllers, the parts you
    chose and the disk cache. USB normally works again in DOS after you
    leave Windows, except with /WIN. A disk cache such as SMARTDRV and other
    programs that use extended memory need more on top.

For Windows 95 and later, and for Windows NT, use rdc-usb-windows.

This file is the short guide. The manuals are in MANUALS; read
MANUALS\INDEX.TXT for what is where.

      https://github.com/Retro-Driver-Consortium/rdc-usb-dos

CONTENTS OF THIS FILE

  1. Known issues
  2. Install
  3. Using it with WINAUDIO/AUDIOWIN
  4. Uninstall
  5. Reporting a problem
  6. What is in this directory


==============================================================================
 1. KNOWN ISSUES
==============================================================================

WINDOWS 3.X IN 386 ENHANCED MODE

  - USB keyboards, mice, disks, sticks and CD and DVD drives work. Sound,
    MIDI and cameras work there where you choose those parts, and serial
    ports, where chosen, for DOS programs. In Windows 3.1
    and 3.11, devices on a Thunderbolt or USB4 dock connected before
    Windows started work too.
  - With /COMM, a Windows started in this mode has no serial port of the
    PC, no USB serial port and no printer port for Windows programs. DOS
    programs there can use the USB serial ports.
  - Windows 3.x cannot be started in this mode from a USB disk that the
    driver serves. This includes all of Windows for Workgroups 3.11.
  - Where a serial or bus mouse may be there, or another maker's mouse
    driver is named, Setup keeps your driver, and a USB mouse does not work
    in this mode.
  - Disks work over Bulk-Only or USB Attached SCSI (UAS), as in DOS. A disk
    that DOS served over Bulk-Only stays on it in Windows.
  - The swap file cannot be on a USB drive.
  - Do not use FORMAT, DISKCOPY or similar programs on USB drives. Use them
    in DOS, before you start Windows.
  - After a suspend, USB devices, disks included, may not work until you
    leave Windows or restart the computer. Before you suspend, let copies
    finish.
  - A USB controller card, such as an ExpressCard, that you plug in while
    Windows runs is not used until Windows ends.
  - CD and DVD drives must have their letter from MSCDEX or SHSUCDX before
    Windows starts.
  - Before you leave Windows, let copies finish, close programs that write
    to the stick, run SMARTDRV /C if SMARTDRV is loaded, and wait a few
    seconds. Leave the stick plugged in until Windows has ended.

DOS

  - The driver does not serve an NVMe drive inside the computer, or card
    readers on the PCI bus. An NVMe drive in a dock needs /NVME.
  - Restart with Ctrl+Alt+Del. The driver does not see the reset button and
    some other ways of restarting, and cannot empty the disks' caches then.

MANUALS\LIMITS.TXT lists the other limits.


==============================================================================
 2. INSTALL
==============================================================================

First, on every system:

  1. Extract the whole archive to a hard disk, in a folder with a short name
     and no spaces, and keep its folders.
  2. Remove WINUSB or any other DOS USB driver.

Then follow the part for your system.

MS-DOS

  At the DOS prompt, go to the dos folder of the download and run RDCUINS.
  Read what it will do and answer Y. Restart the computer. The switches of
  RDCUINS are in SETTINGS.TXT.

FREEDOS

  The same as MS-DOS. Setup writes to FDCONFIG.SYS and FDAUTO.BAT where they
  exist. The menu choice you start must load an XMS driver.

WINDOWS 1.0X AND 2.X

  Exit Windows and install as for MS-DOS. Setup leaves the files of these
  Windows versions alone.

WINDOWS 3.0

  1. In Program Manager choose File, then Run, and start SETUP.EXE from the
     top folder of the download.
  2. Choose what to install. Setup installs it in its window. Then exit
     Windows and restart the computer. USB works after the restart. In
     real mode, or where it finds files of an earlier or interrupted
     installation, Setup shows a command to run at the DOS prompt
     instead.
  3. An update is finished at the restart: the computer then restarts once
     more by itself. Do not switch it off until then. If Setup shows a
     command instead, write it down, exit Windows and run it at the DOS
     prompt.

WINDOWS 3.1 AND 3.11

  1. In Program Manager choose File, then Run, and start SETUP.EXE from the
     top folder of the download.
  2. Choose what to install. Setup installs it in its window. Where it
     finds files of an earlier or interrupted installation, or cannot make
     an update in Windows, Windows closes and Setup goes on in DOS.
  3. At the end, choose Restart now or Restart later. USB works after the
     restart. After an update the computer restarts once more by itself.
     Do not switch it off until then.

WINDOWS 95 AND 98, FOR THEIR MS-DOS MODE

  1. Start SETUP.EXE in Windows and leave "Load the driver in MS-DOS mode"
     ticked.
  2. Write down the command it shows, restart in MS-DOS mode and run the
     command there.

  In Windows itself, Windows' own USB drivers or rdc-usb-windows serve USB.

WINDOWS ME

  1. Start SETUP.EXE in Windows and write down the RDCUINS command.
  2. Start the computer from a start disk that loads HIMEM.SYS and run the
     command there. It adds the driver to that disk. The driver works when
     you start from that disk, not in Windows ME.

Setup installs into \RDCUSB on the boot drive unless it is given another
folder. To upgrade, run the newer Setup over the installed version. Your
settings are kept.


==============================================================================
 3. USING IT WITH WINAUDIO/AUDIOWIN
==============================================================================

WINAUDIO/AUDIOWIN, a sound driver that you install separately, and this
driver work together in DOS and in Windows 3.1.

  1. In CONFIG.SYS, the line of RDCUDOS.SYS belongs before the line of
     WINAUDIO/AUDIOWIN. Setup normally puts it there.
  2. Do not give WINAUDIO/AUDIOWIN the switch /NOVCPI. With it, USB stops
     working.
  3. To play Sound Blaster sound through a USB sound device on a computer
     that also has a sound card, give WINAUDIO/AUDIOWIN the switch /USBSB.
     If the USB device is the only sound device, WINAUDIO/AUDIOWIN stays
     loaded only with the lines in this order.
  4. After Windows in 386 enhanced mode, Sound Blaster programs in DOS may
     have no sound through the USB device. Restart the computer.


==============================================================================
 4. UNINSTALL
==============================================================================

DOS

  Run RDCUUNI in the installation folder, normally C:\RDCUSB. Read the list
  of changes, answer the question, then restart the computer.

WINDOWS 3.X, 95 AND 98

  Start SETUP.EXE and choose Remove. On Windows 3.x the removal is finished
  at the restart: the computer then restarts once more by itself. If Setup
  shows a command, as on Windows 95 and 98, run it in DOS.

WINDOWS ME

  Start the computer from the start disk and run RDCUUNI in the installation
  folder.

On FreeDOS, remove the lines you gave a menu number yourself.


==============================================================================
 5. REPORTING A PROBLEM
==============================================================================

Give your DOS and Windows versions, the controller or device involved and
what you did to make it happen. In the installation folder, run

      RDCUTRDO /L > LOG.TXT

and attach LOG.TXT. Read it before sharing. MANUALS\SWITCHES.TXT shows
how to add detail to the log.

For an install problem, attach RDCUINS.LOG from the installation folder and
write down the messages Setup showed.


==============================================================================
 6. WHAT IS IN THIS DIRECTORY
==============================================================================

  dos\      - Setup, the uninstaller, the DOS driver and the DOS programs,
              and the files for Windows 1.0x to 3.x in real and standard
              mode.
  win1-3\   - The files for Windows 3.x in 386 enhanced mode: RDCUENH.386
              for Windows 3.1 and 3.11, RDCUW30.386 for Windows 3.0. Setup
              copies them beside the DOS driver and sets the driver's
              /WINVXD switch.
  tools\    - RDCUQUAL.EXE, which checks a computer's USB controllers before
              a driver is installed, with its guide RDCUQUAL.TXT and
              QUALREP.BAT.

  SETUP.EXE         Setup for Windows.
  MANUALS\          The manuals, one file for a subject; INDEX.TXT lists them.
  dos\RDCUDIST.TXT  The list of the files Setup takes, with their sizes and
                    CRC-32, by which it knows the download is whole.
  SETTINGS.TXT      Every switch and setting, with its default.
  SHA256.TXT        The SHA-256 of every other file of the download.
  LICENSE           The licence of the drivers and programs.
  LICENSE-docs.md   The licence of the documentation.
  LICENSE-nvme.txt  The licence of the NVMe command code the drivers carry.
  LICENSE-core.txt  The licence of rdc-usb-core, whose code the drivers
                    carry, unmodified apart from CRLF line ends.
  NOTICE.TXT        The repositories and commits the drivers are built from.
