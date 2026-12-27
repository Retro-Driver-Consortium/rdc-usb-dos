# Storage readings the fourth milestone left, read in QEMU

Three readings of USB sticks as DOS drives that the fourth milestone's record left unmade (roadmap tasks 3.2, 3.3 and 3.4): a stick with an extended partition, a stick given its letter again in another port, and a write-protected stick. No code was changed for them: the lines read are WINUSB's block layer as it arrived (`src/common/rdcublk.c`) and rdc-usb-class-drivers' storage core. **Every reading here is an emulator reading, in QEMU, each configuration read once;** none was taken on a machine. No roadmap task is ticked by it.

## What was built

| Item | As read |
|---|---|
| This repository | `dev` at `b0c2fe2`: `RDCUDOS.SYS` 22,160 bytes, SHA-256 `1d44c7fee1cd2d9029c52790364e0df0e91d4af2ae2250a34a067bdcde0acf46`; `RDCUCORE.BIN` 120,408 bytes, `08d6a9cbc634a05998c62853bf0d728460ea641e306beb60bd3dbd42d64829c4`, by `scripts\build.ps1 -Target src` |
| rdc-usb-core, rdc-usb-class-drivers | Commits `fdc97bdcba3fe4500d354361dd5d56aad4db9045` and `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`, compiled unmodified from the sibling checkouts |
| The test script | `tests/dos-host/readrun.py --scenario stor`, its `--variant ext`, `ports` and `ro` |

QEMU 11.1.0 (https://gitlab.com/qemu-project/qemu, commit e470268ff4), its SeaBIOS, on a Windows build host, TCG, `-machine pc,usb=off -cpu pentium -m 32`, three runs at a time on a loaded host; the baseline's installed disks of MS-DOS 6.22 and FreeDOS 1.4, each copied before use, the XMS driver alone. Every stick is QEMU's `usb-storage` on an image the script makes, plugged in after the driver has loaded, on a root port (`qemu-xhci`: a USB 2.0 port, high speed); the keys are typed on the PS/2 keyboard.

## A stick with an extended partition (task 3.3)

A 96 MB image: a primary FAT16 partition, and an extended partition holding two logical FAT16 drives, each a third of the stick, each with a file named after it; the partition table's entries by LBA. With `/R:4`, so that four units are reserved. `DIR` of each letter, a 1 KB file written to each, `CHKDSK` of the last; the three written files read from the image on the host, each from its own partition.

| System | Controller | The switch | Checks passed | Letters | Each letter's own file listed | 1 KB written to each, read on the host | `CHKDSK` of the second logical drive |
|---|---|---|---|---|---|---|---|
| MS-DOS 6.22 | `piix3-usb-uhci` | `/R:4` | 16 of 16 | `D:` the primary, `E:` and `F:` the logical drives | yes | equal, each in its partition | ran |
| MS-DOS 6.22 | `usb-ehci` | `/R:4` | 16 of 16 | the same | yes | equal | ran |
| FreeDOS 1.4 | `qemu-xhci` | `/R:4` | 16 of 16 | the same | yes | equal | ran |
| MS-DOS 6.22 | `usb-ehci` | none: two units | 12 of 14 | `D:` and `E:`; the log says `disk0: no free drive letter for partition 2 (use /R:n)` | the two | the two equal; the third not written | - |

- **An extended partition's logical drives get letters,** in the order of the chain, after the primary partition's, and each is read and written as its own volume.
- **A partition for which no unit is left gets none,** and the log says which and names the switch; nothing on the screen says so (the line is the log's). The two failed checks of the last reading are that case's own: the third letter and its file.

## The same letter in another port (task 3.2)

WINUSB's rule, as it arrived (`rdcublk.c`, "sticky"): a disk and its partition get their old unit back where that unit is still free, else the first free unit; a disk is known by the storage core's identity of it, which told the sticks of the reading apart (two of QEMU's sticks given different serial numbers had identities `019171dc` and `019171bc`). The reading is made so that the rule and "the first free unit" give different letters: two sticks with different serial numbers get `D:` and `E:`; both are unplugged; the one that had `E:` is plugged in first, into the other stick's port; then the other, into the port that is left. Then both out again, a third stick never seen plugged in, and then the first.

| System | Controller | Checks passed | First, second | The second plugged in first, in the other port | Then the first, in the other port | A third stick while both are out; then the first |
|---|---|---|---|---|---|---|
| MS-DOS 6.22 | `piix3-usb-uhci` | 15 of 15 | `D:`, `E:` | `E:`, its files | `D:`, its files | `D:`; `E:` |
| MS-DOS 6.22 | `usb-ehci` | 15 of 15 | the same | the same | the same | the same |
| FreeDOS 1.4 | `qemu-xhci` | 15 of 15 | the same | the same | the same | the same |

- **A stick gets its letter again in another port,** whichever stick is plugged in first: the one that had `E:` got `E:` though `D:` was free and came first.
- **A stick's old letter is not kept for it.** A stick never seen takes the first free unit, which may be the one an unplugged stick had; that stick then gets the next free one. With two units reserved and three sticks in turn the letters move, as WINUSB's rule has it. A first form of this reading expected the old letter to be kept and was corrected to the rule; its three runs showed what the last column shows.

## A write-protected stick (task 3.4)

QEMU presents a `usb-storage` whose drive is `readonly=on` as write-protected. `DIR`, a file read, then a copy to the stick, DOS's critical error answered Fail, `DIR` again; the image read on the host.

| System | Controller | Checks passed | The log | Read | A write | On the host |
|---|---|---|---|---|---|---|
| MS-DOS 6.22 | `piix3-usb-uhci` | 12 of 12 | `msc 0 lun 0: ... write protected`; `dos: blk: slot 0: a disk, ..., write protected` | listed, a file read | `Write protect error writing drive D`, `Abort, Retry, Fail?` | nothing written |
| MS-DOS 6.22 | `usb-ehci` | 12 of 12 | the same | the same | the same | the same |
| FreeDOS 1.4 | `qemu-xhci` | 11 of 12 | the same | the same | `Error writing to drive D: DOS area: write-protection violation attempted` | the same |

- **A write-protected stick is read, and a write to it is refused with DOS's own write-protect error;** nothing reached the stick. The one failed check on FreeDOS is the script's: it looks for the words "write protect", and FreeDOS says "write-protection".

## What was not read

- A machine and real sticks; a stick whose switch is moved while it is plugged in; a card reader.
- GPT; a partition of another file system inside an extended partition; more logical drives than units with the drives present at boot (the rule that grows the units, read by the fourth milestone for primary partitions); FAT32 logical drives; MS-DOS 7.x.
- The letters across a restart; a stick moved between two controllers; two sticks with the same serial number.
- 4K sectors and safe removal (task 3.4's other parts).

## The files

Each run's screens, port `E9h` log, QEMU command line and `result.json` were kept outside the repository with the guests; the script that made them is `tests/dos-host/readrun.py`.
