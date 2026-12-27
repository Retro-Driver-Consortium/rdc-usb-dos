# The DOS tool's functions of the programming interface

Design record 0007, section 12 (interface 0.3): `RDCU_FN_USBTREE`, `RDCU_FN_USBDESC`, `RDCU_FN_USBEJECT`, `RDCU_FN_HCS`, `RDCU_FN_INPUT`, `RDCU_FN_DISKS`, `RDCU_FN_RAWREAD`, `RDCU_FN_UNITS`, `RDCU_FN_BIOSMAP` with design record 0012's DOS drives' masks (question 190) and `RDCU_FN_LOG` with its ring (question 191). The build-host checks are of the build; the guest readings are **emulator readings, in QEMU, each single**; none was taken on a real machine.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/fntool` from `dev` at `3e42866`, the code at `13c551e`, by `scripts\build.ps1 -Target all` with `WINUSB_SRC` set, no warning, no name unresolved at the link: `RDCUDOS.SYS` 30,352 bytes, SHA-256 `c9316034c90d898194e1bc65af0b3902fc20d87c2105985d1e1ee00f1e1e84ee`; `RDCUCORE.BIN` 175,684 bytes, `69e2615a5204e32d29e64383452079d6ca95b09006c188c2aa29720b647eb75b`; the test build's `RDCUCORE.BIN` 175,784 bytes, `504ff11d09bd368a0432ee2f834500f7fecebef9cf0418165c38ad152511aace`; the same bytes again after the documents' commit |
| rdc-usb-core | `1fbca9085b74d03bff78d8cff3590734262b19fe` (`src/dos/core.commit`, unchanged), a detached work tree at that commit, compiled unmodified |
| rdc-usb-class-drivers | `a5592e746c0df2c2f4a9fc32241936e695b29d18` (`src/dos/class.commit`, unchanged), a detached work tree at that commit, compiled unmodified |
| The checks | `apimodel` 197 checks (from 74), `ejmodel` 15, `blkmodel` 52, `pitmodel` 900,819, `rtcmodel` 1,480,645, `irqmodel` 167, `keymodel` 146, the arithmetic helpers' `ar32` 102,236 and `ar16` 9,136, each 0 failures; `scripts/check-api.py --self-test` passed and `check-api.py` 206 names, 0 differences; the import check 2 and 12 binaries, 0 failures; no C runtime library in any map; `python scripts/arrival/dosranges.py check` 0 failures (421 ranges, 403 edits: the three new pinned edits of `rdcuplat.c` and `rdcublki.inc`, and the wheel word added to the existing insertion of `rdcukq.c`) |
| The Linux build | Not run: the kit read here holds Open Watcom 2's Windows binaries only. `scripts/build.sh` needed no change: the files it compiles and links are the same |
| The test scripts | `tests/dos-host/fnrun.py --calls` and `--aside` with `FNINFO.COM` (`fninfo.asm`, its code not built moved from `0010h` to `0013h`) and `FNCALL.COM` (`fncall.asm`, new), each on a qcow2 overlay over the base image, deleted with the sticks when the reading was written down |

QEMU 11.1.0 with its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium -m 32`; MS-DOS 6.22 and FreeDOS 1.4 with the XMS driver alone (`--mem raw`), `DEVICE=`; the base images of `docs/testing/winusb-1.2-baseline.md`.

## After the review, and after `dev` was merged

The log's ring changed after an independent review: its state became its place, the bytes it holds and whether its oldest byte begins a line (`rdcu_api_logput`), where it had been a free-running count of the characters written. With the count, a full ring always gave up the line its oldest byte stood in, even when that byte began a line, and after 2^32 characters the count would have started again from a small number. `apimodel` now has 199 checks: an 8-byte ring after `aaa`, `bbb` and `ccc`, each ended by LF, answers the last two lines whole; a ring whose oldest byte is inside a line answers from that line's end; and a million characters through an 8-byte ring leave its fill at 8.

Then `dev` at `31ae6cd` was merged (the pool's switch `/POOL:n` and the text check). `scripts\build.ps1 -Target all` after the merge passed with no warning: the text check, 373 files; `apimodel` 199 checks, `poolmodel` 1,415,194, `ejmodel` 15, `blkmodel` 52, `pitmodel` 900,819, `rtcmodel` 1,480,645, `irqmodel` 167, `keymodel` 146, `ar32` 102,236, `ar16` 9,136, `insttest` 212, each 0 failures; `check-api.py` 206 names, 0 differences; the import check 2 and 12 binaries, 0 failures. `RDCUDOS.SYS` 30,512 bytes, SHA-256 `f5cd284978adedb919dc38a438f24e2db83835440bd700b4f83a9d0e636c03ff`; `RDCUCORE.BIN` 175,800 bytes, `7cfa32897bcc0d80e2d8e2c079c9d4f4e4619435c215c53fb1f6db252010c63f`; the test build's 175,900 bytes. `dosranges.py check` 0 failures (421 ranges, 407 edits); `arrival.py check` 73 files, 0 differences.

`fnrun.py --calls` on MS-DOS 6.22 was read again with that build: 0 failures. `RDCU_FN_LOG` answered 13,815 bytes into 16 KB, from the image's first line, whole lines; 187 bytes into 256. The stick the BIOS numbered was refused and the second stick stopped and marked; its file was read back the same. The other readings below are of the build before the review.

## The machine of `--calls`

`piix3-usb-uhci` (PCI `00:03.0`, `8086:7020`, I/O `C000h`, line 10): a `usb-kbd` on port 1, a `usb-hub` (8 ports) on port 2, on the hub's port 1 a `usb-storage` stick of 32 MB (FAT16) that SeaBIOS numbers `81h` at boot and DOS gives `D:` through the BIOS; a second stick (32 MB, FAT16) given to QEMU unplugged. `CALLS.BAT` runs `FNCALL.COM` once for each row of `fnrun.py`'s `CALLS`, each answer with its buffer shown in hex (filled with `A5h`, 16 bytes past `buflen` shown); then the second stick is plugged into the hub's port 2 through QMP, a file of 64 KB copied to its letter, `FNCALL E` and `FNCALL E 1` run (DOS's disk reset and a cache's commit, then `RDCU_FN_USBEJECT` of the first and of the second storage device in the tree), the tree and the units asked again; QEMU is stopped and the second stick's image read on the host.

## The calls, on MS-DOS 6.22 and on FreeDOS 1.4

Both systems answered alike but for the log's length and `RDCU_FN_BIOSMAP`'s masks. On MS-DOS 6.22 the reading was made twice: the first stopped only at `fnrun.py`'s own count of devices for `FNINFO` (3 with the hub, where it looked for 2), corrected; the second, recorded here, had 0 failures, as the one on FreeDOS 1.4. In every answer `AX` was the status, and no byte past what `retlen` gives was written: the rest of the buffer and the 16 bytes past it read `A5h` (`fnrun.py`'s check of every call).

| Call (`fn`, arguments, `buflen`) | Answer | What it held |
|---|---|---|
| `RDCU_FN_USBTREE`, 32 KB | OK, `retlen` 1,716 (11 nodes) | The controller (`4000h`, UHCI, `8086:7020`, location `0018h`, I/O `C000h`, line 10, 2 ports, "UHCI"); port 1 the keyboard (id 1, `0627:0001`, full speed, driver keyboard, configuration 1, 1 interface, 100 mA, `portstatus` `0200000Bh`: active, connected, enabled, powered); port 2 the hub (id 2, `0409:55AA`, class 9, 8 ports, driver hub); below the hub, port 1 the stick (id 3, `46F4:0001`, driver BOT, 1 logical unit, no letter of the driver's: DOS has it through the BIOS) and ports 2 to 8 empty (ids `8004h` to `800Ah`, `portstatus` 0, question 225) |
| `RDCU_FN_USBTREE`, 155 bytes; 32 KB with no buffer | `RDCU_E_SMALL`, `retlen` 0, nothing written (question 221) | |
| `RDCU_FN_HCS`, 512 bytes; 31 bytes | OK, `retlen` 32; `RDCU_E_SMALL` | One controller: UHCI, state served, line 10, no EHCI, location `0018h`, `8086:7020`, 2 ports, node 0, base `C000h` |
| `RDCU_FN_INPUT`, 64; 5; 0 bytes | OK, `retlen` 48; OK, 5; `RDCU_E_SMALL` | 1 keyboard, 0 pointing devices, 1 device (id 1, keyboard), lock keys 0, speed 100 percent, flags 0 |
| `RDCU_FN_DISKS`, 4 KB; 105 bytes | OK, `retlen` 106; `RDCU_E_SMALL` | Disk 0: USB, present, BIOS disk `81h` (`shared` 2), 64,260 sectors of 512 bytes, "QEMU QEMU HARDDISK", no letter, device 3 |
| `RDCU_FN_UNITS`, 1 KB; 63 bytes | OK, `retlen` `00040080h` (128 bytes, first drive `E:`); `RDCU_E_SMALL` | Two units of a slot, both empty, no disk |
| `RDCU_FN_BIOSMAP`, 128; 72 bytes; no buffer | OK, `retlen` 108; OK, 72; `RDCU_E_SMALL` | BIOS disk `81h` is the driver's disk 0 (64,260 sectors); MS-DOS 6.22: `drives[0]` `00000004h` (`C:` from `80h`), `drives[1]` `00000008h` (`D:` from `81h`), the flag known (1); FreeDOS 1.4: every mask 0 and the flag clear (0), FreeDOS having no list of drive data tables |
| `RDCU_FN_RAWREAD` disk 0, sector 0, 1, 512 bytes | OK, `retlen` 512 | The stick's MBR, `55h AAh` at 510 |
| The same, 4 sectors into 1,024 bytes | OK, `retlen` 1,024 | Held to the buffer's two whole sectors |
| The same into 511 bytes | `RDCU_E_SMALL` | |
| Disk 0 from sector `FFFFFFF0h` | `RDCU_E_IO` | Past the disk's end |
| Disk 9 | `RDCU_E_NODEV` | |
| Disk 0, 8 sectors, count only, no buffer | OK, `retlen` 4,096 | |
| `RDCU_FN_USBDESC` of ids 1, 2 and 3, 4 KB | OK, `retlen` 58, 49 and 56 | Each the 18-byte device descriptor after its length 18, the configuration after its length (34, 25 and 32 bytes), the BOS's length 0 |
| `RDCU_FN_USBDESC` of id 1 into 20 bytes; of id `7Fh`; of `4000h` (the controller's id) | `RDCU_E_SMALL`; `RDCU_E_NODEV`; `RDCU_E_NODEV` | |
| `RDCU_FN_LOG`, 16 KB | OK, `retlen` 13,815 (MS-DOS 6.22) and 13,851 (FreeDOS 1.4) | From the image's first line (`core: init: entered by the raw switch, ...`), whole lines, ending CR LF |
| `RDCU_FN_LOG`, 256 bytes; no buffer | OK, `retlen` 187, the first line whole; `RDCU_E_SMALL` | Whole lines only (question 226) |
| `RDCU_FN_USBEJECT` of id `7Fh`; of id 1 (the keyboard) | `RDCU_E_NODEV`; `RDCU_E_BADFN` | No buffer given |
| Code `0013h` (`RDCU_FN_TBTREE`'s, not built) | `RDCU_E_BADFN`, the buffer untouched | |
| `RDCU_FN_INFO`, 108 bytes | OK, `retlen` 108, version `0003h` | `FNINFO.COM` before it read the same: `DX` `0003h`, the public block's version `0003h`, 1 controller, 3 devices, 1 disk, 2 units |

## A stick stopped for its removal

| Step | MS-DOS 6.22 | FreeDOS 1.4 |
|---|---|---|
| The second stick plugged into the hub's port 2 | Given `E:` | Given `E:` |
| `COPY C:\RDCU\F64K.BIN E:\F64K.BIN` | Copied | Copied |
| `FNCALL E`: the first storage device in the tree, id 3, the stick the BIOS numbered | `RDCU_E_DENIED` (8), nothing done (question 222) | The same |
| `FNCALL E 1`: the second, id 4 | `RDCU_E_OK` | `RDCU_E_OK` |
| `RDCU_FN_USBTREE` after it | 11 nodes; only id 4 marked "safe to remove" (`portstatus` bit 23) | The same |
| `RDCU_FN_UNITS` after it | `E:`'s unit state `02h` (changed, not present), `F:`'s `00h` | The same |
| The second stick's image read on the host after QEMU stopped | `F64K.BIN` the same 65,536 bytes | The same |

## While the driver stands aside, on FreeDOS 1.4

`fnrun.py --aside`: `FNINFO` serving, after `JEMM386 LOAD NOEMS` (the driver standing aside, record 0002, section 4.17) and after `JEMM386 UNLOAD`, as in `docs/testing/dos-host-programming-interface.md`, with the version now `0003h`: serving, standing aside (state 2, `RDCU_FN_INFO` from the kept copy, code `0013h` and `RDCU_FN_CDREQ` `RDCU_E_AWAY`) and serving again, every line as the rules give it. Then under a second `JEMM386 LOAD`, `FNCALL` of `RDCU_FN_USBTREE` (32 KB), `RDCU_FN_HCS`, `RDCU_FN_LOG` and `RDCU_FN_USBEJECT` of id 1: each `RDCU_E_AWAY` (7), `retlen` 0, its buffer untouched (question 224). `fnrun.py`'s checks: 0 failures.

The four `FNCALL` runs were first made in the same load of JEMM386 as `FNASIDE`, before its unload. Then, in three runs (one with each call's buffer cut to 64 bytes), the file `FNINFO` wrote after the unload (`FNAGAIN.TXT`) began with binary bytes, `FNINFO`'s request block and `RDCU_FN_INFO`'s answer, before its own text: its call in the HMA writes at the free space INT 2Fh `4A01h` gives (`FC84:FFF0` on this FreeDOS), and a run of `fnrun.py --aside` with `FNCALL` given no call at all read no such bytes. Read as the test program's use of the HMA meeting FreeDOS's buffers after JEMM386's unload, not as a fault of the driver, which writes nothing into a buffer while it stands aside (each of those runs showed the `A5h` untouched); the calls were moved to a second load of JEMM386 after `FNAGAIN`, and that reading is the one above.

## What was not read

A UAS device; a stick of two logical units; the failure paths of record 0012, section 6 (a flush that fails, a unit gone during the call), whose test setting is not built; an empty root port's status (both of this machine's root ports have a device); OHCI, EHCI and xHCI; a tablet or a mouse in `RDCU_FN_INPUT`; the log's ring full; `RDCU_FN_BIOSMAP` with a list of more than 16 tables of BIOS disks; the calls while Windows 3.1 in 386 enhanced mode has the controllers; MS-DOS 6.22 standing aside; the Linux build; no machine.
