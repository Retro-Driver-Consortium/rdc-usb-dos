# 0019 - OHCI controller fails in the APM reading

**State:** open for the OHCI APM readings. QEMU 11.1.0 stops its OHCI
controller at the first large write with the release core image. The rig
then waits for DOS output and a prompt after losing the USB keyboard.

## What was seen

The `pci-ohci` raw-memory legs on FreeDOS 1.4 and MS-DOS 6.22 reached DOS
and listed `D:`. The first `COPY C:\RDCU\F64K.BIN D:\W1.BIN` failed during
the initial stick check, before the APM installation check or any suspend.
The reported r4 step-file times are wall-clock times at capture.

| Step file | Time | Since preceding file |
|---|---|---:|
| 01 boot | 15:22:26 | |
| 02 before DIR D | 15:22:37 | 11 s |
| 03 before write | 15:23:42 | 65 s |
| 04 before read | 15:24:46 | 64 s |
| 05 installation check | 15:26:50 | 124 s |

The local FreeDOS r9 run had 65 s from DIR to the write capture, 65 s to
the read capture, and 124 s to the installation-check capture. Local
MS-DOS r9 took 124 s from DIR to the write capture and 125 s to the read
capture. Working UHCI, EHCI and xHCI legs took about 4 to 5 s per
pre-suspend copy step. The intervals measure the rig, including its
waits for screen output and the prompt.

The local FreeDOS r9 `e9.log`, lines 180-182, shows the controller failure
followed by the failed block write.

```text
usbnt: ohci: unrecoverable error; controller failed
dos: a controller declared failed by its core, reason 1
dos: blk: slot 0: write of 120 at 8544: SRB status 0a, SCSI status 00, sense 0/00/00, 0 moved
```

The disk and keyboard were then removed. FreeDOS showed
`Error writing to drive D: DOS area: write fault` and an abort prompt.
MS-DOS showed `Write fault error writing drive D` after the same controller
failure, with a request of 127 sectors at 8544.

## Cause and open work

QEMU's OHCI model stopped on its per-endpoint service-loop limit while
processing the bulk OUT data. Its trace showed successive 64-byte
packets from the same TD, then
`ohci: Too many endpoint descriptors in loop` and `usb_ohci_die`.
The pinned OHCI core read the resulting HcInterruptStatus UE bit and
failed the pending transfer. The failure reproduced with and without
`APMFAKE.SYS`. The 32-packet test image let the first write and read
complete, with the files compared on the host. See
[the emulator reading](../testing/dos-host-apm-ohci.md).

Repeat the full OHCI APM legs on both DOS systems with the test core
image and retain the APM and file comparisons. A stock large-write
reading on a model without QEMU's loop guard or on a physical OHCI
controller is owed to cover the release path beyond this emulator limit.

## The same limit in a Windows 3.0 reading

Windows 3.0 in real and in standard mode on OHCI, the release core image:
Notepad's first save to the USB stick, 25 sectors at 222, ends with the
controller declared failed. The same row with QEMU's trace logged 64-byte
OUT packets against one TD and then, before `usb_ohci_die`:

```text
ohci: Too many endpoint descriptors in loop
```

With the save left on `C:` the rest of the row passed in both modes, the
USB mouse's motion read after Windows included (emulator readings, single).
