# 0002 - FreeDOS started from a USB disk, JEMM386, the driver loaded high: the boot disk is lost

**State:** changed and read. Design record 0002, section 4.49, borrows a checked conventional-memory buffer for BIOS sector reads at INIT and restores its contents after each read. Where the BIOS disk stays unread, the boot-disk controller fallback from section 4.12 and its EDD refinements still apply.

## What was observed

FreeDOS 1.4 started from a USB disk that the BIOS serves as drive `80h`; `FDCONFIG.SYS` loads `HIMEMX.EXE`, `JEMM386.EXE NOEMS`, `DOS=HIGH,UMB` and `DEVICEHIGH=C:\RDCU\RDCUDOS.SYS`. The driver loads and logs:

```
dos: blk: BIOS disk 80h: the BIOS did not read sector 0
dos: blk: 1 BIOS disk(s), 1 read for the match; 0 drive(s) DOS has of them (FreeDOS: every FAT partition)
dos: blk: disk0 part 0 -> D:
```

It takes the controller, cannot match the disk with the BIOS's `80h` (it has no sector of `80h` to compare), and gives the disk a unit of its own, `D:`. The BIOS can no longer read `80h`, nothing serves its INT 13h calls, and `C:` is gone. FreeDOS then stops:

```
Bad or missing Command Interpreter: C:\FREEDOS\BIN\COMMAND.COM C:\FREEDOS\BIN /E:1024 /P=C:\FDAUTO.BAT
 Enter the full shell command line:
```

With `DEVICE=` in place of `DEVICEHIGH=`, the same machine reads `80h` through the BIOS, matches it, and goes on running from `C:` (22 of 22 checks).

## On what

`RDCUDOS.SYS` and `RDCUCORE.BIN` of `dev` at `003d405`, in QEMU 11.1.0 with its SeaBIOS, QEMU's `usb-ehci` with the guest's disk on a `usb-storage` device and no other disk; read once, an emulator reading (`docs/testing/dos-host-usb-boot.md`).

## Where it comes from

BIOS code that writes to physical memory can miss the driver's upper-memory buffer when the memory manager maps it from elsewhere. The earlier HMA read did not help in this configuration. Section 4.49 replaces that path with a borrow from conventional memory. If a safe spot cannot be used, the driver falls back to its own buffer. Load with `DEVICE=` if that fallback leaves the disk unread.

## Read after the change

The build of this change was read in QEMU with SeaBIOS, with a single emulator reading per configuration. FreeDOS 1.4 with HIMEMX and JEMM386 matched and served the BIOS-numbered EHCI stick with `DEVICEHIGH=` under both `DOS=HIGH,UMB` and `DOS=UMB`, using `conv at 9008`. FreeDOS booted from USB on UHCI with the driver loaded high matched and served drive `80h` and served it again after restart. MS-DOS 6.22 with EMM386 and `DEVICEHIGH=` matched and served the BIOS-numbered EHCI stick using `conv at 1bf0 (tail)`. The `DEVICE=` controls passed. The `MARK1` and `MARK2` drivers ran in order around `RDCUDOS.SYS` and DOS reached the prompt.

MS-DOS 6.22 booted from USB on UHCI with EMM386 and the driver loaded high stopped before the driver banner. The control without this driver also stops in this rig (see [the USB boot test](../testing/dos-host-usb-boot.md)). The rig could not read the MS-DOS 7.1 qcow2 base. DBLSPACE and DRVSPACE preloads, the before-and-after `pmemsave` dump, DR-DOS, QEMM and 386MAX were not read. The [test record](../testing/dos-host-high-bios-buffer.md) gives the configurations and host results.

## What could be done

As put to the maintainers, who chose (b) (the roadmap's question 82); as built, every controller is left, since the disk's own cannot be told (record 0002, section 4.12).

- (a) Kept as the documented limit, the page now saying that it includes the disk DOS started from, and that the machine then does not finish starting (done with this issue: `docs/using/dos-driver-limits.md`).
- (b) (a), and the driver refuses to take a controller when a read through the BIOS at INIT returned nothing for a BIOS disk it cannot then match: it says so and leaves that controller to the BIOS, so that the machine at least starts. This is a per-controller choice of what is taken (tasks 1.3 and 1.11) and needs a design section.
- (c) The reads at INIT made to work when the driver is loaded high. One attempted fix corrupted FreeDOS's memory chain and was reverted (record 0002, section 4.5); another would need its own design.
