# DOS host - OHCI first write in the APM rig

Single emulator readings in QEMU 11.1.0 (commit `e470268ff4`), TCG,
`pc,usb=off`, Pentium, 32 MB, `pci-ohci`, a USB keyboard and a hot-plugged
64 MB FAT16 `usb-storage` stick. DOS booted from IDE with the XMS driver
and without a VCPI server. The base images were those in
[the benchmark record](dos-benchmark.md). The initial copy was the rig's
64 KiB `F64K.BIN`, copied to `D:\W1.BIN` and back as `C:\RDCU\R1.BIN`.

## Images and earlier readings

The staged manifest records DOS source commit `a02637f`. The worktree at
`46976c8` has the same DOS host, common and adapter sources and
`scripts/build.ps1`.
The stage manifest and the build's pin record identify rdc-usb-core
`e2e4f52fcf99290d12f3ad2d38a35b806e154bd8` (contract 0.40) and
rdc-usb-function-drivers `b0a6d00466df83201af2cb9d6764ef8acffdcc10`.

| Image | SHA-256 |
|---|---|
| Staged release `RDCUDOS.SYS` | `1c7b5672d0962ffdc55540affe48cfa83ab8769ff67504ea9a0a11f40ac9b733` |
| Staged release `RDCUCORE.BIN` | `73c5a7bbc4ef1f4e31ee835ad3ef807faefef7c595c7b6a67825430329a3d491` |
| Build output `out/dos/test/RDCUDOS.SYS` | `4f1c48bf4ba6c9a61ab38866674ac321fcaf43f25beaa808efa031b4436e174e` |
| Build output `out/dos/test/RDCUCORE.BIN` | `f4b34b63212bdddbd86f09df6afb28f4cad7b3f90743ee64c9f47f766f6fa1a` |

The wrapper pointed `apmrun.py --driver` at the staged release directory
for all controllers. `scripts/build.ps1 -Target src` also builds
`out/dos/test/RDCUCORE.BIN` with `RDCU_TEST_BUILD` in the host modules.
On contract 0.40, `rdcu_svc_settings` in `src/dos/rdcusvc.c` supplies
`RDCU_SET_OHCI_OUT_PACKETS=32` in the test image. The release image leaves
that entry absent with default 0 (unlimited). `src/dos/rdcuos.c` shows the
same test value on the older settings seam. The shell's
`RDCU_TEST_APMLATE` exercises stop refusal and is unrelated.

The OHCI rows in [the first APM record](dos-host-apm.md),
[the timed APM record](dos-host-apm-timed.md) (including `m-ohci` and
`f-ohci`), [the restart and APM rounds](dos-host-guest-rounds-restart-apm.md)
and [the benchmark](dos-benchmark.md) all identify test core images for
OHCI. `hostrun.py --part 5` likewise specifies `out/dos/test` for large
OHCI writes. The benchmark's successful OHCI writes therefore establish
the test-image path. The core's earlier
`docs/testing/ohci-out-packet-budget.md` records a one-block write and
read with the budget off in its harness and the QEMU failure at 64 KiB.

## Local isolation

Used the staged `apmrun.py` through its initial DIR, copy and copy-back,
then ended each guest and compared the files using the rig's host checks.
All four probes shortened each screen or prompt wait from 60 s to 8 s
and staged the rig's timed-case files. With
`--fake`, the loader put `APMFAKE.SYS` before `RDCUDOS.SYS` as usual.
None of these probes issued an APM command.

| Guest | Shell and core | APMFAKE loaded | Observed |
|---|---|---|---|
| FreeDOS 1.4 | Staged release pair | No | DIR passed. The first copy hit QEMU's loop guard and DOS reported a write fault |
| FreeDOS 1.4 | Staged release pair | Yes | Same QEMU trace and DOS write fault |
| FreeDOS 1.4 | Test output pair | Yes | DIR, write and copy-back passed. Both copies matched on the host (10 of 10 checks) |
| MS-DOS 6.22 | Staged release shell and test core | Yes | DIR, write and copy-back passed. Both copies matched on the host (10 of 10 checks) |

The capped MS-DOS probe kept the staged shell and changed only the core
image relative to the local staged MS-DOS leg. Its write and copy-back
captures were 5 s and 4 s apart from the preceding captures.

To reproduce the emulator trace, add `-d guest_errors -D qemu-debug.log`
and pass `-trace events=FILE` with `usb_ohci_td_pkt_hdr`,
`usb_ohci_td_bad_buf`, `usb_ohci_td_read_error`,
`usb_ohci_ed_read_error`, `usb_ohci_hcca_read_error` and `usb_ohci_die`
listed one per line. In both stock probes QEMU logged 64-byte OUT packets
against the same TD, with the buffer pointer advancing, then
`ohci: Too many endpoint descriptors in loop` and `usb_ohci_die`.
None of the enabled bad-buffer or descriptor-read error events fired.
The capped FreeDOS probe logged
`usbnt: ohci: OUT transfers in parts of at most 32 packets`. Its write and
copy-back captures followed the preceding capture by 4 s and 5 s.

## Code path

In QEMU's `hw/usb/hcd-ohci.c`, `ohci_service_ed_list` counts successive
service steps on one endpoint and takes its fatal path on the 34th
unbroken step. The OUT path services one maximum-size packet at a time
and can go around the loop again on the same TD. This is the guard from
[QEMU commit 98e5a8eb](https://github.com/qemu/qemu/commit/98e5a8eb4fb9145e9dc336b297ec14390ce88ff9).
The fatal path sets HcInterruptStatus UE and stops the frame timer.
[QEMU OHCI source at e470268ff4](https://github.com/qemu/qemu/blob/e470268ff446ec56728215a987ed166d5ed8fb64/hw/usb/hcd-ohci.c).

At the core pin, `src/ohci/hcohci.c` reads the packet budget at start and
limits the parts queued for OUT when it is set. In the stock probes the
poll saw UE, acknowledged it and called `OhciFail`, which completed
pending transfers with `USB_ERR_IO` and zero length. The core's
`src/common/rdcuctl.c` reported `USB_FAIL_FATAL` (1) through
`RdcuSvcReportFailed` in `src/dos/rdcusvc.c`. The block layer then lost
the disk and the USB keyboard disappeared. The original `apmrun.py`
waits up to 60 s for a screen match and another 60 s for the DOS prompt.
Its step captures include time spent there. The suspend code is later
in the run, and `apmfake.asm` arms its reset and timed suspend through
explicit APM calls. See [issue 0019](../issues/0019-ohci-controller-fails-in-the-apm-reading.md).
