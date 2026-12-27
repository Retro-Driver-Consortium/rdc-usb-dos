# The controller's interrupt, stage 4: the image's half

Design record 0004, section 14 (roadmap task 1.4; questions 553 to 560, decided under the maintainers' standing instruction). **Emulator readings, each run single; no machine was read.** What stage 4 builds now is the image's half: the plan, the interrupt call, the poll path, the unmask after a hold, the switch on and the moves to polling, rdc-usb-core's watchdog, the stop and the start. The shell's stubs (`src/dos/rdcuirqs.inc`) are written and assembled alone and are not part of `RDCUDOS.SYS`, which waits for the switch `/IRQ` (record 0004, section 14.9). So no reading here is of a stub, of an interrupt delivered through the PIC, or of a key's latency with `/IRQ`.

## The build

The images were built from this branch's tree as `scripts\build.ps1 -Target src` builds them (the same units and options, Open Watcom 2 and NASM), without the rest of that build, with rdc-usb-core at `7b54ca02d135c7948bfaebc1867ae0c9457986a1` and rdc-usb-class-drivers at `a049a7f3b3d92fc0c969ee62ad112ef460218515`, each a checkout at that commit. Every unit compiled with `-wx -we`.

| Image | Built with | Bytes | SHA-256 |
|---|---|---|---|
| `RDCUCORE.BIN`, the release image | | 223,312 | `ff580fa51381321c4f1b5388419756db91b12c0eb2904551b0bdff3e18e2fe5d` |
| the test build's | `RDCU_TEST_BUILD` | 223,840 | `ea3f1b764ff2def3b64386bceee00fe8c116cf4dd1a2efef48ad536b92139ad9` |
| the reading's own build | `RDCU_TEST_IRQ` | 224,032 | `4f499408328f2bb5ec30ddaeb33e96569bf88dd79d671ecd42642ee41560ae62` |
| the same, for OHCI | `RDCU_TEST_IRQ`, `RDCU_TEST_BUILD` | 224,544 | `b358125442d31af067b32b7d109033aee07132a453b6f9171978a71ac7e241a8` |
| `RDCUDOS.SYS` | | 31,248 | `48aeda6e41d78d427023dac120af76503b1fb2812e1149b7ecb0f729e9eb328a` |

`RDCUDOS.SYS` has the bytes `docs/testing/dos-host-pins-7b54ca0.md` gives for `dev`'s: this branch changes no file it is assembled from. The release image was 218,992 bytes there. `RDCUINFO.EXE` and `TOOLTEST.EXE` were taken from an earlier whole build of this repository at the same pins, at `2ef4d01`; `src/dostools`, `tests/dostool`, `src/common` and `src/include` are the same at this branch's base (`git diff --stat`): `f2939ed9a41c48dce97e367e3fd1367f2be0024a2f7937e697a2e74504ab7fe5` and `61ac53a7895ba33666ecad4c555898f521be32b34a082d1fe0363ca5ab45c26f`.

## On the build host

| Test | Result |
|---|---|
| `tests/dos-host/irqmodel.c` with `rdcuirq.c`, Open Watcom 2 (`wcl386 -bt=nt -wx -we`, as the build runs it) | 315 checks, 0 failures (252 before stage 4) |
| The same, GCC 15.2.0 `-m32 -Wall -Wextra` under WSL | 315 checks, 0 failures |
| `tests/dos-host/irqalter.py`, GCC under WSL | 21 altered copies, each failing `irqmodel.c` (the first failing check of each in the run's output) |
| `tests/dos-host/poolmodel.c` with `rdcuos.c` and `rdcuirq.c`, Open Watcom 2 | 514 sizes, 1,415,194 checks, 0 failures |
| `scripts/check-settings.py` | "19 switches and 6 settings read, each documented and written or listed (145 self-test cases)" |
| `scripts/check-text.py`; `scripts/check-lists.py --check` and `--lint` | OK; 25 ticked tasks; 0 findings |
| `src/dos/rdcuirqs.inc` assembled alone by NASM (`-f bin`), with a few lines standing for what the resident part gives it | No error |

## In QEMU

QEMU 11.1.0 (commit `e470268ff4`) with its SeaBIOS, TCG, `toolrun.py`'s machine (`-machine pc,usb=off -cpu pentium -m 32`), the XMS driver alone, the base images of `docs/testing/winusb-1.2-baseline.md` only read, each run on a qcow2 overlay. On `pci-ohci` the test build (`RdcUsbOhciOutPackets` 32), as the earlier readings. Started only below 75 per cent of the host's processor time.

### The release image, `/IRQ` not given

`toolrun.py --mode main` (the DOS tool's views, a second stick plugged in, copied to, stopped by `/E` and taken out, its file compared on the host): **0 failures** on each of the eight, MS-DOS 6.22 and FreeDOS 1.4 over `piix3-usb-uhci`, `pci-ohci`, `usb-ehci` and `qemu-xhci`. In each log the table of stage 1 read as before (the controller at 00:03.0 on line 10, UHCI and EHCI, or 11, OHCI and xHCI; level, masked as found, vector `f000:d44e`, INTx disable kept; the edge/level registers `0c00`, the PIC masks `8eb8`), and then "dos: irq: /IRQ not given: no line is hooked, every controller is polled"; no line was wanted and no controller switched on.

### The reading's own build, `RDCU_TEST_IRQ`

Record 0004, section 14.8: the controller switched on behind its line, which stays masked, and the line's request bit read before and after each call of the poll path's interrupt entry for 20 s; then the controller moved to polling, and the bit read for the rest of the run. The same `toolrun.py --mode main`, so that the controller served the keyboard, the mouse, both sticks and the tool's calls while it was switched on.

| System | Controller, line | `toolrun.py` | Switched on | Reads before the switch off | Bit set before | Of them clear after | Still set after | Reads after the switch off | Bit set |
|---|---|---|---|---|---|---|---|---|---|
| MS-DOS 6.22 | UHCI, 10 | 0 failures | `USB_OK` | 20,639 | 379 | 379 | 0 | 1,005 | 0 |
| MS-DOS 6.22 | OHCI, 11 | 0 failures | `USB_OK` | 19,550 | 384 | 384 | 0 | 1,126 | 0 |
| MS-DOS 6.22 | EHCI, 10 | 0 failures | `USB_OK` | 18,800 | 278 | 278 | 0 | 697 | 0 |
| MS-DOS 6.22 | xHCI, 11 | 0 failures | `USB_OK` | 17,414 | 360 | 360 | 0 | 689 | 0 |
| FreeDOS 1.4 | UHCI, 10 | 0 failures | `USB_OK` | 15,463 | 285 | 285 | 0 | 4,193 | 0 |
| FreeDOS 1.4 | OHCI, 11 | 0 failures | `USB_OK` | 14,829 | 283 | 283 | 0 | 3,658 | 0 |
| FreeDOS 1.4 | EHCI, 10 | 0 failures | `USB_OK` | 14,394 | 200 | 200 | 0 | 3,006 | 0 |
| FreeDOS 1.4 | xHCI, 11 | 0 failures | `USB_OK` | 13,068 | 278 | 278 | 0 | 12,936 | 0 |

The figures are the log's last "dos: irq test" line of each run. The poll path's interrupt entries claimed as many times as the bit was read set or a few more (for UHCI on MS-DOS 6.22, 380 claims in its 20,639 calls), a cause raised between the read and the call being claimed with the bit not yet seen. `UsbControllerPolled` answered `USB_OK` in each. No run logged rdc-usb-core's "interrupts do not arrive" or a move by its watchdog, although no claim of an interrupt call was ever counted for it; that the poll path had acknowledged every cause before the watchdog's looks is inferred from the order of the calls (the deferred run before the worker's pass in the same timer call), not read.

So, on each of the four emulated controllers and on both systems: switched on by rdc-usb-core's switch, the controller asserted its line (the request bit set behind the mask), the poll path's interrupt entry quieted it each time (the bit clear after), and after the switch off it did not assert it again, while every check of the DOS tool's reading passed. The test build's own switch on and off are logged by their lines and are not in the figures' counts of switched on and moved (both 0 there).

## Not read

The stubs and anything they do (hooking, delivery, the hold, the ends of interrupt, the allowance, the restart's letting go), which need the switch `/IRQ`; a key's latency with `/IRQ`; `info irq` and `info pic`; a line given up by any rule; a stop and start with a line switched on (an APM suspend, Windows' start in 386 enhanced mode); two controllers on one line, or one admitted beside one not; a real BIOS; a machine.
