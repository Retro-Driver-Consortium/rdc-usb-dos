# Cameras on the DOS host: the guest readings

Design record 0036 (roadmap tasks 9.2-R and 9.4-R). `tests/dos-host/camrun.py` reads the DOS tool's
`/C` listing and saved frames with QEMU's `usb-uvc` on MS-DOS 6.22 and FreeDOS 1.4;
`tests/dos-host/wincamrun.py` reads the Windows 3.1 camera program and the installer's camera install.
The QEMU used is the rdc-models build with `usb-uvc` (46f4:0103, YUY2 160 x 120, 320 x 240 and 640 x 480,
MJPEG 320 x 240 and 640 x 480; bulk with `bulk=on`).

## Pins of the readings below

The build pinned rdc-usb-core at `a4db21a3` and rdc-usb-function-drivers
at `36960afa`. Its `RDCUCORE.BIN` is `2c425166e58b329f...`,
`RDCUDOS.SYS` `230565ea0f775419...` and `RDCUTRDO.EXE`
`a656907228092be6...`, and the kit of every reading below held those
bytes. Each row is a single raw-mode emulator reading on a Pentium with
32 MB, a keyboard and the camera on one controller, in the default 3840 KB
pool. Each mode was captured twice. The frames decoded with the listed
dimensions and nonuniform pixels, and the log named no refusal but those
in the last column.

| System | Controller | Transfers | YUY2 160 x 120 BMP bytes | MJPEG 320 x 240 JPEG bytes | Refused |
|---|---|---|---:|---:|---|
| MS-DOS 6.22 | EHCI | isochronous | 57654, 57654 | 5069, 5058 | none |
| FreeDOS 1.4 | EHCI | isochronous | 57654, 57654 | 5048, 4957 | none |
| MS-DOS 6.22 | EHCI | bulk | 57654, 57654 | 4966, 5048 | none |
| FreeDOS 1.4 | EHCI | bulk | 57654, 57654 | 5069, 5013 | none |
| MS-DOS 6.22 | UHCI | isochronous | 57654, 57654 | 4966, 5058 | none |
| MS-DOS 6.22 | OHCI | isochronous | 57654, 57654 | 4966, 5041 | none |

The UHCI and OHCI rows are of a later kit: rdc-usb-core at `ab0877b0`,
rdc-usb-function-drivers at `83db611a`, `RDCUCORE.BIN` `04db5abbe1e97202...`,
`RDCUDOS.SYS` `35b8dca0f9eed4dc...` and `RDCUTRDO.EXE` `f4ff0e3b6e3861b0...`.
With the first kit, both YUY2 captures were refused there with the timing line.

The Windows 3.1 readings on these pins are in the next section. The xHCI
readings are owed (below).

## Windows 3.1

Single readings of `wincamrun.py` on Windows 3.1 in standard mode over
MS-DOS 6.22, EHCI, with the same driver files and `RDCUCAM.EXE`
`695b5b5f017ea542...`:

| Scenario | Reading |
|---|---|
| `live`, the camera on bulk transfers, `/POOL:6720` | The driver's banner, a picture in each of five screen samples two seconds apart, and with `/SNAP` a photo of 921,654 bytes, a complete 24-bit BMP of 640 x 480 with nonuniform pixels |
| `install` | Setup returns success and installs the packaged `RDCUCAM.EXE`, `CONFIG.SYS` loads the driver, `WIN.INI` asks for the group with its Camera item, and the uninstaller returns success and removes the camera |

The camera program was not read on isochronous transfers here. The DOS
readings above cover those on the same driver.

## Earlier readings

| Reading | Result |
|---|---|
| MS-DOS 6.22 and FreeDOS 1.4, EHCI, isochronous: `/C`, two YUY2 BMP and two MJPEG JPG saves, the log | Pass |
| Windows 3.1 in standard mode: live picture, a photo of `/SNAP` (24-bit BMP, pixels not uniform) | Pass |
| The installer's camera install and the uninstaller's removal | Pass |
| EHCI, bulk | MJPEG passes; YUY2 160 x 120 got no frame (it does on the current pins, above) |
| UHCI, isochronous | The captures were refused on the earlier pins (the smaller modes are captured now, above) |
| xHCI, isochronous | MJPEG passes; YUY2 160 x 120 got no frame on core `0b0a0fef` |

## A defect the first reading found

The core's self-test writes a pattern over the whole pool after the init entry has made the heap's one
free block, and the shell then reads the pattern's first and last 256 bytes back through the XMS driver.
The heap's first block header, at the pool's start, was left as the pattern: a size of A55AC338h and a
link of A55AC334h. Allocation went on by luck of the huge size, but the camera's admission walks the free
list (`rdcu_pool_runs`) and followed the link out of the heap: a page fault in the core. The header is
now kept before the pattern and put back at the timer entry's first call, after the shell's read
(`src/dos/rdcuos.c`, `rdcutest.c`); `poolmodel.c` checks the free list after a pattern over the whole pool
and `bigalter.py` has two altered copies of it.

## UHCI and OHCI: what full speed carries

A UHCI or OHCI controller is full speed. An isochronous endpoint there carries at most 1,023 bytes in
each 1 ms frame, 1,023,000 bytes a second. The pinned cores grant a deep queue at full speed (UHCI 512
packets, OHCI 328 at the 320 ms the DOS host sets), more than the 128 packets the video core buffers
there at most (8 transfers of 16 packets on OHCI, 29 of 4 on UHCI, whose core takes 4,096 bytes whole), so the queue no longer refuses these streams; the bus's rate does.

Admission compares the rate a stream needs with what the chosen alternate carries
(`src/common/rdcucamg.c`, `rate_short`). An uncompressed frame has an exact size (16 bits a pixel for
YUY2, 12 for NV12), so its frames a second must fit the packets a second. The driver takes the shortest
frame interval of the camera's list that fits. usb-uvc's YUY2 160 x 120 is 38,400 bytes a frame: at 30
frames a second it needs 1,152,000 bytes a second, more than the endpoint carries, and it is captured at
15 (the log's line gives every 66.6666 ms). No interval of its YUY2 640 x 480 fits, and the listing marks
that mode (not offered). A capture asked all the same is started, since a camera may choose a longer frame
interval in the probe, checked again on what it chose, and ends with exit code 3 and the timing line of
record 0036, section 11.8, in the log. A Motion-JPEG frame's size is a bound, not a rate, so only the camera's own payload a service
interval is checked, after the probe: a payload larger than every alternate is refused with the same
line. usb-uvc's payload at full speed fits its 1,023-byte alternate, so the MJPEG modes are offered and
captured. `camrun.py` expects exactly that on UHCI and OHCI, `--big` modes included; at high speed any
timing line fails the reading. The UHCI and OHCI readings above are captures with this admission.

## 640 x 480

On the earlier core pin EHCI refused both 640 x 480 modes in the 6720 KB pool
(`--big 2,4`): a limit of 16 transfers held the 21 packets of the
3,072-byte alternate to 42 ms, below the preview threshold of 98 ms.

The planner now allows 29 transfers and takes the frame size as the video
core does (record 0036). Motion-JPEG 640 x 480 previews on the 2,048-byte
alternate, 116 ms, and is offered where the pool holds it. YUY2 640 x 480
at usb-uvc's 30 frames a second needs the 3,072-byte alternate, 76 ms at
29 transfers, and is not offered. Admission of an open
pipe uses the smaller of the packet grant and buffered packet count, and
requires strictly more than 93 ms plus the pipe's reported lead and 1 ms to
submit. When the grant is the timing limit, the refusal reports the
required and granted milliseconds. The host fixtures cover both
controllers at the threshold and one microframe on either side, for a
512-byte and a 2,048-byte alternate.

The listing goes by the preview, a start by what the camera asks in the
probe. Two single readings on MS-DOS 6.22 with EHCI and `--big 2,4`:

| Pool | YUY2 listed | YUY2 capture | Motion-JPEG listed | Motion-JPEG capture |
|---|---|---|---|---|
| 3840 KB | not offered | refused, exit code 3, the pool line | not offered | 9144 bytes, exit code 0 |
| 6720 KB | not offered | refused, exit code 3, the pool line | offered | 9144 bytes, exit code 0 |

usb-uvc asks 2,896 bytes a microframe for YUY2, which takes the 3,072-byte
alternate. Its buffers fit no pool, and the heap runs out before the
pipe's timing is looked at, so the log has the pool line although the
listing left the mode out on the timing. In these readings the line named
`/POOL:6720` in the 6720 KB pool as well, where it is no help. The driver now
says there that the pool is at its build maximum, not yet read in a guest. For Motion-JPEG
640 x 480 usb-uvc asks 63 bytes, which take the 128-byte alternate and
little memory, so the capture is made in the default pool too, where the
listing marks the mode (not offered). A camera that asks more may need
the larger pool. `camrun.py --big 2,4` expects these answers, and the pool line
once for the refused capture.

## The pool at the cameras' larger modes

`camrun.py --big 1,3 --pool N` streams YUY2 and Motion-JPEG 320 x 240 one
after the other on an EHCI with a keyboard. Single readings on the
current pins, from the driver's figures lines (the heap's peak plus the
most DMA pages in use):

| Pool | Heap peak | DMA pages most | In use at most |
|---|---|---|---|
| 3840 KB | 1,552,400 of 1,572,864 bytes | 346 of 576 | 2,900 KB |
| 6656 KB | 1,683,504 of 2,723,840 bytes | 314 of 999 | 2,900 KB |

Both captures of each reading passed. The driver writes the figures every
128 passes of its worker, so a short capture can end before a line: the
640 x 480 readings have the figures of the idle driver alone, and
`camrun.py` says so.

## xHCI: owed again

The passing xHCI readings above were taken with a build before admission
compared the controller's packet grant with the time it needs. The core
pinned then granted an xHCI pipe 510 packets, 63 ms at usb-uvc's interval of
125 us, and admission needs more than 94 ms and the pipe's lead, so those
readings do not count for release 1. The core pinned now grants 1,024
packets, 128 ms. The xHCI isochronous readings are owed again on it, among
them 320 x 240 in the default pool and Motion-JPEG 640 x 480 with
`/POOL:6720`; none is taken yet.

## The pool a mode needs

The admission's accounting (`rdcu_cam_plan_budget` in `src/common/rdcucamp.c`, `admit` in
`src/common/rdcucamg.c`) takes, in the core's order, three frames of the frame buffer's size plus 4,096
bytes, the controller core's own blocks (at 125 us on EHCI 16,640 bytes of heap and 64 pages, with
50 more free at that moment; on xHCI 75,088 bytes and one run of 10 pages at 125 us), the pipe (112 bytes) and its slot
table (168 bytes a transfer and 16 a packet), a bounce buffer in DMA pages for each transfer, on EHCI a request of 192 bytes, the video core's descriptors and packet lists (128 bytes a transfer and 16 a packet), and
the transfer buffers, then for each a request and its packet list on EHCI (192 bytes, and 12 a packet) or a node of 192 bytes on xHCI. A
block of 64 KB or more takes the heap first where that leaves 32 KB of it, then pages where that leaves a run of 16,
then what there is; a smaller one has the heap only.

The host fixture `camgmod.c` (`shipped_pool`) plans usb-uvc's five modes with the preview on the default
pool (3840 KB: 1,572,864 bytes of heap and 576 pages) and on the largest (6720 KB: 2,752,512 bytes and
1,008 pages), and checks which modes are offered, the line that refuses the others, and the least heap from
which each mode fits with that pool's pages. xHCI's figures are for the grant of 1,024 packets:

| Mode | Plan | EHCI, largest pool | EHCI, default | xHCI, largest pool | xHCI, default | Offered |
|---|---|---:|---:|---:|---:|---|
| YUY2 160 x 120 | 15 x 64 packets of 512 | 686,368 | 686,368 | 732,848 | 732,848 | both |
| YUY2 320 x 240 | 15 x 64 packets of 1,024 | 540,208 | 540,208 | 586,688 | 586,688 | both |
| YUY2 640 x 480 | 29 x 21 packets of 3,072 | - | - | - | - | neither (timing) |
| MJPEG 320 x 240 | 15 x 64 packets of 1,024 | 506,416 | 506,416 | 552,896 | 552,896 | both |
| MJPEG 640 x 480 | 29 x 32 packets of 2,048 | 1,203,488 | 2,907,840 | 1,250,128 | 2,757,824 | largest only (pool) |

These are an empty pool's figures. `poolsplit.py` gives the smallest `/POOL:n` on a PC with one controller, the
sound bridge's block and a stick, from the idle readings; its xHCI figures are for the pinned core's grant of 1,024
packets, with the camera's ring pad. They are the model's results, not readings:

| What runs, in this order | EHCI | xHCI |
|---|---:|---:|
| 160 x 120 or 320 x 240 | 3,840 KB, the default | 3,840 KB, the default |
| Motion-JPEG 640 x 480 | 5,940 KB | 6,128 KB |
| Full-speed sound, then 160 x 120 | 3,840 KB | 4,200 KB |
| Full-speed sound, then YUY2 320 x 240 | 3,840 KB | 4,000 KB |
| Full-speed sound, then Motion-JPEG 320 x 240 | 3,840 KB | 4,080 KB |
| Full-speed sound, then Motion-JPEG 640 x 480 | 6,092 KB | 6,428 KB |
| 160 x 120, then full-speed sound | 3,840 KB | 4,200 KB |
| YUY2 320 x 240, then full-speed sound | 5,272 KB | 6,240 KB |
| Motion-JPEG 320 x 240, then full-speed sound | 5,192 KB | 6,160 KB |
| Motion-JPEG 640 x 480, then full-speed sound | none | none |

After the probe the camera's payload may choose a smaller alternate than the preview's.
