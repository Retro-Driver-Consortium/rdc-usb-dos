# The DOS host's keyboard and mouse after the merges: the readings that were owed, in QEMU

The readings the keyboard's and the mouse's test records left unmade (`docs/testing/dos-host-usb-keyboard.md` and `docs/testing/dos-host-usb-mouse.md`, "What was not read"), made on `dev` after design record 0003's work was merged, the pins moved and the host's own halt of an xHCI taken out: part 4 of the test script on the controllers other than xHCI, a keyboard behind a hub on xHCI, FreeDOS 1.4 with JEMM386 for the keyboard, QEMU's `usb-tablet`, and a USB mouse present at boot with CuteMouse (record 0003, question K9, the roadmap's question 70). **Every reading here is an emulator reading, in QEMU, each configuration read once** unless a count says otherwise; none was taken on a machine. No roadmap task is ticked by it.

## What was built

| Item | As read |
|---|---|
| This repository | `dev` at `c5e85ce`: `RDCUDOS.SYS` 21,776 bytes, SHA-256 `7186c810f8ea85519f3a087ac6072bdcc84146c427d1ec4f05ffaae0a2dbb8a5`; `RDCUCORE.BIN` 119,344 bytes, `f7deabb4f8497bb719299b6d9df9269c15bc56edb349c3a7e59c774972838c4b`; the test build's image, used on OHCI, 119,396 bytes, `42b07e4e41919b7015f873952d520949a013c616020c4f4949d0caf77af30c5c` |
| rdc-usb-core, rdc-usb-class-drivers | Commits `fdc97bdcba3fe4500d354361dd5d56aad4db9045` and `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`, compiled unmodified from the sibling checkouts, the HID core's files without `-j` |
| The test script | `tests/dos-host/hostrun.py` at `c5e85ce`; the three later tablet readings with the change of the commit that brings this record (below) |

QEMU 11.1.0 (https://gitlab.com/qemu-project/qemu, commit e470268ff4), its SeaBIOS, on a Windows build host, TCG, `-machine pc,usb=off -cpu pentium -m 32`, three runs at a time beside other QEMUs on a loaded host; the baseline's installed disks of MS-DOS 6.22 and FreeDOS 1.4, each copied before use. CuteMouse is 2.1 beta 4 (`CTMOUSE.EXE`, SHA-256 `822cf550c9e19a22785722d2306aa08ede10ff20bfe931d5a81a15f77c5f363e`, a third-party program, copied into the run's guest and not kept here).

## Part 4 after its banner's change

`hostrun.py --part 4` (the third milestone's reading: a keyboard, a hub with a mouse behind it and a stick, enumeration, unplug and plug, a warm restart) looked for the third milestone's banner until `574b1bd`, so its banner check and the checks of its second boot failed on every later build. Read again:

| System | Start files | Controllers | Image | Checks passed |
|---|---|---|---|---|
| MS-DOS 6.22 | VCPI | `piix3-usb-uhci` | release | 31 of 31 |
| MS-DOS 6.22 | raw | `pci-ohci` | test build | 31 of 31 |
| FreeDOS 1.4 | raw | `usb-ehci` | release | 28 of 28 |
| MS-DOS 6.22 | raw | ICH9's EHCI and three UHCI | release | 35 of 35 |
| FreeDOS 1.4 | raw | `piix3-usb-uhci` and `pci-ohci` | test build | 34 of 34 |

On `qemu-xhci` and `nec-usb-xhci` part 4 was read 26 times on the same image, every check passing (`docs/testing/dos-host-xhci-core-halt.md`).

## The keyboard (part 6)

| System | Start files | Controller | The keyboard, as the image found it | Checks passed | R held 2 s: on the screen, presses logged | Output reports in the capture |
|---|---|---|---|---|---|---|
| MS-DOS 6.22 | raw | `qemu-xhci`, behind a `usb-hub` | xHCI port 6.1, full speed | 36 of 36 | 47, 47 | 0 2 3 7 5 4 0 |
| FreeDOS 1.4 | raw | `nec-usb-xhci`, behind a `usb-hub` | xHCI port 6.1, full speed | 36 of 36 | 47, 47 | 0 2 3 7 5 4 0 |
| FreeDOS 1.4 | VCPI (JEMM386) | `piix3-usb-uhci` | UHCI port 1, full speed | 36 of 36 | 47, 47 | 0 2 3 7 5 4 0 |
| FreeDOS 1.4 | high (JEMM386, `DEVICEHIGH=`) | `piix3-usb-uhci` | UHCI port 1, full speed | 36 of 36 | 47, 47 | 0 2 3 7 5 4 0 |
| FreeDOS 1.4 | VCPI (JEMM386) | `qemu-xhci` | xHCI port 6, high speed | 36 of 36 | 47, 47 | 0 2 3 7 5 4 0 |

Each as the keyboard's record describes its runs: every command typed on the USB keyboard, the key events logged equal to those sent, EDIT, the lock keys' lights, Ctrl+Pause, unplug and plug, Ctrl+Alt+Del from the USB keyboard. Loaded high under JEMM386 the driver's 9,216 bytes were in upper memory. The keyboard alone on a root port of each xHCI, raw, on both systems, was read on the same image as well, 36 of 36 in each of four runs (`docs/testing/dos-host-xhci-core-halt.md`).

## QEMU's tablet (part 7 with `--usb tablet`)

`usb-tablet` on the port beside the keyboard; the HID core attached it ("absolute pointer, 5 buttons, wheel") and gave its positions as absolute events (10 pointer events, 10 of them absolute, in each run). The script moves it by 200 and 120 of QEMU's 32,768 steps, right and down, then back.

| System | Controller | Who answers INT 33h | Checks passed | What was read |
|---|---|---|---|---|
| FreeDOS 1.4 | `piix3-usb-uhci` | the driver's provider | 29 of 37; 31 of 37 read again with the script's change | The position stayed 320,100 and the counters 0 through both motions and after the plug; the buttons 1, 2, 0; no Up stroke for a wheel notch; flags 1000 |
| MS-DOS 6.22 | `qemu-xhci` | the driver's provider | 29 of 37 | The same |
| FreeDOS 1.4 | `piix3-usb-uhci` | CuteMouse, the tablet plugged in after the prompt | 35 of 40 | Position 320,96 to 328,96 and back; counters 9,-3 and then -9,3; buttons 1, 2, 0; three Up strokes for a wheel notch; 24 bytes to the auxiliary port; flags 0800 |
| MS-DOS 6.22 | `qemu-xhci` | CuteMouse, the tablet plugged in after the prompt | 35 of 40 | The same |

What the failed checks show:

- **With the driver's INT 33h provider a tablet moves nothing.** Once a client has reset the provider, the position goes into the mailbox's `mb_absx` and `mb_absy`, which the provider does not read (in WINUSB they are for its Windows mouse driver), and in that branch a wheel notch is not turned into cursor keys either; the buttons arrive. This is WINUSB's code as it arrived, and record 0003, section 6, says so of the position; it is now read. The six failed checks of the second reading are the four of motion, the wheel's, and motion after the plug.
- **On the packets' path the vertical direction is reversed.** With CuteMouse the motion to the right arrived as motion to the right (9 counts for about 6 of its 1,024 steps); the motion down arrived as 3 counts up, too few to move CuteMouse's position, and the motion back up as 3 counts down. `plat_mouse_abs` makes the relative motion as `abs_y - y` and hands it to `plat_mouse`, which takes motion down as positive: WINUSB's line, kept as it arrived and named in record 0003, section 6, as to be read. The five failed checks are the motion's (the script asks for both axes to follow). WINUSB itself was not read with a tablet.
- **The script's own fault in the first two readings:** its pattern for the HID core's attach line did not match "absolute pointer", so "the HID core attached the pointer" and "plugged again: attached by the HID core" failed with the tablet attached (the log has the lines). The pattern is changed in the commit that brings this record, and the three later readings (the second of the first row, and the two with CuteMouse) are of the changed script.

Whether these two stay as WINUSB has them is the roadmap's question 71. Read since: WINUSB 1.2 itself with the same tablet, which does both, and this driver after record 0003's section 6.1 changed both (`dos-host-tablet.md`).

## A USB mouse present at boot, with CuteMouse (question K9)

Read again on this build, the mouse on the controller at boot, so that SeaBIOS finds it ("USB mouse initialized" in its log), CuteMouse loaded ("Installed at PS/2 port"), `hostrun.py --part 7 --ctmouse`:

| System | Controller | The mouse | Checks passed | What was read |
|---|---|---|---|---|
| FreeDOS 1.4 | `piix3-usb-uhci` | at boot | 33 of 40 | The position 320,96 and the counters 0 throughout, the buttons 0 while held; the image counted 29 pointer events and wrote 87 bytes with command `D3h`; flags 0800; three Up strokes for a wheel notch (the keyboard's path) |
| MS-DOS 6.22 | `piix3-usb-uhci` | at boot | 33 of 40 | The same |
| FreeDOS 1.4 | `piix3-usb-uhci` | plugged in after the prompt | 40 of 40 | Position 320,96; 368,112; 320,96; counters 50,24 and -50,-24; buttons 1, 2, 0 |

The limit of record 0003, section 6, stands on the final build, on both systems: with a USB mouse SeaBIOS found at boot, a DOS mouse driver that uses the BIOS's pointing device gets neither motion nor buttons after the take-over, though the image writes every packet; plugged in after the prompt, the same driver gets them. The seven failed checks are the four of motion, the two buttons, and motion after the plug. The driver's own provider is not affected (`docs/testing/dos-host-usb-mouse.md`).

## What was not read

- A machine; a BIOS other than SeaBIOS.
- A tablet with a DOS mouse driver when the tablet is present at boot; a tablet on OHCI or EHCI; a touch screen; larger motion of a tablet, and its edges.
- WINUSB 1.2 itself with a tablet, or with a USB mouse at boot and a DOS mouse driver.
- The keyboard behind a hub on xHCI with a memory manager; FreeDOS loaded high with the keyboard on xHCI, OHCI or EHCI; MS-DOS 6.22 with EMM386 and a USB keyboard or mouse on xHCI (left out: the stop inside SeaBIOS's SMM path, `docs/testing/dos-host-merge-reread.md`).
- Part 4 on FreeDOS with JEMM386 on the controllers other than xHCI; part 4 with `--chain` and `--bios-disk`.
- A second reading of any row.

## Where the run files are

Each run's screens, port `E9h` log, QEMU command line, keyboard controller trace or packet capture, SeaBIOS log and `result.json` were kept outside the repository with the guests; the script that made them is `tests/dos-host/hostrun.py`.
