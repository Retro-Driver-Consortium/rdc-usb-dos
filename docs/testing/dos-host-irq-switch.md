# The controller's interrupt behind the switch `/IRQ`: what was checked

Design record 0004, section 14.9 (roadmap task 1.4; question 688, decided under the maintainers' standing instruction). The shell's half of stage 4 is now in `RDCUDOS.SYS` behind the draft switch `/IRQ`: the switch read, the block's address handed to the image, the stubs kept resident only with the switch, the lines hooked at INIT's end and let go at a restart the shell sees, and the shell's two stacks' high-water marks in the image's figures. **Host-only so far: not read yet in a guest with `/IRQ`.** Nothing below is a reading of a stub, of an interrupt delivered through the PIC, or of a key's latency with the switch.

## The build

`scripts\build.ps1 -Target src` of this change, with rdc-usb-core at `7b54ca02d135c7948bfaebc1867ae0c9457986a1` and rdc-usb-class-drivers at `a049a7f3b3d92fc0c969ee62ad112ef460218515`, each a checkout at that commit, Open Watcom 2 and NASM as the build takes them: it passed (its last line `exit 0`, its log `out\dos\build.log`).

| Output | Bytes | SHA-256 |
|---|---|---|
| `RDCUDOS.SYS` | 35,216 | `1ff936576f3e0a9158bdc7f0061dc88189d67026d61d404bf039f0cdedac1fee` |
| `RDCUCORE.BIN` | 233,456 | `be8de8b083057e3da234328972f9165b2f285b5ac0508af7099c33c9fdb419fa` |
| the test build's `RDCUCORE.BIN` | 233,984 | `348578d8f6fb23f3d94885680ba20d89f6616a6bbe514d6479966adfb7b47696` |
| `RDCUINFO.EXE` | 49,574 | `f2939ed9a41c48dce97e367e3fd1367f2be0024a2f7937e697a2e74504ab7fe5` |

`RDCUDOS.SYS` was 33,456 bytes before this change. Its resident part, by NASM's listing of `rdcudos.asm` (`-l`): ends at `0x430A` before the change, at `0x431E` with the change and without `/IRQ` (20 bytes more than before: the restarts' flag, its test and its two calls, the shell block's new field; inferred from the listing, not counted item by item), at `0x4939` with `/IRQ` (`rdcuirqs.inc` kept: 1,563 bytes more).

## On the build host

| Test | Result |
|---|---|
| The build's host tests, in the build's order | `pitmodel` 900,819 checks, `rtcmodel` 1,480,645, `tscmodel` 12,110 and `tscalter.py` 14 altered copies, `irqmodel` 315, `keymodel` 146, `kqmodel` 35 and `kqalter.py` 12, `poolmodel` 514 sizes and 1,415,194 checks, `hidemodel` 526, `apimodel` 233, `cdmodel` 124, `blkmodel` 887 and `fsalter.py` 83, `ejmodel` 56, `loadmodel` 250, `bmmodel` 134 and `bmalter.py` 56, `rwmodel` 114 and `rwalter.py` 9, `holdmodel` 60, `ar32` 102,236, `ar16` 9,136, `shellvec` 19,808 and 28 altered copies refused, `insttest` 406, `tooltest` 213, `bnchtest` 68: 0 failures each, every altered copy failing as it must |
| `tests/dos-host/irqalter.py`, now run by the build after `irqmodel`, Open Watcom 2 | 21 altered copies, each failing `irqmodel.c`. Its alteration 21 put a statement before the loop body's declaration, which Open Watcom 2 refuses as C89 (the copy did not build) and GCC accepts; it is moved after the declaration. The same 21 with GCC under WSL (`-std=c89 -pedantic-errors`): each failing |
| `scripts/check-api.py` | 224 names, 0 differences |
| `scripts/check-settings.py` | 22 switches and 6 settings read, each documented and written or listed (145 self-test cases) |
| `scripts/check-text.py`; `scripts/check-lists.py --check` and `--lint` | OK, 535 files; 27 ticked tasks; 0 findings |
| `scripts/arrival/dosranges.py check` (with a checkout of rdc-usb-core's `dev` for its `ranges.py`, and WINUSB at `931b07f`) | 512 ranges, 666 edits, 0 failures (6 failures before the six edits of `rdcudos.asm` were added to the map) |
| `scripts/arrival/arrival.py check` | 73 files, 0 differences |
| `rdcudos.asm` assembled with NASM 3.01 under WSL, the build's options | The same 35,216 bytes as the build's |

## Not read yet in a guest

Design record 0004, section 8's readings for stage 4, written as jobs for the next guest round: the baseline's script (`tests/dos-host/irqbase.py`) with `--config-extra /IRQ --restart` on MS-DOS 6.22 and FreeDOS 1.4 over `usb-ehci`, `qemu-xhci`, `piix3-usb-uhci` and `pci-ohci` (the test build for OHCI); the same on EHCI without the switch beside them; and `--config-extra "/RTC /IRQ" --stop --brief` on EHCI on both systems. They are to show the line hooked and unmasked (`info pic`, `info irq`), interrupts taken and claimed in the figures, none given up, the copies equal, the stacks' figures, a clean second boot after Ctrl+Alt+Del with the switch, and the RTC put back at INT 19h; DOS's prompt after the start INT 19h makes is recorded and not checked, since it does not come on FreeDOS 1.4 even without the driver, nor on MS-DOS 6.22 with its stacks on (`dos-host-restart-stop.md`, "The measure"). Also not read: two controllers on one line, a line given up by a rule, an APM suspend or Windows' start in 386 enhanced mode with `/IRQ`, a machine.
