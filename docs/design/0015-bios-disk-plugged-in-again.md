# 0015: A BIOS disk plugged in again

**Status: proposed, built.** Section 2.1 (Windows 3.x in 386 enhanced mode) changes section 2 for that case. Roadmap task 3.5; design record 0013, D12 and D14; issues 0012 and 0013. It rests on the maintainers' answer to the roadmap's question 407 (maintainers: "Never serve it again (Recommended)"), which supersedes questions 400, 404, 405 and 406 and the form of this record built before it (a watch of the disk's tables, removed). 401 as that answer has it; 402 decided under the maintainers' standing instruction (quoted at question 390), an independent review agreeing; 403 answered by the maintainers; 408 decided under the standing instruction, an independent review agreeing; 409 answered by the maintainers.

**Rests on:** record 0002, sections 4.5 (the BIOS disks served), 4.11 (a unit's write after a change), 4.15 and 4.16 (the stop and fresh start) and 4.34; record 0013, D12 to D14; the readings of `docs/testing/dos-host-bios-replug.md`. The behaviour of WINUSB 1.4-pre is stated from its source (section 3); none of its text is taken. Test code's layout of the DPB is RBIL's.

## 1. The fault

A USB disk the BIOS numbered is, to DOS, a fixed disk: DOS asks nothing about a change of medium, and keeps its FAT, directory and data buffers and what it knows of the volume. The driver served such a disk again, whenever one with the same identity was plugged in, with no other check (`rdcu_bios_match`). The identity is a hash of the vendor and product ids, the revision and the serial number, so two sticks of one model without serial numbers, or with the same one, share it.

Read in QEMU with the build before (the test record): on MS-DOS 6.22 and FreeDOS 1.4, on UHCI, OHCI, EHCI and xHCI, with and without `SMARTDRV` or `LBACACHE`, a stick to which another computer added a file in the root lost that file: DOS wrote its old root directory and FAT over the new ones and its next file over the new file's clusters, with no error. A file added in a subdirectory came to share its clusters with DOS's next file. A volume made anew by another computer, and another stick of the same model and serial number with another size, were written with the old volume's tables.

Nothing of INT 13h makes DOS look again at a fixed disk, the time a disk was away proves nothing, and nothing short of the whole disk shows that nothing on it was changed (question 407).

## 2. The rule

**A disk that has been seen to be away is not served under its old letter again.** It gets letters of this driver's, as any disk plugged in, with DOS's change of medium and section 4.11's rules; the old letter answers "not ready" until the machine restarts, whatever comes, the same disk unchanged included. Nothing DOS or a disk cache held of it can reach a disk.

**What "away" is:** the storage core lost the disk or its medium, however short a time. `rdcu_stor_watch` sees it at each worker pass: the slot holds no device, or its medium is out, or its medium generation is another than the one registered. The core gives each attach and each new medium another generation, so that a disk that went and came between two passes is away too. `bios_gone` then puts the BIOS disk into a state of its own for good (`BS_AWAY`), and no match is made after the boot wait's end.

**A departure a command meets** (`sd_lost`, `rdcurw.c`). A command of a disk's answered with no medium (3Ah, as not ready or as a unit attention), with a medium change past the disk's first command (28h), or with the device gone, ends the disk there: `sd_rw` gives the block layer "gone", which it does not send again, nothing more is sent for that disk, and the BIOS disk it served is latched `BS_AWAY` at once, its INT 13h calls answered `80h` from that call on. The storage core moves the slot's medium generation for some of these only at its next pass, and for no medium said as a unit attention not at all, so that without the latch a command sent again by the block layer's retries, or the next request, could be answered by another medium under the same generation and served through the BIOS disk's old number. The slots' watch then takes the lost disk out and puts a disk in its place only once the core has given the slot another medium generation. No other slot's disk and no other BIOS disk is touched.

| What happened | What the core does | The BIOS letter |
|---|---|---|
| A transfer fails, the bulk-only reset recovery, a stall cleared, a command sent again | The device and its slot stay | Kept |
| A USB reset of the device by the core with the device re-read (`UsbResetDevice`), the same descriptors and identity | The slot and its medium generation stay. On this host nothing asks for it | Kept |
| Unplugged; its hub unplugged or lost its power; its port disabled by the hub or the controller (over current, a bus error); a connection change seen with a device connected | Detached, and attached anew | Lost: a connection change is all an exchange shows, and a port disabled without one is detached by the core as well, so no proof is left |
| The medium changed or taken out, or the device says so (unit attention 28h, or no medium, 3Ah, answering a command) | A new medium generation; for no medium said as a unit attention, none | Lost, at the command that meets it where one does. Some sticks may answer 28h after a reset although nothing was changed; it cannot be told |
| A re-enumeration the core makes because a device stopped answering | Detached, and attached anew | Lost |
| A controller that fails and is started again | Every device detached | Lost |
| An APM suspend or standby the driver sees, and a resume event without one (record 0002, section 4.15) | The controllers stopped and started afresh, every device detached | Lost: question 409 |
| Windows in 386 enhanced mode and Windows 95, 98 and ME, started and ended (section 4.16); the BIOS hand-back (section 4.35) | The same | Lost: question 409 |
| Any storage device seen to leave, or any disk's medium seen to leave, come or change in any reader, between the driver's start of the controllers and the match's end at the boot wait's end | Below, "Before the match" | Not given to any disk: the number of a BIOS disk that one matched answers "not ready" |

**The stop and the fresh start** (question 409). Whether a disk left while the controllers were stopped cannot be shown with what there is: each core's start resets its controller, which clears the ports' connection changes, the BIOS or Windows may have driven the controller and cleared them meanwhile, and a suspend can take the ports' power. It fails closed. A machine started from such a disk needs a restart after a suspend; Windows does not start there (question 104). What could show it for a suspend alone is rdc-usb-core's suspend with the devices kept (record 0002, section 4.32, question 298), which this host does not take.

**Before the match** (`departed`, `medium_moved`). One answer for the host, not one for a slot: a disk may come into another slot while another stick has its own, a medium into another reader while its reader stays. Where any of these was seen, no disk is served as a BIOS disk at that start of the machine, the match undone before the block layer asked of it (`match_undo`):

- a device left, taken by a class or not, whose configuration has a storage interface or is not known, a failed enumeration included (the class's detach, `stor_detach`);
- a disk slot's medium generation is past its first attach's, at the match's end, whether or not a disk was ever registered for it: the core's media service counts every medium it finds gone, come or changed there (a CD drive's does not count);
- a registered disk's medium was found gone by the slots' watch;
- a command the driver sent was answered with a medium change (28h) or no medium (3Ah, as not ready or, as QEMU's reader answers its first command after the medium went, as a unit attention), or the slot was gone, the match's own reads among them; the count is asked after the last of them. These counts in `sd_rw` (`rdcurw.c`) are read in the guest (`--event mediaswap`) and, through the transfer path, by the host model `rwmodel.c` (section 7).

So another stick taken out, a card put into or out of any reader, a reader whose card became ready late, or a device that fails to enumerate, while the driver loads, costs a restart too: the simplest rule that is safe for what is seen.

**What is not seen.** The rule covers what the core or a command showed. A disk or a medium that went and came, or was exchanged, and shows none of it is taken for one that stayed, where the same sectors are at the boot match's places (record 0002, section 4.5):

- between the BIOS's reading of its sectors at INIT and its controller's start, and from there to the device's first enumeration;
- a medium, between that and the end of its slot's attach: the attach takes the device's unit attentions (28h among them) while it waits for the unit to be ready, as it does each stick's own at its power on, and gives the first generation to what is there at its end, "no medium" too;
- a medium exchanged between two polls of its reader (1,500 ms) in a reader that reports neither no medium at a poll nor a unit attention afterwards: before the match and after it. A reader that clears its unit attention by itself, or never raises one, is such a reader; after the match a reader's medium then goes on being served;
- a device exchanged without a connection change its hub or controller reported (a switch or an adapter that keeps the bus connected and changes what is behind it, and answers with the same descriptors);
- a disk changed from its other side while it stays connected (a disk of two hosts, a device that is written by its own firmware or over a network);
- a disk whose number the BIOS gave and that the driver does not match, or whose number is left to the BIOS: not the driver's.

### 2.1 Windows 3.x in 386 enhanced mode: the number given back

Decided by the maintainers for this case only, in place of their answers to questions 407 and 409 ("Do as usbwin does", by the way described here). Everywhere else section 2 stands: standard mode needs nothing, Windows 95, 98 and ME, a suspend, a restart and a disk pulled are as before.

USBWIN 1.3 keeps the number by the CRC-32 of sector 0 and marks DOS's drive parameter blocks; section 3 has what that does with unwritten data. Here nothing of DOS's is marked. The disk is served under its old number only when all of these hold:

1. **The Windows driver saw it there the whole time.** At its close the VxD writes into the offer's header (its byte `reserved1`, `rdcu_bios_kept` in `rdcubm.c`) the BIOS disks it serves whose slot holds the same medium generation and identity, not lost. A disk that left at any time since the VxD matched it is away there and has no bit; one the VxD matched more than 5 s after its wait began has none either. Any other stop forgets what was noted or pending. No offer, or no VxD: no bit.
2. **It was noted before the stop** (`rdcu_wb_win_note`, in the stop asked as `RDCU_TA_STOPWIN`): served, with its identity, logical unit, size, block size, port and route, and the CRC-32 of sector 0, of the first sectors of the partitions its table names, of every extended boot record, and of the first sector of every volume DOS can have of it with where it starts (`win_mark`); a disk that is one FAT volume from sector 0 on, by sector 0 alone; otherwise volumes not all known, not noted. It is noted at every Windows start the driver stops for; where no VxD takes over, no bit comes back and nothing is armed. Nor is a disk of device blocks larger than 512 bytes, which the BIOS can offer in 512-byte sectors: it gets letters of its own, as before this section. The same for a disk the BIOS describes by cylinders, heads and sectors only (no 48h count) whose own size is larger than that product: the offer carries the product, the VxD does not match such a disk, during Windows or for the number, as before this section. Nor is a partitioned disk of 2^32 sectors or more (2 TiB with 512-byte sectors): the walk of its volumes is in 32 bits, so it too gets letters of its own.
3. **It comes back the same** within 10,000 ms of the start's asking (`WB_REFIND_MS`): all of 2, in the same place. An INT 13h call of its number waits that long, as for Windows 9x's boot disk. It is served before any letter is given to a partition of it.

**What a disk written in Windows looks like.** Files change the FAT, directories and data, none of which is compared; the sectors compared are not written by files. DOS's own buffers stay right because Windows 3.x writes through DOS.

**What the keys do not see.** A stick written elsewhere keeps all of them: only 1 refuses it. Between the stop at Windows' start and the VxD's match, and between the VxD's flush at Windows' end and the start after it (1 to 2 s each), no side watches the port; a disk exchanged then, for itself changed elsewhere, is served. The maintainers accept this. The cores' starts reset the controllers and clear the ports' connect-change bits, so reading them would need a change in rdc-usb-core; not taken.

**Test:** `bmmodel.c` section 16 and `bmalter.py`; guest readings owed.

## 3. Options weighed

- *A watch of the disk's tables* (built first, removed). Not safe by any table watched: files exchanged between subdirectories leave the FAT as it was (question 407).
- *Writes refused until DOS reads the disk again, and DOS made to* (WINUSB 1.4-pre's way, with a refusal added). WINUSB 1.4-pre's `match_bios` (`blk.c`, SHA-256 in record 0013, section 8) knows a disk plugged in again by the CRC-32 of its first sector alone, and marks the partitions DOS has of it; `bds_rebuild` (`winstor.asm`) then sets byte `18h` (`17h` on DOS 3) of each such DPB to `FFh` at a safe moment of the timer. It does nothing where DOS has no drive data tables, so nothing on FreeDOS. Read here, with the mark made by a test program (`dpbmark.inc`) after the plug: with no unwritten buffers it works, on MS-DOS 6.22 with and without `SMARTDRV` and on FreeDOS 1.4. It does not work:
  - with an open file's unwritten buffers on MS-DOS 6.22: DOS asks for the old volume ("Invalid disk change writing drive D", a volume that was never named), and after Fail writes its old sectors all the same: 31 clusters of the other computer's file overwritten, with `SMARTDRV` the old FAT and root directory as well;
  - with an open file's unwritten buffers on FreeDOS 1.4: the mark is not consulted on the file's handle; old FAT and directory written, no error;
  - under `LBACACHE` on FreeDOS 1.4: the cache answers with the old sectors, the old FAT written, no error;
  - on an unchanged disk with an open file, it costs MS-DOS a critical error and the commit that would have worked (read with `--change none`).

  **The defect is therefore partly solved in WINUSB 1.4-pre** (clean buffers, MS-DOS), and its fix is not right for a disk with unwritten data or, by its own test, on FreeDOS; its match by sector 0 alone also takes another stick with the same first sector. Not taken (question 402, (b) not adopted).
- *Served for reading, writes refused, until a restart.* DOS then reads old directories from its buffers and new data from the disk, and shows a mixture. No.
- *Writes refused once and then dropped, as section 4.11 does for a unit* (question 403, the maintainers' answer: refused each time).

**What it costs.** The old letter does not work until the machine restarts, the disk DOS started from included. Under `SMARTDRV` with its write cache on, a write to the old letter ends in its "serious disk error" box, whose only answer is Retry and which then does not end until the machine restarts. `docs/using/dos-driver-limits.md` says so.

## 4. The drives MS-DOS has of a disk (issue 0013)

The driver gives a partition DOS has no letter of its own, by its first sector in DOS's drive data tables. MS-DOS 6.22 gives a logical drive's from its own partition table (63 for each; read), so such a volume got a second letter. When a disk is matched, `dos_drives` (`rdcubm.c`) puts each drive MS-DOS has of it to a volume of its partition tables: by the sector of the disk first; then, as many drives as volumes of each such sector, by the sector of the logical drive's table; and puts `mounted[]` right. It holds nothing and takes no heap.

It is conservative: where MS-DOS's list is not whole (`bds_whole`: more than 16 drives), a table cannot be read or is one it does not follow, a drive finds no volume, or a volume is left that a drive may be, `nmounted` is set to `0FFh`, as on FreeDOS: every partition of every BIOS disk this driver serves is taken as DOS's and none gets a letter of the driver's while it is served. So a volume never has two live letters, at the cost of a letter for a partition DOS has none of. The interface's answer about the BIOS disks' drives (`RDCU_FN_BIOSMAP`) then says not known.

## 5. Question 391: the status of a BIOS disk that is gone

What each DOS shows, the disk out, a file written to it (`replugrun.py --gone-cmds`; `I13STAT.COM` gives DOS another status in the driver's place for `80h`):

| | `AAh` | `80h` |
|---|---|---|
| MS-DOS 6.22 | `General failure writing drive D` | `Not ready writing drive D` |
| FreeDOS 1.4 | `Error writing to drive D: DOS area: general failure` | `Error writing to drive D: DOS area: drive not ready` |

By question 391's (a), `80h` reads as "not ready" on both and `AAh` on neither, so the driver answers `80h` (`rdcurw.c`, `I13_GONE`) for a BIOS disk that is gone or ambiguous (record 0002, section 4.5). `AAh` is kept in the shell for a call that came while another is served (`rdcui13.inc`), which is another case, and for a call refused while Windows or no VCPI (`rdcures.inc`), left as it is. WINUSB 1.4-pre answers `80h` for a gone disk (`i13xfer`), as here.

## 6. What changes

- `src/dos/rdcubm.c`: `BS_AWAY`, set by `bios_gone` and by the match; `stor_detach`, `departed`, `medium_moved` and `match_undo`; the slots' watch, `rdcu_stor_watch`, moved there from `rdcustor.c` for the host test, with lost media counted, and a disk lost by its own command taken out with nothing put in its place until the slot's next medium generation; `rdcu_bios_match` serves nothing, and says it of a disk that was away; `dos_drives`, `dos_volumes`.
- `src/dos/rdcurw.c`: `sd_rw` and `serve_i13`, moved out of `rdcustor.c` for the host test; a command answered with a medium change or no medium counted; `sd_lost`, the departure a command meets (section 2); `I13_GONE`, and for a transfer that left its BIOS disk away.
- `src/dos/rdcustor.c`: the class row names `stor_detach`; `rdcurw.c` included after `rdcubm.c`; a disk's `lost` and `lostgen`.
- No shell file, switch or setting; of the range map, only `rdcurw.c` named among the files written new; no assembly of the driver. **New assembly** (D43), test code only: `holdfile.asm`, `i13stat.asm`, `dpbmark.asm` and `dpbmark.inc` in `tests/dos-host`.

**Waiting:** the comment that names `AAh` as the image's status in `rdcui13.inc` (held by `dos-ranges.json`, which other branches change).

## 7. How it is tested

- **Host test** `tests/dos-host/bmmodel.c`, run by both builds: a disk away, as it was, another; twenty sequences before the match through the slots' watch and the class's detach, with the storage core's slots modelled (a disk back in another slot with another stick in its own, with the same identity and another; a medium taken from one reader to a second, seen by the watch, by the core alone and in an empty reader; one the match's own reads show, among them); the drives of a primary and two logical ones as MS-DOS 6.22 and by the disk, in another order; every case of section 4 that is not all known. `bmalter.py`: 38 altered copies of `rdcubm.c` beside the 18 before, each of which it fails.
- **Host test** `tests/dos-host/rwmodel.c`, run by both builds: `rdcurw.c`, `rdcubm.c` and the block layer (`rdcublk.c`) as the image builds them, over a model of the storage core's slots that answers each command from the medium a slot holds or with a response put before it. Two sticks matched as `80h` and `81h`; the medium of the first taken for another under the same generation; then no medium as a unit attention (6/3Ah), as not ready (2/3Ah), a medium change past the first command (6/28h) and the device gone, each met by a read and by a write: one command, nothing sent again; `80h` "not ready" then and after, the disk's own reads refused; `81h` served and written; the slots' watch taking the disk out, nothing in its place until the core's next generation, then a disk of its own read from the new medium, `80h` still away. A disk of no BIOS disk ends the same way; an error that is no departure (3/11h) is sent again as before; 6/3Ah in the match's own read serves nothing. `rwalter.py`: 9 altered copies of `rdcurw.c` and `rdcubm.c`, each of which it fails.
- **Emulator readings** `tests/dos-host/replugrun.py`: a stick unplugged through QMP, its image changed or not while QEMU holds none of it, plugged in again; its hub; an APM suspend and standby; Windows' broadcasts; the final image compared sector by sector; MS-DOS 6.22 and FreeDOS 1.4. `docs/testing/dos-host-bios-replug.md`.

## 8. Questions

- **400, 404, 405, 406:** of the watch; superseded by 407's answer.
- **401. What is done with a disk that came back:** letters of its own, the BIOS disk "not ready" until a restart; by 407's answer whatever comes.
- **402. WINUSB 1.4-pre's mark of the DPBs:** (a) not taken (recommended: the readings of section 3); (b) taken beside. Decided as (a), an independent review agreeing.
- **403. A write to the old letter:** answered by the maintainers (maintainers: "Refuse every write (Recommended)"): refused each time.
- **407. A disk that was away:** answered by the maintainers; the roadmap has the words.
- **408. A logical drive MS-DOS has, by its table's own sector** (issue 0013): (a) put to its volume at the match, in `rdcubm.c`, and where all is not known no letter of the driver's (recommended); (b) `read_bds` and `bios_mounted`, WINUSB's lines, changed for it. Decided as (a).
- **409. A disk after the driver's own stop and fresh start** (an APM suspend or standby, Windows in 386 enhanced mode), which cannot be shown not to have left: (a) lost, as one unplugged (recommended: 407's answer, failing closed); (b) served again where its identity and the boot match's sectors agree, which is what 407's answer rejects; (c) kept through an APM suspend by rdc-usb-core's suspend with the devices kept, once this host takes it (question 298), and lost after Windows. Answered by the maintainers as (a), with (c) left open to later; the roadmap has the words.
