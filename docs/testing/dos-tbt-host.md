# The host of rdc-usb-core's rdcutbt.h handles on DOS: host tests (record 0034, lane D2)

What was run for design record 0034, section 11.1 (lane D2; questions 873 to 880), at rdc-usb-dos `343db34` with `src/dos/core.commit` at rdc-usb-core `7ebfbb6`. Host-only: nothing of it is called by the image yet (lane D3 makes the handles), so nothing of it can show in a guest; no guest was run.

## WSL GCC

GCC 15.2 with `-m32 -std=c89 -pedantic -Wall -Wextra -Werror -O2 -no-pie` (the units of rdc-usb-core's `src/usb4` and the fake fabric with `-w`), `rdcuswt.asm` assembled by NASM for ELF from a copy whose segment line reads `section .text` and whose names lose their leading underscore; the copy is the test's, the file is unchanged. `svcfab.c` was also built and run at `-O0`.

| Test | Result |
|---|---|
| `tests/dos-host/svcmodel.c` with `src/dos/rdcutsv.c`, `rdcuctx.c` and the switch | 123 checks, 0 failed |
| `tests/dos-host/svcalter.py` over the same | 32 altered copies, each failed by a check (exit 1 with a FAILED line) |
| `tests/dos-host/svcfab.c` with rdc-usb-core's `rdcutbt.c` and tier A (`tbt_u4cm.c`, `tbt_xdp.c`, `tbt_hw.c`, `tbt_icm.c`, `tbt_ring.c`, `cm_live.c`, `cm_vals.c`) and `tests/xhci98/u4_fakefab.c` | 30 checks, 0 failed at `-O2` and at `-O0`; the work stack 3,780 bytes of 16,384 used at `-O2`, 3,972 at `-O0` |

The twelve units of `src/usb4` that the image's build compiles (`rdcutbt.c`, `rdcupcihp.c`, `tbt_pcihp.c`, `tbt_brnum.c`, `tbt_topo.c`, `tbt_u4cm.c`, `tbt_xdp.c`, `tbt_hw.c`, `tbt_icm.c`, `tbt_ring.c`, `cm_live.c`, `cm_vals.c`) were linked by GCC with a `main` of nothing: the only symbols they leave undefined are the twenty services of section 3.1, the set `rdcutsv.c` defines.

## Open Watcom 2

With the kits `scripts/build.ps1` takes (`-bt=nt` for the host tests, `rdcuswt.asm` assembled by NASM as OMF, as the image takes it), in a working folder of the lane's own, by the lines `build.ps1` gains:

| Step | Result |
|---|---|
| `svcmodel.c` built with `-wx -we` and run | 123 checks, 0 failed |
| `svcalter.py` | 32 altered copies, each failed by a check |
| `svcfab.c` built and run | 30 checks, 0 failed; the start 7 ms of the model's time in 2 timer calls, 1 parked; 9 polls in a second; the work stack 3,020 bytes of 16,384 used; the longest stall run 10,290 us (the adapter states 100,000) |
| `rdcutsv.c` and the twelve units compiled with the image's options (`-bt=windows -mf -s -zl -ox -wx -we -zp4 -ei`) less `src/dos` | No warning, no error |
| `rdcutpl.c`, `rdcuctx.c`, `rdcuos.c`, `rdcuusb.c`, `rdcutest.c`, `rdcuswt.asm`, and rdc-usb-core's `src/common` and four controller cores at `7ebfbb6`, compiled with the image's options | No warning, no error |

**The image's size.** The two images were linked in the lane's folder from those objects and, for every unit this change does not touch, from batch 17's objects (`wt/batch17` at `1e21e39`, its `core.lnk` order), so the figures are a measure, not the batch's build: the image as shipped by this change, 254,412 bytes, 391,136 with its BSS and stack, leaving a pool of 3,696 KB in the core window with the paging tables; with `rdcutsv.c` and the twelve units, 465,996 bytes, 602,736 with its BSS and stack, leaving 3,488 KB: the default pool of 1,536 KB fits, `rdcu_hdr_check` would refuse an effective pool above 3,488 KB, after `/POOL:n` is clamped and rounded down to whole pages (question 878). Neither map names a module of a C runtime library. The batch's whole build makes the same measure (`obj/dos/tbtsize.bin`) with every unit of the pin.

## After the review's fixes

The review's fixes on top of `8a82cee` change `rdcutpl.c` (the keep's note into the buffered log only), `scripts/build.sh` (`svcfab` built inside its object folder) and `svcmodel.c` (a check that freed a context twice removed, since its record was already given back). Rerun under WSL GCC only: `svcmodel.c` 122 checks, 0 failed; `svcalter.py` 32 altered copies, each failed by a check. Open Watcom 2 not rerun for them.

## Not run

The whole build (`scripts/build.ps1`, `build.sh`) is the batch's; `build.ps1` was parsed by PowerShell's parser (no error) and `build.sh` by `bash -n` (no error). No guest reading: nothing here is reached by the image until lane D3.

## One set of services, and lane D3 (questions 919 to 928)

What was run for design record 0034, sections 11.2 and 11.3, on branch `wt/p10d3`: question 919's two sides at `310ee7e` (`rdcutsv.c`) and `d9a51d2` (`rdcusvc.c`, after `wt/batch18` at `d8b156d` and `wt/step10b` at `775aff1` were merged in), lane D3 at `bac0768`; `src/dos/core.commit` at rdc-usb-core `d3a3a82` (contract 0.15), each a checkout of that commit. Host-only for question 919 (the image on the contract is not linked); lane D3's code runs in the image but is not read in a guest (record 0034, section 12; lane D9).

### WSL GCC

GCC 15.2 as above (`-m32`, the units of rdc-usb-core and the fake fabric with `-w`; `ctmodel.c` and `ctlink.c` with `-std=gnu89 -w`, as `wt/step10b` built them), `rdcuswt.asm` assembled for ELF from a copy as above.

| Test | Result |
|---|---|
| `svcmodel.c` with `rdcutsv.c`, `rdcuctx.c` and the switch | 126 checks, 0 failed |
| `svcmodel.c` built with `RDCU_ON_CONTRACT` and `tests/dos-host/tsvfwd.c` | 128 checks, 0 failed |
| `svcalter.py` | 32 altered copies, each failed by a check |
| `svcfab.c` | 30 checks, 0 failed |
| `ctmodel.c` with `rdcuos.c`, `rdcusvc.c`, `rdcutsv.c`, `rdcuhcc.c`, `rdcuirq.c` and `rdcuusbc.c` built in | 152 checks, 0 failures |
| `ctalter.py` | 67 altered copies, each failed by a check (5 of them question 919's) |
| `ctlink.c` with the core's contract build and its twelve `src/usb4` units of the handles | 23 checks, 0 failures |
| `tbmodel.c` with `rdcutb.c`, `rdcutbd.c`, `rdcutsv.c`, `rdcuctx.c`, the switch, the core's twelve `src/usb4` units and `tests/xhci98/u4_fakefab.c` | 65 checks, 0 failed; the software start: 32 calls, 1 parked, 1 action (a PCI Express tunnel up), 2 deferred runs |
| `tbalter.py` | 24 altered copies, each failed by a check |

### Open Watcom 2

In a working folder of the lane's own, with the kits `scripts/build.ps1` takes and the options of its lines for each step (the host tests `-bt=nt`; the image's units `-bt=windows -mf -s -zl -ox -wx -we -zp4 -ei`):

| Step | Result |
|---|---|
| `svcmodel.c`, `-wx -we`, and on the contract with `tsvfwd.c` | 126 and 128 checks, 0 failed |
| `svcfab.c` | 30 checks, 0 failed; the work stack 3,020 bytes of 16,384 used |
| `tbmodel.c` | 65 checks, 0 failed |
| `ctmodel.c`, `-wx -we` | 152 checks, 0 failures |
| `ctlink.c` with the core's twelve `src/usb4` units | 23 checks, 0 failures |
| `tbalter.py`, `svcalter.py`, `ctalter.py` | 24, 32 and 67 altered copies, each failed by a check |
| `rdcuusb.c` and `rdcutpl.c` with the image's options; `rdcutsv.c`, `rdcutb.c`, `rdcutbd.c` and the twelve units with them less `src/dos`; `rdcuos.c`, `rdcuusb.c`, `rdcusvc.c`, `rdcuhcc.c` and `rdcutsv.c` with `RDCU_ON_CONTRACT` | No warning, no error |

**The image's size** (question 928). `RDCUCORE.BIN` was linked in the lane's folder in the order of `wt/batch18`'s `core.lnk`, from that build's objects for every unit this change does not touch and the lane's for `rdcuusb.c`, `rdcutpl.c` and the fifteen units added before `rdcuswt.obj`, so the figures are a measure, not the batch's build: 473,780 bytes, 616,608 with its BSS and stack, which with the paging tables (620 KB) leaves 3,476 KB of the core window; `wt/batch18`'s own image, 254,960 bytes, 391,696 with its BSS and stack, leaves 3,696 KB. The header's `+44` is `0000000Fh` in both (contract 0.15). The batch's whole build makes the same image with every unit of the pin, and its check that no C runtime module is linked.

### After question 926's fix

A handle torn down after a failed start is now made again at the start after a later stop for Windows' start (`rdcu_tb_down` marks it), as question 926 states; `tbmodel.c` gains that case and `tbalter.py` one altered copy undoing it. Under WSL GCC: `tbmodel.c` 68 checks, 0 failed; `tbalter.py` 25 altered copies, each failed by a check. With Open Watcom 2: `tbmodel.c` 68 checks, 0 failed, and the other host tests of the table above as there; `tbalter.py` not rerun with it, and the image not measured again (the change adds a few bytes to `rdcutb.c`).

### After the review's fixes

`rdcutb.c`: a stop asked while a suspend's pass runs keeps the handle counted down until its teardown, and a suspend that finds a resume queued gives it up, one that finds a resume's end owed is asked after it; `tbmodel.c` gains both cases and a stricter look at a suspend asked beside a parked poll; `tbalter.py` three altered copies more; `svcmodel.c` checks a sleep with no handle in the seam build only; `scripts/build.ps1` builds `tbmodel.c` with `Run`, so that its objects are there for `tbalter.py`. At the branch's head after them, under WSL GCC and with Open Watcom 2 alike: `tbmodel.c` 84 checks, 0 failed; `tbalter.py` 28 altered copies, each failed by a check; `svcmodel.c` 126 checks and on the contract 127, 0 failed; `ctmodel.c` 152 and `ctlink.c` 23 checks, 0 failures. The image measured again as above: 473,844 bytes, 616,672 with its BSS and stack, 3,476 KB left with the paging tables, `+44` `0000000Fh`.

### Not run

The whole build is the batch's; `build.ps1` was parsed by PowerShell's parser (no error) and `build.sh` by `bash -n` (no error); `build.sh`'s new lines were not run. The seam side's changes in `rdcuusb.c` (the scan's list, the starts and the boot wait, the handles' run in the timer entry, the stops and starts in `apm_call`, the unload) are compiled, not run on the build host. No guest reading: the readings of record 0034, section 12, are lane D9's, and nothing here is read in a guest yet.

## Lane D4: PCI Express hot plug (questions 937 to 944)

What was run for design record 0034, section 11.4, on branch `wt/p10d4` (from `wt/p10d3` at `6463eb7`), at `3f14e5d`; `src/dos/core.commit` at rdc-usb-core `d3a3a82` (contract 0.15) and `src/dos/class.commit` at rdc-usb-class-drivers `1372957`, each a checkout of that commit. The hot plug's code runs in the image but is not read in a guest (record 0034, section 12; lane D9).

### WSL GCC

Commit `3f14e5d` records the following WSL GCC results (GCC 15.2, as above).

| Test | Result |
|---|---|
| `hpmodel.c` with `rdcuhp.c`, `rdcutsv.c`, `rdcuctx.c`, the switch and the core's `rdcupcihp.c`, `tbt_pcihp.c`, `tbt_brnum.c` and `tbt_topo.c` | 94 checks, 0 failed |
| `hpalter.py` | 32 altered copies, each failed by a check |
| `tbmodel.c` with `rdcuhp.c` linked | 87 checks, 0 failed |
| `tbalter.py` | 28 altered copies, each failed by a check |

### Open Watcom 2

`scripts/build.ps1 -Target src` at `3f14e5d`, with the kits linked into the worktree's `tools` folder, stopped by hand during the loader's altered copies (`tests/boot/ldrtest.py alter`), after the steps below and the image; the steps after that point were not run:

| Step | Result |
|---|---|
| `hpmodel.c` | 94 checks, 0 failed |
| `hpalter.py` | 32 altered copies, each failed by a check |
| `tbmodel.c`, `tbalter.py` | 87 checks, 0 failed; 28 altered copies, each failed by a check |
| `svcmodel.c` (seam, contract), `svcfab.c`, `ctmodel.c`, `ctlink.c` | 126 and 127, 30, 152, 23 checks, 0 failed |
| `rdcuhp.c` with the image's options less `src/dos`; `rdcuusb.c` and `rdcuapid.c` with the image's | No warning, no error |

**The image's size.** `RDCUCORE.BIN` 482,816 bytes, 629,808 with its BSS and stack, which with the paging tables (632 KB) leaves 3,464 KB of the core window; the build holds it to `RDCU_POOL_MAX` 3,456 KB and to the default pool, both fitting; the header's `+44` is `0000000Fh`. Lane D3's image was 616,672 bytes with its BSS and stack.

### Not run

The whole build (`-Target all`) is the batch's. The seam side's changes in `rdcuusb.c` (the queue and the worker's additions, stops and removals, the walks of `UsbHcs` that skip a freed or retired slot, the boot wait, the worker kept with no controller at INIT) and `rdcuapid.c` are compiled, not run on the build host: `hpmodel.c` stands for them. A stop of the hot plug's handle entered with an event still kept is not reached by `hpmodel.c`. `build.sh`'s new lines were not run. No guest reading.

## Lane D6: the view (questions 951 to 958)

What was run for design record 0034, section 11.6, on branch `wt/p10d6` (from `wt/p10d4` at `a10ebba`); `src/dos/core.commit` at rdc-usb-core `d3a3a82` (contract 0.15, no view) and `src/dos/class.commit` at rdc-usb-class-drivers `1372957`, each a checkout of that commit; and, for the view's part, rdc-usb-core `dev` at `bd57739` (contract 0.18, its `rdcutbt.h` with `RdcuTbtView`). Not read in a guest (record 0034, section 12; lane D9).

### WSL GCC

GCC 15.2 as above (`-m32`; the converter and `rdcutb.c` with `-std=c89 -pedantic -Wall -Wextra -Werror`; the test units, the core's units and the fake fabric with `-w`; the altered copies with `-w`).

| Test | At the pin `d3a3a82` | At rdc-usb-core `bd57739` |
|---|---|---|
| `tbnmodel.c` with `rdcutbn.c` | 43 checks, 0 failures (the host node alone) | 104 checks, 0 failures |
| `tbnalter.py` | 5 of 28 altered copies made (the host node and the build without the view), each failed by a check | 27 of 28 made (the host node and the view), each failed by a check |
| `tbmodel.c` with `rdcutbn.c` linked (and, at `bd57739`, the core's `rdcutbv.c` and `cm_status.c`) | 99 checks, 0 failed | 100 checks, 1 failed: lane D3's "the dock's PCI Express tunnel up given" (record 0034, section 11.6, "Found for lane D0b"); the view's checks passed |
| `tooltest.c` with `rdcufmt.c` (group TBT's text written as `expected/TBT.TXT`, then compared) | 240 checks, 0 failures | |

### Open Watcom 2

`scripts/build.ps1 -Target src` at the pin, with the kits and the two pinned checkouts linked into the worktree's `tools` folder, run twice: at `f14ff6a`, the lane before the review's fixes (`RDCU_FN_TBTREE` at interface 0.6, `tbnmodel.c` 43 checks, `tbnalter.py` 5 of 28 made, each failed, `apimodel.c` 241 checks, `tooltest.c` 246, `RDCUCORE.BIN` 630,512 bytes with its BSS and stack); and at `23b3f61`, after the review's fixes and with dev's `bf49b0d` (DOS batch 19: lane D5's `rdcutbo.c` and the sound and camera calls of interface 0.6) merged, `RDCU_FN_TBTREE` at interface 0.7:

| Step | Result |
|---|---|
| `tbmodel.c`, `tbalter.py` | 99 checks, 0 failed; 28 altered copies, each failed by a check |
| `tbnmodel.c` | 43 checks, 0 failures (the core's `rdcutbt.h` has no view: the host node alone) |
| `tbnalter.py` | 5 of 28 altered copies made, each failed by a check |
| `hpmodel.c`, `hpalter.py` | 94 checks, 0 failed; 32 altered copies, each failed by a check |
| `tbomodel.c`, `tboalter.py` (lane D5's, from dev) | 77 checks, 0 failures; 8 altered copies, each failed |
| `apimodel.c` | 284 checks, 0 failures |
| `check-api.py` | 357 names, 0 differences |
| `tooltest.c` | 246 checks, 0 failures, group TBT's text the same as `expected/TBT.TXT`; the 16-bit `TOOLTEST.EXE` and `RDCUTRDO.EXE` built with `-wx -we`, not run |
| `treetest.c`; `RDCUTR16.EXE` with the USB Tree's view | 126 checks, 0 failed; built, its 82 imports within its list, not run |

**The image's size.** At `23b3f61`: `RDCUCORE.BIN` 483,584 bytes, 630,608 with its BSS and stack, which with the paging tables (632 KB) leaves 3,464 KB of the core window; the test build's image 631,152 bytes, leaving 3,460 KB; both fit `RDCU_POOL_MAX` 3,456 KB and the default pool; the header's `+44` is `0000000Fh`. Lane D4's image was 629,808 bytes with its BSS and stack; at `f14ff6a`, before the merge, this lane's was 630,512 (704 bytes more).

**The view's cost at lane D0b**, measured at `23b3f61` by compiling with the image's options (Open Watcom 2's `wcc386`) and summing each object's segments: rdc-usb-core `bd57739`'s `rdcutbv.c` 3,171 bytes and `cm_status.c` 4,161; `rdcutbn.c` 2,486 with the view against 345 without it; `rdcutb.c` 10,587 against 10,199; the core's `rdcutbt.c` 9,864 against 9,437 at the pin. 10,288 bytes (about 10.0 KB) in all, more than the room left under `RDCU_POOL_MAX` 3,456 KB; the pin's other changes are not counted.

### Not run

The whole build (`-Target all`) is the batch's, and `build.sh`'s new lines were not run. `rdcuapid.c`'s call of the view, the tool's `show_tbt`, `/B` and the status's summary, and the USB Tree's view are compiled, not run on the build host; `TOOLTEST.EXE` was built, not run in a guest. With rdc-usb-core `bd57739` `tbmodel.c` fails lane D3's check of the dock's PCI Express tunnel (record 0034, section 11.6, "Found for lane D0b"). No guest reading.

## Lane D7: the ASM4242's handover (questions 959 to 966)

What was run for design record 0034, section 11.5, on branch `wt/p10d7` (from `wt/p10d4` at `a10ebba`); `src/dos/core.commit` at rdc-usb-core `d3a3a82` (contract 0.15), which holds the ACPI half (`cm_osc.c`, `cm_oscc.c`) and not the SMBIOS half (`cm_oscs.c`), and `src/dos/class.commit` at rdc-usb-class-drivers `1372957`, each a checkout of that commit. The SMBIOS route was also built and run against rdc-usb-core `dev` at `bd57739`, which holds `cm_oscs.c` (files taken from that commit, not a pin). The handover runs in the image but is not read in a guest (record 0034, section 12; lane D9).

### WSL GCC

GCC 15.2 with `-m32 -std=c89 -pedantic -Wall -Wextra -Werror -O2 -no-pie` for `rdcuosc.c`, `oscmodel.c` and this repository's units of `tbmodel.c`'s link (`tbmodel.c` itself and rdc-usb-core's units with `-w`), `rdcuswt.asm` assembled for ELF from a copy as above; `oscmodel.c` and `oscalter.py` with `XHCI_FLAVOUR_QEMU` and `RDCU_OSC_MODEL`, the emulator's tables written by `oscemu.py`. At the branch's head after the review's fixes:

| Test | Result |
|---|---|
| `oscmodel.c` with `rdcuosc.c` and the core's `cm_osc.c`, `cm_oscc.c` and `cm_oscs.c` (`RDCU_OSCS`, rdc-usb-core `bd57739`) | 155 checks, 0 failed |
| `oscalter.py --smbios`, the same | 31 altered copies, each failed by a check |
| `oscmodel.c` with `rdcuosc.c` and the core's `cm_osc.c` and `cm_oscc.c` (the pin) | 146 checks, 0 failed |
| `oscalter.py`, the same | 27 altered copies, each failed by a check |
| `tbmodel.c` with `rdcutb.c`, `rdcutbd.c`, `rdcutsv.c`, `rdcuhp.c`, `rdcuctx.c`, the switch and the core's units (the pin) | 97 checks, 0 failed |
| `tbalter.py`, the same | 32 altered copies, each failed by a check |

### Open Watcom 2

`scripts/build.ps1 -Target src` at `55c81dc` (before the review's fixes), with the kits linked into the worktree's `tools` folder, stopped by hand during the installer's altered copies (`tests/installer/instalter.py`), after the steps below and the image; the steps after that point were not run:

| Step | Result |
|---|---|
| The text check | Passed |
| `tbmodel.c`, `tbalter.py` | 97 checks, 0 failed; 32 altered copies, each failed by a check |
| `hpmodel.c`, `hpalter.py` | 94 checks, 0 failed; 32 altered copies, each failed by a check |
| `svcmodel.c` (seam, contract), `svcalter.py`, `svcfab.c`, `ctmodel.c`, `ctlink.c` | 126 and 127 checks; 32 altered copies; 30, 152 and 23 checks; 0 failed |
| `oscmodel.c`, `oscalter.py` (the pin, the sources of that moment) | 131 checks, 0 failed; 23 altered copies, each failed by a check |
| `poolmodel.c` | 466 sizes from 1,536 KB to 3,392 KB, 1,238,450 checks, 0 failures |
| `rdcuosc.c`, `cm_osc.c`, `cm_oscc.c` with the image's options less `src/dos`, and the qemu flavour's copies of the two | No warning, no error |

After the review's fixes, with the same kits and the options of the build's lines (`-bt=nt` for the host tests, the image's for `rdcuosc.c`):

| Step | Result |
|---|---|
| `oscmodel.c`, `oscalter.py` (the pin) | 146 checks, 0 failed; 27 altered copies, each failed by a check |
| `oscmodel.c`, `oscalter.py --smbios` (rdc-usb-core `bd57739`) | 155 checks, 0 failed; 31 altered copies, each failed by a check |
| `rdcuosc.c` with the image's options, the pin; and with `RDCU_OSCS` against `bd57739` | No warning, no error; 6,249 and 7,374 bytes of code and data |
| Both images linked again with the build's link files (`obj/dos/core.lnk`, `coret.lnk`), `rdcuosc.obj` compiled again | No C runtime module in either map |

**The image's size.** `RDCUCORE.BIN` 650,464 bytes with its BSS and stack (650,256 before the review's fixes, measured by the build), the test image 651,136; with the paging tables (652 KB) 3,444 KB of the core window is left; `RDCU_POOL_MAX` 3,392 KB fits with 52 KB to spare, and 3,456 KB would not; the header's `+44` is `0000000Fh`. Lane D4's image was 629,808 bytes with its BSS and stack.

### Not run

The whole build (`-Target all`) is the batch's; the build's steps after the installer's altered copies were not run at `55c81dc`, and the build was not run again after the review's fixes (only the steps above). `build.sh`'s new lines were not run; it was parsed by `bash -n` (no error) and `build.ps1` by PowerShell's parser (no error). `rdcu_plt_peek` (the page of the register window pointed at each page read) and the hook in a real timer entry are compiled, not run on the build host: `oscmodel.c` models `rdcu_plt_peek`, and `tbmodel.c` models the handover's two entries. The SMBIOS route is not in the image until the pin holds `cm_oscs.c` (lane D0b). No guest reading.

## Lane D0b: the pin at contract 0.18 (question 968)

What was run for design record 0034, section 11.7, on branch `wt/p10d0b` (from `wt/p10d6` at `19a2ab8`, with dev's `1a29288`, DOS batch 20, merged); `src/dos/core.commit` at rdc-usb-core `e83c301` (contract 0.18) and `src/dos/class.commit` at rdc-usb-class-drivers `1372957`, each a checkout of that commit. Not read in a guest (record 0034, section 12; lane D9).

### WSL GCC

GCC 15.2 as above (`-m32`; this repository's units with `-std=c89 -pedantic -Wall -Wextra -Werror`, but `rdcuapi.c` for `apimodel.c` with `-w`; the test units and the core's units with `-w`), against the new pin:

| Test | Result |
|---|---|
| `tbmodel.c` with `rdcutb.c`, `rdcutbd.c`, `rdcutsv.c`, `rdcuhp.c`, `rdcuctx.c`, `rdcutbn.c` and the core's units with `rdcutbv.c` and `cm_status.c` | 115 checks, 0 failed (the dock's PCI Express tunnel up given; `/NOTBPCIE`'s case) |
| `tbalter.py`, the same | 34 altered copies, each failed by a check |
| `tbnmodel.c` with `rdcutbn.c` | 104 checks, 0 failures (the core's view) |
| `tbnalter.py` | 27 of 28 altered copies made (the host node and the view), each failed by a check |
| `hpmodel.c`, `hpalter.py` | 94 checks, 0 failed; 32 altered copies, each failed by a check |
| `tbomodel.c`, `tboalter.py` | 72 checks, 0 failures; 11 altered copies, each failed by a check |
| `oscmodel.c` with `RDCU_OSCS` and the core's `cm_osc.c`, `cm_oscc.c` and `cm_oscs.c`; `oscalter.py --smbios` | 155 checks, 0 failed; 31 altered copies, each failed by a check |
| `apimodel.c` with `rdcuapi.c` | 301 checks, 0 failures |

### Open Watcom 2

`scripts/build.ps1 -Target src` at the new pin, run once to its end (exit 0) on the branch's sources before the documents of this section, with the kits and the two pinned checkouts linked into the worktree's `tools` folder:

| Step | Result |
|---|---|
| The text, settings and lists checks | Passed |
| `svcmodel.c` (seam, contract), `svcalter.py`, `svcfab.c` | 126 and 127 checks; 32 altered copies; 30 checks; 0 failed |
| `tbmodel.c`, `tbalter.py` | 115 checks, 0 failed; 34 altered copies, each failed by a check |
| `tbnmodel.c`, `tbnalter.py` | 104 checks, 0 failures (the core's view, `RDCU_TBT_VIEW_VERSION` 1); 27 of 28 altered copies made, each failed |
| `tbomodel.c`, `tboalter.py` | 72 checks, 0 failures; 11 altered copies, each failed |
| `hpmodel.c`, `hpalter.py` | 94 checks, 0 failed; 32 altered copies, each failed |
| `oscmodel.c`, `oscalter.py` (with the SMBIOS route) | 155 checks, 0 failed; 31 altered copies, each failed |
| `ctmodel.c`, `ctalter.py`, `ctlink.c` | 238 checks; 78 altered copies; 38 checks; 0 failed |
| `poolmodel.c` | 466 sizes from 1,536 KB to 3,392 KB, 1,247,304 checks, 0 failures |
| `apimodel.c`, `check-api.py` | 301 checks, 0 failures; 370 names, 0 differences |
| `tooltest.c`, `treetest.c` | 246 checks, 0 failures; 126 checks, 0 failed |

**The image's size.** `RDCUCORE.BIN` 670,928 bytes with its BSS and stack, the test image 671,664; with the paging tables (672 KB) 3,424 KB of the core window is left, so `RDCU_POOL_MAX` 3,392 KB fits with 32 KB to spare and the default pool fits; the header's `+44` is `00000012h`. The objects of the units this lane adds, by their segments: `rdcutbv.c` 3,171 bytes, `cm_status.c` 4,161, `cm_oscs.c` 902, `usbiso.c` 435, `rdcuiso.c` 859.

### Checks

`dosranges.py check` over `dos-ranges.json`, `tree-ranges.json`, `boot-ranges.json` and `cam-ranges.json`: 0 failures each; `arrival.py check`: 0 differences; `check-settings.py`, `check-switches.py` and `check-api.py`: passed.

### Not run

The whole build (`-Target all`) is the batch's, and `build.sh`'s changed lines were not run. `/NOTBPCIE` reaches `rdcutb.c` only through `rdcu_tb_notbpcie`, which nothing sets until lane D5's wiring; `tbmodel.c` sets it itself. No guest reading.

## Lane D5: switch wiring (questions 824, 944 and 968)

Design record 0034, section 11.8, was tested on the worktree based on `8c0239b9` with rdc-usb-core at `e2e4f52f`. The targeted host builds used Open Watcom 2 on Windows and 32-bit GCC under WSL. The WSL build used the same model sources and assembled the stack switch as ELF32.

| Host test | Result on each host |
|---|---|
| `tbomodel.c` and `tboalter.py` | 72 checks passed. All 11 altered copies failed their checks |
| `tbmodel.c` and `tbalter.py` | 134 checks passed. All 38 altered copies failed their checks |

The models use the same switch wiring as the init entry. They observed the software connection manager's PCI Express and USB3 tunnel settings, `/NOTB` leaving the host without a handle, and `/PCIHP` starting the hot plug handle while `/NOTB` was set. Open Watcom compiled the three affected image units with the image flags. The full image was not linked and no guest was read. The firmware connection manager's port grant for `/NOTBPCIE` remains open.
