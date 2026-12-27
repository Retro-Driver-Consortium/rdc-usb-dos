# 0010 - On Windows 3.0 the fourth and fifth mouse buttons do nothing

**State:** open, kept as a limit (roadmap question 366, decided under the maintainers' standing instruction, an independent review agreeing).

## What was observed

With `RDCUMOUS.DRV` on Windows 3.0 the fourth and fifth buttons of a USB mouse make no key: a Windows program that writes down each key it gets wrote none, where on Windows 3.1 in standard mode it wrote Alt+Left and Alt+Right (`docs/testing/dos-host-win3-setup.md`).

## On what

QEMU 11.1.0, QEMU's `usb-mouse`, MS-DOS 6.22 with Windows 3.0 in real mode and, with 16 MB, in standard mode, and FreeDOS 1.4 with Windows 3.0 in real mode, each on `piix3-usb-uhci` and `qemu-xhci`, each read once; emulator readings. Not read on WINUSB 1.2 itself.

## Where it comes from

The mouse driver types the two keys through `USER`'s `keybd_event`, looked up at `Enable` by its ordinal, 289 (`rdcumous.asm`, `resolve_user` and `alt_key`; WINUSB's `winmouse.asm`, the same lines). Windows 3.1's `USER.EXE` exports it as ordinal 289, `KEYBD_EVENT`; the entry table of the Windows 3.0 `USER.EXE` read here has no entry 289, and its name tables no such name. The lookup gives 0, and `alt_key` returns at its first test.

## What could be done

The options are the roadmap's question 366. (a) is adopted for the work: a limit, said in `docs/using/win3-mouse.md`.
