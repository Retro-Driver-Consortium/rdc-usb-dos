# Starting DOS from a USB disk

Some computers' BIOSes cannot start from a USB disk. `RDCUMKB.EXE` makes a floppy, or a primary partition of a disk, start DOS from a USB disk. The BIOS starts the floppy or partition, and `RDCUBOOT.BIN` uses `RDCUCORE.BIN` to start DOS from the USB disk as drive `80h`. `RDCUDOS.SYS` attempts to take over the disk when it loads. The loader alone serves only the USB boot disk. See [the full boot guide](dos-boot.md#starting-the-computer-from-it) for what happens if takeover fails.

## Running the maker

```
RDCUMKB d: [/U] [/Y]
RDCUMKB /?
```

1. Exit Windows and any task switcher. Use a bootable DOS disk with 512-byte sectors as the USB disk. Run `RDCUMKB` from the download's `DOS` folder or the installation folder.
2. Prepare a formatted FAT12 floppy of 1.44 MB or more with no hidden sectors in its BPB, or a primary FAT12 or FAT16 partition on an internal disk, with room for the boot files. The maker rejects floppies smaller than 720 KB. The supplied core is too large to fit on a 720 KB floppy. The start floppy or partition must use 512-byte sectors. See [the full boot guide](dos-boot.md) for requirements.
3. With `RDCUBOOT.BIN` and `RDCUCORE.BIN` beside `RDCUMKB.EXE`, run `RDCUMKB d:` with the letter and colon of the start floppy or partition. Review the changes and answer `Y` at `Continue (Y/N)?`.
4. If you want the DOS driver to take over the USB boot disk, [configure it on
   the USB disk](dos-boot.md#starting-the-computer-from-it) before restarting.
5. If using a start partition, make it active with `FDISK` or choose it in a boot manager. Plug in the USB disk and start the computer from the prepared floppy or partition.

A switch may start with `/` or `-` and may be written in uppercase or lowercase.

| Switch | What it does |
|---|---|
| none | Makes `d:` start the loader: copies `RDCUBOOT.BIN` and `RDCUCORE.BIN`, and `RDCUBOOT.CFG` where it is beside `RDCUMKB.EXE`, to the root of `d:`, saves the previous boot sector as `RDCUBOOT.SAV` if the loader's sector is not already installed, and writes the loader's boot sector. It lists what it will change and asks first, unless `/Y` |
| `/U` | Requires the installed RDCUBOOT boot sector and a readable, valid `RDCUBOOT.SAV` that matches the file system. After restoring the sector and reading it back successfully, the maker tries to delete `RDCUBOOT.BIN`, `RDCUCORE.BIN` and `RDCUBOOT.SAV`. It also tries to delete `RDCUBOOT.CFG` if it matches the one beside `RDCUMKB.EXE`. A different configuration file is kept. If the maker runs from the root of `d:`, it tries to delete only `RDCUBOOT.SAV`. A `Cannot delete <file>` message means that file remains |
| `/Y` | Changes what it lists without asking |
| `/?` | The usage text |

The maker does not start the computer from `d:`, and it does not change the USB disk: it makes the floppy or the partition in front of it start the loader.

To restore the previous boot sector, follow [Undoing a start floppy or partition](dos-boot.md#undoing-a-start-floppy-or-partition).

## RDCUBOOT.CFG

`RDCUBOOT.CFG` is an optional text file in the root of the disk the BIOS starts, beside `RDCUBOOT.BIN`: the loader reads it before it starts the image. It holds switches separated by spaces, as the driver's own line holds them, in capitals or small letters; text after `;` on a line is a comment. The loader reads at most its first 4,096 bytes.

| Switch | What it does |
|---|---|
| `/DISK:n` | Select the n-th present USB disk with 512-byte sectors, counting from 1 in the USB core's storage slot order. Disks with an unreadable first sector still count. The core selects disk n only if its first sector is readable. Before booting, the loader reads that sector again and checks the boot signature. Without this switch, the core selects the first eligible disk with a readable first sector and a boot signature |
| `/WAIT:s` | Waits up to `s` seconds for the USB disk; 15 without the switch |
| `/S` | The log of the image is also written on the text screen |
| `/D` | The log holds the debug lines as well; it goes where `/COM1` says, else to port `E9h` |
| `/COM1` | The log of the image is sent to the first serial port (COM1) instead of port `E9h` |
| `/NOXHCI` | Leave xHCI controllers to the BIOS. A USB keyboard on one may still work if the BIOS supports it. The loader cannot start from a USB disk on those controllers |
| `/NOROUTE` | Leave Intel xHCI port routing as found |
| `/NOEHCI` | Leave EHCI controllers to the BIOS, as `/NOXHCI` does for xHCI. The loader cannot start from a USB disk on those controllers |
| `/NOOHCI` | Leave OHCI controllers to the BIOS, as `/NOXHCI` does for xHCI. The loader cannot start from a USB disk on those controllers |
| `/NOUHCI` | Leave UHCI controllers to the BIOS, as `/NOXHCI` does for xHCI. The loader cannot start from a USB disk on those controllers |
| `/NOHIDE` | Leave the extended memory visible to DOS and still reserve conventional memory. DOS may overwrite the loader or USB core. Use only for diagnosis |

Several `/NO...` switches may be given together. A switch the loader does not know is passed over without a message.
