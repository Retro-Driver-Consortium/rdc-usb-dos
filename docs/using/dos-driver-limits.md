# Known limits of the DOS driver

What the DOS driver, `RDCUDOS.SYS` with `RDCUCORE.BIN`, does not do, and what to do instead.

## What the driver does not carry at all

The DOS driver serves USB devices. The BIOS and other drivers continue to serve the built-in hardware listed below.

- **PS/2 keyboards, mice and touchpads.** `RDCUDOS.SYS` does not drive the computer's PS/2 keyboard, PS/2 mouse or touchpad. A PS/2 keyboard and a PS/2 mouse on the keyboard controller go on working as they did before it loaded, served by the BIOS and by a DOS mouse driver. Built-in touch pads, pointing sticks and touch screens are served by a second driver, `RDCULAP.SYS`: see [Built-in touch pads, touch screens and keyboards](dos-builtin-devices.md). In Windows 3.x with `RDCUMOUS.DRV`, a PS/2 mouse moves and clicks, through the BIOS: in real and standard mode, and in 386 enhanced mode. Its wheel does not work there (`win3-mouse.md`). For the wheel or the extra buttons, use a USB mouse.
- **NVMe drives.** An NVMe drive inside the computer is not served and gets no DOS drive letter. With `/NVME`, an NVMe drive behind a Thunderbolt or USB4 tunnel gets a DOS drive letter for each partition, as a USB disk does, and no INT 13h number (`thunderbolt.md`). It is left alone where the BIOS may be using it, where it shares a port with a USB controller the driver starts, and without `/NVME`. At most two NVMe controllers with four namespaces each are served; a namespace with metadata or protection information, or with sectors other than 512, 1,024, 2,048 or 4,096 bytes, is not. What to use instead for one that is not served: the BIOS's or the operating system's own support for the drive, and a USB stick or USB disk for the files you need in DOS. DOS has no safe removal for an NVMe drive, except by the attention button of its slot (a refused press means that it is not safe to unplug): before you unplug the dock, let DOS finish writing and restart the computer (Ctrl+Alt+Del); unplugged without that, the drive can lose what it had not yet saved.
- **PCI SD card readers.** A card reader built into the computer and reached over PCI is not served. What to use instead: a USB card reader, which the driver serves ("A memory card changed in a USB card reader", below).
- **Disks larger than 2 TB:** every partition DOS can use gets a drive letter, wherever it lies on the disk. If a disk does not tell the driver its full size, only the first 2 TB are used (16 TB where its sectors are 4,096 bytes).
- **Partitions DOS can use:** FAT12 and FAT16, and on MS-DOS 7.1, 8.0 and FreeDOS also FAT32 up to 2 TB. A FAT partition made with sectors larger than 512 bytes cannot be used.
- **A partition past the end of the disk** gets no drive letter. This happens when the partition table belongs to another disk, for example after copying a disk to a smaller one. The driver says so when it starts.
- **Moving a PCI device.** The driver does not move a PCI device or its register window (PCI relocation). A USB controller whose registers the firmware placed above 4 GB is left alone rather than moved ("A USB controller whose registers are above 4 GB", below). What to use instead: turn off the "Above 4G Decoding" setting in the setup program, or use a controller the firmware places below 4 GB.
- **The computer's other hardware.** The driver serves USB only. The computer's serial and parallel ports, its internal IDE or SATA disks and CD drives, its sound card, its network card and other built-in devices are left to the BIOS, to DOS or Windows, and to the programs and drivers that use them. What to use instead: the same support you used before, as on a computer with no USB at all.

## How much memory the driver needs

The driver needs a PC with 8 MB of memory or more in DOS. For USB in Windows 3.x 386 enhanced mode the PC should have 16 MB of memory. With less, Windows may start without USB, depending on the Windows version, the USB controllers, the parts you chose and the disk cache. USB normally works again in DOS after you leave Windows, except with `/WIN`. A disk cache such as `SMARTDRV` and other programs that use extended memory need more on top.

On a PC with 8 MB and without `PLATDRV.SYS`, Windows 3.1 in 386 enhanced mode may start without USB. `/POOL:1536` on the `RDCUDOS.SYS` line can free enough for it to start with USB; a USB mouse then works there, with Windows set up by Setup. A smaller pool serves fewer USB devices.

`PLATDRV.SYS`, needed for built-in devices on I2C, takes about 2.8 MB of extended memory. With it, a PC with 12 MB has USB in Windows 3.1 in 386 enhanced mode only with a small pool: give `/POOL:1536` on the `RDCUDOS.SYS` line. Without sound, cameras and Thunderbolt, and with no USB 3 controller, the pool is that small by itself. A PC with 8 MB does not have USB there with `PLATDRV.SYS`.

On a PC with 4 MB, the driver can still load, but Windows 3.1 then does not start in 386 enhanced mode: it says that there is not enough extended memory. Take the driver's line out of `CONFIG.SYS` to use it. Where the driver finds too little memory for itself, it says `RDCUDOS: cannot allocate extended memory` and does not load, and DOS and Windows start as without it. Where it loads but Windows does not have enough for USB, Windows starts without USB, and after you leave Windows the driver usually says:

```
USB was not available in Windows: too little extended memory was free. USB is
served again now.
```

With `/WIN`, its second line reads `stays off, as /WIN asks.`

## Windows in 386 enhanced mode

In 386 enhanced mode of Windows 3.0, Windows 3.1 and Windows for Workgroups 3.11, USB keyboards, mice, disks, sticks and CD and DVD drives work. Setup arranges this ([386 enhanced mode](dos-driver-install.md#386-enhanced-mode)).

- **The mouse:** a USB mouse moves Windows' pointer only where `RDCUMOUS.DRV` is the selected mouse driver. Setup keeps another mouse driver in some cases ([386 enhanced mode](dos-driver-install.md#386-enhanced-mode)).
- **Docks:** in Windows 3.1 and 3.11, the devices on a Thunderbolt or USB4 dock that was connected before Windows started work (`thunderbolt.md`).
- Sound, MIDI and cameras work where you chose those parts, and serial ports, where chosen, for DOS programs.
- **Serial and printer ports:** With `/COMM`, a Windows started in 386 enhanced mode has no serial port of the PC, no USB serial port and no printer port for Windows programs. DOS programs there can use the USB serial ports.
- **Serial touch screens:** the built-in driver's serial touch screens (`/SERIAL`) do not work in Windows 3.x 386 enhanced mode. They work in DOS and in Windows' real and standard mode.
- **Windows on a USB disk:** Windows 3.x cannot be started in 386 enhanced mode from a USB disk that the driver serves. This includes all of Windows for Workgroups 3.11.
- **Disks** work over Bulk-Only or USB Attached SCSI (UAS), as in DOS. A disk that DOS served over Bulk-Only stays on it in Windows.
- **The swap file** cannot be on a USB drive.
- **Disk programs:** in 386 enhanced mode, do not use `FORMAT`, `DISKCOPY` or similar programs on USB drives. Use them in DOS, before you start Windows.
- **Suspend:** after a suspend while Windows runs in 386 enhanced mode, USB devices, disks included, may not work until you leave Windows or restart the computer. Before you suspend, let copies finish.
- **A USB controller card,** such as an ExpressCard, that you plug in while Windows runs in 386 enhanced mode is not used until Windows ends.
- **CD and DVD drives** must have their letter from MSCDEX or SHSUCDX before Windows starts.
- **Disk caches:** before you leave Windows, let copies finish, close programs that write to the stick, run `SMARTDRV /C` if `SMARTDRV` is loaded, wait a few seconds, and leave the stick plugged in until Windows has ended, or stop it for removal first.
- **A USB disk the BIOS numbered** keeps its BIOS disk number in Windows.
- **One Windows version** per `CONFIG.SYS` line: `/WINVXD:30` is for Windows 3.0, `/WINVXD:31` for Windows 3.1 and 3.11.
- **"Press a key to continue" while Windows starts.** Windows 3.1 and 3.11 in 386 enhanced mode show this message when a file named in a `device=` line of `SYSTEM.INI` is missing. A USB keyboard that this driver serves cannot answer it, because the driver has already stopped its USB controllers for Windows. Press the key on a PS/2 keyboard. Without one, switch the computer off and on, and in DOS, where the USB keyboard works, remove the line from `SYSTEM.INI` before you start Windows again.
- In rare cases the keyboard does not work in DOS after you leave Windows 3.x in 386 enhanced mode. Restart the computer.
- In some virtual machines, Windows 3.0 in 386 enhanced mode has no USB. Use standard mode (`WIN /S`).
- **Windows 3.0: a USB disk unplugged while a DOS box writes to it.** Windows may turn the box into an icon after you answer Fail. Switch back to it with Alt+Tab; the command then ends. Windows 3.0 does the same with a floppy disk ejected during a copy.
- **Windows 3.0: a CD changed while a DOS box is open.** When you take a disc out or put one in, Windows may turn the box into an icon. Switch back to it with Alt+Tab, a second time if Program Manager comes first, and press a key; the box then goes on. The text in the box may look garbled. Windows 3.0 does the same with a CD drive that is not USB.
- **Windows 3.0 with EMM386 and `DOS=UMB`.** Windows 3.0 in 386 enhanced mode does not start under MS-DOS 6.22's EMM386 when `CONFIG.SYS` has `DOS=UMB`, also without this driver. Take `UMB` out of the `DOS=` line (for example `DOS=HIGH`).
- **`/WIN`** leaves USB off in DOS and serves it in Windows only. Some computers cannot use it fully:
  - **DOS starts from a hard disk, the BIOS does not say which disk that is, and the BIOS is using a USB controller** (for a USB keyboard, for example). `RDCUDOS` is not installed, and the USB controllers are left to the BIOS. To have USB in Windows, load `RDCUDOS` without `/WIN`.
  - **DOS starts from a USB disk.** Where the BIOS says which controller the disk is on and the driver can leave it out, that controller and the ones that share its ports stay with the BIOS, and only the other controllers serve USB in Windows. Where it cannot, `RDCUDOS` is normally not installed; where `RDCUBOOT` started the disk, it is not installed.

## WINAUDIO/AUDIOWIN

WINAUDIO/AUDIOWIN (the sound driver, installed separately) and this driver run
together, with WINAUDIO/AUDIOWIN's default switches and with /NOV86. In
CONFIG.SYS, put the line of this driver before the line of WINAUDIO/AUDIOWIN;
Setup normally does so.

WINAUDIO/AUDIOWIN's Sound Blaster emulation can play through a USB Audio device.
Give WINAUDIO/AUDIOWIN the switch /USBSB where the computer also has a sound
card. Where its only sound device is USB, WINAUDIO/AUDIOWIN stays loaded only if
the line of this driver is before it. With a sound card, the two work with
either line first.

A Sound Blaster program that starts in the first two seconds after you leave
Windows in 386 enhanced mode may have no sound through a USB Audio device.
Start the program again.

In a DOS box inside Windows in 386 enhanced mode, a Sound Blaster program can
stay silent through a USB Audio device.

Do not give WINAUDIO/AUDIOWIN the switch /NOVCPI. With it, USB keyboards, mice
and drives stop working once WINAUDIO/AUDIOWIN has loaded after this driver, and
this driver does not load after WINAUDIO/AUDIOWIN.

When the driver has to stop for this reason it says `RDCUDOS: USB stopped. Restart the PC.` on the screen, once DOS waits for input. Under MS-DOS this can be early in the computer's start, and a program that clears the screen afterwards removes the line.

## FreeDOS: the driver does not fit in upper memory

`DEVICEHIGH=` needs a free upper memory block of 64 KB or more. `JEMM386` and `JEMMEX` usually leave less than that when they provide expanded memory (EMS). The driver then does not load and prints the following lines.

```
RDCUDOS: not loaded, too little upper memory: use DEVICE= on this line,
or NOEMS on the line of JEMM386
```

1. In `FDCONFIG.SYS`, replace `DEVICEHIGH=` with `DEVICE=` on the DOS driver's
   line. Or, if no program of yours needs expanded memory, add `NOEMS` to the
   line of `JEMM386` or `JEMMEX`.
2. Restart the computer.

Until then other programs may find less upper memory than usual.

If less than 8 KB of upper memory is free, or something uses the memory right after the free block, the computer can stop or start again and again in place of these lines. Press F5 as DOS starts to skip `FDCONFIG.SYS`, then make the same change.

## No safe conventional-memory buffer for BIOS disk reads

The driver reads BIOS-numbered disks at startup so it can take over their drive numbers. When loaded high, it looks for a safe spot in conventional memory for those reads. The log line `BIOS sector buffer own (...)` reports that the driver fell back to its own buffer. If the BIOS cannot read a USB disk into that buffer, the driver cannot take over the disk. Its BIOS-assigned drive letters fail if the driver takes its controller.

1. In `CONFIG.SYS` (or `FDCONFIG.SYS` if FreeDOS uses it), replace
   `DEVICEHIGH=` with `DEVICE=` on the DOS driver's line.
2. Restart the computer.

If DOS started from the unread USB disk, the driver leaves its controller group to the BIOS when it can isolate the group. If the BIOS's EDD 3.0 device path identifies a USB disk on PCI and names a controller the driver serves, and the controller table has room for all the controllers, the driver leaves that controller and its companions to the BIOS and takes the other USB controllers. DOS continues running from its boot disk. The driver reports that it left the boot disk controller with the BIOS.

```
RDCUDOS: the BIOS did not read the disk DOS started from (80h) into the driver's memory: the BIOS names its controller by EDD 3.0
```

If it cannot leave just the boot disk's controller group, the driver leaves all USB controllers to the BIOS and does not install. Some BIOSes provide no usable EDD 3.0 path for a USB disk. If the BIOS identifies the boot disk but cannot read it into the driver's memory and supplies no usable path, the driver prints the following lines.

```
RDCUDOS: the BIOS did not read the disk DOS started from (80h) into the driver's memory: the USB controllers are left to the BIOS
RDCUDOS: load the driver with DEVICE= in place of DEVICEHIGH= to have it take them
RDCUDOS: not installed
```

If the path names no USB controller the driver serves, it prints the following line before declining installation (the line says only that the BIOS named none). If the controller table overflows, the message gives that reason instead.

```
RDCUDOS: the BIOS named no USB controller for the disk DOS started from (80h): the USB controllers are left to the BIOS
```

When all USB controllers are left to the BIOS, the BIOS continues serving the computer's USB devices as it did before the driver loaded. Windows 3.x in 386 enhanced mode may read such a USB disk wrongly. To prevent this, add `DEVICE=C:\DOS\SMARTDRV.EXE /DOUBLE_BUFFER` to CONFIG.SYS.

## A PC without a keyboard controller

The driver passes USB keys to DOS through the PC's keyboard controller. Some newer PCs have none. There the driver says the following and does not load, so that your USB keyboard keeps working through the BIOS:

```
RDCUDOS: this PC has no keyboard controller, so a USB keyboard could not type. No USB controller is taken; see the guide.
```

To use the driver for other USB devices on such a PC, name the controllers it may take with `/HC:`, leaving out the one your keyboard is on (`dos-driver-switches.md`). `/NOHC:` alone does not load it. If `RDCUBOOT` starts DOS on such a PC, a USB keyboard on a controller the loader takes does not work, while the disk DOS started from still does.

## A USB controller whose registers are above 4 GB

The firmware of some computers places the registers of a USB controller above 4 GB of address space; many setup programs call the setting "Above 4G Decoding". The driver reaches addresses below 4 GB only, and it does not move a controller. It leaves such a controller alone and reports it while it loads.

```
RDCUDOS: xHCI at 00:14.0: registers above 4 GB (0000000800000000), not served
```

The devices on that controller are not served by the driver; whatever served them before goes on doing so. The driver's other controllers are served as usual.

If the computer's setup program has a setting that places devices above 4 GB, turn it off.

## A USB stick pulled out while a file is being written to it

DOS keeps part of what it writes in memory for a while. When a stick is pulled out before DOS has written everything, DOS reports an error, and what it had not yet written is lost: the driver refuses it once and then discards it, so that it is never written to another stick plugged into the same port. A copy you let go on with Retry can therefore end as though it had succeeded. Where writes were discarded, the driver says so on the screen, once for each of the stick's drives concerned:

```
Drive D: was changed. Some data was not written.
```

The line is shown on an 80-column text screen only; on another screen, Windows and a program's graphics among them, it waits for a later access of a USB drive with such a screen. A Hercules card's graphics cannot be told from a text screen: there the line can be lost in the picture. In 386 enhanced mode Windows' driver discards nothing: it refuses every such write with an error.

The file that was being written is incomplete or missing, and the stick may need `CHKDSK`. To remove a stick after writing to it:

1. Close all files on the device's drives and return to the DOS prompt.
2. Run `RDCUTRDO /E d:`, substituting the stick's drive letter for `d`.

3. Unplug the stick after the tool reports successful removal. If safe
   removal fails, leave the device connected and retry `/E`. The driver
   flushes every unit before stopping any. A failed flush stops no units
   in that attempt and may leave data unwritten. If a later unit fails to
   stop, earlier units may already have stopped. If the drive letter has
   disappeared, retry with the device's decimal ID from the USB tree.

The tool refuses removal if the device holds the DOS boot drive, if DOS
cannot identify its boot drive, or if the tool needs the BIOS disk map
and cannot read it. If the map lacks DOS drive letters, the tool refuses
devices listed in it. The driver refuses removal of a device that holds
a BIOS disk it serves.

## An EHCI controller and its companions

Many computers have USB 2.0 ports served by an EHCI controller together with UHCI or OHCI controllers (its companions): a USB 2.0 device on such a port is the EHCI controller's, and a slower device (most keyboards and mice) is passed to a companion. `/NOEHCI`, `/NOUHCI` and `/NOOHCI` leave one type and not the other, so with one of them the driver and the BIOS serve the same ports: with `/NOEHCI` the driver serves the companions, and the slower devices the BIOS's EHCI support passes to them; with `/NOUHCI` or `/NOOHCI` the driver's EHCI passes the slower devices to companions the BIOS keeps, and when the driver stops its controllers (when Windows starts, before a suspend) every device on those ports goes to the BIOS's companions. To leave all of those ports to the BIOS, give the EHCI's switch and its companions' together (for an Intel chipset, `/NOEHCI /NOUHCI`).

## Another DOS USB driver

1. Remove WINUSB or any other DOS USB driver before running Setup.
2. Use `/HC:` and `/NOHC:` to select controllers from the BIOS. An EHCI
   controller and its companions are selected together.

Setup scans lines longer than 2048 characters for known driver names. Even
a long `REM` or `ECHO` line that names `WINUSB.SYS` can stop Setup. It can
still follow a direct `CHAIN` on a long line when the target starts within the
first 260 characters and the file name fits in the first 2048 characters.
Setup follows up to 32 direct targets per boot configuration file. It does
not detect drivers loaded by `DEVLOAD`, by a `CHAIN` inside a chained file,
or by DR-DOS's `HIDEVICE`.

- On a computer with more than 32 USB controllers, the driver takes none if `/HC:`, `/NOHC:` or the BIOS's answer for `/NOMSC` names a controller. It reports that it cannot apply the list.
- With `/NOMSC`, the driver leaves a USB boot disk's controller with the BIOS when the BIOS identifies it through EDD 3.0. Use `/NOHC:` to leave a controller the BIOS uses for a USB keyboard.

## A memory card changed in a USB card reader

The driver asks a USB card reader every second and a half whether its card is still there, so a card put in, taken out or changed is noticed a few seconds later, not at once. A card taken out or changed while DOS is reading or writing it is the same as a stick pulled out, above. Wait a few seconds after changing a card before using its letter: until then DOS may report the drive not ready or not valid. A card whose write-protect switch is set is read but not written, as DOS's write-protect error says.

## A DOS mouse driver loaded before the driver

A DOS mouse driver gets a USB mouse from the driver when it is loaded after it: from `AUTOEXEC.BAT`, or from a line of `CONFIG.SYS` below the driver's. A mouse driver loaded above the driver's line may get nothing from a USB mouse that was plugged in when the computer started. Without a DOS mouse driver, the driver itself tells programs that ask where the mouse is and which buttons are down. It draws no pointer and does not call a program's mouse handler, so programs that need either, such as MS-DOS EDIT, show no pointer and do not respond to the mouse. Load a DOS mouse driver such as CTMOUSE after it.

## Shared PCI interrupts (`/IRQ`)

A shared line must be level-triggered and have a previous interrupt
handler. A USB controller on that line must support the PCI INTx disable
bit and have INTx enabled when the driver finds it. Controllers the
driver cannot use by interrupt are polled.

If the driver cannot safely serve one of its own interrupts on a shared
line, or gives up the line after repeated unclaimed USB assertions,
a controller watchdog move or failure to switch any controller to
interrupts, it leaves the PIC line open for the other device. It
disables INTx on its admitted controllers and serves them by polling
until the next load. In the interrupt handler, the driver acknowledges
the current PIC delivery and returns. If the other device still
asserts the line, the PIC delivers it again and the previous handler
receives that delivery.
A shared line the driver opened stays open at handoff. The driver
leaves the shared cascade open and restores its mask if a later
exclusive IRQ had to reopen it.

### At the DOS prompt

An interrupt that arrives while DOS cannot be entered is held and served
at the next moment DOS or a program waits. If the driver has to give up a
line, it polls that line's controllers, with the extra polls of `/RTC`.
`/POLL` uses polling from the start.

## The faster poll (`/RTC`) and the real-time clock

With `/RTC` the driver takes the periodic interrupt of the computer's real-time clock. The driver also does this while a controller is polled, and for a moment after a USB interrupt that arrived while DOS could not be entered. Two things follow from how that clock chip works:

- **The clock chip's index port cannot be read back.** A program reaches a register of the clock chip in two steps: it selects the register through port `70h`, then reads or writes it through port `71h`. The driver cannot read which register a program last selected, so it cannot put that back. It touches the chip with interrupts off and, when it is done, leaves register `0Dh` selected, a register that only reads. A program that makes the two steps with interrupts on can have the driver's interrupt come between them: it then reads register `0Dh` in place of the register it chose, or its write is lost. The BIOS's own waits cause the same while they run; with `/RTC` it can happen at any time. The same port holds the bit that masks the non-maskable interrupt (NMI); the driver writes it clear, so an NMI that a program masked through that port is unmasked by the driver's next access. An NMI handler that uses the clock chip between the driver's two steps can make the driver read or write another register.
- **On a computer without a time stamp counter** (a 386 or a 486) the driver cannot time its calls, and with `/RTC` it offers extra polls about 16 ms apart, with at most four successful extra polls per BIOS tick (about 55 ms): a key reaches a program sooner than without the switch, but not as soon as on a computer with the counter.

If a program that uses the clock chip misbehaves, give `/NORTC` and leave `/RTC` out. With `/NORTC`, USB keys can be lost on FreeDOS while FDAPM is loaded.

## A program that speeds up the timer, on a computer without a time stamp counter

On a 386 or a 486 the driver's clock is the computer's interval timer (channel 0 of the PIT), measured once, when the driver loads. A program that later makes that timer run faster (a game or a sound player that sets its own rate) makes the driver's waits end early by the same ratio until the program puts the rate back. USB devices then get less time than they ask for, and some may not answer or may be reset.

The driver checks its clock against the computer's real-time clock (the clock chip of the previous section) at most once every 30 seconds of its own time, and writes a line to its log (`dos: rtc: the PIT clock ran ahead of the real-time clock ...`) when the timer ran faster than it measured: at about 1.12 times the rate or more, within about two and a half minutes of the change; between about 1.08 and 1.12 times it may or may not see it, and below that it does not. It only writes the line; it goes on with the clock as measured. It also writes a line when its clock fell behind the real-time clock (`... fell behind ...`), which a program that holds the timer's interrupt off, or the time set forward with `TIME`, can cause. It writes each line once each time the driver is loaded. After eight readings in a row that the clock chip does not answer, or that show it not moving, it stops checking and says so in the log.

A program that speeds the timer up but passes on only some of its interrupts, as many games do so that DOS's time of day keeps time, leaves the driver's clock about right, and the driver may write nothing.

The check reads the clock chip, with the limits of the previous section, even without `/RTC`: once in 30 seconds of the driver's time at most, preferably while DOS or a program waits for a key, and otherwise from the timer's interrupt after looking at the program it interrupted. A program that selects a register of the clock chip with interrupts on and is interrupted at that moment can read register `0Dh` in place of the one it chose, or lose its write, and each reading unmasks the NMI. If a program or the computer misbehaves because of this, the switch `/NORTCCHK` turns the check off (`dos-driver-switches.md`): the driver then, without `/RTC`, does not read the clock chip, and a timer made faster is not seen.

## Suspend and standby (APM)

When an APM driver (MS-DOS's `POWER.EXE`, FreeDOS's `FDAPM`, or a program) asks the BIOS to suspend or stand by the computer, the driver first stops its USB controllers, and starts them again when the computer resumes. The USB devices then come back as if plugged in again: a USB stick's drive letter of the driver's is read anew, and a file DOS was still writing to it when the computer was suspended may be refused once with an error. Let a copy to a stick end before the computer is suspended.

The driver does not see every suspend:

- **A suspend the computer makes by itself** (a lid closed, a power button, a timer of the setup program) with no APM driver loaded: the driver is not told, and after the resume USB devices may not answer until the computer is restarted. With an APM driver loaded, the driver learns of the resume when the APM driver asks the BIOS for its events, and starts the controllers again then. Load an APM driver when the computer suspends by itself.
- **Windows 95, 98 and ME** handle suspend themselves. In Windows 3.x 386 enhanced mode, USB devices may not work after a suspend until you leave Windows or restart the computer.
- **A program that suspends the computer by calling the BIOS past the driver** is not seen.

A suspend of one device only (the display, a disk) is not a suspend of the computer, and the driver leaves the USB controllers running through it.

## Windows started from DOS

When Windows 3.x starts in 386 enhanced mode, or Windows 95, 98 or ME starts, the driver flushes its disks and stops its USB controllers. In Windows 3.x the enhanced mode driver then takes them over ([above](#windows-in-386-enhanced-mode)). Otherwise the driver gives each controller it stopped in time back to the BIOS, as the BIOS had it before the driver loaded; Windows then takes the controllers, and the driver's drive letters are then empty. A BIOS that served a USB keyboard before the driver loaded is not guaranteed to serve it again.

When Windows ends and DOS comes back, the DOS driver normally starts the controllers again and finds the devices anew. Where it cannot be sure that it is safe, it leaves USB off until the computer is restarted and says `RDCUDOS: USB is off until the PC is restarted.`
With `/WIN`, USB remains off in DOS. In standard and real mode Windows the DOS driver keeps serving USB when it is enabled.

In Windows 1.04, key combinations with Shift or Alt on a USB keyboard do not always work. Starting the driver with `/POLL /NORTC` avoids it.

For Windows starts that require a USB controller handoff:

- **Without a USB driver in Windows** (no `/WINVXD`, or `/NOVXD`), USB devices do not work while Windows runs, and the BIOS's own USB keyboard support may not be there either.
- **A computer started from a USB disk the driver serves:** The driver refuses the Windows start because Windows would lose access to the disk, and says so on the screen. Windows on another USB disk the driver serves can start only if startup
  can continue after DOS USB service stops. With an enhanced-mode companion
  selected and `/NOVXD` absent, the driver refuses startup if it serves
  the drive holding the companion or the Windows loader, or cannot
  determine whether it serves the companion's drive.
- **A Windows that ends by restarting the computer** does not give DOS back; the controllers are left stopped for the BIOS.
- **Windows 95, 98 or ME and its "Performance Warning":** Windows 95 does not trust the driver (it hooks the BIOS disk services), warns at its start that "A new MS-DOS driver named 'RDCUDOS ' may decrease your system's performance" and runs its hard disk in MS-DOS compatibility mode, unless `RDCUDOS.SYS` is in the `[SafeList]` section of `IOS.INI` in the Windows directory. `RDCUINS /DOS` writes that line with the driver's line in `CONFIG.SYS`, and `RDCUUNI` takes it out.

  If you added the driver to `CONFIG.SYS` by hand:

  1. Open `IOS.INI` in the Windows directory.
  2. Add this line under `[SafeList]`.

     ```
     RDCUDOS.SYS
     ```

  The line does not make USB disks work in Windows; the driver's own drive letters stay empty while Windows runs.

## Restarting the computer

When the computer is restarted with Ctrl+Alt+Del, typed on a USB or a PS/2 keyboard, or by a program that calls the BIOS's start (INT 19h), the driver first has each USB disk write its cache, then stops its USB controllers and gives them back to the BIOS, so that the BIOS's own USB support finds them as it left them.

- **Other ways of restarting are not seen:** a restart a program makes through the keyboard controller, the chipset's reset register or the processor; the reset button; and Ctrl+Alt+Del where a program that reads the keyboard before the BIOS restarts the computer by itself. The controllers then run on into the restart, and whether the restart resets them depends on the computer.
- **A program that restarts through the BIOS's start (INT 19h)** starts the system again without the computer's own start. The driver gives back the interrupts it took, also where MS-DOS's interrupt stacks (`STACKS=`) or another program in conventional memory keeps them. MS-DOS then usually gets back to its prompt, but not always with EMM386 loaded or with programs that keep such interrupts in upper memory; FreeDOS may not get back even without the driver. Restart with Ctrl+Alt+Del where you can.
- **A Ctrl+Alt+Del that does not restart the computer** (a program took it after the driver saw it): the driver starts its controllers again about a second later, and the USB devices come back as if plugged in again.
- On FreeDOS with JEMMEX or JEMM386 and this driver loaded, Ctrl+Alt+Del can restart the computer although a resident program catches these keys.

## A USB disk that is a BIOS drive, taken out

A USB disk that was plugged in when the computer started, and that the BIOS gave a drive number, has a drive letter from DOS itself, not from the driver. DOS takes it for a hard disk and does not look again after it has been out, so DOS would write what it remembers of it over whatever was changed on it meanwhile.

- **Once the driver has seen it out, its old letter is not used again.** The old letter answers "not ready" until the computer is restarted, even when the same disk is plugged in again unchanged. The disk gets a letter of the driver's, if one is free, under which it can be read and written. Restart the computer to have the old letter back.
- **If DOS started from that disk,** restart the computer.
- **Leave USB disks, sticks and the cards in USB card readers alone while the driver loads:** when the driver sees one taken out or a card put in or changed then, no disk keeps the letter the BIOS gave it, and the computer has to be restarted.
- **The driver cannot see every exchange:** one made before it has found the disk for the first time, and a card exchanged quickly in a reader that does not report it. Restart the computer after you exchange such a disk or card; that is always safe.
- **The same after a suspend or standby** of the computer, and after Windows 95, 98 or ME was started and left, since the driver cannot know whether the disk was exchanged meanwhile; and when the hub it is on was unplugged.
- **After Windows 3.x in 386 enhanced mode** the disk keeps its letter if it stayed plugged in the whole time and the driver finds the same disk in the same port. Otherwise it gets one of the driver's letters, as above. Some disks always do, for example partitioned disks of 2 TB or more. Do not exchange the disk while Windows starts or ends: the driver cannot see that, and DOS could then write old data over the new disk.
- **With `SMARTDRV`'s write caching,** a write to the old letter ends in `SMARTDRV`'s message that a serious disk error has occurred, which goes on asking to retry: the computer has to be restarted. Write what the cache holds (`SMARTDRV /C`) before you take such a disk out.

If you change USB sticks while Windows runs, drive letters can be different afterwards. Close all files before you change a stick, and check with DIR before you copy.

If two USB sticks were written from the same image, do not swap them while the computer sleeps or while Windows starts.

## Memory managers loaded or changed after the driver

Load the driver after the memory manager (EMM386, JEMM386, QEMM) in `CONFIG.SYS`. If the processor is later in virtual 8086 mode with no VCPI service the driver can use (a memory manager loaded from the command line after the driver, even one with its VCPI service on, or Windows/386 2.x), the driver stands aside and serves nothing until that ends: USB keyboards and mice give nothing, and its drive letters and a USB disk it serves for the BIOS answer "not ready". A PS/2 keyboard and mouse keep working. While it stands aside, the driver says `RDCUDOS: USB stopped. Restart the PC.` when DOS next waits for input on a text screen. A driver whose `CONFIG.SYS` line comes after a manager already started with its VCPI service off does not install at all; the section below has it.

## A memory manager before the driver, with its VCPI turned off

The installer does not refuse a computer whose `CONFIG.SYS` loads a memory manager that starts the processor in virtual 8086 mode (EMM386, JEMM386, QEMM): it writes the driver's line after it, and a manager with its VCPI service on is served as everywhere else. Where the manager is started with its VCPI service turned off (`NOVCPI`), there is no service for the driver to switch the processor through: the driver says at loading that V86 mode has no VCPI server, and it does not install. No drive letter is the driver's, its USB keyboard and mouse support is not there, and turning VCPI on later cannot resume that installation: leave VCPI on and restart. When DOS was started from a USB disk by this package's loader, drive `80h`, the disk DOS started from, answers "not ready" once the manager has started, since the loader cannot switch through it either. What to use instead: leave the manager's VCPI service on, or load `HIMEM.SYS` or `HIMEMX` with no V86 memory manager.

## How many controllers and devices

The driver keeps the memory its USB controllers and devices need in one pool, 3,840 KB (less with sound and cameras left out, below) unless `/POOL:n` sets another size (`dos-driver-switches.md`). Its tables have room for:

- **USB controllers:** at most 16, of every kind at once: UHCI, OHCI, EHCI (with its companion controllers) and xHCI.
- **USB devices:** at most 64 in all, hubs included, of them by default at most **four USB disks, sticks and CD or DVD drives** at a time (`RdcUsbStorageMaxDisks` in `RDCUSBD.INI`, 1 to 8). A further one is seen and named in the log but gets no drive letter until one of them is unplugged. A disk with several partitions can assign a letter to each, up to the letters reserved (`/R:n`).

  An unsupported partition can also get a letter. If it does, it shows as an empty, write-protected volume whose label is the file system's name (`FAT32` on a DOS that cannot read it, `NTFS`, `EXFAT`, `HPFS`, `LINUX`, `HFS+`, `REFS`, `BITLOCKER`, `XFS`, `LUKS`, `BTRFS`, `F2FS`, `HFS`, `UDF`, `ISO9660`, `LINUX SWAP`, `APFS`, `JFS`, `REISERFS`, `UFS`), or `UNKNOWN`, which includes a partition not formatted yet; it cannot be formatted from that letter. MS-DOS `FORMAT` can report `Divide overflow` without writing anything.

  The letters are given in the order of the partition table, so with few letters reserved a partition DOS cannot read can take the last one before a FAT partition gets it: reserve more with `/R:n`.
- **Keyboards and mice:** up to 16 keyboard, mouse and similar interfaces at a time, at most four of one device, within the 64 devices.
- **USB serial:** two ports in all. The DOS driver serves bridge interfaces of class FFh. It also serves CDC ACM serial interfaces. Vendor bridge interfaces reporting another class and ports beyond the two-port limit are left unused.

The 16 controllers and 64 devices are the most the driver's tables hold, not a number it serves whatever is plugged in: each controller and each device also takes memory from the pool, and how many fit depends on that. The default pool is sized for eight controllers at once, two of them xHCI controllers, with 13 devices (four keyboards, three mice, two hubs and four USB disks): two fifths of the pool hold the controllers' and devices' small structures, of which an xHCI controller alone takes about 431 KB, and the rest their memory for transfers, of which an xHCI controller alone takes about 470 KB with 64 scratchpad pages, more with more. A larger set may not fit. A USB 3 disk on an xHCI controller takes about twice the memory of a USB 2 or USB 1 disk.

A pool too small for the devices plugged in refuses what does not fit: a controller or a device is left unserved, or a transfer fails, and the log says that the heap is full or that no pages are left. Unplug a device, or give a larger pool with `/POOL:n`, up to `/POOL:6592`. With sound and cameras both left out, the default is 1,536 KB on a computer with no USB 3 (xHCI) controller and 2,560 KB with one; it stays 3,840 KB with two or more or with `/PCIHP` (Thunderbolt and USB4, unless left out, count as one more controller). `/POOL:n` takes no less than 1,536.

## A dock behind a Thunderbolt or USB4 port

A Thunderbolt or USB4 dock's USB ports are served through the computer's host interface (`thunderbolt.md`).

- **How many host interfaces.** At most four are served; a further one is written to the log and left alone.
- **A host interface whose registers are above 4 GB.** It is left alone, as a USB controller is (above), and a dock on it is not served.
- **The dock's controller and devices.** A dock's USB controller is one of the driver's 16 controllers, and a stick or disk in the dock counts as one of its storage devices; the devices in a dock count among the 64 ("How many controllers and devices", above).
- **PCI Express resources.** A device behind a PCI Express tunnel needs usable bus numbers and a memory window. If the driver cannot allocate the resources it needs, it logs the refusal and leaves the device off. Enable the firmware reservation if the computer's setup program offers it ("Thunderbolt PCIe reservation" or "PCIe hot-plug resource reservation", `thunderbolt.md`).
- **The functions not started behind a tunnel.** A UHCI controller and any other function that is not a USB controller, other than an NVMe drive with `/NVME`, are written to the log and left off; a USB controller whose register window cannot be mapped (above 4 GB, or no room in the driver's window) is left not started. A USB keyboard or stick on such a controller is not served.
- **Secure Connect.** The security level "Secure Connect" is not served: it needs a key, and the driver keeps none. Use "No Security" or "User Authorization" in the setup program.
- **How many hot plug ports.** At most 16 hot plug capable PCI Express ports are watched; a further one is written to the log. When the driver serves no Thunderbolt or USB4 host interface, including with `/NOTB`, it watches these ports only with `/PCIHP`. `/NOTBPCIE` and `/NOTBUSB` control the driver's connection manager. Firmware-managed PCI Express tunnels can still be used with `/NOTBPCIE`.
- **A device plugged into a watched port.** The driver waits a moment after the port's link comes up before it reads the device, and tries again a few times. A card that does not answer in that time is written to the log and left; it is looked at again only when its slot is emptied and filled again, or with a new tunnel where the port is a dock's.
- **The attention button.** A press asks the driver to flush and stop the slot's disks.
  Where a disk cannot be stopped safely, the press is refused and the slot
  stays powered (`thunderbolt.md`). Close your files before you press the
  button. If you use a disk cache, have it write its data first (with
  SMARTDRV: `SMARTDRV /C`).
  A second press within five seconds cancels the stop. A card in a slot
  with no button is removed by taking it out.
- **Suspend and standby.** Before an APM suspend or standby, the controllers are stopped or fenced, and then the connection managers are suspended, each ask run to its end; after the resume the connection managers resume alongside the controllers' restart, which does not wait for them. The driver has no bound of its own that ends an ask early, so the suspend may take longer while a pass is under way. The dock's devices come back as if plugged in again, and a stick in it may be refused once ("Suspend and standby (APM)", above).
- **A dock plugged in before the start that answers slowly.** The boot wait has its own bound; a start that has not ended by then goes on after the driver has loaded, and the log says so. The dock's devices come then.
- **The ASM4242's handover.** The driver checks the computer's ACPI information, and for some boards its SMBIOS information, before asking the firmware to hand over USB4 control. If it cannot find a supported handover, it logs the reason and leaves the handover mailbox untouched. A dock on that host may be unavailable (`thunderbolt.md`).
- **Windows started from DOS.** When Windows 3.x starts in 386 enhanced mode, or Windows 95, 98 or ME starts, the host interface and the tunnels stay as the driver left them, and Windows has the host interface. In Windows 3.1 and 3.11 386 enhanced mode, the devices on a dock connected before Windows started work; in Windows 95, 98 and ME, no dock device is served. When the DOS driver restarts USB service, it brings the tunnels up again ("Windows started from DOS", above).

## Setup in DOS and a very large WIN.INI

Setup in DOS can stop with `Out of memory` when Windows 3.x has a `WIN.INI` of about 50 KB or more and little DOS memory is free. Start DOS without other resident programs and run it again, or run `SETUP.EXE` in Windows.

## In the text manual

The package's text manuals, the files of `MANUALS`, are assembled from these blocks (`scripts/rdcu-manual.py`); edit its text here. The text about another driver is in [Installing and removing the DOS driver](dos-driver-install.md#in-the-text-manual).

<!-- MANUAL DOS.TXT 1 -->
```text
USB disks and drive letters
---------------------------

See /R:n for reserved letters, including the default and how DOS
reports empty slots. Letters follow partition-table order. An unreadable
partition can take the last letter before a FAT partition gets one.
Reserve more letters with /R:n.

By default the driver serves at most four USB disks, sticks and CD drives
at a time. A fifth is seen and named in the log but gets no drive letter
until one of the four is unplugged.

A USB disk that was plugged in when the computer started, and that the BIOS
gave a drive number, has a drive letter from DOS itself, not from the
driver. LIMITS.TXT, "A USB disk that is a BIOS drive, taken out", says what
happens when it is taken out.


```
<!-- /MANUAL -->

<!-- MANUAL DOS.TXT 2 -->
```text
Keyboards, mice and tablets
---------------------------

RDCUDOS.SYS serves USB keyboards, mice, tablets and touch screens; the
switches /NOHID and /NOKBC leave them alone (see SWITCHES.TXT, "The switches
of the DOS driver"). The pointer speed of USB mice is set by /SPEED:n, in
percent. A high-speed hub's transaction translators can be enabled per port
on EHCI with /MULTITT.

On a USB touch screen a short tap is a left click, a finger held still for
0.9 seconds is a right click, and a finger moved before that drags with the
left button. The setting RdcUsbHidTouchHoldTime changes the time; at 0 a
touch holds the left button at once.

For DOS mouse driver load order, see LIMITS.TXT, "A DOS mouse driver loaded
before the driver".

For Windows 3.x, "The Windows 3.x mouse driver and the wheel helper" says
what RDCUMOUS.DRV and RDCUWHL.EXE do and do not do.


```
<!-- /MANUAL -->

<!-- MANUAL LIMITS.TXT 1 -->
```text
Known limits of the DOS driver
------------------------------

Details: docs/using/dos-driver-limits.md of the source repository.

Memory

The driver needs a PC with 8 MB of memory or more in DOS. A disk cache such
as SMARTDRV and other programs that use extended memory need more on top.
For USB in Windows 3.x 386 enhanced mode the PC should have 16 MB of memory.
With less, Windows may start without USB, depending on the Windows version,
the USB controllers, the parts you chose and the disk cache. USB normally
works again in DOS after you leave Windows, except with /WIN.
On a PC with 8 MB and without PLATDRV.SYS, Windows 3.1 in 386 enhanced mode
may start without USB. /POOL:1536 on the RDCUDOS.SYS line can free enough
for it to start with USB; a USB mouse then works there, with Windows set up
by Setup. A smaller pool serves fewer USB devices.
PLATDRV.SYS, needed for built-in devices on I2C, takes about 2.8 MB of
extended memory. With it, a PC with 12 MB has USB in Windows 3.1 in 386
enhanced mode only with a small pool: give /POOL:1536 on the RDCUDOS.SYS
line. Without sound, cameras and Thunderbolt, and with no USB 3
controller, the pool is that small by itself. A PC with 8 MB does not have
USB there with PLATDRV.SYS.
On a PC with 4 MB, the driver can still load, but Windows 3.1 then does
not start in 386 enhanced mode: it says that there is not enough extended
memory. Take the driver's line out of CONFIG.SYS to use it. Where the
driver finds too little memory for itself, it says "RDCUDOS: cannot
allocate extended memory" and does not load, and DOS and Windows start as
without it. Where Windows lacks memory for USB, it starts without USB and
the driver usually says so afterwards.

RDCUDOS.SYS does not drive PS/2 or PCI card reader hardware, or an NVMe
drive inside the computer. With /NVME it serves an NVMe drive behind a
Thunderbolt or USB4 tunnel. A PS/2
keyboard and mouse stay with the BIOS, through which the Windows mouse
driver reads the mouse.

Built-in touch pads, touch screens and keyboards are served by RDCULAP.SYS (see
DOS.TXT, "Built-in touch pads, touch screens and keyboards").

Disks larger than 2 TB: every partition DOS can use gets a drive letter.
If a disk does not tell the driver its full size, only the first 2 TB are
used (16 TB where its sectors are 4,096 bytes). DOS can use FAT12 and FAT16,
and on MS-DOS 7.1, 8.0 and FreeDOS also FAT32 up to 2 TB, with sectors of 512
bytes.

A partition past the end of the disk gets no drive letter. This happens
when the partition table belongs to another disk. The driver says so when
it starts.

FreeDOS: the driver does not fit in upper memory

DEVICEHIGH= needs a free upper memory block of 64 KB or more. If the
driver says that there is too little upper memory, use DEVICE= on its
line in FDCONFIG.SYS, or add NOEMS to the line of JEMM386 or JEMMEX.
If the computer stops there, press F5 as DOS starts and make the same
change.

No safe conventional-memory buffer for BIOS disk reads

If "BIOS sector buffer own (...)" is logged on a high load and BIOS
reads fail, use DEVICE= in place of DEVICEHIGH=. An unread USB boot
disk leaves its controller group to the BIOS if it can be isolated,
or all controllers otherwise.

Another program takes over the processor

Where a program puts the processor in virtual 8086 mode with no VCPI
service (WINAUDIO/AUDIOWIN with /NOVCPI, for one), the driver stands
aside and USB devices stop. It says "RDCUDOS: USB stopped. Restart the
PC." when DOS next waits for input on a text screen.

WINAUDIO/AUDIOWIN after Windows

A Sound Blaster program that starts in the first two seconds after you leave
Windows in 386 enhanced mode may have no sound through a USB Audio device.
Start the program again.

In a DOS box inside Windows in 386 enhanced mode, a Sound Blaster program can
stay silent through a USB Audio device.

A PC without a keyboard controller

The driver passes USB keys to DOS through the keyboard controller. On a PC
with none it says so and does not load, so that the BIOS keeps serving the
USB keyboard. /HC: naming the controllers to take, without the keyboard's,
loads it all the same. If RDCUBOOT starts DOS on such a PC, a USB keyboard
on a controller the loader takes does not work, while the disk DOS started
from still does.

A USB controller whose registers are above 4 GB

Some firmware puts USB controller registers above 4 GB ("Above 4G
Decoding" in many setup programs). The driver reaches only addresses
below 4 GB. It leaves the controller in place and reports it at startup.

An EHCI controller and its companions

Many computers have USB 2.0 ports served by an EHCI controller together
with UHCI or OHCI controllers (its companions): a USB 2.0 device on such a
port is the EHCI controller's, and a slower device (most keyboards and
mice) is passed to a companion. /NOEHCI, /NOUHCI and /NOOHCI leave one type
and not the other, so with one of them the driver and the BIOS serve the
same ports: with /NOEHCI the driver serves the companions, and the slower
devices the BIOS's EHCI support passes to them; with /NOUHCI or /NOOHCI
the driver's EHCI passes the slower devices to companions the BIOS keeps, and
when the driver stops its controllers (when Windows starts, before a
suspend) every device on those ports goes to the BIOS's companions.
To leave all of those ports to the BIOS, give the EHCI's switch and its
companions' together (for an Intel chipset, /NOEHCI /NOUHCI).

Another DOS USB driver

Remove the other DOS USB driver before running Setup (see INSTALL.TXT,
"Another DOS USB driver"). The /HC: and /NOHC: switches select which
controllers this driver serves.

A DOS mouse driver loaded before the driver

A DOS mouse driver gets a USB mouse from the driver when it is loaded after
it: from AUTOEXEC.BAT, or from a line of CONFIG.SYS below the driver's. A
mouse driver loaded above the driver's line may get nothing from a USB mouse
that was plugged in when the computer started. Without a DOS mouse driver,
the driver itself tells programs that ask where the mouse is and which
buttons are down. It draws no pointer and does not call a program's mouse
handler, so programs that need either, such as MS-DOS EDIT, show no pointer
and do not respond to the mouse. Load a DOS mouse driver such as CTMOUSE
after it.

A program that speeds up the timer, on a computer without a time stamp counter

On a 386 or a 486 the driver's clock is the computer's interval timer
(channel 0 of the PIT), measured once, when the driver loads. A program
that later makes that timer run faster (a game or a sound player that sets
its own rate) makes the driver's waits end early by the same ratio until
the program puts the rate back. USB devices then get less time than they
ask for, and some may not answer or may be reset.

Windows started from DOS

In standard and real mode the driver keeps serving USB.

In 386 enhanced mode, what works is in the table of INSTALL.TXT, "The
systems". A USB mouse needs mouse.drv=rdcumous.drv (see INSTALL.TXT,
"Installing and removing"). The swap file cannot be on a USB drive. A CD
drive needs its letter before Windows starts. Before you leave Windows, let
copies finish, close programs that write to the stick, run SMARTDRV /C if
SMARTDRV is loaded, wait a few seconds, and leave the stick plugged
in until Windows has ended, or stop it for removal first. In Windows, a
USB disk the BIOS numbered keeps its number.

Setup arranges this. By hand: /WINVXD:30 with RDCUW30.386 for Windows 3.0
or /WINVXD:31 with RDCUENH.386 for Windows 3.1 and 3.11, the file beside
the DOS driver, the driver loaded with DEVICE=, and
mouse.drv=rdcumous.drv. /NOVXD leaves USB off in enhanced mode. With
/WIN, USB stays off in DOS; it requires /WINVXD:n and DEVICE= and cannot
be combined with /NOVXD. With /WIN, on a PC that starts DOS from a hard
disk, whose BIOS does not say which disk that is and runs a USB controller
(for a USB keyboard, say), RDCUDOS is not installed and the USB
controllers are left to the BIOS. Load RDCUDOS without /WIN to have USB
in Windows. With /WIN and DOS started from a USB disk, the controller the
BIOS names for that disk and those sharing its ports stay with the BIOS,
and the others serve USB in Windows; where the driver cannot do that,
RDCUDOS is normally not installed, and it is not installed where RDCUBOOT
started the disk.

With /COMM, a Windows started in 386 enhanced mode has no serial port of
the PC, no USB serial port and no printer port for Windows programs. DOS
programs there can use the USB serial ports.

In 386 enhanced mode, do not use FORMAT, DISKCOPY or similar programs on
USB drives. Use them in DOS, before you start Windows.

After a suspend while Windows runs in 386 enhanced mode, USB devices, disks
included, may not work until you leave Windows or restart the computer.
Before you suspend, let copies finish.

A USB controller card, such as an ExpressCard, that you plug in while
Windows runs in 386 enhanced mode is not used until Windows ends.

Serial touch screens (/SERIAL of RDCULAP.SYS) do not work in Windows 3.x
386 enhanced mode. They work in DOS and in Windows' real and standard mode.

Windows 3.x cannot be started in 386 enhanced mode from a USB disk that
the driver serves. This includes all of Windows for Workgroups 3.11.

In some virtual machines, Windows 3.0 in 386 enhanced mode has no USB. Use
standard mode (WIN /S).

Windows 3.0: if a USB disk is unplugged while a DOS box writes to it,
Windows may turn the box into an icon after Fail; switch back with
Alt+Tab. Windows 3.0 in 386 enhanced mode does not start under MS-DOS
6.22's EMM386 with DOS=UMB, also without this driver: take UMB out.

Windows 3.0: a CD changed while a DOS box is open. When you take a disc out
or put one in, Windows may turn the box into an icon. Switch back to it with
Alt+Tab, a second time if Program Manager comes first, and press a key; the
box then goes on. The text in the box may look garbled. Windows 3.0 does the
same with a CD drive that is not USB.

Windows 3.1 and 3.11 in 386 enhanced mode show "Press a key to continue"
while they start when a file named in a device= line of SYSTEM.INI is
missing. A USB keyboard that this driver serves cannot answer it. Press the
key on a PS/2 keyboard. Without one, switch the computer off and on, and in
DOS, where the USB keyboard works, remove the line from SYSTEM.INI before
you start Windows again.

In rare cases the keyboard does not work in DOS after you leave Windows 3.x
in 386 enhanced mode. Restart the computer.

In Windows 1.04, key combinations with Shift or Alt on a USB keyboard do not
always work. Starting the driver with /POLL /NORTC avoids it.

For Windows 95, 98 and ME, and with no enhanced mode driver:

  - USB devices stay off while Windows runs without a USB driver of its
    own, and the BIOS's USB keyboard support may not be there either.
  - For a start that would hand off the controllers, RDCUDOS refuses
    and prints a message if it serves the USB boot disk. With the companion
    enabled, it also refuses if it cannot check the companion's drive or
    serves that drive or the Windows loader's drive. Windows startup files
    must remain readable after DOS USB stops.
  - If Windows restarts the computer, the controllers stay stopped for
    the BIOS.
  - Windows 95, 98 or ME can show a "Performance Warning" because RDCUDOS
    hooks the BIOS disk services. Windows warns "A new MS-DOS driver named
    'RDCUDOS ' may decrease your system's performance" and uses MS-DOS
    compatibility mode for the hard disk unless RDCUDOS.SYS is in the
    Windows directory's IOS.INI under [SafeList].

    If you add the driver to CONFIG.SYS by hand:

    1. Open IOS.INI in the Windows directory.
    2. Add RDCUDOS.SYS under [SafeList].

    The line does not make USB disks work in Windows; the driver's own
    drive letters stay empty while Windows runs.

A USB disk that is a BIOS drive, taken out

A USB disk that was plugged in when the computer started, and that the BIOS
gave a drive number, has a drive letter from DOS itself, not from the
driver. DOS takes it for a hard disk and does not look again after it has
been out, so DOS would write what it remembers of it over whatever was
changed on it meanwhile. Restart the computer to recover its drive letter.

If you change USB sticks while Windows runs, drive letters can be different
afterwards. Close all files before you change a stick, and check with DIR
before you copy.

If two USB sticks were written from the same image, do not swap them while
the computer sleeps or while Windows starts.

Restarting the computer

On FreeDOS with JEMMEX or JEMM386 and this driver loaded, Ctrl+Alt+Del can
restart the computer although a resident program catches these keys.

Setup in DOS and a very large WIN.INI

Setup in DOS can stop with "Out of memory" when Windows 3.x has a WIN.INI of
about 50 KB or more and little DOS memory is free. Start DOS without other
resident programs and run it again, or run SETUP.EXE in Windows.

How many controllers and devices

The pool defaults to 3,840 KB (see /POOL:n), and with sound and
cameras both left out to 1,536 KB with no USB 3 (xHCI) controller and
2,560 KB with one. It supports up to 16 controllers and 64 devices as memory
permits; what does not fit is refused.

```
<!-- /MANUAL -->
