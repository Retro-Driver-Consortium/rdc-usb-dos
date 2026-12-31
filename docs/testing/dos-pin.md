# DOS core pin adoptions

## Core 0.2.7.0 at contract 0.51, function drivers 0.2.4.0

| Dependency | Commit |
| --- | --- |
| rdc-usb-core (main, 0.2.7.0, contract 0.51) | `ab0877b0b7f7fbc1d6bc427bc82669e53bcb8aa2` |
| rdc-usb-function-drivers (main, 0.2.4.0) | `83db611a54bd160e4b14c36ecee82da6d407c5e7` |

### What changes in DOS

- **EHCI, a sound device behind a USB 2.0 hub** (core records 0126, 0129 and
  0130): playback, its feedback endpoint and a recording find a place beside each
  other and beside keyboards and mice of the same hub. Before, a keyboard there
  refused the playback. The interrupt pipes of one
  period behind a hub stand in the list in the order of their start-splits, with
  sound or without.
- **EHCI, a cancel of a sound pipe** waits its two frames only when it took a
  descriptor off the schedule (0128).
- **EHCI, the start** (core record 0040, section 5.1): the schedules' memory is
  made before the controller's reset, not after it. `CONFIGFLAG`, which takes the
  ports from the companion controllers, is written with the run bit, before the
  wait for the run and not after it. This host states bounded segments, so the
  core stalls for no reset with the lock held: a reset not over at the first look
  is waited for outside it, as before. The hand-off from the BIOS comes before all
  of this and is unchanged. A start that fails after it took the ports gives them
  back.
- **A device's address** (0127) is in `RDCU_FN_USBTREE`'s node and the USB Tree
  shows it. An xHCI's is read from its device context, with no command.
- **One setting more**, `RdcUsbIsoBeforeInterrupt`, table version 7, thirteen
  entries. It is a key of `RDCUSBD.INI` with no switch, and absent without the key.
  The hand-over to Windows' enhanced mode carries it, with the `/NOEHCI` exclusion:
  its tables have 2,544 bytes and layout 21.
- **Function drivers:** a HID transfer that ends for want of memory pauses as one
  refused so, and does not count as the device's error. The changes to the storage
  core belong to commands a host times itself, which DOS and the enhanced mode
  driver do not do: nothing changes there. The rest of 0.2.4.0 is for Windows.

## DOS release 1's function drivers

| Dependency | Commit |
| --- | --- |
| rdc-usb-core (main, 0.2.5.0, contract 0.48) | `b33af5ffa1576ed507727e0777f7ad803eec5ad1` |
| rdc-usb-function-drivers (main) | `794c9f3dd88abeaecf84aa40c0bced7cd1b793f2` |

The function drivers' commit is one squash commit on that repository's main.
Its tree is that of the development head the release was built and checked
against, so no source file differs.

## A failed allocation refuses a device (contract 0.48)

| Dependency | Commit |
| --- | --- |
| rdc-usb-core (main, 0.2.5.0, contract 0.48) | `b33af5ffa1576ed507727e0777f7ad803eec5ad1` |
| rdc-usb-function-drivers | `0b8c87f3f72719f11067db201426b12fc4b749a9` |

### DOS changes

- Core record 0122: a pipe or endpoint 0 that cannot be opened for want of
  memory gives back the DMA pages that its attempt added, where the
  controller can no longer write to them; a device whose reset finds no
  memory is dropped; an xHCI pipe has a node of its own for the step that
  takes a transfer off its ring, and an isochronous start with no scratch
  page is refused. No file of this repository changes for them.
- A HID poll that cannot be submitted for want of memory is tried again
  after a second and logs once a try, where it was tried every 10 ms.
- An xHCI pipe takes 128 bytes of heap more, for that node: the camera
  planner's figure is 75,088 (`RDCU_CAM_XHCI_HEAP`), each xHCI row of the
  camera model's least heap is 128 bytes higher, and `poolsplit.py` has a
  48 kHz stream on an xHCI beside the sizing configuration fit from
  `/POOL:4080`, where it took `/POOL:4072`.
- Checked on the build host by the core's, the class drivers' and this
  repository's host tests. No guest reading at this pin.

## Core 0.2.4.0 at contract 0.48

| Dependency | Commit |
| --- | --- |
| rdc-usb-core (main, 0.2.4.0, contract 0.48) | `8d7555c502dd003d9e4a759c07da0b2c3f358c55` |
| rdc-usb-function-drivers | `fe22b2bc6de239b234f93141bdf70fa9913afc4a` |

### DOS changes

- An xHCI pipe at an interval of 125 us is granted up to 1,024 isochronous
  packets, 128 ms, where the cap for two TRBs a packet was 510; at a longer interval it stays at
  most 512, 510 where a packet takes two TRBs (`hcdCfgIsoDeepGrant`). A pipe
  granted the full 1,024 packets of two TRBs holds 32 transfer records and a
  ring of 10 pages with the pad, and takes 74,960 bytes of heap, where the
  camera planner allowed 73,728.
- The camera planner's figures follow (`src/common/rdcucamp.h`,
  `RDCU_CAM_XHCI_MOST` and `RDCU_CAM_XHCI_HEAP`), so a camera's isochronous
  modes at 125 us on xHCI are listed as offered. Each xHCI row of the camera
  model's least heap is 1,232 bytes higher.
- `poolsplit.py` at this pin: 125 us sound at 48 and 96 kHz and a 320 by 240
  camera on xHCI fit at the default pool, where the grant refused them; 192
  kHz 16-bit 125 us sound on xHCI is refused for the service lateness, as on
  EHCI, and no longer for the grant; and a 48 kHz stream on an xHCI fits
  beside the whole sizing configuration from `/POOL:4072`, where it took
  `/POOL:4180`. The start of that configuration takes 1,477,632 bytes of
  heap and 391 DMA pages, at most 484, as before.
- No guest reading of an xHCI grant of more than 510 packets is taken on
  DOS.

## Core 0.2.2.0 at contract 0.47 (core task 4.18)

| Dependency | Commit |
| --- | --- |
| rdc-usb-core (0.2.2.0 branch, contract 0.47) | `1703a4110457973cce7dae7ecc31ec81e2c1af5c` |
| rdc-usb-function-drivers | `d729143d40d0e2d4bdd9d5700847bc4fc02f3de4` |

### DOS changes

- DOS start and the enhanced-mode VxD use twelve indexed settings with table
  version 6 (rdc-usb-core record 0121, sections 8 and 9). Entries 10,
  `RdcUsbXhciPacketAlign`, and 11, `RdcUsbXhciDoorbellReadback`, are found
  with the value of the settings-file key or of `/XPALIGN:n` and `/XDBREAD:n`,
  passed unchanged, and absent at the core's default 1 otherwise. The core
  judges the value: 0 off, 1 on for the Renesas uPD720201 and uPD720202 only,
  2 on every xHCI controller, and a value above 2 read as 1 and logged.
- Before Phase 7, the layout 4 handover has 1,844 bytes and the result starts at offset
  1,712. `RDHO_VERSION` stays 4: the offer's size tells the twelve-row layout
  from the eight-, nine- and ten-row ones, as it did for nine and ten rows.
  Both entries are xHCI-only rows of `rdho_setting_state`.
- The shell reads the two switches in `parse_cmdline` (design record 0050,
  "xHCI packet alignment and doorbell read-back"). Its pass-1 key table
  leaves out the `RdcUsb` prefix, and the loader's messages share the
  driver's name through `ldr_print`, so that the INI workspace and the INIT
  room's floor (2,720 bytes at two ports) hold with the larger offer in every
  image.
- `poolsplit.py` at this pin: the start of the configuration the default
  pool is sized by takes 1,477,632 bytes of heap, 93 KB under the default
  pool's, and a 48 kHz stream on one of its xHCI fits beside all of it from
  `/POOL:4180`. At the contract 0.46 pin the figures were 1,476,352 bytes
  and `/POOL:4172` (below).

### Images at the pin

Built on the build host with Open Watcom 2 and NASM, the shipping
interface profile:

| Image | Bytes |
| --- | --- |
| `RDCUDOS.SYS` | 60,048 |
| `test/RDCUDOS.SYS` | 60,048 |
| `test/RDCUDOSF.SYS` | 60,112 |
| `RDCUCORE.BIN` | 1,275,520 (1,446,800 with BSS and stack; 1,432 KB with the paging tables, 6,760 KB left in the window) |
| `test/RDCUCORE.BIN` | 1,277,472 (1,449,200 with BSS and stack; 1,432 KB with the paging tables, 6,760 KB left in the window) |

The shell's INIT room is 5,488 bytes in `RDCUDOS.SYS` and 5,424 bytes in
`RDCUDOSF.SYS` at two ports (3,680 and 3,616 at four; record 0002, section 4.50); the INI workspace leaves 8 bytes beyond the serial
code's backup (44 before this adoption). `RDCUW30.386` and `RDCUENH.386` are
30,351 bytes each. The two settings were read in QEMU on MS-DOS 6.22 and
FreeDOS 1.4 ([readings](dos-host-settings-file.md#readings)); the enhanced-mode
images were not read in a guest.

## Function-driver 0.2.1.0 adoption

| Dependency | Commit |
| --- | --- |
| rdc-usb-core (0.2.2.0 branch, contract 0.46) | `a4db21a3eb516440c84829f0772ff85132e8b7e9` |
| rdc-usb-function-drivers (0.2.1.0 branch) | `fe22b2bc6de239b234f93141bdf70fa9913afc4a` |

The class pin moves from `d729143d40d0e2d4bdd9d5700847bc4fc02f3de4`;
the core pin stays. What the move carries, the change to the adapter and
the DOS side of that repository's I1 are in
[design record 0002, section 4.51](../design/0002-dos-driver.md).
The pin is the 0.2.1.0 head, one commit above
`ceeecfa675e8d84f7378f380d87c5aa3c934120a`, at which the readings below
were first made. Between the two, `git diff --name-only` names
`src/basic/storage/rdcumsnp.c` alone among the source files: the NT
storage side, which no DOS build compiles. Every header and source the
DOS builds compile is the same at both.

### Host readings

Single host readings of the changed tree before commit, with the class
tree taken from the pinned commit by `git archive` and checked by
`scripts/rdcu-package.py --verify class`:

- `tests/adapt/rdcuclcd.c` passed 550 checks with MSVC 6.0 and Open
  Watcom 2, the two new cases of record 0002, section 4.51 among them.
  Each of their five altered copies (`ad-reset-beneath`,
  `ad-beneath-pipe-reset`, `ad-beneath-submit`,
  `ad-beneath-select-claims`, `ad-beneath-kept`) built and failed its
  named check with both compilers, the only failure the runner takes for
  them.
- `sermodel` passed 1,862 checks with the one-packet reads, and the
  class's serial vectors (`rdcusrtv`) 202,016.
- `hidhostmodel` passed 49 checks, `ctmodel` at interface 0.13 1,062.
- Both `RDCUCORE.BIN` images linked with no unresolved name. The release
  image is 1,274,048 bytes, 1,445,264 with its BSS and stack, 1,428 KB
  with the paging tables, leaving 6,764 KB in the window; the test image
  1,276,000, 1,447,664 and 1,432 KB, leaving 6,760 KB. Both fit with the
  default pool and with `RDCU_POOL_MAX`, 6,720 KB. These are targeted
  links, not the full build.

### Owed

The full build and its altered copies at the commit carrying this
record, with the image hashes, and the serial guest legs with
one-packet reads.

## Core 0.2.2.0 adoption

| Dependency | Commit |
| --- | --- |
| rdc-usb-core (0.2.2.0 branch, contract 0.46) | `a4db21a3eb516440c84829f0772ff85132e8b7e9` |
| rdc-usb-function-drivers | `d729143d40d0e2d4bdd9d5700847bc4fc02f3de4` |

The core's 0.2.2.0 branch was rebased after this adoption was first made. The earlier pin `70ff46a01fac275f395dfb53722a66fc8733f1dd` is the rebased commit `9897e8e0f5902560fee45bf2678d8037bc738881`, with the same tree (`6c632bf1`). The pin is the branch head `a4db21a3eb516440c84829f0772ff85132e8b7e9`, two commits of documents above it (roadmap task 4.18 and issue 06): `src/`, `scripts/dos-core-units.txt` and every file the DOS build reads are those of `9897e8e0`. Core task 4.18 will move the pin again when it is merged.

### DOS changes

- DOS start and the enhanced-mode VxD use ten indexed settings with table
  version 5. DOS supplies entry 8, `RdcUsbXhciExtendedTbc`, absent with
  value 0, and entry 9, `RdcUsbIsoQueueMs`, found with the DOS INI value (default 320 ms).
  The layout 4 handover has 1,820 bytes and the result starts at offset
  1,688. Its package identity carries the new core pin.
- The pinned common source scope includes `src/common/rdcustart.h`.
  The shared start validation checks the contract, table version and indexed
  rows before starting a controller. The pin verifier checks the entire
  source scope, including new headers under it.
- The DOS class adapter checks the core's granted packet count at pipe
  open and bounds each submission by the client's count. DOS leaves the
  xHCI staging service unavailable and uses device-addressed buffers.
- `tests/dos-host/poolsplit.py` reads the sizes of the cores' structures,
  rings, event segment and page reserve from the pinned sources at every
  run (`poolsizes.c` and the cores' `#define` lines) and places the real
  blocks by the page allocator's rule. The readings are below.
- `/POOL:n`'s most goes from 6,784 KB to 6,720 KB, the largest step of
  64 KB the image at this pin leaves in the 8 MB window
  ([the image's size](dos-audio-size.md)).

### Behavior at the pin

- `RdcUsbIsoQueueMs` asks for 320 ms by default of queue capacity per
  isochronous pipe. The setting is a target the core clamps (core design
  record 0063, sections 15 and 16). Clients use the reported grant. Each
  figure is for one pipe alone on its controller:
  - xHCI asks for an event segment of 64 KB at the start, then 32 KB, then
    starts with its usual queues and logs it. A full-speed 1 ms pipe gets
    328 packets, a high-speed 125 us pipe 510, 63 ms. With the 32 KB
    segment, or with several pipes, a later one can get fewer. A pipe never
    gets fewer than at setting zero for the same memory left.
  - OHCI gives a full-speed pipe 328 packets. It asks for that ring alone:
    where the pool holds the 63 packets of setting zero but not these, the
    open is refused.
  - EHCI gives a high-speed 125 us pipe 2,048 packets, 256 ms, where the
    pool holds the ring's 64 pages and 50 more for the pipes opened after
    it, and otherwise 128 packets. High-speed feedback pipes and the pipes
    of full-speed devices behind a hub keep 128.
  - UHCI keeps its 512 packets.
- An EHCI open that takes a deep ring takes the 50 pages one at a time
  and gives them back, so the driver's DMA page high-water mark counts
  them. When they are not there the log shows one line of the page
  allocator, "no pages left", and the pipe opens with the usual ring.
- The DOS admission now holds the class engine's queue to the data pipe's
  grant: a queue that does not fit is refused, and the room to grow is cut
  to what fits. Before, a plan whose room to grow passed the grant was
  refused, as 44.1 kHz stereo in 180-byte packets was on OHCI and xHCI (21
  transfers of 16 packets against 328).
- The class engine plans a high-speed 125 us stream at 32 transfers of 32
  packets, 128 ms, where its packets and the bridge's ring allow it. EHCI's
  deep ring holds that, and its usual ring holds 4 transfers. xHCI's grant
  of 510 holds 15 transfers, 60 ms, shorter than the 93 ms service
  estimate the admission keeps: DOS refuses the start with one "queue
  growth" line. A 192 kHz 16-bit stereo stream in 100-byte packets is
  planned at 19 transfers, 76 ms: 608 packets, past xHCI's grant, and on
  EHCI refused against the 93 ms estimate until completions measure a
  shorter lateness. `tests/dos-host/audclass.c` reads the admission on these
  figures; the plans are the engine's arithmetic, read again by
  `poolsplit.py`'s own check of them.
- A poll during a cancel no longer reports the cancelled transfer as
  finished on EHCI, UHCI and OHCI (core design record 0120).
- UHCI interrupt reads longer than the eight-TD pool run in successive
  parts, within the controller's transfer ceiling. A transfer that needs
  several parts owns the pipe across them, and completion still advances
  one packet per scheduled visit. A short packet may end the read early
  (core task 3.40).
- For the X570 Set TR Dequeue refusal, the xHCI core tracks doorbells since
  the last Stop, including when a context still reads Stopped. It performs
  bounded re-stop and retry on Context State Error, and a persistent refusal
  cycles the affected presented non-hub device alone. DOS sees it leave
  and return through the existing callbacks while unrelated devices stay
  on the running controller. The strict refusal record is cleared on
  reinitialization.
  See core design record 0118.
- The upstream `docs/testing/dos-pin.md` at this commit records 0.2.0.0.
  The 0.2.2.0 host requirements above come from core records 0063, 0118
  and 0120 and the pinned header and build inputs. The older qualification below
  applies to its recorded pins.

### Host readings

- The DOS contract model passed 840 checks with the public interface
  disabled and 1,015 with it enabled. The shell API model passed 832
  checks against the assembled shell. The INIT handover model checked
  ten settings, the result offset and both enhanced-mode broadcasts.
- The UHCI DOS and class model completed a 72-byte interrupt request on
  the ninth visit. Both altered copies were rejected, covering the
  oversized-request error and the successful short packet's byte count.
- The VxD model accepted the assembled DOS declarations for both target
  versions. The VxD suite rejected all 255 altered copies.
- `poolsplit.py` at 320 ms, its placement rule read against `rdcuos.c`
  compiled for the host on 1,500 random pools and 47,710 blocks, 0
  differences. It works out the engine's plan for each sound format, holds
  it to the grant and to the lateness allowed for, and places the engine's
  record and buffer, then for each pipe the adapter's record and slot
  table, its slots' bounce buffers at their own boundaries, the core's
  ring and the EHCI reserve in that order (on xHCI both pipes' rings, and
  a camera's on every controller, come first, made when the alternate is
  selected), the
  feedback pipe served every 1 ms, then the cores' request for each transfer, at every place of the pool in a 64 KB
  window, and also with the 2 GB line at every sixteenth page. It tries
  every size in steps of 4 KB, the step of `/POOL:n`, from the most down, and gives the smallest from which every
  larger size fits: a smaller pool can place its blocks luckier than a
  larger one, so some smaller sizes may fit too. The rings in
  the cores' pool are counted by its size classes as if no block of the
  class were free, the most they can take, and their records at the sizes
  of the cores' own types, built from their sources. Each row's result is
  held to the table below, which follows the pin in use (0.2.4.0 above; its
  xHCI rows differ from what this pin gave): a change in a core or in the
  driver that moves one stops the build until this record follows. The start of the configuration the default pool is sized
  by (two xHCI among eight controllers, thirteen devices), with both event
  segments, takes 391 DMA pages and at most 484 wherever the pool lies, of
  the default pool's 576, and 1,476,352 bytes of heap, 94 KB under the
  default pool's. A 48 kHz stream on one of its xHCI does not fit beside
  all of it at the default. It does from `/POOL:4172`.

  The table counts from the default pool up: sound and cameras have it
  unless /POOL:n says less. The smaller pools, down to 1,536 KB, are for a PC
  with both left out (record 0055, section 5), and the model holds 1,536 KB
  to the start with no xHCI and 2,560 KB to the start with one.

  | On a PC with one controller and a stick | Smallest pool |
  | --- | --- |
  | Full-speed sound at 16, 44.1 or 48 kHz, or at 96 kHz 24-bit, on UHCI, OHCI, EHCI or xHCI | 3,840 KB, the default |
  | 125 us sound at 48 or 96 kHz on EHCI | 3,840 KB, the default |
  | 125 us sound at 48 or 96 kHz on xHCI | 3,840 KB, the default |
  | 125 us sound, then a 320 by 240 camera, on EHCI | 4,152 KB |
  | A 320 by 240 camera, on EHCI | 3,840 KB, the default |
  | A 640 by 480 Motion-JPEG camera, on EHCI | 5,940 KB |
  | A 320 by 240 camera, then full-speed sound, on EHCI | 5,280 KB |
  | A 320 by 240 camera, then 125 us sound, on EHCI | 5,592 KB |
  | A 320 by 240 camera on xHCI | 3,840 KB, the default |
  | A 640 by 480 YUY2 camera alone, on EHCI | none: 7,188 KB in buffers alone |

  The idle figures of an xHCI were read before its 64 KB event segment,
  which the model adds. These are results of the model's inputs (the
  sizes read from the sources, the idle readings and the estimates it
  names), not readings. The camera rows take the plans of record 0036. The
  video core keeps a buffer for each transfer beside the adapter's own, so
  a camera's transfers count twice. The YUY2 640 by 480 row is the 112 ms
  queue that mode would need, which the planner refuses. The model also
  fails where the planner's own figures for a controller core's pipe
  (`rdcucamp.h`) fall below the pinned cores', or its figures for EHCI's
  ring differ from them.
- 320 ms stays the default. At 160 ms the grant of 168 packets holds 10
  transfers of 16 packets, so a 48 kHz stream on OHCI and xHCI keeps no
  room to grow, and the camera rows would change by at most 200 KB.
- The guest judge expects the 72-byte interrupt read to complete on every
  controller.
- Open Watcom ran the pinned core's OHCI contract, xHCI adapter, pipe
  and isochronous models, and the xHCI stop-fence and ERDP models.
  All six exited 0.

### Guest readings owed

Read the queue grants, resource fallback, playback and capture continuity,
and the X570 recovery and unaffected devices. Repeat the Windows 3.x
handover on the current pin. Host fixture results do not record guest timing.

## Core 0.2.0.0 adoption (contract 0.43)

### Pins

| Item | Value |
|---|---|
| rdc-usb-core (0.2.0.0, contract 0.43) | `0b0a0fefec868ff55628358713537f5be487e31e` |
| Pin release | release 0.2.0.0 (rdc-usb-core's main commit) |
| rdc-usb-function-drivers | `29197a025e7df57632920facd8128fc084bcadb1` |
| DOS source for this adoption | The rdc-usb-dos commit carrying this record. |

The main commit has the tree of `eabbb3e91d0b9d29af677c0b49ce86ea9c624174` with
the roadmap ticks. Core record 0116, section 5, calls for a qualification
statement from one named run at the pin commit covering core tasks 4.12,
4.14, 8.5, 8.4 and 3.39. The pinned core's `docs/testing/dos-pin.md`
contains the template. DOS adoption can merge into the integration
branch. The qualification statement of rdc-usb-core is its `docs/testing/dos-pin.md`
on the 0.2.1.0 branch (commit e5da1c75), checked there with
`scripts/vxd-pin-report.py --check --require-tag` against release 0.2.0.0.

### DOS changes

- `start_one` in `src/dos/rdcuhcc.c` sets `RDCU_CAP_SEGMENT_BOUNDED` on
  every controller. The compile guard requires contract 0.43 or later.
- The Windows 3.x VxD build expects contract 0.43. It renames the host's
  pool block type to `RDCU_VPOOL_BLOCK` and supplies the executor's two
  scrub hooks in `src/vxd/rdcuvpol.c`. The pool zeroes pages on allocation
  and has no deferred scrub work.
- Design record 0010, section 6.3, records that `max_phys_page` bounds
  the supplied DMA range in the split-pool path. The VMM heap gets no
  physical-page limit. The DOS value is `0FFFFFh`.

### Behavior at the pin

- **Start waits.** With the capability set, the first unsettled read
  calls the DOS sleep service with no core stall budget (core record
  0116, section 3.1). On the work stack, `rdcu_wait_until` in
  `src/dos/rdcuos.c` stalls in 50 us steps and parks only once the
  current invocation's per-call budget runs out. `RdcuSvcSleep` in
  `src/dos/rdcusvc.c` rounds a nonzero sleep up by one clock step.
  OHCI's HCR wait stays a core stall poll capped at 100 us.
- **xHCI common-buffer zeroing.** With `RDCU_CAP_SEGMENT_BOUNDED`,
  `xhciZeroCommonBuffer` in `src/xhci/xhci_init.c` zeroes the buffer in
  four-page pieces with a 1 ms sleep between pieces. DOS does not set
  `RDCU_CAP_DMA_ZEROED`, so the explicit zero always runs. The DOS sleep
  stalls within the 2 ms per-call budget, then parks until the next timer
  entry. The scratchpad area alone can span about 256 pieces at the
  1,023-page maximum. When a start runs from INT 08h while a program is
  running, each park can take about 55 ms and zeroing can take seconds.
  The earlier start zeroed the buffer in one pass.
- **UHCI unlink.** The core uses `HsSleepWhole(2)` for the unlink wait
  (`src/uhci/hcuhci.c`). If the sleep is cancelled, the helper in
  `src/include/usbhsvc.h` stalls for the full 2 ms.
- **EHCI error length.** For bulk and interrupt transfers the core counts
  bytes moved by the failing qTD. For control it counts only the bytes
  from earlier qTDs (`src/ehci/hcehci.c`, core record 0117, section 6.3).
  The DOS generic layer treats an actual length above the request as I/O
  error and publishes a byte count only for OK or BUSY. The class adapter
  clamps the count to the segment.
- **UHCI interrupt reads.** UHCI reads at most one packet per scheduled
  visit. NAKs and retries can take additional visits. A short packet can
  end the read early. The pinned UHCI core limits an interrupt transfer to
  eight packets (`UhciSubmit`, `src/uhci/hcuhci.c`). With 8-byte packets,
  a 72-byte read gets `USB_ERR_PARAM`, which DOS reports as BADARG. This
  is a known limit of the pinned core, to be reversed at the next pin.
  See the request in record 0010, section 20.5.
- **Queued transfers.** UHCI, OHCI and EHCI now report `QueueOk` as xHCI
  does. As a conservative DOS READQ policy, a core I/O error on an
  accepted read halts any pipe with `QueueOk` true, even with only one
  accepted read. Core record 0117, rule Q3, describes the motivating case:
  a UHCI, OHCI or EHCI hardware error or stall keeps queued successors
  stopped until the hardware queue empties or a whole-pipe cancel or
  reset runs. `QueueOk` indicates queue support. A core I/O error can
  also occur before hardware submission. The I/O halt path excludes
  pipes with `QueueOk` false, kept notices and submit refusals. At
  admission, BUSY takes precedence over the saved halt status while the
  pipe is draining active work or is kept. Otherwise, an eligible new
  read receives the saved status until RESETEP succeeds
  (`src/common/rdcuxfer.c`). A fresh submit refused BUSY has no callback and is
  retried while eligible. BUSY delivered by a callback for an accepted
  request is terminal and is never retried. Cancel-one on a queued pipe
  ends one request. If EHCI cannot prove the unlink, it ends every
  transfer on the pipe as aborted, with transfers on client pages
  subject to the retention rule (core record 0117, section 6.4). The
  class adapters submit one transfer at a time per non-isochronous pipe.

### Host cases and guest checks

- `tests/dos-host/uhcixfer.c` runs the pinned UHCI core on the core's fake
  host through the DOS READQ layer and the class adapter: a 64-byte interrupt
  read takes eight visits, a 72-byte read is refused (`USB_ERR_PARAM`, then
  `RDCU_E_BADARG`) and a short packet ends a read early.
- `tests/dos-host/xfermodel.c` and `tests/dos-host/xferalter.py` cover
  queued I/O and STALL halts, I/O failure with `QueueOk` false, BUSY
  before and after acceptance, and single cancellation and its pipe-wide
  exception. Cases in `tests/dos-host/xfermodel.c` cover the I/O error
  halt, retirement of software-only reads on a kept pipe, and the status
  rules for a halted pipe after drain and for reset admission on a kept
  pipe.
- `tests/adapt/rdcuclcd.c` checks the failed part's byte count and IN copy,
  including the overcount covered by the `part-actual-unclamped` altered copy.
- The I/O halt cases in `tests/dos-host/xfermodel.c` check that a
  single-transfer XFER completion with I/O error leaves a queue-capable
  pipe usable, a READQ I/O completion halts it even when only one read
  was accepted, a failed RESETEP preserves the halt, and an I/O submit
  refusal leaves the pipe usable. `tests/adapt/rdcuclcd.c` also checks a
  failed part whose actual length equals the part length and verifies
  that the adapter does not submit the next part.
- `tests/dos-host/ctmodel.c` checks the segment-bounded start bit.
  `tests/dos-host/ctalter.py` removes it in an altered copy.
- The guest leg `tests/dos-host/xferrun.py` requires a benchmark peak
  depth of at least two. Interface 0.9 requires the queued-read and
  benchmark cases to run.

### Owed readings

The interrupt fixture is `usb-xfertest`: `dev-xfertest.c` of the usb-xfertest
fixture commit f8e9f3d6 on QEMU 11.1.2, changed as below (SHA-256
`62218976a6f41dfb5b1191ce8f75e61df0ca9985862cef2718915585d7019041`).
A zero-length request answers nothing and leaves the counter unchanged.
The modified interrupt IN endpoint answers requests longer than 8 bytes
with consecutive 8-byte reports, up to 512 bytes per request.
Each report carries an incrementing counter followed by four zero bytes.

### Guest readings at the pin

Emulator readings on MS-DOS 6.22 and FreeDOS 1.4, each once, at the build whose driver
is core 0b0a0fef.

| Reading | Result |
|---|---|
| `xferrun.py` on `piix3-usb-uhci`, `pci-ohci`, `usb-ehci` and `qemu-xhci` | Pass on both systems. The queued benchmark reached peak depth 8 on each. A 16-byte and a 64-byte interrupt read pass. A 72-byte read returns BADARG on UHCI, the known limit, and 72 bytes on the others. |
| APM stop and fresh start on the four controllers | Pass on both systems. |
| Cold start (`hostrun.py --part 4`) on UHCI, OHCI, EHCI, ICH9 and xHCI | Pass on both systems. |
| Task 1.5-R: parts 4, 5 and 6 and the DOS tool tree on `qemu-xhci`, `nec-usb-xhci` and `qemu-xhci` beside a UHCI; part 4 on `qemu-xhci` beside the ICH9 EHCI with its UHCI companions | Pass on both systems. |
| Task 1.5-R: start from a stick on the xHCI with drive 80h served | Every guest check passes on both systems. The host `fsck.fat -n` of the saved overlays passes (MS-DOS 6.22: 138 files, 1558 of 65318 clusters; FreeDOS 1.4: 1458 files, 3682 of 261557 clusters, with the free cluster count hint accepted on FreeDOS). |
| Task 1.5-R: measuring leg on MS-DOS 6.22, two xHCIs and `qemu-xhci` with SeaBIOS | Pass: no allocation refused, work stack 5,608 of 16,384 bytes, longest poll 2,977 us. The log gives the current DMA page use, not a high-water mark. |
| Windows 3.1 and 3.0 enhanced mode (the integrated VxDs) on MS-DOS 6.22 | Windows 3.1 passes on UHCI, OHCI, EHCI and xHCI. Windows 3.0 passes on UHCI, OHCI and EHCI. On xHCI Windows 3.0 stopped after the 1605h stop: the DOS prompt came back without Program Manager and without a 1606h line in the driver's log; the previous pin (core cad2e732 at the same DOS tree) stopped the same way. It is not caused by this pin or by the driver: [dos-w3-xhci.md](dos-w3-xhci.md) and issue 0020 show the same stop with no DOS driver loaded, observed with a USB keyboard on the xHCI when the emulator's firmware starts; the rig now attaches it later, and the reading is task 7.11-R. |

Owed:

| Guest | Reading owed |
|---|---|
| DOS on UHCI | Cancel one transfer on a nonempty queue. Read the 2 ms unlink wait, verify that the remaining transfers continue in order, and interrupt the sleep in a separate run to verify the full 2 ms stall fallback before descriptor repair. |
| DOS on UHCI | A 64-byte HID report over an 8-byte interrupt IN endpoint through the class adapter with a HID fixture. The adapter segments by MaxTransfer and SgMax, so the core's eight-TD periodic limit still applies to each submitted part. |
| xHCI cold start | The elapsed start time and park count with the controller's scratchpad count. |
| Windows 3.x enhanced mode on FreeDOS, and any 486 processor leg | Not run. |

### Required build checks

- Text, settings and switches (`check-text.py`, `check-settings.py` and
  `check-switches.py`).
- `ctmodel` with `ctalter`, `ctlink`, `ctpipes`, and `xfermodel` with
  `xferalter`.
- The `ctadapt` and `ctglue` suites.
- The Phase 7 build and its altered copies.
