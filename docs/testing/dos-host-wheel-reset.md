# A reset of INT 33h gives the wheel back to the cursor keys, read in QEMU

Design record 0003, section 6.5 (issue 0001; the roadmap's question 72, its option (b), adopted for the work): function `00h` of the driver's INT 33h provider clears the wheel mode a program set with function `11h`, so that the next program gets cursor keys from the wheel again. **Every reading here is an emulator reading, in QEMU, each configuration read once.** No roadmap task is ticked by it.

## What was built

| Item | As read |
|---|---|
| This repository | The commit that brings the change, on `dev`: `RDCUDOS.SYS` 22,160 bytes, SHA-256 `42c1d7476334abbd0b8a62e32a20e18d88624d7579abb308b09d4ac13caa242b` (22,160 before: the file ends on a boundary), its resident part 9,303 bytes (9,295 before, 8 more); `RDCUCORE.BIN` unchanged by it, read as the commit before left it, 120,520 bytes, `a49628722325e0d7ff3f34eb59b8ee37f839120aa9866d59405b2adedc5a29f1`; by `scripts\build.ps1 -Target src`, no warning. The ranges check 0 failures (286 ranges, 125 edits), the arrival check 0 differences, the self-tests 0 failures |
| rdc-usb-core, rdc-usb-class-drivers | Commits `fdc97bdcba3fe4500d354361dd5d56aad4db9045` and `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`, compiled unmodified from the sibling checkouts |
| The test script | `tests/dos-host/readrun.py --scenario wheel`, with the steps this reading added after the reset, and `tests/dos-host/m33read.asm` (`MREAD.COM`) |

QEMU 11.1.0, its SeaBIOS, on a Windows build host, TCG, `-machine pc,usb=off -cpu pentium -m 32`; a `usb-kbd` and a `usb-mouse` present at boot; every command typed on the USB keyboard. The key strokes are counted in QEMU's trace of the keyboard controller (bytes written with `D2h`).

## What was read

| Step | MS-DOS 6.22, `piix3-usb-uhci` | FreeDOS 1.4, `qemu-xhci` | Issue 0001, before |
|---|---|---|---|
| `MREAD R` (function `00h`), a notch up | three Up strokes; BH 0 | the same | the same |
| `MREAD W` (function `11h`) | AX `574Dh`, CX 1 | the same | the same |
| Two notches up, `MREAD`; `MREAD` again; a notch down, `MREAD` | BH 2; 0; -1; no key stroke | the same | the same |
| `MREAD R` again, a notch up | **three Up strokes** | **three Up strokes** | no key stroke |
| `MREAD W` again; `MREAD`; a notch up, `MREAD` | AX `574Dh`; the notch counted, BH 1; no key stroke | the same | - |
| The middle button held | bit 2 | bit 2 | the same |
| Checks | 39 of 39 | 39 of 39 | |

With CuteMouse loaded (MS-DOS 6.22, `piix3-usb-uhci`, the mouse plugged in at the prompt) the scenario is as it was, 17 of 17: that driver answers function `11h` with no wheel and a notch stays three Up strokes; its INT 33h is ahead of the provider's, whose reset it does not reach.

## What the readings show

- **Each program starts with the wheel as cursor keys:** after a program's wheel call, a reset brings the cursor keys back, and a program takes the wheel again by its own call.
- **Kept as WINUSB has it:** the wheel's count is not cleared by the reset or by function `11h`. After the second wheel call the script reads function `03h` once and throws the answer away before it counts a notch, because that first reading holds the notch made while the wheel was the cursor keys'.

## What was not read

- A machine; WINUSB 1.2 itself for the same steps; a real program that uses the wheel call.
- Windows 2.03, whose mouse driver resets INT 33h as it starts (`dos-host-win2-xhci-trace.md`), after a DOS program has taken the wheel: by this change the wheel is then cursor keys in Windows; not read as such.
