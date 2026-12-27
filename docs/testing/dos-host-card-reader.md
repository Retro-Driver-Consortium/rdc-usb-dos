# A card reader's medium taken out, put in and changed, read in QEMU

Readings for design record 0002, section 4.29 (roadmap questions 260 and 261, decided under the maintainers' standing instruction, an independent review agreeing; question 262, the removal, answered by the maintainers and read in `dos-host-storage-blocks-removal.md`): rdc-usb-class-drivers pinned at `74358da`, its storage core polling every removable unit every 1,500 ms (`UsbScsiPollMs`), and the host side's handling of a disk whose medium changed; for roadmap tasks 3.2 and 3.4. **Every reading here is an emulator reading, in QEMU, each configuration read once (single);** none was taken on a machine, and no card reader of a maker was read. No roadmap task is ticked by it.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-mediapoll` at `50e1ea0` (section 4.29's code), by `scripts\build.ps1 -Target all`, no compiler warning: `RDCUDOS.SYS` 30,512 bytes, SHA-256 `a3688b702087a15337702df28df0c04e7f3c6fc05e090e0c051c5c57cf0db5a9` (the same bytes as `dev` at `31ae6cd`: the shell is not changed); `RDCUCORE.BIN` 176,108 bytes, `6fc10a1695b9e240d9efbdcf324cd7649388b9c51e4f8a624f1ca583cdadf14e`; the test build's `RDCUCORE.BIN` (`out\dos\test`) 176,208 bytes, `d15c2aef888929e7e4e02a3f94b0fdf235790eb742b509d7744a21d0632cc5ba` |
| The build before, the measure | `dev` at `31ae6cd` with rdc-usb-class-drivers at `a5592e7`, by `scripts\build.ps1 -Target src`: `RDCUCORE.BIN` 170,052 bytes, `df4ef2ffedeedd36bef7d45ca6e28f8c83ca4973d563d38c56062280a0636b84` |
| rdc-usb-core, rdc-usb-class-drivers | Commits `1fbca9085b74d03bff78d8cff3590734262b19fe` and `74358da0778dcae5aa3ddf4a4a07e0c441f3f0a3` (the pins of `src/dos/core.commit` and `class.commit` on this branch), clones at those commits, compiled unmodified |
| The checks | The build's: `pitmodel` 900,819 checks, `rtcmodel` 1,480,645, `irqmodel` 167, `keymodel` 146, `poolmodel` 1,415,194, `apimodel` 74, `blkmodel` 52, `ejmodel` 15, the arithmetic helpers' 102,236 and 9,136, the installer's 212, each 0 failures; the import check, 2 and 5 binaries, 0 failures, its self-tests 0 cases not as expected; no C runtime library module in any map. `scripts/arrival/dosranges.py check` 0 failures; `scripts/arrival/arrival.py check` 73 files, 0 differences |
| The test scripts | `tests/dos-host/readrun.py --scenario media` (new), with `--expect-before` for the measure; `tests/dos-host/hostrun.py --part 4 --bios-disk` and `--part 7`, as `docs/testing/dos-host-hid-parity.md` runs them; each run on a qcow2 overlay over its base image, deleted with its cards when the reading was written down |

QEMU 11.1.0 (https://gitlab.com/qemu-project/qemu, commit e470268ff4), its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium -m 32`, five runs at a time. The base images: MS-DOS 6.22 and FreeDOS 1.4 as in `docs/testing/dos-host-storage-leftovers.md`. The XMS driver alone. `RDCUDOS.SYS /R:2`.

## The scenario

Each card is a 32 MB image with one FAT16 partition from sector 63 holding a file named after it (`CARDA.TXT`, `CARDB.TXT`, `CARDC.TXT`). The card reader is QEMU's `usb-storage` with `removable=on`, which reports a removable medium (RMB) and lets QEMU's monitor take its medium out (`eject -f`) and put another in (`change`); it is plugged in at the prompt with card A. Every command is typed on the PS/2 keyboard; nothing is typed between a change of card and the driver's line for it.

1. Card A: its letter, `DIR`.
2. Card A taken out: the driver's line (`the disk is gone`), then `DIR` of the letter.
3. Card B put into the empty reader: the driver's line (`a disk`), `DIR`, 1 KB written.
4. Card B changed for card A with no empty reader between (`change` with a medium present): the driver's line, `DIR` (card A's file, neither card B's nor the file written to it), 64 KB written and compared by `FC /B`.
5. A second reader plugged in empty, its drive read-only (QEMU opens a medium read-only only where the drive was read-only from the start), then card C put into it: the driver's line, a letter, `DIR`, 1 KB written.
6. On the host after the run: card B holds the 1 KB file and not the 64 KB one, card A the 64 KB one and not the 1 KB one, card C neither.

## Readings

| DOS | Controller | Build | Checks | Out (s) | In (s) | Changed (s) | Card C (s) | Notes |
|---|---|---|---|---|---|---|---|---|
| MS-DOS 6.22 | `piix3-usb-uhci` | release | 33 of 33 | 2.2 | 2.0 | 2.0 | 1.6 | |
| MS-DOS 6.22 | `usb-ehci` | release | 33 of 33 | 2.4 | 2.0 | 2.0 | 1.8 | |
| FreeDOS 1.4 | `qemu-xhci` | release | 33 of 33 | 1.8 | 1.8 | 3.0 | 2.8 | |
| FreeDOS 1.4 | `pci-ohci` | test | 33 of 33 | 1.8 | 1.8 | 1.8 | 3.0 | the test build, for QEMU's OHCI's large writes |
| FreeDOS 1.4 | `pci-ohci` | release | 22 of 29 | 3.0 | 1.8 | 2.0 | not seen | the 64 KB write stopped the controller (`ohci: unrecoverable error; controller failed`), as QEMU's OHCI does with large writes without the test build's `RdcUsbOhciOutPackets` (rdc-usb-core record 0009); nothing after it read |
| MS-DOS 6.22 | `piix3-usb-uhci` | the build before | 10 of 10 | not seen | not seen | | | the measure, below |

The seconds are from the monitor's command to the driver's line in the port `E9h` log, read every 0.2 s; the poll's interval is 1.5 s and a worker pass 100 ms.

- **A card taken out is seen with nothing sent by DOS,** its disk given up (`usbnt: slot 0: medium out`, `dos: blk: slot 0: the disk is gone`, `dos: blk: D: removed`), and its letter is then an invalid drive (MS-DOS 6.22: `Invalid drive specification`; FreeDOS 1.4: `File not found. - 'd:'`), as section 4.9 hides an empty letter.
- **A card put into the empty reader is seen and gets the letter again** (`usbnt: slot 0: medium in`, `a disk`, `disk0 part 0 -> D:`); its first command, the partition table's read, met the unit attention the core kept from its poll, and was sent once more (`a medium change answered the disk's first command: sent once more`).
- **A card changed with no empty reader between** is a new disk: the old one given up and the new one registered in the same pass, `DIR` showing the new card's files only, the 64 KB written there compared equal in the guest, and on the host each file on its own card only. No command met a change the core had not read (`the medium changed under the disk` never logged); the figures' unit attentions were 3 in each full run, one for each card put in, each sent once more.
- **A card in a reader plugged in empty is seen** (the reader's attach with no medium logged, then `slot 1: a disk ... write protected`), and gets the second letter, `E:`. **Its write protection is read for the medium** (rdc-usb-class-drivers' change S3): DOS's `Write protect error writing drive E`, answered Fail, once, and nothing written on the host.

**The measure, the build before.** The same steps on MS-DOS 6.22 with UHCI: card A read; taken out, no line in 20 s, and `DIR D:` then gave `Read fault error reading drive D` (answered Fail) and `Not ready reading drive D`, the disk given up only by that command; card B put into the empty reader, no line in 15 s, and `D:` an invalid drive. So the card put into an empty reader is what section 4.29 adds.

## Regressions after the pin's move

The keyboard, mouse, tablet and stick readings of `docs/testing/dos-host-hid-parity.md`, with this build, each once:

| Reading | DOS | Controller | Checks |
|---|---|---|---|
| `hostrun.py --part 4 --bios-disk`: a keyboard, a hub with a mouse and a stick SeaBIOS numbered at boot | MS-DOS 6.22 | `piix3-usb-uhci` | 32 of 32 |
| the same | FreeDOS 1.4 | `usb-ehci` | 29 of 29 |
| `hostrun.py --part 7 --usb mouse`: the driver's INT 33h provider | FreeDOS 1.4 | `qemu-xhci` | 42 of 42 |
| `hostrun.py --part 7 --usb tablet`: the tablet's position through the provider (rdc-usb-class-drivers' record 0010 changed the HID core's absolute pointers) | MS-DOS 6.22 | `piix3-usb-uhci` | 62 of 62 |

QEMU's `usb-storage` without `removable=on` reports no removable medium and is not polled, so the storage readings of the earlier records are not changed by the poll; QEMU's `usb-tablet` reports no digitizer usages, so record 0010's contact and range rules do not apply to it.

## Read again after the merge of dev and the fix round

Branch `wt/dos-mediapoll` at `17c6cfd`: `dev` merged in (the flush before the controllers stop, the CD device, the controller-type switches), this section renumbered 4.29, a disk's first command taken as the first sent rather than the first that succeeded, and the eject's second pass by `UsbScsiRemove`. Built by `scripts\build.ps1 -Target all` with rdc-usb-core at `1fbca90` and rdc-usb-class-drivers at `74358da`, detached checkouts, compiled unmodified, no compiler warning: `RDCUDOS.SYS` 30,560 bytes, SHA-256 `3baf20ff68ed13840e31ec0a5ab3228a9cbb0c088ea28e803de964f7179d4f63`; `RDCUCORE.BIN` 188,256 bytes, `acab9d233aeca74984d8d8a7139c127e7a4baa506e8584a33254b4443a720a62`; the test build's 188,356 bytes, `eb1e92cd4985b8e7c7d9eaae6890f1333c0fc203ba21664669666f638e40e34e`. `ejmodel` 31 checks, `blkmodel` 56, `apimodel` 202, `cdmodel` 124, `irqmodel` 252, `keymodel` 146, `poolmodel` 1,415,194, `pitmodel` 900,819, `rtcmodel` 1,480,645, the arithmetic helpers' 102,236 and 9,136, the installer's 212, each 0 failures; the import check 0 failures; `dosranges.py check` and `arrival.py check` 0 failures; the text check passed. QEMU and the base images as above; four or six runs at a time. `readrun.py --scenario media`, the release build, `/R:2`:

| DOS | Controller | Checks | Out (s) | In (s) | Changed (s) | Card C (s) | Sent once more | Changed under the disk |
|---|---|---|---|---|---|---|---|---|
| MS-DOS 6.22 | `piix3-usb-uhci` | 33 of 33 | 2.2 | 1.8 | 2.2 | 3.0 | 3 | 0 |
| FreeDOS 1.4 | `qemu-xhci` | 33 of 33 | 1.8 | 1.8 | 1.6 | 2.8 | 3 | 0 |

Each card put in met the core's kept attention at its first command and had it sent once more, as before; the figures' unit attentions 3 in each run. Emulator readings, single.

## What was not read

A card reader of a maker, a reader with more than one slot (several logical units), a card taken out while DOS writes it, a stick that reports a removable medium (polled, its medium never going), a removal by the test build's eject call of a polled reader, MS-DOS 7.1 and 8.0, a machine. The class core's own checks of the poll are that repository's (its record 0009, section 5.4).

Each run's screens, port `E9h` log, QEMU command line, SeaBIOS log and `result.json` were kept outside the repository with the guests while the reading was written down; the scripts that made them are `tests/dos-host/readrun.py` and `tests/dos-host/hostrun.py`.
