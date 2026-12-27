# WINUSB 1.2, unadapted, on DOS and Windows 1 to 3: the baseline

What WINUSB 1.2 does, built from this repository's unadapted copy (`candidate/winusb`), on MS-DOS 6.22, FreeDOS 1.4 and Windows 1.04, 2.03, 3.0, 3.1 and Windows for Workgroups 3.11, with each of QEMU's USB host controllers: a reading for later work to be compared with. **Every reading here is an emulator reading, in QEMU**, on the machine described below; none was taken on a real machine. Each run was read **once** (a single reading) unless a count is given with it. Nothing was patched: where WINUSB failed, the failure is recorded with what it showed.

The scripts that set up the guests and took the readings are in `tests/guests/` ([its README](../../tests/guests/README.md)); every run's screen text, screendumps, the guest's own output files and QEMU's command line were kept outside the repository with the guests.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `dev` at `94bbca0` (the build of `candidate/winusb` by `scripts/build.ps1`) |
| WINUSB | 1.2, https://github.com/ages2001/WINUSB, commit `931b07fed072d1234be0c9c70c0760d43a746722`: `candidate/winusb` as it arrived, and, through `WINUSB_SRC`, a clone of that repository at that commit for the files that did not arrive |
| Build | `scripts/build.ps1` with `WATCOM` (the pinned Open Watcom 2, D32), `NASM` (NASM 3.02) and `WINUSB_SRC` set: all 21 targets built, with no warning, and compared with WINUSB's release binaries exactly as `candidate/winusb/README.md`, "The first build", records (the same sizes, and the same bytes but for `WINMOUSE.DRV`, `WINUCORE.BIN` and the three VxDs not compared) |

The targets used on the guests, by SHA-256 of the files the build wrote:

| File | Used for | SHA-256 |
|---|---|---|
| `WINUSB.SYS` | The DOS driver, every run | `36fa0dfeaf31adc934c3c49af98c84fc199029fd2f0c396104be73b8e8557933` |
| `WINUCORE.BIN` | Its 32-bit core, beside it | `751d32b1add28e3e7c737b7bb8b347a649ffcc8919f61d73cd99f0725e32d37a` |
| `WINUSB.386` | The 386 enhanced mode VxD, beside it | `8a15bd7c696d8061c209b60645ad2608e844af7bbc41755b4bf67370295f31b2` |
| `WININFO.EXE` | Status, tree, partitions and log, every run | `d1f50ba93b434e610b3d5229887bbeec66cc0ac85b258e2dc84a39d0fe8184a7` |
| `WINUCD.SYS` | The CD device for MSCDEX, the CD runs | `3f37856e179ea996355815a4fc7e4d75a7337d0112b0d8f0af9efa2e6ae7390e` |
| `AUDTEST.EXE` | The sound device list and test tone, the CD and sound runs | `8f95d4ceaacb6cdf2edc22a11731e145f7c68e8844e0115f96ec7c5322c5e97d` |
| `INSTUSB.EXE` | WINUSB's installer, run once on each Windows | `e7a0ed444e9cfed33858488d7ca6628a0e5ba12377a6a48fbedd5e823b8c1616` |
| `WINMOUSE.DRV` | The Windows 3.x mouse driver INSTUSB installs | `3d9c0ff55322dc88ff928e5d7d475170d1fdf6bd103a23a92e53c265cd59200d` |

INSTUSB was given the files of the `DOS` and `WIN3X` folders as `candidate/winusb/bin-layout.txt` sorts them, and only the built ones: `INSTUSB`, `UNINUSB`, `WININFO`, `DSKBENCH`, `AUDTEST`, `WINUSB.SYS`, `WINUCORE.BIN`, `WINUCD.SYS`; `USBTREE`, `WIN30FIX`, `WINBEEP.DRV`, `WINCAM`, `WINGRP`, `WINMIX`, `WINMOUSE.DRV`, `WINSOUND.DRV`, `WINUSB.386`, `WINWHEEL`. `WINMOU12.DRV` is not built here (D14), and WINUSB's release documents (`OEMSETUP.INF`, `README.TXT`, `MANUAL.TXT`, `WINUSB.TXT`) were not given.

Three test programs, test code and not drivers of this project, from `tests/guests/guest/` at the commit of this record: `MOUSETST.COM` (`3162525f8706ad81bd480dfa6036b28b6ccc1ce3fba76ec097513679792e26c6`) and `DELAY.COM` (`6f92c58a49b5dae494a26f9034223a8e25cb49af4ac92d55afab9b2ac5105337`), assembled with NASM 3.02, and `WINEXIT.EXE` (`8dbaf611132c2d1f725f55fa784c218d5e1bf026372c4b8d277c386b011458cf`), built with the pinned Open Watcom 2. The scripts ran on Python 3.14.4 with pyfatfs 1.1.0 and pycdlib 1.22.0; 7-Zip 26.01 read the floppy images.

## The emulator and the machine

QEMU 11.1.0 (https://gitlab.com/qemu-project/qemu, commit e470268ff4), with the SeaBIOS it carries (1.17.0, https://gitlab.com/qemu-project/seabios, commit b52ca86e094d).

The machine, every run (`tests/guests/dosvm.py`, `MACHINE` and `qemu_command`):

```
qemu-system-i386 -machine pc,usb=off -cpu pentium -vga std -rtc base=localtime -net none
  -display none -m 32 -drive file=DISK,format=raw,if=ide,index=0 -boot c
  -drive if=floppy,index=0 -serial file:SERIAL (or none) -qmp tcp:127.0.0.1:PORT,server=on,wait=off
```

`pc` is QEMU's i440FX with PIIX3 (`pc-i440fx-11.1`); the Pentium model has the time stamp counter WINUSB's `MANUAL.md`, "1. Requirements", asks for. 32 MB of memory, 16 MB for Windows 1.04, 2.03 and 3.0. The 8042 keyboard controller with its PS/2 keyboard and mouse is part of the machine and cannot be left out.

The controller of a run, one of:

| Name in the tables | `-device` lines | What WININFO listed (vendor:device, PCI address, IRQ, ports) |
|---|---|---|
| UHCI (PIIX3) | `piix3-usb-uhci,id=usb` | UHCI 8086:7020 at 00:03.0, IRQ 10, 2 ports |
| UHCI (PIIX4) | `piix4-usb-uhci,id=usb` | UHCI 8086:7112 at 00:03.0, IRQ 10, 2 ports |
| OHCI | `pci-ohci,id=usb` | OHCI 106B:003F at 00:03.0, IRQ 11, 3 ports |
| EHCI | `usb-ehci,id=usb` | EHCI 8086:24CD at 00:03.0, IRQ 10, 6 ports |
| EHCI + UHCI | `ich9-usb-ehci1,id=usb,addr=1d.7,multifunction=on` and `ich9-usb-uhci1` to `3` with `masterbus=usb.0`, `firstport=0, 2, 4`, at `1d.0` to `1d.2` | UHCI 8086:2934, 2935, 2936 at 00:1D.0 to .2, IRQ 10, 10, 11, 2 ports each; EHCI 8086:293A at 00:1D.7, IRQ 11, 6 ports |
| xHCI (qemu) | `qemu-xhci,id=usb` | xHCI 1B36:000D at 00:03.0, IRQ 11, 8 ports |
| xHCI (NEC) | `nec-usb-xhci,id=usb` | xHCI 1033:0194 at 00:03.0, IRQ 11, 8 ports |

The devices, each on a port named by `bus=usb.0,port=N`: `usb-storage` on a raw image for a stick (`-drive if=none,format=raw`), `usb-storage` on an ISO image with `media=cdrom` for a CD, `usb-hub`, `usb-kbd`, `usb-mouse`, `usb-tablet`, and `usb-audio` with `-audiodev wav` writing the sound to a file. A bare EHCI takes only high-speed devices: QEMU refuses a keyboard, mouse, tablet, hub or sound device on it, so on the bare EHCI only the storage runs were read, with the three sticks on root ports 1 to 3 and no hub.

**What SeaBIOS does with USB, which the readings depend on.** SeaBIOS drives every one of these controllers at boot: a USB keyboard works through it in DOS until a driver takes the controller, and every USB stick present at boot is offered as a BIOS hard disk (INT 13h 81h, 82h, ...), behind a hub too. MS-DOS 6.22 and FreeDOS then give those sticks drive letters of their own before `CONFIG.SYS` runs. QEMU offers no option to turn SeaBIOS's USB support off, so no reading was taken with the BIOS's USB legacy support off. How keyboard input was told apart is under "How each check was read".

## The guests

| Guest | Installed from (file, SHA-256) | How | Disk |
|---|---|---|---|
| MS-DOS 6.22 | `msdos-6.22-plus-enhanced-tools-floppies`, `Disk1.img` to `Disk3.img` | Setup from the three floppies, every screen answered with its default (`textsetup.py --answers msdos622`) | 256 MB, one FAT16 partition |
| FreeDOS 1.4 | `freedos-1.4-livecd.iso` (`FD14LIVE.iso` of `FD14-LiveCD.zip`) | The live CD's installer: English, partition the whole disk, restart, format, US keyboard, "Plain DOS system" | 1 GB, one FAT32 partition |
| Windows 3.1 | `win3.1-3.10.103-floppies`, `Disk01.img` to `Disk06.img` | Batch Setup, `SETUP /H:` with `tests/guests/guest/w31.shh`, from the floppies' files in one folder, on a copy of the MS-DOS 6.22 disk | as MS-DOS |
| Windows for Workgroups 3.11 | `wfw3.11-oem-floppies`, `Disk01.img` to `Disk08.img` | As 3.1, with `wfw.shh` | as MS-DOS |
| Windows 3.0 | `win3.0-floppies`, `DISK01.IMG` to `DISK07.IMG` | Setup from the floppies' files in one folder, by hand: Enter on the text screens (the detected list: MS-DOS System, VGA, Microsoft or IBM PS/2 mouse, PC/XT keyboard), the three optional procedures cleared, "make all modifications", Return to DOS | as MS-DOS |
| Windows 2.03 | `win2.03-floppies`, `disk1.img` to `disk5.img` | `A:SETUP` from disk 1, by hand: `C:\WINDOWS`, IBM PC/XT/AT, EGA (> 64K), US keyboard, Microsoft Mouse (Bus or Serial), no printer, United States; the disks put in as Setup named them | as MS-DOS |
| Windows 1.04 | `win1.04-floppies`, `D1_Setup.img` to `D6_Write.img` | `A:SETUP` from the Setup disk, by hand: `C:\WINDOWS`, keyboard 1 (IBM and compatibles, USA), Microsoft Mouse (Bus/Serial), EGA (more than 64K), no printer; the disks put in as Setup named them | as MS-DOS |

The media by file and SHA-256 (the maintainers' copies under their install-media folder, named as its `MANIFEST.txt` names them; each was copied before use and only the copy was used):

| File | SHA-256 |
|---|---|
| `dos/msdos-6.22-plus-enhanced-tools-floppies/Disk1.img` | `b88030401122d234ea6aafba3cfed7de2b7b1782700a67be5498edca6f9fec5d` |
| `dos/msdos-6.22-plus-enhanced-tools-floppies/Disk2.img` | `e1d48a415495a17d65316d5328a91d7df0910fb1e42b0b07e7dbf8a4b4df305a` |
| `dos/msdos-6.22-plus-enhanced-tools-floppies/Disk3.img` | `52a3b4e7f5973c38f2517dbb20426bf5c8bd62f202e84a85d3d7283401d5e63c` |
| `dos/freedos-1.4-livecd.iso` | `c48a9dcf4b8e22f44e268a9879745f0bd88c061195ac584e6ef2deb0477f81fb` |
| `win1-3/win3.1-3.10.103-floppies/Disk01.img` | `86a56b7068993037ae950d0c81b29029b154e8c068c3f72f5e5e51a5833be8e2` |
| `win1-3/win3.1-3.10.103-floppies/Disk02.img` | `c8343fd2b8be589df1d3634cd73c7e6eb493e1009a7b58fdbaf856db113665c7` |
| `win1-3/win3.1-3.10.103-floppies/Disk03.img` | `1f5e2bd0d96d1aabd4e83690f208f4b0b637f029bf53c93f0823291fe1fb6f0f` |
| `win1-3/win3.1-3.10.103-floppies/Disk04.img` | `ba4f934f75b80d8e7652a077b49724db67c7daa5c529cc877cb91a32f99ae576` |
| `win1-3/win3.1-3.10.103-floppies/Disk05.img` | `4560f34f960b54bec30a4d8cd90c94fc4e6d1f45814c8659d1e5626afce9c8c3` |
| `win1-3/win3.1-3.10.103-floppies/Disk06.img` | `3747b2670dfbc5c5e91396853f372a1ffd6aa876e5af442518172bfb59a4ad15` |
| `win1-3/wfw3.11-oem-floppies/Disk01.img` | `e25b14977909417decc4f66552d0d9203e5e9fd7db218618045800689cd00b9a` |
| `win1-3/wfw3.11-oem-floppies/Disk02.img` | `605ad983dd31ef67530932b73859d9dd66b7ff8c4b98e1a5b9b2969090e61260` |
| `win1-3/wfw3.11-oem-floppies/Disk03.img` | `4cf217bd4d90c19810373ce220cb19ee179c47d65dd3381708be03f9c0fb3372` |
| `win1-3/wfw3.11-oem-floppies/Disk04.img` | `99746e8858d100c8e7101f7b78f730cb96e235b10160f3c29d73c49bf843ab85` |
| `win1-3/wfw3.11-oem-floppies/Disk05.img` | `89bf30cd8e3dbe0030f8765d7fabf2311169284b44e1b0c1e825a17b56e4d91a` |
| `win1-3/wfw3.11-oem-floppies/Disk06.img` | `5b740ab651fba8326adc85162e144684de5419104d0e3f05e415badbde6b75c2` |
| `win1-3/wfw3.11-oem-floppies/Disk07.img` | `68635c62f2664e9e53398a02305c22888a8d4ec720d05894d10b6b9a33f93fac` |
| `win1-3/wfw3.11-oem-floppies/Disk08.img` | `454c5aa20389c02ce7f518923523e0579495f1672aa1d3fc755e37c03b117f9e` |
| `win1-3/win3.0-floppies/DISK01.IMG` | `58de1cb3b39a91656fcbb3c3555719f6cddd206b11d11fddbef27a5c3087b61c` |
| `win1-3/win3.0-floppies/DISK02.IMG` | `4d338459ac4a550da5361e77e0cb81cc9591b6058f3fed346e58275ef0d58e42` |
| `win1-3/win3.0-floppies/DISK03.IMG` | `b23c61486a5c72d92e287de6a7be6a88d20d99d1241a82f4f7abbf8c4daa5bca` |
| `win1-3/win3.0-floppies/DISK04.IMG` | `2368eabf5b12387597ca3e2713cf8eb96d56ceee188b80e75b26c08dce04c906` |
| `win1-3/win3.0-floppies/DISK05.IMG` | `c09cc57d178ab7f03d5e6fed86a944fa0d56e41f7001b7d5f2e78c896fed9004` |
| `win1-3/win3.0-floppies/DISK06.IMG` | `c94b7816a792881e8062be95b4b8519272129a57db2ebe7a48b9e9871714cf5f` |
| `win1-3/win3.0-floppies/DISK07.IMG` | `c31b4919016bafaf14366731f810bad0e6b4eebe3d655900c71cfa922780fec3` |
| `win1-3/win2.03-floppies/disk1.img` | `7dcfc9c2933fa808306b34ab6ec6c0de46ec1e485994a767a3ab1b706cc4b692` |
| `win1-3/win2.03-floppies/disk2.img` | `f5a0f17c126e5742cd93d9173e52b092ba07eb6347cb4eb1f99f0223b4c755a3` |
| `win1-3/win2.03-floppies/disk3.img` | `8da41ec7546921d5ef48c617ab454919f4ed0c74ebefd91278ffe7e95f2bc812` |
| `win1-3/win2.03-floppies/disk4.img` | `4f61d16e4f19fec9d2fc47329c16c389feb3c07c63d2af2c234d11c441ecf7a6` |
| `win1-3/win2.03-floppies/disk5.img` | `0e45deea26b4c98fccee58220ed955c6e33edb89531c094ac9936eb60debf072` |
| `win1-3/win1.04-floppies/D1_Setup.img` | `cb1a306a4d4c4de94fcc44e2d41198e7346df23f756e5025e2f57051695173f6` |
| `win1-3/win1.04-floppies/D2_Build.img` | `f1f5f0b81c400b713c96bf8fe5c2bd13ce2cd2d20752a86b2634c483876d1510` |
| `win1-3/win1.04-floppies/D3_Utility.img` | `5552ca3420ef2454154e3286e74fd0a826b5635603e2087fefd076cda7f9ebee` |
| `win1-3/win1.04-floppies/D4_Font.img` | `b24964fc896fa8cb27dc8be1c0d087886c1ab15ae95624891df2cb21fcf6688d` |
| `win1-3/win1.04-floppies/D5_Apps.img` | `0394d3513960fd2c721d82da4eb83f6456686cff767f79a5d4d1532928e47eb3` |
| `win1-3/win1.04-floppies/D6_Write.img` | `0fa003f82e4e7d85c7db1f6ba3f1168e988c7a0ab64295b8ed2d3ab9eb344fdd` |
| `win1-3/win1.04-floppies/D7_Spdisk.img` | `57eeed4f6dd9ea9af1ad257a3f57f1b2c931136980bca4b23e7ffb8e4bfe75e2` |

WINUSB was installed on each Windows with `INSTUSB` as its `MANUAL.md`, "3. Installation", says ("Set up which of them?" answered 1), and each Windows 3.x was then started once so that `WINGRP.EXE` made the WINUSB group. What INSTUSB did is under "INSTUSB".

## How each check was read

`baseline.py` copies the installed disk for each run, writes `CONFIG.SYS` and `AUTOEXEC.BAT` itself, and the guest runs the checks from `AUTOEXEC.BAT` as batch files, writing what they print into `C:\RT\OUT`, read back after QEMU stopped; it prints markers (`@@HOTPLUG`, ...) that the host follows in VGA text memory to act at the right moment. `SMARTDRV` is not loaded. The memory variants:

| Variant | MS-DOS 6.22 `CONFIG.SYS` | FreeDOS `FDCONFIG.SYS` |
|---|---|---|
| HIMEM | `DEVICE=C:\DOS\HIMEM.SYS`, `DOS=HIGH`, `DEVICE=...\WINUSB.SYS` | `DEVICE=C:\FREEDOS\BIN\HIMEMX.EXE`, the same |
| EMM386 | `DEVICE=C:\DOS\HIMEM.SYS`, `DEVICE=C:\DOS\EMM386.EXE NOEMS`, `DOS=HIGH,UMB`, `DEVICEHIGH=...\WINUSB.SYS` | `DEVICE=C:\FREEDOS\BIN\JEMMEX.EXE NOEMS`, `DOS=HIGH,UMB`, `DEVICEHIGH=...\WINUSB.SYS` |
| none | as HIMEM without `WINUSB.SYS`: the control | the same |

Each also has `FILES=40`, `BUFFERS=20`, `LASTDRIVE=Z` and a `SHELL=` line. `WINUSB.SYS` was loaded with no switch, unless a run names one. On the Windows disks it was loaded from where INSTUSB put it (`C:\WINDOWS` for 3.x, `C:\WINDRV` for 1.04 and 2.03).

The kinds of run:

- **Storage, sticks at boot (S).** Root port 1: a 40 MB stick, FAT16 (`KNOWN16.TXT`, `KNOWN16.BIN`, 300 KiB of known bytes). Root port 2: a hub (`usb-hub`, 8 ports), with a 40 MB FAT16 stick (`KNOWNHUB`) on its port 1 and a 300 MB FAT32 stick (`KNOWN32`) on its port 3. Each stick has its own MBR disk signature, one partition at sector 63. The guest lists every drive D: to J:, then for each stick finds the letter holding its `.TXT`, lists it, copies the `.BIN` off and compares it with `FC /B`, copies a 300 KiB file onto it and compares that, writes a line with `ECHO` and types it back; the host then checks the copied file and the stick image's new files byte for byte. Then a 20 MB stick (`HOTPLUG.TXT`) is plugged in through QEMU's monitor (`drive_add`, `device_add usb-storage`; on the hub's port 2, root port 3 on xHCI, root port 4 on the bare EHCI); the guest waits up to 30 seconds for a letter holding `HOTPLUG.TXT`, lists it and types the file; the stick is removed (`device_del`), WININFO is read 8 seconds later and the letter listed again. Then Ctrl+Alt+Del (sent as keys) and a second boot, where WININFO and the first stick are read again ("restart").
- **Storage, sticks plugged in after the driver (L).** The same sticks and hub, plugged in by `device_add` once `AUTOEXEC.BAT` runs, so that the BIOS does not offer them as its own disks; `WINUSB.SYS /R:4` (four letters, the switch of `MANUAL.md`, "Options"), since with the default of two the third stick gets none. The same checks.
- **Keyboard and mouse (H).** Root port 1: `usb-kbd`; root port 2: `usb-mouse`. `MOUSETST 12` reads INT 33h for 12 seconds while the host moves the mouse ten times by (20, 10) and presses and releases the left, then the right button (QMP `input-send-event`). Then `COPY CON C:\RT\OUT\KBD.TXT`, and the host types `USB KEYS 123 abc`, Enter, Ctrl+Z, Enter. QEMU sends key events to the keyboard added last, here the USB keyboard, not the machine's PS/2 keyboard. Without WINUSB, SeaBIOS delivers the USB keyboard's keys to DOS itself (the control); with `WINUSB.SYS /NOHID` the same keys do not arrive at all (the second control): once WINUSB has the controller, a key that arrives came through WINUSB. Ctrl+Alt+Del is sent the same way.
- **Tablet (T).** As H with `usb-tablet` in place of the mouse, moved by absolute positions.
- **CD and sound (C).** Root port 1: a CD (`usb-storage`, `media=cdrom`) on an ISO 9660 image holding `CDKNOWN.TXT` and `CDKNOWN.BIN`; root port 2: `usb-audio`, its output written by QEMU to a WAV file. `DEVICE=C:\RT\WINUCD.SYS` after `WINUSB.SYS`, `MSCDEX.EXE /D:WINUCD01` (`SHSUCDX.COM /D:WINUCD01` on FreeDOS), the CD's letter found and listed, `CDKNOWN.BIN` copied off and compared by the host; `AUDTEST /USB` (the device list), then `AUDTEST /USB TONE 440` (its two-second tone), and the host reads the largest sample of the WAV file.
- **Windows.** After the DOS checks of S or H, `CD \WINDOWS` and `WIN` (`/S` standard mode, `/3` 386 enhanced mode, or plain); `WIN.INI` `run=` gets `C:\RT\WINCHK.BAT` (WININFO, the first stick's listing and MEM from a DOS session inside Windows), `WINFILE.EXE` (maximized, so that its drive bar shows), `C:\RT\WINEXIT.EXE` (ends the session after 90 seconds) and, in H runs, `NOTEPAD.EXE`. 30 seconds after `WIN`: a screendump; in H runs the mouse moved and a second screendump (the pointer counts as moved when the two differ), then `USB KEYS IN WINDOWS` typed into Notepad, a screendump, Alt+F4 and N. After Windows: WININFO and the first stick's listing at once, then again 10 seconds later. On Windows 1.04 and 2.03 there is no File Manager or `WINEXIT.EXE`; `run=` gets only `WINCHK.BAT`, and 75 seconds after `WIN` the host tries to leave Windows from the MS-DOS Executive by keys: Alt+F, X and Enter in the first runs, Alt+S (Special), E (End Session) and Enter in later ones.

## Results

221 runs make up the tables, each configuration read once except those counted in finding 8; the diagnostic and trial runs are named where they are used. "ok" in a storage cell means: the letter found, the directory listed, the known file copied off and equal to its source (`FC /B`, and the host's byte comparison), 300 KiB written and equal (`FC /B`, and the stick image read by the host after the run), the written line typed back. "not reached": the run stopped at an earlier failure. "-": not run (a bare EHCI takes no full-speed device; some Windows checks were read on a subset of controllers only).

### The driver loads

In every run with `WINUSB.SYS` that reached `CONFIG.SYS` (all but the hangs at boot below), the driver printed

```
WINUSB 1.2 - USB, Thunderbolt, touchpad - DOS, Windows 1.x/2.x/3.x/95/98/ME
WINUSB: USB active in DOS / standard mode
WINUSB: drives F: G: H: I:
```

with the letters it reserved: two by default (`D: E:` with no stick at boot), four when three sticks were present at boot (its rule, `MANUAL.md`, "Options", `/R:n`: the partitions found at boot plus one spare), and the first letter after the drives DOS had already given (`F:` on MS-DOS 6.22 and `G:` on FreeDOS, whose kernel had given the three BIOS sticks `D:` to `F:`). No core exception (`WINUSB CORE EXCEPTION`) appeared in any run. The banner names no controller, IRQ or memory figure; WININFO gave the controllers and IRQs (in the machine table above, the same in every run of a controller), its log gave "pool 3584K" and a measured time stamp counter of about 3,000,000 kHz, and `MEM /C` gave the memory:

| System, memory manager | WINUSB conventional | WINUSB upper | XMS used, with WINUSB / without (the control) |
|---|---|---|---|
| MS-DOS 6.22, `HIMEM.SYS`, `DEVICE=` | 12,688 bytes with four letters, 12,592 with two | 0 | 4,132,864 / 65,536 bytes: 4,067,328 more |
| MS-DOS 6.22, `EMM386.EXE NOEMS`, `DEVICEHIGH=` | 0 | 12,720 bytes with four letters, 12,624 with two | 4,342,928 / 275,616 bytes: 4,067,312 more |
| FreeDOS 1.4, `HIMEMX.EXE`, `DEVICE=` | 12,496 bytes (four letters and two alike) | 0 | 4,131K / 159K: 3,972K more |
| FreeDOS 1.4, `JEMMEX.EXE NOEMS`, `DEVICEHIGH=` | 0 | 12,496 bytes | 4,387K / 415K: 3,972K more |

Loaded with `DEVICEHIGH=` under EMM386 or JEMMEX the driver went entirely into an upper memory block. Under EMM386 and JEMMEX it ran its core through VCPI with no message about it on the screen; every check that passed with `HIMEM.SYS` alone passed under them too, except as the tables show.

### DOS

**MS-DOS 6.22**

| Check | UHCI PIIX3 | UHCI PIIX4 | OHCI | EHCI | EHCI+UHCI | xHCI qemu | xHCI NEC |
|---|---|---|---|---|---|---|---|
| Loads, HIMEM (S) | ok | ok | ok | ok | ok | ok | ok |
| FAT16 stick at boot (BIOS letter D:) | D: ok | D: ok | D: read ok, write FAIL | D: ok | D: ok | D: ok | D: ok |
| FAT16 stick behind hub, at boot (E:) | E: ok | E: ok | not reached | E: ok | E: ok | E: ok | E: ok |
| FAT32 stick behind hub, at boot | F: placeholder | F: placeholder | not reached | F: placeholder | F: placeholder | F: placeholder | F: placeholder |
| Stick hot plugged and removed | G: ok | G: ok | not reached | G: ok | G: ok | G: ok | G: ok |
| Restart | ok | ok | not reached | ok | ok | ok | ok |
| Loads high, EMM386 (S) | ok | ok | ok | ok | ok | ok | ok |
| EMM386: FAT16 stick, hub stick | D: ok / E: ok | D: ok / E: ok | D: read ok, write FAIL / not reached | D: ok / E: ok | D: ok / E: ok | D: ok / E: ok | D: ok / E: ok |
| EMM386: hot plug; restart | G: ok; ok | G: ok; ok | not reached; not reached | G: ok; ok | G: ok; ok | G: ok; ok | G: ok; ok |
| Sticks after load, own letters: FAT16 | D: ok | D: ok | D: read ok, write FAIL | D: ok | D: ok | D: ok | D: ok |
| ... hub stick; FAT32 | E: ok; F: placeholder | E: ok; F: placeholder | not reached; not reached | E: ok; F: placeholder | E: ok; F: placeholder | E: ok; F: placeholder | E: ok; F: placeholder |
| USB keyboard (COPY CON), HIMEM | ok | ok | ok | - | ok | ok | ok |
| USB mouse, INT 33h, HIMEM | ok | ok | ok | - | ok | ok | ok |
| Restart by USB Ctrl+Alt+Del | ok | ok | ok | - | ok | ok | ok |
| Keyboard / mouse, EMM386 | ok / ok | ok / ok | ok / ok | - | ok / ok | ok / ok | not reached / not reached |
| Restart, EMM386 | ok | ok | ok | - | ok | HANG | not reached |
| USB tablet, INT 33h | buttons ok, motion FAIL | buttons ok, motion FAIL | buttons ok, motion FAIL | - | buttons ok, motion FAIL | buttons ok, motion FAIL | buttons ok, motion FAIL |
| USB CD (WINUCD + MSCDEX) | ok | ok | ok | - | ok | ok | ok |
| USB sound (AUDTEST TONE) | ok | ok | ok | - | ok | ok | ok |

**FreeDOS 1.4**

| Check | UHCI PIIX3 | UHCI PIIX4 | OHCI | EHCI | EHCI+UHCI | xHCI qemu | xHCI NEC |
|---|---|---|---|---|---|---|---|
| Loads, HIMEMX (S) | ok | ok | ok | ok | ok | ok | ok |
| Sticks at boot (FreeDOS's BIOS letters D: E: F:) | unreadable | unreadable | unreadable | unreadable | unreadable | unreadable | unreadable |
| Stick hot plugged and removed | G: ok | G: ok | G: ok | G: ok | G: ok | G: ok | G: ok |
| Sticks after load, FAT16 | D: ok | D: ok | D: read ok, write FAIL | D: ok | D: ok | D: ok | D: ok |
| ... hub stick; FAT32 | E: ok; F: ok | E: ok; F: ok | not reached; not reached | E: ok; F: ok | E: ok; F: ok | E: ok; F: ok | E: ok; F: ok |
| Restart, HIMEMX | ok | ok | not reached | ok | ok | ok | ok |
| JEMMEX: sticks after load, FAT16; FAT32 | D: ok; F: ok | D: ok; F: ok | D: read ok, write FAIL; not reached | D: ok; F: ok | D: ok; F: ok | D: ok; F: ok | D: ok; F: ok |
| JEMMEX: restart (sticks now at boot) | HANG | HANG | not reached | HANG | HANG | HANG | HANG |
| USB keyboard / mouse, HIMEMX | ok / ok | ok / ok | ok / ok | - | ok / ok | ok / ok | ok / ok |
| USB keyboard / mouse, JEMMEX | ok / ok | ok / ok | ok / ok | - | ok / ok | ok / ok | ok / ok |
| USB CD (WINUCD + SHSUCDX) | ok | ok | ok | - | ok | ok | ok |
| USB sound (AUDTEST TONE) | ok | ok | ok | - | ok | ok | ok |

How the hot plug was reported: nothing on the screen; the stick got the first free reserved letter (`G:`) within the 30 seconds waited, and WININFO's log read `disk3 part 0 -> G:` on plugging and `usb: xHCI 00:03.0 port 3: device 5 disconnected`, `G: removed` on removal (the xHCI run quoted). After removal WININFO showed the slot empty, and `DIR G:` answered "Invalid drive specification" on MS-DOS 6.22 and "File not found. - 'G:'" on FreeDOS, with no Abort, Retry, Fail prompt.

A FAT32 stick on MS-DOS 6.22 got a letter as WINUSB's manual describes: a placeholder drive whose volume label reads `FAT32`, not a readable FAT32 drive. On FreeDOS it was read and written like the FAT16 sticks.

The CD: `MSCDEX` (and `SHSUCDX` on FreeDOS) took `D:` for `WINUCD01`, the ISO's two files were listed and `CDKNOWN.BIN` copied off equal to its source. The sound: `AUDTEST /USB` listed `0: QEMU USB Audio [USB Audio] 46F4:0002, 48000 Hz, play, synth`; `AUDTEST /USB TONE 440` printed "Playing 440 Hz on device 0 (44100 Hz 16-bit stereo, 2 s), any key stops." and then "(underrun reported)" in every run, and QEMU's WAV file held about 382,000 samples with a peak of 8192, the tone.

### Windows

**Windows 3.1**

| Check | UHCI PIIX3 | UHCI PIIX4 | OHCI | EHCI | EHCI+UHCI | xHCI qemu | xHCI NEC |
|---|---|---|---|---|---|---|---|
| Standard mode (S): started, stick in DOS box | std, DOS core; D: listed | std, DOS core; D: listed | not reached | std, DOS core; D: listed | std, DOS core; D: listed | std, DOS core; D: listed | std, DOS core; D: listed |
| Standard mode: leave | ok; stick read at once, read after 10 s | ok; stick read at once, read after 10 s | not reached | ok; stick read at once, read after 10 s | ok; stick read at once, read after 10 s | ok; stick read at once, read after 10 s | ok; stick read at once, read after 10 s |
| Standard mode (H): USB mouse / keys | pointer moved, keys typed | pointer moved, keys typed | pointer moved, keys typed | - | pointer moved, keys typed | did not start | did not start |
| 386 enhanced (S): started, stick in DOS box | enh., VxD; D: listed | enh., VxD; D: listed | not reached | enh., VxD; D: listed | enh., VxD; D: listed | enh., VxD; D: listed | enh., VxD; D: listed |
| 386 enhanced: leave | ok; stick NOT read at once, read after 10 s | ok; stick NOT read at once, read after 10 s | not reached | ok; stick NOT read at once, read after 10 s | ok; stick NOT read at once, read after 10 s | ok; stick NOT read at once, read after 10 s | ok; stick NOT read at once, read after 10 s |
| EMM386 (`DEVICEHIGH`), standard and 386 enhanced (S): started, leave | ok, ok | - | - | - | - | ok, ok | - |
| 386 enhanced (H): USB mouse / keys | pointer moved, keys typed | pointer moved, keys typed | pointer moved, keys typed | - | pointer moved, keys typed | did not start | did not start |

**Windows for Workgroups 3.11**

| Check | UHCI PIIX3 | UHCI PIIX4 | OHCI | EHCI | EHCI+UHCI | xHCI qemu | xHCI NEC |
|---|---|---|---|---|---|---|---|
| Sticks at boot (S): started | NO (logo) | NO (logo) | not reached | NO (logo) | NO (logo) | NO (logo) | NO (logo) |
| No sticks (H): started; mouse / keys | enh., VxD; pointer moved, keys typed | enh., VxD; pointer moved, keys typed | enh., VxD; pointer moved, keys typed | - | enh., VxD; pointer moved, keys typed | did not start | did not start |

**Windows 3.0**

| Check | UHCI PIIX3 | UHCI PIIX4 | OHCI | EHCI | EHCI+UHCI | xHCI qemu | xHCI NEC |
|---|---|---|---|---|---|---|---|
| 386 enhanced, sticks at boot (S) | enh., VxD; D: listed | enh., VxD; D: listed | not reached | enh., VxD; D: listed | enh., VxD; D: listed | enh., VxD; D: listed | enh., VxD; D: listed |
| 386 enhanced (H, no DOS box): mouse / keys; leave | pointer moved, keys typed; ok | - | pointer moved, keys typed; ok | - | pointer moved, keys typed; ok | did not start | - |
| Standard mode (S) | std, DOS core; ok; stick read at once, read after 10 s | - | - | - | - | std, DOS core; ok; stick read at once, read after 10 s | - |
| Real mode (S) | std, DOS core; ok; stick read at once, read after 10 s | - | - | - | - | std, DOS core; ok; stick read at once, read after 10 s | - |
| 386 enhanced, sticks after load (L, no DOS box): leave; stick after | ok; NOT read at once, read after 10 s | - | - | - | - | ok; read at once | - |
| Real mode (H): mouse / keys | pointer moved, keys typed | - | - | - | - | did not start | - |

**Windows 2.03 (`SETVER` added) and 1.04** (UHCI PIIX3, OHCI, EHCI + UHCI and xHCI qemu read)

| Check | UHCI PIIX3 | UHCI PIIX4 | OHCI | EHCI | EHCI+UHCI | xHCI qemu | xHCI NEC |
|---|---|---|---|---|---|---|---|
| 2.03, sticks at boot (S): started, drive bar `A C D E F` | ok | - | not reached | - | ok | ok | - |
| 2.03, keyboard and mouse (H): Windows started | ok, menus by USB keys | - | ok | - | ok | did not start | - |
| 1.04, sticks at boot (S): started, drive bar `A C D E F` | ok | - | not reached | - | ok | ok | - |
| 1.04, keyboard and mouse (H): Windows started | ok, menus by USB keys | - | ok | - | ok | did not start | - |

The USB drives were seen in Windows: File Manager's drive bar showed `a c d e f` (screendumps of Windows 3.1 standard and 386 enhanced mode, UHCI and xHCI, read by eye), and the DOS session that `WIN.INI` started listed the first stick in every Windows 3.x run that started. WININFO in that session read "running in Windows 386 enhanced mode (VxD)" in 386 enhanced mode, that is with `WINUSB.386` loaded, and "running in DOS / Windows standard mode (DOS core)" in standard and real mode. In Windows 2.03's and 1.04's MS-DOS Executive the drive bar showed `A C D E F`. INSTUSB's `WINMOUSE.DRV` moved the Windows 3.x pointer with the USB mouse (the screendumps before and after the mouse was moved differ, in every run marked "pointer moved") and the USB keyboard typed into Notepad. In Windows 1.04 and 2.03 the USB keyboard opened the MS-DOS Executive's menus and its End Session box; the harness's Enter on that box did not end the session, so leaving Windows 1.04 and 2.03, and what followed, was not read. No sound was played in Windows.

### Failures and other findings

Each with what was seen. "Not attributable to WINUSB" means that the control without `WINUSB.SYS` failed the same way.

1. **OHCI: a write of 4 KiB or more to a stick stops the stick and the machine.** Every OHCI storage run, MS-DOS 6.22 and FreeDOS, at boot or plugged in after: reads and comparisons were correct, then the first 300 KiB write failed. On the screen: `Write fault error writing drive D`, `Abort, Retry, Ignore, Fail?` and, after Fail, more of the same; the run never got past it. Step by step at the prompt (`diagwrite.py`, MS-DOS 6.22 and FreeDOS, the stick plugged in after the driver loaded, `/D /COM1`): a one-line `ECHO` to the stick and a 1 KiB `COPY` were written and compared equal; the 4 KiB `COPY` never returned, and the screen and keyboard stopped. WINUSB's log at the first failure: `usb: dev 1 ep 81 transfer timeout (13 bytes)` (the 13-byte Bulk-Only status), `msc: BOT reset recovery`, then `usb: dev 1 ep 00 transfer timeout (0 bytes)` three times and `usb: dev 1 ep 02 transfer timeout (31 bytes)`, repeating. The same write on UHCI in the same step-by-step run, and on every other controller in the matrix, was correct. The CD (reads only) and the keyboard and mouse worked on OHCI. Two configurations, as asked; QEMU's own OHCI log was not read.
2. **FreeDOS: a stick present at boot cannot be read.** SeaBIOS offers each stick as a BIOS disk and FreeDOS's kernel gives it a letter (`D:`, `E:`, `F:`, with "WARNING: using suspect partition" lines). WINUSB found them already DOS drives (`disk0 part 0: already a DOS drive through the BIOS, skipped`) and served their INT 13h calls (`BIOS disk 81h is disk0 (QEMU QEMU HARDDISK): its INT 13h calls are served here`), but every read of them failed: `Error reading from drive D: DOS area: general failure`, `(A)bort, (I)gnore, (R)etry, (F)ail?`. The control without WINUSB failed the same way, so FreeDOS reading these BIOS disks fails before WINUSB is involved; with WINUSB they get no usable letter either. Plugged in after the driver, the same sticks were read and written on WINUSB's own letters. On MS-DOS 6.22 the same BIOS letters were read and written through WINUSB's INT 13h service.
3. **FreeDOS with JEMMEX: the restart hangs when sticks are present at boot.** After Ctrl+Alt+Del, the second boot (the sticks now offered by the BIOS) stopped after `FreeCom version 0.86` and never ran `FDAUTO.BAT`, on all six controllers that reached it. With `HIMEMX.EXE` the same restart completed; JEMMEX without WINUSB and with the sticks at boot also completed it (the control `ctl-f-S-en-uhci`).
4. **Windows for Workgroups 3.11 does not start when sticks were present at boot.** Its logo stayed on the screen for the whole run (240 seconds after `WIN`), on the six controllers that reached Windows (OHCI stopped at its write failure before); with `WINUSB.SYS /NOVXD` the same (UHCI). The controls started and left Windows normally: without WINUSB with the same sticks, and with WINUSB and the sticks plugged in after the driver loaded (UHCI each). Windows 3.1 in 386 enhanced mode with the same sticks at boot started on every controller that reached it.
5. **Right after 386 enhanced mode ends, the sticks are briefly gone.** In every Windows 3.1 run in 386 enhanced mode that ended, and in Windows for Workgroups 3.11 with the sticks plugged in after the driver, the first access to the stick's letter after Windows gave `Sector not found reading drive D` and `Abort, Retry, Fail?`, and WININFO at that moment read `Disks 0` with the root ports `connecting`; ten seconds later WININFO read three disks again and the stick was listed. After standard mode, and after Windows 3.0 in standard and real mode, the first access worked; after Windows 3.0 in 386 enhanced mode it failed once (UHCI) and worked once (xHCI).
6. **The USB tablet's position does not reach INT 33h.** `MOUSETST` read the left and right buttons of `usb-tablet`, but the position stayed at its reset value (`X=0140 Y=0064`) and the motion counters at 0, on every controller, MS-DOS 6.22 and FreeDOS. WINUSB's manual says that in DOS the absolute position becomes relative PS/2 motion; no DOS mouse driver using the PS/2 interface was loaded, only WINUSB's own INT 33h.
7. **xHCI with a USB keyboard and mouse: Windows does not start, on every Windows.** Both xHCI models: Windows 3.1 in either mode and Windows for Workgroups 3.11 left the display uninitialized (QEMU's screendump: "Guest has not initialized the display (yet)"), Windows 3.0 in 386 enhanced and real mode, 2.03 and 1.04 stopped part-drawn; the screendumps before and after the mouse moved and the keys were typed were the same. The same machines with sticks only (no keyboard or mouse) started every Windows. Not attributable to WINUSB: Windows 3.1 standard mode with the xHCI keyboard and mouse and no `WINUSB.SYS` failed identically (the two screendumps equal); QEMU's CPU reset log showed no reset during it. With `WINUSB.SYS /NOHID` the DOS checks stopped at the keyboard, as expected, so that case did not reach Windows.
8. **xHCI with a USB keyboard and mouse under EMM386: the boot stops after `HIMEM`.** MS-DOS 6.22, `EMM386.EXE NOEMS`: some boots stopped after "HIMEM is testing extended memory...done." with no EMM386 or WINUSB line: with WINUSB, 2 of 5 first boots (both on the NEC model) and 3 of the 3 restarts that followed a completed first boot; without WINUSB (`ctl-d-H-en-*`), 2 of 4 first boots (one on each model) and none of the 2 restarts. FreeDOS with JEMMEX on the same machines booted and restarted every time. Not attributable to WINUSB for the first boot; whether WINUSB makes the restart worse is not settled by these counts.
9. **Two sticks with the same first sector.** A single reading from the first trial run, before the test sticks had a disk signature each, so that the two FAT16 sticks' MBRs were the same bytes: WINUSB matched both to the BIOS disk 81h (`disk0 is BIOS disk 81h`, `disk1 is BIOS disk 81h`, from `first sector fc30a908, BIOS disks cd8dfaf4 fc30a908`), served the INT 13h calls of 83h only, and MS-DOS's own letters `D:` and `E:` for those sticks gave `General failure reading drive D` and `... drive E`. With a signature per stick (every other run) each stick was matched to its own BIOS disk.

Findings about the systems, not WINUSB:

- **Windows 3.0's Setup** puts its own `HIMEM.SYS` (2.60) and `SMARTDRV.SYS` in `CONFIG.SYS`; with them Windows 3.0 stopped at its logo in real and standard mode and returned at once from `WIN /3`, with and without WINUSB (probes, single readings). With MS-DOS 6.22's `HIMEM.SYS`, which the runs used, it started in all three modes.
- **Windows 2.03 needs `SETVER`.** Without `DEVICE=C:\DOS\SETVER.EXE` (which MS-DOS 6.22's Setup had put in `CONFIG.SYS` and the runs' own `CONFIG.SYS` first left out) `WIN` returned to DOS at once, with and without WINUSB; with it Windows 2.03 started with WINUSB. Windows 1.04 started without it.
- **Windows 3.0 in 386 enhanced mode keeps a finished DOS session open**, so `WINEXIT.EXE` could not end Windows while `WINCHK.BAT`'s session stayed ("Application still active"); those runs read the in-Windows checks but not leaving Windows, and the runs without `WINCHK.BAT` read leaving it.
- **Windows 1.04 with INSTUSB's `CONFIG.SYS` and `AUTOEXEC.BAT`** (`WINUCD.SYS`, `MSCDEX`, `SMARTDRV`, no USB controller in the machine) showed only a blank screen after `WIN` (a probe, single reading); with the runs' own files it started. Not diagnosed.

### INSTUSB

On Windows 3.1, Windows for Workgroups 3.11 and Windows 3.0 it found the installation, asked which to set up, and did what WINUSB's manual lists: `DEVICE=C:\WINDOWS\WINUSB.SYS` and `DEVICE=C:\WINDOWS\WINUCD.SYS` and `LASTDRIVE=Z` in `CONFIG.SYS`, `C:\DOS\MSCDEX.EXE /D:WINUCD01` at the top of `AUTOEXEC.BAT`, `mouse.drv=winmouse.drv`, `WINWHEEL.EXE` in `load=`, `WINSOUND.DRV` for `wave=`, `midi=` and `aux=`, the MIDI Mapper setup, and the WINUSB group (on 3.0 written into `PROGMAN.INI` and `WINUSB.GRP` at once, on 3.1 and 3.11 through `WINGRP.EXE` at the next start of Windows); on 3.0 also `WINBEEP.DRV` as `sound.drv`. Each changed file's original was kept as `.WNU`. On Windows 2.03 and 1.04 it installed into `C:\WINDRV` and said `C:\WINDRV\WINMOU12.DRV missing: the mouse driver is left as it is` (not built here, D14). Two things seen with its files:

- The line it put at the top of `AUTOEXEC.BAT` while that file was running made `COMMAND.COM` read on at the old offset: "Bad command or file name", then the next lines ran again, among them INSTUSB itself, which asked its question a second time.
- With its `AUTOEXEC.BAT`, `MSCDEX` gave `WINUCD01` the letter `D:`, which WINUSB had reserved (`WINUSB: drives D: E:`) and hides while empty; WINUSB's manual says such a letter is left to the other driver.

### Keyboard input: how it was told apart

Without WINUSB, the USB keyboard typed into `COPY CON` through SeaBIOS (`ctl-d-H-n-uhci`, `ctl-d-H-n-xhci`, `ctl-f-H-n-uhci`); with `WINUSB.SYS /NOHID` nothing arrived (`ctl-d-H-nohid-uhci`) and Ctrl+Alt+Del did nothing either. In every run with WINUSB the keys arrived, so they came through WINUSB, which injects them into the 8042 (its manual, "4. How it works"). Without WINUSB, INT 33h answered no driver (`RESET AX=0000`); with `/NOHID` it answered `AX=FFFF BX=0002` but moved nothing.

## What was not read, and why

- **Windows 95, every release.** No installed Windows 95 image was available to use through an overlay (the installed images found held Windows 98 Second Edition and ME, not 95), and installing one needs a product key, which was not used: not read here, waiting for a key. Read since in [`winusb-1.2-baseline-win95.md`](winusb-1.2-baseline-win95.md).
- **Windows 3.11** (the non-Workgroups retail release, held as floppies): not installed, for time.
- **Real hardware**: none. Every reading is an emulator reading.
- **USB legacy support off**: SeaBIOS's USB keyboard and disk support cannot be turned off from QEMU's command line; the controls above stand in for it.
- **On the bare EHCI**: no keyboard, mouse, tablet, hub, CD with sound, or Windows input run, since QEMU accepts only high-speed devices there. QEMU has no high-speed hub, so a hub was read only behind UHCI, OHCI, the EHCI's companions and xHCI.
- **A device behind a hub at the full depth**: one hub level only.
- **Leaving Windows 1.04 and 2.03**, and the checks after it: the harness's keys did not end their sessions (above).
- **Windows 3.0 in 386 enhanced mode with the in-Windows DOS session and leaving it in the same run** (above); and Windows 3.0's standard and real mode, Windows 3.1 with EMM386, and Windows 2.03 and 1.04 on UHCI PIIX4, EHCI and the NEC xHCI: not run, for time.
- **Sound in Windows** (`WINSOUND.DRV`, `WINMIX.EXE`), **WINWHEEL**, **USBTREE**, **WINCAM**, **WINBEEP.DRV** and `WIN30FIX.COM`: not run. `WINMOU12.DRV` (Windows 1 and 2) is not built here (D14).
- **UAS** (`usb-uas`), **cameras**, **touchpads**, **USB MIDI**, **recording**, **USB4 and Thunderbolt**, and **booting from a USB stick**: not read.
- **The mouse in DOS through a DOS mouse driver** (`MOUSE.COM`, CTMOUSE) on the PS/2 path WINUSB injects into: not read; only WINUSB's own INT 33h was read.
- **Hot plug of a hub, a keyboard or a mouse**: not read; only a stick, and in the late runs a hub with sticks behind it plugged in before the checks.
- **Repeat readings**: each run once, but for the EMM386 and xHCI boots of finding 8, counted there.
- **QEMU's own device logs** (`-d` with USB trace events) for the OHCI write failure: not read.

## Where the readings are kept

Outside the repository, with the guests: for each run its QEMU command line, the text of every screen line seen, the screendumps, WINUSB's serial log where `/COM1` was given, and the guest's `C:\RT\OUT` files, by the run names used above (`d-S-x-uhci`: MS-DOS 6.22, storage, HIMEM, UHCI; `f-` FreeDOS, `w31-`, `wfw-`, `w30-`, `w203sv-`, `w104-` the Windows; `ctl-` the controls). `summarize.py` reads them back into the tables' cells.
