# 0036: Cameras in DOS and in Windows 3.x real and standard mode

**Status: proposed.** Roadmap tasks 9.1 to 9.4, Phase 9, for the first release: the DOS driver, the DOS tool, and the camera program on Windows 3.0 in real and standard mode and Windows 3.1 in standard mode. The 386 enhanced mode part comes with Phase 7 (question 1173; section 7). The first release waits for Phase 7. Its questions are the roadmap's 838 to 842, each decided under the maintainers' standing instruction (the words as at question 480), the recommended option taken, not the maintainers' own choice; an independent review checks them. Its steps C1 to C5 are not built by it; step C6 is (section 6). Section 11 plans the remaining work with questions 1032 to 1034, decided under the standing instruction, an independent review agreeing. The file name `RDCUCAM.EXE` and the section `[RdcUsbCam]` are record 0001's, decided by question 11, and checked against rdc-usb-windows's `docs/names-to-avoid.md` (its prohibited output name `RDCU.EXE` and its `RDC` context names; no `rdcu` name on the install media it lists): no collision. The names and user-visible strings added here are drafts except where a decision settles them, including the viewer name in section 11.9.

**Its number.** 0036 and questions 838 to 842 were set aside for this record; no record numbered 0036 is on `dev`.

**Rests on:** D3, D23 and D28 (WINUSB's code on the author's grant, its front ends and tools from its code), D6 and D25 (names), D8 (thin front ends), D16 (cameras in DOS through a programming interface); questions 31, 48, 206, 207 and 209 (the pool: from the measured budget, 1,536 KB by default, no pool below the default, at most the build's RDCU_POOL_MAX, 3,392 KB), 114, 117 and 221 (the interface's values, `RDCUWAPI.COM`, arrays whole); records 0002 (sections 2 and 4.26, the pool), 0007 (the interface, which reserves `0060h`-`0064h` for cameras), 0012 (the DOS tool) and 0035 (sound: the isochronous timing of its section 4, which a camera's stream shares).

## What was read

WINUSB 1.4-pre, each file by its SHA-256 (nothing copied into this record):

| File | SHA-256 | Read |
|---|---|---|
| `src/inc/winapi.h` | `28db0eb19e2bf4cb089ca10a32725788eddf7e0dd5b628b8870965f6605bf870` | 584-592 (the codes), 743-768 (the structures) |
| `src/core/uvc.c` (588 lines) | `620ff88afe03b44034c4977f587ffacc160280fab6f85bae2dceea18946c4731` | whole |
| `src/dos/winstor.asm` | `277f5414891a80828c2f5430ae0524eff49812cc96e7d9c799bc9e37f302cf9b` | 6780-6784 (`CORE_POOL`) |
| `src/core/usb.c` | `5c6b6aba47a596c7fc3b078a0c3e2af3e218f26d79d6a00df552ca4378ecc879` | 555-591 (`usb_iso_start`) |
| `src/tools/wininfo.c` (482) | `a4f8e8e43070da4fbb11eb0b264df4b8aff9ad0e42072ea2817ae3d5c5ca05aa` | 190-268 (`cameras`, the usage line) |
| `src/win/wincam.c` (1,553) | `e6535b8fad94543d4742aee381d266d7fae98b3dcc11f26f4d1ebd9142110303` | 1-45 |

rdc-usb-class-drivers at `dev` `3f08fa8`: its roadmap's task 8.1 and questions 10, 210 and 212 (the video core's base is WINUSB 1.4-pre's `usbvideo.c`, with `uvc.c`'s two probe changes carried in); `src/class` holds no video core yet. This repository at `77d9b92`: `src/dos/rdcuos.c` 27-200 (the pool's heap and pages), record 0002, section 4.26. Not read: `wincam.c` beyond its head, `camjpeg.c` (lane `wt/camjpeg`'s), `usbvideo.c`. Nothing was run.

## 1. What WINUSB has: the measure of parity

The roadmap's rows: UVC 1.0 to 1.5, YUY2, NV12 and Motion-JPEG over isochronous and bulk endpoints; the camera program (live picture, photo, video, command line); a frame fetched by a DOS program and saved by the DOS tool; from 1.4-pre, the camera's defaults and shorter forms of the probe tried and its full name shown.

- **The calls** (`winapi.h` 584-592): `0060h` `WINF_CAM_DEVS` (`struct wincamdev`, 70 packed bytes: id, modes, gone, active, the USB device, the name), `0061h` `MODES` (`struct wincammode`, 16 bytes: format, frame, type, the size, the interval in 100 ns, the largest frame, 0 where too large for the driver), `0062h` `START` (a mode), `0063h` `STOP`, `0064h` `FRAME` (`arg1` an offset: 0 takes the newest frame, a 16-byte `struct winframe` then its data; later offsets continue it; `WINE_BUSY` when no new frame is there).
  The WINUSB 1.4-pre header's 72-byte comment is stale for this layout.
  Its pack(1) and the listed fields give 4 + 2 + 64 = 70 bytes.
- **The frames** (`uvc.c` 7-11, 230-298, 415-494): at most four cameras, 32 modes each, the largest frame kept 640 by 480 by 2 bytes (614,400; `MAXFRAME`); two frame buffers a camera, one filled, one complete for the reader, a hold while a reader copies, a frame finished while held dropped; a Motion-JPEG frame taken only with its start and end marks. Each start allocates the two buffers (`kmalloc`, 430-431) and each stop frees them (`cam_stop`, 393-413).
- **The stream** (`uvc.c` 442-460; `usb.c` 555-591): the smallest isochronous alternate that carries the camera's payload, its stream kept 150 ms ahead ("video is not latency sensitive"), up to 2 MB of packet buffers, fewer when memory is short; or two bulk transfers of up to 64 KB each.
- **The pool** (`winstor.asm` 6780-6784): WINUSB's USB package has a pool of 3,584 KB, "camera frames and their isochronous buffers (core window: 4 MB)"; its other packages 1,536 KB.
- **The DOS tool** (`wininfo.c` 190-256): `/C` lists the cameras and their modes; `/C mode file` starts the first camera, takes one frame in pieces of its buffer (where the request for a frame's start answers busy, waiting a tick and asking again, giving up when its count passes 200, so after 201 waits; `wininfo.c` 229-233), writes the bytes as the camera sent them, and stops.
- **The camera program** (`wincam.c` 1-8): `WINCAM.EXE` on Windows 3.0 in real, standard and 386 enhanced mode and on Windows 3.1; live picture, photos as 24-bit BMP, videos as AVI; `/MODE n`, `/SNAP`, `/REC s`, `/QUIT`; the frames in pieces of up to 48 KB of conventional memory (26-31), asked every 40 ms (37).

### 1.1 What is wrong in it, and whether WINUSB 1.4-pre solved it

Read in the source of 1.4-pre's `uvc.c`, not run.

| | Defect or limit | Here |
|---|---|---|
| C1 | A reader that stops between its first and last piece (a DOS tool stopped by Ctrl+C) leaves the hold set; every later frame is then dropped (`frame_done`, 288-292), so the sequence does not move and every offset-0 request answers `WINE_BUSY` (560) until a start clears it (`cam_start`, 437) | Section 2: an offset-0 request releases a hold left before it |
| C2 | Each start allocates two frames and each stop frees them; on this host the pages are given out once and a freed run is taken again only at its own size (`rdcuos.c` 140-200), so starts in modes of different sizes would use the pool up | Section 4, question 840 |
| C3 | A frame written as sent: a YUY2 or NV12 frame is not a picture a program opens, where Phase 9's exit asks for one | Section 5, question 841 |

## 2. The calls (question 838)

| Code | Name (draft) | Here |
|---|---|---|
| `0060h` | `RDCU_FN_CAM_DEVS` | `struct rdcu_camdev`, 70 packed bytes; answered whole or `RDCU_E_SMALL` (question 221) |
| `0061h` | `RDCU_FN_CAM_MODES` | `struct rdcu_cammode`, WINUSB's 16 bytes; whole or `RDCU_E_SMALL`; `maxsize` 0 for a mode the pool cannot hold (section 3) |
| `0062h` | `RDCU_FN_CAM_START` | WINUSB's; `RDCU_E_SMALL` with a log line naming `/POOL:n` where the frames or the stream do not fit, and `RDCU_E_UNSUPPORTED` with the timing or the grant line where the bus or the queue cannot carry the stream |
| `0063h` | `RDCU_FN_CAM_STOP` | WINUSB's |
| `0064h` | `RDCU_FN_CAM_FRAME` | WINUSB's offsets and `struct rdcu_frame` (16 bytes); `RDCU_E_BUSY` when no new frame; and (C1) a request at offset 0 releases a hold an earlier reader left, so a reader that stopped part way does not stop the frames |

Errors and the gate as record 0035, section 2: `RDCU_E_AWAY` while Windows in 386 enhanced mode has the controllers, a camera streaming then stopped and shown gone. The codes keep WINUSB's values, passed through by `RDCUWAPI.COM` (question 117). The frames come from rdc-usb-class-drivers' video core (its task 8.1) through the DOS host's glue in `src/common`, which keeps WINUSB's two buffers and the hold; where that core's upward interface gives whole frames itself, the glue keeps only the hold. The interface's next minor at the build that adds them.

## 3. The pool (question 839)

WINUSB's USB package takes 3,584 KB for every user because of cameras. Here the pool is 1,536 KB by default, from 1,536 to 3,392 KB (`RDCU_POOL_MAX`) by `/POOL:n`, a quarter of it heap and the rest whole pages (record 0002, section 4.26); the heaviest case read without a camera used 155 pages and 255,648 bytes of heap. Arithmetic, not read: at the default the pages are 288 (1,152 KB), two 640 by 480 YUY2 frames 300 pages; at 3,392 KB (RDCU_POOL_MAX) the heap is 848 KB, the pages are 636 (2,544 KB), and two such frames leave 336 pages (1,344 KB) for the stream and every other device, against WINUSB's 2 MB ceiling for the stream alone and the 150 ms of record 0035, section 4. So a camera's largest modes need `/POOL:n` at the build's most, RDCU_POOL_MAX (3,392 KB). At the default, two separately allocated 320 by 240 YUY2 frames take 76 pages (304 KB; 38 pages each, since each run is rounded to whole pages); whether such a mode fits depends also on its stream and on the other devices' pages, which the rule below checks at the camera's arrival.

Proposed (option (a)): the default stays 1,536 KB, measured without a camera (question 206); a camera's mode is offered (`maxsize` not 0) only where its two frames and a stream of at least the timing's need fit in the pages free when the camera arrives; a start that does not fit answers `RDCU_E_SMALL` with a log line naming the build's most for `/POOL:n`; the DOS tool and the camera program show such a mode as too large, as WINUSB's tool and program do; `docs/using` says that cameras' larger modes need `/POOL:n` at the build's most, RDCU_POOL_MAX (3,392 KB). The figure is measured in the release round with QEMU's camera where one is offered (an emulator reading), and question 48's rule (the default from the measured budget) revisits the default then.

## 4. Where the frames are kept (question 840)

The heap is a quarter of the pool: 848 KB at 3,392 (RDCU_POOL_MAX), less than two 614,400-byte frames. The pages are given out once, and a run given back is taken again only at its own size, at most eight runs kept (`rdcuos.c` 140-200), because memory a controller may still reach is never handed out again (record 0002, section 2). Proposed (option (a)): at a camera's first start, two page runs the size of the largest frame among the modes the pool can hold (section 3), kept while the camera is present, used by every start whatever its mode, and given back as runs of that size when the camera goes, so that the same camera plugged in again (WINUSB keeps its number by its name, `uvc.c` 173-179) or another of that size takes them again. The frames are written by the processor only; no controller reaches them. The stream's buffers are the class adapter's, by its own rule.

## 5. The DOS tool and a frame saved (question 841)

The DOS tool (record 0012, `RDCUTRDO.EXE`) gains `/C` as WINUSB's: the cameras and their modes listed, `/C mode file` one frame of the first camera into the file. Phase 9's exit asks that the frame "opens as a picture": a Motion-JPEG frame is written as it came (a `.JPG` file), and a YUY2 or NV12 frame is converted to a 24-bit BMP by lane `wt/camjpeg`'s draft `src/dostools/rdcucamf.c`. Where the request for a frame's start answers busy, the tool waits a tick and asks again, up to 201 waits, as WINUSB's, and stops the camera on every way out, Ctrl+C included (C1 makes a missed stop harmless to the next reader, not to the stream, which runs until stopped).

## 6. The camera program

`RDCUCAM.EXE` (record 0001's name for `WINCAM.EXE`, decided by question 11; its folder setting in `WIN.INI` `[RdcUsbCam]`, record 0001, section 5.3, the key `RdcUsbCamFolder` a draft under question 1) from `wincam.c` by a range map, with `camjpeg.c` (lane `wt/camjpeg`'s `rdcujpeg.c`): on Windows 3.0 in real and standard mode and Windows 3.1 in standard mode, reaching the driver as record 0006's mouse driver does (INT 2Fh in real mode, DPMI `0300h` in standard mode, its buffer from `GlobalDosAlloc`); the VxD's entry for 386 enhanced mode left out until Phase 7. The installer and the uninstaller carry it (task 9.4) by record 0009's lists, with a program item where record 0009 makes the group.

**Built** (step C6). `RDCUCAM.EXE` is one of the package's files: the installer copies it where the package has it, and the uninstaller deletes it with the package's other files. Where the file is there, the program group `RDC USB` gets the item `Camera`, its command the program's full path in the installation folder; the item is left out, with a warning, where that command does not fit Program Manager's form, as the group's other items are. Nothing of the camera goes into `SYSTEM.INI`. The user documents are `docs/using/cameras.md`; the group's request is read by the host test, but the item itself is made in the DOS program's own file, which the host test does not build.

## 7. The release split (question 842)

As question 785 restated the five DOS tasks, with the enhanced mode work assigned to Phase 7 under question 1173:

- **9.1** release 1: the video core in the DOS driver; Phase 7: in the enhanced mode driver.
- **9.2** release 1: the camera program on Windows 3.0 in real and standard mode and Windows 3.1 in standard mode; Phase 7: in 386 enhanced mode.
- **9.3, 9.4** release 1 whole.

**The exit restated.** Release 1: in DOS, the DOS tool lists a USB camera and saves a frame that opens as a picture; on Windows 3.1 in standard mode, the camera shows a live picture in the camera program and saves a photo and a video that open again; recorded. With Phase 7: the same on Windows 3.1 in 386 enhanced mode; recorded.

## 8. What changes, what stays, how it is tested

**Changes, when built:** `src/include/rdcuapi.h` and `.inc` (the codes and structures); `src/common` (the calls' bounds, the frames' hand-off and hold, the modes against the pool); `src/dostools` (the tool's `/C`, `rdcucamf.c`); `src/wintools` (`RDCUCAM.EXE`); the installer; `docs/using`. `src/dos/rdcuos.c` is not changed: page runs as they are. **No new assembly.** **Stays:** the pool's rules and bounds, every earlier function.

**Tests.** Host: the calls' bounds in `apimodel.c`; the hand-off and the hold with C1's case (a reader stopped part way, then a new reader); the modes offered against pools of 1,536, 2,048 and 3,392 KB and the runs kept and given back across starts in every mode and a camera unplugged and plugged in again; `rdcucamf.c`'s vectors (lane `wt/camjpeg`); altered copies failing each. Guests (release round, the minimal smoke set): QEMU's camera where the emulator offers one, on MS-DOS 6.22 and FreeDOS 1.4, `/C` and a frame saved; Windows 3.1 in standard mode, a live picture and a photo; else listed as untested in `testing/untested-release-1.md`.

## 9. The steps

| Step | What | Depends on |
|---|---|---|
| C1 | The codes and structures, the calls' bounds and refusals with `apimodel.c`'s rows; every call `RDCU_E_NODEV` until C2 | This record |
| C2 | The frames: the runs of section 4, the modes against the pool of section 3, the hand-off and hold with C1's fix | C1 |
| C3 | The video core in the image through the host's glue, its stream on record 0035's timing | C2; rdc-usb-class-drivers' task 8.1 and its adapter's isochronous slice; record 0035, step S2's timing |
| C4 | The DOS tool's `/C` with `rdcucamf.c` | C1; lane `wt/camjpeg` |
| C5 | `RDCUCAM.EXE` by its range map | C1; lane `wt/camjpeg` |
| C6 | The installer and the uninstaller; `docs/using` | C4, C5 |

## 10. Questions

The roadmap's questions 838 to 842. Each decided under the maintainers' standing instruction (the words as at question 480): the recommended option taken, not the maintainers' own choice; an independent review checks them.

- **838. The camera calls and their names** (section 2). (a) WINUSB's codes `0060h` to `0064h` under the drafts `RDCU_FN_CAM_*`, `struct rdcu_camdev`, `rdcu_cammode` and `rdcu_frame`, WINUSB's layouts, arrays whole or `RDCU_E_SMALL`, and a request at offset 0 releasing a hold left by an earlier reader (C1); the names held as drafts until the maintainers word them, `RDCUCAM.EXE` being record 0001's; (b) the same without the release, as WINUSB; (c) a call of this repository's own that copies a whole frame in one request. Recommended: (a): question 114 keeps WINUSB's values, and without the release a DOS tool stopped by Ctrl+C stops every later reader's frames until the stream is started again. Decided as (a).
- **839. The pool for cameras** (section 3; record 0002, section 4.26). (a) The default kept at 1,536 KB; a mode offered only where its frames and stream fit, a start that does not fit refused with a line naming the build's most for `/POOL:n`, the user documents saying so; the figure measured in the release round; (b) the default raised to 3,584 KB, as WINUSB's USB package, for every user; (c) a switch for cameras that sets the pool. Recommended: (a): question 206 set the default from what was measured, and (b) takes 2 MB more of extended memory from every user for a device few plug in; `/POOL:n` already is (c). Decided as (a).
- **840. Where the frames are kept** (section 4). (a) Two page runs at a camera's first start, of its largest mode that fits, kept while it is present and given back as runs of that size; (b) the heap's share raised while a camera is present; (c) WINUSB's way, two frames allocated at each start and freed at each stop. Recommended: (a): the heap is split from the pages at loading and cannot grow, and (c) on this host's page runs would use the pool up across starts of different sizes (C2). Decided as (a).
- **841. A frame saved by the DOS tool** (section 5). (a) A Motion-JPEG frame as it came, a YUY2 or NV12 frame as a 24-bit BMP; (b) every frame as it came, as WINUSB's tool; (c) every frame as a BMP, a Motion-JPEG frame decoded in DOS. Recommended: (a): Phase 9's exit asks for a frame that opens as a picture, which (b) does not give for YUY2 or NV12, and a JPEG file opens as one already. Decided as (a).
- **842. The release split** (section 7). (a) Release 1: the DOS driver, the DOS tool and the camera program on Windows 3.x in real and standard mode, each task line and the exit restated as question 785 restated its tasks; release 2: 386 enhanced mode, with Phase 7; (b) Phase 9 whole in release 2; (c) Phase 9 whole in release 1, waiting on Phase 7. Recommended: (a): the maintainers keep Phase 9 in release 1 and Phase 7 in release 2 (question 786). Decided as (a).

## 11. Remaining work, the steps, and what each repository gives

Question 1173 puts the DOS and real and standard mode parts in the first release. The 386 enhanced mode part comes with Phase 7. Tasks 9.2 and 9.4 stay ticked. This section is the plan for the rest, written before its code; it adds questions 1032 to 1034 (section 11.5), takes questions 1027 and 1028 of record 0035, section 13.5, for this record too, and keeps the decisions above, but for question 840's runs kept while a camera is present, which question 1033 proposes to replace (the decision's text left as it is).

**Read for it.** rdc-usb-class-drivers at `dev` `ad24448e`: `src/class/video/rdcuvdco.c` 83-90 (six transfers, 32 packets each at high speed and 16 at full speed, frames up to 16 MB), 405-420 (a frame finished, marked in error where its length is not the expected one or it overflowed), 659-668 and 743 (the buffers freed at a stop), 829-886 (the frame's size from the probe's answer, corrected to at least an uncompressed frame, plus 4,096 bytes; at each start three such frames from `RdcuClMemAlloc`), 887 (the three buffers: filled, ready, read), 893-975 (the smallest isochronous alternate that carries the payload; bulk transfers sized from the negotiated payload, otherwise 32 KB, bounded by the lower edge's largest transfer; the transfers' buffers), 1204-1207 (the frame's flags given with it) and 1230-1239 (`RdcuVdGetFrame`); `rdcuvdco.h` 20-47 (Start, Stop and Control may wait; GetFrame never waits and gives the newest whole frame after the one asked; `RdcuVdFrameReady`); `src/adapt/rdcuclch.c` 84-95; its record 0041's status and question 831. rdc-usb-core at `dev` `bc832442`: its record 0063, section 13, and `src/ehci/hcehci.c` 687-691 (a high-bandwidth endpoint's Mult), by a search only. `src/adapt/rdcuclad.c` 1045-1081 (a bounce buffer of the pipe's largest transfer for each slot, from the host's pages). This repository at `42cfa71e`: `src/include/rdcuapi.h` (the camera structures, interface 0.6), `src/common/rdcuapi.c` 456-460, `src/dos/rdcuapid.c` 1-12, `src/dos/rdcuos.c` 179-194 and 207-261 (the pages: a page map, every page given back handed out again to the next allocation that fits, whatever its size; record 0002, section 4.47), `src/dos/rdcusvc.c` 52-55, `src/dos/rdcuinit.inc` 1053; WINUSB 1.4-pre's `src/core/uvc.c` 265 and after (a frame in error not given). Nothing was run for this section.

### 11.1 Where it stands

| Step | At `42cfa71e` |
|---|---|
| C1 | Built: the codes and structures (interface 0.6), each camera call `RDCU_E_NODEV` (`rdcuapi.c` 456-460) |
| C2, C3 | Not built |
| C4 | Begun: the frame files, `src/dostools/rdcucamf.c` (questions 849 to 851); the DOS tool's `/C` still says that cameras are not in this version (roadmap task 4.1) |
| C5, C6 | Built (`RDCUCAM.EXE`; the installer's item), not read yet in a guest (tasks 9.2-R and 9.4-R) |

### 11.2 What the record still leaves open

- **P1. The frames are the core's now, and the pages are reused.** WINUSB keeps two frames a camera (section 1); the video core keeps three, of the negotiated frame size corrected as it does plus 4,096 bytes, allocates them at each start and frees them at each stop (`rdcuvdco.c` 659-668, 743, 829-886). On this host they come from the pool's heap (`RdcuClMemAlloc` is `RdcuSvcMemAlloc`, `rdcuclch.c` 84-87, `rdcusvc.c` 52-55), a quarter of the pool (record 0002, section 4.26): 848 KB at the most there is, `RDCU_POOL_MAX` 3,392 KB, which holds one 640 by 480 YUY2 frame and not two. Section 4's reason, page runs taken again only at their own size, no longer holds: since record 0002, section 4.47, a page given back goes to the next allocation that fits, whatever its size (`rdcuos.c` 179-194), so C2 (section 1.1) is met by the allocator, and question 840's runs kept while the camera is present are no longer needed for it. Question 1033.
- **P2. `/POOL:3584` is no longer a value the driver takes.** `RDCU_POOL_MAX` is 3,392 KB (`rdcuinit.inc` 1053; question 966), and falls again with the media cores (record 0035, question 1028). Section 3's arithmetic and its log line's `/POOL:3584` are replaced: the line names the build's most, and the arithmetic, at 3,264 KB (that question's estimate; not measured): 2,448 KB of pages, 612 pages; three 640 by 480 YUY2 frames of the core's 618,496 bytes, 151 pages each, 453 pages; 159 pages (636 KB) left for the camera's stream and every other device.
- **P3. The stream's time ahead, and its memory.** The core queues six transfers of 32 packets at high speed and 16 at full speed (`rdcuvdco.c` 83-88, 904-912): 24 ms at high speed and an interval of one microframe, 96 ms at full speed and an interval of one frame. Against this host's service lateness, 93 ms as estimated (record 0035, section 4), the high-speed stream does not hold. Arithmetic, not read: at high speed the largest isochronous alternate USB 2.0 allows, three packets of 1,024 bytes a microframe (its section 5.6.3), is 24,576 bytes a millisecond, so 93 ms is about 2.2 MB and 150 ms about 3.6 MB, beyond P2's pages; a longer endpoint interval gives the same packet count more queued time, and a smaller payload needs less memory to make the queue longer, so what a mode needs is its own arithmetic. The memory of a stream is more than the core's buffers: the adapter on the contract takes a bounce buffer of the pipe's largest transfer for each slot from the pages, with its slot and packet tables from the heap (`rdcuclad.c` 1045-1081). Question 1034.
- **P4. A frame read in pieces.** `RdcuVdGetFrame` copies the newest whole frame into the caller's buffer at once and never waits (`rdcuvdco.h`); this host's call takes a frame in pieces by offset, with a hold (section 2), since the interface's buffer is the caller's (record 0007, section 3.3) and a 640 by 480 YUY2 frame is 614,400 bytes. The core's ready frame may be one in error, its flags given with it (`rdcuvdco.c` 418, 1204-1207), where `struct rdcu_frame` has no such field and WINUSB's DOS path gives no frame in error (`uvc.c` 265 and after). Question 1032.
- **P5. Start, Stop and Control may wait** (`rdcuvdco.h` 20-24). On this host they run on the worker, which answers the interface's calls between its passes and may wait (`rdcuapid.c` 1-12). No question.
- **P6. The controllers.** UHCI, OHCI and EHCI keep the frame axis since rdc-usb-core's record 0063, steps 3u, 3o and 3e (host-only); EHCI's high-bandwidth endpoints (`hcehci.c` 687-691) were found by a search and not read further; xHCI waits for record 0037's swap and rdc-usb-core's record 0061, step 4 (record 0035, section 13.3).
- **P7. Part B.** `RDCUCAM.EXE` in 386 enhanced mode waits for Phase 7 (question 1173).

### 11.3 The steps

Sizes as record 0035, section 13.3, gives them: estimates in lane-hours, guest readings not counted.

| Step | What | Repository | Depends on | Size |
|---|---|---|---|---|
| V2 | The time the core queues ahead, a setting of its class table; and a boundary between preparing a stream and starting it: what the probe negotiated (the format, the frame's size as the core takes it, the payload), the alternate and its endpoint's interval, the transfers' count and size as allocated, and the pipe's limits, which the adapter reads with `RdcuPipeIsoInfo` at the open and keeps to itself (`rdcuclad.c` 1113-1135), given to the host by a query of the adapter's before the first submit; the host accepting or refusing that plan, a refusal closing the pipe, putting alternate 0 back and giving back every allocation; tests with a camera whose answer to the probe changes the format or the payload asked (question 1034) | rdc-usb-class-drivers | - | 5 |
| V3 | A frame read in pieces with a hold, beside `RdcuVdGetFrame`, giving only frames not in error (question 1032), with tests of a frame in error, a lost packet, a hold left and a good frame finished during a hold | rdc-usb-class-drivers | - | 3 |
| C2 | The camera side of `src/common` (the admission on V2's plan): the list and the modes from `RdcuVdInfo`, the number kept by the name as WINUSB keeps it (section 4), the piece reads of question 1032, the modes against the pool (section 3 with P2, question 1034's admission), `apimodel.c`'s rows | rdc-usb-dos | V2, V3 | 6 |
| C3 | The video core in the image of the contract (record 0035, question 1027): its folder in `src/dos/class.commit`, its class table bound, the image measured and `RDCU_POOL_MAX` set again (record 0035, question 1028); `RdcuVdStart`, `RdcuVdStop` and `RdcuVdControl` on the worker; `RdcuVdFrameReady`; a camera gone at `1605h` and before an APM suspend; the class memory fallback of questions 1033 and 1170 (section 11.6), with `poolmodel.c`'s cases (blocks of mixed sizes taken and given back, and reclamation after an allocation refusal); a camera start forced to fail after partial allocation, with all of its allocations returned by its failure path and a subsequent start succeeding; starts in every mode one after another; the admission of question 1034 measured with a camera's load, at the timer's rate and with `/RTC`, before it is closed | rdc-usb-dos | C2, V2; record 0035, S2d (the controllers given to the adapter, its deferred entry at the tick, the lateness measured) | 7 |
| C4b | The DOS tool's `/C` (section 5) on the calls, the camera stopped on every way out | rdc-usb-dos | C3 | 3 |
| B2 | Part B: `RDCUCAM.EXE` through the enhanced mode driver | rdc-usb-dos | Phase 7 (record 0010) | 4, rough |

The C2 glue uses the video core's upward call types. Its host supplies an
estimate for each mode and a pool snapshot for admission. For the negotiated
plan, this snapshot describes the budget before the stream's own allocations,
so the glue can charge them once and in order. The host also supplies the pipe
lead and completion-to-submit time in microseconds and the ordered allocation
sizes for the pipe, adapter and dynamic transfer table. The glue accounts for
the frame and transfer buffers from the plan. The worker and controller
providers for these inputs are part of C3. The camera dispatch is enabled in
the host fixture. Step C3 enables it in the image: a camera call made off the
worker's stack still answers RDCU_E_NODEV.

rdc-usb-dos's part before B2: 16 lane-hours; rdc-usb-class-drivers': 8. rdc-usb-core: nothing new asked (P6).

### 11.4 What each repository gives

**rdc-usb-class-drivers**, asked, nothing changed there by this record: V2 and V3. **rdc-usb-core**: its record 0063's slice as built, and for xHCI its record 0061's step 4.

### 11.5 Questions 1032 to 1034

Each is decided under the maintainers' standing instruction (the words as at question 480) by its recommended option, (a), an independent review agreeing; not the maintainers' own choice.

- **1032. A frame read in pieces** (P4; section 2). (a) An entry of the video core beside `RdcuVdGetFrame`, which stays as it is, that gives a frame by offset with WINUSB's hold: offset 0 takes the newest whole frame not in error, its length as an uncompressed frame's where the format has one and a Motion-JPEG frame's marks as question 851 holds them, and holds it, `RDCU_E_BUSY` where there is none, a later offset continues it, a frame finished while one is held taken in its turn, and a request at offset 0 releasing a hold left by an earlier reader (C1); asked of rdc-usb-class-drivers (V3), the host keeping no copy; (b) the host copying the newest frame whole into a buffer of its own at offset 0 and giving the pieces from it; (c) the interface given a call that copies a whole frame (question 838's (c), not taken). Recommended: (a): the core's third buffer is the one a reader takes (`rdcuvdco.c` 887), so a hold there costs no memory, where (b) takes a fourth frame from P2's pages; (c) does not fit a buffer of conventional memory.
- **1033. Large blocks of the class cores on this host** (P1; record 0035, O5; question 840). (a) This host's memory service (`RdcuSvcMemAlloc`) gives a block of 64 KB or more as whole pages of the pool (`rdcuos.c`'s page map, record 0002, section 4.47), and every smaller block from the heap as now; `RdcuSvcMemFree`, which is given the address alone, knows a page block by its address lying in the pages and its size from a table of the host's own, one entry a page block, a block the table cannot take refused at its allocation; the video core keeps its own rule, its frames and buffers taken at each start and given back at each stop, which the page map reuses whatever their sizes, so that a stopped camera holds no memory; question 840's runs kept while the camera is present given up for this, its reason (C2) being met by the allocator; (b) as (a), with the frames kept from a camera's first start until its detach, as question 840 has it; (c) the heap's share raised while a media core is present (question 840's (b)). Recommended: (a): the heap is split from the pages at loading and cannot hold two 640 by 480 frames at the largest pool; since the page map reuses pages of any size, keeping the frames buys nothing but memory held while no camera streams, where (a) gives it back to the other devices, at the cost that a start may find the pages taken (answered as question 1034's refusal); 64 KB keeps the storage, HID and CD cores' blocks on the heap and puts each `struct RDCU_AUGL` of the audio glue (two rings of 64 KB) on the pages. The host test (C3) takes and gives back blocks of mixed sizes and checks that the pages free come back whole.

  **Superseded in part by question 1170 (section 11.6).** The rule that
  `RdcuSvcMemAlloc` takes blocks of 64 KB or more from pages by size alone,
  and the matching page-block handling in `RdcuSvcMemFree`, are superseded.
  The contract's memory service uses the heap alone. The DOS class twin
  (`RdcuClMemAlloc` and `RdcuClMemFree`) owns the fallback. It tries the
  heap first and tries whole pages only if a block of 64 KB or more does
  not fit. The 64 KB threshold, the table and address-only frees for page
  blocks, and the camera's allocation on start and release on stop still
  apply to the class twin's policy.

- **1034. A camera's stream on this host's timing** (P3; record 0035, question 833; the 150 ms amended to 120 ms under "DOS admission with the deep isochronous queue" below). (a) The time the core queues ahead made a setting of its class table, its default the core's own (V2); this host asks 150 ms, as WINUSB's DOS stream does (section 1) and record 0035's question 833 asks for sound, bounded by the pipe's limits (`RdcuPipeIsoInfo`) and the pages free; a mode is offered (`maxsize` not 0) only where both hold: the time its transfers queue, counted in whole service intervals of its endpoint, is above the host's service lateness plus the pipe's least lead for a submit (`Lead`) plus the time from a completion to its next submit, question 833's inequality (record 0035, section 4; rdc-usb-core's record 0063, section 4.6), the lateness the 93 ms estimate until record 0035's S2d measures it, then the measure, and with `/RTC` the measure at the faster poll; and its memory fits, counted by where question 1033 routes each block, the heap and the pages each a budget of its own: three frames, the core's transfer buffers, the adapter's bounce buffer for each slot and its tables (P3), the controller core's allocations for the pipe (on EHCI its `EISO` from the heap and its descriptors from the pages, `hcehci.c` 1754-1759), each with its heap header or its page rounding, its alignment and contiguous run, and the page table's entry, beside what other devices hold; the timing counted from the transfers the core actually allocated, which may be fewer than six (`rdcuvdco.c` 930-935, 979-988), and a plan whose transfers do not cover it refused and unwound; all of it read from V2's plan before the first submit, with host tests of ample pages and no heap, pages in pieces, a part of the transfers allocated, and the timing at the bound and one interval either side; a bulk mode needs the memory alone; `RDCU_FN_CAM_START` of a mode not offered answers `RDCU_E_SMALL` with a log line saying which did not fit and naming the build's most `/POOL:n` or `/RTC`; the user documents say that a mode the timer's rate does not admit is served with `/RTC` where the faster poll admits it, and not at all otherwise; (b) the core's 24 ms kept, frames lost as they come; (c) the RTC's faster poll turned on while a camera streams. Recommended: (a): with (b) a high-speed stream at an interval of one microframe at the timer's rate loses packets within most frames, and a frame with a lost packet is not whole; (c) goes against record 0004's switch, kept off without `/RTC` by the maintainers' answers there, as question 833 says for sound.

  **Allocation order.** Use section 11.6 to place each block in the
  admission budgets. It supersedes the reference above to question
  1033's block routing.

### 11.6 Question 1170: the large blocks' order, as built

The heap holds two fifths of the pool in whole pages (`rdcuos.c`, `rdcu_os_init`; record 0042, section 3.3, question 1081; record 0037, step 3, question 999). At the 7,104 KB maximum (`RDCU_POOL_MAX`, `rdcuinit.inc`), the heap holds 2,840 KB. Section 11.2's P1 and P2 figures are of the earlier pool. C3 measures the image again (record 0035, question 1028).

The pool's DMA pages are the only memory the controller's DMA allocations and the adapter's bounce buffers can use. A class core's large block can live in either part of the pool. Taking it from the heap when it fits preserves pages for the allocations that require them.

rdc-usb-core's xHCI state takes 434,920 bytes per controller through `RdcuSvcMemAlloc`. With a fallback in that service, when the heap has no run the state can take 107 DMA pages. A controller whose start then fails for lack of DMA pages can keep those pages in its state, leaving working controllers short. The DOS class twin alone gets the fallback. The contract's memory service and the adapter's own calls to it use the heap alone.

1170. **The order in which a large block is taken** (question 1033; record 0002, section 4.47). (a) The DOS class twin takes a block from the heap first. Where the heap has no run for a block of 64 KB or more, the twin tries whole pages. A page block needs a free entry in the host's 64-entry table before any pages are taken. `RdcuClMemFree`, given the address alone, gives back a heap block to the heap and finds a page block's size in the table. An address in neither the heap nor the table is logged and left alone. A smaller block uses the heap alone. (b) Give the DOS class twin pages first for blocks of 64 KB or more. (c) Keep all class memory on the heap as at `a0fc6b8c`. Recommended: (a). It preserves DMA pages when the class cores' frames and buffers fit in the heap and lets them use pages when it is short. The camera still gives back its frames at each stop. (b) uses DMA pages even when the heap has room, and (c) leaves a camera's frames to the heap alone. Under (a), question 1034's admission keeps separate heap and page budgets and places each block in the order the core allocates it. For a class block it tries a heap run with its header and alignment first. If there is no run and the block is at least 64 KB, it requires a free table entry and a contiguous page run of the rounded size. Heap-only and DMA-only allocations are charged to their respective budgets. Decided under the maintainers' standing instruction (the words as at question 480) by its recommended option, (a), an independent review to agree; not the maintainers' own choice.

Draft string when a large class allocation fails: `dos: class memory: neither the heap nor the pages had room for <n> bytes`.

For a class free of an address in the heap that the heap allocator rejects, the DOS log (`RDCU_FN_LOG`) gives `dos: a free of what is not a block of the heap: <addr>`. For an address outside the heap with no page-block entry, the draft string is `dos: a free of what is not a block of the heap or the pages: <addr>`. In both messages the address is the 32-bit linear address, written as eight uppercase hexadecimal digits with leading zeros and no prefix, followed by a newline.

Built by `wt/dosab-pool`: the production and test DOS images built by `scripts/build.ps1` and `scripts/build.sh` and their contract link and pipe checks use `RDCU_CL_BIGMEM` for `src/adapt/rdcuclch.c`, so `RdcuClMemAlloc` and `RdcuClMemFree` use `rdcu_big_alloc` and `rdcu_big_free` in `src/dos/rdcuos.c`. The fake-host build in `scripts/test-ctadapt.ps1` uses the contract services. The host test `tests/dos-host/poolmodel.c` checks, at every pool size from /POOL's least to its most:

- mixed blocks taken from the heap, with fallback for large blocks when the heap is short or its free space is split across undersized runs, with an empty log after the fragmented-heap fallback;
- zeroing and whole pages given back by address alone;
- at pool sizes that can hold all 64 live entries and leave a contiguous
  run of at least 16 free pages, a full table refusing page fallback without
  touching the free run or the DMA free counters. At every size that can
  hold all 64 live entries, a large heap allocation still succeeds;
- a single class memory line with the requested size, using different
  sizes for table exhaustion and DMA page exhaustion;
- a free of an unknown address and a heap double-free, each logging its
  own diagnostic and leaving the allocator's usage and free counts intact;
- successful allocations remain reclaimable after a later allocation is
  refused, with the test itself freeing the blocks;
- pool initialization with live page blocks clearing both counts and making the table entries reusable, including all 64 where the pool has enough pages.

`tests/dos-host/ctpipes.c` checks the real DOS entry points at both API versions. A small block taken and freed through the class twin uses the heap, restores heap usage and leaves DMA usage at zero. Under heap pressure, the contract service refuses a 434,920-byte request with the DMA page count unchanged, and a class block larger than 64 KB stays in the pages until the class twin frees it, even if passed to the contract free first. `bigalter.py` checks copies that skip the pool reset, log the first heap failure during a successful fallback, log a DMA failure during class fallback, log the refusal after a successful fallback, suppress the invalid heap free diagnostic, or take and return pages with a full table, along with the other pool alterations. `ctpalter.py` checks heap-only class allocation, heap-only class free, a page fallback in the contract allocation, a class page free through the contract free, a contract free that accepts the first page's address, rejection of a small class allocation, and skipping a heap-backed class free in seven independent copies. For the first page's address the test makes the heap's last 16 bytes look like a live header; the contract free must log the refusal and leave the heap, its counts and the page block as they were. The guest regression reading is owed: a disk, a keyboard, a mouse and a CD drive on each controller type with the image that holds this change, on MS-DOS 6.22 and FreeDOS 1.4, as the legs of `docs/testing/dos-host-storage-flush.md`, `docs/testing/dos-host-usb-keyboard.md`, `docs/testing/dos-host-hid-reread.md` and `docs/testing/dos-host-cd-device.md` are run. That last record has no reading on OHCI, so the CD drive on OHCI is read here for the first time on both systems: the drive found at loading, files copied from the disc and compared. It is read in one round with the serial ports' first guest readings (record 0016, section 13.3, step 4).

### 11.7 Step C4b, the tool side, as built

The DOS tool's adapter in `src/dostools/rdcuinfo.c` uses the installed
driver's INT 2Fh entry (record 0007, section 3.3). `rdcucall.c` and
`rdcucall.h` share the one-request path with the usual busy retry. The
camera command uses one request at a time for frame reads so it controls
the 201 BIOS tick waits itself. After the 201st busy reply at offset 0 it
waits the last tick, then gives up. The first successful reply carries the
header and the start of the held frame. Subsequent offsets count data
bytes alone. The command checks reply lengths before using them.

`rdcucamt.c` and `rdcucamt.h` implement the listing and capture in
portable C. WINUSB 1.4-pre's `tools/wininfo.c`, lines 190-268 (the hash
above), and its dispatch at lines 455-457 were read for the command's
shape. The code was written new for this interface's packed answers, the
wait and cleanup rules and the existing frame writers. The map of
`rdcuinfo.c`'s existing arrival records the new DOS adapter and the
usage and dispatch edits.

`/C` lists the returned cameras and their numbered modes, with the
format, dimensions and maximum frame size. A size of zero marks a mode
not offered under section 11.5. `/C mode file` takes the first present
camera. `RDCU_E_NODEV` from the camera list gives code 0 for a listing
and code 3 for a capture. A start refused with `RDCU_E_SMALL` gives
code 3 and points at the driver's log for `/POOL:n` or `/RTC`.
The camera command prints usage, capture and listing messages, and
driver diagnostics before flushing standard output. Its INT 23h and
INT 24h handlers stay installed through that flush. An output stream
error or critical error gives the file error exit code (3) when the
command otherwise succeeded.

Capture uses the tool's 32 KB call buffer. The first read asks for the
frame header and two data bytes. Later Motion-JPEG pieces are at most
32,768 bytes, with SOI checked in the first piece and EOI checked across
the last two bytes. BMP conversion reserves the end of the buffer for
one source row (a pair of Y rows for NV12), one padded converted row
and, for NV12, one UV row. At 640 pixels wide those rows take 3,200
bytes for YUY2 and 3,840 for NV12. The tool reads source rows directly
into their reserved space, including at 4,096 pixels wide, where the
NV12 rows use 24,576 bytes. The tool writes converted rows
at their bottom-up BMP offsets.

The tool allocates one 40,960-byte workspace with 32,768 bytes for
whole driver replies, as in the DOS tool at `a0fc6b8c`. The partition
view uses 16 KB of the reply area for scratch, with raw reads going
directly into that space. The descriptor view streams text through
the remaining 8 KB. The other views send each formatted fragment to
standard output without the earlier tool's 16 KB text cap. Only an
exact /C or -C, in either case, dispatches the camera command. Standard
output uses a line buffer in the program image. The stack is 8,192 bytes
and the build uses Watcom's size optimization.

Both builds link the executable directly into the output directory.
The MZ header retains the linker's FFFFh maximum extra allocation,
so DOS can grant its largest free block. Before __CMain, _cstart_
saves the PSP segment and uses INT 21h function 4Ah with ES set to
the PSP and BX computed from the aligned top of the stack. The
checker verifies those instructions in the linked image using the
map and applies record 0012's 131,072-byte budget from that call on (question
1176). It
counts the program's allocations apart from the inherited environment.
The near heap extends the program's DOS block and the far heap has
its own block.

Open Watcom's `stdlib.h` declares `_amblksiz`. In the linked DOS large
model runtime, the data in `amblksiz.c` was 8,192 bytes. The
`grownear.c` and `allocseg.c` modules use that value as the minimum
size for heap growth. The map and disassembly show that `initfile.c`
allocates 18 bytes of bookkeeping per standard stream, first trying
the near heap. The `initargv.c` parser allocates one block for the DOS
command tail and the far argument pointers, first trying the near
heap with a far fallback. It points argv[0] at the program name in
the environment. The DOS command tail and the stream bookkeeping,
including the allocator's headers, fit in one 2,048-byte chunk in
either arena. The tool initializes `_amblksiz` to that size and calls
`_heapenable(0)` at entry to main. Both growth paths check the flag.
The checker reads the linked chunk size through the map and budgets
one chunk in each arena, including the possible far fallback. It
also checks that the entry to main passes zero to the linked CRT
routine and that the routine writes the mapped heap growth flag.
The budget self-test checks that enabling heap growth or removing
or changing the startup resize is rejected.

WINUSB 1.4-pre's `dos/winstor.asm` describes the camera pool at 6781.
Its `tools/wininfo.c` 223-253 reads sequentially, and its
`inc/winapi.h` 589-591 describes the frame offset. The WINUSB 1.2
handler (`core/uvc.c` 498-529, commit `931b07f`) copies from the
requested offset while the hold is active and releases it when a read
reaches the frame's end. The tool uses these offsets, carried by
section 2 and question 1032, to read each NV12 UV row, keeping it in
the call buffer while converting its two Y rows. It reads both of
the final pair's Y rows before reading the final UV row. The
1.4-pre candidate carries the public offset description and DOS
caller. The handler read here is WINUSB 1.2's.

Each successful start has a stop attempt after the read, including on
failure, timeout, Ctrl+C or Ctrl+Break. BUSY gets the usual 18 retries
and the tool reports a stop failure even if capture also failed. The
DOS handlers for INT 23h and INT 24h defer cleanup to the command,
which restores the vectors before returning. The BIOS keeps INT 1Bh.
The command polls DOS input status (INT 21h, AH=0Bh) so DOS can deliver
a pending Ctrl+C or Ctrl+Break through INT 23h during a capture wait.
INT 24h answers FAIL if permitted, otherwise IGNORE if permitted,
and marks the command failed even when DOS returns apparent success. The per-call event
flag records RETRY too, but a successful retry does not set the sticky
command failure. With neither terminal
answer permitted, the handler uses RETRY if permitted, up to three
times per DOS call. With no permitted reply left, the handler sets
the same failure flag and returns FAIL through `_hardresume`. Open
Watcom's `dos.h` declares both `_hardresume` and `_hardretn`; the
linked DOS `harderr` module shows that `_hardresume` supplies AL and
uses the normal INT 24h return. The `_hardretn` entry advances SP by
a fixed 24 bytes from the saved handler stack and reads the function
and updates flags at fixed offsets in the resulting frame. The
layout and DOS state after bypassing the normal critical-error return
have no verified contract on the target DOS versions. A DOS that
rejects FAIL here may terminate the program before the tool can stop
the camera or remove the temporary file. DOS restores INT 23h and INT 24h
from the PSP on termination. A forced exit can leave the camera streaming
until an explicit stop or driver teardown (section 5).
Guest fault injection on MS-DOS 6.22 and FreeDOS 1.4 is owed.

Such an exit leaves the camera streaming, since DOS gives the tool no
chance to send its stop. The driver ends the stream by the rule of
section 11.8 (question 1172), which the tool cannot supply. Until that
rule is in the driver and tested, `RDCU_FN_CAM_START` answers
`RDCU_E_NODEV` and `/C` with a file saves nothing.

The command writes a temporary file in the destination directory and
publishes it after the frame, stop and close succeed. It moves an
existing destination to a backup name before the final rename. A
critical error during either create leaves the candidate path available
for a DOS path query. The tool reports the path unless the query confirms
its absence. It leaves the candidate alone because DOS may have found an
existing file, and it uses a handle only after an unambiguous create.
The adapter records the critical-error event for each rename separately
from cancellation and from the command's sticky failure flag. An
uncertain final rename keeps the backup even if Ctrl+Break arrived
during the same call. If the final rename fails without a critical
error, or cancellation is seen before that call, the tool tries to
restore the original. A critical error during restore requires clean
path queries showing that the destination exists and the backup is
gone before the tool accepts the restore. If the restore cannot be
confirmed, or either publication rename is uncertain, the tool
reports the exact backup path without claiming that the original is
there. Without an original file, an uncertain final rename reports
the destination path and that publication could not be confirmed.
The tool checks for the temporary name after an uncertain final rename.
The adapter clears the per-call event flag before each deletion. If DOS reports an error or INT 24h fires, the tool
requires a clean query confirming that the path is absent. It
reports the exact path if deletion cannot be confirmed.

Both build scripts run the portable camera and frame-writer tests with
altered copies. The camera test covers all eight critical-error flag
combinations, the capture wait boundary, stop retry exhaustion,
offsets past 64 KB, cancellation, oversized and partial replies,
temporary-file cleanup, and rollback. It injects both Ctrl+Break and
an ignored critical error during the final rename and exercises
apparent-success restores, including a clean destination query
followed by a failed backup query. It also exercises successful
write retry and uncertain deletion of temporary and backup files.
The 640 by 480 YUY2 and NV12 cases and the 4,096-pixel-wide NV12
case compare every BMP byte with the whole-frame writer.

The Open Watcom 2 build linked 64,546 file bytes. The calculated
peak after startup is 125,856 bytes. It includes 80,496 for the
program through the stack top, 40,960 from the linked workspace
allocation, 4,096 for the CRT heaps and 304 for the PSP and DOS
memory control blocks.
The budget self-test passed 14 checks. With fixed file sizes, the
command-line check accepted a synthetic 65,536-byte MZ image and refused
a synthetic 65,537-byte MZ image with a 126,832-byte peak after startup.
The allocation test ran the same check on both linked images. The
original passed, and the altered build with a workspace request 8,192
bytes larger was refused at 134,048 bytes.

The camera command passed 110 host checks and rejected 46 altered
copies. The frame writer passed 83 host checks and rejected 24 altered
copies. The DOS tool formatter passed 259 host checks. The adapter
passed 32 host checks and one vector ownership check. The adapter
checks verified error returns and apparent successes at both create
sites, apparent successes with INT 24h during rename and deletion,
a short listing write, and a final flush that reports success while
raising a fault through the active INT 24h vector. The flush stub
checks that the camera command's INT 23h and INT 24h handlers are
installed at every flush. The tests also verified
that a mid-frame `RDCU_E_NODEV` prints `No such device.` after the
temporary file is removed and before the flush and vector restoration.
Invalid camera arguments print usage with the same protection. The
adapter uses the real request path with a stub INT 2Fh transport. BUSY
on a frame or stop request returns to the caller without a retry in the
adapter. The checks also verified the exact
unresolved paths and a distinctive descriptor beyond 24 KB
in a 25 KB configuration with 24 bytes of reply framing. Four more
checks compared the whole USB tree and /B output with the formatter.
Each view was read with one reply just above 24 KB and a second reply
one node below the 32 KB capacity. The 24 KB altered build refused all four
tree replies. The suite rejected 19 altered builds and an altered
BIOS INT 1Bh hook, including altered adapters that dropped the event
flag from rename or deletion, ignored listing output errors, restored
either vector before the final flush, skipped the flush for invalid
arguments, printed the driver diagnostic after restoring both vectors,
or retried a frame or stop request.

The DOS arrival map reconstructed `rdcuinfo.c`, `rdcufmt.c` and
`rdcufmt.h` byte for byte from 13 ranges and 109 edits.

The following run-time strings are drafts. The switch list in the usage
header gains `[/C [mode file]]`.

- `  /C [mode file]  List USB cameras or save one frame`
- `No USB camera is present.`
- `Camera %u: %.64s%s`, with ` (unplugged)` for a removed camera.
- `  Mode %u: %s %u x %u, %lu bytes%s`, with `MJPEG`, `YUY2`, `NV12`
  or `unknown`, and ` (not offered)` where the frame size is zero.
- `Camera command cancelled.`
- `Not enough DOS memory for the camera frame.`
- `No camera frame arrived.`
- `Camera mode is not offered. See the driver's log for /POOL:n or /RTC.`
- `Invalid camera data.`
- `Could not save the camera frame.`
- `Could not confirm removal of camera file: %s`
- `Could not confirm publication of camera file: %s`
- `Could not stop the camera (driver status %d).`
- `Backup path for the original camera file: %s`

Guest checks owed on MS-DOS 6.22 and FreeDOS 1.4 (emulator readings):

- With no camera, `/C`, `/C` with a file, wrong command lines, `/B`, `/T`
  and the usage, with their exit codes (`tests/dos-host/nodevrun.py`): read
  ([record](../testing/dos-host-class-memory.md)).
- After C3, list the modes with `RDCUTRDO /C`. Once the stream timeout
  is available, capture a picture that opens from QEMU's `usb-uvc`.
- Deliver Ctrl+Break through BIOS INT 1Bh and read the subsequent DOS
  INT 23h during a frame wait. Read restoration of INT 23h and INT 24h
  and preservation of the BIOS INT 1Bh across normal and interrupted
  capture and forced termination.
- Inject INT 24h with FAIL, IGNORE and RETRY permitted in turn, then
  with none permitted and after RETRY is exhausted. Read the DOS
  return or termination, camera stop, temporary file cleanup and
  vector restoration. Inject an ignored error during the final rename
  with Ctrl+Break, and during restore. Inspect the destination,
  temporary file and reported backup path. Inject apparent success
  during deletion and check the exact path when absence cannot be
  confirmed. Verify that a successful write retry publishes the frame.

### 11.8 Question 1172: a camera stream no program reads

1172. **A camera stream no program reads** (tasks 9.1 and 9.3; the options are in the roadmap). Taken: (a). The DOS host stops a stream that no program has asked a frame of for 10 s.

This is a step of the host's camera glue in `src/common` (steps C2 and
C3). The glue and the video core are not in the image yet, so there is
no stream to stop and no code of this section exists. It needs nothing
from rdc-usb-function-drivers or rdc-usb-core: `RdcuVdStop` is already
the host's call.

- **What counts as a reader.** The glue keeps, for the camera that
  streams, the time of the last sign of a reader, in `rdcu_ms` time. It
  is set when a start is answered `RDCU_E_OK` and when the answer to a
  `RDCU_FN_CAM_FRAME` for that camera is made, whatever the offset and
  whatever the answer, `RDCU_E_BUSY` included. A program waiting for its
  first frame is therefore a reader. `RDCU_FN_CAM_DEVS` and
  `RDCU_FN_CAM_MODES` do not count, since a program that lists cameras is
  not reading one.
- **Where the stop is made.** On the worker, between two requests, on the
  worker's own stack, since `RdcuVdStop` can wait (P5). Every entry that
  runs or resumes the worker for other work starts and resumes this stop
  too: a program's call, the timer, the idle interrupts. None has a rule
  of its own for it, and the stop calls neither DOS nor the BIOS, so the
  rules those entries have for DOS being busy are enough. It is never
  made from the deferred entry or from an interrupt routine's own code,
  which cannot park. An abandoned stream therefore ends with no program
  calling.
- **The order in a pass.** A pass answers a waiting request before it
  compares the time, and the answer to a frame request sets the time. The
  comparison is an unsigned difference, so the clock's wrap needs no
  case. A frame request that arrives during the stop is answered after
  it. Where a long write kept the worker from running, the first pass
  after it follows the same order: a waiting frame request keeps the
  stream, and with none waiting the stream is stopped and the next one
  answers `RDCU_E_NODEV`.
- **What the stop does.** The same steps as `RDCU_FN_CAM_STOP`: the
  stream ended, alternate 0 selected where the core does so, the frames and transfers given
  back, a held frame released. From the first
  attempt on, `active` is 0 and a frame request answers `RDCU_E_NODEV`.
  The host's log gets a line.
- **Left to step C2's entry, to be written before its code.** What the
  stop does where the core does not simply answer done: busy, alternate 0
  refused, and a transfer the core had to keep, on an isochronous and on a
  bulk endpoint (`rdcuvdco.c`, `StopNow` and `RdcuVdStop`, at the commit
  that step pins). That entry says how often and for how long the stop is
  asked again, what a program's start and stop are answered meanwhile and
  after, how the pages are counted, which follows what the core really
  frees, and the log's words for a stop that could not be completed. Until
  then one rule holds: a stop not completed is never reported as done, and
  the host goes on owing it.
- **What a program sees.** `active` is 0 in `struct rdcu_camdev`, and a
  later frame request answers `RDCU_E_NODEV`, WINUSB's answer for a
  camera that is not started (`uvc.c`, its `WINF_CAM_FRAME`). A new start
  after a completed stop works as for any stopped camera. A program's own later stop of a
  stream that was stopped answers `RDCU_E_OK`.
- **Why 10 s.** The tool's longest time between two frame requests is
  one write of 32,768 bytes, a whole Motion-JPEG piece, with up to three
  retries of a critical error. A 360 KB diskette turns 300 times a minute
  and passes 4,608 bytes a turn, so the piece is about eight turns, 1.6 s,
  and some steps and directory writes: an estimate of 2 to 4 s, not read.
  `RDCUCAM.EXE` asks on its timer. A write that goes on longer, as with
  several retries, can lose the stream in mid-frame. The tool then gets
  `RDCU_E_NODEV` and removes the temporary file. It prints `No such
  device.`, or, where the removal cannot be confirmed, the file's path in
  its place (section 11.7). A longer time would hold the bus and
  the pages longer after a program is gone.
- **Programs that stop for longer.** In Windows 3.x in standard mode a
  full-screen DOS program suspends Windows, and a DOS program can be held
  at a prompt. The stream then stops. `RDCUCAM.EXE` treats
  `RDCU_E_NODEV` from a frame request as a removed camera, so with this
  step it lists the cameras first: if its camera is still present it
  starts the same mode again, once for each stop, and reports a removed
  camera only if the list or the start says so. A recording in progress
  continues with the frames that follow.
- **Other ends of a stream** are unchanged: a stop, a start in another
  mode, the camera removed, the hand-over at `1605h` and an APM suspend.
  Each clears the time.

`RDCU_FN_CAM_START` must not reach the video core in any build before
this step is in it. The case in `src/common/rdcuapi.c` carries that rule.
`audcam_cases` in `tests/dos-host/apimodel.c` checks that START answers
`RDCU_E_NODEV` with zero returned bytes and the buffer untouched.

**Tests.** On the host, in the model of step C2: no stop at 9,999 ms and
one stop at 10,000 ms; the clock's wrap in the interval; a program that
gets only `RDCU_E_BUSY` kept alive; a later offset kept alive; 4 s between two offsets of one frame not
stopped; 12 s between two offsets with no worker pass in between, then
the next offset and the timer's pass in both orders, the request answered
first where it waits;
a stop that parks and ends through background entries with no program
calling; a stop the core does not complete, as that entry settles it; the list
and mode calls not counted; an answer that takes 12 s not stopped in the
middle or right after it; a frame request in the same pass as the stop;
a start after the stop, with the interval counted from that start; a
stop, a removal and a hand-over before the interval ends, with no second
stop; the pages and heap back to their earlier counts. Altered copies:
the time not set on `RDCU_E_BUSY`, not set at the start, set by the list
call, the comparison made signed, the stop made while a request is being
answered, and the time not cleared. In a guest, on MS-DOS 6.22 and
FreeDOS 1.4 with QEMU's camera (an emulator reading): `/C` ended by a
critical error's abort during the save, then the log line and `active`
0 after 10 s, then a second `/C` that saves a frame.

The log line when an idle camera stream is stopped: `dos: stopping camera stream after 10 seconds without a frame request`. The other camera lines are `dos: camera mode does not fit the service timing; see /RTC` (when the host's buffers or preview limit the queue, or the bus's rate is short), `dos: camera mode needs N ms of queue, the controller granted M ms; see /RTC` (when the controller's grant is short) and `dos: camera mode does not fit the pool; build maximum /POOL:n`, or `dos: camera mode does not fit the pool, which is at its build maximum` where the pool in use is already that large; the class name is `video`.

### 11.9 Question 1175: the port view is a program of its own

With this section's parts `RDCUTRDO.EXE` is 64,546 bytes, 990 below
question 187's 64 KB, so the port view of task 14.8 does not fit in
it. Question 1175 gives the view a small program of its own in place of
a view of the tool. **Decided.** Answered (maintainers: "option (a)").
The viewer is `RDCUSERP.EXE`. The I/O supervisor port driver keeps its
module name `RDCUPORT` (docs/names.md). Nothing is
built; its design is an entry of record 0016 when task 14.8 begins.

### 11.10 Question 1176: from when the tool's memory budget counts

1176. **From when the DOS tool's memory budget counts** (the options are in the roadmap; question 187). Taken: (a): from the startup's INT 21h function 4Ah on.

DOS gives a program the largest free block up to the maximum in its
header, and Open Watcom's linker writes FFFFh there for a DOS program, as
in this repository's other DOS tools and at `a0fc6b8c`. The startup gives
back everything above the stack by INT 21h function 4Ah before `__CMain`
and `main`. The tool itself allocates nothing, calls no driver and opens
no file before that call; interrupts are on, as for any DOS program. The
call makes the block smaller, which DOS refuses only where its chain of
memory blocks is damaged; the startup does not look at the answer. The
budget is stated for the call having succeeded. The budget of record 0012, section 3, holds from that call on, for
everything the tool then keeps or takes. The linker used here has no
option for the header's maximum in a real-mode DOS program, and the
repository patches no binary.

## 12. Phase 9 on the shared video core, and what USBWIN 1.3 still gives

**What was read.** USBWIN 1.3's `uvc.c`, `camjpeg.c`, `camjpeg.h`, `wincam.c` and `wincam.rc` against this repository's `src/wintools/rdcujpeg.c`, `rdcucam.c`, `rdcucamc.c` and their range maps; rdc-usb-function-drivers' record 0113.

1. **Nothing more is copied.** The JPEG decoder (`rdcujpeg.c`) and the camera program (`RDCUCAM.EXE`) are placed from these files already (tasks 9.2 and 9.4); the class core's `uvc.c` content (UVC 1.0 to 1.5, YUY2, NV12, Motion-JPEG, the probe retry) is in rdc-usb-function-drivers' video core. What remains of Phase 9 is steps C2, C3 and C4b of section 11.3, then the guest readings 9.2-R and 9.4-R.
2. **V2 and V3 are built** (rdc-usb-function-drivers' record 0106) and come onto its release line by record 0113's replay. C2 starts on that, not before it.
3. **Isochronous** uses rdc-usb-core's existing interface through the adapter's `RdcuPipeIsoInfo` (section 11.2, P3); the stream's admission of question 1034 is measured on it. Bulk-endpoint streams and the calls, list, modes and frame files come first, as they need no isochronous measurement.
4. **Order:** C2 (the camera side of `src/common`, `apimodel.c` rows), C3 (the core in the image, memory fallback, admission), C4b (the tool's `/C`), then the Windows 3.x program's live picture and photo, and the installer's camera install, read in 9.2-R and 9.4-R. User-visible strings of C2 to C4b are sent to the maintainers as a draft before they are built into the tool.

No question is added.

## DOS admission with the deep isochronous queue

The DOS host asks the video core for 120 ms queued ahead
(`RDCUVD_HOSTCFG.QueueMs`, `RDCU_CAM_QUEUE_MS`) and a transfer limit
of 29 (`XferMax`, `RDCU_CAM_XFER_MAX`). The core keeps 29 because it is
below its ceiling of 64 (`RDCUVD_XFER_CEIL`), and the build checks that
bound. The preview in `src/common/rdcucamp.c` repeats the core's
`IsoTransfers` and its packet bounds from `StartNow`, so it plans the
transfers the core allocates. The function is static in the class tree.
The host fixture checks the copy against worked inputs. The first packet
count matches `StartNow` except where a nonzero largest transfer is
smaller than one packet: the preview then refuses the mode with
`RDCUCL_E_NOBW`, while `StartNow` takes one packet. The DOS path cannot
reach that case, as its largest transfer is 65,536 bytes.

**Amendment of question 1034.** The question took 150 ms, WINUSB's
figure. The target is now 120 ms:

- The rule: a stream needs strictly more than 93 ms of lateness, the
  pipe's lead and 1 ms to submit, 98 ms with the preview's 4 ms lead.
- Beyond the rule it needs 8 ms of restart lead and one transfer: 114 ms
  with transfers of 64 packets of 125 us, 110 ms with 32. The plans
  below queue 120 and 116 ms.
- The grant: an xHCI pipe is to hold 1,024 packets, 128 ms at 125 us.
  The plans take 960 and 928 packets. At 150 ms they would take 1,216.
- The pool: each millisecond is paid for twice, in the video core's
  buffers and in the adapter's bounce buffers.

The host test `camprmod.c` (`target_fits`) fails when the target, the
grant and the rule stop fitting together.

The limit settles the size of the transfers as well as their number. The
core first adds transfers up to the limit and only then doubles the
packets of each. A transfer buffer below 64 KB comes from the heap only,
one of 64 KB from the heap or from pages. The default pool, 3840 KB, has
1,536 KB of heap.

| High-speed alternate | 150 ms, limit 16 | 150 ms, limit 40 | 120 ms, limit 29 |
|---|---|---|---|
| 1,024 bytes a microframe (320 x 240) | 16 x 64 packets, 128 ms | 38 x 32, 152 ms: 32 KB buffers, too much heap for the default pool | 15 x 64, 120 ms |
| 2,048 bytes (Motion-JPEG 640 x 480) | 16 x 32, 64 ms, too short | 38 x 32, 152 ms | 29 x 32, 116 ms |
| 3,072 bytes (YUY2 640 x 480 at 30 frames a second) | 16 x 21, 42 ms, too short | 40 x 21, 105 ms, but no pool holds it | 29 x 21, 76 ms, too short |

So 320 x 240 fits the default pool, and Motion-JPEG 640 x 480 fits the
largest. A mode that needs the 3,072-byte isochronous alternate, as YUY2
640 x 480 at 30 frames a second does, is refused in this release whatever
the limit. At 40 transfers of 21 packets its heap need is three frames of
618,496 bytes, the pipe and its slot table, the core's descriptors and 40
transfer buffers of 64,512 bytes, 4,475,536 bytes with the heap's
headers, and its bounce buffers take 640 DMA pages. That is about 6,931
KB, more than the 6,728 KB the core window leaves the pool, so no split of
the pool serves it. At 29 transfers the listing leaves it out on the
timing. A capture asked all the same finds no room for the buffers before
the pipe's timing is looked at, so usb-uvc's is refused with the pool line.
The same size at a rate a smaller alternate carries is planned like any
other mode, and a camera that streams over a bulk endpoint has no such
queue and is admitted where its frames fit the pool.

The preview takes the frame buffer as `StartNow` does, with the frame
descriptor's size for the probe's: an uncompressed frame has at least its
exact size, and a Motion-JPEG frame is held between a quarter of a byte
and one byte a pixel, plus 65,536. usb-uvc's descriptor gives
Motion-JPEG 640 x 480 the size of YUY2, 614,400 bytes; held to 372,736 the
mode previews on the 2,048-byte alternate instead of the 3,072-byte one.
An uncompressed mode's alternate is chosen by its exact size, not by a
larger buffer the camera asks. A Motion-JPEG frame's size is only a bound,
so among its alternates one whose queue the timing admits goes before one
it refuses: the probe's payload then decides. Of the alternates that carry
an uncompressed frame, one whose queue the timing admits goes first too. As the core does, the
preview keeps an interface's first 16 isochronous alternates and the first
of those of one size, serves a reserved `bInterval` at the shortest
interval, takes only the endpoint the streaming interface's input header
names, and leaves out a packet size with reserved bits or a multiplier its
speed does not allow. The camera testing record lists each mode's least
heap, which the host fixture checks on the default and the largest pool.

A bulk camera's transfers take the size of its payload, which only the
probe says. The preview counts the least, 2 bytes, so a bulk mode is left
out only where it could not start at any payload. A start whose buffers do
not fit is refused with the pool line.

The adapter splits a class transfer into the core's own, but gives an
isochronous one whole. UHCI's core takes 4,096 bytes, so
`RDCUCL_Q_MAX_TRANSFER` answers that for a function with an isochronous
endpoint, and the preview plans with it: 4 packets of 1,023 bytes in 29
transfers, 116 ms. Before, the video core planned 16 packets there and the
pipe did not open. USB audio's largest format at full speed, 96 kHz in 24
bits, gains UHCI the same way.

The budget also counts what the controller's core takes for the pipe
(`rdcucamp.h`):

- High-speed isochronous on EHCI: a descriptor of 128 bytes in the pages
  and 8 bytes of heap for each packet of the grant, worked out as the core
  does from `RdcUsbIsoQueueMs` and the endpoint's interval. At the default
  320 ms that is 64 pages at 125 us, 41 at 250 us and 11 at 1 ms. Above
  the usual queue of 128 packets 50 more pages must be free at that
  moment; the bounce buffers may use them after. Without them the core
  gives the usual queue, which is enough from an interval of 1 ms.
- Isochronous on xHCI: 75,088 bytes of heap and one run of pages in a 64 KB
  window: at 125 us 10 pages, a ring of 1,024 packets with the ring pad;
  from 250 us 5 pages, since 512 packets are enough. With
  `RdcUsbIsoQueueMs` at 0 the core has its own shorter ring, counted at
  its longest, 4 pages with the ring pad, and the listing does not bound the plan by it: the start asks the
  pipe.
- Any other pipe but a bulk one on xHCI: 8,192 bytes of heap.
- But for xHCI, a request of 192 bytes at the pipe's open and one more for
  each transfer as it is first submitted, with 12 bytes for each packet.
  On xHCI a node of 192 bytes for each transfer submitted.

An isochronous pipe is made when the alternate is selected, before the
adapter's own blocks; a bulk one after them, but on xHCI at the
configuration, before the pool is looked at. The descriptors of these
pipes and of the usual EHCI queue, 8 pages at most, come from the core's
DMA pool, which keeps its pages for the next pipe, so they are not
counted. Where the budget cannot know, it counts the least.

The pool's estimate decides the listing alone. The camera may ask another
payload after the probe, and so another alternate that needs more memory
or less, so a start goes on whatever the estimate says and the core's own
allocations decide it. One that finds no room is refused with the pool
line, and so is one whose pipe got the usual queue for want of pages: on
EHCI that is the only reason for one, and on xHCI, which has others, the
estimate before the start must have found the pool short too. The timing
and the bus's rate decide the listing alone as well: a camera may choose
another payload or a longer frame interval in the probe, so a start is
checked against what it chose, with the pipe it opened. A mode whose
frame descriptor states no size is listed with the planned one.

A reserved `bInterval`
sizes the ring as the controller's core clamps it. `poolsplit.py` holds the figures to the pinned cores'
sources.

**Amendment of question 1170.** The requests come last and have the heap
alone. The large blocks before them took the heap first, to its end, so
whether a stream could start hung on what the last 64 KB buffer happened
to leave, and a device plugged in while a camera streamed could find no
heap. A block of 64 KB or more now leaves 32 KB of the heap
(`RDCU_BIG_KEEP`, `rdcu_big_alloc`) while the pages have a run for it, and
takes the heap all the same where they have none. In turn it leaves the
pages a run of 16 while the heap has a run, for the bounce buffers and controllers
that have the pages alone. The largest plan's
requests take 17,632 bytes. The 32 KB are counted after the block's
header, padding and unsplit tail, 48 bytes at most. `poolmodel.c`, the admission and
`poolsplit.py` follow the same rule.

In enhanced mode the 128 ms most of `RDCU_VXD_ISO_QUEUE_MS` is given to
every core but xHCI's, which keeps the queue DOS had. A full-speed pipe
holds a packet a frame: a ring of 128 ms is 136 packets, 8 transfers of the
sound's 16, and the sound, which queues 10 (160 ms), was refused at every
start on xHCI. Kept for a later version: the sound asking for fewer transfers
when a pipe's grant holds fewer than it queues, instead of being refused.

The pinned core grants an xHCI pipe at most 1,024 packets, 128 ms at an
interval of 125 us (`RDCU_CAM_XHCI_MOST`), and 510 to a camera's pipe
at a longer one, more than any plan holds there. The rule asks more than 94 ms and the pipe's
lead, which on xHCI is the controller's scheduling threshold in frames and
one more, 8 ms at most, so the grant admits the modes of a camera with
that interval. Before core 0.2.3.0 the cap was 510 packets, 63 ms, and no
such mode was offered on xHCI.

For an open pipe, the available time is the smaller of the controller's
granted packet count and the buffered packet count, multiplied by the
reported interval in microframes and by 125 us. The grant also bounds
one request. Admission requires strictly more than 93,000 us plus the
reported lead in milliseconds and 1,000 us to submit. EHCI and xHCI
admit the larger modes when the deep grant, buffers and pool cover them.

Admission also checks the bus's rate. An uncompressed frame (YUY2 at 16
bits a pixel, NV12 at 12) has an exact size, so in the preview the
frame's bytes over the frame interval must not exceed the packet's bytes,
less the smallest payload header of 2, over the service interval; both sides are compared in 100 ns units
without overflow. The preview's alternate is the smallest that carries
the frame in the frame's own time, or else the fastest, so a mode is
refused only where no alternate carries it. A Motion-JPEG frame's size is a bound, not a rate,
and is not checked. After the probe the rate is checked again, with the
frame interval the camera chose and the alternate the core took for its
payload. That alternate may be a smaller one than the preview's: a camera
that names a payload too small for its own frame rate is refused. The
payload itself is checked too: one larger than the
chosen packet means no alternate carries it, where the core takes the
largest. A stream the bus cannot carry is refused with the existing
timing line. On UHCI and OHCI, which grant deep queues (512 and 328
packets) past the 128 packets or fewer the core buffers there, this refuses every
YUY2 mode of usb-uvc at 30 frames a second (160 x 120 needs 1,152,000
bytes a second against 1,023,000), in the listing and at start. The MJPEG
modes are admitted.

When the controller grant is the timing limit, the
driver says "dos: camera mode needs N ms of queue, the controller granted
M ms; see /RTC" on one line. N is the timing threshold rounded up and M
is the grant rounded down to whole milliseconds. The existing timing
line applies when the host's buffers or preview limit the queue, and when
the bus's rate is short.

The host fixtures check below, at and above the timing threshold, the
two sources of the queue bound, the reported lead, the preview cap, the
rate's edge for YUY2 and NV12 at both service intervals, the payload
check, the frame buffer's sizes, and the splits of the default and the
largest pool.

## 13. Part B: the camera part of the enhanced mode driver (DRAFT)

Cameras in Windows 3.x in 386 enhanced mode are part of the first release, as a
part the user chooses (record 0010, section 23). `RDCUCAM.EXE` is the same
program: its calls reach the DOS driver's resident part through DPMI, which
hands them to the VxD while Windows runs. The VxD copies a frame as the camera
sent it; the program decodes it, as in standard mode.

`src/vxd/rdcuvcam.c` is the part. The camera code is the DOS image's
(`rdcucamh.c`, `rdcucamg.c`, `rdcucamp.c` in `src/common`, the video core). The
part's own:

- Every block of 4 KB or more that the video core takes while a camera call
  runs is whole pages of Windows' memory, given back at the stream's stop: the
  frames, the video core's buffer beside each transfer's DMA block, and their
  table. The heap (1 MB, and 512 KB for each xHCI) is left to the devices; a
  smaller block is the heap's, and so is one below 64 KB where the part's table
  of 72 blocks is full. A stream the video core
  restores inside a reset of its device (its `VdResetRestore`) is started
  outside the part's entries and takes these blocks from the heap, as before
  this section: a picture too large for the heap fails there, and the video
  core then keeps the camera busy until it is unplugged; a small one starts
  again out of the heap. Not changed: stopping it instead needs the reset's
  restore held back in the class table the camera's binding gives the video
  core. A restart the video core makes at a worker pass is the part's own and
  takes pages. Read from code.
- The admission weighs the free runs of the hand-over's DMA block for the
  stream's buffers, and 128 KB of a run stays free for a device that arrives
  later: after the probe, a start whose blocks left less is refused as short of
  memory. DOS lends the camera no memory of its own: the block is the 1,024 KB
  every start of Windows has, shared with the controllers and the other
  devices. A high-speed stream takes about 8 bytes of it for each byte of its
  alternate's payload in a microframe and each millisecond queued ahead: at
  120 ms, 480 KB at 512 bytes (15 transfers of 32 KB). At 3,060 bytes 120 ms
  would be 2.8 MB; the core asks its most, 29 transfers of 64 KB (1.8 MB,
  76 ms), which does not fit either. A camera that asks the large payload at
  every size was refused at every size.
- So a start tries the times ahead 120, 96, 64, 48, 32, 24, 20 and 16 ms,
  in turn, and takes the first whose blocks fit; each try is a probe and an
  allocation, given back when the try fails. The estimate before a try refuses
  it only where the mode has no frame size; the camera's own answer may ask
  less. A try whose pipe cannot be closed yet (a reset's gate) keeps its
  blocks: the stop is owed, as after a stop refused, its refusal is what the
  start answers, and no other time or rate is tried.
  A time whose transfers hold more packets than the controller grants is
  passed over, and where EHCI has no deep ring for want of pages that is a
  refusal for memory, in the listing too. The estimate refuses in the same way
  a time whose transfers hold more packets than EHCI's ring, the usual one of
  128 among them, and in enhanced mode it counts that ring's four pages, which
  the core's pool may have to take beside the 128 KB kept. The listing takes a
  mode that any of them takes. It assumes a
  lead of 4 ms: on an xHCI that states more, a mode that only the shortest
  times hold may be listed and then refused at its start. A rate refused at all of them
  is refused as short of memory where any was; of several rates, the last
  one's answer stands, as before. At 3,060 or 3,072 bytes a
  stream gets about 21 ms (8 transfers of 21 packets, 512 KB) on EHCI and on
  xHCI where the block has that room, less where it has not; a payload of
  512 bytes keeps 120 ms where the block has room for its buffers (480 KB),
  the ring and the 128 KB kept free. UHCI and OHCI streams are
  small enough for the long queue. DOS and standard mode ask 120 ms alone, as
  before.
- The admission assumes a pass at most 10 ms late, the time-out's own period,
  where DOS assumes 93 ms, beside the controller's lead and 1 ms to submit. An
  xHCI's lead follows its isochronous scheduling threshold (rdc-usb-core's
  `xhci_adapt.c`, the threshold in frames and one): 8 ms with a threshold of
  7 frames, as QEMU's states, so there a queue must be longer than 19 ms: at
  3,060 or 3,072 bytes nothing below 8 transfers passes, and where the block
  has not their 512 KB and the 128 KB kept free the stream is refused.
- A pass later than the queue loses the intervals in between: the video core
  marks the loss, drops the picture it was in, and submits again from where the
  bus is (its record 0106; question 833, as soon as the layer below can, no
  frame number asked). Nothing waits on the lost data, and the stream goes on.
- EHCI's core sizes each isochronous pipe's ring by `RdcUsbIsoQueueMs`, out of
  the same block: at 320 ms, 256 KB. In Windows the cores but xHCI's are given
  128 ms at most (132 KB), which holds the camera's queue. The xHCI core's ring
  for a pipe lies in one 64 KB window, at most 10 pages for 1,024 packets,
  whatever the queue asked, and it is given DOS's queue.
- A smaller alternate than the one the camera's payload needs is not forced:
  the video core chooses it, and a host has no setting for it. A lower rate or
  size asks a smaller payload of a camera that states one for each.
- Read by host models: `tests/win386/vcammod.c` for the part's own decisions
  and `tests/win386/vcamrun.c` for its streams over the pinned video core and
  the part's page allocator, at UHCI, OHCI, EHCI and xHCI, with payloads of
  3,060 and 3,072 bytes and by size, a block nearly full, passes 55 and 77 ms
  late and a queue run dry.
- Read in QEMU on Windows for Workgroups 3.11 (single emulator readings), with
  a `usb-uvc` camera made to ask 3,060 bytes at every size. 0.1.0.0 on EHCI:
  "Not enough driver memory for this picture size" at every size tried. With
  this section on EHCI, and on xHCI: a picture at each. A camera asking 2,048
  bytes on EHCI showed whole pictures at 640 x 480 in YUY2. On EHCI at 3,060
  bytes some uncompressed pictures of 320 x 240 and 640 x 480 showed bands out
  of place: a transfer of 21 packets ends inside a frame of the bus, where two
  transfer descriptors meet, and QEMU's EHCI runs each descriptor's eight
  microframes at once. xHCI, with the same transfers, showed whole pictures.
  That the bands are the emulator's order and not the driver's is supposed,
  not proven; a real EHCI controller is to be read.
- Passes with a camera streaming, the same readings: under 11 ms for nearly
  all, the longest 54 to 90 ms, a few over 30 ms in each 40 s, on the code
  before this section as with it. A period of 5 ms asked of VTD
  (`VTD_Begin_Min_Int_Period`) while the camera streamed changed none of
  this, so it is not asked. What makes the long gaps is not found. A pass
  later than the queue loses the pictures it falls in.
- A size refused for memory or bus room at the camera's own rate (the first it
  lists, the shortest interval) is tried at each of the next it lists, in DOS,
  standard mode and enhanced mode alike (`rdcucamg.c`): the mode is listed with
  the first rate the estimate takes, and a start begins with that one.
  Should it fail for memory or bus room, the start takes the next. A
  camera that lists one rate is refused as before. A camera that states a range
  of rates is tried at its least, default and most only, the list the video core
  gives. A mode's format is not changed: the camera program already takes
  Motion-JPEG before an uncompressed format of the same size.
- The stream of a virtual machine that ends is stopped. A stream no program
  reads for 10 s is stopped, as in DOS.
- With cameras not chosen (the hand-over's switch) the part registers nothing.

No camera control call exists in the interface, here or in
DOS.
