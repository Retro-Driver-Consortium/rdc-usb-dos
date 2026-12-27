# DOS host generic USB transfers

Roadmap task 1.18 and design record 0045, section 7.2.

One leg of tests/dos-host/xferrun.py boots an installed, raw MS-DOS 6.22 or
FreeDOS 1.4 disk using a qcow2 overlay. The DOS driver runs in polling mode
with hostrun.py's CONFIG.SYS or FDCONFIG.SYS. The QEMU USB test device is
46F4:00B6. UHCI puts it on port 2.2 behind a hub at full speed. OHCI uses
port 3 at full speed. EHCI uses port 4 at high speed, with a UHCI companion
for the full-speed keyboard. xHCI uses port 3 at high speed. The rig retains
QEMU's USB inventory and the guest's tree id, parent, port and speed.

XFERTST.EXE calls the native 0.9 interface from foreground real-mode code.
It checks ownership, control, bulk and interrupt transfers, halt and reset,
timeouts, cancellation, FIFO read-ahead, benchmark totals, both lease
intervals, detachment and replug, and refusals on class devices. It copies
32 KB onto a USB stick while a generic read is pending. The rig labels the
stick XFRSTICK. XFERTST checks the USB tree's letters first, then probes
D: through Z: for the label. This includes a stick DOS mounted through
the BIOS before RDCUDOS loaded. It writes only to a volume with the matching
label. The runner compares the copied file byte for byte after shutdown
and keeps the tree letters, volume-label probes, and file I/O counts and
errno values in result.json and in the failure output if the copy fails.
XFERTST writes the two hot-plug
markers to port E9h and waits for PS/2 keys sent by QMP. It reports an
unsupported READQ or BENCH with SKIP. Its control deadline check uses an
explicit timeout on an ordinary control transfer. The fixture can withhold
bulk IN to exercise expiration. The READQ halt check holds bulk IN with
the fixture's NAK while it queues its eight reads, so each controller
accepts all of them before the halt. The fixture wakes an endpoint after
a NAK run ends, which QEMU's xHCI model needs to retry a parked transfer.

The bulk case reads the device's max_transfer from IDENT. The
bulk-out-max and bulk-in-max checks each move the smaller of that limit
and 65536 bytes. The bulk-max-stats check includes the preceding 654
IN bytes and 300 OUT bytes. When max_transfer is below 65536,
bulk-over-limit requires BADARG and no ticket for an IN request of
max_transfer plus one. At 65536 the excess length is outside the
interface's data buffer range, and the case reports SKIP. The guest
reports the device limit and the chosen length in XFERTST.TXT.

| Controller | Large bulk length with the current core | Over-limit request |
|---|---:|---:|
| UHCI | 4096 bytes | 4097 bytes |
| OHCI | 65536 bytes | SKIP |
| EHCI | 65536 bytes | SKIP |
| xHCI | 65536 bytes (IDENT caps the core limit) | SKIP |

The batch runs RDCUXFER.EXE /LIST, /CTRL, /IN, /OUT, /CLEAR, /QUEUE and
/BENCH and captures individual files. The runner checks exit status,
descriptor and stream bytes, endpoint recovery, counts and benchmark
totals. The run directory holds result.json, the QEMU screens and port E9h
log, the generated batch and the writable disk images.

## Build and run

Build a matching RDCUDOS.SYS and RDCUCORE.BIN with the native 0.9 guest
build, and build RDCUXFER.EXE. Use the repository's source build and the
pinned controller and class checkouts. The default build advertises 0.9 to the guest in the shell
and in INFO; `RDCU_API_V09=0` builds the 0.8 flag-off image.

    powershell -ExecutionPolicy Bypass -File scripts/build.ps1 -Target src -CoreDir CORE -ClassDir CLASS

Build XFERTST.EXE separately using the 16-bit Open Watcom compiler and
linker. With WATCOM and its compiler tools set up as for scripts/build.ps1,
run these commands from the worktree root.

    mkdir obj/xfertst
    wcc -q -ml -bt=dos -ox -s -wx -we "-Isrc\include" "-Isrc\dostools" "-fo=obj\xfertst\xfertst.obj" tests\dos-host\xfertst.c
    wcc -q -ml -bt=dos -ox -s -wx -we "-Isrc\include" "-Isrc\dostools" "-fo=obj\xfertst\rdcucall.obj" src\dostools\rdcucall.c
    wlink system dos name obj\xfertst\XFERTST.EXE option "quiet,stack=8192,map=obj\xfertst\xfertst.map" file obj\xfertst\xfertst.obj file obj\xfertst\rdcucall.obj

Use the QEMU build that includes usb-xfertest, with its runtime libraries
on PATH. Python needs pyfatfs. The runner looks for qemu-img beside QEMU
or on PATH. Use a new run directory and an unused QMP port for each leg.

    python -B tests/dos-host/xferrun.py --system msdos622 --hc uhci --mem raw --cpu pentium --base DOS622.IMG --driver DRIVERDIR --tool RDCUXFER.EXE --xfertst obj/xfertst/XFERTST.EXE --qemu CUSTOM-QEMU --run RUNDIR --port 4465

Add `--nohid` to load the driver with `/NOHID` with the QEMU USB keyboard,
vendor fixture and USB stick attached. The leg checks that `RDCUXFER /LIST`
includes the vendor fixture and omits the boot keyboard (`0627:0001`).
`XFERTST` takes the keyboard's ID from the USB tree and checks its interface
class, subclass and protocol (`03/01/01`). The leg uses that ID for a
`RDCUXFER /CTRL` input report request and checks for DENIED and no report bytes.

Add --dry to print the QEMU command and startup batch. Set --mem vcpi for
the DOS memory manager configuration. Record the attachment, DOS memory
mode, driver and QEMU revisions with each emulator reading.

## Emulator readings

Every figure below is a single emulator reading: one run of each leg under
QEMU 11.1.2 built from the usb4-emu QEMU tree at commit
7a1ff11a2c6bdc4f31e148b3c2d464b53c6550c4 with the two patches of
`tests/qemu/patches` applied as `tests/qemu/README.md` describes
(0001-usb-xfertest.patch SHA-256
40b697f11be591c0db58d2805c2d550f7492be69eca5bfeb0c87da3159aff77a as tracked,
51cf24164447578a636b6baaecaee8d6c938cd7cb13711c6a410ea3abe2dbd40 in its LF
copy; qemu-system-i386.exe
4efad65f1795bc514117783c527118ad081768f30b0a3fbd8b90762967dddd0d), a
Pentium guest in raw mode, controller interrupts off, polling. The fixture
source is `tests/qemu/hw/usb/dev-xfertest.c`. The driver is the flag-on
image built from commit ed7d300c (`RDCU_API_V09=1`; the shipped build
of that commit left the flag off and published interface 0.8). Its files have
these SHA-256 values: RDCUDOS.SYS
0d8f7e474083061542733e4b2b73b22479ca2cbcbab924266e447ef554693aa7,
RDCUCORE.BIN 5507f8e37762885c10c228a18269a1d716abe508221c63cb80787b4ec64308db.
RDCUXFER.EXE is 1bb3b06b10145579ee8bd0c03d33118b8c5f12da0bafeca44d232d6065ecce72,
built from commit 8b299e47; its sources differ at ed7d300c by a header
comment only. XFERTST.EXE (tests/dos-host at ed7d300c) is
a9e15375c61ef05cd91450e576416742dc48e104ef265ef5a441a761881e1fc9.

| System | UHCI | OHCI | EHCI | xHCI |
|---|---|---|---|---|
| MS-DOS 6.22 | PASS, 132 checks, bulk 4096 | PASS, 131 checks, bulk 65536 | PASS, 131 checks, bulk 65536 | PASS, 131 checks, bulk 65536 |
| FreeDOS 1.4 | PASS, 132 checks, bulk 4096 | PASS, 131 checks, bulk 65536 | PASS, 131 checks, bulk 65536 | PASS, 131 checks, bulk 65536 |

The lengths are per direction. On UHCI the over-limit request of 4097 bytes
returned BADARG; the other controllers report SKIP for it. In every leg the
storage node reported no tree letters, DOS had mounted BIOS disk 81h as D:,
and the probe found XFRSTICK there. The 32768-byte file matched the source
byte for byte after shutdown, the generic read remained pending during the
copy, and its cancellation passed. Every leg reports SKIP four-opens
(the rig does not exercise it; owed in task 1.18-R). The benchmark totals
passed in every leg. The elapsed times of 200 transfers of 1024 bytes were
about 25 s on UHCI, 22 s on OHCI and EHCI, and 21 s at depth 1 but 2.7 s at
depth 8 on xHCI. They measure the emulator's frame pacing, not the driver,
and no throughput figure is drawn from them.

### The earlier xHCI failure

An earlier round of the same eight legs (a flag-on driver image of
8b299e47, the fixture before its wakeup and XFERTST.EXE
aad9253dce936d2022b05babcc138b3cb619d48d1151f7afb9db436e9aee36c3) passed
on UHCI, OHCI and EHCI and failed four checks on xHCI on both systems:
interrupt-nak, interrupt-arm-halt and interrupt-stall returned status 12
(transfer timeout), and readq-arm-halt returned status 11 on a READQ call.
Both causes lay in the test fixture and the guest test, not in the driver
or the core: a round with only the fixture and the test changed, on the
same driver image, passed all eight legs. That image
(RDCUDOS.SYS 70762091c58bded34f06def4151771ab2a7ed477067caead07b15cac322d39d3)
was not a reproducible flag-on build: its 32-byte hand-over package ID was
the flag-off one. Its code was otherwise the flag-on build's, and the
readings above use a reproducible flag-on image.

- Interrupt NAK. QEMU's xHCI model parks a NAKed transfer and retries it
  only on a doorbell or a wakeup from the device; it does not poll the
  endpoint again at its interval, as an xHCI controller does and as QEMU's
  UHCI, OHCI and EHCI models do by walking their schedules. The fixture
  never sent that wakeup, so each guest interrupt transfer used up one NAK
  of the counted run of three and then timed out. A QEMU trace of the
  failing leg (usb_xhci_* events) showed exactly that: one NAK and no
  further attempt for each of the three transfers, then a Stop Endpoint
  and Set TR Dequeue at the deadline, and the fourth transfer, after the
  reset, answered at once. interrupt-arm-halt and interrupt-stall failed
  only because the NAK run had not ended. The fixture now wakes the
  endpoint 1 ms after a counted NAK and after a request that ends a NAK or
  clears a halt, as QEMU's other NAKing devices do, and wakes only the
  endpoint concerned, since a wakeup restarts a stopped endpoint in QEMU's
  xHCI. In the traced xHCI leg after the change the first interrupt
  transfer was retried through three NAKs and completed with 8 bytes, and
  the armed halt completed with Stall Error, halted the endpoint and
  reached the guest as status 11.
- READQ halt. Design record 0045 ends submission on a pipe once its halt
  is known, and a READQ on such a pipe returns status 11. QEMU's xHCI
  completes each transfer at its doorbell, so the fourth read had stalled
  before the later READQ calls of the check were made, and the driver
  refused them as designed; the trace showed the halt after the fourth
  transfer. The check now holds bulk IN with the fixture's NAK while it
  queues the eight reads and then releases it, so every controller sees
  all eight accepted before the halt. readq-after-halt then reads the
  refusal itself: a READQ after the stall notice answers status 11 with no
  ticket.

The core's xHCI path decodes the completion code per transfer, not per
endpoint type (as xHCI98 does), and the passing interrupt-stall check on
xHCI now reads that path for an interrupt endpoint.

Each leg's run directory holds result.json, the QEMU screens and port E9h
log, the guest's output files and the QEMU inventory.

The focused host readings for the slice 4 follow-up, including the
flag-off comparison and the assembled closed-gate path for Windows DOS-box
calls, are in [the programming-interface test record](dos-host-programming-interface.md).

## Earlier slice 5 image comparison

Slice 5 made `RDCU_API_V09=1` the default of `scripts/build.ps1`,
`scripts/build.sh` and `scripts/rdcu-package.py`, so the default build is
the flag-on build. The default build from commit `f0affa6c` was compared
with the flag-on build from `ed7d300c` read in the eight guest legs. The
`f0affa6c` RDCUDOS.SYS (52,896 bytes, SHA-256
da92983436ccc1f31cbf70a70010697335cd54ddcecf0c229e5e000c4db0bfc1)
differed from the `ed7d300c` shell only in the 32-byte handover package ID
(offsets 17968 to 17999). RDCUCORE.BIN
(5507f8e37762885c10c228a18269a1d716abe508221c63cb80787b4ec64308db) and
RDCUXFER.EXE (1bb3b06b10145579ee8bd0c03d33118b8c5f12da0bafeca44d232d6065ecce72)
were byte-identical between those two builds.

The DOS host model checks that a HID interface without a registered row
and a boot keyboard on a nonzero alternate setting are both unavailable
for generic transfers. Both checks failed before the change, passed
with it, and each failed on the altered copy that removed its guard.

At that point the change had host tests and checks only.

## Interface 0.9 as the default build

Every figure below is a single emulator reading, one run of each leg
under the usb4-emu QEMU build named above. The images are from the full
`scripts/build.ps1 -Target src` build at commit `4a201c91` with
`DOSJ=16`, rdc-usb-core at `9c407d0c776d7a483cfdfa2f4e32b4aed5f8dd01`
and rdc-usb-function-drivers at `1c21f9dfda9ca5b8ddeea3ac2cc36dd0858a5864`.
The build exited 0 and all host checks passed. The rig, including
`xfertst.c` and `xferrun.py`, is from commit `610ffea9`. The `--nohid`
addition came after the images and changed only rig and test files.
Those files were not inputs to the image build.

| File | Bytes | SHA-256 |
|---|---:|---|
| RDCUDOS.SYS | 57248 | 61e7040d252b4f1dfadf496b22dd10f960abfef7c2806ffc122724f89faff27b |
| RDCUCORE.BIN | 962048 | da51ece8665a7e1bde4f49254d3bae2f9f48b458a2f78adad5a9246f1c047a7f |
| RDCUXFER.EXE | 24442 | ba7421ad94aa58e28c27d37cdbaf43d9205c5d612576ca7bebf757cb96023956 |
| XFERTST.EXE | 35620 | 3b1cbccb00ec7c60e5af22d0d676af062ba944461d7b95f79cc2a070df40e968 |

| Leg on MS-DOS 6.22 | Result |
|---|---|
| `xferrun`, xHCI, raw | Exit 0, 131 checks passed, 0 failed, bulk 65536 bytes per direction |
| `xferrun --nohid`, xHCI, raw | Exit 0, 132 checks passed, 0 failed, bulk 65536 bytes per direction |
| `fnrun --mem vcpi`, UHCI | Exit 0, FNINFO checks passed in conventional memory, UMB and HMA |
| `serrun`, `ser-ms-xhci-noser` | Exit 0, 11 of 11 checks, including "RDCUXFER lists the FT232" |

With `/NOHID`, `RDCUXFER /LIST` showed the vendor fixture (`46F4:00B6`)
and omitted the boot keyboard (`0627:0001`). The keyboard input report
request was refused. KBDIN.TXT reads:

    USB request failed (status 8, detail 0)

FNINFO reported `DX=0009` and version `0009` in the installation block
and INFO. In conventional memory INFO returned 108 bytes in the full
call and 4 in the short call. A zero-length INFO returned `AX=0004`,
`status=0004` and `retlen=0`. Calls `00A0h` through `00A9h` returned
`AX=status=0009` and `00AAh` through `00AFh` returned
`AX=status=0001`, all with `retlen=0`. In the UMB, INFO returned 108
bytes and CDREQ returned `AX=0000`, `status=0000`, `retlen=0` and
header status `8102`. The HMA INFO returned 108 bytes with `same=1`.
In both UMB and HMA the calls `00A0h` through `00AFh` returned
`AX=0009`, with `status=FFFF` and `retlen=4008636142` still in the
request block. The HMA edge check returned 108 bytes at `FFFF:FFE0`
and `AX=0009` at `FFFF:FFE1`. The earlier submission
`dosr2a-xfer-fn-ms-vcpi` failed before the guest started because the
rig package lacked the interface headers.

The default image was not read on OHCI, EHCI or FreeDOS. The flag-off
0.8 image was not read in these legs. The Linux build, `build.sh`
(roadmap task 0.12), was not run.
