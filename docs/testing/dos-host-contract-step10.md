# The DOS host on rdc-usb-core's host contract, its first part: host tests

Design record 0002, section 4.47 (rdc-usb-core record 0056, step 10; roadmap questions 811 to 818, decided under the maintainers' standing instruction, review pending). **Host-only; not read in a guest.** The image on the contract is not linked (section 4.47, "Both builds side by side"; until the third part, below, links it), so nothing of the contract build can be read in a guest yet; the seam image, which is, was compiled and linked and not read in a guest.

## What was run

This repository at `c32e987` (branch `wt/step10`), the host tests run again after the fixes below, rdc-usb-core at `c34d258` (the commit `src/dos/core.commit` names; contract 0.14) and rdc-usb-class-drivers at `1372957` (the commit `class.commit` names), each a checkout at that commit. Open Watcom 2 (`wcc386`, `wcl386`, `wlink`) and NASM on the build host, with the options of `scripts\build.ps1 -Target src` for each step below; and GCC 15.2 (`-m32 -std=gnu89`) on Linux for the host tests while they were written. `scripts\build.ps1` and `build.sh` were not run whole.

| Step | Result |
|---|---|
| The seam image: every unit `build.ps1` compiles for `RDCUCORE.BIN` (this host's, the class cores', glue, adapter and seam host, rdc-usb-core's `src/common` but `rdcukept.c` and `usblogx.c`, the UHCI, OHCI, EHCI and interim xHCI cores), `-wx -we`, linked by `wlink` | Linked, 253,432 bytes; the header's `+44` `0000000Eh` (contract 0.14) |
| This host's contract units (`rdcuos.c`, `rdcuusb.c`, `rdcusvc.c`, `rdcuhcc.c`) with `-DRDCU_ON_CONTRACT` and the image's options | Compiled, no warning |
| `tests/dos-host/ctmodel.c` | 71 checks, 0 failures (78 after the fixes) |
| `tests/dos-host/ctalter.py`, its 26 altered copies (29 after the fixes) | Each failed `ctmodel.c`; 0 not failed |
| `tests/dos-host/ctlink.c`, linked with rdc-usb-core's `src/common`, `src/uhci`, `src/ohci`, `src/ehci` and `src/xhci-interim`, each with `-DRDCU_ON_CONTRACT` | Linked; 12 checks, 0 failures |
| The models whose sources the rename or `rdcuos.c`'s change touch: `poolmodel.c`, `hidemodel.c`, `blkmodel.c`, `bmmodel.c`, `rwmodel.c`, `holdmodel.c`, `kqmodel.c`, `tscmodel.c`, `cdmodel.c`, `ejmodel.c`; and `keymodel.c` and `apimodel.c` | Each 0 failures: 514 sizes and 1,415,194 checks, 561, 887, 182, 114, 60, 35, 12,110, 124, 56, 146 and 234 checks |
| `scripts/check-text.py`, `check-lists.py`, `check-settings.py` | OK each (608 files) |
| `scripts/arrival/dosranges.py check` (`dos-ranges.json`); `arrival.py check` | 0 failures (20 files, 535 ranges, 862 edits); 0 differences (73 files) |

The same three host tests with GCC on Linux: `ctmodel.c` 71 checks, 0 failures; the 26 altered copies each failing it; `ctlink.c` 12 checks, 0 failures.

## After the stop, deadline, unload and test fixes

The stop of a controller whose work entry does not answer idle within the bound (halted, fenced, kept; never stopped, released, given back or freed), `RdcuSvcDeferAt` from now, the unload's stop of controllers still started, the inline poll gated by the millisecond, two altered copies made real moves of their lines, and three altered copies added. With GCC on Linux: `ctmodel.c` 78 checks, 0 failures; the 29 altered copies each failing it; `ctlink.c` 12 checks, 0 failures. With Open Watcom 2 at `0b9d053`, every step of the table above again: the seam image linked, 253,432 bytes, `+44` `0000000Eh`; the contract units compiled; `ctmodel.c` 78 checks, 0 failures; the 29 altered copies each failing it; `ctlink.c` 12 checks, 0 failures; each model as above, 0 failures. The three altered copies added: a parked wait not resumed by its cancel word (`rdcuos.c`), a stop made without the idle answer (`rdcuhcc.c`), a deferred deadline taken as an absolute time (`rdcusvc.c`); the two orders now moved, not added or taken away: the deferred entry moved before the interrupt entry, the Command register's read moved after the decoding's write.

After the unload, log and clock fixes (the unload's keep where the first start is parked, `RdcuSvcLogLine` into the buffered log or dropped, the model's clock across its 32-bit wrap), with Open Watcom 2 at `3408db1`, every step of the table again: the seam image linked, 253,528 bytes (`rdcu_log_line` added to `rdcutest.c`), `+44` `0000000Eh`; the contract units compiled; `ctmodel.c` 81 checks, 0 failures; the 29 altered copies each failing it; `ctlink.c` 12 checks, 0 failures; each model as above, 0 failures. With GCC on Linux: `ctmodel.c` 81 checks, the 29 copies, `ctlink.c` 12 checks, 0 failures each.

After the API data's move (`rdcuapid.c`'s tree, descriptors and controllers on the contract, section 4.47): `ctmodel.c` builds `rdcuapid.c` into itself too and its `apid()` checks the tree, the descriptors and the controllers from the host's tables and a model of `RdcuDevInfo`; with GCC on Linux at `835d2e0` `ctmodel.c` 95 checks, 0 failures, and `ctalter.py`'s 37 altered copies (29 before, 8 of `rdcuapid.c`) each failing it. The contract units now compile `rdcuos.c`, `rdcuusb.c`, `rdcusvc.c`, `rdcuhcc.c` and `rdcuapid.c`. The interface's `RDCU_E_IO` and `RDCU_E_BUSY` clash with the contract's status codes of the same names (roadmap question 901): `rdcuapid.c`'s contract form includes `rdcuhost.h` first and undef's the two before `rdcuapic.h`, since it uses neither.

## After the DMA reclamation fix

`rdcu_dma_give` keeps every page given back, not the last eight runs of one size: a page map of the DMA part of the pool says which pages are in use, an allocation takes the first free run that fits at the alignment asked, and the pages `RdcuCtlRelease` frees one call each all come back for the next start. The other answers of `RdcuSvcDmaAlloc` are as above. Host tests with GCC on Linux at `4c4f78a` (`-m32 -std=gnu89`, `wslcc.py`'s strict flags): `ctmodel.c` 161 checks, 0 failures; `ctalter.py`'s 39 altered copies (two new: a page given back never handed out again, a free of pages not taken taken) each failing it; `ctlink.c` 27 checks, 0 failures, four cycles of twelve pages taken from the core's own pool (its `HsDmaAlloc`) and given back by its `UsbDmaRelease`, the entry `RdcuCtlRelease` calls; `poolmodel.c` at every pool size, 1,424,960 checks, 0 failures, twelve pages given back one at a time and taken again at each size. `rdcuusb.c` and `rdcutest.c` compile in both forms and are not run on the build host. Against `src/dos/rdcuos.c` at `835d2e0`, the same two tests fail: four of the twelve pages of each cycle stay lost (`ctmodel.c` and `ctlink.c`, exit 1 each), so the new checks catch the loss. `hidemodel.c` was run again as the other model that builds `rdcuos.c`: 561 checks, 0 failures. The models whose earlier change was the image header's name run again from the same sources: `tscmodel.c` 12,110 checks, `kqmodel.c` 35, `blkmodel.c` 887, `bmmodel.c` 182, `rwmodel.c` 114, `holdmodel.c` 60 and `cdmodel.c` 124, 0 failures each. The Open Watcom build and the seam image were not rerun for this change; no image size is stated for it.

## The stop's retries parked

The stop of a controller (`rdcuhcc.c`, `stop_one`) called the work entry again after a busy wait of 100 us, up to its bound of 2,000 ms, inside one call of the image (a call that can hold interrupts off, up to the bound for each controller). Its retries now wait a millisecond through `rdcu_wait_until`: the deferred runs inline between its stalls as before, and on the work stack, once the call's budget is spent, a park that ends the call and is resumed in a later one. `ctmodel.c` gains two cases: a stop whose work entry answers parked twice before idle, on the work stack with the budget spent, made in the stop order with each retry parked (4 parks over the two controllers, no inline poll, the retries a millisecond apart, no wait served inline); and the stop that never answers idle, on the work stack, parked at each retry up to the bound (at least 3,998 parks over the two controllers) and then halted and kept as before. `ctalter.py` gains one altered copy, the retries held in one call with the busy wait back, which the first case fails. With GCC on Linux (`-m32 -w`, at the pinned core): `ctmodel.c` 158 checks, 0 failures (152 before); `ctalter.py` 68 altered copies, each failing it, 0 not failed. Open Watcom 2 and the whole build run once for the batch. Not read in a guest: the code is in the image on the host contract, which is not enabled yet; host-only, not visible in a guest.

## What the host tests hold

`ctmodel.c` builds `rdcuos.c`, `rdcusvc.c`, `rdcuhcc.c` and `rdcuapid.c` into itself, standing in for `rdcucpu.h` so that the ports reach a model of configuration mechanism #1, against a model of the core's entries that writes a trace of each call, and a model of the work stack (a wait parks where the test says the call is on the stack and its budget spent; a park moves the clock to the wait's end). Its checks are listed in its head comment; section 4.47 names them.

`ctalter.py`'s copies, one rule undone each (78 across five files on the merged tree of the batch that joined the API data, the DMA reclamation, the stop's parked retries and the seam form's parts: `rdcuhcc.c` 27, `rdcusvc.c` 22, `rdcuusbc.c` 16, `rdcuapid.c` 8 and `rdcuos.c` 5; 39 at `4c4f78a`; 37 at `835d2e0`; 29 at `0b9d053`); the list below is the first four files' as they stood at `4c4f78a`: `rdcusvc.c` 13 (a deferred deadline taken as an absolute time, a boundary not kept, a kept controller's page given back, an alignment not a power of two taken, a synchronization event not consumed, gone replaced by stopping, a reason of neither taken, the decoding cleared with bus mastering, a short read's bytes left, a write past 256 bytes taken, a read past the last bus, `/D`'s level, a lock not counted for the waits); `rdcuhcc.c` 13 (a stop made without the idle answer, UHCI started before its EHCI, a failed start not closed and released, the deferred entry moved before the interrupt entry, the stop with the cancel word clear, the stop in the start's order, a kept controller started again, a window above 4 GB taken, a kept controller's state freed, every controller due at every pass, a line delivery asked, the Command register's read moved after the decoding's write, a function left taken); `rdcuos.c` 5 (signalled over cancelled, a parked wait not resumed by its cancel word, an alignment above a page not made, a page given back never handed out again, a free of pages not taken taken); `rdcuapid.c` 8 (a device's id not its place in the host's table, a device's descriptor ids not read, a device's speed not RdcuDevInfo's, a controller's node not the host table's, a device's parent not its hub, a started controller's state not served, the device descriptor's bytes not copied, the serial's UTF-16 low byte not taken).

`ctlink.c` links this host's three units with the core's contract build: every service the cores call is defined here (the link has no unresolved name of the contract's); the image's list of cores holds one table of each class, UHCI, OHCI, EHCI and xHCI, each at the contract's version, and ends; one controller of each class is made through the front, which calls each core's own create over this host's heap, and freed, every block given back; a class of no core answers not supplied; and the core's own pool runs through the linked services, four cycles of twelve pages taken by `HsDmaAlloc` and given back by `UsbDmaRelease` (the entry `RdcuCtlRelease` calls), the pool as it was. 27 checks at `4c4f78a`; 38 on the merged tree with the Thunderbolt handles' units linked.

On the merged tree, with GCC 15.2 (`-m32 -std=gnu89`) on Linux: `ctmodel.c` 238 checks, 0 failures; `ctalter.py`'s 78 altered copies each failing it; `ctlink.c` 38 checks, 0 failures. Open Watcom 2 and the whole build are the batch's, not recorded here.

## The second part: the seam form's parts on the contract

Record 0002, section 4.47.1 (questions 893 to 900). **Host-only; not read in a guest**, as above. This repository at `3009745` (branch `wt/step10b`; first at `093f57e`, 125 checks and 55 copies, then at `a7c62fd`, 137 checks and 62 copies, after the review's fixes), rdc-usb-core at `c34d258` as above. `rdcuusb.c`'s seam form is not changed, and the units this part changes are empty or not included in the seam build, so the seam image was not built again.

| Step | Result |
|---|---|
| This host's contract units (`rdcuos.c`, `rdcuusb.c`, `rdcusvc.c`, `rdcuhcc.c`) with `-DRDCU_ON_CONTRACT` and the image's options (`wcc386 -q -bt=windows -mf -s -zl -ox -wx -we -zp4 -ei`), Open Watcom 2 | Compiled, no warning |
| `tests/dos-host/ctmodel.c`, `-wx -we`, Open Watcom 2 for Windows NT | 141 checks, 0 failures |
| `tests/dos-host/ctalter.py`'s 62 altered copies, each built with Open Watcom 2 and run | Each failed `ctmodel.c`; 0 not failed |
| `tests/dos-host/ctlink.c`, linked with rdc-usb-core's `src/common`, `src/uhci`, `src/ohci`, `src/ehci` and `src/xhci-interim`, each with `-DRDCU_ON_CONTRACT`, Open Watcom 2 | Linked; 20 checks, 0 failures |
| The same three with GCC 15.2 (`-m32 -std=gnu89`) on Linux | 141 checks; 62 copies each failing it; 20 checks; 0 failures each |

The Open Watcom runs compiled and linked each program with the options of `scripts\build.ps1`'s steps (`-bt=nt`; `ctmodel.c` `-wx -we`, the others `-w0`), the compiler's own include and library folders named on the command line in place of the `WATCOM` variable; `scripts\build.ps1` itself was not run.

What was added to the host tests: `ctmodel.c` builds `rdcuirq.c` and `rdcuusbc.c` in, its new checks listed in its head comment (the registers, stage 4 on `RdcuCtlDelivery`, the stop's ask, bound and fence, the start afresh with the registers written back, the flush and the holds, a stop and a start asked during a start, the BIOS hand-back at a stop, at none for a resume event's and alone at a restart after it, a start given up at a fence, a start parked at a fence failed at its step with its write of Bus Master Enable kept clear, one fenced past its last step started with the bit clear and then stopped, byte and dword writes across the Command register kept clear, a refused switch on, the pass's moves held while a work sequence is parked, the hand-over block, the class side's upcalls, the unload's keep, the figures); the model of the PICs' ports reaches nothing. `ctalter.py`'s 33 copies added: `rdcuhcc.c` 13 (a live controller's interrupt entry called by the poll path, an admitted one left live after its start, one started polled switched on, a move reported when the core told none, a refused switch on taken as live, a stopped one left live, the fence leaving bus mastering on, the fence leaving the cancel word clear, a start not given up at a fence, the registers not written back, the Command register written back with bus mastering, one left off started again, one left off handed back); `rdcuusbc.c` 16 (the cancel word set at the stop's ask, the registers not kept at it, no fence at the bound, the flush made after a fence, the disks not held before a suspend, answered stopped with holds to end, the hand-back made after a fence, the fence of the stop before kept at the start, the in list not left off, the block given back with one left off, the interrupt call answered unclaimed, the class side's tick not given, the pass's moves made while a work sequence is parked, no hand-back at a stop as any other, a hand-back at a resume event's stop, no hand-back owed for a restart after such a stop); `rdcusvc.c` 4 (a reset's first step, a kept transfer, not given to the class side; a start's step answered after a fence; a write of Bus Master Enable let through after a fence); two copies' texts follow the code (the deferred entry moved before the interrupt entry; a line delivery asked of every controller). `ctlink.c`: each core, made and not started, answers a move of its delivery to polling `RDCU_E_BUSY`, and the host refuses a switch on of a controller started polled (8 checks added).

## The third part: the class side on the contract, and the image on it linked

Record 0002, section 4.47.3 (questions 985 to 991). **Host-only; not read in a guest**: the image on the contract is linked by both builds beside the seam image, which stays the image shipped, and is not yet read in a guest; its reading on MS-DOS 6.22 and FreeDOS 1.4 is owed to the final round. What the first part's head and the "Not run" section below say of the image on the contract (not linked, the class side and the summary the step's rest) held until this part.

This repository at `fe3a2af` (branch `wt/binder`), rdc-usb-core at `e83c301f` (the pin of record 0034, section 11.7; contract 0.18) and rdc-usb-class-drivers at `c7a00876` (the commit `class.commit` now names), each a checkout at that commit.

| Step | Result |
|---|---|
| `scripts\build.ps1 -Target src`, Open Watcom 2 and NASM, on the build host | Exit 0: every step, check and host test passed, the whole log in its `out\dos\build.log`; RDCUCORE.BIN 678,064 bytes with its BSS and stack |
| The seam image (`out\dos\RDCUCORE.BIN`), the class pin's card watch `rdcumscw.c` and SCSI commands `rdcuscmd.c` built in | Linked; 678,064 bytes with its BSS and stack (678,800 the test build), the window leaving 3,416 KB, `RDCU_POOL_MAX` (3,392 KB) fitting; the header's `+44` `00000012h` (contract 0.18) |
| The image on the contract (`out\dos\contract\RDCUCORE.BIN`) and its test build | Linked; 297,344 bytes, 411,248 with its BSS and stack (297,888 and 411,792 the test build), the window leaving 3,676 KB, `RDCU_POOL_MAX` fitting; the header's `+44` the contract's version, no C runtime module in either map, the test build's strings in the test build alone |
| `tests/dos-host/ctmodel.c`, `-wx -we`, Open Watcom 2 | 266 checks, 0 failures |
| `tests/dos-host/ctalter.py`'s altered copies, Open Watcom 2 | 113 altered copies, each failing `ctmodel.c`; 0 not failed |
| `tests/dos-host/ctlink.c`, linked with rdc-usb-core's contract build and rdc-usb-class-drivers' units the image links, `rdcuclb.c` built in, Open Watcom 2 | Linked; 44 checks, 0 failures |
| The same three with GCC 15.2 (`-m32 -std=gnu99`) on Linux, with the address and undefined behaviour sanitizers for `ctmodel.c` and `ctlink.c` | 266 checks, 0 failures; 113 altered copies each failing it; 44 checks, 0 failures |
| `scripts/check-text.py`, `check-settings.py`, `check-lists.py`, `gather-fragments.py check` | OK each |
| `scripts/build.sh` | Not run (no Open Watcom 2 for Linux on the build host); `bash -n` on its lines without their CR: no error |

What was added to the host tests: `ctmodel.c`'s `class_side` case, its checks listed in its head comment and in record 0002, section 4.47.3; `ctalter.py`'s altered copies of this part's rules (`rdcuusbc.c` 16, `rdcusvc.c` 2, `rdcuapid.c` 8, `rdcuclb.c` 9); `ctlink.c`'s link with the class side's units and its checks of the binding's table, the twin's settings, the class log's level and both glues' rows registered.

## Not run

The whole build on either system, its other models and their altered copies, and every guest reading. The class side (the input devices, the disks and the stop of a storage device), the summary for the shell and the image on the contract are the step's rest (section 4.47). The third part (above) makes them, but the reading of the image on the contract in a guest, which is owed.

## The fourth and last parts: design record 0034's parts on the contract, and the seam's end

Record 0002, sections 4.47.4 and 4.47.5 (questions 1012 to 1015). This repository at branch `wt/seamend` (on DOS batch 24's head `39e38714`, which carries the third part), at the commits each row names, rdc-usb-core at `e83c301f` and rdc-usb-class-drivers at `c7a00876`, as above. For the Open Watcom build at `af534664` and the GCC runs on the contract form, rdc-usb-core's checkout had its `src/include/usbos.h` removed and an `#error` put in `usbhsvc.h`'s seam half, as its step 11 will leave them; the build warned of the two changed files; the changes were undone afterwards. The comparison with the branch's base used a copy of the base with the core's headers as they are.

| Step | Result |
|---|---|
| `scripts\build.ps1 -Target src`, Open Watcom 2 and NASM, on the build host, at the branch's first commit `af534664`, before the review's fixes | Exit 0: every step, check and host test of the target passed (its last line names the two pins built), `ldrtest.py`'s 141 altered copies each failing among them; the output's table gives `RDCUCORE.BIN` 555,408 bytes and `test\RDCUCORE.BIN` 556,144 |
| The same at the head | Not run: owed to the batch's whole build |
| The image (`out\dos\RDCUCORE.BIN`) at `af534664`, on the contract, every unit of design record 0034 linked in | Linked, no library; 555,408 bytes, 679,920 with its BSS and stack (556,144 and 680,656 the test build), the window leaving 3,416 KB (3,412 KB), `RDCU_POOL_MAX` (3,392 KB) fitting; the header's `+44` `00000012h` (contract 0.18), no C runtime module in either map, the test build's strings in the test build alone |
| `tests/dos-host/ctmodel.c`, `-wx -we`, Open Watcom 2, at `af534664` | 301 checks, 0 failures |
| `tests/dos-host/ctalter.py`'s altered copies, Open Watcom 2, at `af534664` | 143 altered copies, each failing `ctmodel.c`; 0 not failed |
| `tests/dos-host/ctlink.c`, Open Watcom 2, at `af534664` | Linked; 44 checks, 0 failures |
| The host models moved onto the contract form, Open Watcom 2, at `af534664` (`poolmodel.c`, `hidemodel.c`, `cdmodel.c`, `ejmodel.c`, `bmmodel.c` with `bmalter.py`, `rwmodel.c` with `rwalter.py`, `holdmodel.c`), unchanged since | `poolmodel.c` 466 sizes and 1,247,304 checks, `hidemodel.c` 561, `cdmodel.c` 124, `ejmodel.c` 56, `bmmodel.c` 181, `rwmodel.c` 114, `holdmodel.c` 60, 0 failures each; `bmalter.py` 83 and `rwalter.py` 9 altered copies, 0 not failed |
| The same with GCC 15.2 (`-m32`) on Linux at `e058f08f`, whose code and tests are those of `49a23a2d` and the head's; `ctmodel.c` and `ctlink.c` with the address and undefined behaviour sanitizers | `ctmodel.c` 316 checks, 0 failures; `ctlink.c` 44 checks, 0 failures; 155 altered copies of `ctalter.py`, each failing it; `poolmodel.c` 466 sizes and 1,247,304 checks, `hidemodel.c` 561, `cdmodel.c` 124, `ejmodel.c` 56, `bmmodel.c` 181, `rwmodel.c` 114, `holdmodel.c` 60, 0 failures each; `bmalter.py` 83 and `rwalter.py` 9 altered copies, each failing its model (at `af534664`, unchanged since) |
| The same models at the branch's base, GCC, for their counts | `poolmodel.c`, `hidemodel.c`, `cdmodel.c`, `ejmodel.c`, `rwmodel.c` and `holdmodel.c` the same counts; `bmmodel.c` 182, one check more: its case of a device whose configuration was not read, which the contract never presents (section 4.47.5) |
| `scripts/check-text.py`, `check-settings.py`, `check-lists.py`, `gather-fragments.py check`, `arrival/dosranges.py check` | OK each |
| `scripts/build.sh` | Not run (no Open Watcom 2 for Linux on the build host); `bash -n` on its lines without their CR: no error |

What was added to the host tests: `ctmodel.c`'s `phase10` case (50 checks; its head comment lists them), with the core's `RdcuCtlStop` modelled as the core answers a departure (the controller kept, `rdcuhost.h`); `ctalter.py`'s 42 altered copies of section 4.47.4's rules (`rdcuusbc.c` 25, `rdcuapid.c` 4, `rdcuhcc.c` 13); `bmalter.py`'s altered copy of `rdcu_stor_departed` in place of its four of the seam's detach.

Not run: the Open Watcom build at the head, so its `ctmodel.c`, `ctalter.py` and `ctlink.c` with Open Watcom and the image's size after the review's fixes (`c015f6f1` to `49a23a2d`, code of `rdcuhcc.c`, `rdcuusbc.c` and `rdcuapid.c` and the tests), owed to the batch's whole build; and any guest reading. The image is now the one shipped and is not read in a guest on the contract; its reading on MS-DOS 6.22 and FreeDOS 1.4, on UHCI, OHCI, EHCI and xHCI, is owed to the final round, with design record 0034's parts where a rig has a USB4 or Thunderbolt host or a hot plug port.


## Contract 0.41 interrupt mask proof

DOS design record 0002, section 4.47.9, and record 0004, section 17.
In the first reading, the core was built from an archive of
`a4f67ac8b2eff8fe02e02406150d11de4a92fe9e`. The class checkout was
`b0a6d00466df83201af2cb9d6764ef8acffdcc10`.

| Reading | Result |
|---|---|
| `ctmodel`, `ctlink` and `ctpipes`, WSL GCC, 32-bit | 515, 53 and 57 checks respectively, zero failures |
| `irqmodel`, WSL GCC, 32-bit, and `irqshmodel.py` with NASM | 544 checks and 31 scenarios, zero failures |
| Altered copies with WSL GCC and NASM | All 238 contract (`ctalter`), 4 pipe and 105 IRQ (`irqalter`) copies rejected by their models |
| DOS shell and image, Open Watcom 2 and NASM | Shell 51,808 bytes, image 912,880 bytes, header contract 00000029h. The mapped image and the maximum pool (`/POOL:n` to 7104 KB) fit. |
| `initroom.py`, `initmodel.py` and the native contract model | INIT room, the INIT checks and the enhanced-mode INIT and broadcast copies rejected, and 515 contract checks, zero failures (the full build's own log) |
| Repository checks | API, types, text and roadmap lists passed |

The final guest set, on MS-DOS 6.22 and FreeDOS 1.4 (QEMU; the build above; the logs, in folders
`final`, `final3` to `final11`, `logs` and `runs`, are not kept in the repository):

| Reading | Cells | Result |
|---|---|---|
| `/IRQ` workload, `irqbase.py --check-irq` (mA) | UHCI and EHCI with the plain core, OHCI with the test core, both systems | 11 of 11 checks each |
| Shared xHCI line, Windows start and exit, Ctrl+Alt+Del, INT 19h (mH) | xHCI, both systems | 78 of 78 each |
| Restart, `rstrun.py` (mR) | UHCI, OHCI, EHCI (host contract), both systems | 49, 49 and 58 of those each |
| Restart with `/IRQ`, polled (matrix I's first set, final3, `rst ... -irq`) | UHCI (test core), OHCI, EHCI, both systems | 49, 49 and 58 each, but these were polled runs: `rstrun.py` took `--irq` and never wrote `/IRQ` into `CONFIG.SYS` ("/IRQ not given" in their logs), so they are not `/IRQ` readings |
| Restart with the real `/IRQ` (`rstrun.py` now writes it; final8, final10) | OHCI 52 and EHCI 57 of those (host contract), both systems; UHCI on the test core that never proves the mask, `--mask-owed`, 30 of 30 on both systems | each a single emulator reading |
| Matrix B, `--check-irq --mask-owed` | UHCI on the test core, both systems | 10 of 10 each: the line planned and never delivered, the retries bounded, the controller contained at the host with no BIOS hand-back |
| APM with `/IRQ`, `apmrun.py` (mI, mX) | EHCI 141 and 152, OHCI 141 and 152; UHCI on the test core, `--mask-owed`, 33 of 33 on both systems | single emulator readings |
| Plain APM and restart (mC) | EHCI | APM 141 and 152, restart 58 |
| `rstrun.py --resume-restart` | UHCI: case 2 on MS-DOS 6.22 and case 1 on FreeDOS 1.4, 30 of 30 each; case 3 not run | single emulator readings. The shell variants `RDCU_TEST_RSTNH` 1 and 2 were built by hand with NASM (`-DRDCU_TEST_RSTNH=n` on `rdcudos.asm`, the contract definition as `build.ps1` gives it); `build.ps1` does not build them |

A UHCI controller whose interrupt mask can never be proven (the test core that refuses the legacy
support write) is held to the outcome record 0004, section 17 decides, which the readings assert exactly
and which is not a failure of the driver: the line is planned and never delivered, the retries end,
the controller is contained at the host with no BIOS hand-back, and the keyboard and the workload still
work (`--check-irq --mask-owed`, 10 of 10 on both systems). At a suspend the stop is answered and the
BIOS returns CF=0 with IF=1, "started afresh: 0", the disk is removed, the controller is not started
again, and a second suspend goes to the BIOS with nothing of the driver's to stop (`apmrun.py
--mask-owed`, 33 of 33 on both systems). At a restart the stop is made, the gate closed, and the
refusal said; with no restart following the controller is left down, and a restart that follows
comes up (`rstrun.py --mask-owed`, 30 of 30 on both systems). USB devices on that controller stay
down until the next loading. The harness's port E9 reader puts back a worker line that landed inside
the shell's "back from the BIOS" line before it parses, and asserts each line in full.

A single MS-DOS 6.22 APM emulator regression on QEMU 11.1.0, with
PIIX3 UHCI and a Pentium CPU, passed 141 checks. It exercised the
existing APM fake BIOS, including the controller reset and PCI Command
loss cases and timed suspend during USB disk copies. A single MS-DOS
6.22 and Windows 3.1 Setup refusal emulator regression on the same
core pin passed 20 checks. Setup returned error level 5 and left the
DOS configuration unchanged.

The failed NONE and refused PCI writes were injected in the host
models. The guest regressions exercised ordinary APM and Setup paths.


### Startup and stop ordering on the pinned contract

The DOS shell and image were rebuilt with Open Watcom 2 and NASM
from rdc-usb-core's git archive of
`9c407d0c776d7a483cfdfa2f4e32b4aed5f8dd01` and the same class pin.
The shell is 51,680 bytes and the image is 907,376 bytes. The image
header carries contract `00000029h`. The maximum pool fits its mapped
window, and the INIT room check reported 3,620 bytes.

| Product | SHA-256 |
|---|---|
| `RDCUDOS.SYS` | `089bf68147f55be33d3619e69ed88096a70a65ed70913be1d1a25d443dc3c401` |
| `RDCUCORE.BIN` | `f5aafa35598f29c314268f5aafc1efff2f6c70e7414b6d6445300973df6d3ef0` |

| Host model | Checks or scenarios passed |
|---|---:|
| `ctmodel`, GCC and Open Watcom 2 | 471 each |
| `ctlink` | 53 |
| `ctpipes` | 57 |
| `irqmodel` | 523 |
| `irqshmodel.py`, assembled shell stubs | 26 |
| `initmodel.py` | 198 |

The model runs rejected all 230 contract, 4 pipe, 92 IRQ and 88 INIT
altered copies. The INIT total covers 28 boot and unload copies, 5
startup option copies and 55 enhanced-mode broadcast copies.

The API comparison checked 411 names without a difference. The type
and text checks passed, and the roadmap summaries agreed for all 81
ticked tasks.

The QEMU 11.1.0 cells used raw DOS memory mode. The APM cells used the
fake BIOS with power loss and timed suspend during disk copies.
Setup refusal used the CONFIG.SYS conflict fixture, returned error
level 5 and kept the configuration unchanged on each system.

| Emulator cell | MS-DOS 6.22 | FreeDOS 1.4 |
|---|---:|---:|
| APM (UHCI on MS-DOS, EHCI on FreeDOS) | 141/141 | 152/152 |
| Setup refusal | 20/20 | 20/20 |
| /IRQ, UHCI | 11/11 | 11/11 |
| /IRQ, OHCI | 11/11 | 11/11 |
| /IRQ, xHCI | 11/11 | 11/11 |
| /IRQ, EHCI | 11/11 | 11/11 |
| /IRQ and /RTC, shared xHCI handoff | 78/78 | 78/78 |

The shared xHCI cell used an IRQ 11 PCI serial peer, Windows start
and exit broadcasts, the keyboard restart hook and INT 19h. The reads
observed the live ISR before and after Windows and the peer's IRQ
service through the hand-back.

The models injected the failed source mask and the refused PCI gate.
They exercised the shared stub with image entry blocked through the
give-up bound, an atomic veto of IRQ-vector restoration, a failed
start without a BIOS offer, parked work and the deferred stop and
start. The guest cells exercised normal hardware transitions and the
exclusive IRQ hold at the DOS prompt.


### Retained INIT, stop fence and restart

The DOS build used core contract 0.41 at
`9c407d0c776d7a483cfdfa2f4e32b4aed5f8dd01`. The shell is 51,712 bytes,
the core image is 907,360 bytes and the INIT room check reported 3,600
bytes.

| Product | SHA-256 |
|---|---|
| `RDCUDOS.SYS` | `3ce9cb98e5e7d9b34ffae8c803720a60e96dbc634014ddefff994f7a95d88250` |
| `RDCUCORE.BIN` | `d2540dee3c82e81b58c0079ba5c7b1941e21c79be8c48bfec4a255f32f2f5959` |

| Host model | Checks or scenarios passed | Altered copies rejected |
|---|---:|---:|
| `ctmodel`, GCC and Open Watcom 2 | 479 each | 234 |
| `ctlink` | 53 | |
| `ctpipes` | 57 | 4 |
| `irqmodel` and assembled `irqshmodel.py` | 523 checks and 28 scenarios | 93 |
| `initmodel.py` | 211 checks and 21 startup option cases, plus the Windows broadcast model | 92 |
| COMM assembly ISR | 6,529 | 56 |

The API comparison covered 411 names. The type, text and roadmap list
checks passed.

The retained-INIT model ran the real vector veto and entered INT 08h
with a DOS critical error set, then with DOS idle. It observed the
first tick chain without polling and the next tick poll the retained
image. Both restart hooks used the real bounded stop loop with the
image answer supplied by the model. A timeout without /IRQ preserved
the resident hooks and blocked the BIOS restart. The successful stop
answer allowed the BIOS restart.

The parked-stop model observed the exclusive PIC input masked before
the PCI Bus Master Enable write and no core entry from the fence.
The live exclusive source and the unadmitted failed-start residual
each kept the stop answer pending.

For the hardware IRQ context (DIRQL), the trace followed the shared
stub through `irq_call`, `rdcu_timed` and the image timer's IRQ argument
to the owed-line branch of `rdcu_irq_call`. The assembled model
observed the IRQ argument with IF clear and the PIC input still in
service. The stub issued EOI for a claim or chained when unclaimed.
The next ordinary timer call dispatched the owed start after PIC
service ended. The C model separately traced the owed-line branch to
`RdcuCtlInterrupt`, with an ISR call as its only controller entry.

QEMU 11.1.0 ran two guests at a time in raw DOS memory mode. The APM
fixture exercised power loss and timed suspend during disk copies.
Setup refused the CONFIG.SYS conflict with error level 5 and kept the
configuration unchanged. Both /IRQ workloads reached the DOS prompt,
received USB keyboard input and recorded live interrupt claims.

| Emulator cell | MS-DOS 6.22 | FreeDOS 1.4 |
|---|---:|---:|
| APM (UHCI on MS-DOS, EHCI on FreeDOS) | 141/141 | 152/152 |
| Setup refusal | 20/20 | 20/20 |
| /IRQ UHCI | 11/11 | 11/11 |
| /IRQ EHCI | 11/11 | 11/11 |


### Repeated work and failed-INIT unload

Host results for design record 0002, section 4.47.10. The contract model
ran with core contract 0.41 at the pin
`9c407d0c776d7a483cfdfa2f4e32b4aed5f8dd01`. The counts are those of the
branch heads that ran them: the contract model, initmodel and framemodel
rows at the commit before the clean-unload keyboard leg's evidence change,
and the `boundrig.py` and `loadrun.py` rows, with their simulated runner
cases, at the commit that changed that leg.

| Host model | Checks against the old driver | Checks with the bounds |
|---|---:|---:|
| `ctmodel`, interface 0.8 | 565, 27 failures | 569, all passed |
| `ctmodel`, interface 0.9 | 678, 27 failures | 682, all passed |
| `initmodel.py`, failed INIT and shell | 244, all passed | 244, all passed |
| `boundrig.py self-test`, response rewrite, fixture sources and verdicts | | 63 assertions, all passed |
| `loadrun.py`, simulated monitor and guest logs | | 7 verdict cases passed |
| `framemodel`, DOS-side frame sampler | | 72, all passed |

Against the old driver, work entered a third sweep on one admitted call
and repeated after exhausting the 2 ms budget. Unload retried after an
injected non-idle answer that would have turned idle on the next call.
The test's stall limit ended the frozen-clock case and recorded the extra
failing check. The cold failed-INIT test already passed because the shell
keeps XMS when given the kept answer.

The bound model visited two due controllers, including a parked sweep,
a second worker pass in the same call, and a tick wrap. It read class
service at the pass boundary and admitted the next call through the due
mark. The unload model checked the cancelled probe, halt and bus-master
fence, kept allocation, owed-source containment, BIOS hand-back and
reverse order with two controller types. It required the exceptional
log line for each non-idle unload case and its absence after idle probes
or when the worker was already parked. The existing parked APM and
mask-proof tests passed. Both interface configurations rejected the six
altered copies for sweep count, elapsed check, resumed sweep, next-call
admission, inline retry and the missing exceptional log line.

Guest readings of the frame check on the emulator (MS-DOS 6.22 and FreeDOS 1.4, both clocks,
UHCI, OHCI, EHCI and xHCI, test image): UHCI, OHCI and xHCI stayed
inside the 4 ms limit; every EHCI cell logged a mismatch (counter about
100 ms against 110 to 112 ms of host time). A control with no driver
logic in the sampling read the emulator's EHCI FRINDEX from the monitor
every 20 ms against the box's own clock: over 39 s it kept 0.996 to 1.001
of host time but stood still and then jumped (steps of 65 to 67 ms at the
prompt, mostly 15 to 23 ms under USB traffic), so windows of 100 ms read
between 0.52 and 1.62 of host time, while its xHCI MFINDEX read true time
(no 100 ms window outside 0.98 to 1.02). The emulator's EHCI model stores
the counter and advances it from a timer whose period grows while the
periodic schedule is idle (hw/usb/hcd-ehci.c, ehci_work_bh and
frame_timer), so the counter is coarse there. The mismatch lines of the
EHCI cells are the emulator's, not the driver's reading; the 4 ms limit
stays, for hardware whose counter runs continuously. The reading of the
same check on real EHCI hardware is still to be made. The control's
scripts and sample logs are kept with the lane's scratch, not in this
repository.

The source-copy guest fixtures use `hostrun.py` for bounded IRQ0 returns
during USB traffic and `loadrun.py` for clean and injected failed INIT.
All six fixtures linked from the updated test response. The clean fixture
uses real core replies. The injected fixture requires a kept controller
to report refusal without calling the core's BIOS return entry and
requires a successful core return and outcome for each idle controller.
The simulated monitor and logs covered failed BIOS returns, the mixed
controller result and the clean keyboard verdict. The host self-test
accepts outcomes 1 through 3 for protocol hand-back. It reports outcome 4
as UHCI reset and halt without firmware notification, passes it for
ordinary cleanup with status zero, and fails it for protocol hand-back.
Outcomes 7 and 8 record that nothing was owed to firmware. The clean
`--bios-usb-keyboard` leg sends keys only to the USB keyboard's display
through the monitor. It requires DOS to execute the command after failed
INIT with no keyboard events logged by the driver. OHCI and xHCI also
require protocol hand-back on that leg. On UHCI the keyboard verdict
comes from observed input after cleanup. The self-test checks that a
missing DOS response or driver-handled input fails the keyboard verdict.

### DOS-side frame sampler

`framemodel.c` compiled `src/dos/rdcufrm.c` with Open Watcom 2's
32-bit NT host tools, `RDCU_TEST_BUILD`, and the headers of the core
pin above. The sampler reads read-only register windows for UHCI, OHCI,
EHCI and xHCI and compares their modular deltas with the active DOS
clock. The model used fake windows and both clock labels, exercising
wrap, the window edges, exact and excessive skew between clocks,
unavailable samples, restart and log suppression. The xHCI cases
checked zero and nonzero MFINDEX deltas trailing the host by more than
4 ms in windows shorter than 100 ms and in longer windows. Each was
counted as skipped and rebased without comparing or setting the mismatch
latch. The first inconclusive window was logged even after an unavailable
sample. A clean window passed after counting resumed, and subsequent
fast windows reported one mismatch. A stationary host clock still
reported a mismatch when the counter advanced, and UHCI, OHCI and EHCI
reported mismatches for slow and stalled counters. `framealter.py`
rejected all 24 compiled alterations by a model assertion, including
dropping the slow xHCI rule, setting the latch on a skipped window,
waiting until 100 ms, accepting partial pauses for comparison and
applying the skip to fast windows or the other controller types.

The image check used DOS source at `ebe6f1becd619b5b56122aa5881843f4c825c4ef`
with the section's unload log change, the core pin above, and
rdc-usb-function-drivers at `b0a6d00466df83201af2cb9d6764ef8acffdcc10`.
The focused relink used the DOS build's other objects and compiled
`rdcuusb.c` and `rdcuhcc.c` for both images and `rdcufrm.c` for the test
image. In the release response and map the sampler object was absent,
and neither `rdcu_frame_reset` nor `rdcu_frame_poll` appeared in the
map. The test response and map included `rdcufrmt.obj` and both symbols.
The image marker `dos: frame clock: ` appeared only in the test image.

Guest readings remain under task 1.2-R on MS-DOS 6.22 and FreeDOS 1.4
with UHCI, OHCI, EHCI and xHCI, with calibrated TSC and PIT alone. Read
bounded IRQ0 returns during traffic, clean and injected failed INIT,
and BIOS hand-back and USB keyboard input where the firmware supports
them. For the frame check, read active traffic through counter wrap,
a fresh baseline after stop and start, an injected mismatch with
unchanged clock and deadlines, and the shipped image with no frame
diagnostic.

The release-2 Thunderbolt and USB4 host interface, connection manager,
PCI Express hot plug and DOS tool view had build-host readings only.
Guest and physical-machine readings were still owed for those paths.
