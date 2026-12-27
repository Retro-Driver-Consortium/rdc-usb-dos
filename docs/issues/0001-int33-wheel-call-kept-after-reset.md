# 0001 - After a program has made the INT 33h wheel call, the wheel makes no cursor keys for later programs

**State:** changed and read (design record 0003, section 6.5, option (b) below, adopted for the work and open to the maintainers; `docs/testing/dos-host-wheel-reset.md`): a reset now gives the wheel back to the cursor keys. WINUSB's author is not told of it: the finding stays in this repository's records (the roadmap's question 86, which answers the telling part of question 72, option (c) below). The change itself stays adopted for the work, open to the maintainers.

## What was observed

With the DOS driver's own INT 33h provider (no DOS mouse driver loaded) a notch of a USB mouse's wheel is three Up or Down key strokes, for programs that do not know the wheel. A program that calls function `11h` (the wheel call of CuteMouse's interface) is answered AX `574Dh` and from then on reads the wheel's count in BH of function `03h`, and the cursor keys stop: as intended, for that program.

After that program has ended, the cursor keys did not come back. A reset (function `00h`), which every mouse program makes when it starts, did not bring them back either. From the first wheel call until the machine restarted, a notch of the wheel reached no program that does not make the wheel call itself.

Read as: `MREAD R` (reset), a notch: three Up strokes. `MREAD W` (function `11h`), two notches: BH 2, no key stroke. `MREAD R` again, a notch: no key stroke.

## On what

`RDCUDOS.SYS` and `RDCUCORE.BIN` of `dev` at `003d405`, in QEMU 11.1.0 with its SeaBIOS, QEMU's `usb-mouse`: MS-DOS 6.22 on `piix3-usb-uhci` and FreeDOS 1.4 on `qemu-xhci`, each read once, emulator readings (`docs/testing/dos-host-hid-leftovers.md`). Not read on WINUSB 1.2 itself.

## Where it comes from

The provider is WINUSB's, arrived unedited there (design record 0003, section 6). Function `11h` sets the provider's wheel mode and bit 0 of the wheel word the image reads (`rdcudos.asm`, `.wheel`; WINUSB's `winstor.asm` 1405-1413), and nothing cleared either: the reset (`.reset`; WINUSB's 1327-1341) sets the position, the limits, the buttons and the handler, not the wheel. WINUSB's own comment at the call says the cursor keys stop "for this client". In WINUSB's source at `931b07f` no line of its DOS path clears the bit.

## What was done

Option (b): the reset clears the wheel mode and bit 0 of the wheel word, two instructions in `.reset` (design record 0003, section 6.5, change W1; an edit of the range map with its reason). Read on MS-DOS 6.22 with `piix3-usb-uhci` and FreeDOS 1.4 with `qemu-xhci`, as the issue was read, each once: after `MREAD W` and its two notches counted in BH, `MREAD R` and a notch give three Up strokes again; `MREAD W` once more takes the wheel again, a notch counted in BH and no key stroke. With CuteMouse the scenario is as it was.

Kept as WINUSB has it, and seen in the reading: the wheel's count for a client that took it is not cleared by the reset or by function `11h`, so a client's first reading after taking the wheel holds the notches made since the count was last read (the reading takes it once and throws it away before it counts).

## What could be done

For the maintainers; (b) is adopted for the work.

- (a) Kept as WINUSB has it, written as a limit in the user documents.
- (b) The reset (function `00h`, and `21h` if it is added) clears the wheel mode and the wheel word, so that each program starts with the wheel as cursor keys and takes it by its own call: a departure from WINUSB after arrival, an edit of the range map with its reason, and new assembly (two instructions) by a section of design record 0003. As built.
- (c) (b), and WINUSB's author told of it, since the parent has the same lines. Recommended; the telling is the maintainers'.
