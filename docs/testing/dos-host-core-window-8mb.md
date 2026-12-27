# The core window of two page tables, 8 MB (design record 0042, section 3.3)

What `RDCUDOS.SYS` and `RDCUBOOT.BIN` do with the core window of two page tables (question 1081, option (b)): the image at `80004000h`, the pool after it, the window's pages past `80400000h` through the second table placed after the pool. **Every reading here is an emulator reading, in QEMU, each configuration read once on the machine that ran it (the loader legs on two machines).** Nothing was read on a machine.

## What was read

The build of `wt/corecatch` at `94db735f` (its `src` is the same at `41e996ab`), rdc-usb-core at `d3d0edf6` (contract 0.38), rdc-usb-function-drivers at `b0a6d004`:

| File | Bytes | SHA-256 |
|---|---|---|
| `out\dos\RDCUCORE.BIN` | 885,248 | `f01c2af3dac9913169d2ee80e9f1ea3089fe99e34b9ef52e4c34e7589f1217e7` |
| `out\dos\RDCUDOS.SYS` | 45,168 | `b79647b3dc3ada0a3e1aefdcfba8a9c761eca319b8fb8cfbfe76f6040418cd8c` |
| `out\dos\test\RDCUBOOT.BIN` | 13,476 | `ed2ba4a12aa4e45dd629a4d5052fba331eb08686366fc0bf3cb7f31575720487` |
| `out\dos\test\RDCUBS.BIN` | 512 | `57cb123c0bbd1f110c98fa379284d9bd53c34a06c0fb1a106bec3d965ad522dd` |

QEMU 11.1.0 on a Windows host, `-machine pc`, 32 MB, `-cpu pentium`. The guests' disks are overlays of installed MS-DOS 6.22 (SHA-256 `1fb2d50e11c7915ff1f8423a4a6888b894bc0007d92e7b87c56560f4b8231e87`) and FreeDOS 1.4 (`4aabb08c0fa67b80e8735541464d987c9ff55fea4babe1d20d4c1a278786c2ec`), each only read. Real mode is the XMS driver alone (HIMEM.SYS, HIMEMX); VCPI is EMM386 `NOEMS` on MS-DOS 6.22 and JEMM386 `NOEMS` on FreeDOS 1.4, as `tests/dos-host/hostrun.py --mem vcpi` writes them; the loader's V86 readings are `tests/boot/bootrun.py --v86`: EMM386 `RAM` on MS-DOS 6.22, JEMMEX on FreeDOS 1.4.

Every load ran the image's self-test, which writes and reads back the whole pool through the core window (at 3,840 KB the pool ends at `804BA000h`, so its last 186 pages are reached through the second table) and compares the pool's first and last pages through a second mapping in the register window: a page fault or a page of the wrong physical address there fails the load.

## The driver

`tests/dos-host/hostrun.py`, on `usb-ehci` and `qemu-xhci`:

| System | Mode | Controller | `--part 5 --scenario main` (sticks, copies compared, `CHKDSK`, warm restart) | `--part 6` (the USB keyboard) |
|---|---|---|---|---|
| MS-DOS 6.22 | real | EHCI | 52 of 52 | 36 of 36 |
| MS-DOS 6.22 | real | xHCI | 52 of 52 | 36 of 36 |
| MS-DOS 6.22 | VCPI | EHCI | 52 of 52 | 36 of 36 |
| MS-DOS 6.22 | VCPI | xHCI | 52 of 52 | 36 of 36 |
| FreeDOS 1.4 | real | EHCI | 52 of 52 | 36 of 36 |
| FreeDOS 1.4 | real | xHCI | 52 of 52 | 36 of 36 |
| FreeDOS 1.4 | VCPI | EHCI | 52 of 52 | 36 of 36 |
| FreeDOS 1.4 | VCPI | xHCI | 52 of 52 | 36 of 36 |

The first part 6 readings failed one check each, "the device gone in the log", on a rig that looked for the earlier cores' removal line (`: gone, from`): rdc-usb-core at `d3d0edf6` logs `usbnt: device N: removed` on EHCI and no removal line on xHCI, where the HID figures show the keyboard count fall to 0. `hostrun.py` takes either since `ac85389b`; the readings in the table are of that rig. The keyboard was removed in every reading.

## Two xHCIs, and the pool past `80400000h`

`tests/dos-host/poolrun.py --layout "xhci:kbd,stick,stick;xhci:mouse,stick,stick" --copies --slots 4`: two `qemu-xhci`, a keyboard and a mouse, four sticks plugged in after the prompt, each copied to and from `C:` and compared on the host:

| System | Mode | Pool | Checks | Heap peak | DMA pages in use |
|---|---|---|---|---|---|
| MS-DOS 6.22 | real | default, 3,840 KB | 22 of 22 | 1,097,136 bytes of 1,572,864 | 148 of 576 |
| FreeDOS 1.4 | VCPI | default, 3,840 KB | 22 of 22 | 1,097,136 of 1,572,864 | 148 of 576 |
| MS-DOS 6.22 | VCPI | `/POOL:7168` | 22 of 22 | 1,097,136 of 2,932,736 | 148 of 1,076 |
| FreeDOS 1.4 | real | `/POOL:7168` | 22 of 22 | 1,097,136 of 2,932,736 | 148 of 1,076 |

At `/POOL:7168` the DMA pages begin at `803C6000h` (the image with its tables 1,000 KB, the heap 2,864 KB), so the 59th page is the first past `80400000h`; the DMA allocator takes the lowest free pages first (`rdcuos.c`, `rdcu_dma_take`), so 148 pages in use put every page past the 58th, and both xHCIs' blocks, behind the second table: the controllers' rings, contexts and the sticks' transfers were in those pages, and every copy was equal. At the default the DMA pages in use end below `80400000h`; there the heap and the pool's last pages are what the second table maps. The first run of these four, with no `/R:4`, gave the second xHCI's two sticks no letter (DOS's default letters), every other check passed.

## The loader

`tests/boot/bootrun.py --case handover --make1440 --hc xhci`: the start floppy, the USB stick an overlay of the DOS's disk on `qemu-xhci`, one IDE disk, `RDCUDOS.SYS` loaded from the stick's `CONFIG.SYS`, Ctrl+Alt+Del and the whole again. A second computer gave these single emulator readings:

| System | Mode | Checks passed | Not passed |
|---|---|---|---|
| MS-DOS 6.22 | real | 16 of 17 | the host's `fsck.fat` |
| MS-DOS 6.22 | EMM386 (VCPI) | 18 of 19 | the host's `fsck.fat` |
| FreeDOS 1.4 | real | 15 of 16 | the host's `fsck.fat` |
| FreeDOS 1.4 | JEMMEX (VCPI) | 17 of 18 | the host's `fsck.fat` |

Passed in each: two starts, the loader's banner and its drive `80h` in each, DOS at the end of `AUTOEXEC.BAT` twice, the 64 KB copy on the USB disk equal, the IDE disk read and written as `81h`, the driver installed and taking drive `80h` over in each start, no refusal of the stop; under a memory manager the driver loaded in V86 mode by VCPI and no line of the raw switch; on MS-DOS `CHKDSK C:` whole with nothing found in each start. Only the host check failed. The test computer had no `fsck.fat` under WSL, so `bootrun.py` recorded the USB disk check as "not run", which the rig counts as failed. The rig's first runs failed before QEMU started: `--make720` made a floppy whose boot sector the FAT library refused, and `RDCUCORE.BIN` no longer fits a 720 KB floppy; `41e996ab` gives the rig `--make1440` and a boot sector with a jump and the signature.

The four reruns on the first computer used QEMU 11.1.0 (`ge470268ff4`) and the same xHCI hand-over case. Each was a single emulator reading and passed every check. The host ran `wsl -e /usr/sbin/fsck.fat -n` on the USB partition after each run and the rig recorded exit 0 in all four.

| Queue ID | System and mode | Checks passed | Host check exit | Final partition line |
|---|---|---|---|---|
| `q1081-boot-622-xhci-real-L2` | MS-DOS 6.22, real | 17/17 | 0 | `part.img: 146 files, 1808/65318 clusters` |
| `q1081-boot-622-xhci-emm386-L1` | MS-DOS 6.22, EMM386 (VCPI) | 19/19 | 0 | `part.img: 146 files, 1808/65318 clusters` |
| `q1081-boot-fd14-xhci-real-L1` | FreeDOS 1.4, real | 16/16 | 0 | `part.img: 1464 files, 3930/261557 clusters` |
| `q1081-boot-fd14-xhci-jemm-L1` | FreeDOS 1.4, JEMMEX (VCPI) | 18/18 | 0 | `part.img: 1464 files, 3930/261557 clusters` |

On both FreeDOS runs, `fsck.fat` 4.2 also printed `Free cluster summary wrong (257873 vs. really 257627)` and `Leaving filesystem unchanged.` The rig accepts this FAT32 FSInfo free-cluster summary discrepancy and records exit 0.

The four files were rebuilt from dev commit `91d08b23`. Their SHA-256 values matched the staged files.

| File | SHA-256 |
|---|---|
| `RDCUCORE.BIN` | `f01c2af3dac9913169d2ee80e9f1ea3089fe99e34b9ef52e4c34e7589f1217e7` |
| `RDCUDOS.SYS` | `b79647b3dc3ada0a3e1aefdcfba8a9c761eca319b8fb8cfbfe76f6040418cd8c` |
| `RDCUBS.BIN` | `57cb123c0bbd1f110c98fa379284d9bd53c34a06c0fb1a106bec3d965ad522dd` |
| `RDCUBOOT.BIN` | `ed2ba4a12aa4e45dd629a4d5052fba331eb08686366fc0bf3cb7f31575720487` |

## Not read

A machine; QEMU's `-m` of 7, 10, 11 and 14 MB for the start memory of `docs/using/dos-boot.md` (arithmetic only); the loader over EHCI, UHCI or OHCI with this build; Windows 3.x in 386 enhanced mode and Windows 95 started from DOS with the two-table window.
