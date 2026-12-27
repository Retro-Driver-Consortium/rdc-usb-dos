# DPMI hosts and DOS extenders above the DOS driver: DOS/4GW, DOS/32A, CWSDPMI and HDPMI32, read in QEMU

The roadmap's question 47 names the DPMI hosts and DOS extenders the DOS driver supports, each to get an emulator reading with a USB keyboard, mouse and stick working under it: Windows 3.x and 9x DOS boxes first, DOS/4GW and DOS/32A, CWSDPMI and HDPMI32; the DPMI hosts of QEMM and 386MAX are read later as test cases, with those memory managers. Design record 0002, section 6, proposes how the driver lives beside them: a host that switches the processor itself (raw or XMS) reflects the timer's interrupt to real mode and the driver makes its raw switch from there, saving and restoring the host's GDTR, IDTR and CR3 and the A20 state; a host that is a VCPI client reflects it to V86 mode and the driver makes its VCPI switch, "whether each server allows that while a client is active is to be read". This record reads that for the four hosts and extenders that can be read now, and says why the DOS boxes of Windows cannot. **Every reading here is an emulator reading, in QEMU, each configuration read once (single).** The four are supported hosts and extenders as emulator readings, as the maintainers decided after the first readings (roadmap question 96); the follow-up batch that decision asked for, OHCI and EHCI, CWSDPMI loaded by DJGPP's own stub and HX's PE loader, is read in "The follow-up batch" below.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/dpmi` from `dev` at `07b86d1`, the driver unchanged, by `scripts\build.ps1 -Target src`, no warning; the model tests 0 failures. `RDCUDOS.SYS` 25,568 bytes, `51be1b0fa29ad6ec8374641f68e561939aef2e8c08840ef7f6f8f7fb672c6ce2`; `RDCUCORE.BIN` 126,720 bytes, `06910fe673b974d8933636bb04e6a888bee3edbf15b3ebcfa344909547789202` (the release image, not the test build's) |
| rdc-usb-core, rdc-usb-class-drivers | Commits `89881157a776eccbed19fb650da6a9d0164028a3` and `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`, as `src/dos/core.commit` and `class.commit` name them, compiled unmodified from checkouts at those commits |
| The test scripts | `tests/dos-host/readrun.py --scenario dpmi --host dos4gw|dos32a|cwsdpmi|hdpmi32`, with its programs `tests/dos-host/dpmitst.c` and `tests/dos-host/dpmicl.asm` |
| `DPMI4G.EXE` | `dpmitst.c` built by Open Watcom 2's `wcl386 -bt=dos -l=dos4g` (the pinned snapshot, `docs/build-and-test.md`): 29,866 bytes, `6b167e028423b08b9aafa4499a72934f6e31acf787e41ad35a790ac36dca2657`; its stub loads `DOS4GW.EXE`, copied beside it |
| `DPMI32A.EXE` | The same source built with `-l=dos32a`, whose link takes the kit's `dos32a.exe` as its stub, so that DOS/32A is bound into the program: 56,858 bytes, `e91a7e2a6e1bdcc2ff96d7546ceab32189775785ec0948cb160c0150b355fc17` |
| `DPMICL.COM` | `dpmicl.asm` assembled by NASM 3.02: 2,093 bytes, `44e29ebe4cef88b296ea05ec244f7e35808de79d6e3b57203d803801b32c039f`. A 32-bit DPMI client with no extender of its own: INT 2Fh `1687h`, the mode switch as a 32-bit client, the 16-bit segments the host gives kept (as DJGPP's own stub does before it makes its 32-bit ones), DOS calls with a pointer through DPMI `0300h` |

### The hosts and extenders

None of these files is tracked; the reading's scripts copy them into the guest from where they are given.

| Host or extender | As it names itself in the guest | File | Bytes | SHA-256 | From |
|---|---|---|---|---|---|
| DOS/4GW | `DOS/4GW Protected Mode Run-time Version 1.97` | `DOS4GW.EXE` | 265,396 | `b8265123ac8a189637448618409ef3ecd2e9f3e1a47062c685a02240f688dec1` | Open Watcom 2's kit, `binw\dos4gw.exe` |
| DOS/32A | `DOS/32A -- DOS Extender version 9.1.2` | bound into `DPMI32A.EXE` from `dos32a.exe` | 27,504 (the kit's file) | `d189be603e72f79d3c2f68114eb34d0cab8bd9744ef0f327497d57bcd8e16817` (the kit's file) | Open Watcom 2's kit, `binw\dos32a.exe` |
| CWSDPMI | `CWSDPMI V0.90+ (r7)` | `CWSDPMI.EXE` | 21,325 | `2de899fecaa90632b8b9bdfc0305cb0375e59ae252c37e32d06c1ed3f98a8f44` | DJGPP's distribution, `csdpmi7b.zip` (71,339 bytes, `deacda0488e1cdd7c4a9f32fab45662b34c0ed6b2d7d4d13bc07041b62004a8c`), `bin\CWSDPMI.EXE`, from https://www.delorie.com/pub/djgpp/current/v2misc/ |
| HDPMI32 | `HDPMI32 now resident` | `HDPMI32.EXE` | 36,096 | `e029e8643a69ef9d51e46dd6f2a918baa547813f52516fdf7f88cf50c102a973` | The HX project's release 2.23 on its GitHub releases page (https://github.com/Baron-von-Riedesel/HX), `HXRT223.zip` (394,888 bytes, `20510cf66d6c8704f66f908f8fbf9783198195c1e043a6ca9fb6adeadf8785c9`), `BIN\HDPMI32.EXE` |

## How it was read

QEMU 11.1.0, its SeaBIOS (1.17.0, https://gitlab.com/qemu-project/seabios, commit b52ca86e094d), on a Windows build host, TCG, `-machine pc,usb=off -cpu pentium -m 32`, system management mode off on xHCI (`hostrun.py`, `smm_rule`). The guests' installed disks, MS-DOS 6.22 and FreeDOS 1.4, each run on a qcow2 overlay. A `usb-kbd` bound to a display of its own and a `usb-mouse` from boot; a 32 MB FAT16 stick plugged in at the prompt. On `piix3-usb-uhci` the keyboard on root port 1, the mouse and the stick behind QEMU's hub on port 2; on `qemu-xhci` (`p2=6,p3=4`) ports 2, 3 and 4.

The memory managers, as `hostrun.py`'s `config_sys` writes them: **XMS alone** (`HIMEM.SYS`, FreeDOS's `HIMEMX.EXE`; no memory manager), **VCPI** (`EMM386.EXE NOEMS`, FreeDOS's `JEMM386.EXE NOEMS`, `DOS=HIGH,UMB`), the driver by `DEVICE=` in both; and on UHCI also **loaded high** (`DEVICEHIGH=` under the same VCPI servers).

Each run, every command typed on the USB keyboard: `DIR` of the stick; for CWSDPMI `CWSDPMI -p` and for HDPMI32 `HDPMI32 -r` made resident; then the program, `DPMI4G D 20`, `DPMI32A D 20` or `DPMICL D 20`. Its steps, each answered by the script when its line is on the screen:

1. INT 31h `0400h`, the host's version and flags.
2. Its own protected-mode INT 09h handler, which counts and chains on (`_dos_setvect` under the extenders, DPMI `0205h` in `DPMICL`).
3. **INT 16h:** the keys awaited in protected mode (the BIOS's buffer read through the BIOS data area), each read by INT 16h issued in protected mode; `hello42` and Enter typed on the USB keyboard.
4. **INT 33h:** the reset, then functions `0Bh` and `03h` in a loop; the USB mouse moved 8 times by (12, 6) and its left button pressed and let go.
5. **The spin:** 20 seconds in protected mode calling nothing, reading the BIOS's tick count; 2 seconds in, `spin42` and Enter typed on the USB keyboard and the mouse moved 6 times by (10, 0). After it the keys in the BIOS's buffer and the motion counters are read. While the program spins, the driver is entered only from the timer's interrupt, which the host reflects to real or V86 mode.
6. **The stick:** 256 KB written to `D:\DPMITST.BIN` in pieces, closed, read back and compared, through DOS (DOS/4GW's and DOS/32A's translation of INT 21h, DPMI `0300h` in `DPMICL`).
7. The program ends; `DIR` of the stick and a line typed at the prompt. After QEMU has stopped, the file is read from the stick's image on the host and compared.

## Results

The checks: the HID core's lines for the keyboard and the mouse, the stick's letter, `DIR`, every key event of each command in the driver's log, the program started, `0400h` answered, the line read by INT 16h, at least one interrupt per key at the program's INT 09h handler, the INT 33h reset `FFFFh`, motion to the right and down, the click, the BIOS's clock running through the spin (at least 18 ticks a second), the line typed during the spin in the BIOS's buffer, the motion made during it, INT 09h interrupts during it, the file written and read back the same, the program's end, the prompt, `DIR` and a line after it, no exception and no full queue in the driver's log, the file on the host. 29 checks for DOS/4GW and DOS/32A, 31 for CWSDPMI and HDPMI32 (the host's line and its command).

| Host or extender | Memory | MS-DOS 6.22, UHCI | FreeDOS 1.4, UHCI | MS-DOS 6.22, xHCI | FreeDOS 1.4, xHCI | `0400h`: BX (flags) |
|---|---|---|---|---|---|---|
| DOS/4GW 1.97 | XMS alone | 29 of 29 | 29 of 29 | 29 of 29 | 29 of 29 | `0003` |
| DOS/4GW 1.97 | VCPI | 29 of 29 | 29 of 29 | 29 of 29 | 29 of 29 | `0001` |
| DOS/4GW 1.97 | VCPI, loaded high | 29 of 29 | 29 of 29 | not read | not read | `0001` |
| DOS/32A 9.1.2 | XMS alone | 29 of 29 | 29 of 29 | 29 of 29 | 29 of 29 | `0003` |
| DOS/32A 9.1.2 | VCPI | 29 of 29 | 29 of 29 | 29 of 29 | 29 of 29 | `0001` |
| DOS/32A 9.1.2 | VCPI, loaded high | 29 of 29 | 29 of 29 | not read | not read | `0001` |
| CWSDPMI r7 | XMS alone | 31 of 31 | 31 of 31 | 31 of 31 | 31 of 31 | `0005` |
| CWSDPMI r7 | VCPI | 31 of 31 | 31 of 31 | 31 of 31 | 31 of 31 | `0005` |
| CWSDPMI r7 | VCPI, loaded high | 31 of 31 | 31 of 31 | not read | not read | `0005` |
| HDPMI32 (HX 2.23) | XMS alone | 31 of 31 | 31 of 31 | 31 of 31 | 31 of 31 | `0003` |
| HDPMI32 (HX 2.23) | VCPI | 31 of 31 | 31 of 31 | 31 of 31 | 31 of 31 | `0001` |
| HDPMI32 (HX 2.23) | VCPI, loaded high | 31 of 31 | 31 of 31 | not read | not read | `0001` |

40 runs, every check passed. Nothing failed, so no driver change was made.

`0400h`'s BX bit 1 is set where the host reflects interrupts to real mode and clear where it reflects them to V86 mode (DPMI 0.9, function `0400h`). DOS/4GW, DOS/32A and HDPMI32 report real mode under the XMS driver alone and V86 mode under a VCPI server, so the driver's raw switch was entered from the host's reflection in real mode in the first and its VCPI switch from the reflection in V86 mode, the host being a VCPI client, in the second. CWSDPMI reports `0005` (bit 2, virtual memory; bit 1 clear) in both; which mode its reflection ran in under the XMS driver alone was not read apart from that answer.

The program's lines, DOS/32A, MS-DOS 6.22, XMS alone, UHCI (each run's are the same but for the counts named below):

```
DOS/32A -- DOS Extender version 9.1.2
(its copyright line)
DPMI START VER=0.90 FLAGS=0003 CPU=5 PIC=0870
K16 TYPE:
K16 GOT=hello42 I09=15
M33 RESET AX=FFFF BX=0002
M33 MOVE:
M33 MX=96 MY=48 CLICK=1
PM SPIN:
SPIN TICKS=364 LOOPS=2695071460 I09=30
SPIN KEYS=spin42 MX=60 MY=0
FILE:
FILE W=262144 R=262144 CMP=OK
DPMI DONE I09=30
```

`I09` after the line read was 15 in 24 runs, 16 in 15 and 17 in one (8 keys, a make and a release each: the last releases before or after INT 16h returned), and 30 or 31 after the spin; the 14 key events of `spin42` and Enter were in the driver's log before the spin ended in every run, so the driver read the USB keyboard and fed the keyboard controller from the timer's reflected interrupt while the program stayed in protected mode. Motion 96 by 48 mickeys and 60 by 0 during the spin in every run. `LOOPS` counts the spin's turns and says only that the program ran: about 2.3 to 3.5 thousand million under the two extenders, 6 to 290 million in `DPMICL` (each turn a far call and a segment load), depending on the host and on how loaded the build host was.

The driver's figures at the end of each run (port `E9h`; the last line of each kind before QEMU stopped), from `xhci-fd14-vcpi-hdpmi32`:

```
usbnt: dos: figures every 128 passes: refused 0, ticks unsafe 514, idle calls in a disk call 0, polls busy 0
usbnt: dos: figures every 128 passes: the faster poll off: made 0, held by the allowance 0; in calls into the image 10290 ms in all, 0 ms of it in faster polls
```

In every run: refused 0, polls busy 0; the keyboard controller's queue full 0 and the key ring full 0; SCSI errors 0; no `EXCEPTION` line; no line of a failed switch.

## The follow-up batch: OHCI and EHCI, CWSDPMI by DJGPP's stub, HX's PE loader

The maintainers' answer to question 96 marked the four hosts and extenders supported, as emulator readings, and asked for one follow-up batch: the same four on OHCI and EHCI, CWSDPMI loaded by DJGPP's own stub for a DJGPP-built program, and a program run through HX's PE loader. The batch is read here. **Every reading is an emulator reading, in QEMU, each configuration read once (single).** It was made in the same way as above (`readrun.py --scenario dpmi`, QEMU 11.1.0, `-machine pc,usb=off -cpu pentium -m 32`, a `usb-kbd` on a display of its own, a `usb-mouse` from boot, a 32 MB FAT16 stick plugged in at the prompt, every command typed on the USB keyboard), with these differences:

- **OHCI** is `pci-ohci`, with the keyboard on root port 1, the mouse on port 2 and the stick on port 3. The driver is the test build's image, `RDCUCORE.BIN` 126,772 bytes, `2c4bdfa0618a8168588231c483c4064a9e3ba4426777dabd6c7e3a8f5f89e291`, which sets `RdcUsbOhciOutPackets` to 32 as QEMU's OHCI needs for large writes (rdc-usb-core's design record 0009; never a release's image), beside the same `RDCUDOS.SYS` as above. The 256 KB file is a large write.
- **EHCI** is `usb-ehci` alone, with no companion controllers, the three devices on root ports 1 to 3, and the release image of the table above.
- The memory is **XMS alone** (`HIMEM.SYS`, `HIMEMX.EXE`) and **VCPI** (`EMM386.EXE NOEMS`, `JEMM386.EXE NOEMS`, `DOS=HIGH,UMB`), the driver loaded low by `DEVICE=` in both. Loaded high was not read in this batch.
- The guests are MS-DOS 6.22 and FreeDOS 1.4, each on a qcow2 overlay, as above.

### The two new programs and what they were built from

| Program | What it is | Bytes | SHA-256 |
|---|---|---|---|
| `DPMIDJ.EXE` | `tests/dos-host/dpmidj.c`, the steps of `dpmitst.c` as a DJGPP program (INT 16h and INT 33h by `__dpmi_int`, the INT 09h chain by `_go32_dpmi_chain_protected_mode_interrupt_vector`, the version by `__dpmi_get_version`, the BIOS's tick count and buffer through `_dos_ds`). It carries DJGPP's stub, which looks for `CWSDPMI.EXE` in its own directory and loads it for the run when no DPMI host is present; nothing is made resident first. Built **inside a FreeDOS 1.4 guest** (64 MB), by `gcc -x c -O2 -o DPMIDJ.EXE DPMIDJ.C` with the three downloads below; `-x c` because gcc takes the upper-case `.C` that DOS gives the file for C++. Nothing of DJGPP ran on the build host | 150,562 | `d019760cae8ba15dcd5f0a9ffd11a9aef26c916d7f42ea8cfd4edcc2824ec3b1` |
| `DPMIPE.EXE` | `tests/dos-host/dpmipe.c`, the same steps as a Win32 console program (a PE file), built by Open Watcom 2's `wcl386 -q -bt=nt -l=nt` (the pinned snapshot): INT 16h, INT 33h and the DPMI calls are inline assembly, which the host reflects or answers, and the protected-mode INT 09h handler is built at run time and chains on. It imports `KERNEL32.DLL` and `USER32.DLL`, which HX's loader answers with its own `DKRNL32.DLL` and `DUSER32.DLL`; run as `DPMILD32 DPMIPE.EXE D 20` | 35,840 | `579f37a7f039c21083e96f228efb810b9f95514e19902c86a18e442a1ac3cfa4` |

None of these files is tracked, nor is the download below; the reading's script copies them in from where they are given (`--djgpp-exe`, `--hxrt`).

| Download | File | Bytes | SHA-256 | From |
|---|---|---|---|---|
| DJGPP 2.05 development kit (libc, headers, `go32-v2`, `stubify`, `djgpp.env`) | `djdev205.zip` | 2,509,574 | `4557dfb6c161d326680ae5fa71f0098ac49425a1b11b90a020b83162eb705dda` | DJGPP's distribution, https://www.delorie.com/pub/djgpp/current/v2/djdev205.zip |
| GNU binutils 2.35.1 for DJGPP | `bnu2351b.zip` | 6,300,275 | `caa2160831563ec743eb73cf97f745e3fe871d91284c0170e38091b872cea32f` | https://www.delorie.com/pub/djgpp/current/v2gnu/bnu2351b.zip |
| GCC 3.4.6 for DJGPP (C only; the small gcc of the distribution, chosen to run in a 64 MB guest) | `gcc346b.zip` | 4,033,350 | `05a85a3166a5f96cfd3bfe10c3515e28b1382f776727d30b6060dc8e8210bb2b` | https://www.delorie.com/pub/djgpp/current/v2gnu/gcc346b.zip |
| CWSDPMI r7 (as above) | `CWSDPMI.EXE` | 21,325 | `2de899fecaa90632b8b9bdfc0305cb0375e59ae252c37e32d06c1ed3f98a8f44` | `csdpmi7b.zip`, as above |
| HX runtime 2.23 (as above), for the PE loader | `DPMILD32.EXE` (banner `DPMI loader v3.12`) | 18,246 | `3a460e8158bbde0e147a9ac1ae110c0603a8883aeed598a9279dc1efaf6fa8d4` | `HXRT223.zip`, as above, `BIN\` |
| | `DKRNL32.DLL`, `DUSER32.DLL`, `DGDI32.DLL`, `DADVAPI.DLL` | 83,456; 43,008; 27,136; 10,752 | `e49cc88f16d44e486693c88950454f012335a271252a2e8c3f97b61809691251`; `5e28a471df2a623c399e5d61a02dc2181e4ec233b0d3fb3f70bd15c0711d1e0a`; `860841f1442cbf700049cb2177850a8e641b3e4aadca6223b4a3a9476688929c`; `1824d0caa8c7e8bf4c9aa8003ae8607afa54bdc7a5b3b5927f9f97dc71508c45` | the same, `BIN\` |

The three DJGPP archives are DJGPP's own, freely distributed from its official distribution; each was fetched into a folder of its own, extracted with Python's `zipfile`, and copied as files into a FAT image that only the compiling guest read. `DPMILD32` stops at the first DLL it cannot find (`DGDI32.DLL` on the first try), so the four DLLs sit beside it. HX's `HDPMI32.EXE` (as above) is beside the loader; no host was made resident first, and the loader started its host as HX documents (the answers to `0400h` below are HDPMI32's, `0003` and `0001`; no line on the screen names the host).

### Results

The checks are those above: 29 for each run, and 31 for CWSDPMI and HDPMI32 made resident (the host's line and its command). Every cell is the checks passed of the checks made.

**The four hosts and extenders on OHCI and EHCI** (32 runs):

| Host or extender | Memory | MS-DOS 6.22, OHCI | FreeDOS 1.4, OHCI | MS-DOS 6.22, EHCI | FreeDOS 1.4, EHCI | `0400h`: BX (flags) |
|---|---|---|---|---|---|---|
| DOS/4GW 1.97 | XMS alone | 29 of 29 | 29 of 29 | 29 of 29 | 29 of 29 | `0003` |
| DOS/4GW 1.97 | VCPI | 29 of 29 | 29 of 29 | 29 of 29 | 29 of 29 | `0001` |
| DOS/32A 9.1.2 | XMS alone | 29 of 29 | 29 of 29 | 29 of 29 | 29 of 29 | `0003` |
| DOS/32A 9.1.2 | VCPI | 29 of 29 | 29 of 29 | 29 of 29 | 29 of 29 | `0001` |
| CWSDPMI r7 | XMS alone | 31 of 31 | 31 of 31 | 31 of 31 | 31 of 31 | `0005` |
| CWSDPMI r7 | VCPI | 31 of 31 | 31 of 31 | 31 of 31 | 31 of 31 | `0005` |
| HDPMI32 (HX 2.23) | XMS alone | 31 of 31 | 31 of 31 | 31 of 31 | 31 of 31 | `0003` |
| HDPMI32 (HX 2.23) | VCPI | 31 of 31 | 31 of 31 | 31 of 31 | 31 of 31 | `0001` |

**CWSDPMI loaded by DJGPP's own stub, a DJGPP-built program (`DPMIDJ.EXE`)** (16 runs, on all four controllers):

| Memory | UHCI: MS-DOS 6.22 / FreeDOS 1.4 | OHCI | EHCI | xHCI | `0400h`: BX (flags) |
|---|---|---|---|---|---|
| XMS alone | 29 of 29 / 29 of 29 | 29 of 29 / 29 of 29 | 29 of 29 / 29 of 29 | 29 of 29 / 29 of 29 | `0005` |
| VCPI | 29 of 29 / 29 of 29 | 29 of 29 / 29 of 29 | 29 of 29 / 29 of 29 | 29 of 29 / 29 of 29 | `0005` |

**A Win32 console program through HX's PE loader above HDPMI32 (`DPMIPE.EXE` by `DPMILD32`)** (16 runs, on all four controllers):

| Memory | UHCI: MS-DOS 6.22 / FreeDOS 1.4 | OHCI | EHCI | xHCI | `0400h`: BX (flags) |
|---|---|---|---|---|---|
| XMS alone | 29 of 29 / 29 of 29 | 29 of 29 / 29 of 29 | 29 of 29 / 29 of 29 | 29 of 29 / 29 of 29 | `0003` |
| VCPI | 29 of 29 / 29 of 29 | 29 of 29 / 29 of 29 | 29 of 29 / 29 of 29 | 29 of 29 / 29 of 29 | `0001` |

64 runs, every check passed. Nothing failed, so no driver change was made; 104 runs in all with the 40 above.

What the runs showed beyond the checks:

- **The flags** are the hosts' own again: DOS/4GW, DOS/32A and HDPMI32 (alone, or as HX's loader's host) report reflection to real mode under the XMS driver alone (bit 1 set) and V86 mode under a VCPI server (clear), on OHCI and EHCI as on UHCI and xHCI; CWSDPMI reports `0005` in both, loaded resident and loaded by DJGPP's stub.
- **The counts** were as above: the program's own INT 09h handler saw 15 to 17 interrupts after the line read (8 keys, a make and a release each; 15 in 42 of the 64 runs, 16 in 21, 17 in one) and 30 or 31 after the spin; the key events and the motion of the spin (`spin42`, 60 by 0 mickeys) were in every run, and the motion of the move (96 by 48 mickeys) in every run. `LOOPS` was 2.3 to 2.7 thousand million for the two Open Watcom builds and the PE program, 31 to 35 million for the DJGPP program (each turn a read through `_dos_ds`), and 5.6 to 229 million for `DPMICL.COM`.
- **The driver's figures** at the end of each of the 64 runs: refused 0, polls busy 0, the keyboard controller's queue full 0, the key ring full 0, SCSI errors 0; no `EXCEPTION` line; no line of a failed switch.
- **The 256 KB file** was read from the stick's image on the host after QEMU had stopped and equalled what was written, in every run.

**A fault of the test program, found and fixed in the batch.** `DPMIPE.EXE`'s first INT 09h handler used AX to load DS without saving it, and its INT 33h call kept its result pointer in ESI across the call, which a real-mode mouse handler may change. In the first runs of the PE program the mouse's total of the move read 14,989, 18,090 and 19,176 mickeys in three runs instead of 96, with the checks still passing (they ask only for motion to the right and down); after the handler saved EAX and the call kept the pointer on the stack, all 16 PE runs read 96 by 48, as every run of every other program did. The runs recorded above are those of the corrected program; the cause is the program's, not the driver's (which of the two changes mattered was not told apart), and is told here because the figure showed it.

The batch's build: branch `wt/dpmi-2` from `dev` at `ee5a82c`, the driver unchanged, the same `RDCUDOS.SYS`, `RDCUCORE.BIN` and the same commits of rdc-usb-core and rdc-usb-class-drivers as the table at the top (the same hashes, from a fresh build by `scripts\build.ps1 -Target all`, which also gave the test build's image used on OHCI), no warning.

## Windows 3.x and 9x DOS boxes: not readable

Not read, because this repository has nothing that would serve a USB device in a DOS box of Windows 3.x in 386 enhanced mode or of Windows 95:

- `src/win386`, `src/vxd` and `src/win95` hold only their READMEs: the 386 enhanced mode driver (Phase 7, tasks 7.1 to 7.8) and the Windows 95 VxD (Phase 11) are not begun. In WINUSB's design, which record 0002 section 6 follows, the enhanced mode driver takes the controllers over at Windows' start and serves the DOS sessions; without it nothing in this repository serves them.
- The DOS driver does not let go of the controllers at INT 2Fh `1605h` in enhanced mode (record 0002, section 6, the design; task 3.8): as built it puts back only the RTC, and only with `/RTC` (`src/dos/rdcures.inc`, `rdcu_int2f`). Nothing hands the controllers to Windows, and nothing in Windows takes them.
- Its V86-mode path is the VCPI switch (`callcore`, `src/dos/rdcudos.asm`), set up at INIT only where a VCPI server answered then; Windows in enhanced mode offers no VCPI to its virtual machines. The check of record 0002 section 6's row for "V86 mode without VCPI that starts after INIT" (a call refused, background entries stopped, the log saying so) is not built. What the driver's timer calls do inside a DOS box was therefore not read: it would read an unbuilt path, not the support question 47 asks for.

The reading becomes possible with Phase 7's driver (and, for Windows 95, Phase 11's), and with task 3.8's letting go at `1605h`; the same `readrun.py --scenario dpmi` program (`DPMICL.COM` uses Windows' own DPMI host as it uses CWSDPMI's) can then be run in a DOS box.

## QEMM and 386MAX

Not read here: their DPMI hosts are read with the QEMM and 386MAX readings of the memory managers (question 47). QEMM is commercial and was not obtained. Of 386MAX a source release under GPL-3.0 by its author is published (https://github.com/sudleyplace/386MAX), with no binaries; it was not fetched or built for this record.

## What was not read

- A machine; a BIOS other than SeaBIOS; loaded high on xHCI, OHCI and EHCI (the follow-up batch read OHCI and EHCI with the driver loaded low, and the two new programs on all four controllers, low); an EHCI with companion controllers (ICH9) and a hub with these programs.
- JEMMEX; EMM386 and JEMM386 with EMS; MS-DOS 7.x and 8.0.
- A DOS extender's program that hooks the timer in protected mode and does not chain it, or a host that keeps an interrupt in protected mode and never reflects it (record 0002, section 6: what the driver owes stays owed until reflection resumes); none of the four did so here.
- DJGPP programs other than the one small program here (its libc's own use of INT 21h beyond `fopen`, `fread` and `fwrite`, DJGPP's debugger, `system` and `spawn`, which start a second program under the same host), CWSDPMI's swap file under memory pressure, and a PE program that uses more of HX's Win32 emulation than the console and file calls of a C library's start-up and `stdio`. The first batch's hosts were read with `DPMICL.COM`, a direct client of the resident host; the follow-up batch added the DJGPP stub's own loading of CWSDPMI and HX's loader above HDPMI32.
- PMODE/W and the other DOS extenders record 0002 section 6 names as candidates.
- Windows 3.x and 9x DOS boxes (above).

## Evidence kept

Each run's screens, port `E9h` log, the keyboard controller's trace, QEMU's command line and `result.json`, those of the follow-up batch and the compiling guest's log included, were kept outside the repository with the guests, and deleted when the reading was recorded.
