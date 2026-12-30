# 0035: Sound in DOS and in Windows 3.x real and standard mode

**Status: proposed.** Roadmap tasks 8.1 to 8.9, Phase 8, for the first release: the DOS driver, Windows 3.0 in real mode, and Windows 3.0 with the Multimedia Extensions and Windows 3.1 in standard mode. The 386 enhanced mode part comes with Phase 7 (question 1173; section 10). The first release waits for Phase 7. Its questions are the roadmap's 831 to 837, each decided under the maintainers' standing instruction (the words as at question 480), the recommended option taken, not the maintainers' own choice; an independent review checks them. Steps S6 and S7 have build targets, and step S8's installer support is implemented; the audio and MIDI cores are not yet in the image. Section 13 plans the remaining work with questions 1027 to 1031, decided under the standing instruction, an independent review agreeing. The file names are record 0001's, decided by question 11; every name this record adds and every string a user sees here is a draft (`AGENTS.md`, "Names" and user-visible strings).

**Its number.** 0035 and questions 831 to 837 were set aside for this record; no record numbered 0035 is on `dev`, whose highest is 0024.

**Rests on:** D3 and D23 (WINUSB's code arrives on the author's grant, its comparison recorded first), D4 (what is not USB left out), D6 and D25 (names), D8 (one body of code, thin front ends), D11 (the suffix ` (RDC)`), D16 (sound in DOS through a programming interface), D28 (WINUSB's front ends and tools start from its code), D34 (work returns and resumes), D36 (switches and INI files only), D37 (the General MIDI synthesizer carried); questions 1 (INI sections `RdcUsb...`, full keys), 31 and 48 (the pool from the measured budget), 114 (WINUSB's request block and code values), 117 (`RDCUWAPI.COM`), 221 (an array answered whole or not at all), 785 and 786 (the release split); record 0002 (the DOS driver: sections 3, 4.26, 8 and 9), record 0004 (the controller's interrupt and the RTC's faster poll), record 0005 (the settings check, section 12), record 0006 (the Windows 3.x front ends of real and standard mode, and how they reach the driver), record 0007 (the programming interface, which reserves `0050h`-`0057h` for sound), record 0013 (WINUSB 1.4-pre as studied).

At the core 0.2.2.0 pin (contract 0.46), DOS requests 320 ms of
isochronous capacity per pipe through `RdcUsbIsoQueueMs` by default. xHCI,
OHCI and, for high-speed pipes, EHCI size their queues from it within each
core's limits and report the granted capacity. Where memory is short, xHCI
and EHCI try their usual queue and OHCI refuses the pipe.
The class engine still sets its own queued target and transfer granularity.
See [the DOS pin record](../testing/dos-pin.md).

## What was read

WINUSB 1.4-pre (the snapshot of record 0013; read only, nothing copied into this record), each file by its SHA-256:

| File | SHA-256 | Read |
|---|---|---|
| `src/inc/winapi.h` (846 lines) | `28db0eb19e2bf4cb089ca10a32725788eddf7e0dd5b628b8870965f6605bf870` | 550-600 (the codes), 643-707 (the ring, the device, the mixer and its saved record) |
| `src/dos/winstor.asm` (7,747) | `277f5414891a80828c2f5430ae0524eff49812cc96e7d9c799bc9e37f302cf9b` | 6780-6784 (`CORE_POOL`), 7279-7344 (`load_vols`) |
| `src/core/aeng.c` (1,723) | `dfbe87913d521f920bdd16063275f7e5ca937541745db129770865ad487d7297` | 1-56, 218-366 (the saved settings, the devices), 491-620 (the latency, the playback service), 741-770, 1167-1190, 1519-1723 (the calls) |
| `src/core/usb.c` (1,161) | `5c6b6aba47a596c7fc3b078a0c3e2af3e218f26d79d6a00df552ca4378ecc879` | 555-630 (`usb_iso_start`, `usb_iso_late`, the service) |
| `src/core/usb.h` | `398208b6c3f0f79438d08934d14012a6b2088b90d7810e734a0af83dc18acd66` | 93-110 (`struct usb_iso`) |
| `src/core/uaudio.c` | `79c6d221237d84b8b2f648a1ea66a021fba8930ef60f23a54d70ad18a9ee8a9c` | 24, 1517-1650 (the streams opened), by a search for the feedback lines |
| `src/core/audio.h` | `f40afafd1973d17e2d8ec834ffd477d42d97e06e8f163e758272489470d089b6` | 110 and 138-139, by a search |
| `src/dos/platdos.c` | `243fdbd0613d5355ee51f157cdea98d7e497a63f331850de389f3db810a38f27` | 728-786 (`ent_sbtick` and its `#ifdef`) |
| `src/win/winsound.c` (2,055) | `bf5f05695c7503ea2ba17345d048ad7c1889856c3ec964d2f1fca47bfd7620af` | 1-60, 335-460 (the reserved places), 560-600 (the timer), 780-800 (the ring), 1510-1560 by a search |
| `src/win/winbeep.c` (948) | `b95c03f0e1dd801932887768e1669f14b2f08ff710db33a974057bdce27f28c2` | 1-40 |
| `src/win/winmix.c` (435) | `3e47954fbd58218709195fb451f43c15cdfd584ec9952d4fe02cb42e531fffbe` | 1-30, 225-260 |
| `src/tools/audtest.c` (1,009) | `25ff43a2e43934aec5d423cfa0d53e2c18e87728b9bd060dd27ddcd3932667b7` | 1-125 by a search, 540-612, 865-960 |
| `src/tools/wininfo.c` (482) | `a4f8e8e43070da4fbb11eb0b264df4b8aff9ad0e42072ea2817ae3d5c5ca05aa` | named only here; record 0036 reads its cameras |

rdc-usb-class-drivers at `dev` `3f08fa8`: `src/class/audio/README.md`, `rdcuauet.h` whole (the engine's host table, `struct aehost`), `rdcuauen.c` by its list of functions; its roadmap's tasks 1.3, 7.10 and 8.1 and its questions 213, 218, 350 and 360. rdc-usb-core: record 0063 as drafted on `wt/iso` at `2205b19` (section 4.1 below), with `src/include/usbos.h` line 69 and `usbnt.h`'s isochronous lines in the same worktree. This repository at `77d9b92`: `src/include/rdcuapi.h` (interface 0.5), `src/dos/rdcuos.c` 27-200 (the pool), records 0002, 0004, 0005, 0007 and 0013 at the sections named.

Not read: the bodies of `winsound.c`, `winbeep.c` and `winmix.c` beyond the lines named; `synth.c`; WINUSB's `MANUAL.md` again (the roadmap's reading of it stands); rdc-usb-class-drivers' MIDI core beyond its record's name. Nothing was run for this record.

## 1. What WINUSB has: the measure of parity

The roadmap's rows: USB Audio 1.0 and 2.0, USB MIDI output, the mixer program, the mixer settings kept across a restart, the Windows 3.0 sound driver in real mode, a device plugged in while running, sound in DOS with the sound test program, the General MIDI synthesizer; from 1.4-pre, every type I format, the vendor devices, and USB MIDI input ("The feature table", Phase 8).

- **The calls** (`winapi.h` 567-582): `0050h` `WINF_AUD_DEVS` (an array of `struct winauddev`, 64 bytes), `0051h` `OPEN` (`arg0` the device and the direction, `arg1` the rate, `arg2` the bits, channels and float; `buf` the ring's `seg:off`; `retlen` the stream), `0052h` `CTL` (start, pause, reset, close, the stream's volume), `0053h` `MIX` (a mixer control asked or set; `MX_SRC` the recording source, `MX_MUTE`), `0054h` `MIDI` (a short message in `arg1`, or bytes at `buf`; device `FFh` the synthesizer), `0055h` `SB` (WINAUDIO's Sound Blaster emulation), `0056h` `VOLS` (the saved mixer settings: 0 get, 1 set), `0057h` `DSNODE` (Windows 95, 98 and ME: a devnode), `0058h` `MIDIIN` (USB MIDI input: open, close, read), `0059h` `ISA` (WINAUDIO's ISA cards). The engine answers them in `aeng_api` (`aeng.c` 1638-1723), checking the format at the open (8, 16, 24 or 32 bits, float only at 32, 1 to 8 channels, 2,000 to 384,000 Hz; 1529-1530).
- **The ring** (`winapi.h` 643-655): a 32-byte header (`magic` `WINRING_MAGIC`, `47523357h`, `size` a multiple of the frame, `wr` and `rd` counting bytes without end, `pos` the bytes heard or recorded, `flags` underrun, overrun and device gone) and the data after it, in conventional memory. The program writes a playback ring and the engine reads it; the other way for recording. The engine finds it again at each service by its `seg:off` (`ringp`, `aeng.c` 131-136) and checks only its magic and size.
- **Mixing and latency** (`aeng.c` 491-499): the engine mixes ahead of the device by 400 ms on the DOS core and 70 ms in the VxD, 40 ms on DOS only when the RTC drives it, which WINUSB's USB package never sets (`aeng_lowlat` is called only from `ent_sbtick`, `platdos.c` 774-785, inside `#ifdef WIN_AUDIO` from line 728 to 786); a run that came late adds 20 ms, up to 200 ms more (581-582).
- **The isochronous stream on DOS** (`usb.c` 555-591): "the DOS core runs every timer tick (55 ms), the VxD every 10 ms", so a stream keeps 150 ms of packets ahead on DOS and 40 ms in the VxD, in 16 to 1,024 packets and at most 256 KB, fewer when memory is short; a stream that ran dry goes 10 ms further ahead, up to its packets (`usb_iso_late`, 611-619).
- **The saved mixer settings** (`aeng.c` 225-302; `winstor.asm` 7279-7344; `audtest.c` 877-901): a record for each device, keyed by a CRC of its name and ids, the six volumes, the source and the mute (`struct winvolrec`, 32 bytes); the DOS driver reads `WINUSB.VOL` from its own folder at INIT and gives it to the engine with `WINF_AUD_VOLS` set; `AUDTEST MIX` writes the file, finding the folder in WINUSB's control block (`cbp->vxdpath`). On Windows 3.x `WINMIX.EXE` keeps the volumes in `SYSTEM.INI` `[winsound.drv]` `Volume<core>.<device>` (`winmix.c` 235-250), which `WINSOUND.DRV` sets again when Windows starts (`winsound.c` 1510 and after).
- **The front ends.** `WINSOUND.DRV` (`winsound.c` 1-13): the MMSYSTEM driver of Windows 3.1 and of Windows 3.0 with the Multimedia Extensions, wave out and in, MIDI out and in, auxiliary volumes; each stream a ring from `GlobalDosAlloc` of about 250 ms, 8 to 60 KB (780-800); a 10 ms multimedia timer moving data between the program's buffers and the rings (583-600); in standard mode the driver reached by a simulated real-mode INT 2Fh. Two reserved places for USB devices plugged in after it loads (`USBSLOTS`, 344-352). `WINBEEP.DRV` (`winbeep.c` 1-10): Windows 3.0's `SOUND` driver, MessageBeep and the old voice calls on the synthesizer, and in real mode, where the Multimedia Extensions do not run, the system sounds of `WIN.INI` played by the driver. `WINMIX.EXE` (`winmix.c` 1-3): the volumes and the source.
- **The sound test program** (`audtest.c` 935-955): devices listed, a tone, a WAV file played and recorded, MIDI, MIDI input, the mixer shown and set, the Sound Blaster and ISA parts of WINAUDIO; a ring of 32,768 bytes (15, 549-577).

### 1.1 What is wrong in it, and whether WINUSB 1.4-pre solved it

Read in the source, not run.

| | Defect or limit | WINUSB 1.4-pre | Here |
|---|---|---|---|
| A1 | A DOS program that ends without closing its stream leaves the engine reading the freed ring until its magic changes (`ringp` checks the magic and the size alone) | Not solved: the check is 1.4-pre's | Section 3, question 832: the memory block that holds the ring and its owner kept, the stream closed when the block is freed or changes hands |
| A2 | The tool finds the settings file's folder in WINUSB's control block, which this repository does not show (record 0007, section 3.2) | - | Section 5: the path answered by the call |
| A3 | `SYSTEM.INI` `[winsound.drv]` keys are not named as question 1 asks | - | Section 5: one file of this repository's for DOS and Windows |
| A4 | `winbeep.c` `Disable` and `wav_free` (SHA-256 `b95c03f0e1dd801932887768e1669f14b2f08ff710db33a974057bdce27f28c2`): the ring is freed after `AC_CLOSE` is asked, whatever the engine answered, a busy refusal included, so the engine may go on reading memory Windows gives back | Not solved: the code is 1.4-pre's | Section 6: the ring freed only after the engine took the close; where it never does, detached by its header (section 3) and kept |
| A5 | `winbeep.c` `DoBeep` and `OpenSound` (the same file): the synthesizer's path is taken wherever the DOS core answers (`need_timer`), whether or not a synthesizer plays, so MessageBeep is silent where none does | Not solved: the code is 1.4-pre's | Section 6: the device list read for a synthesizer that is there first; the PC speaker for a beep, `S_SERDVNA` for the voices else |
| A6 | `winbeep.c` `wav_play` (the same file): a read of the WAV data shorter than asked, from a file that shrank or an error, goes on into the next block, so a block may hold part of its length and the length played may end inside a frame, which the ring's filling never sends | Not solved: the code is 1.4-pre's | Section 6: a short read ends the sound at what was read, cut to whole frames |
| A7 | `winbeep.c` `wav_fill` (the same file): a sound is over only once all of it was played, so a device removed during it, whose counters the engine no longer moves, leaves it playing and its close never asked | Not solved: the code is 1.4-pre's | Section 6: the ring's `RDCU_RF_GONE` ends the sound, and it is closed as any other |
| A8 | `winbeep.c` `wav_stop` and `wav_free` (the same file): a sound that ends holds its blocks and its ring until the next sound or Windows' end | Not solved: the code is 1.4-pre's | Section 6: given back at the driver's next call from a program; held until then, a stated limit |

## 2. The calls (question 831)

Record 0007, section 3.4, reserves `0050h`-`0057h` "WINUSB's codes but `WINF_AUD_SB`". At 1.4-pre WINUSB uses two codes more, `0058h` and `0059h`. Proposed:

| Code | Name (draft) | Here |
|---|---|---|
| `0050h` | `RDCU_FN_AUD_DEVS` | `struct rdcu_auddev`, WINUSB's 64 bytes; answered whole or `RDCU_E_SMALL`, as question 221 does for every array |
| `0051h` | `RDCU_FN_AUD_OPEN` | WINUSB's arguments and bounds; the ring's rules are section 3 |
| `0052h` | `RDCU_FN_AUD_CTL` | WINUSB's five controls |
| `0053h` | `RDCU_FN_AUD_MIX` | WINUSB's controls; a change also updates the device's saved record (section 5) |
| `0054h` | `RDCU_FN_AUD_MIDI` | WINUSB's; `FFh` the synthesizer (D37) |
| `0055h` | none | Never given: WINAUDIO's (record 0007, section 3.4); `RDCU_E_BADFN` |
| `0056h` | `RDCU_FN_AUD_VOLS` | 0 get, 1 set, as WINUSB; 2, new, the settings file's path (section 5) |
| `0057h` | `RDCU_FN_AUD_DSNODE` | Reserved for Phase 11 (Windows 95), release 2; `RDCU_E_BADFN` until then |
| `0058h` | `RDCU_FN_AUD_MIDIIN` | WINUSB 1.4-pre's: the roadmap's added row "USB MIDI input"; the reserved range widened to `0050h`-`0058h` |
| `0059h` | none | Never given: ISA cards are not USB (D4); `RDCU_E_BADFN` |

The errors are the interface's (WINUSB's values, record 0007, section 3.4). While Windows in 386 enhanced mode has the controllers, or the driver stands aside, every sound call answers `RDCU_E_AWAY` (question 118) and every open stream is stopped with `RF_GONE` set in its ring at the hand-over (record 0002, section 4.16): the program sees its device gone, as at an unplugging, and opens again after Windows' exit. The codes keep WINUSB's values, so `RDCUWAPI.COM` passes them through unchanged (question 117); what WINUSB's own sound programs read of WINUSB's control block beyond that is not read here. The interface's next minor at the build that adds them: the DOS image publishes interface 0.13.

## 3. The rings in DOS memory (question 832)

WINUSB's ring layout kept as the class engine reads it (`rdcuauet.h`, `struct winring`), with its magic this repository's: record 0001, section 5.2, names `RDRG` for WINUSB's `WINRING_MAGIC`, decided by the maintainers' answer to question 11 ("Accept all as proposed"). The class engine compares the magic with its own constant, WINUSB's value (`rdcuauen.c` `ringp`, 157-162); so the engine is asked to take the magic from its host's table (`struct aehost`), a change for rdc-usb-class-drivers' task 7.10, before step S2. The host holds these rules before the engine is given a ring (`struct aehost`'s `ring`):

- **Where.** The header and the data wholly below 1 MB (`seg * 16 + off + 32 + size` at most `100000h`) and within the one segment the program gave (`off + 32 + size` at most 65,536; `AUDTEST` starts its ring at offset 0 so that "the header must not wrap around a segment", `audtest.c` 549-560), `size` a multiple of the frame. The image reads it at its linear address, as it reads a call's buffer now (record 0007, section 3.3). In Windows standard mode the front end's ring comes from `GlobalDosAlloc`, fixed while the stream is open.
- **DOS memory chain.** On a foreground sound open with DOS idle, the shell reads the UMB link state with INT 21h function 5802h. It finds the conventional terminator with the upper chain unlinked, checks that linking with function 5803h extends that chain, and restores the original state before the image runs. The image may follow that exact edge from a still-linked conventional chain into the upper chain even if DOS keeps the two chains unlinked. Open and each service check the live MCBs, the owner and the full ring span. DOS's link block, the conventional chain's last block (at segment `9FFFh` where there are upper blocks), is the one block below the upper chain that may end above conventional memory, and only where its end is the upper chain's first block as the shell found it. INIT reads the page frame once with INT 67h function 41h when an EMS manager is present (its device name `EMMXXXX0`): a V86 memory manager is loaded before this driver or not at all, since INIT needs its VCPI server. Any ring that overlaps the reported 64 KB page frame is refused, at the open and at each service. **New assembly** (D43): the read of the link, `wh_memory` in `src/dos/rdcuwcb.inc`, copied at INIT into memory of its own outside the shell (section 14.7, "As built") and called through the resident entry `aud_memory` on the foreground `RDCU_FN_AUD_OPEN` path when DOS is safe; this bullet is its record (record 0002, section 4.1). `shellapi.py` runs it with fake INT 21h and INT 67h services, and `audring.c` holds the image's walk for conventional, upper and page-frame rings.
- **Who writes what.** The program writes `wr` (playback) or `rd` (recording) and the data; the engine the other counter, `pos` and `flags`. Each counter is a 32-bit count without end, taken modulo `size`. Both directions are kept whole. At each service the DOS host also holds each counter, taken modulo `size`, on a whole frame and the unsigned difference `wr - rd` at most `size`, which stays true across the 32-bit wrap. The engine writes its counters with interrupts off; a 16-bit program reads such a counter as two words, which a service between them can tear, so this repository's programs and front ends read it until two reads agree. The program publishes its own counter in one store the service cannot split: a single 32-bit store (the 386's operand-size prefix; D9 makes a 386 the least processor) or, where its compiler gives none, the two words written between `pushf`/`cli` and `popf`; the data is written before the counter. The user documents ask the same of other programs. The host test models a service between the two word stores and between the two word reads.
- The early closure still applies to a frame size that does not divide 2^32. The host closes the stream when the write counter is within one ring of wrap, before a service can cross it. It also refuses a supplied cursor whose residue is off a frame, including one already past wrap where the write counter is small again and cannot trigger the early closure. At the merged pin the engine derives each frame offset from its shared 32-bit counter and splits a frame at the physical ring end. This fixes the out-of-bounds access for which the closure was introduced. The frame-aligned running offsets of rdc-usb-function-drivers commit `97ed76dd` are absent at this pin. The resulting placement follows the per-frame modulo rule of `fc66c973`.
- The Windows sound driver copies a run of bytes from one counter-derived offset before recalculating it. A 61,440-byte ring with six-byte frames and counters starting at `FFFFFFF0h` puts the fourth frame at offset 2 in the engine and at 16,386 in a bulk copy. The pinned engine fixture `rdcuaubq.c` passed with per-frame offsets. Using bulk placement for the first six-byte playback batch, or bulk readback for the first six-byte capture batch, failed 253 exact PCM checks in each altered copy. The early closure prevents that disagreement in these streams. The raw cursor, ownership, extent and unsigned backlog checks remain part of the DOS ring admission.
- **Its life.** From `RDCU_FN_AUD_OPEN` to `AC_CLOSE`. At each service the host checks the magic and the size, as WINUSB does, and the stream stops where they changed. And (A1), in part: at the open the host finds the DOS memory block that holds the ring and keeps its segment, owner and size; at each service it reads that block's header again, and a block whose signature or owner has changed, or whose size no longer holds the whole ring, closes the stream, `RF_GONE` set where the header still reads as a ring. A ring in memory no DOS block holds (above the last arena) is refused at the open. **How the block is found:** DOS's memory arena chain, from the segment of the first arena at offset -2 of the List of Lists (INT 21h function `52h`), each arena a paragraph of signature (`M`, `Z` the last), owner (the PSP, 0 free) and size in paragraphs; this is an undocumented internal of DOS, as Ralf Brown's Interrupt List describes it for INT 21h `52h` and the memory control block, and the driver already reads the List of Lists for its drive letters (record 0002, section 4.9). It is used because DOS's documented memory calls (INT 21h `48h` to `4Ah`) answer only for the caller's own blocks, and no documented call says whether another program's memory is still its own (`AGENTS.md`, "What not to do"). **Limits, written as such:** a block freed and given again between two services to the same owner with the same size is not seen; a ring inside a block that stays with its owner after the program stops using it (a resident program, or Windows' own arena, below) is not seen; between two services the engine may read memory freed since the last one, for at most one service, as WINUSB's engine may for as long as the magic lasts. The host test covers a block freed, a block given to another owner, a block shrunk below the ring, a block freed and given again (the limit, shown as not seen), and a ring above the last arena.
- **Windows' standard mode.** `GlobalDosAlloc` takes the ring from memory Windows already holds, so the block's owner does not change when a Windows program ends; the front end closes its streams at `DRV_FREE` and in its exit procedure.

## 4. The timing the DOS host gives an isochronous stream (question 833)

What the host can give, from records 0002 and 0004:

- **A deferred run** at every admitted chance: INT 08h when DOS is safe, 18.2 a second, 54.9 to 55.0 ms apart (record 0004, its baseline's table); INT 28h on every idle call of DOS; INT 16h at most once a tick while a program waits for a key; after every synchronous request into the driver. With `/RTC`, the RTC's periodic interrupt besides, read at 173 to 195 faster polls a second in QEMU (record 0004, stage 2), four a tick on a processor without a time stamp counter. With `/IRQ` (a draft, not read in a guest) a controller's interrupt.
- **No bound while DOS is unsafe:** a long call inside DOS (a copy to a disk of another driver) holds every chance off; flags and times are kept and served at the first chance (record 0002, section 3). Isochronous data beyond what was queued is lost then.
- **The length of a call:** every core call runs with interrupts off from entry to return (record 0004); the longest read was 38.0 ms in the image, under TCG, at the host's busiest (record 0002, section 4.26, question 208).
- **The clock:** `OsTimeMs` (`usbos.h` 69), the time stamp counter calibrated against the PIT, or the PIT clock on a 386 or 486 without one, wrapping at 2^32 ms (record 0002, sections 4.20 and 4.43).
- **Memory:** the pool's pages are physically contiguous (`rdcuos.c` 137-139), so an isochronous buffer needs no page list.

So, at the timer's rate and while DOS is safe, a stream is serviced at least once in about 93 ms: an estimate, 54.9 ms between timer polls plus the longest call read, 38.0 ms, both earlier emulator readings without sound; a call that carries the audio core's work has not been measured, and no maximum is established by them.

**150 ms is a target, not a capacity.** WINUSB asks 150 ms on DOS (`usb.c` 567) and then cuts it to what its packets hold: `npkt` is `ahead / period + 8`, held to 16 to 1,024 packets and to `maxbytes` (256 KB unless the class sets it), and the ahead time becomes `(npkt - 8) * period` (568-582). At a period of 1 ms (full speed, an interval of one frame) 158 packets hold 150 ms; at 125 microseconds (high speed, an interval of one microframe) the 1,024-packet bound gives 127 ms; and the byte bound gives less where `npkt` times the packet size passes 256 KB (at 192 bytes a packet, 48 kHz stereo 16-bit at full speed, 158 packets are 30,336 bytes, inside it; a high-bandwidth endpoint is not). On this host the pipe's own capacity bounds it as well (section 4.1, M1 and M5).

Proposed (question 833, option (a)): the DOS host's glue asks the class engine and its stream code for WINUSB's figures (`struct aehost`'s `lat` 400 ms, `latlow` 40, `cush` 120, `cushlow` 15, the values `rdcuauet.h` gives for DOS); each isochronous stream asks 150 ms, the packets and bytes it gets computed as WINUSB's and bounded by its pipe; 10 ms more after each late restart up to what it holds, as `usb_iso_late`; the RTC's faster poll only with `/RTC`, as record 0004 has it, and then `latlow`. **Admission:** a stream opens only where what it holds, less the core's restart lead and the stream code's own time from a completion to its next submit, is above the host's service lateness, the largest measured so far, with the stream code's time the largest refill measured; the open is refused with a log line otherwise. Until task 8.1's measurement with the audio core in the image (section 9) gives that lateness, the 93 ms estimate stands for it, marked as an estimate in the log and the user documents.

### 4.1 Input for rdc-usb-core's record 0063, and where it does not meet this host

Record 0063 as drafted (`wt/iso`, `2205b19`) asks each host to measure its lateness and size the owner's queue from `RdcuPipeIsoInfo` (its section 4.6). This host's figures are above. Where the draft and this host do not meet:

| | Record 0063 | This host | Asked |
|---|---|---|---|
| M1 | The interim xHCI core keeps Start Isoch ASAP, gives no `RDCU_CTL`, has no frame axis (its sections 2 and 3) | The DOS image builds the interim xHCI core, not `src/xhci` (record 0002, section 4.6) | That record says what the interim core's pipe holds (its ring's packets, in frames), so that a DOS owner sizes 150 ms against it; or that the DOS host waits for record 0061's step 4 for xHCI sound |
| M2 | `RdcuCtlFrame` and `RdcuPipeIsoInfo` are the contract's, through `rdcufront.c`; step 2 appends the axis to `USB_HC` and the policy to `USB_XFER`, with no entry on the seam (its sections 4.2 and 9) | The DOS host, and rdc-usb-class-drivers' adapter beneath its cores, are on the interim seam (record 0002, sections 4.40 and 4.44; that repository's question 50) | A seam entry giving a pipe's limits (`MaxPackets`, `Lead`, `Span`, the frame) in step 2, or the DOS host's streams ASAP only with the queue sized from figures the record states per core |
| M3 | Rule 5's guard reads `RdcuSvcClockMs` (its section 4.1) | The seam's clock is `OsTimeMs` (`usbos.h` 69) | The record names the seam's clock for the cores on the seam |
| M4 | A stream restarted late is "noted late as today" (its section 4.4); `RdcuIsoPlace` returns whether it was, but section 4.7 gives the owner no such mark | WINUSB's DOS stream goes 10 ms further ahead after each late restart (`usb_iso_late`) | The mark in the completed transfer (a flag, or `StartFrame` against the owner's expected frame stated as the way to tell) |
| M5 | EHCI: 128 descriptors a pipe, `MaxPackets` "from its 128 descriptors" (its section 5) | 150 ms queued; at full speed behind a transaction translator, or high speed at an interval of one microframe, 128 descriptors are 128 frames if a descriptor holds a frame (inferred from EHCI 1.0, section 3.3, not read in `hcehci.c`) | The pipe's capacity stated in frames as well as packets; and whether a host may ask more descriptors |
| M6 | Rule 2 for readings within half a lap, rule 5 for a reading made later (its section 4.1) | No run for seconds while DOS is unsafe | Agrees: rule 5 covers it. Asked only that the record's test of rule 5 include a gap of several seconds |
| M7 | No new host service (question 1312); a transfer's end by its last packet's interrupt or the host's poll | Polled without `/IRQ`; the poll as above | Agrees; nothing asked |

M1 to M5 are gaps or requests against the draft at `2205b19`; M6 and M7 agree. Where they meet: the packet list, ASAP placement with an 8-frame restart, `Span` 900 frames against 150 ms, contiguous buffers (no page list on the three cores' isochronous pipes), a transfer's status and each packet's.

## 5. The settings file for the mixer (question 834)

WINUSB keeps a binary file for DOS and `SYSTEM.INI` for Windows 3.x (section 1). The names are decided already (record 0001, sections 5.1 and 5.3; question 11, "Accept all as proposed"): the file is `RDCUSND.VOL`, beside the driver, and the Windows volumes' section is `[rdcusnd.drv]`; the keys within the INI sections were left open there and are question 1's (sections named `RdcUsb...`, full keys). This repository's drivers read switches and INI files only (D36, D6). Proposed, the form only:

- **One file,** `RDCUSND.VOL`, in the folder `RDCUCORE.BIN` is loaded from, used by DOS and by Windows 3.x in real and standard mode alike, since there the DOS driver is the one that keeps the settings. `SYSTEM.INI`'s `[rdcusnd.drv]` is not used in real and standard mode; it stays for 386 enhanced mode with Phase 7, where the enhanced mode driver keeps the devices.
- **Its form, INI text,** so that the driver reads an INI file only (D36) under the decided name: a section for each device, `[RdcUsbMixer.XXXXXXXX]`, the eight hexadecimal digits the device's key (WINUSB's: a CRC-32 of its ids and name, `aeng.c` `vol_key`); the keys `RdcUsbMixerName` (the device's name, written for a reader and not used), `RdcUsbMixerMaster`, `RdcUsbMixerWave`, `RdcUsbMixerSynth`, `RdcUsbMixerInput`, `RdcUsbMixerCd` and `RdcUsbMixerLine` (two decimal numbers, left and right, 0 to 65,535), `RdcUsbMixerMute` (0 or 1) and `RdcUsbMixerSource` (`MIC`, `LINE`, `CD`, `AUX`, `MIX` or `NONE`). At most 16 devices, WINUSB's `MAXVREC`; a seventeenth replaces the oldest.
- **Read** at INIT: the shell reads at most 8 KB of the file into memory INIT discards (the bound checked against that buffer when built), after the image has started, and the image's parser (`src/common`, written new, with a host test of every line form, a key not known logged and passed over, a value out of range taken as the nearer bound) makes the records. The engine of rdc-usb-class-drivers keeps no saved settings (no `vrec` or `VOLS` in `src/class/audio` at `3f08fa8`), so the records are the DOS host's: applied through the engine's `aeng_mix` when a device with that key arrives, updated by every `RDCU_FN_AUD_MIX` that sets.
- **Written** by the programs, never by the driver, as WINUSB: the sound test program after a `MIX` setting and the mixer program after a change, each asking the records (`RDCU_FN_AUD_VOLS` 0) and the file's path (`RDCU_FN_AUD_VOLS` 2, new: the path the shell read from, zero-terminated, at most 128 bytes), and writing the whole file. The writers share one formatter, a C file built for both 16-bit programs. Question 967 superseded this plan. Section 13.6 records the separate settings files and writers as built.
- **A device's own mute and levels:** a USB device may start muted and would play silence. At every arrival the driver switches the playback mute off, every channel that has the control, unless a saved record leaves the device muted; a device without the control answers so, and a refused request stops nothing. The capture mute is switched off at every arrival the same way; a record keeps no capture mute. The volume controls are not written by an arrival: the engine would give a new device full volume (0 dB), so what it owes is cancelled and the engine takes the device's own playback and capture levels, which the mixer then shows; where its channels differ, the quietest, so that no later write of that one value makes a channel louder. A level below -96 dB is shown as -96 dB. A level that cannot be read is held at the mixer's least. A saved record writes the user's levels; a mute the user saved is applied again. The order is levels first, then the mute. A mute the user sets (`RDCU_FN_AUD_MIX` with `RDCU_MX_MUTE`) or a record restores reaches the device's own control as well as the engine's mix (`rdcuaubd.inc`, `rdcu_audio_mute`). Windows' enhanced mode keeps no records (`rdcuvsnc.c`): there a device's level is what it reports after its enumeration and it is unmuted, also where the user had muted it in DOS.
- **Checked:** record 0005's settings check reads the parser's literal keys as a fourth kind, each documented in `docs/using/` and listed as written by the programs, not the installer.

The DOS shell shares 1,280 bytes of INIT storage between the end of the 8 KB mixer settings buffer and the start of the 4 KB disk scratch buffer. The image load and page-table setup use disk scratch first. The serial CODE backup occupies the start of the settings buffer, outside the shared span, and is restored after setup. The settings file then uses the entire 8 KB and the image parses it during `RDCU_E_INIT`, before the shell reads BIOS sectors for the boot scan. Assembly checks keep both serial source templates beyond the settings buffer and keep the CODE backup clear of disk scratch. Both file and scratch capacities are kept. The four-port staging model checks the remaining room and the template backup, and the INIT model checks the settings read.

## 6. The front ends in real and standard mode (question 835)

Thin front ends (D8): each holds the system's interface and calls the DOS driver; no device-kind logic. Each reaches the driver as record 0006's mouse driver does: by INT 2Fh in real mode, by DPMI function `0300h` in standard mode, the request and its buffer in conventional memory from `GlobalDosAlloc`.

- **`RDCUSND.DRV`** (draft) from `winsound.c` by a range map: the MMSYSTEM driver for Windows 3.1 in standard mode and Windows 3.0 with the Multimedia Extensions in standard mode; wave out and in, MIDI out and in, auxiliary volumes; two reserved places for a device plugged in after it loads, as WINUSB keeps (`USBSLOTS`), so task 8.5's reserved places are WINUSB's two. Left out: the parts for WINAUDIO's devices, the VxD entry (386 enhanced mode, Phase 7) and the Windows 95 devnode paths (Phase 11). Its volumes in `RDCUSND.VOL` (section 5), not `SYSTEM.INI`. Each call of the DOS driver is one transaction with the timer's service, which serves nothing until it is over, so a request, its payload and its answer are never replaced under another caller; a control or MIDI message the engine refuses as busy is asked again from the timer, a buffer is acknowledged only once the engine took it or refused it for good (which a later call reports), and a MIDI stream of the synthesizer sends to `FFh` (`RDCU_FN_AUD_MIDI`) while its entry keeps the audio device's id for the mixer. The name the Control Panel shows carries ` (RDC)` (D11).
- **`RDCUBEEP.DRV`** (draft) from `winbeep.c`: Windows 3.0's `SOUND` driver, in real mode and in standard mode with or without the Multimedia Extensions: MessageBeep and the voice calls on the synthesizer, the system sounds of `WIN.INI` in real mode (task 8.6). Not for Windows 3.1, whose own sound driver it does not replace. MessageBeep and the voices take the synthesizer only where `RDCU_FN_AUD_DEVS` answers with a device that is there and has it (A5); else a beep is the PC speaker's and `OpenSound` answers `S_SERDVNA`, so that a DOS driver with no sound calls, no device or no synthesizer never silences a beep. At Windows' end (`Disable`) a playing stream's ring is freed only once the engine has taken its close, asked for up to 5 seconds; where it never answers, the ring's magic and size are changed, which stops the stream at the host's next service (section 3), the close is asked 5 seconds more, and the ring is kept, never freed (A4). A system sound whose stream the engine does not start (its start asked again while busy, for up to a second) is closed as any other and reported not played, so that the beep sounds instead; and at `Disable`, before the timer that ends each note is killed, the music is stopped, what is queued dropped, and every channel the driver sounds on (the four voices, the noise's and MessageBeep's) given All Sound Off and All Notes Off, each asked again while busy, for up to five seconds in all (a stated limit: where the engine refuses every remaining message that long, a note it took earlier may sound on, since the driver ends with Windows and keeps no way to ask again). Where the MIDI out queue fills while the engine is busy, it drops what it holds and owes every one of those channels the same silence, sent before anything queued after it, so that no lost note-off leaves a note sounding. Each voice entry sets the pitch bend at its start (its own for a frequency, the centre for a note) and puts it back to the centre at its end, so that no frequency's bend outlives it; and `WaitSoundState` reports the queues empty only once every message the voices made has been answered, `StopSound`'s note-offs included, and not at all where its wait runs out. `StopSound` and `CloseSound` silence the noise's channel with the voices' and clear its note, so that nothing the voice calls started outlives them. A system sound's WAV data is read in whole blocks; a read shorter than asked ends the sound at what was read, cut to whole frames, so that every frame read is played (A6). A sound is over once all of it was played or where its device is gone (the ring's `RDCU_RF_GONE`), and is then closed as any other (A7). Its memory, its blocks of the file and its ring, cannot be given back at interrupt time, where the timer ends it; it is given back at the driver's next call from a program (any voice call, `MessageBeep`), the next sound or `Disable`, and held until then (a stated limit: at most 512 KB of blocks and the ring of one sound) (A8).
- **`RDCUMIX.EXE`** (draft) from `winmix.c`: the mixer program, its saving changed to `RDCUSND.VOL`.
- **In real mode on Windows 3.0** only `RDCUBEEP.DRV` and `RDCUMIX.EXE` load; the Multimedia Extensions do not run there (`winbeep.c` 9-10).

The file names `RDCUSND.DRV`, `RDCUBEEP.DRV` and `RDCUMIX.EXE`, and the module names `RDCUSND` and `SOUND`, are record 0001's (sections 5.1 and 5.2), decided by question 11.

Windows for Workgroups 3.11 comes with 386 enhanced mode in Phase 7 (section 10); that it has no standard mode is not read here.

### 6.1 The wave stream's control state machine

`RDCUSND.DRV` asks the DOS driver for three controls of a wave stream: START, PAUSE and RESET (CLOSE ends the stream and is the caller's own retry, and the driver's shutdown at Windows' end asks its RESET directly, holding the gate and removing the stream before it lets go). The engine may refuse any call as busy, and a call refused as busy is asked again from the timer. One state machine, in `src/sound/rdcusndd.c` (`snd_w_op`, `snd_w_tick`, `snd_w_autostart`) and used for playback and recording alike, decides every control, so that the application's calls, the timer's service and the engine's refusals cannot be interleaved into an order the application never asked. Every call and the timer's service run under the transaction gate (section 6, first bullet), so each is one step of the machine.

State of a stream: `started` (the engine runs it), `paused` (the application paused a playback or stopped a recording), `preset` (a RESET the engine refused as busy is owed), `pctl` (a START or PAUSE the engine refused as busy is owed, at most one), and `gone` (the engine refused for good, or the device went).

Rules:

- **R1** While a RESET is owed, only that RESET is asked: a START wanted then is noted in `pctl` and asked by the timer once the RESET was taken, in the same tick or a later one. A PAUSE is never wanted then, since the stream is not started.
- **R2** A RESET asked is always asked, and it voids every control owed and the `started` and `paused` marks.
- **R3** `started` follows the engine's answers only: a START taken sets it, a PAUSE taken clears it, a control refused as busy changes nothing of it; a RESET asked clears it (R2).
- **R4** At most one START or PAUSE is owed (`pctl`: wanted and not yet taken, whether refused as busy or deferred behind a RESET), the last wanted, besides an owed RESET.
- **R5** A pause or stop of a stream not running drops a START owed; a START wanted of a running stream drops a PAUSE owed, since the engine never paused it.
- **R6** A refusal for good of any control sets `gone` and voids every control owed; a gone stream asks nothing but a RESET.

Invariants after every call and every tick: **I1** `preset` implies not `started` and no PAUSE owed; **I2** a START owed implies not `started` and not `paused`; **I3** a PAUSE owed implies `started`.

The states and what each operation does there. T is the engine taking the control asked, B its refusing it as busy; "tick" is the timer's service; a control not named is not asked.

| State | started, paused, owed | data, START (recording) | restart | pause, stop | RESET | tick |
|---|---|---|---|---|---|---|
| A idle | 0, 0, none | START: T to C, B to B | no change | to E | T to A, B to F | none |
| B START owed | 0, 0, START | START again: T to C, B to B | no change | START dropped, to E | T to A, B to F | START: T to C, B to B |
| C running | 1, 0, none | no change | no change | PAUSE: T to E, B to D | T to A, B to F | none |
| D PAUSE owed | 1, 1, PAUSE | START (recording) drops the PAUSE, to C; data: no change | drops the PAUSE, to C | PAUSE again: T to E, B to D | T to A, B to F | PAUSE: T to E, B to D |
| E paused | 0, 1, none | START (recording) clears paused and asks START: T to C, B to B; data: no change | clears paused and asks START: T to C, B to B | no change | T to A, B to F | none |
| F RESET owed | 0, 0, none, RESET owed | START noted, to G | no change | to H | RESET again: T to A, B to F | RESET: B to F; T to A |
| G RESET owed, START noted | 0, 0, START, RESET owed | START noted again | no change | START dropped, to H | T to A, B to F | RESET: B to G; T, then START: T to C, B to B |
| H RESET owed, paused | 0, 1, none, RESET owed | START (recording) or restart clears paused and notes START, to G; data: no change | clears paused and notes START, to G | no change | T to A, B to F | RESET: B to H; T to E |

After the application's operation in A, B, C, D or E the control is asked at once; in F, G and H nothing is asked but a RESET. Playback's own start once there is data (`snd_w_autostart`, after the timer has served the ring) owes a START in state A when data is queued and no control is owed. A recording takes data only while `started` and not `paused` (`snd_w_taking`), so a stop is final for the data at once, though its PAUSE be owed.

Tests (`tests/sound/sndmodel.c`, built by `scripts/build.ps1` and `build.sh`): each cell of the table, each refusal for good, and the sequence in which a START queued behind a RESET the engine refuses as busy twice is asked only after the RESET was taken; then every sequence of six playback operations (data, pause, restart, reset, tick) and of six recording operations (start, stop, reset, tick) against every pattern of busy answers over the engine's first eight calls, checking after each step I1 to I3 and that no START or PAUSE was asked while a RESET was owed, and, once the engine takes every call, that the engine runs exactly when a model of what the application asked says it must and that nothing is owed. The altered copies in `tests/sound/sndalter.py` undo each rule, each transition's answer and each guard of the machine, and each must fail.

## 7. DOS: the sound test program and the installer

`RDCUATST.EXE` (record 0001's name for `AUDTEST.EXE`, decided by question 11) from `audtest.c` by a range map: the list, `TONE`, `PLAY`, `REC`, `MIDI`, `MIDIIN`, `MIX` and `LOG`, its ring of 32,768 bytes, the driver found by record 0007's scan; left out: `SB` and `ISA` (another package's; not USB, D4) and `/USB` (one driver here). Its WAV reading and writing, the tone and the settings file's formatter are lane `wt/audtool`'s draft files (`rdcuawav.c`, `rdcuacfg.c`), which follow section 5 once this record is agreed. The installer and the uninstaller carry `RDCUSND.DRV`, `RDCUBEEP.DRV`, `RDCUMIX.EXE` and `RDCUATST.EXE` (task 8.8), by record 0009's lists; `RDCUSND.DRV` in `SYSTEM.INI` `[drivers]` as `wave`, `midi` and `aux`, `RDCUBEEP.DRV` as `sound.drv` on Windows 3.0 only, each with what it replaced kept for the uninstall.

Question 967 superseded section 7's original settings-file plan for the DOS formatter.
RDCUATST uses its own file as described in [section 13.6](#136-step-s4b-as-built).

**Built** (step S8; questions 904 and 905). The package's files gain `RDCUSND.DRV`, `RDCUBEEP.DRV`, `RDCUMIX.EXE`, `RDCUATST.EXE` and `RDCUSND.VOL`, each copied where the package has it and deleted with the package's other files by the uninstaller. For each Windows that `/STD` sets up, the installer copies `RDCUSND.DRV` into Windows' `SYSTEM` directory on Windows 3.1 and on Windows 3.0 with the Multimedia Extensions, and `RDCUBEEP.DRV` on Windows 3.0, writes `[drivers]` `wave`, `midi` and `aux` as `rdcusnd.drv` where it copied that driver and `[boot]` `sound.drv` as `rdcubeep.drv` on Windows 3.0, and keeps what each key stood on in `[RdcUsb]` (`RdcUsbOldWave`, `RdcUsbOldMidi`, `RdcUsbOldAux`, `RdcUsbOldSound`). The uninstaller puts each back, takes a key out again where the file had none, deletes the `[drivers]` section where nothing is left in it and Setup had added it (`RdcUsbMadeDrivers=1` in `[RdcUsb]`), and deletes `RDCUSND.DRV` and `RDCUBEEP.DRV` from `SYSTEM` once no line of `SYSTEM.INI` names them, by the file's name anywhere in a value (with a path, in quotation marks, with its own extension or none, not inside a longer name), in any section and under any key; `RDCUMOUS.DRV` likewise. A driver file any `SYSTEM.INI` still names is kept wherever the uninstaller would delete it: in every Windows' `SYSTEM` directory and in the installation folder, where a line may name it by its path. A line is written only for a driver the installer copied, so a package without the sound files leaves them out of `SYSTEM.INI`, with a message. The host test (`tests/installer`) reads the lines on `SYSTEM.INI` files of Windows 3.0 and 3.1 with and without `[drivers]` keys, the saved values, the second run, no room for the saved keys, and the journal's new names. The user documents are `docs/using/sound.md`.

## 8. The pool

The audio core's size in the image is lane `wt/audsize`'s reading (the class audio and MIDI cores compiled with the image's flags); the engine's two rings of 64 KB a device (`uaudio.c` 24, `RINGSZ`) and each stream's 150 ms of packets come from the pool's pages. The default stays 1,536 KB (question 206) until a reading with a headset and a MIDI interface on each controller type shows otherwise; record 0036 has the camera's larger need.

## 9. What changes, what stays, how it is tested

**Changes, when built:** `src/include/rdcuapi.h` and `.inc` (the codes, `struct rdcu_auddev`, `rdcu_ring`, `rdcu_volrec`); `src/common` (the calls' bounds and refusals, the ring's checks and its memory block, the saved records and the INI parser, the engine's host table); `src/dos` (the settings file read at INIT); `src/sound` (`RDCUSND.DRV`, `RDCUBEEP.DRV`); `src/wintools` (`RDCUMIX.EXE`); `src/dostools` (`RDCUATST.EXE`); the installer; the settings check; `docs/using`. **New assembly** (D43): the shell's read of the file at INIT, a section of the step's record entry. **Stays:** every function of interfaces 0.1 to 0.5, the mouse block, the hooks of record 0002, section 3.

**Tests.** Host: the calls' bounds (`tests/dos-host/apimodel.c`'s rows), the counters' whole reads and writes, the ring's checks and its memory block over a model of the arena chain (section 3's cases), the INI parser (every line form, bounds, sixteen devices and the seventeenth), the formatter against the parser, each with altered copies failing. Guests (release round, the minimal smoke set, rule 28): QEMU's `usb-audio` on each controller type, MS-DOS 6.22 and FreeDOS 1.4: `RDCUATST TONE`, `PLAY`, `REC`, `MIX` and both settings verified across a restart as in the exit below; Windows 3.1 in standard mode and Windows 3.0 with the Multimedia Extensions: a WAV file played and recorded, a headset plugged in after Windows starts, unplugged during playback; Windows 3.0 in real mode: MessageBeep. A MIDI interface where an emulator offers one; otherwise listed as untested in `testing/untested-release-1.md`. Emulator readings are called that.

## 10. The release split (question 837)

As question 785 restated the five DOS tasks, each task line names the DOS and real and standard mode work for release 1 and the enhanced mode work that comes with Phase 7 (question 1173):

- **8.1** release 1: the isochronous transfers carried by the DOS driver, with section 4's timing; Phase 7: by the enhanced mode driver.
- **8.2** release 1 whole.
- **8.3** release 1: `RDCUSND.DRV` on Windows 3.0 with the Multimedia Extensions and on Windows 3.1, in standard mode, and the mixer program; Phase 7: 386 enhanced mode and Windows for Workgroups 3.11.
- **8.4** release 1: in DOS and in standard mode; Phase 7: in 386 enhanced mode.
- **8.5** release 1: in standard mode, WINUSB's two reserved places; Phase 7: in 386 enhanced mode.
- **8.6, 8.7, 8.9** release 1 whole.
- **8.8** release 1: the files release 1 has; Phase 7 adds the enhanced mode files.

**The exit restated.** Release 1: in DOS, the sound test program plays a test tone and a wave file and records one through a USB headset, and a setting saved by RDCUATST MIX is kept in RDCUAUD.VOL across a restart and restored by the program on its next MIX, and a separate setting saved by RDCUMIX in RDCUSND.VOL is loaded by the driver at restart (question 967); on Windows 3.1 in standard mode and on Windows 3.0 with the Multimedia Extensions in standard mode, a USB headset plays and records a wave file, a USB MIDI interface plays a MIDI file, a headset first plugged in after Windows starts plays, and the headset unplugged during playback leaves the program running; on Windows 3.0 in real mode the message beep sounds through a USB headset; recorded. With Phase 7: the same on Windows 3.1 and Windows 3.0 with the Multimedia Extensions in 386 enhanced mode, and on Windows for Workgroups 3.11; recorded.

## 11. The steps

| Step | What | Depends on |
|---|---|---|
| S1 | The codes and structures in `rdcuapi.h`/`.inc`, the calls' bounds and refusals in `src/common` with `apimodel.c`'s rows; every call `RDCU_E_NODEV` until S2 | This record |
| S2 | The audio and MIDI cores in the image: the engine's host table, the ring's checks and its memory block, the streams' timing of section 4, a device's arrival and departure, the hand-over at Windows' start | S1; rdc-usb-class-drivers' task 7.10 (the DOS glue) and task 1.3's isochronous slice; rdc-usb-core's record 0063 steps 2 and 3 (or ASAP alone, M2) |
| S3 | The settings file: the shell's read, the parser, `RDCU_FN_AUD_VOLS` 2, the records applied, the settings check | S1 |
| S4 | `RDCUATST.EXE` by its range map, with `wt/audtool`'s files | S1, S3 |
| S5 | `RDCUSND.DRV` by its range map | S1, S3 |
| S6 | `RDCUBEEP.DRV` by its range map | S1 |
| S7 | `RDCUMIX.EXE` by its range map | S1, S3 |
| S8 | The installer and the uninstaller; `docs/using` | S4 to S7 |

## 12. Questions

The roadmap's questions 831 to 837. Each decided under the maintainers' standing instruction (the words as at question 480): the recommended option taken, not the maintainers' own choice; an independent review checks them.

- **831. The sound calls** (section 2). (a) WINUSB's codes `0050h` to `0054h`, `0056h` and `0058h` given, under this repository's names, its structures' layouts kept, arrays answered whole or `RDCU_E_SMALL`; `0055h` and `0059h` never given; `0057h` reserved for Phase 11; record 0007's reserved range widened to `0058h`; `RDCU_FN_AUD_VOLS` 2 added; (b) only the codes record 0007 reserved, USB MIDI input at a new code; (c) WINUSB's whole set, `0055h` and `0059h` answered `RDCU_E_NODEV`. Recommended: (a): question 114 keeps WINUSB's values for every function both have, which `0058h` is, and a code never given cannot reach another package's function. Decided as (a).
- **832. The rings** (section 3). (a) WINUSB's ring layout with the magic `RDRG` (record 0001's decided name; the class engine asked to take the magic from its host), wholly below 1 MB and within its one segment, its counters read and written whole on both sides, kept from the open to the close, checked at each service, and the stream closed when the DOS memory block that held it at the open is seen freed, given to another or shrunk, with the limits section 3 writes; (b) WINUSB's rule alone, the magic and the size checked; (c) the ring in the driver's own memory, copied to and from the program at each call. Recommended: (a): (b) leaves A1 whole where (a) closes most of it, and (c) needs a call for every few milliseconds of sound where WINUSB's programs and front ends write the ring directly; one header read at each service costs no hook of INT 21h. Decided as (a).
- **833. The timing the DOS host gives a stream** (section 4). (a) The timer's rate; 150 ms asked as WINUSB's DOS core asks it, the packets and bytes it gets computed as WINUSB's and bounded by the pipe, 10 ms more after each late restart; a stream admitted only where what it holds passes the host's measured service lateness with the restart lead and the stream code's own time, the 93 ms estimate standing until task 8.1 measures it; the engine's latency WINUSB's DOS figures; the RTC's faster poll only with `/RTC`; (b) the RTC's periodic interrupt turned on while any isochronous pipe is open, `/RTC` or not; (c) sound refused without `/RTC`. Recommended: (a): record 0004 keeps the RTC off without its switch, by the maintainers' answers there, and a program that takes the RTC was read to stop the faster poll (record 0004, stage 2's table); the admission check turns a queue too short for this host into a refusal with a reason, not into broken sound. Decided as (a).
- **834. The settings file's form** (section 5). Its name, `RDCUSND.VOL`, and the section `[rdcusnd.drv]` are record 0001's, decided by question 11. (a) `RDCUSND.VOL` as INI text, a section `[RdcUsbMixer.key]` for each device with full keys, read at INIT by the shell and parsed by the image, written by the sound test program and the mixer program, its path given by `RDCU_FN_AUD_VOLS` 2, the same file for DOS and Windows 3.x in real and standard mode, `[rdcusnd.drv]` left to 386 enhanced mode; (b) WINUSB's binary records in `RDCUSND.VOL`, and `[rdcusnd.drv]` for Windows as WINUSB; (c) not kept. Recommended: (a): D36 has the drivers read switches and INI files only, question 1 names the keys in full, and in real and standard mode the DOS driver keeps the settings for both. Decided as (a).
- **835. The front ends in real and standard mode** (section 6). (a) `RDCUSND.DRV` from `winsound.c` for standard mode on Windows 3.0 with the Multimedia Extensions and on Windows 3.1, with WINUSB's two reserved places; `RDCUBEEP.DRV` from `winbeep.c` for Windows 3.0 in real and standard mode; `RDCUMIX.EXE` from `winmix.c`; (b) `RDCUSND.DRV` alone, Windows 3.0 in real mode without sound; (c) every front end held to release 2. Recommended: (a): task 8.6 and the feature table's row give Windows 3.0 in real mode its beeps through `WINBEEP.DRV`'s part, and standard mode needs no Phase 7. Decided as (a).
- **836. The names this record adds** (sections 2, 3 and 5). The file names (`RDCUSND.DRV`, `RDCUBEEP.DRV`, `RDCUMIX.EXE`, `RDCUATST.EXE`, `RDCUSND.VOL`), the module names and the ring's magic `RDRG` are record 0001's, decided by question 11, and are not asked again; checked here against rdc-usb-windows's `docs/names-to-avoid.md` (whose prohibited output name is `RDCU.EXE`, beside its `RDC` context names, none of these, and whose install media show no `rdcu` name at all): no collision. The drafts: the codes `RDCU_FN_AUD_*`, the structures `rdcu_auddev`, `rdcu_ring` and `rdcu_volrec`, the section prefix `RdcUsbMixer` and its keys. (a) As drafted, held as drafts until the maintainers word them (`AGENTS.md`, user-visible strings); (b) other names. Recommended: (a): they follow record 0007's `RDCU_FN_` and `rdcu_` forms and question 1's `RdcUsb` sections and full keys. Decided as (a).
- **837. The release split** (section 10). (a) Release 1: the DOS driver and Windows 3.x in real and standard mode, each task line and the exit restated as question 785 restated its tasks; release 2: 386 enhanced mode and Windows for Workgroups 3.11, with Phase 7; (b) Phase 8 whole in release 2; (c) Phase 8 whole in release 1, waiting on Phase 7. Recommended: (a): the maintainers keep Phase 8 in release 1 and Phase 7 in release 2 (question 786), and nothing of real and standard mode waits on Phase 7. Decided as (a).

## 13. Remaining work, the steps, and what each repository gives

Question 1173 puts the DOS and real and standard mode parts in the first release. The 386 enhanced mode part comes with Phase 7. This section is the plan for the rest, written before its code; it adds questions 1026 to 1031 (section 13.5) and changes nothing decided above.

**Read for it.** rdc-usb-core at `dev` `bc832442`: its record 0063, sections 9 and 13, and its roadmap's lines for that record's steps 1, 2, 2x, 3u, 3o and 3e. rdc-usb-class-drivers at `dev` `ad24448e`: `src/class/audio/rdcuauet.h` (`WINRING_MAGIC` at line 45, `struct aehost` at 95-108), `rdcuauen.c` 160 and 894 (the magic compared), `rdcuauen.h` 20-23, 65 and 84-134 (the device's MIDI operations, the serialization, the calls), `rdcuaugl.h` (the glue of its question 218: the function's side, `RDCU_AUGL_RING` of 64 KB a direction inside `struct RDCU_AUGL`, owned by the caller), `rdcuausy.c` 1-3, `rdcuaues.c`'s head, `src/adapt/rdcuclch.c` 84-95 (`RdcuClMemAlloc`); its record 0008, sections 20 and 21, record 0017, section 10.3, and the status lines of its records 0020 and 0043. This repository at `42cfa71e`: `src/include/rdcuapi.h` (interface 0.7), `src/common/rdcuapi.c` 315-345 and 444-460, `src/dos/rdcuapid.c` 1-20, `src/dos/rdcusvc.c` 52-55, `src/dos/rdcuinit.inc` 347-355 and 1053, `src/dos/rdcudos.asm` 1476. Nothing was run for this section.

### 13.1 Where it stands

| Step | At `42cfa71e` |
|---|---|
| S1 | Built: the codes and structures in `rdcuapi.h` and `.inc` (interface 0.6), every sound call but `RDCU_FN_AUD_VOLS` answering `RDCU_E_NODEV` (`rdcuapi.c` 444-460) |
| S2 | Not built |
| S3 | Built: `RDCUSND.VOL` read by the shell at INIT (`rdcuinit.inc` 347-355, `rdcudos.asm` 1476), parsed by `src/common/rdcuini.c`, `RDCU_FN_AUD_VOLS` 0, 1 and 2 (`rdcuapi.c` 319-345); the records are applied to no engine until S2 (the comment at 323-324) |
| S4 | Built: `RDCUATST.EXE` (section 13.6), with `rdcuawav.c` and `rdcuacfg.c` (questions 858 to 860 and 967) |
| S5 to S8 | Built (`RDCUSND.DRV`, `RDCUBEEP.DRV`, `RDCUMIX.EXE`, the installer's lines), not read yet in a guest (tasks 8.3-R and 8.8-R) |

### 13.2 What the record still leaves open

- **O1. Section 4.1 is answered.** rdc-usb-core's record 0063, section 13, answers M1 to M7: the interim xHCI core's pipe holds at least 509 packets, 1,019 where none crosses a 64 KB boundary, ASAP only, with no frame axis; the seam's `UsbIsoInfo` and `UsbFrame`; `OsTimeMs` the seam's clock for its rule 5; a late restart told by `StartFrame`; each core's `MaxPackets`, and at a one-frame interval the full-speed split pipe of EHCI holding 128 packets, 128 ms, so that a 150 ms stream behind a transaction translator is bounded to that; rule 5 tested after gaps of 3,000, 5,000 and 7,000 ms; no new host service. Its steps 1, 2, 2x, 3u, 3o and 3e are built, host-only, not read in a guest (its task 4.11-R). M1 to M7 are closed for this record; what a stream gets on each core is read from `RdcuPipeIsoInfo` at the open (S2d).
- **O2. Which image.** The class adapter's isochronous row is built on its contract form (rdc-usb-class-drivers' record 0008, section 21); its seam form answers the bus frame `RDCUCL_E_NOT_SUPPLIED`, the seam having no isochronous transfer (that record, section 20). Question 1027.
- **O3. The ring's magic.** The class engine still compares WINUSB's `WINRING_MAGIC` (`rdcuauet.h` 45; `rdcuauen.c` 160 and 894); section 3's ask of it is not yet met. Question 1029.
- **O4. Where the engine runs, and how long.** The engine's calls are to be serialized by the host (`rdcuauen.h` 84); the synthesizer has 32 voices of two-operator FM, rendered at half the device's rate (`rdcuausy.c` 1-3); nothing has measured a pass of the engine on this host. Question 1030.
- **O5. The memory.** On this host `RdcuClMemAlloc` is `RdcuSvcMemAlloc`, the pool's heap (`rdcuclch.c` 84-87, `rdcusvc.c` 52-55), a quarter of the pool (record 0002, section 4.26); the glue's `struct RDCU_AUGL` holds two rings of 64 KB and is owned by its caller from the function's first attach until `aeng_shutdown` (`rdcuaugl.h`). Question 1033 (record 0036, section 11) is the rule for both records.
- **O6. The window.** Question 861's arithmetic used an image of 273,408 bytes; the image on the contract with the Thunderbolt units is 670,928 bytes, which with the paging tables leaves 3,424 KB of the core window, and `RDCU_POOL_MAX` is 3,392 KB (record 0034, section 11.7; question 966; `rdcuinit.inc` 1053). The audio and MIDI cores' 118,920 bytes (`docs/testing/dos-audio-size.md`) are an older reading of 25 modules (22 audio and three MIDI), before the stream engine `rdcuaues.c` and the glue's binding were written, so they are a floor, not the figure; with them alone about 3,308 KB is left, and the most falls to 3,264 KB, the next whole 64 KB below, by question 966's rule (arithmetic, not measured; S2a measures it). Question 1028.
- **O7. USB MIDI.** The engine sends MIDI to a device through its `midi` operation and reads it through `midiin` (`rdcuauen.h` 20-23 and 65; `aeng_dev_midi`, `rdcuauen.c` 1206-1227), and the calls address MIDI by the sound device's number (WINUSB 1.4-pre's `winapi.h` 574 and 579); rdc-usb-class-drivers' MIDI core (its record 0020) is an engine of its own, and no glue gives its ports to the sound engine yet. Question 1031.
- **O8. The lateness.** Section 4's 93 ms estimate rests on calls read on the seam image; a call's length on the image of the contract, with the audio core's work in it, has not been measured. S2d measures it.
- **O9. The split.** Section 10 and the roadmap status line, as restated by question 1173.
- **O10. Part B.** 386 enhanced mode and Windows for Workgroups 3.11 (section 10's enhanced mode part) wait on Phase 7 and record 0010, and are not designed further here.

### 13.3 The steps

Each size is an estimate in lane-hours (one lane's hours for the code, its host test with altered copies, its record entry and its validation), from the sizes of the steps already built; nothing was timed for it. Guest readings are not counted: they go to the final round's list (section 9).

| Step | What | Repository | Depends on | Size |
|---|---|---|---|---|
| A1 | The ring's magic from the host's table (question 1029) | rdc-usb-class-drivers | - | 1 |
| A2 | The stream engine's queue for this host: its queue is held to 16 to 128 ms and at most 32 transfers (`rdcuaupl.h` 142-158, used by `rdcuaues.c` 709-733) and grows by one transfer after a late restart (`rdcuaues.c` 349-353), where question 833 asks WINUSB's 150 ms bounded by the pipe and 10 ms more after each late restart; a host-set target and growth (a setting of its class table), every other host keeping its defaults, with host tests of the queue each host gets | rdc-usb-class-drivers | its record 0043, step 1 (built) | 4 |
| A2b | The bridge between the glue and the stream engine for a USB audio function on the contract: the glue's function callbacks never wait (`rdcuaugl.h`), where `RdcuAuEsStart`, `RdcuAuEsStop` and `RdcuAuEsRelease` may (`rdcuaues.h`), so a callback only marks a start or a stop owed and the work entry, outside the engine's calls, carries it out and reports it, a start that fails stopping its direction and giving back what it took; `RdcuAuGlFill` and `RdcuAuGlData` from the stream engine, the volume and the source; the audio class table's attach and detach; tests with starts and stops parked while the engine's other calls go on; its task 7.10's step for the DOS glue | rdc-usb-class-drivers | A2 | 8 |
| A3 | A USB MIDI function's ports given to the engine through the glue (question 1031): each logical port an engine device, paired and named by WINUSB 1.4-pre's rules (`uaudio.c` 2222-2284, `midi_plan_cables` and `midi_register_ports`), from the MIDI core's ports (`rdcumdco.h` 61-79); `MidiOut` and an input entry; and the transport between them: the engine's `midi` operation returns nothing and `aeng_dev_midi` answers success once it has called it (`rdcuauen.h` 20, `rdcuauen.c` 1218-1220), where `RdcuMdWrite` may take part of what it is given, the rest left with its caller (`rdcumden.h` 93-101), so the glue keeps a bounded queue of its own a port, takes a message whole into it or refuses it as busy before success is answered, and drains it into `RdcuMdWrite` from the work entry with no byte sent twice; `RdcuMdBind`, `RdcuMdSetState` and the output's stop, which may wait, made outside the engine's calls as A2b makes the stream engine's; the engine's device limit, a device that comes back keeping its numbers, a full queue, a part taken, a long system exclusive message, a teardown parked and a removal with bytes queued, tested | rdc-usb-class-drivers | A2b | 7 |
| S2a | The audio and MIDI cores built into the image of the contract (question 1027): their folders in `src/dos/class.commit` and its check; the host's table (`ms` the contract's clock, `ring` the checks of section 3, `flush` none, WINUSB's DOS figures of section 4, `nosynth` 0); `aeng_init` at the start, `aeng_shutdown` at the unload; every engine call on the worker (question 1030); `0050h` to `0054h` and `0058h` wired to the engine with `apimodel.c`'s rows; the large blocks of question 1033; `RDCU_POOL_MAX` set again (question 1028) | rdc-usb-dos | A1, A2b | 8 |
| S2b | The ring's memory block (section 3): the arena chain read at the open and at each service, with the host test of section 3's cases and altered copies | rdc-usb-dos | S2a | 4 |
| S2c | A function's arrival and departure through the glue, its `struct RDCU_AUGL` kept for its return; the saved records applied by key at an arrival; the stop at `1605h` and before an APM suspend (`RDCU_RF_GONE`, section 2); the device list | rdc-usb-dos | S2a | 5 |
| S2d | The streams on the cores: `RdcuClAcSetCtl` after each `RdcuCtlCreate` and before each `RdcuCtlDestroy`, `RdcuClChTick` at the tick (rdc-usb-class-drivers' record 0008, section 21, "What a host adds"); section 4's admission from `RdcuPipeIsoInfo`, its memory counting the class core's buffers, the adapter's bounce buffer for each transfer slot and its slot and packet tables (`rdcuclad.c` 1045-1081), the controller core's allocations for the pipe, each counted where record 0036's question 1033 routes it (the heap and the pages each a budget of its own) with its header or page rounding, and what other devices hold, the queue's room to grow included, tested against the real allocation path with a start that fails part way, ample pages and no heap, and pages in pieces; a pass's length and the service lateness measured and logged with the figures (O8; question 1030) | rdc-usb-dos | S2c | 5 |
| S2e | USB MIDI output and input (task 8.4; `0054h`, `0058h`), `RDCU_E_BUSY` answered where A3's queue refuses a message, with `apimodel.c`'s rows for a full queue, a long system exclusive message and a removal with bytes queued | rdc-usb-dos | S2c, A3 | 3 |
| S4b | `RDCUATST.EXE` by its range map from `audtest.c`, with `rdcuawav.c` and the settings module question 967 leaves (section 7) | rdc-usb-dos | S2a | 6 |
| B1 | Part B: `RDCUSND.DRV`'s entry through the enhanced mode driver, the engine there with the VxD's figures (section 1: 70 ms), Windows for Workgroups 3.11 | rdc-usb-dos | Phase 7 (record 0010) | 12, rough |

rdc-usb-dos's part before B1: 31 lane-hours; rdc-usb-class-drivers': 20. On the xHCI controller a stream waits for this repository's record 0037 (the interim xHCI core swapped for rdc-usb-core's `src/xhci`) and rdc-usb-core's record 0061, step 4; the other three controller types need nothing more of rdc-usb-core.

### 13.4 What each repository gives

**rdc-usb-class-drivers**, asked, nothing changed there by this record: A1 to A3 above; and, from what is built, the engine, the synthesizer and the glue (its record 0017, section 10), the stream engine (its record 0043, step 1) as A2 and A2b change it, and the adapter's isochronous row on the contract (its record 0008, section 21), used as it is.

**rdc-usb-core**, nothing new asked: its record 0063's slice as built (O1), and for xHCI its record 0061's step 4; the slice's guest readings are its own (its task 4.11-R).

### 13.5 Questions 1026 to 1031

Each is decided under the maintainers' standing instruction (the words as at question 480) by its recommended option, (a), an independent review agreeing; not the maintainers' own choice.

- **1026. The split after the roadmap's status line** (section 10; record 0036, section 7; record 0016, sections 5 and 5.5). Questions 837 and 842 split their tasks into a first release's part and a part with Phase 7; the status line now places tasks 8.1 to 8.9, 9.1, 9.3 and 14.1 to 14.11 after this repository's first release. (a) The split kept as the order of the work after the first release: part A (the DOS driver, the DOS tool and Windows 3.x in real and standard mode) first, part B (386 enhanced mode and Windows for Workgroups 3.11) with Phase 7; questions 837 and 842 read so, their words and the restated exits left as they are; (b) parts A and B done together once Phase 7 is built; (c) the split dropped, each task as its own line says. Recommended: (a): part A waits on nothing of Phase 7, and its front ends are built already (S5 to S8; record 0036's C5 and C6). **Superseded in its order of releases by question 1173.**
- **1027. Which image carries the sound, camera and serial cores** (O2; record 0036, section 11; record 0016, section 13). (a) The image on rdc-usb-core's host contract alone (record 0002, section 4.47), the seam image given none of them; a stream on the xHCI controller once record 0037's swap is in; (b) both images; (c) the seam image first, moved later. Recommended: (a): the adapter's isochronous row exists on its contract form only, its seam form answering the bus frame `RDCUCL_E_NOT_SUPPLIED` (rdc-usb-class-drivers' record 0008, sections 20 and 21); the video core left the seam outright (that repository's question 831); and the lane that takes the seam image out of the shipped image (`wt/seamend`, not on `dev` at `42cfa71e`) leaves (b) and (c) nothing to ship.
- **1028. The core window and `/POOL:n`'s most with these cores** (O6; record 0036, sections 3 and 11). (a) Each core's addition measured with Open Watcom 2 when its step links it, and `RDCU_POOL_MAX` lowered to the next whole 64 KB below what the window leaves, as question 966 did, both builds and `poolmodel.c` reading it; one page table kept while the most leaves a camera's need (record 0036, question 1034), a second page table its own question otherwise; (b) a second page table now; (c) the media and serial cores built into the image only with a switch. Recommended: (a): it is question 966's rule; the audio and MIDI cores' older 118,920 bytes alone cost 128 KB of the most, and what they and the video and serial cores add now is not measured, so a second table is asked only where a measure shows the need.
- **1029. The ring's magic** (O3; section 3). (a) A member appended to rdc-usb-class-drivers' `struct aehost`, the ring's magic, 0 meaning WINUSB's `WINRING_MAGIC`, compared by the engine where it compares that constant now; this host gives `RDCU_RING_MAGIC` (`RDRG`, record 0001's decided name); asked of that repository (A1); (b) WINUSB's magic kept on DOS and record 0001's name for it given up; (c) the host's `ring` callback rewriting the magic at each service. Recommended: (a): every other host keeps the engine's behaviour with 0, and the name stays as question 11 decided it; (b) reopens a decided name, and (c) writes a program's ring behind it.
- **1030. Where the engine runs on this host, and how long** (O4). (a) Every call of the engine (`aeng_poll`, `aeng_open`, `aeng_ctl`, `aeng_mix`, `aeng_dev_midi`, the glue's attach and detach) made on the image's worker, one at a time, the interface's sound calls among them, since the worker answers the interface (`rdcuapid.c` 1-12), with `aeng_poll` once a pass after the controllers' work; the stream engine's completions handing their frames to the work context as the glue asks (`rdcuaugl.h`); each pass's time with the engine measured and logged with the figures (record 0002, section 4.47.1, question 900) and held to question 44's step in S2d before the step is closed, a pass above it a finding for rdc-usb-class-drivers' engine; (b) `aeng_poll` called from the timer's or the RTC's interrupt itself; (c) the mixing left to the front ends. Recommended: (a): the engine's calls must be serialized (`rdcuauen.h` 84) and the worker already serializes the interface and the controllers' work; D34 bounds a step, and only a measurement with the synthesizer's voices can show what a pass costs; (b) would run the engine beside the worker's own calls, and (c) leaves DOS programs, which write rings, with no mixing.
- **1031. USB MIDI functions** (O7; tasks 8.4 and 8.7). (a) Each logical MIDI port of a USB MIDI function given to the engine through the glue as a device of its own, with no audio direction and the MIDI caps of its directions, its ports paired, named and numbered by WINUSB 1.4-pre's rules (`uaudio.c` 2222-2284, `midi_plan_cables` and `midi_register_ports`; its SHA-256 as at the head of this record), carried by the MIDI core's engine (A3); `RDCU_FN_AUD_MIDI` sent to such a device and `RDCU_FN_AUD_MIDIIN` read from it; (b) one engine device for each function, its first port only; (c) MIDI functions listed by new functions of their own beside the sound devices. Recommended: (a): WINUSB's calls address MIDI by the sound device's number, and WINUSB gives each port its own device, so a port must be one of the engine's devices for question 831's calls to reach it; (b) hides a device's further ports, and (c) adds functions WINUSB's programs do not call.

### 13.6 Step S4b, as built

This step serves the DOS and real and standard mode parts of the first release under question 1173.

RDCUATST.EXE is the 16-bit DOS arrival of WINUSB 1.4-pre's AUDTEST.EXE
(src/tools/audtest.c, SHA-256
25ff43a2e43934aec5d423cfa0d53e2c18e87728b9bd060dd27ddcd3932667b7).
scripts/arrival/atst-ranges.json places all 1,009 lines of the snapshot source.
For the revised rdcuatst.c, the provenance row pins the revised bytes and
retains the first arrival commit. The range map pins the first arrival's
SHA-256 separately so the provenance check can verify both versions.

| Source lines | Disposition |
|---|---|
| 1-38, 55-84, 102-136 | DOS includes, request and installation check, BIOS clock and keys, error handling and device enumeration adapted in rdcuatst.c. The device-type table at 130-136 is dropped because this tool lists USB audio only. |
| 39-54, 85-101 | Windows VxD call and discovery left out. |
| 137-170 | Recording-source names in rdcuatc.c and the device list in rdcuatst.c. |
| 171-235, 236-548 | ISA probing and Sound Blaster diagnostics left out (D4). |
| 549-644 | Ring and test-tone command adapted in rdcuatst.c. The sine at 611-618 already arrived in rdcuawav.c. |
| 645-737 | PLAY adapted at 678-717. The RIFF reader at 645-677 and the writer at 718-737 already arrived in rdcuawav.c. The reader takes mono or stereo PCM, 8 or 16 bits, including PCM extensible (question 859). |
| 738-860 | REC, the MIDI scale, chords and drums, and MIDIIN with optional echo adapted in rdcuatst.c. |
| 861-935 | Mixer names in rdcuatc.c, and mixer reads, writes, settings save and log in rdcuatst.c. |
| 936-1009 | Help, main and dispatch adapted in rdcuatst.c. Command parsing from 993-999 moves to rdcuatc.c. The DOS-only scan drops /USB and the VxD branch. The ISA and SB dispatch is dropped. |

The program scans INT 2Fh as record 0007 has it, requires interface 0.6 for
sound, and reads the ordinary log on 0.3 or later. LOG checks writes and the
final flush. MIDIIN ECHO follows running status across reads. A System Reset (FFh)
clears running status and any partial message, as in the synthesizer.
When the send succeeds, System Reset also clears the tracked pedals, started
notes and channels because the synthesizer has released them. Other realtime
bytes leave running status and partial messages intact. A successful send clears
a held pedal on controller 64 below 64 or controller 121. A failed send can have
delivered a prefix, so cleanup keeps previously held pedals, notes and channels
even if that send contains System Reset, and counts any pedal downs or complete
Note Ons with positive velocity in the send. Only those Note Ons mark a channel for All Sound Off. A lone status
byte, a program change and a zero-velocity Note On do not mark a channel.

On expiry, a key or an error, cleanup shares one limit of 18 BIOS ticks
measured from entry. Each round tries controller 64 value 0 for each owed
pedal release, then All Sound Off for each owed channel. All Sound Off
stops percussion voices that Note Off skips. Each reply other than busy
clears its message from its mask. Cleanup waits for the next tick between
rounds so that every owed control gets a turn before any retry. When both
masks are empty, cleanup tries Note Off for each started note while time
remains, waiting a tick before retrying a busy reply. Busy becomes an error
only if the message is still owed when the time for output ends. The first
error other than busy takes precedence, including an error from closing
input. Busy is reported only if there is no other error. Output attempts
stop at tick 16 so input
close has two ticks within the same limit, enough to retry a first busy
reply once. A tick that passes during the close counts toward the retry
wait. Close retries end at tick 18.

The host tests cover separate pedal and note channels, an incomplete
Note On, a program change, a zero-velocity Note On, a Note Off that succeeds
on its second attempt, and a busy output with a busy first close or with an
I/O error on close. Tests also cover a read that ends with busy followed by a
control or Note Off that replies busy and then returns a different error.
A System Reset between the two data bytes of a Note On leaves no partial
message to complete. Tests start with a held pedal and note and check that a
successful reset clears them and a failed reset keeps them. The model measures
from cleanup entry and allows several reads of the same BIOS tick. Altered
copies exercise channel marking, both reset outcomes, error precedence for
controls and Note Off, a transient Note Off error, the close reserve, the
18-tick limit and the wait between control rounds.

MIDI sends All Sound Off on the channels it used so that percussion stops on exit. A
device list that answers RDCU_E_NODEV, or answers with zero devices, prints
the empty-list line and returns 0 for the list command. With no device
argument, PCM uses the first
present device with the requested direction, MIX uses the first present
device, and MIDI keeps the synthesizer at FFh as its default. The DOS block
holds the 32-byte header and 32,768 data bytes, starting at offset 0. This
makes its arena visible to the host and leaves the ring inside one segment.
The program rereads each engine counter until two reads agree. Its cursor
publication uses the PUSHF/CLI and POPF sequence of section 3, for the two
16-bit stores produced by the compiler. Copies precede publication. A close
that fails invalidates the ring before one last close attempt. The DOS block
is released explicitly once a close succeeds. An earlier transfer error
is kept; otherwise the last close determines the result. Playback and recording stop
after about three seconds without progress (question 1171). REC starts the stream before
opening a temporary file beside the destination. A refused or deferred start,
a capture with no frames, and a failed transfer or file operation leave an
existing recording in place. REC counts whole frames after their writes are
flushed. After closing the stream it finalizes the WAV, closes and reopens it
to verify the header and length, then publishes it. A key can end a recording
early and publish the frames received so far. If DOS needs two renames to
replace an existing file, the previous recording is kept until the new one
is in place and is restored if publication fails. If both publication and
restoration fail, REC keeps the verified new WAV and the previous WAV
under their temporary and backup names and prints both recovery paths.
Once playback starts, cancelling while feeding or draining resets
the stream to discard queued samples. PLAY reports the position sampled before that reset. The
WAV reader requires the data chunk and its pad, if any, to fit in the declared RIFF
extent. During the final drum hit's wait, MIDI polls for a key so it can send All Sound
Off on cancellation.

MIX saves the driver's volume records in the directory returned by
RDCU_FN_AUD_VOLS, using rdcuacfg.c to write RDCUAUD.VOL. A path that
is a file name alone, as an earlier image gives it, uses the current
directory. With an empty path (section 13.8) MIX reads no file, shows and
changes the controls, and answers a change with the `mixer settings path`
error, since nothing was saved. On its next MIX, the program reads and applies
RDCUAUD.VOL through RDCU_FN_AUD_VOLS before showing or changing controls.
A missing file leaves the controls at their current settings. An open failure for
any other reason is reported as an I/O error. MIX reports previous settings
in RDCUAUD.BAK when it finds a regular backup file. An inaccessible backup
path or a non-file at that path stops the save and uses the existing path
I/O error format. RDCUSND.VOL remains the file
RDCUMIX writes and the driver reads (question 967). The RDCUMIX source
check follows the settings path request through the wrapper to the DOS
reply buffer and follows the answer through to the settings writer. It
requires room for the full 128-byte path in the reply area, a bounded copy
and a terminating zero, then checks that the path is passed through unchanged.
Altered copies exercise a missing or undersized reply buffer, a path overwrite,
a fallback for an empty path and an early return on empty formatted text. DOS files are built with the large
model and the DOS C runtime, the same link form as RDCUBNCH.EXE. Both build
scripts put the executable in out/dos. The installer and uninstaller
already include it in their common package list.

Both builds run tests/dostool/atsttest.c with rdcuatc.c and a model of
RDCUATST's DOS calls. The tests cover commands, defaults, invalid inputs,
the empty device list, reply bounds, frame and cursor arithmetic, and
interruption between cursor words and at both copies of a wrapped transfer.
They also cover the selected devices and PCM formats, progress at the stall
deadline, playback cancellation during feeding and draining, recording start and
file-open failures, MIDI echo cleanup and cancellation during the final drum hit,
retrying a busy close, interface version thresholds, log output errors, and saving
and restoring mixer settings. tests/dostool/atstalter.py builds each altered copy and requires
an assertion failure. The earlier WAV, tone and settings-file
tests still cover rdcuawav.c and rdcuacfg.c.

**Draft strings.** The conversion fields below are printf formats. File
names, device names and log text supplied by DOS or the driver are data.
The help text is:

```text
RDCUATST (draft) - DOS USB sound test
  RDCUATST                         list USB sound devices
  RDCUATST TONE [hz] [dev] [s]      play a test tone (default 440 Hz, 2 s)
  RDCUATST PLAY file.wav [dev]      play mono or stereo PCM (8 or 16 bit)
  RDCUATST REC file.wav [s] [dev] [rate]  record 16-bit stereo (default 5 s, 44100 Hz)
  RDCUATST MIDI [dev]               test MIDI output (default synthesizer)
  RDCUATST MIDIIN dev [s] [ECHO]    show MIDI input (default 10 s)
  RDCUATST MIX [dev]                show the mixer
  RDCUATST MIX dev control 0..100   MASTER WAVE SYNTH INPUT CD LINE
  RDCUATST MIX dev SRC MIC|LINE|CD|AUX|MIX  set recording source
                                    save mixer changes to RDCUAUD.VOL
  RDCUATST LOG                      show the driver log
  RDCUATST /?                       show this help
```

The other output formats and their pieces are:

```text
RDCUATST: RDCUDOS.SYS is not loaded.
RDCUATST: requires RDCUDOS.SYS with interface 0.3 or later.
RDCUATST: requires RDCUDOS.SYS with interface 0.6 or later.
No USB sound device is present.
%u: %.48s [USB Audio] %04X:%04X, %lu Hz%s%s%s%s%s
   MIDI in
   inputs: %s (selected: %s)
Playing %u Hz on device %d (%lu Hz 16-bit stereo, %u s), any key stops.
(underrun reported)
%s: %lu Hz, %u bit, %u channel(s), %lu bytes. Any key stops.
played %lu bytes%s
Recording %u s at %lu Hz 16-bit stereo to %s, any key stops.
%lu bytes recorded%s
RDCUATST: previous recording kept in %s
RDCUATST: new recording kept in %s
MIDI test on %s: scales with 8 instruments, chords, drums. Any key stops.
MIDI input of device %d for %u s:
%s%02X
%s%lu bytes received
Mixer of device %d:
  %-7s %3lu%% / %3lu%%
  source  %s
Saved to %s.
RDCUATST: cannot write %s
RDCUATST: previous settings kept in %s
RDCUATST: %s: %s
RDCUATST: %s: %s (%d)
```

- Device suffixes are `, play`, `, record`, `, synth`, `, MIDI out`,
  `, REMOVED` or empty. Input names are `mic`, `line`, `cd`, `aux`,
  `mix`, separated by a comma, or `-`. The mixer control labels are
  `master`, `wave`, `synth`, `input`, `cd` and `line`.
- Stream suffixes are ` (underruns)` and ` (overruns)` or empty.
  The MIDI test names `the synthesizer` or `the selected device`.
  The byte display prefixes each line with two spaces and separates
  bytes with one space.
- Error operations are `device list`, `device`, `open`, `tone`,
  `playback`, `recording`, `MIDI`, `MIDI in`, `MIDI in close`,
  `mixer`, `record source`, `mixer settings`, `mixer settings path`,
  `log` or the file name. Status names are `ok`, `bad function`,
  `no device`, `I/O error`, `buffer too small`, `busy`,
  `core not active`, `core unavailable`, `denied`, `bad argument`,
  `pending`, `USB stall`, `timed out`, `cancelled`, `unsupported`
  and `error`.
- WAV details are `WAV data length is not a whole number of frames`,
  `not a RIFF WAV file`, `WAV format chunk missing before data`,
  `WAV data chunk missing`, `malformed WAV format`, `WAV format must be PCM`,
  `WAV samples must be 8 or 16 bit`, `WAV must have one or two channels`
  and `cannot read WAV file`.

**Guest readings owed.** After S2, run RDCUATST on MS-DOS 6.22 and FreeDOS 1.4
with QEMU usb-audio. Observe the list, tone and PCM playback, record and
inspect the WAV, and read and write mixer controls the device reports. Save
different settings for the same control with RDCUATST MIX and RDCUMIX. After
restarting, read the driver's value with RDCUMIX before running RDCUATST MIX.
Then run RDCUATST MIX and verify that it reports the value from RDCUAUD.VOL.
Check the log and the no-device list and exit code. MIDI and MIDIIN with echo need
a guest setup with an appropriate MIDI endpoint or synthesizer (section 9).

### 13.7 Default device and stalled transfers

- **1171. The default device and stalled PCM transfers in RDCUATST** (task 8.7). (a) With no device given, take the first present device with the requested direction for TONE, PLAY and REC, the first present device for MIX, and the synthesizer at FFh for MIDI. Require a device for MIDIIN. Stop playback, including its drain, and recording with a timeout after 55 BIOS ticks (about three seconds) without progress. (b) Require a device for every command and wait until a key or a driver error ends a stalled transfer. Recommended: (a). The device list order gives a reproducible default, and a stalled transfer returns even in an unattended run. This question was written down after the code that implements it, so the design did not come first, against the rule of `AGENTS.md`. The order is accepted for this question alone, and the choice is accepted as implemented, under the maintainers' standing instruction (the words as at question 480): (a), an independent review agreeing; not the maintainers' own choice.

RDCUATST reads a stable BIOS tick count across
a low-word rollover. Playback, its drain and recording sample the clock before
checking for progress so that progress at the deadline takes precedence.
A sample that shows progress restarts the 55-tick interval, and a sample
that reaches the write cursor completes the drain.

The host command test covers default TONE and PLAY output selection, REC
input selection, MIX selection, the FFh MIDI default and MIDIIN's required
device. The PCM cases cover a full playback ring, an empty recording ring
and a motionless drain at 55 ticks, as well as progress and completion at
the drain deadline. It also injects a tick rollover between word loads.

For mixer saves, stage the new records in RDCUAUD.TMP beside RDCUAUD.VOL.
A failed write or close leaves the saved file in place. Once the staged
file is closed, keep the previous file as RDCUAUD.BAK until the new file
is in place. If that rename fails, put the previous file back or report
the backup's path if the rollback also fails. A backup found when a save begins is
the previous settings of a save that did not finish, and no file says
whether the live file beside it is its successor. So a save never deletes
or replaces a backup it did not make itself: it stops, names the backup,
and changes nothing. The same holds for a stage file it finds. The person
keeps or deletes the file. The host test injects staged-write, close,
publish, rollback and backup cleanup failures and checks the saved records.

MIDIIN echo exit uses the bounded cleanup in section 13.6. The host test
includes channel 10 and split messages with running status. It also injects a
per-byte LOG write failure. Each host run uses its own fresh fixture
directory under the build output, including each altered copy.

### 13.8 The settings file's path

- **1174. The mixer settings file's path made whole** (tasks 8.7 and 8.8; the options are in the roadmap). Taken: (a). `rdcu_sett_load` makes the path absolute at INIT.

`rdcu_sett_load` (`src/dos/rdcuinit.inc`, section 5) puts the directory
part of the core's path before `RDCUSND.VOL`. The core's path comes from
the `DEVICE=` line, so it can lack a drive, a root or both. DOS resolves
it for the shell's own read, and the same text means another place once
the current drive or directory has changed. A path of the form `C:NAME`
also loses its drive, since only a backslash ends the directory part.

The change is in the INIT part alone (new assembly, D43). No resident
byte, call, switch or setting is added:

1. The directory part ends after the last backslash or colon of the core's
   path, as the shell's own search for it does. A forward slash does not
   occur: it ends the file name on the `DEVICE=` line and begins the
   switches.
2. A path with a drive letter keeps it. Otherwise the drive is the one
   INT 21h function 19h gives.
3. A path with a backslash after the drive keeps its directory.
   Otherwise the current directory of that drive, from INT 21h function
   47h, goes between the drive's root and the rest. If function 47h
   answers an error the directory is not known, and step 5's rule for a
   path that does not fit is taken.
4. A path that starts with two backslashes names no drive and stays as it
   is.
5. The buffer holds 128 bytes, the most `RDCU_FN_AUD_VOLS` 2 gives. If the
   whole path with its zero does not fit, the file is still read by the
   `DEVICE=` line's path, and the path given to the image is empty. A cut
   path could name another file.

The text is read through the whole path, so a file found is the file the
writers are given. `RDCUMIX.EXE` treats an empty path as a failed save
and says so as it does for any other. `RDCUATST MIX` takes its directory
from the same answer and refuses to save with an empty one (section
13.6).

The DOS wording about the log and settings records available now and
about commands and saved volumes once sound devices are served is a
draft in `docs/using/sound.md` and `docs/using/dos-sound.md`.

**Tests.** The INIT routine runs in the repository's 16-bit CPU model
with DOS calls answered by the test: a full path, a path without a drive,
without a root, without both, `C:NAME`, a current directory that is the
root and one that is not, function 47h failing with one file
beside the core and another in the root, a path
of exactly 128 bytes with its zero and one a byte longer, and a file
absent. Each checks the path opened, the path given to the image, and
that the registers and flags INIT relies on are kept. The image's side
keeps an empty path (`inimodel.c`), and the mixer's save refuses it.
Altered copies: the drive left out, the root left out, the colon not
ending the directory part, and the bound one byte too large. A guest
reading is owed on MS-DOS 6.22 and FreeDOS 1.4: `DEVICE=RDCUDOS.SYS` from
the root, the current drive and directory changed, a volume saved by the
mixer, and the same volume found after a restart. Until the sound core is in the
image, `tests/dos-host/nodevrun.py` reads the part that needs no device:
the path `RDCU_FN_AUD_VOLS` gives with such a line and another directory
current, and RDCUATST's list, log, refusals and exit codes. That part was
read on both systems ([record](../testing/dos-host-class-memory.md)).

### 13.9 A buffer's "done" (amendment)

The engine's position of a playback stream is what the device has played (rdc-usb-function-drivers' record 0105, section 11); before, it counted the audio taken into USB transfers, up to the queue's length ahead, and a program that was told its last buffer was done and then stopped the device, or ended Windows, lost the end of the sound. The engine writes what it has taken into `rsv[0]` of the program's ring.

`RDCUSND.DRV` returns a playback buffer (`WOM_DONE`, `snd_buf_done`) that has another queued behind it when the device has taken it, as before, so that a program that feeds two or three small buffers is served as before; the last buffer queued is returned only when the device has played it. `waveOutGetPosition` answers what has been played. A program of the programming interface reads the same in `pos`. A program that queues one buffer at a time and waits for each "done" has a longer silence between its buffers, by the queue's length; so has one that queues two buffers and waits for both before it queues the next two, and one whose buffers are each shorter than the driver's service interval. Recording is unchanged.

## 14. Release 1: the plan from the current state (amendment; questions 1261 to 1263)

Section 13 was written against a base that has moved. This section restates what is true now, what USBWIN 1.3 adds (nothing to arrive), and the order of the rest of Phase 8 for release 1. It changes no call, ring or timing decided above.

### 14.1 What has changed since section 13

| Section 13's statement | Now |
|---|---|
| O1/O2: the interim xHCI core, ASAP only, no frame axis, at least 509 packets; the adapter's isochronous row on its contract form alone | The image links rdc-usb-core's `src/xhci` (`scripts/build.ps1`, `$coreFolders`; record 0037, step 3); the interim core is not in the image, so M1's xHCI limits do not apply. The core's xHCI frame axis and isochronous path exist (its record 0063). The adapter's isochronous row on the contract is `src/adapt/rdcuclad.c` (start policies, `RdcuPipeIsoInfo`, per-packet results). Question 1027 (a) stands: the contract image alone |
| O6: the window and `RDCU_POOL_MAX` | The window is 8 MB and `RDCU_POOL_MAX` 6,976 KB (`rdcuinit.inc`; record 0046, section 5). The sound cores' addition is still measured when S2a links them (question 1028 (a)), against that figure |
| A1, A2, A2b, A3 asked of the class repository | Built in rdc-usb-function-drivers' record 0105 and landed on its 0.2.0.0 line (its section 8.1), with host suites; the DOS pin moves to a commit that holds them (question 1261) |
| O3 to O5, O7, O8 | Unchanged: the engine's calls on the worker (question 1030), the ring's magic `RDRG` (1029), MIDI ports as engine devices (1031); the pass length is measured in S2d |

rdc-usb-core's isochronous audit found no gap in the contract; one limit is being lifted there, the xHCI refusal of a SuperSpeed isochronous endpoint whose payload per service interval is above 4,096 bytes or whose burst is above 4. USB Audio at the usual rates is under it on every controller; a SuperSpeed audio endpoint above it waits for that lift and is refused with a log line until then. Nothing is asked of the core.

### 14.2 USBWIN 1.3: nothing new arrives here

USBWIN 1.3's `winsound.c` (2,055 lines), `winmix.c` (435), `winbeep.c` (948) and `winsndlb.asm` (17) were compared with the files of `candidate/winusb-1.4-pre/win` that steps S5 to S7 adapted. The C files differ in the product's name in comments and in one `winmix.c` message string that names the driver, which the adaptation already replaces. `winsndlb.asm` is byte-identical. `synth.c`, `synthtab.h` and `srctab.h` are byte-identical to what the audio core carries, and `aeng.c` and `audio.h` differ only in the ranges the audio core holds (its record 0105, section 8.2). So `RDCUSND.DRV`, `RDCUBEEP.DRV` and `RDCUMIX.EXE` stand as built, no `candidate/` file is added, and `docs/legal-provenance.md` gets a comparison note in the commit that moves the pin, not a new arrival row. What the USBWIN lane lists as sound work that is still missing here is therefore not code to copy but the image's use of the cores: the steps below.

Sound Blaster 16 emulation is not part of Phase 8 (the roadmap's tasks name the programming interface, mixing, MIDI and the synthesizer; D16). In WINUSB it is WINAUDIO's own (`sbemu.h`, behind `WIN_AUDIO`), a non-USB sound card's feature (D4), and the audio core holds it out (its question 213). Question 1263.

### 14.3 The steps that remain, in order

Each step has its host tests (`apimodel.c`'s rows, an engine model on the worker, altered copies) before any guest.

| Step | What | Needs isochronous | Task |
|---|---|---|---|
| S2p | Built: `src/dos/class.commit` pinned rdc-usb-function-drivers at `d729143d40d0e2d4bdd9d5700847bc4fc02f3de4`, which carries record 0105; the pin `fe22b2bc6de239b234f93141bdf70fa9913afc4a` of record 0002, section 4.51 holds the same audio and MIDI sources. Both builds check `src/class/audio` and `src/class/midi` against the pin, and `docs/legal-provenance.md` records the comparison of section 14.2. The audio and MIDI link work is in S2a | no | 8.2, 8.9 |
| S2a | Built: the audio and MIDI cores in the contract image, the DOS host table, worker start, poll and shutdown, calls `0050h` to `0054h` and `0058h`, and the class adapter's large-block allocation path. The ring checks its opening DOS owner, conventional span and magic. S2b adds block identity and lifetime checks. The worker and sound request paths have host checks with a fake function: `audworker.c` drives the image's own host table, request slot and worker passes against an instrumented engine, and holds engine calls to the worker, one at a time, in order. The DOS image publishes interface 0.13 (section 2). The image fits with a 6,784 KB maximum pool ([build reading](../testing/dos-audio-size.md#s2a-contract-images)). USB function attachment, pipe admission, service timing and guest readings are later steps | no | 8.2, 8.9 |
| S2b | Built: the DOS image walks the DOS arena at open and on service and retains the ring's block, owner and original data size. It closes an invalid stream and flags a still-owned ring header where safe. The arena cases, invalid control and hand-over have host model readings with altered copies. The 16-bit cursor publication and readback have host readings. Each service also holds the size retained at the open and each counter on a frame, with a backlog of at most the ring, and closes a stream whose frame does not divide 2^32 before its counter wraps; the ring may lie in an upper memory block past the link the shell proved, never in the EMS page frame (section 3). DOS and Windows standard-mode guest readings are owed | no | 8.2 |
| S2c | Built: the contract image binds and claims a USB Audio function, applies its saved mixer record, keeps its engine entry and bridge for return, and closes rings with `RDCU_RF_GONE` at the worker's stop for `1605h` and APM. The device list comes from the engine and retains gone entries. Class arrival, return, removal, mixer restore, memory refusal, the device list and the stop hook have host model readings. Controller streaming and guest readings are owed | no | 8.5 |
| S2e | Built: the MIDIStreaming class row gives paired ports to the sound engine as `RDCU_FN_AUD_DEVS` entries. `0054h` sends short messages and buffered SysEx, answers `RDCU_E_BUSY` when the whole message cannot be queued and `RDCU_E_BADFN` when the message exceeds the bridge's limit. `0058h` opens, reads and closes the input queue. The worker services and detaches the bridge and keeps its device numbers for return. The shared input entry is `rdcu_audio_midiin_shared`. The /USBMIDIIN consumer and guest readings are owed. The pool maximum stays at 6,784 KB ([build reading](../testing/dos-audio-size.md#s2e-contract-images)) | no | 8.4 |
| S2d | Built on the contract: controller frame registration and withdrawal, pipe admission against the allocated plan, and counters for engine passes, service lateness and refill time. The audio and MIDI ticks are already wired. Data and feedback allocation, admission boundaries and xHCI interrupt opportunities have host-only readings. Refusal and timing figures go to the DOS log. An allocation reading with the controller's real pipe allocations and guest readings are owed ([host readings](../testing/dos-audio-iso.md)) | yes | 8.1, 8.2, 8.10 |
| S2f | Built: the driver answers INT 2Fh `D4h`, `AL` 0, with a 2,304-byte block in USBWIN's layout, in its own paragraph-aligned memory made at INIT (section 14.7, "As built"), after the clash probe; another answerer in front is found once a second and the answer withdrawn; the image's three bridge calls and the step-back log lines; `RDCUWAPI.COM` takes the block as its shadow. Host readings: `shellapi.py` (the answer, `AL` 01h passed down untouched and, since record 0002's section 4.17, `AL` 04h taken, the INIT probe and placement, the block's bytes against `winapi.h`, the later probe), `audbridge.c` (the stand-in producer, the ring's bounds, the reports, the step-backs, the producer's unload) and `wapitest.py`, each with altered copies ([size reading](../testing/dos-audio-size.md#s2f-resident-placement)). Guest readings with the real producer are owed | no | 8.2, 8.9 |
| S9 | End-to-end Windows 3.0 real-mode beeps and sound front ends are owed. The earlier front-end tests and S2d's DOS host readings do not exercise those paths in a guest | yes | 8.3, 8.6, 8.7 |

S2p, S2a, S2b, S2c and S2e do not need isochronous transfers and are done first, against a fake function in the engine model; S2d and S9 need them and are written against the contract that exists (rdc-usb-core's record 0063, `rdcuiso.h`, the adapter's row), not a new one. S4b, S5, S6, S7 and S8 are built (section 13.1) and are not redone.

For S2b, the opening request and ring must have the same DOS owner. A
stream whose ring becomes invalid is closed and subsequent controls with
its old handle answer `RDCU_E_BADFN` until the handle cycles. Handles fit in a 16-bit word. The
arena rules cannot distinguish the same-owner, same-size reuse described
in section 3.

For S2c, a retained number identifies a vendor, product and AudioControl
interface with the device's USB serial string, or with its controller
and hub port path when it has no serial string. Identical devices without
serial strings are indistinguishable on the same port path. The mixer
lookup uses the separate section 5 key computed from the ids and the
engine's name. The binding claims the function's streaming interfaces
from the class descriptor readers and leaves MIDIStreaming interfaces
available. The two reserved Windows places remain the front end's
responsibility. After a device goes away, the old stream answers
`RDCU_E_NODEV` on start and remains available to close. The engine at
the pin still accepts that start (`ctlink.c` reads it), so the host's
refusal is what keeps a returning device from reviving the old stream. The bridge holds
its two rings until engine shutdown
([build reading](../testing/dos-audio-size.md#s2b-and-s2c-contract-images)).

S2d gives the class adapter each controller's handle on creation and
takes it back on either destroy path. The class binding already ticks
the audio and MIDI classes. The bridge limits a full-speed EHCI
direction to 128 ms before the class allocates it. The admission
callback then reads the two opened pipes and checks the plan before the
first submit. It counts the data pipe's reserved growth as well as the
initial queue. It uses the core's conservative packet guarantee, which
can refuse a mode whose controller can pack more packets than it
guarantees. The full-speed EHCI limit is also conservative for intervals
longer than one frame. At the merged pin the engine accepts a reduced
queue and growth ceiling, with the queue at least the smaller of three
and the original queue, and the ceiling at least the resulting queue.
The DOS admission callback refuses a queue whose packets do not fit the
data pipe's grant and cuts the growth ceiling to the transfers that fit,
leaving the queue as planned.
The class host asks again each second while a refused start is wanted.
The refusal line is logged when the reason changes for that device and
direction, or on the first refusal after admission succeeds, the device
detaches or attaches, or an open succeeds after finding that direction
idle. A client that reopens an idle direction for each sound can log a
refusal for each open.
On full-speed xHCI a transfer that crosses a page takes a second TRB, and
the growth ceiling is cut further. A high-speed device whose endpoint is
served every 125 us is planned at 32 transfers of 32 packets where its
packets and the bridge's ring allow it. EHCI's deep ring holds them, and so
does xHCI's grant of 1,024 ([the pin record](../testing/dos-pin.md)).

The allocator enforces the two budgets as the class, the adapter and
the controller obtain memory. The class uses the heap first and can
fall back to contiguous pages for large blocks. The adapter's tables
take heap and its bounce buffers take contiguous pages. The controller
opens each pipe through its own normal path. If allocation or admission
fails, the class start releases what it obtained as in class record
0105, section 2.

The image counts the stream work and engine poll in its clock ticks
and counts passes over the 2 ms test budget. For data transfers the
adapter compares the completion's scheduled tail with the pipe's
current frame and measures from completion to the next successful
submit. The tail's first microframe is unavailable, so the frame
calculation can count a fraction of a frame as lateness. The initial
values are 93 ms for lateness and the 2 ms test budget for refill, until
each has a reading. Lateness, refill time and pass length retain their
largest readings, and admission uses those maxima. The counters have no guest reading yet.

At refusal, the DOS log gives the allocated queue, restart lead, refill
and service lateness in decimal milliseconds, with the lateness marked as
an estimate until the first completion reading. Where the data pipe's
timing could not be read, its restart lead is logged as zero. The timing
notice gives the last complete engine pass and its largest reading in
ticks, and that pass's peak service lateness and its largest reading in
milliseconds. A pass with no late completion has zero lateness. Each DOS
stream logs its close. A running stream logs its first overrun for each
of the two figures against the worker's current step budget, with one
line if both first exceed it in the same pass.

### 14.4 Guest readings (question 1262)

Host tests cannot show a sound stream on a controller, so readings are owed, on the sound test program and `RDCUATST`'s log as the evidence: a tone, a wave file played and a recording, on QEMU's USB audio device behind each of UHCI, OHCI, EHCI and xHCI, MS-DOS and FreeDOS; a MIDI output reading on the rig's MIDI model; the unplug-during-playback and plug-again readings (task 8.5); and the Windows 3.1 standard-mode and Windows 3.0 readings of tasks 8.3-R, 8.6 and 8.8-R. The xHCI reading is on the image that links `src/xhci`; the interrupt rate for task 8.10 is read in the same leg. Guest legs go to the test queue under the lane's owner name; none are run before the host steps above pass their review.

### 14.5 Questions

1261. **How the sound cores enter the pin** (section 14.3, S2p; task 8.2). (a) `class.commit` moves to the first commit of rdc-usb-function-drivers' 0.2.0.0 line that carries its record 0105, and the audio and MIDI folders join the checked list; (b) a second pin for the sound cores. **Recommended: (a)**: one class commit is how the pins work (record 0002, section 4.5), and the cores are built into the one image. Taken after the design review agreed: (a).
1262. **The guest readings for sound** (section 14.4; tasks 8.1, 8.4, 8.5, 8.10). (a) One reading for each controller type on both DOS systems, one MIDI, one unplug, and the Windows 3.x readings, as listed, after the host steps pass review; (b) one controller only, the others by host models; (c) none until the final round. **Recommended: (a)**: the audit of the core's isochronous slice states that no guest has read it on any controller, and the sound path is its first user. Taken after the design review agreed: (a).
1263. **Sound Blaster 16 emulation** (section 14.2; D16). (a) Not built: Phase 8 asks for the programming interface, and the emulation is WINAUDIO's non-USB feature; (b) built on the engine as a DOS front end. **Recommended: (a)**. Taken after the design review agreed: (a).

### 14.6 The sound bridge for a separately installed AUDIOWIN (amendment; question 1264)

The maintainers' decision: DOS sound matches USBWIN; Sound Blaster 16 for DOS programs is AUDIOWIN's, installed separately, and no emulator is built here (question 1263 stands). The USB side of the bridge AUDIOWIN plays through arrives in rdc-usb-function-drivers' record 0105, section 9, as the engine's consumer. What this repository adds:

- **The host's three calls** (`plat_bridge_peer`, `plat_bridge_ring`, `plat_bridge_publish` of USBWIN) in the image's host table: the producer's block found as that record's question 1471 decides, its ring (in AUDIOWIN's memory, given by physical address) mapped by the image's own access to conventional memory below 1 MB and the HMA, the ring read in place, never copied; every access inside the block's stated size and the ring's header (the checks of section 3 apply to a ring from this producer too).
- **How AUDIOWIN finds the driver.** In USBWIN, by its identity: INT 2Fh `D4h` (`BX` `3357h`, `ES:DI` its control block with the bridge block at offset 2,272 and `OPT_USB` in its options), `D5h` for AUDIOWIN's side, `Get_DDB` of USBWIN.VXD's id on Windows 95, 98 and ME. This repository's interface finds its driver by the run-time id and its signature (record 0007), and offers WINUSB's `D4h` answer only in the optional `RDCUWAPI.COM` (record 0007, section 14), whose 2,048-byte shadow does not reach the bridge block and which loads after CONFIG.SYS, when AUDIOWIN.SYS has already looked. Answering as USBWIN would take the identity of another product, which is not done here. Question 1264 puts the options.
- **MIDI:** `RDCU_FN_AUD_MIDI` and `RDCU_FN_AUD_MIDIIN` are unchanged; the bridge's MIDI queues use the same engine devices, and while AUDIOWIN takes the first MIDI input a program reading it through `RDCU_FN_AUD_MIDIIN` shares the bytes, as USBWIN says.
- **Tests:** the stand-in of the class record's section 9.4 drives the host calls on the model of this repository's image (the producer's block in a modelled low memory); the guest reading with a real AUDIOWIN waits until a copy exists and is owed in `docs/testing/untested-release-1.md`.

1264. **The bridge's identity on each host** (section 14.6; record 0105 question 1471). (a) This project's own ids and the same layouts, AUDIOWIN learning to look for them (DOS: the interface's run-time id; Windows 95, 98 and ME and 386 enhanced mode: the VxD id `6D40h`); (b) the driver answers as USBWIN, `D4h`, `3357h` and USBWIN's VxD id; (c) (a), and in DOS the optional WINUSB-interface program carries the bridge block too and gets a device-driver form for CONFIG.SYS. **Recommended: (a)**; on Windows 95, 98 and ME only (a) works, since another product's device id cannot be taken. **Decided by the maintainers: (b)**, as a compatibility answer with the clash rule of section 14.7 and the class record's section 9.6.

### 14.7 S2f: the driver answers AUDIOWIN as USBWIN does (the maintainers' decisions; questions 1264 and 1265)

The maintainers decided (question 1264, option (b)): an unchanged AUDIOWIN must find this driver, so it answers as USBWIN does, as a compatibility answer only. The class record's section 9.6 holds the decision and the clash rule; this section is the DOS host's side. Nothing here changes section 14.6's host calls or the engine's consumer.

**What AUDIOWIN does (USBWIN 1.3's `winstor.asm` 5945-6040 and `winapi.h`, read as layouts and sequence).** AUDIOWIN.SYS, at CONFIG.SYS time, calls INT 2Fh with `AH` `D4h`, `AL` 0, `BX` and `DI` 0, `ES` 0; it takes an answer of `AL` `FFh`, `BX` `3357h` and `ES` not 0 as USBWIN.SYS, with `ES:DI` the control block. It then (1) tests the options word at offset 20 for `OPT_USB` (`0001h`: USBWIN runs USB in DOS), and waits up to 3 seconds for the byte at offset 2,299 (the bridge's `outs`, 2,272 + 27) to be nonzero while USBWIN is still enumerating; (2) writes its own control block's `seg:off` into the bridge block's `peer` (offset 2,276 and 2,278 of our block) and ours into its own; the producer's bridge block is then at its control block + 2,272, and the host reads `struct winbridge` there (record 0105, section 9.2). On unloading it zeroes the peer. Everything is by fixed offset in a block that is at least 2,304 bytes (the bridge block ends at 2,304, where USBWIN's BPB area begins).

**One answer for both producers.** The public WINAUDIO project's header (github.com/ages2001/WINAUDIO, `src/inc/winapi.h`, SHA-256 `cb8e3b90338137ced20e389f63fd6b51f9c1199bb67aefe2dcd9ca0609c3dcdb`, GPL-3.0 as its LICENSE says) and its `winstor.asm` and `platvxd.c` state the same lookup under the older names (`WINUSB.SYS`, `WINUSB.386`): multiplex ids `D4h` (the USB driver) and `D5h` (the sound driver), VxD ids `3D34h` and `3D35h`, `WIN_MAGIC` `42433357h`, `WIN_BROFF` 2,272, `struct winbridge` offsets 0 to 28, `WBRG`, `WINRING_MAGIC` `47523357h`; the DOS sequence (`br_link`, `br_usbdos`, `br_wait`) and the Windows 95, 98 and ME sequence are the same as USBWIN 1.3's. The driver therefore serves both AUDIOWIN and WINAUDIO with one answer. That header is the interface reference; nothing is copied from it. Its bridge block has no MIDI bit in `outs` and no MIDI queue, so a producer of that age never sets the queue's marker and the MIDI paths stay idle. The public project's binaries (its `bin` folder) are the real producer for the guest readings (below).

**What the driver gives.**
- **The block.** A 2,304-byte block in real-mode memory, zero but for the fields listed: `magic` `42433357h` (0), `version` `0120h` (4), `size` 2,048 (6), `flags` as the optional WINUSB-interface program's shadow has them (record 0007, section 14), the options word (20) with `OPT_USB` set while this driver serves USB, the multiplex id `D4h` (36), and the bridge block (2,272 to 2,303): `magic` `WBRG` (2,272), `peer` (2,276), `outs` (2,299: the count of sound outputs in bits 0 to 6 and bit 7 for a MIDI output, written by the host's consumer from the engine), `state` (2,298), `beat` (2,300). The block is in the driver's resident memory (conventional, or the upper memory block under `DEVICEHIGH`), 2,304 bytes of it for every load (question 1265); the measured cost is recorded with the shell's caps (record 0049, section 8). No file of AUDIOWIN or USBWIN is read or written; AUDIOWIN writes its peer link into the block and the host reads it.
- **The answer.** The driver's INT 2Fh handler answers `AH` `D4h`, `AL` 0 as above, `CX` as it came, with `ES:DI` the block; `AL` 1 (WINUSB's calls) is not answered by the driver (`AL` as it came: the call chain continues) so that the optional program of record 0007, section 14, loaded later, still serves it and, finding the driver's block, uses it as its shadow instead of its own 2,048 bytes (its installation answer then unchanged for programs that call it).
- **The host's bridge calls.** `peer` is AUDIOWIN's bridge block at the control block named by the `peer` field (real-mode `seg:off` made linear by the image's own access to conventional memory below 1 MB and the HMA); `ring` is AUDIOWIN's ring, by the producer's physical address and size, mapped by the same access below the BIOS conventional ceiling, or through the image window from 110000h, with the mapped extent stated as the class core requires; `publish` nothing in DOS. The producer's state changes are read at each worker pass with the engine's poll; the block's `outs`, `state` and `beat` are written there too, bytewise in the order AUDIOWIN reads them.

**The ring in extended memory.** The worker maps a ring starting at 110000h or above through the image's register window (PWT and PCD). It gives the consumer 32 bytes, the PCM size (at most WINBR_PCM_MAX) and space for the two MIDI queues. The extent must fit in 32 bits and lie outside the full XMS allocation locked by INIT (emb_phys and emb_kb), which contains the image, tables and pools. The shell's `api_bounds` (`rdcucall.inc`) puts those bounds in `api_xms_lo` and `api_xms_hi` in the request area. The worker asks for the ring at each pass and the window reuses mappings already made. The consumer uses the returned pointer for PCM and MIDI. Where the window has no room the ring call refuses it and the consumer closes the stream.

**WINAUDIO loaded first** has looked for the USB driver before this driver is there. INIT therefore asks `AX` `D500h` once its own answer is given, and where `BX` `3357h` answers, writes the two peer fields as WINAUDIO writes them when it starts second (WINUSB 1.2's `br_link`). WINAUDIO stays loaded without this driver only where it has a sound device of its own, so a computer whose only sound device is USB needs this driver's line before WINAUDIO.SYS's.

**The clash rule.** At INIT, before hooking, the driver asks `AX` `D400h` (`BX` and `CX` 0). An answer of `AL` `FFh` and `BX` `3357h` is USBWIN.SYS, the optional program of record 0007, section 14, or another program: the driver does not answer, logs "WINUSB-compatible answer not given: another program answers" (draft, log only), and the bridge stays off for this load; an answer of `AL` `FFh` and `BX` `3357h` with `CX` `RDCU_WAPI_CX` is the optional program itself loaded before the driver (not possible from a device driver's INIT order, but kept for a loader that runs it first), treated the same way. Any other answer: the driver answers. This is the only change to the driver's INT 2Fh chain: the driver's own multiplex id (found at run time in `C0h` to `FFh`, record 0007) and its signature are untouched, and a program asking for `D4h` gets the bridge's answer, nothing else.

**Two more cases of the clash rule (record 0105, section 9.6).**
- **USBWIN.SYS loaded after this driver** hooks INT 2Fh with no check for an earlier answerer, so its hook is in front of ours and it wins. The driver probes `AX` `D400h` through the chain when it links and at the worker's once-a-second pass; an `ES:DI` other than its own block means another answerer is in front. It then releases its bridge: `OPT_USB`, `state`, `outs` and the `WBRG` magic cleared in its block, `peer` zeroed, the host's peer call answering none (the engine closes the stream), the step-back logged (the draft line above, with "now answered by another program"). An AUDIOWIN already linked to this driver finds a block that is not running USB and stays silent until reloaded after USBWIN. Nothing is written into the other block.
- **`AL` `04h`** (WINAUDIO's V86 monitor, started by WINAUDIO.SYS with its default settings, handing its VCPI interface to the USB driver loaded before it: `ES:DI` three descriptors, `EBX` the protected-mode entry): taken as WINUSB takes it (record 0002, section 4.17): the descriptors and the entry are copied where `DE01h` would have put them and the calls made in V86 mode switch through the monitor. The driver answers `AX` `0` where it answers `D400h`; where another program answers, it takes the interface and passes the call on unchanged. Every `AL` but `00h` and `04h` goes down the chain with registers and memory untouched.

**386 enhanced mode on Windows 3.x (built).** Here the producer asks no VxD: it goes on reading the two control blocks its DOS driver linked in DOS, as it does with USBWIN. The sound part of `RDCUENH.386` therefore serves the DOS block. The hand-over gives the block's DOS linear address (`RDHO_SETTINGS.bridge`, 0 where the answer is not given), and the part reads and writes it through the System VM's mapping. It publishes `beat`, `state` and `outs` in it, only while the block carries `WBRG`; `outs` counts the outputs the engine has, so it rises when a device is ready, falls on removal and is 0 after the stop at Windows' end. The block's `peer` names the producer's block, whose bridge gives the ring at `lin`; only an address at or above `80000000h`, the VxDs' memory, is taken, since a DOS driver leaves a lower one there, and the part clears that field at its stop. Nothing is mapped. No VxD is added for it: the bridge is in the sound part of both image forms, with and without Bluetooth, and is left out with that part. Device id `3D34h` stays `RDCUBTB.386`'s (record 0054): it serves a Bluetooth stack's VxD services and has no API entry, while WINAUDIO on Windows 3.x calls none of those services, asks `Get_DDB` only from Windows 95 on, and its Windows driver, which knows the number, takes a VxD without an API entry as absent. The Windows 95 form (a VxD answering `Get_DDB` for `3D34h`) is not built here; where it is built, it has to be one VxD with that bridge.

**Fixtures (written before the code, each seen failing, with altered copies).** In `tests/dos-host`: (1) the answer: `AX` `D400h` returns `AL` `FFh`, `BX` `3357h`, `ES:DI` a block whose `magic`, `version`, `size`, `OPT_USB`, multiplex id and offsets 2,272 to 2,303 are those above, byte for byte, against a table written from `winapi.h`'s layout; every other byte 0; `AL` 1 not answered; (2) the clash: a model INT 2Fh chain where `D4h` is already answered with `BX` `3357h` leaves the driver's hook uninstalled for `D4h` and the bridge calls answering "no bridge"; where `D4h` is free the answer is given; the log line; (3) the layout offsets: a compile-time and run-time check that the host's reads and writes of `peer`, `outs`, `state`, `beat` and the midi queues are at the offsets `struct winbridge` and `struct winbrmidi` have, with altered copies moving each; (4) a model producer (the class record's stand-in) writing `peer` and the block through the real-mode address the driver gave, the host reading a low ring inside conventional memory and a high ring through the image window, with altered copies for the bounds and mapping; (5) the optional program loaded after the driver reuses the block (shadow identity); (6) the later USBWIN: a model chain where another answerer is installed in front after the link, the probe finding a foreign `ES:DI`, the bridge released (the fields above cleared, the peer call answering none, a stream closed, the log line), and an AUDIOWIN already linked left with a block that reads as not running; (7) `AL` `04h`: the descriptors and the entry taken, the call answered where the driver answers `D400h` and passed down once unchanged where it does not, the gate in V86 mode then admitting calls through a server that answers `DE00h` only with `BX` `5733h` and following its `INT 67h` vector, with altered copies; (8) the unload: a zero `peer` ends the stream and `state` returns to 0.

**What cannot be shown on the host.** A single guest reading with /NOV86 found the real producer linked, with its ring in its own extended-memory pool at physical 015CC000h in a 32 MB guest. The former bound refused the ring on 44 passes and no sound reached the USB device. Playback through the new mapping is still owed. The sequence with the real producer (its INIT order, its 3-second wait, its ring) is read with the public WINAUDIO project's binaries: DOS with this driver then WINAUDIO.SYS (`/USBSB` where there is no other sound device), the start message naming the USB bridge and the Sound Blaster emulation heard through a USB Audio device; the step-back case with USBWIN 1.3 (the maintainers' copy: USBWIN.SYS `/USB` loaded first, this driver second, WINAUDIO.SYS third; this driver steps back and logs it, WINAUDIO bridges to USBWIN); and 386 enhanced mode once the stub VxD exists. These legs are listed in `docs/testing/untested-release-1.md` with the project's commit and the SHA-256 of each file used. The binaries are used only in guests, never kept in a repository or kit.

**As built (S2f; this paragraph amends the block's placement above).** The block is not in the shell's resident image, which section 14.3's size reading showed it cannot fit. INIT makes it on its success path, after the clash probe found `D4h` free, as its own paragraph-aligned memory, together with the paragraphs of the sound helpers (below): the 144 paragraphs and the helpers' asked of the XMS driver as one upper memory block (XMS function `10h`), kept where it lies outside the EMS page frame (INT 67h function `41h` where `EMMXXXX0` is installed) and freed (function `11h`) otherwise; else the same paragraphs after the shell's resident end, on a paragraph, given to DOS as part of the driver's break address (in an upper memory block under `DEVICEHIGH`). After a clash, only the helpers' paragraphs are made. INT 21h function `48h` is not used at INIT: record 0002, section 4.5, read FreeDOS 1.4 halting after it. Since that second place is INIT's own code until INIT returns, `wcb_place` lies in INIT's part beyond the largest such memory (an assembly-time check) and, as INIT's last step, zeroes and fills the block, copies the helpers and returns to DOS from there on the resident stack. The helpers, `wh_memory` (the UMB link of section 3) and `wh_chk` (the probe below), are position-independent and reach the shell's data through FS; the shell keeps only a far entry for each, so that its resident end keeps the 768 bytes record 0049, section 8, reserves for the INIT hand-over. The shell keeps the hook's branch, the block's segment and linear address and a state byte (`wcb_st`: 0 none, 1 answering, 2 withdrawn, 3 not given), which the image reads through the shell's request area. The block's fields are those listed above and the driver's segment at offset 34 (`drvseg`, as the optional program's shadow has it), by which that program knows the block as the driver's. The later-USBWIN probe is the shell's, since the image cannot call INT 2Fh: `wh_chk`, from `do_poll` on the shell's private stack once 18 ticks have passed (about a second), and not while the shell's interface is entered (`api_busy`) or Windows has the controllers (`ho_on`, which also covers the shell's own INT 2Fh paths at Windows' start and end); a foreign answer sets `wcb_st` to 2 and the hook stops answering at once. The risk that remains: the probe calls the INT 2Fh chain from a poll, so a foreign handler that the foreground program had entered and that is not reentrant could be entered again; the poll runs only where DOS is safe, as every poll of the driver does; the image, at its next pass, clears the fields named in the clash rule, its peer call then answers none, and it logs the step-back. The image logs the INIT step-back ("not given") at its first pass. The host's ring call takes the producer's `phys` and keeps the low mapping below the BIOS's top (`40:13h`). The mapped extent there is the ring, its data and the two MIDI queues that may follow, bounded by that top. A low ring that overlaps the shell or the block is refused. `publish` writes `beat`, then `state`, then `outs`, so that a producer waiting on `outs` reads the other two settled. The driver has no unload: the block stays for the driver's life, and `RDCUWAPI.COM` loaded after it takes the block as its shadow (its own 2,048 bytes then not kept resident). **New assembly** (D43): the branch in `rdcu_int2f` (`rdcures.inc`), `wcb_answer`, `aud_memory`, `wcb_chk`, `ems_frame`, `wcb_init`, `wcb_place`, `wh_memory` and `wh_chk` (`src/dos/rdcuwcb.inc`), the call of `wcb_chk` in `do_poll` and the INIT part's include (`rdcudos.asm`), and `RDCUWAPI.COM`'s reuse of the block (`rdcuwapi.asm`, written new); this paragraph is their record (record 0002, section 4.1).

With the 0.12 serial exchange present, an in-segment bridge allocation extends
the DOS break and the API's protected shell span. The selected resident code
limit still governs whether serial handlers are present. INIT then plans the
serial staging block and its copied code after the bridge allocation and runs
the bridge placement from the INIT return path after the serial copies.

1265. **The switch for the answer** (section 14.7). The block costs 2,304 bytes of resident memory. (a) Answers only with `/AUDIOWIN`; (b) always on, as USBWIN's is; (c) on unless `/NOAUDIOWIN`. **Recommended: (a)**. **Decided by the maintainers: (b), always on.** No switch is read for it; the 2,304 bytes stay resident for every load; the clash rule above still applies.

The answer while Windows runs: `WINSOUND.DRV`, the AUDIOWIN driver for Windows programs, takes the answer to `D400h` for a driver it plays through (USBWIN) and lists USB devices that never come, ahead of `RDCUSND.DRV`. So while WINAUDIO/AUDIOWIN is loaded (it answers `D500h`), the driver and `RDCUWAPI.COM` give no `D400h` answer to the System VM from INT 2Fh `1605h` to `1606h`, nor at all in standard mode, where the caller cannot be told apart; a Windows program written for WINUSB then does not find the driver. A DOS box in 386 enhanced mode is answered as before, and without WINAUDIO/AUDIOWIN loaded everything is. `PLATDRV.SYS` and `PLAT.386` of `rdc-platform-drivers` tell this answer from `WINUSB.SYS`'s by CX (`RDCUWAPI.COM`) and by the name `RDCUSB` in the device header at the segment the block's word at offset 34 names, so both must stay. Copies of those two older than the commit in `src/dos/platform.commit` take it for `WINUSB.SYS` and leave the I2C bus alone, with `PLAT.386` in DOS after Windows too. Where `WINSOUND.DRV` stays in `SYSTEM.INI` with its DOS driver not loaded, it lists those devices; opening one is refused.

## 15. Sound and MIDI while Windows runs in 386 enhanced mode (DRAFT)

The optional part of record 0010, section 23, for tasks 8.1 to 8.5 and the
enhanced mode part of section 10. Not read in a guest.

**The path.** `RDCUSND.DRV`, `RDCUBEEP.DRV`, `RDCUMIX.EXE` and programs of a
DOS box call as they do without the part (section 6): INT 2Fh, which the DOS
driver's resident part hands to the enhanced mode driver (record 0010,
section 23). No front end has a second path.

**The files.** `src/win386/rdcuvsnd.c` is the part's table, the rings and the
calls; `rdcuvsnc.c` binds the audio and MIDI classes with the DOS host's own
binding, `src/adapt/rdcuaubd.inc`, which `src/dos/rdcuclb.c` includes too. The
engine, the synthesizer and the class cores are
rdc-usb-function-drivers'; the calls that need no ring are `rdcuapi.c`'s own,
built a second time with `RDCU_API_SOUND_ONLY`.

**The rings** stay in the program's memory, mapped and locked from the open
to the close. The checks of section 3 on magic, size and cursors are kept.
Instead of DOS's memory chain, a stream belongs to the virtual machine that
opened it: only that machine controls it, and it is closed when the machine
ends.

A ring at offset 0 of its segment whose preceding paragraph reads as a DOS
memory control block has that block watched: freed, given to another or made
smaller, the stream closes and the memory is not written. A ring elsewhere in
a program's memory, or one that begins a 4 KB page, has no such guard: a DOS program that ends without closing
a recording stream there may have one more ring's worth written.

A device's MIDI input belongs to the machine that opened it until it closes it
or ends. An open answers its number in `retlen` (the DOS driver answers 0) and a
close may name it in `arg2`. That machine may open the input up to eight times,
and the input is given up with the last of those closes. A close that names a
number not held, one already closed or one from an earlier holding, is answered
taken and closes nothing. A close that finds the device gone gives the input up.
In standard mode an open has no number, and a close asked again after the driver
was busy takes the input whole, a later open by another program included.
So `RDCUSND.DRV`, which asks a refused close again later, never closes a later
open. A close with `arg2` 0 takes the input whole, as before.

**An open gives its ring's length.** The enhanced mode driver locks the ring
before the part sees the call, so `buflen` of `RDCU_FN_AUD_OPEN` is the ring's
header and data together. The DOS driver does not read it there. This
repository's programs give it; for a program that leaves it 0 the driver locks
to the end of the ring's segment and gives the part that figure.

**Setup's mark.** An image that holds the part holds the sixteen bytes
`RDCUPART:SOUND:1`. Setup writes the Windows sound drivers' lines for enhanced
mode only where the `.386` it installs has them and the part is chosen.

**Sound from a DOS box** while Windows plays: a program using the driver's
sound calls is mixed with Windows' sound, at most 32 streams in all. A program
that drives a Sound Blaster's ports is not this driver's; a sound driver
installed for that, WINAUDIO among them, is not touched.

**The mixer's settings.** The DOS driver keeps `RDCUSND.VOL`'s records and is
not asked while Windows runs in enhanced mode, and they are not handed to the
enhanced mode driver. As section 5 has it, the settings are then
`SYSTEM.INI`'s `[rdcusnd.drv]`: `RDCUMIX.EXE` writes a key for each control of
each present device after a change (`RdcUsbMixer.VVVVPPPP.Master` and `.Wave`,
`.Synth`, `.Input`, `.Cd`, `.Line` as `left,right`; `.Mute`; `.Source`; the
eight digits the vendor and product IDs), and `RDCUSND.DRV` sets the keys that
read whole when a device appears in its list, in `src/sound/rdcusini.c`'s form.
A key that is absent or damaged sets nothing, so no device is turned up by one.
Limits: settings saved in DOS or in standard mode are not those of enhanced
mode; two devices of one make share their settings; Windows 3.0 without the
Multimedia Extensions has no `RDCUSND.DRV` and sets none again; `RDCUATST`'s
saved settings are not reached from a DOS box.

**Timing.** The worker is asked every 10 ms and on Windows 3.0 may come a
timer period, 55 ms, late. The engine mixes 120 ms ahead, with 60 ms of
cushion at a stream's start: estimates, to be read with a stream playing.

**Tests.** `tests/sound/inimodel.c` for the settings' form; `tests/dos-host/vsndmodel.c` with the real engine, a model core of
two machines' memory and a model device; `vsndmodel.py` runs it and its
altered copies.
