# Starting DOS from a USB disk

`RDCUBOOT` starts DOS from a USB disk the computer's BIOS cannot start. It is a boot loader on a floppy or a small primary partition: the computer starts the floppy or the partition, `RDCUBOOT` finds the USB disk, serves it as the BIOS's first hard disk (drive `80h`) and starts DOS from it. The USB disk runs DOS as it would from a hard disk. When `RDCUDOS.SYS` loads, it attempts to take over the boot disk. On success it serves the disk along with the other USB devices it supports.

`RDCUMKB.EXE` makes the start floppy or partition and undoes it. `RDCUBOOT.BIN` is the loader, `RDCUCORE.BIN` the image it starts, and `RDCUBOOT.CFG` an optional file of switches. The maker copies the loader, core and optional configuration file from its own folder to the start disk's root. It saves the previous boot sector as `RDCUBOOT.SAV`.

## What you need

- A 386 or later with a PCI BIOS, and DOS 5.0 or later (or FreeDOS). For `RDCUDOS.SYS` to take the disk over, the USB disk needs an XMS driver.
- Memory estimates: 7 MB for the loader alone, 11 MB with `RDCUDOS.SYS` at its default pool, or 14 MB with `/POOL:6592`. The amount the BIOS reserves can raise these estimates. See "The memory it keeps".
- A USB disk with a bootable DOS installation, of 512-byte sectors.
- For a start floppy: a formatted FAT12 floppy of 1.44 MB or more with 512-byte sectors and no hidden sectors in its BPB. The maker rejects floppies smaller than 720 KB. The supplied core is too large to fit on a 720 KB floppy.
- For a start partition: a primary FAT12 or FAT16 partition of an internal hard disk, of 512-byte sectors, that the computer can start (made active or chosen in a boot manager). It must not be the partition DOS itself started from while you make it, and exactly one primary partition-table entry may describe it.
- `RDCUBOOT.BIN` and `RDCUCORE.BIN` beside `RDCUMKB.EXE`, `RDCUBOOT.CFG` beside it if wanted, and room for them on the start disk.
- The USB disk plugged in when the computer starts, or within the wait `RDCUBOOT` gives it.

The maker does not start the computer from `d:`, and it does not change the USB disk: it does not format the disk, copy DOS or write a partition table. Make the floppy or the partition first, and install DOS on the USB disk as you would on a hard disk.

For either method, [set up the DOS driver on the USB disk before booting](#starting-the-computer-from-it) if you want it to take over the disk.

## Making a start floppy

1. At a DOS prompt, change to the download's `DOS` folder or the folder the driver is installed in (`RDCUMKB.EXE`, `RDCUBOOT.BIN` and `RDCUCORE.BIN` must be together), and run `RDCUMKB A:`.
2. Review the list of changes and answer `Y` at `Continue (Y/N)?`.
3. Plug in the USB disk. Put the floppy first in the boot order or choose it in the boot menu, then start the computer.
4. Once DOS is running, you can remove the floppy.

A run looks like this (the drive letter and the files present are yours):

```
A:, a floppy of FAT12, is to be made a start floppy for RDCUBOOT:
  RDCUBOOT.BIN copied to its root and compared
  RDCUCORE.BIN copied to its root and compared
  its boot sector saved as RDCUBOOT.SAV
  the RDCUBOOT boot sector written around its BPB and read back
A BIOS that guards boot sectors may ask whether this write is wanted: it is.
Continue (Y/N)? Y
Done. Start the computer from A: with the USB disk plugged in.
```

The `RDCUBOOT.CFG` line appears where that file is beside the maker.

## Making a start partition

1. Run `RDCUMKB D:`, using the letter of the primary FAT12 or FAT16 partition to start from.
2. Review the list of changes and answer `Y` at `Continue (Y/N)?`.
3. Make the partition active with `FDISK` or choose it in a boot manager. The maker does not change the partition table.
4. Plug in the USB disk and start the computer from that partition.

The maker shows this message when it finishes:

```
Done. D: starts RDCUBOOT once its partition is the one the computer starts: make it active with FDISK, or choose it in a boot manager.
```

## The installer's offer

1. At the end of an interactive `RDCUINS.EXE` run from DOS, answer `Y` to `Make one now (Y/N)?` if it is asked. After `SETUP.EXE`, `/Y` or a redirected run, run `RDCUMKB` yourself.
2. Enter the drive letter and colon for the start floppy or partition.
3. Review the changes listed by `RDCUMKB.EXE` and answer `Y` at its confirmation prompt.

The uninstaller lists local fixed drives with a `RDCUBOOT.SAV` in the root and leaves them alone. To restore the original boot sector before uninstalling, follow [Undoing a start floppy or partition](#undoing-a-start-floppy-or-partition).

## Running the maker

```
RDCUMKB d: [/U] [/Y]
```

Give the drive letter with its colon. A switch may start with `/` or `-`, in capitals or not, before or after the drive letter.

| Switch | What it does |
|---|---|
| `/U` | Restores the original boot sector if the installed sector is still RDCUBOOT's and `RDCUBOOT.SAV` contains a valid sector matching the file system. After a successful readback, the maker tries to delete the loader and core files and a matching `RDCUBOOT.CFG`, then `RDCUBOOT.SAV`. If the maker runs from the target drive's root, it tries to delete only `RDCUBOOT.SAV` |
| `/Y` | No question: the maker lists what it will do and does it. It does not answer a question the BIOS asks by itself about writing a boot sector |
| `/?` | The usage |

Without `/Y` the maker asks `Continue (Y/N)?` after its list. `Y` or `N` is taken in either case; anything else asks again; the end of the input (a batch file with none) counts as no.

The maker installs the boot sector and files in this order.

1. Copy the files and compare them with the ones beside it. If the maker runs from the target drive's root, it only compares the files.
2. If the disk still has its original boot sector, save it as the read-only file `RDCUBOOT.SAV` and read it back.
3. Write the new boot sector around the disk's BPB and read it back.
4. Print instructions for starting from the disk.

A failure stops the run. Files already copied stay on the disk. If the boot sector write fails, `RDCUBOOT.SAV` holds the original sector where it was saved.

### Undoing a start floppy or partition

1. Go to the folder you ran the maker from when you made the disk, so it can compare any `RDCUBOOT.CFG` it copied.
2. Run `RDCUMKB d: /U` with the letter and colon of the start floppy or partition.
3. Review what will be restored and deleted, then answer `Y` at `Continue (Y/N)?`.

### A second run, and the saved sector

A disk made by this package already has the `RDCUBOOT` boot sector. A second run does not save the sector again; `RDCUBOOT.SAV` keeps the sector the first run saved. If the sector is not `RDCUBOOT`'s and a `RDCUBOOT.SAV` is already there, the maker writes the sector now on the disk over it, and its list says so: keep a copy of `RDCUBOOT.SAV` if you want the older sector. Without `RDCUBOOT.SAV` the disk cannot be undone.

### Exit codes

| Code | Meaning |
|---|---|
| 0 | Done, or `/?` (the usage). Under `/U`, a `Cannot delete <file>` line means that file stays |
| 1 | A wrong argument or no drive letter (the usage), a refusal, a boot sector or `RDCUBOOT.SAV` that could not be read, or `N` to the question: nothing was changed. Also a file that could not be copied or is not the one beside `RDCUMKB.EXE`, or a `RDCUBOOT.SAV` that could not be written: the files it has copied or overwritten stay, and the boot sector is not written |
| 2 | Windows (or a task switcher) is running: run the maker from DOS |
| 3 | The boot sector could not be written, or did not read back the same; the files stay, and `RDCUBOOT.SAV`, where there is one, holds the sector before |

## What the maker refuses

Each refusal is shown before anything is written, and the disk is not changed:

- a run inside Windows, or under a task switcher;
- a drive that is a network drive, SUBST, or not a DOS drive;
- a drive of `RDCUDOS.SYS`, a drive mounted from a BIOS disk it serves, or a disk the running `RDCUBOOT` serves;
- the hard-disk partition DOS itself started from (a floppy DOS started from may be made, its sector saved first);
- a BPB of other than 512-byte sectors, or with no boot signature;
- FAT32;
- a floppy of FAT16, smaller than 720 KB, or with hidden sectors in its BPB;
- a partition that does not match exactly one primary FAT12 or FAT16 entry of the BIOS's hard disks;
- a BPB the maker rejects: a cluster of 0 sectors or of a count that is not a power of two, a root directory count that is not a multiple of 16, no reserved sector, no FAT, counts that end before the first cluster, or a FAT too small for its clusters;
- when making a start disk, `RDCUBOOT.BIN` or `RDCUCORE.BIN` not beside the program;
- for `/U`: the sector there is not `RDCUBOOT`'s, there is no `RDCUBOOT.SAV`, or the saved sector is not one this file system's boot sector was made from (a label changed since is not a reason to refuse).

## The files on the start disk

| File | What it is |
|---|---|
| `RDCUBOOT.BIN` | The loader the boot sector starts |
| `RDCUCORE.BIN` | The image of the USB core the loader starts |
| `RDCUBOOT.CFG` | Optional switches for the loader, read from the root |
| `RDCUBOOT.SAV` | The boot sector the disk had, read-only, for `/U` |

Keep the files at the root. The boot sector reads no attributes: a folder or a volume label named `RDCUBOOT.BIN`, before the file, is taken for it. Do not delete `RDCUBOOT.SAV` unless you do not want the disk to be undoable.

## RDCUBOOT.CFG

The loader reads `RDCUBOOT.CFG` from the start disk's root if it is there; without it the defaults are used. Put it beside `RDCUMKB.EXE` before you run the maker, and the maker copies it. Its first 4,096 bytes are read. Text after a `;` to the end of the line is a comment. The switches are in capitals or lower case, separated by spaces or on lines of their own, and each begins with `/`. Several `/NO...` switches may be given together. A switch the loader does not know is passed over without a message.

| Switch | What it does |
|---|---|
| `/DISK:n` | Select the n-th present USB disk with 512-byte sectors, counting from 1 in the USB core's storage slot order. Disks with an unreadable first sector still count. The core selects disk n only if its first sector is readable. Before booting, the loader reads that sector again and checks the boot signature. Without this switch, the core selects the first eligible disk with a readable first sector and a boot signature |
| `/WAIT:s` | Wait up to `s` seconds for the disk, 0 to 65535; 15 when not given |
| `/S` | The USB core's log on the screen as well |
| `/D` | The USB core's debug log |
| `/COM1` | The USB core's log on COM1 instead of port `E9h` |
| `/NOXHCI`, `/NOEHCI`, `/NOOHCI`, `/NOUHCI` | Leave that kind of controller to the BIOS. A USB keyboard on it may then work, where the BIOS has its own USB keyboard support; a USB disk on it is not found by `RDCUBOOT` |
| `/NOROUTE` | Leave Intel xHCI port routing as found |
| `/NOHIDE` | Leave the extended memory visible to DOS and still reserve conventional memory. DOS may overwrite the loader or USB core. Use only for diagnosis |

```
/WAIT:30
/DISK:1
; the USB keyboard is on the UHCI controller, which is left to the BIOS
/NOUHCI
```

## Starting the computer from it

1. If you want the DOS driver to take over the USB boot disk, prepare the USB
   disk by hand before restarting. Copy `RDCUDOS.SYS` and `RDCUCORE.BIN` to the
   same directory on the USB disk. In that disk's active startup file
   (`CONFIG.SYS` or `FDCONFIG.SYS` on FreeDOS if it uses that file), add a
   `DEVICE=` line for `RDCUDOS.SYS` after the XMS driver. Use the drive letter the USB disk will have when it boots and add
   any driver switches you want to use. Do not use `/NOMSC` or `/WIN`.
2. Plug in the USB disk before starting the computer or while `RDCUBOOT` waits for the disk.
3. Start the computer from the prepared floppy or partition. The loader shows its banner, waits for the disk and starts DOS from it.

The disk model and memory figures vary.

```
RDCUBOOT: the USB disk <model>, <n> MB, is drive 80h
extended memory kept: <n> KB at <m> KB
starting the USB disk as drive 80h; the BIOS's other hard disks from 81h
```

DOS sees the USB disk as its first hard disk, drive `80h`, and the first sector of the disk is started as a BIOS would start a hard disk: a partitioned disk's MBR starts its active partition, or the disk's own DOS boot sector starts DOS. `RDCUBOOT` serves the disk only if its first sector is read and ends with the boot signature (`55AA`).

Through `RDCUBOOT`, the BIOS's other hard disks are numbered from `81h` without a gap, so the drive letters DOS gives them can differ from a start without `RDCUBOOT`. A USB disk the BIOS numbered and whose device path names a controller `RDCUBOOT` takes is taken out of the numbers, and a line says so:

```
RDCUBOOT: the BIOS's drive 81h is a USB disk of a controller taken here: it has no number now
```

One that `RDCUBOOT` cannot tell from one of its own is kept and answered "not ready":

```
RDCUBOOT: the BIOS's drive 81h cannot be told from a USB disk: answered "not ready"
```

A USB disk the BIOS numbered but whose controller it does not name is kept as a number; where `RDCUBOOT` takes that controller, the BIOS then fails it after its own time-outs. If the disk `RDCUBOOT` starts is the BIOS's own `80h`, a line says so and the computer could start it without the loader:

```
RDCUBOOT: the USB disk is the BIOS's own drive 80h: the computer can start it without RDCUBOOT
```

Without `RDCUDOS.SYS`, the loader serves only the USB disk DOS starts from. Do not start Windows (see "Windows"). The loader's resident part stays in the chain of the BIOS's disk calls for the rest of the run.

During initialization, the driver looks for the loader and tries to read the boot disk through it. To take over, the driver stops the loader's controllers, starts its own and checks that it can serve the disk. After a successful takeover, the loader stays below the driver and continues translating the BIOS's other disks. The driver prints the following line when it has taken the disk over:

```
RDCUDOS: drive 80h is served by RDCUBOOT: taken over
```

If the driver cannot read the boot disk during initialization, it leaves the boot disk's controller group alone if it can identify and leave that group. Otherwise it leaves all USB controllers alone.

If takeover fails after the loader stops, the driver tries to restart the loader when it can safely do so. If the loader resumes serving the disk, DOS continues from it. Otherwise the driver reports that the computer must be restarted.

```
RDCUDOS: the USB disk DOS started from could not be taken back: restart the computer
```

## Limits

### No USB keyboard before the driver

`RDCUBOOT` takes the USB controllers from the BIOS to find the disk. A USB keyboard on a controller the loader takes cannot type at DOS's `F8` prompt or in a `CONFIG.SYS` menu before `RDCUDOS.SYS` loads. A PS/2 keyboard works. On a PC without a keyboard controller the driver does not give that keyboard back; the disk DOS started from still works ([limits](dos-driver-limits.md#a-pc-without-a-keyboard-controller)).

Where the BIOS has its own USB keyboard support, leave the keyboard's controller to the BIOS, with the switch for it in both `RDCUBOOT.CFG` and the driver's `DEVICE=` line in the active DOS startup configuration (`/NOUHCI`, `/NOOHCI`, `/NOEHCI` or `/NOXHCI`; `dos-driver-switches.md`). The USB disk must not be on that controller, since `RDCUBOOT` then cannot find it.

### The memory it keeps

`RDCUBOOT` takes about 5 MB at the top of the extended memory, from 2 MB or above, for its tables, the USB core and its pool, and about 11 to 14 KB at the top of the conventional memory for itself, the 4 KB page its VCPI path keeps included. It always lowers the top of conventional memory (`40:13h`). By default it also hides the extended memory it uses by answering BIOS memory-size calls (INT 15h). With `/NOHIDE`, it skips the INT 15h hook and the extended memory remains visible to DOS.

The memory is not given back for the run. When `RDCUDOS.SYS` takes the disk over, the driver takes a block of its own of about the same size, and `RDCUBOOT` keeps its block for the rest of the run. That block stays hidden unless `/NOHIDE` was used. A controller whose stop was not proven at takeover may still reach it. Two images of the USB core are in memory for the run.

The loader needs a contiguous block of extended memory starting at or above 2 MB. Some BIOSes reserve memory at the top of RAM, which reduces the space available. If the block cannot fit, the loader reports `not enough extended memory for the USB core`. A machine with 16 MB or more leaves more room. `/NOHIDE` still uses the extended memory and lets DOS overwrite it.

### 512-byte sectors

The boot sector and the loader's FAT reader read 512-byte sectors only, and the maker refuses a BPB of another sector size. The start floppy or partition must be one of 512-byte sectors and, for the loader's reader, FAT12 or FAT16.

The USB disk DOS starts from must also report 512-byte sectors. A disk of 4,096-byte sectors is passed over, and the loader then says that it found no USB disk.

### V86 memory managers

A V86 memory manager (EMM386, JEMM386, QEMM) may be used if it keeps its VCPI service on and is loaded before `RDCUDOS.SYS`, never after it. A manager started with its VCPI service turned off (`NOVCPI`) leaves drive `80h` "not ready" and `RDCUDOS.SYS` cannot load.

1. Load `HIMEM.SYS` or `HIMEMX`.
2. Load `RDCUDOS.SYS` with `DEVICE=`. Loading with `DEVICE=` puts the driver's BIOS disk buffer in conventional memory. See [No safe conventional-memory buffer for BIOS disk reads](dos-driver-limits.md#no-safe-conventional-memory-buffer-for-bios-disk-reads).

Example `CONFIG.SYS` without a V86 memory manager:

```
DEVICE=HIMEM.SYS
DEVICE=RDCUDOS.SYS
```

You can use `DOS=HIGH`.

### The partition table is not written

The maker writes the partition's boot sector, not the partition table. It does not make the partition active and does not change the MBR. Make the partition active with `FDISK`, or choose it in a boot manager; a disk whose MBR starts only the active partition starts `RDCUBOOT` once that partition is made active.

### Windows

Load `RDCUDOS.SYS` before starting Windows 3.x in real or standard mode (`WIN /R` or `WIN /S`), and check that it took the disk over. Windows for Workgroups 3.11 starts only in 386 enhanced mode, so it cannot be started this way. When DOS started from a USB hard disk that `RDCUDOS.SYS` serves as drive `80h`, the driver refuses a 386 enhanced-mode start.

```
RDCUDOS: Windows is not started: it would start from the USB disk this driver serves, which it hands over to Windows
```

Without `RDCUDOS.SYS`, `RDCUBOOT` cannot refuse Windows. Windows could start and lose access to the disk. Starting Windows 95, 98 or ME from a disk served by the loader is unsupported in this release.

### Another DOS USB driver

Do not load another DOS USB driver with `RDCUBOOT`. A driver such as WINUSB's takes the controllers `RDCUBOOT` runs, and the loader's transfers then fail. Setup also refuses a known DOS USB driver (`dos-driver-install.md`).

## If it does not start

A failure shows its line, and then `RDCUBOOT stopped. Press a key to start from the next device.`; the key gives the start to the BIOS's next device, as its boot order has it. `No RDCUBOOT.BIN` and `RDCUBOOT.BIN was not read whole` wait for a key without that line.

| Line | What it means and what to do |
|---|---|
| `No RDCUBOOT.BIN` | The start disk's root has no `RDCUBOOT.BIN`, or the boot sector could not read it. Check the file is at the root, and make the disk again if it is not |
| `RDCUBOOT.BIN was not read whole` | The copy is damaged, or its chain on the disk is. Make the disk again |
| `the boot disk's FAT is damaged` | A file's chain on the start disk is not sound. Check the disk (`CHKDSK` or `SCANDISK`) and make it again |
| `the boot disk's BPB is not one RDCUBOOT can read` | The start disk is not FAT12 or FAT16 of 512-byte sectors, or its BPB is one the loader refuses. Remake it |
| `RDCUCORE.BIN not found on the boot disk`, `RDCUCORE.BIN is not an image of this package`, `RDCUCORE.BIN is built for another version of the USB core`, `RDCUCORE.BIN cannot be started by RDCUBOOT`, `RDCUCORE.BIN and its pool do not fit the core window` | The start disk's files are not this package's, or are of another version. Copy the package's files: run the maker from the installed folder |
| `not enough extended memory for the USB core` | The computer has less memory than the loader needs (see "The memory it keeps") |
| `no USB disk to start` | No 512-byte USB disk with a readable boot sector was found within the wait. Check that the disk is plugged in, that it is one of 512-byte sectors and starts DOS, that `/NOXHCI` to `/NOUHCI` does not leave its controller to the BIOS, and give `/WAIT:s` more time |
| `the USB disk's first sector could not be read as a start sector` | The chosen disk's first sector could not be read, or does not end with the boot signature (`55AA`). Check that the disk is a bootable DOS disk |
| `the USB core did not start` | The USB core refused to start on this computer, its controllers or memory. The BIOS's next device is started instead |
| `RDCUBOOT is already in memory` | The loader was started a second time, and it does not take the memory twice. Restart the computer |

## In the text manual

The package's text manuals, the files of `MANUALS`, are assembled from these blocks (`scripts/rdcu-manual.py`); edit its text here. The manual file of the limits is in [Known limits of the DOS driver](dos-driver-limits.md#in-the-text-manual).

<!-- MANUAL BOOT.TXT 1 -->
```text
Starting DOS from a USB disk
----------------------------

If the BIOS cannot start the USB disk, RDCUBOOT can start a bootable
DOS installation on a USB disk with 512-byte sectors.

  1. In the download's DOS folder or the installation folder, run
     RDCUMKB A: (RDCUBOOT.BIN and RDCUCORE.BIN beside it). Use a 1.44 MB
     FAT12 floppy with no BPB hidden sectors (720 KB is only the maker's
     floor). Or give the letter of a BIOS-bootable primary FAT12 or FAT16
     partition with one matching entry, other than DOS's boot partition.
     Either target needs 512-byte sectors and room for both files.
  2. Review and confirm. The old boot sector is saved.
  3. For driver takeover, copy RDCUDOS.SYS and RDCUCORE.BIN together onto
     the USB disk. In its CONFIG.SYS (or FDCONFIG.SYS if used), add the
     DEVICE= line after XMS. Use the USB disk's drive
     letter as it will be when DOS boots from it.
  4. Plug in the USB disk. Boot the floppy via the boot order or menu.
     For a partition, make it active with FDISK or choose it in a boot
     manager, then boot from it.

See LIMITS.TXT, "Known limits of the DOS driver", for BIOS disk reads,
Windows startup and disk removal.


```
<!-- /MANUAL -->
