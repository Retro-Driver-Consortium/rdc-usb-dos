# 0055 - The user chooses which parts the DOS driver loads

**Status:** the choices, switches and Setup (sections 2 to 4) built. The maintainers decided all three of the following for DOS release 1: the smaller pool (section 5), unchosen parts not loaded (section 6), and a new installation with no optional part chosen. Sections 5 and 6 are not built yet. Every user-visible name and text here is a draft.

## 1. What each part costs today

Sizes of `RDCUCORE.BIN` as linked (code, data and BSS), from the module sizes in the map of a build of this tree. The shell's figures are from its symbol map.

| Part | Extended memory, KB |
|---|---:|
| Shared code, UHCI, OHCI, EHCI | 407 |
| xHCI | 311 |
| Thunderbolt and USB4 | 238 |
| Disks | 145 |
| Sound and MIDI | 122 |
| Serial ports | 53 |
| Keyboard, mouse, touch | 42 |
| Cameras | 28 |
| Programs' own transfers | 21 |
| CD and DVD | 10 |

The image is 1,377 KB. The XMS block also holds the pool (3,840 KB), the transfer buffers (128 KB) and the page tables, about 5,370 KB in all.

Conventional memory: the shell keeps 36,314 bytes (controller interrupts, the default); 34,220 with `/POLL`; 29,306 with `/WIN`, or with `/NOSER` and `/POLL`. The sound bridge's block, 2,592 bytes, goes in an upper memory block, or in conventional memory where there is none.

`/NOHID`, `/NOMSC`, `/NOTB` and `/NOXHCI` with their companions leave a device or controller alone and free no memory: the image is loaded whole and the pool has one size.

Windows 1 to 3 in real and standard mode: each driver is a file of its own, loaded only where `SYSTEM.INI` or `WIN.INI` names it, so it is already a choice. Loaded sizes from the segment tables: `RDCUMOUS.DRV` 3.5 KB, `RDCUWHL.EXE` 17 KB with its stack and heap, `RDCUSND.DRV` 31 KB, `RDCUBEEP.DRV` 13 KB, `RDCUCOMM.DRV` 58 KB (in place of Windows' `COMM.DRV`).

## 2. The choices

| Choice the user sees | Key in `RDCUSBD.INI` | Switch |
|---|---|---|
| Keyboard, mouse and touch | always (`RdcUsbDosNoHid` as before) | `/NOHID` |
| USB disks and CD drives | always (`RdcUsbDosNoMsc` as before) | `/NOMSC` |
| Serial ports | `RdcUsbDosNoSerial` | `/NOSER` |
| Sound and MIDI | `RdcUsbDosNoSound` | `/NOSND` |
| Cameras | `RdcUsbDosNoCamera` | `/NOCAM` |
| Thunderbolt and USB4 | `RdcUsbDosNoTb` | `/NOTB` |
| Programs' own USB transfers | `RdcUsbDosNoXfer` | `/NOXFER` |
| Bluetooth bridge for Windows | `RdcUsbDosNoBt` | `/NOBT` |

For the driver a missing key or 0 loads the part. Setup writes `1` for every optional part of a new installation that was not chosen (section 4), so a new installation loads none of them unless the user says so, and an installed computer, which has no such key, keeps what it has. As with the other flags of this file, a switch can only leave a part out; it cannot bring back one the file leaves out.

These names are the interface. They stay the same whatever lies under them (sections 5 and 6).

## 3. What an unchosen part does now

The image is still loaded whole.

- Sound and MIDI: the devices are declined, the sound bridge's block is not made and `WINAUDIO` finds no driver.
- Cameras: the devices are declined.
- Serial ports: as `/NOSER` did before; the shell drops its serial tail.
- Programs' own transfers: no transfer buffers are reserved.
- Bluetooth: the DOS driver names the plain enhanced mode image to Windows instead of the one with the bridge (record 0054, section 4), so the bridge is not in memory at all.

A declined sound, MIDI or camera device gets one line in the log, which `RDCUTRDO` shows, naming the key. The device stays in the USB tree with no driver. Nothing waits for it.

For Windows 3.x in 386 enhanced mode the choices are bits of the hand-over block's switches: 16 serial, 32 sound, 64 cameras, 128 Bluetooth, set meaning left out. The enhanced mode driver's side of this is not part of this record.

### 3.1 The sound drivers in enhanced mode

Setup writes the lines for `RDCUSND.DRV`, `RDCUBEEP.DRV` and `RDCUMIX.EXE` for enhanced mode only when the download holds the enhanced mode sound part and sound is chosen. It keeps Windows' own drivers and puts them back at removal, and when sound is left out later. Another sound driver on the PC (a sound card's, `WINAUDIO`/`AUDIOWIN`) is not replaced without a word: where Windows takes drivers side by side (`wave1=`, `midi1=`, `aux1=` in `[drivers]`) ours is added beside it; where it takes one (`sound.drv` of Windows 3.0), Setup asks.

As built (`windows_sound` in `rdcusetu.c`; `snd_beside`, `snd_off` in `rdcuedit.c`):

- Setup knows the sound part by the bytes `RDCUPART:SOUND:1` in the image it installs for that Windows. No image built today holds them.
- `wave=`, `midi=`, `aux=`: an empty key is taken; beside another driver (a card's, `WINAUDIO`'s) ours goes on the first free of `wave1=` to `wave9=`, noted in `[RdcUsb]` for the removal.
- Windows 3.0 without the Multimedia Extensions: `sound.drv=` is replaced only on a yes, Windows' own `sound.drv` included; `WINBEEP.DRV` is kept; where Setup asks no question (`SETUP.EXE`'s choices, `/Y`, redirected input) it is kept and said so.
- Sound left out later: the lines are taken back. A key changed since is left.
- The group's mixer item is made only where there is USB sound for it.
- `/STD` is unchanged: it replaces the drivers for real and standard mode.

## 4. Changing the choice

Run `RDCUINS` again, or edit `RDCUSBD.INI`. `RDCUINS /SET:RdcUsbDosNoSound=1` writes a key. The driver reads the file once, so a change takes effect at the next start of the computer, not at the next start of Windows. The Windows drivers of section 1 take effect at the next start of Windows. `RDCUTRDO` and the USB Tree show the devices and the log; they change nothing.

Setup takes the choice from `/PARTS:` (`ALL`, `NONE`, or a list of `SER`, `SND`, `CAM`, `TB`, `XFER`, `BT`), or asks once, before it asks "Continue", where it asks that: Enter keeps the marked parts. A new installation is one with no driver, settings file or driver line in its boot file, and no record of an earlier one; there nothing is marked, and where nothing is asked (`/Y`, `/CHOICES`, redirected input) and no `/PARTS:` is given, no optional part is chosen. `/STD` takes sound and MIDI, `/COMM` serial ports, `/WAPI` the programs' own transfers. `/SET:` and switches given after `/O` win over the choice.

`SETUP.EXE` shows the six as boxes in a window of their own, between its main window and its summary, and on Windows ME before the command it shows (there in `/PARTS:`, since no file is handed over). The boxes start as `RDCUINS` would count the installation; where they are left so, no line is written and `RDCUINS` counts for itself. Its file of choices (record 0053, section 3) takes an optional line `Parts=` between `Dos=` and the first `Windows=` line, in the form `/PARTS:` takes (`Parts=ALL`, `Parts=NONE` or `Parts=SND,TB`; upper case, no blanks). With no line the choice is as if none was asked. The field is `parts` of `struct choices` (`rdcuchs.h`), empty for no line.

Setup reads what an installation has before it changes anything: its settings file, or the one beside the driver a line names where the installation moves, less the switches on that line. Those switches are then taken off the line, since the file holds the choice. The switches are those Setup carries for every other switch, so on FreeDOS a part switch of an old line left in `CONFIG.SYS` counts like any switch there.

## 5. A pool that follows the choices (decided, not built)

The maintainers decided: the least of `RdcUsbDosPoolKB` drops from 3,840 to 1,536 KB, which replaces the answers to roadmap questions 207 and 209. Condition: running out of pool never crashes (issue 0007), and guest readings of the real use on UHCI, EHCI, one and two xHCI, with a keyboard, a mouse, four disks, a hub and a CD drive, and plugging while full, before it is merged.

The pool is the largest part. Today one size covers the heaviest case: two xHCI controllers, thirteen devices, sound and cameras.

Recorded emulator readings, heap in use and DMA pages: a keyboard and a stick on UHCI, 100,064 bytes and 31 pages; three sticks on EHCI, 113,840 and 63; every controller type with one xHCI and four sticks, 255,648 and 155; two xHCIs and four sticks, 1,097,136 and 148; a 320 by 240 camera, 1,552,400 and 346; a sound device with nothing open, 317,440 to 713,536 by controller (an earlier pin). The xHCI readings older than the present core understate its state, 435 KB for each controller.

`tests/dos-host/poolsplit.py`'s model, run with 0, 1 and 2 xHCI controllers, asks at the present two-fifths split for 1,450, 2,529 and 3,608 KB.

| Sound and cameras | xHCI controllers | Pool, KB |
|---|---:|---:|
| either one chosen | any | 3,840, as today |
| both left out | 0 | 1,536 |
| both left out | 1 | 2,560 |
| both left out | 2 or more | 3,840 |

`/POOL:n` still wins. What it needs:

1. The shell counts the xHCI controllers before it takes the XMS block, and counts one more where Thunderbolt is chosen, since one can arrive later.
2. The least of `RdcUsbDosPoolKB` goes from 3,840 to 1,536.

When the pool runs out: a camera or sound stream is refused. Other allocation failures are not all handled (issue 0007), so no size below one that the model and a reading cover is offered.

Not measured, and needed before this is built: serial ports' own use, sound with a stream open on the present core, and every row of the table in a guest.

### 5.1 Built, and what was accepted as it is (release 1)

The automatic size of this section is built. Accepted as it is:

- `/POOL:` followed by something that does not begin with a digit (`/POOL:-1`) is ignored; only a number outside 1536 to 6592 is brought into the range.
- Where the BIOS scan cannot tell how many xHCI controllers there are, the size stays 3840 KB. The count takes every xHCI controller the BIOS reports, also one the driver then leaves alone, and one more unless `/NOTB`, whether or not there is a Thunderbolt or USB4 interface. Known low: the `/POOL:n` entry of the switch documents does not say that the size stays 3840 KB when the scan fails; a scan that fails on a computer with USB has not been tried.
- The log line for an allocation that does not fit differs with the part that asked.

## 6. Unchosen parts not loaded (Thunderbolt and USB4, sound and MIDI, cameras and serial ports, built)

Order: Thunderbolt and USB4, sound and MIDI, serial ports, transfers, cameras; each part one step of its own.

### 6.1 One file, page-aligned ranges

`RDCUCORE.BIN` stays one file. Each optional part's objects come last in the link order, one part after another, between boundary objects. A boundary object (NASM) opens `_TEXT`, `CONST`, `CONST2`, `_DATA` and `_BSS` aligned to 4,096 bytes and names the start; the next one names the end. So each part is at most five page ranges, known to the image from those names and written into a list for the shell (6.7, finding 6). No compiler option changes. With `-zm` each function is a `_TEXT` contribution of its own, and the linker combines contributions of one name in the objects' link order, as this tree's verbose map shows; the build check proves it for the release and the test image and stops the build otherwise (6.4).

### 6.2 What the shell does

Linear addresses do not change. The shell copies the file into the XMS block leaving out the ranges of each absent part, takes a block smaller by their pages, and marks those linear pages not present. The linear span and the physical size are two figures: the span stays for the 8 MB window check; one checked layout of the packed pages serves the allocation, the copy, the zeroing of `BSS`, both page tables (the second one's place too) and the pool's place.

Which parts are absent is settled before the block is taken and not changed after. Today the settings of sound, cameras and Thunderbolt are read in the second pass, which calls into the image: the keys and switches of every part move to the first pass, and the second pass honours what the first settled.

The list of ranges does not fit the image's header of 128 bytes: the header holds its place and count, each entry says whether the range is in the file or is zeroed, and the shell refuses a list that covers the header, base code or data or a stack. The image's physical memory is then no longer at one offset from its linear address: every physical address of image memory is taken through the page table (`rdcu_os_phys`; its one user today is the hand-over's table). The pool stays one contiguous range with one offset. No DMA into the image's own data is known, and the cores' pool arithmetic applies to pool memory only.

The boot loader (`RDCUBOOT`) loads the whole image.

### 6.3 One table of entries for each part

The base holds, for each part, a structure of function pointers with the exact prototypes, filled at build time with stubs. A loaded part's own table is found through its start boundary and copied over it before the first controller starts. Each stub is a C function of the same prototype, so that the register calling convention's stack clean-up is right, and answers "not there": no device, not this part's handle, an error code, or nothing for a `void` entry. A part's data is reached through an entry that returns its address, never by name. A part calls the base directly.

Arithmetic helpers (`rdcuar32`) are base.

### 6.4 The build check

A script reads each object's records and the link's verbose map: a part object's segments lie in its part's ranges and no other object's do; every fixup, resolved to its effective address (target symbol or segment plus displacement, segment and group relative ones included), lands in the base or in the fixup's own part; and a part object has no common or `COMDAT` record (6.7, finding 2). The one exception is the boundary object's word that names the part's table. The check also holds every part range to page alignment. Both builds run it, with altered copies.

### 6.5 The entries

Thunderbolt and USB4, from the objects of this tree:

| Callers | Entries |
|---|---|
| `rdcuusb` | `rdcu_tb_boot`, `_scan`, `_starting`, `_run`, `_up`, `_down`, `_down_done`, `_shutdown`, `rdcu_tbo_apply`, `rdcu_hp_wanted`, `rdcu_hp_settling` |
| `rdcuapid` | `rdcu_tb_view` |
| `rdcusvc` | `rdcu_tsv_is` (stub: no), and `rdcu_tsv_svc_` `dma_alloc`, `dma_free`, `dma_keep`, `pci_read`, `pci_read_at`, `pci_write`, `pci_write_at`, `sleep`, `wait_cancel`, `wait_cancelled`, `wake_work` |

`rdcu_tsv_xchg` and `rdcu_tsv_fine` are not entries: the atomic exchange and the fine clock serve every controller, so they move to the base.

Sound and MIDI (draft, for the next step):

| Callers | Entries |
|---|---|
| `rdcuclb` | `RdcuAuBrAttach`, `Detach`, `Work`; `RdcuAuMbAttach`, `Detach`, `Work`; `RdcuAuClMixer`; `RdcuUac1Parse`, `RdcuUac3Function`, `RdcuUacFunction`, `RdcuUacVersion`; the class table `RdcuAuClass` (data: an entry returns its address); `aeng_set` (a memory fill the base needs: give it a base copy) |
| `rdcuapi`, `rdcuapid`, `rdcuclb` | `adev_get` (stub: no device) |
| `rdcuapi`, `rdcuapid` | `aeng_ctl`, `aeng_mix`, `aeng_open`, `aeng_dev_midi`, `aeng_busy`, `aeng_init`, `aeng_poll`, `aeng_shutdown` |

The class rows of an absent part are still registered by the base, so that its devices are declined with their line.

### 6.7 The first review's findings, answered

1. **One layout for packing, allocation and page tables (critical).** One routine of the shell answers, for a linear page of everything the core window maps, its physical page or none. What it maps is the tables, the image, the pool, the transfer reservation where there is one, and the second page table's own place after them. It is computed from the frozen load mask, the list of ranges and the figures of the allocation being tried, and computed again for each retry (without the transfer reservation, or with the default pool). The allocation's size, the file's copy, the zeroing of `BSS`, both page tables, the second table's physical address and the pool's physical base all come from it and from nothing else. `coresize` stays the linear span: the pool's linear base and the 8 MB window check use it. The host test builds both page tables for every mask, with and without the reservation, checks that each present linear page has its own physical page inside the block, and that the file's bytes land there.
2. **References the check misses (high).** A script resolves every fixup of every object, in code and in data, to its effective linear address: the target symbol's or segment's address from the link's map plus the displacement, segment and group relative fixups and local symbols included. A fixup of the base must land in the base; a fixup of a part in the base or in that part. The one exception is the boundary object's word, named by its object, its offset and the one table it points at. It also fails unless every segment of every part object lies in its part's ranges and no other object's segment does, and fails common (`COMDEF`) and `COMDAT` records in a part object.
3. **Two services ordinary controllers need (high).** `rdcu_tsv_xchg` and `rdcu_tsv_fine` move to the base (6.5). Before the step is merged, every entry's stub is read against its caller for one that runs with no Thunderbolt device.
4. **Settings read after the load (high).** The rows of every part's key become first-pass rows, read by the shell like `RdcUsbDosNoXfer`, so the file and the switches are both settled before the block is taken. The mask is frozen there; nothing later sets a part's bit. `initmodel.py` checks a part left out by the file alone, by a switch alone and with `/NOINI`.
5. **Image addresses and DMA addresses (high).** One rule for every load: `rdcu_os_phys` takes the physical page of an image address from the layout's page map, and keeps the pool's own offset for pool addresses. An object of the base is physically contiguous on every load, since a part's pages are absent only between the contributions of objects, never inside one. So the hand-over's table, the one image address given out, is right with `/WIN` and with `/WINVXD` alike, and neither needs the whole image: the enhanced mode driver maps that table alone and runs its own image. A host check reads the table's address and length against the page map for every mask.
6. **The list's format (medium).** The header gains the list's count, at most 32, and its offset in the file, inside the first 64 KB and in the base. An entry is four 32-bit words: the linear start, the length, the part (1 to 5) and the kind (0: bytes in the file, left out of the copy; 1: zeroed memory, left out of the zeroing). Start and length are multiples of 4,096 and their sum does not wrap. A file range lies below the header's end of file bytes and a zeroed one above it; none straddles it, since a part's `BSS` is a range of its own. The shell reads the list in a second read and refuses one that breaks any of this, is not in ascending order, overlaps, touches the first page, the stacks or an entry point, or passes the image's end.

### 6.8 As built, the first step

`rdcupart.asm` holds the boundaries, `rdcutbb.c` the base's table and stubs, `rdcutbp.c` the part's table, `rdcutbrn.h` the part's own names, `scripts/check-parts.py` the check of 6.4, run by both builds. Where this differs from the text above: the list stands at +128 of the image, right after the header, and an entry holds the linear start, the linear end, the part and the kind; the shell takes its form as the build's check holds it, and holds no more than the table's size. The words that name each part's table stand after the list, in the header's segment: in a data segment of their own the linker placed them in the last part's range, and a load without that part faulted reading another part's word. The check refuses such a word, or the list, inside any range, and a table that lacks a stub or an entry for one of its functions. The end boundary of `_BSS` has four bytes of its own, since the linker drops an empty aligned end and the stack would begin in the part's last page. The part stays where `/PCIHP` is given, which it serves too. The image is told by a bit of the shell's own word, and `rdcu_os_phys` then takes an image address from the page table.

### 6.9 As built, serial ports

The part is number 4: `rdcusrg.c`, the serial class and its five bridge modules, and the table (`rdcusrbp.c`, `rdcusrbrn.h`); `rdcusrbb.c` holds the base's side with its fourteen stubs, each answering as the part does where `/NOSER` turns it off. It stands after the Thunderbolt part, between boundaries 2 and 3, and the list of 6.8 holds both parts in the order of their addresses. It is left out under `/NOSER` alone, so that row of the settings is a first-pass row (finding 4 of 6.7). By the link, 68 KB of extended memory are left out with it; the third boundary costs a computer that keeps the part about 3 KB.

### 6.10 As built, sound and MIDI, and cameras

Sound and MIDI is part 2: the class units of `src/class/audio` and `src/class/midi` with their table (`rdcusndbp.c`, `rdcusndbrn.h`); `rdcusndbb.c` holds the base's side. Its binding to the devices (`src/adapt/rdcuaubd.inc`, in `rdcuclb.c`) stays in the base, unchanged: its rows are registered as before, so that a sound device is still declined with its line under `/NOSND`. The binding names the two class tables by address (`rdcusndbd.h`); with the part out each is a table of nothing, and no offer reaches it. Under `/NOSND` every sound function of the programming interface, the saved mixer settings' with them, answers "no device", and no sound bridge is published. Cameras are part 3: the camera glue, its planner, its binding and the video core; `rdcucambb.c` is the base's side, and `rdcu_api_camera` is the base's in this image. Under `/NOCAM` a row of the base takes its place, which says why a camera is not used and takes none. The parts stand in the order of their numbers, between boundaries 1 to 5; each is left out under its own switch alone, and neither names the other. The list of 6.8 holds 20 entries. `tests/dos-host/partmodel.c` holds the base's side with each part out and in, with its altered copies; `initmodel.py` holds the shell's choice of pages for the four parts.

By the link, 152 KB of extended memory are left out with sound and MIDI and 44 KB with cameras. With both out the pool is also the smaller one of section 5.

### 6.11 As built, NVMe

NVMe is part 5: `rdcunvd.c`, the block glue, the command core and the part's table (`rdcunvbp.c`, `rdcunvbrn.h`), between boundaries 5 and 6; `rdcunvbb.c` is the base's side, each stub answering as a driver with no NVMe drive does. It is left out without `/NVME` (`RdcUsbDosNvme`, a first-pass row by finding 4 of 6.7), so that such a computer has no survey of the hot plug's ports and serves its slots as one with no NVMe code. The list of 6.8 holds 25 entries, and the shell's word of parts left out is 32 bits. Its pages are given back; the image's span, which the 8 MB window holds beside the pool, is not made smaller by any part, so the most `/POOL:n` takes is 6,400 KB for everyone.

### 6.6 How each step is read

The host check of 6.4; the shell's page arithmetic in `tests/dos-host/initmodel.py`; then in a guest, with the part and without it, a start on MS-DOS 6.22 and FreeDOS, a start and exit of Windows 3.x, and the part's device plugged while it is absent.

The risk: a reference the check does not see (a pointer stored in data and used later), or a physical address computed by offset, halts the computer or corrupts memory in code that works today.

## 7. Saving on a small computer

A PC with 8 MB, no xHCI, a keyboard, a mouse and a stick, everything else left out; extended memory in KB.

| | Saved | Left |
|---|---:|---:|
| Today | 0 | 5,370 |
| Section 3 (built) | 128 | 5,242 |
| With section 5 | 2,432 | 2,940 |
| With sections 5 and 6 | 2,894 | 2,476 |

Section 3 also saves 4.8 KB (serial) and 2.6 KB (sound) of conventional or upper memory.

## 8. Tests

`tests/dos-host/initmodel.py` holds the switches' bits, and `tests/installer/insttest.c` (section `parts`) Setup's choice. Owed: a guest reading of each switch with its device, on MS-DOS and FreeDOS, and of an image with every part left out.

## 9. What a new installation starts with

The maintainers' decision that replaces "a new installation with no optional part chosen" (the head of this record, sections 2 and 4): a new installation starts with every part the computer can use ticked; the page stays; an update keeps what the user chose. The rule is `parts_new_install` (`rdcuedit.c`), one for `RDCUINS` and `SETUP.EXE`:

| Part | Ticked on a new installation |
|---|---|
| Serial ports | always |
| Sound and MIDI, Cameras | with at least 15,360 KB of memory above 1 MB (16 MB; a guess until section 10 is measured) |
| Thunderbolt and USB4 | where the PCI BIOS has a USB4 host interface (class 0C0340h) or a Thunderbolt 3 one by its identity |
| Let DOS programs use other USB devices | no |
| Bridge to Bluetooth App | always |

The memory is read from CMOS 30h and 31h, which no memory manager hides; it is at most 64 MB there, which is above the line. In `SETUP.EXE` no port is touched: the BIOS is asked through DPMI (record 0053, section 11.1). A built-in input part (roadmap Phase 17) gets its rule in the same function.

A run that asks nothing (`/Y`, redirected input, `SETUP.EXE`'s choices with no `Parts=` line) takes the same, so that it matches Enter on the page (a proposal for the maintainers). `/PARTS:` gives any other set. Where the memory is too small Sound and Cameras are shown unticked and can still be ticked; Setup shows no extra text (a proposal).

## 10. The memory each choice needs

Read in QEMU with the 0.1.0.0 driver (one UHCI controller, a mouse, no xHCI), `HIMEM.SYS` and `SMARTDRV`'s own 2,048 KB, on MS-DOS with Windows 3.1 and Windows for Workgroups 3.11, which gave the same figures (emulator readings, single). "Base" is serial ports and the Bluetooth bridge; "all" adds sound and cameras. The figures are the XMS left after the driver has loaded, in KB, and whether Windows then started in 386 enhanced mode.

| Memory | No driver | Base | All |
|---|---:|---:|---:|
| 4 MB | 1,848, yes | 0, no on 3.1, yes on 3.11 | the driver does not load |
| 6 MB | 2,872, yes | 1,320, yes | the driver does not load |
| 8 MB | 4,920, yes | 2,344, yes | 868, yes |
| 10 MB | 6,968, yes | 4,392, yes | 2,916, yes |
| 12 MB | 9,016, yes | 6,440, yes | 3,940, yes |
| 16 MB | 13,112, yes | 10,536, yes | 8,036, yes |

So sound and cameras cost about 1.5 MB at 8 and 10 MB and 2.5 MB from 12 MB, and on 4 and 6 MB they keep the whole driver from loading. The line stays at 16 MB until the maintainers decide: these figures suggest 12 MB would do, but they do not include the enhanced mode driver that a Setup installation also loads into Windows, an xHCI controller (a larger pool), or Windows 3.0, none of which was measured.

## 11. Where Windows no longer starts

Read on a second machine in QEMU with `RDCUINS`'s own installation, the enhanced mode image included (emulator readings, single), Windows 3.1 and Windows for Workgroups 3.11:

| Memory | Parts | 3.1 enhanced | 3.1 standard | 3.11 (enhanced only) |
|---|---|---|---|---|
| 4 MB | no driver | starts | not read | starts |
| 4 MB | all cleared, or serial ports and Bluetooth, with or without `SMARTDRV` | does not start | starts, 409 to 509 KB free | does not start |
| 4 MB | the enhanced mode image left out | does not start | not read | does not start |
| 6 MB | cleared, or serial ports and Bluetooth | starts | not read | starts |
| 6 MB | with sound and cameras | starts; the driver does not load | not read | starts; the driver does not load |
| 8 MB | cleared, serial ports and Bluetooth, or all with sound and cameras | starts | not read | starts |
| 12 MB | with sound and cameras, UHCI | starts, 10,440 KB free | not read | starts |

So clearing parts never brings 386 enhanced mode back on a 4 MB PC, and leaving the enhanced mode image out does not either. Setup says so on the Summary page of a new installation below 6 MB (`parts_small_pc`), with the maintainers' text for Windows 3.1 and for Windows for Workgroups 3.11, both where both are chosen, and nothing for 3.0.

Below 8 MB with sound or cameras ticked the driver does not load at all (read at 4 and 6 MB; 7 MB not read), so that there is no USB. The Summary page says so (`parts_no_load`; the text is a draft). Owed rows: Windows 3.0 (the base image did not reach Program Manager with no driver), and xHCI (with QEMU's, Windows 3.1 did not reach Program Manager with no driver).
