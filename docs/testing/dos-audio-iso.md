# DOS isochronous sound on the contract

Host readings for design record 0035, step S2d, using the sources named
by the DOS pins. The class sources are at
`2c41d19a3ff40f8660ccae5641ac093228f36aa4` and the controller sources
are at `4e47f1d4a81e9598a5a4fa51260c653f34571be5`. These are readings
of a model. Guest playback, recording and interrupt delivery are owed.

## Stream admission and allocations

The full-speed EHCI plan queues eight transfers of 16 one-frame
packets. Admission accepted 128 ms with a separate feedback pipe.
It refused a ninth transfer reserved for growth, a payload smaller
than the plan and equality at the timing limit. One millisecond inside
the timing limit was accepted. The timings in these checks were
supplied by the fixture.

The data and feedback pipe allocations ran through the DOS heap and
page allocator and the class adapter with controller configuration
stood in. The data pipe reserved 32 two-page bounce buffers, and the
feedback pipe reserved two one-page buffers. Both pipes held 66 pages
beside the heap allocations for their tables. Closing both restored
the heap and page usage. Allocation was refused with pages available
and the heap full, with space for only the first bounce buffer, and
with free pages separated into single pages. The partial allocation
returned its memory. The complete class start and the controller's
own pipe allocations were outside this allocation reading.

## xHCI interrupt opportunities

The pinned contract submit sets the interval to eight packets on
xHCI 1.0 and later. The core's transfer builder set interrupt on
completion on every packet's final transfer request block, and blocked
the interrupt on the first seven packets and packet nine of a
ten-packet transfer. Packet eight and the final packet were unblocked.
At one packet per millisecond, 100 such transfers account for 1,000
completion events and 200 interrupt opportunities in one second.
Removing the block-interrupt flag in an altered copy raised the count
to 1,000. This counts opportunities from the emitted flags. The DOS start uses
the core's default 4,000 units of 250 ns for interrupter moderation.
The DOS start settings include no separate moderation override.

## Release image

A single link of the pinned release image gave 1,206,592 file bytes and
1,369,968 mapped bytes including BSS and stack. With the paging tables
the image consumes 1,356 KB of the 8,192 KB window, leaving 52 KB when
the pool is 6,784 KB. The header gives contract 0.42 and the linked
image uses no C runtime library module.

## DOS sound bridge ring

A single guest reading with the public WINAUDIO.SYS producer and /NOV86
found the peer linked. In the 32 MB guest the producer's pool was at
physical 015CC000h. The bridge refused the ring 44 times at its
conventional-memory bound, and no sound reached the USB device.

The host model of record 0035, section 14.7, read PCM bytes through
the extended-memory mapping and mapped the ring again when the
producer moved it. It checked the extent (32 bytes, the bounded PCM
data and the two MIDI queues), and refused the gap above the BIOS
conventional ceiling up to 110000h, an extent that wraps 32 bits, an
extent that overlaps the locked XMS allocation and a mapping for
which the window has no room. The low-ring bounds were read again.
Playback through the extended-memory mapping is owed in a guest.

## WINAUDIO beside the driver

Emulator readings, single ones unless said, with the public WINAUDIO
project's version 1.2 (commit
458786f17a5b14663024793e09d912e65e3c7b85; `WINAUDIO.SYS` SHA-256
`7ed4b1f2a86e3afea2b6c372714cb45b6968b658ccb6222b93c2fd4063e39254`), its
default switches, an AC'97 device and a USB keyboard, mouse and stick,
on MS-DOS 6.22 and FreeDOS 1.4 and on UHCI (`tests/dos-host/warun.py`).

Without the changes of record 0002, section 4.17, and record 0035,
section 14.7: the driver loaded first stood aside once the V86 monitor
ran (keyboard, mouse and stick dead); loaded after WINAUDIO.SYS it did
not load.

With them, in both loading orders: keyboard and mouse worked, a file was
read from the stick and one written to it with equal SHA-256, AUDTEST's
tone and a Sound Blaster program's tone played on the AC'97 device, and
with `/USBSB` the program's tone played on a USB Audio device. Also read
with AUDIOWIN 1.3 in both orders, with `/NOV86`, and on OHCI (keyboard,
mouse and stick only).

With WINAUDIO.SYS's `/NOVCPI`, the driver loaded first stands aside and
loaded after it does not load.

On xHCI with a V86 monitor in front at INIT, the emulator's BIOS did not
read the USB disk it had numbered, so the driver gave no INT 13h service
for that disk's letter; the driver's own letter served the stick. The
same was read under JEMM386 without WINAUDIO and without these changes
(3 of 3), and was not seen with the BIOS's system management mode left on
(2 of 2). It is taken as the emulator BIOS's limit.

Windows 3.1 in 386 enhanced mode (MS-DOS 6.22, UHCI, `/WINVXD:31`, both
installed, the USB sound not used), single readings of one build of the
driver, its `RDCUENH.386` and mouse driver from the same build: in both
loading orders Windows started, the USB mouse and keyboard worked inside
it, a file was copied from the USB disk inside it with equal SHA-256,
WINAUDIO played Windows' start sound, Windows ended and the keyboard worked
in DOS again. The same without WINAUDIO gave the same readings. After Windows the
driver does not serve the disk under the letter the BIOS had given it (the
roadmap's question 409): that letter answered "not ready" and the disk had
a letter of the driver's own, which was not read. In standard mode, in both
loading orders, the mouse, keyboard, copy, sound and exit passed, and the
BIOS's letter was read in DOS afterwards. A `RDCUENH.386` of another
build than `RDCUDOS.SYS` declines the hand-over, and USB is then dead in
Windows.
