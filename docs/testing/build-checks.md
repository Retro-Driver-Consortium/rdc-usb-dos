# The build's checks and the Linux build

What was run for design record 0005 (roadmap tasks 0.4, 0.12, 0.13 and 0.14), and what was read. Each reading was made once unless a count is given. The build-host readings are of the build; the guest readings (below) are **emulator readings, in QEMU, each single**; none was taken on a real machine.

## What was built

This repository at the commits of branch `wt/dos-build` that bring in record 0005, with rdc-usb-core at `89881157a776eccbed19fb650da6a9d0164028a3` and rdc-usb-class-drivers at `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba` (the commits `src/dos/core.commit` and `src/dos/class.commit` name), WINUSB's clone at `931b07fed072d1234be0c9c70c0760d43a746722` as `WINUSB_SRC`, every target (`-Target all`). Open Watcom 2, the pinned build of commit `384387dcd4e58e7ad0f447fc2d89678274f1e810`; NASM 3.02.

## The Windows build

`scripts/build.ps1 -Target all` on Windows 11, Open Watcom 2's `binnt64`, Python 3.14.4: passed.

| Check | Read |
|---|---|
| PIT clock model | 14300 checks, 0 failures |
| Interrupt line table model | 167 checks, 0 failures |
| `tests/arith/arvec.py header` | 1984 pairs, 3588 shifts, 1384 and 3536 vectors of the image's own arithmetic |
| `ar32test.exe` (64-bit helpers by the C operators and by register, `rdcuq64.c`, `rdcuqdiv.c`) | 102236 checks, 0 failures; its map names `rdcuar32.obj` and no module `i8m`, `i8d`, `i8s`, `i4m` or `i4d` |
| `arvec.py test16` (the 16-bit helpers on the 8086 interpreter) | 9136 checks, 460742 instructions, 0 failures; the interpreter's own checks passed |
| The maps of `RDCUCORE.BIN` (both builds), `WINUCORE.BIN`, `WINUSB.386`, `WINUSB.VXD`, `WINSOUND.DRV`, `WINBEEP.DRV` | No C runtime library named |
| The import check's self-tests | 13 cases, each as expected |
| The import check | 12 binaries, 0 failures: `WINUSB.PDR` 9 service calls, `WINUSB.386` and `WINUSB.VXD` 66 each; `WINMOUSE.DRV` 4 imports, `WINSOUND.DRV` 17, `WINBEEP.DRV` 18, `WINWHEEL.EXE` 45, `USBTREE.EXE` 74, `WINCAM.EXE` 69, `WINMIX.EXE` 39, `WINGRP.EXE` 37, `WINDRVCI.DLL` 0 |

The outputs, against the same build made before record 0005's first commit: 20 of the 25 files the same bytes (`RDCUDOS.SYS`, `RDCUCORE.BIN`, the test build's two, and every target of the candidate but these five); `WINUCORE.BIN`, `WINUSB.386`, `WINUSB.VXD`, `WINSOUND.DRV` and `WINBEEP.DRV` changed, by the helpers (record 0005, section 7). `RDCUDOS.SYS` SHA-256 `51be1b0fa29ad6ec8374641f68e561939aef2e8c08840ef7f6f8f7fb672c6ce2`, `RDCUCORE.BIN` `06910fe673b974d8933636bb04e6a888bee3edbf15b3ebcfa344909547789202`, the test build's `RDCUCORE.BIN` `2c4bdfa0618a8168588231c483c4064a9e3ba4426777dabd6c7e3a8f5f89e291`, as before.

### Altered-copy workers

For `scripts/build.ps1 -Target src` and `-Target all`, `DOSJ` sets the
maximum number of workers in each altered-copy suite. When `DOSJ` is unset,
use `-AlterJobs N` in PowerShell, `--alter-jobs N` for the Linux build, or
`--jobs N` on a standalone Python runner. The `initmodel`, `vxdalter`
and `ctadapt` suites default to one worker. The other suites default to
four, including `ldrtest`, `boottest`, `ctalter`, `ctpalter`, `shellvec`,
`bootdmodel`, `hidealter`, `sndalter`, `winsalter`, `camalter`, `tscalter`
and `ctglue`. A value of one runs the copies in order on one worker.
On Windows, `ctalter` and `ctpalter` can use all their workers to compile
and run at most two freshly linked models at once by default. Use
`DOSJ_CT_LAUNCHES` to override this separate launch limit. A copy that
exceeds its time limit fails the suite.
The Python runner defaults to 600 seconds per program and 900 seconds per
copy. The installer uses 900 and 1200 seconds, respectively. Each section
set must pass alone in the unaltered program before an altered copy can use it.
With `DOSJ_ALTER_FULL=1`, the build omits the map and runs every installer
copy over the whole program.
Set `DOSJ_TIMEOUT_SCALE` to a positive finite number, such as `1.5`, to
multiply the altered-suite program and copy limits. The default is `1`.
The PowerShell adapter and glue copy deadlines also scale. Their separate
`-TimeoutSec` option controls when a looping model is rejected.
Set `DOSJ_TIMING=1` to print elapsed seconds and copy and worker counts
for the timed suites. See [design record 0044](../design/0044-altered-copy-workers.md).

## The Windows build from fresh local clones

Roadmap task 0.3, single build-host reading on Windows. From fresh local
clones, `scripts/build.ps1 -Target all` ran to completion with exit code 0,
with `WINUSB_SRC` and test caching unset. The DOS checkout was
`2e8ea55e5973c7213797941252ac01d1f63daa47`. The build accepted both detached
siblings at the exact pins, rdc-usb-core
`d3d0edf6ee32174c917945015434dc88ed1f86a0` and rdc-usb-function-drivers
`b0a6d00466df83201af2cb9d6764ef8acffdcc10`.

The Windows kits were the pinned Open Watcom 2 snapshot (commit
`384387dcd4e58e7ad0f447fc2d89678274f1e810`, banner 2.0 beta, 64-bit,
`binnt64`) and NASM 3.02 (`nasm-3.02-win64.zip`, archive SHA-256 matched
to `tools/README.md` and `nasm.exe` matched to the archive payload).
Python 3.14.4 and QEMU 11.1.0 were on PATH.

| Check | Read |
|---|---|
| Startup checks | Text: 864 files and 28 self-test cases. Settings and switches passed. Shared lists: 71 ticked tasks, summaries agree, 0 lint findings. Kit fallbacks checked in four scripts. |
| Pins and contract | Both exact pins accepted and contract types equal. The ASM4242 SMBIOS route was built. |
| Adapter and glue | 414 and 181 checks passed, respectively. All 66 adapter and 32 glue altered copies were caught. |
| Source target | Host tests and import checks passed. The final table listed sizes and SHA-256 for 29 outputs, including `RDCUDOS.SYS` and both `RDCUCORE.BIN` images. |
| Candidate target | 13 targets built. The import check covered five binaries with 0 failures and its self-tests had 0 unexpected results. The optional groups and release-binary comparisons require `WINUSB_SRC`. |

## The Linux build

`python3 scripts/build-linux.py --target all` in WSL 2 (Ubuntu 26.04, kernel 6.6.87.2, GNU bash 5.3.9, Python 3.14.4), on a clone of this repository checked out with CRLF line endings (its `.gitattributes`), and clones of rdc-usb-core, rdc-usb-class-drivers and WINUSB at the commits in "What was built": passed, in 27 seconds. Open Watcom 2's `binl64`, from the same pinned build's whole-tree archive `ow-snapshot.tar.xz` (SHA-256 `89e90b7544cf3ea4a38124ec4c104a5027f31101405d7115c3f833daa465bb48`, as `tools/README.md` lists it). NASM: the Windows `nasm.exe` 3.02, run through WSL's interop by a wrapper outside the tree that gives it its paths as Windows paths; no Linux NASM was on the machine, and none was fetched.

- The host tests built with `-bt=linux` and run as Linux programs: the same counts as on Windows, 0 failures each.
- The import check's self-tests and check: the same results as on Windows.
- The 25 output files, against the Windows build's: each the same bytes.

## After the merge of `dev`

The branch with `dev` merged twice (the keyboard, APM, DPMI and hand-over branches), rdc-usb-core and rdc-usb-class-drivers at the same commits: `scripts/build.ps1 -Target all` passed, its new key translation model (146 checks, 0 failures) and the images' +44 check of the core contract's version (`00000001`) among its checks, beside the counts above, which did not change. Against `dev`'s own build at the merged commit, 20 of the 25 outputs are the same bytes, and the same five changed by the helpers alone. The Linux build of the same commit (the same WSL 2, Open Watcom 2 `binl64`, and the Windows `nasm.exe` through WSL's interop) passed, its 25 outputs the same bytes as the Windows build's.

## The changed images on the baseline's guests

Record 0005, question 2. **Emulator readings, in QEMU 11.1.0 with its SeaBIOS, each single**, by `tests/guests/baseline.py` and `win95run.py` on the guests, machine and harness of `winusb-1.2-baseline.md` and `winusb-1.2-baseline-win95.md`, each run against the baseline's run of the same name by `summarize.py` and `win95sum.py`. The images, built by `scripts/build.ps1` (each the same bytes as the build after the merges): `WINUSB.SYS` `36fa0dfeaf31adc934c3c49af98c84fc199029fd2f0c396104be73b8e8557933` (unchanged), `WINUCORE.BIN` `64fee08c9e81893b2274c50abce57087afa2e7850bb0084babd7a11e4e9429d0`, `WINUSB.386` `7e08cf9596a5c84f4ccc0c0efbaf69381337df6b5fcb7947d7054bbb0d804455`, `WINUSB.VXD` `89fa92ba105073ec880bc0a08ff6f37c04d835e17e790c2cfe4c1c7ab551321a`, `WINSOUND.DRV` `ebf4d0f23ce031afee5330daa59b7d5582cff2341e4a949ed3f1c8635ce3c500`, `WINBEEP.DRV` `85c19b262a26cc0080e2e8bdec81e82c2fefc8e983d9532812bd7519422b3979`. On MS-DOS 6.22 the driver and its core went into the run's `C:\RT` as the baseline's did; on the Windows 3.0, 3.1 and Windows 95 OSR2 guests with WINUSB installed, copies of the baseline's disks were made with the installed `WINUSB.SYS`, `WINUCORE.BIN`, `WINUSB.386`, `WINSOUND.DRV` and `WINBEEP.DRV` (in `WINDOWS` and `WINDOWS\SYSTEM`; on Windows 95 `WINDOWS\SYSTEM\WINUSB.VXD`, `WINSOUND.DRV` and `WINDRV\WINBEEP.DRV`) replaced by these, each read back and compared, the baseline's disks not written.

| Run | What it reads | Against the baseline's run |
|---|---|---|
| `d-S-x-uhci`, `d-S-x-xhci`, `d-S-x-ehcic` | `WINUCORE.BIN` on MS-DOS 6.22: three sticks (one behind a hub), each read, written and compared, a hot plug, a restart | The same in every field |
| `d-H-x-uhci` | A USB keyboard and mouse through INT 33h and `COPY CON` | The same in every field |
| `d-L-x-ohci` | Sticks plugged in after loading, on OHCI | The same in every field (the baseline's run also ended at its timeout) |
| `w31-S-3-uhci` | Windows 3.1 in 386 enhanced mode: `WINUSB.386` ("Windows 386 enhanced mode (VxD)"), the sticks in the DOS session and File Manager; `WINSOUND.DRV` loaded by Windows as its `wave=`, `midi=` and `aux=` driver | The same in every field |
| `w31-H-3-uhci` | The same Windows with a USB keyboard and mouse: the pointer moved, "USB KEYS IN WINDOWS" typed into Notepad | The same but for the rows of the screen that changed after the pointer's move and the typing (both runs changed rows; the rows differ) |
| `w30-S-3-uhci`, `w30-S-s-uhci` | Windows 3.0 in 386 enhanced and standard mode, `WINBEEP.DRV` its `sound.drv` and `WINSOUND.DRV` loaded | The same in every field |
| `u-L-uhci` (OSR2, read twice), `u-S-uhci` | `WINUSB.VXD` on Windows 95 OSR2: sticks plugged in once Windows ran, read, written and compared, a hot plug; sticks from power on | See below |

On Windows 95, `u-L-uhci` with these images, twice: the controller and the hub as WINUSB's devnodes with no problem code; the stick on the root port as `E:`, and both sticks behind the hub as `F:` and `G:`, each read, written and compared on the host; the hot plugged stick as `H:`, gone after its unplug; then the shut down did not end ("Closing - CHK", the check batch's MS-DOS session left open, in the screendumps), the script reset the machine, and the second start stopped with the sticks present as the baseline records (its issue 1). In the same session the baseline's own images (`u-L-uhci-old`, the baseline's disk unchanged), once: the same, but the sticks behind the hub got no letter within the batch's waits, as the baseline records for this run ("no letter in the wait"), and the same shut down that did not end. The baseline's run had turned the machine off. `u-S-uhci`: Windows did not reach its desktop with the sticks present from power on, as in the baseline (its issue 1).

What these do not read: sound through `WINSOUND.DRV` or `WINBEEP.DRV` (the baseline did not read it either; here only that Windows starts and runs with them as its drivers), and the other controllers and guests of the baseline.

## The Linux build with a Linux NASM

Record 0005, question 3. `python3 scripts/build-linux.py --target all` in WSL 2 with NASM 3.02's own Linux build (`tools/README.md`) as `NASM`, the pinned Open Watcom 2's `binl64` as `WATCOM`, and clones of rdc-usb-core and rdc-usb-class-drivers at the commits `src/dos/core.commit` and `class.commit` name: every target built; pitmodel 14300, irqmodel 167, keymodel 146, ar32 102236 and ar16 9136 checks, 0 failures each; the import check 0 failures. `scripts\build.ps1 -Target all` on the same tree with the same core and class-drivers commits: all 19 images (`out/dos`, `out/dos/test`, `out/winusb`) byte-identical by SHA-256 to the Linux build's; the two build stamps `core.commit.built` and `class.commit.built` differ only by their line ending.

## The places of NE relocations and a map that cannot be read

Record 0005, sections 5.1 and 3.3, adopted for the work. Build-host readings, each made once, of branch `wt/dos-chkfix` from `dev` at `f8cb151`, with clones of rdc-usb-core and rdc-usb-class-drivers at the commits `src/dos/core.commit` and `class.commit` name, without `WINUSB_SRC` (so the import check reads five binaries: `WINUSB.PDR`, `WINMOUSE.DRV`, `WINSOUND.DRV`, `WINBEEP.DRV`, `WINWHEEL.EXE`).

- **The finding, on the script before the change:** `WINSOUND.DRV` as built, its first import relocation's offset changed to `0xFFFE` (its code segment is 16,950 bytes): "within its list", 0 failures. After the change: refused, "segment 1 relocation 0 writes at offset 0xFFFE, outside its segment of 16950 bytes".
- **The relocation records of the four NE modules as built:** `WINMOUSE.DRV` 23 (all chains), `WINSOUND.DRV` 41 and 5 (4 additive), `WINBEEP.DRV` 43 and 5 (4 additive), `WINWHEEL.EXE` 84 (all chains); every chain one place long, ended by `0xFFFF`.
- **The self-tests:** 17 cases, each as expected, where there were 11: the 6 new cases are an import written at `0xFFFE` in each of the four NE modules, and in `WINMOUSE.DRV` a chain that comes back to its first place and one that goes on to `0xFFFE`. With the script's NE reader before the change put in place of the new one (the self-tests otherwise the new script's), the 6 new cases fail and the 11 others pass.
- **The map check before the change:** `build.sh`'s `no_runtime`, given a map that does not exist under `set -e`, returned and logged "no C runtime library module in" it. `build.ps1`'s `NoRuntimeHelpers` stopped on a missing map and on a folder, but passed a map named with `[x]` that holds `clib3r.lib(i8m)`, read as a pattern that matched no file. **After:** `no_runtime` stops on a missing map, on a folder, and when `grep` exits 2 (a `grep` that returns 2, put in its place); it passes a map without `clib` and stops on one with it. `NoRuntimeHelpers` stops on a missing map, a folder and an empty name, and on the `[x]` map with its `clib3r.lib(i8m)`; it passes a map without `clib`.
- **The builds:** `scripts\build.ps1 -Target all` and, in WSL 2, `python3 scripts/build-linux.py --target all` with the pinned Open Watcom 2's `binl64` and NASM 3.02's own Linux build: each passed; pitmodel 14300, irqmodel 167, keymodel 146, ar32 102236 and ar16 9136 checks, 0 failures each; the maps of `ar32test`, both `RDCUCORE.BIN` builds, `WINSOUND.DRV` and `WINBEEP.DRV` read, no C runtime library named; the import check 5 binaries, 0 failures. The 17 images (`out/dos`, `out/dos/test`, `out/winusb`) the same bytes by SHA-256 between the two builds; `RDCUDOS.SYS`, `RDCUCORE.BIN` and the test build's the same as the Windows build before the change (`RDCUDOS.SYS` `8aafde4a030beb4e95e8b1b26c9e7323a085bb4cfad47e870ceaa4c4ae04112d`, `RDCUCORE.BIN` `9f361638c4bf035c9031aaede8876ff95a4b6a0f7666b33a70983a0d3bd102fe`, the test build's `cc61d70b5808cced25b244ca58068d1079fc95f792364a9c989a9f3c56a3ea85`); the two build stamps differ by their line ending, as before.
- **Not read here:** the twelve binaries of a build with `WINUSB_SRC`.

## The text check

Record 0005, section 11 (task 0.4). Build-host readings, each once, of branch `wt/dos-textcheck` with rdc-usb-core at `1fbca9085b74d03bff78d8cff3590734262b19fe` and rdc-usb-class-drivers at `a5592e746c0df2c2f4a9fc32241936e695b29d18` (the commits `src/dos/core.commit` and `src/dos/class.commit` name), WINUSB's clone at `931b07fed072d1234be0c9c70c0760d43a746722` as `WINUSB_SRC`, Open Watcom 2's `binnt64` and NASM 3.02, Python 3.14.4, on Windows 11.

| Run | Read |
|---|---|
| `python -I -B scripts/check-text.py --self-test` | 28 cases (19 of the detector, the place of a fault, 8 of the file reader), each as expected |
| The check on `dev` as branched | One file refused, `docs/testing/dos-host-programming-interface.md`: two CRs not followed by LF, a CR doubled before the LF at the end of two table rows; git listed the file as not text (`git ls-files --eol`: `i/-text`). Those two bytes taken out |
| The check after | 367 files, ASCII with CRLF line endings |
| `scripts/build.ps1 -Target all` | Passed (again after the launch and the file reader were tightened, with the same results and outputs): the check's line first on the screen and in `out\dos\build.log` and `out\winusb\build.log`; every host test as before (`pitmodel` 900819 checks, `rtcmodel` 1480645, `irqmodel` 167, `keymodel` 146, `apimodel` 74, `blkmodel` 52, `ejmodel` 15, `ar32` 102236, `ar16` 9136, `insttest` 212, each with 0 failures), the interface's two headers one list, the import check 2 binaries of `src` and 12 of the candidate with 0 failures |
| The outputs | All 31 files under `out` (but the logs) the same bytes as those of `scripts/build.ps1 -Target all` on `dev` as branched, with the same commits; `RDCUDOS.SYS` SHA-256 `a05320c7588543770d1ab49d29252b8fb1979b64ba8cbeaa700520865205660b`, `RDCUCORE.BIN` `a66037ae72841a3866650046a99ed6f1d11ba171047f2d67232f2fd780854565` |
| A byte of 0x80 planted in `src/dos/rdcupit.c` | The check refused it (`byte 0x80, not ASCII at offset 100 (line 2, column 20)`), exit 1; `scripts/build.ps1` with `-Target src`, `candidate` and `all` each stopped at the check, "nothing was built", and every file under `out` was left the same bytes |
| A new untracked file with a lone LF | Refused (`LF not preceded by CR at offset 1`) |
| An untracked file held open by another program with no sharing | Refused (`not read: Permission denied`), not passed over |
| `--root` a folder that is not a git work tree | Refused: git's own failure reported, exit 1 |
| `--root` a small repository in WSL 2 with a gitlink in its index (mode 160000), and a tracked symbolic link | Clean with the gitlink passed over; a tracked file deleted, passed over; a tracked file replaced by a folder, refused (`a folder, and not a gitlink in git's index`); the link's target removed, refused (`a symbolic link whose target cannot be read`) |
| `PYTHON` naming a file that does not exist, a name not on `PATH`, and `git` (which exits 129 on the check's arguments), for `scripts/build.ps1 -Target all` | Each stopped, "nothing was built" (the first two "could not be run"), a file left in `out\dos` and `out\winusb` before the run still there |
| A fresh clone of the branch on Windows (`core.autocrlf` false) | 367 files, ASCII with CRLF line endings: `.gitattributes` writes CRLF |
| A clone of the branch in WSL 2 (Ubuntu 26.04, Python 3) | 367 files, ASCII with CRLF line endings; a new file with a lone LF refused; `bash -n` of `build.sh` with its CRs taken out passed. `scripts/build-linux.py` run with a stand-in for Open Watcom 2's `wcc386` (a script that fails): with the planted byte it stopped at the check, "nothing was built", an earlier file in `out/dos` left in place; with `PYTHON` a path that does not exist, and `false`, it stopped at the check (exit 127 and 1), "nothing was built", the earlier file left in place; without either the check's line came first and was written into `out/dos/build.log`, and the build went on until it stopped for lack of rdc-usb-core |

**Not read:** the Linux build through to its outputs: the kits on the build host hold no `binl64` of Open Watcom 2, so `build.sh` ran only until its first compiler or checkout; its check is the same Python program as the Windows build's.

## The settings check

Record 0005, section 12 (task 0.5). Build-host readings, each once, of branch `wt/dos-settings`, Python 3.14.4, on Windows 11.

| Run | Read |
|---|---|
| `python -I -B scripts/check-settings.py --self-test` | 107 cases, each as expected |
| The check on `dev` as branched, with the declarations added | Nothing refused: 14 switches and 6 keys read, each documented with its default and range as the code has them, each written or listed; the 7 names the host answers all listed |
| The check on the tree merged with `dev`, after the guard was made fail closed | Refused the four controller-type switches `/NOUHCI`, `/NOOHCI`, `/NOEHCI` and `/NOXHCI` until they were listed in `scripts/settings/not-written.txt`; then 18 switches and 6 keys read, nothing refused (107 self-test cases) |
| The text check after | 374 files, ASCII with CRLF line endings |
| A switch added to `optab` in a copy of the tree | Refused twice: not documented, and not in the list of settings the installer does not write; exit 1 |
| A default changed in the wheel helper's source in a copy of the tree | Refused: the document's default and the call's differ |
| Branch `wt/dlane4` (design record 0024, question 652), the keys a program writes: `python -I -B scripts/check-settings.py --self-test` | 149 cases, each as expected, four of them new: a written key not documented, its section not named, its key not a literal, a key not named `RdcUsb...` |
| The check on that branch | Nothing refused: 21 switches and 6 settings read; `[RdcUsbWheel]` `RdcUsbMouseSpeed`, which `src/wintools/rdcutree.c` writes, held to its row in `docs/using/usb-tree.md` |
| The same, in a copy of the tree with that row removed (`--root`) | Refused: `src/wintools/rdcutree.c writes [RdcUsbWheel] RdcUsbMouseSpeed and docs/using does not document it`; exit 1 |
| In copies of the tree: a double-quoted constant and a hexadecimal number that spell an undeclared switch in the two parsers; the installer's value for `RdcUsbWheelLines` made a variable; the host function's comparison made `same(Name, nm)`; a letter changed in the document's string default of `RdcUsbNoAutoScroll` | Each refused with its own message |
| `scripts/build.ps1 -Target src` with that switch added to `src/dos/rdcudos.asm` in the work tree | Stopped at the settings check, "nothing was built", after the text check's line; the change then undone |
| `PYTHON` naming a file that does not exist | Stopped at the first check, "nothing was built" |
| `scripts/arrival/dosranges.py check` and `scripts/arrival/arrival.py check`, after the comment lines were added to `src/dos/rdcudos.asm` | 0 failures; 0 differences in 73 files |
| `bash -n` of `scripts/build.sh` with its CRs taken out | Passed |
| After the four ways past the guard named in question 252 were closed: `python -I -B scripts/check-settings.py` | 121 self-test cases, each as expected; 18 switches and 6 keys read, nothing refused |
| The 14 new cases run against the guard as it stood before (the branch's commit `ce3f248`) | Each of the 14 raised nothing it should have: `%[...]` as the instruction and in an operand, `%+`, an instruction named by a `%macro` (`push 120`) and by an `%idefine` (`LEA si, 120`), a local `.name equ` alone and as `routine.name`, `name: equ`, a local `equ` inside a parser, a name defined twice differently, a `%xdefine`, `cmp al, -136`, `cmp al, ~0FF87h`, and a negative constant divided |
| The tree with `dev` merged in again (the blanket agreement, the CD link, the flush): `scripts/build.ps1 -Target all`, Open Watcom 2 and NASM from `tools`, rdc-usb-core at `1fbca9085b74d03bff78d8cff3590734262b19fe` and rdc-usb-class-drivers at `a5592e746c0df2c2f4a9fc32241936e695b29d18` (the commits `src/dos/core.commit` and `class.commit` name), without `WINUSB_SRC` | Passed: the text check 388 files, the settings check as above; pitmodel 900819, rtcmodel 1480645, irqmodel 252, keymodel 146, poolmodel 1415194, apimodel 202, cdmodel 124, blkmodel 56, ejmodel 23, ar32 102236, ar16 9136 and insttest 212 checks, 0 failures each; the import check 2 and 5 binaries, 0 failures; 13 candidate targets built; `RDCUDOS.SYS` `3baf20ff68ed13840e31ec0a5ab3228a9cbb0c088ea28e803de964f7179d4f63`, `RDCUCORE.BIN` `9cb4103157dfb7e6dfdb27140b5b99704520c76140a9874e33ab855b9dd538fa` |
| `scripts/arrival/dosranges.py check` and `scripts/arrival/arrival.py check` on the merged tree | 0 failures; 0 differences in 73 files |
| After the variants of the four were closed: `python -I -B scripts/check-settings.py` | 136 self-test cases, each as expected; 18 switches and 6 keys read, nothing refused |
| The 16 cases new or changed (15 new; the negative division's case now expects the letter NASM makes) run against the guard of commit `3cfe87c` | 14 raised nothing they should have: `%define %[OP] cmp al,120` with `nop` in a parser, `%macro n%+op`, `%deftok xchg 'cmp'`, `SWC:equ 'x'`, `SWD equ'x'`, `(-1 >> 57)-7`, `(~0 >> 57)-7`, `(-1 >>> 57)+121`, `1 << 64`, `(0 - 136) / 1`, `-0x7978 // -1`, `%define bl 'x'` with `cmp al, bl`, `%idefine bx 'xy'` with `cmp ax, BX`, and a define inside a memory operand; the two others (a division by zero, a comparison operator) were refused before as well and hold the new evaluator to refusing them |
| NASM 3.02 on a small file of those forms | `(-1 >> 57)-7`, `(~0 >> 57)-7` and `(-1 >>> 57)+121` each `78h`; `-0x7978 // -1` `7978h`; `(0-136)/1` low byte `78h`; `SWC:equ 'x'` and `SWD equ'x'` accepted, `78h`; `nop` after `%define OP nop` and `%define %[OP] cmp al,120` assembled as `3Ch 78h` (`cmp al, 120`); `1 << 64` made 1 (the count taken modulo 64), which the check refuses |
| The full build again, as above, on commit `72e3595` | Passed with the same counts and 136 self-test cases; `RDCUDOS.SYS` and `RDCUCORE.BIN` the same bytes as above; the arrival checks 0 failures and 0 differences |
| After defines were expanded as text, size keywords taken out and the `$` escape read: `python -I -B scripts/check-settings.py` | 145 self-test cases, each as expected; 18 switches and 6 keys read, nothing refused |
| The 9 new cases run against the guard of commit `09f10b0` | 6 raised nothing they should have: `%define A 1+1` with `%define bl A*23129` and `cmp ax, bl`, `SWE equ A*23129`, `%define bl word 0x5A5A`, `%define bl [si]` (refused there only as a constant it could not read), `$SWC:equ 0x5A5A` with `cmp ax, SWC`, and `SWC equ 0x5A5A` with `cmp ax, $SWC`; the 3 others (a define named `$bl` used as `$bl`, that define beside the register `bl`, a number `$0FFFF`) were as expected before as well and hold the new reading to NASM's |
| NASM 3.02 on those forms | `cmp ax, bl` after the two defines, `cmp ax, SWE`, `cmp ax` with the `word 0x5A5A` define and `cmp ax, $SWC` each assembled with `5A5Ah` (`ZZ`); `%define $bx 'x'` expanded for `$bx` (`cmp al, 78h`), and `cmp al, bx` with it refused by NASM as an invalid operand pair (not expanded) |
| The full build again, as above, on commit `c86f3bf` | Passed with the same counts and 145 self-test cases; `RDCUDOS.SYS` and `RDCUCORE.BIN` the same bytes as above; the arrival checks 0 failures and 0 differences |

**Not read**, at the earlier run below: the full build with every host model to its end, the import check and the Linux build; the full Windows build was read to its end on the merged tree above, the Linux build was not. `scripts/build.ps1 -Target all` with rdc-usb-core and rdc-usb-class-drivers at the commits `src/dos/core.commit` and `class.commit` name passed the text check and the settings check (64 cases at that run) and then ran the host models: `pitmodel` (900819 checks, 0 failures) and `rtcmodel` (1480645 checks, 0 failures) passed. Each newly built program then waited a long time before it first ran (about fifteen to twenty minutes each, with no processor time used while it waited, as an earlier attempt showed for `pitmodel` and for a compile of a one-line program); the build was ended by hand while `irqmodel` waited, so the remaining models, the images, the import check and the comparison of outputs were not read. The change to the two parsers is comment lines only.

## The comparison at `dev` (task 0.12)

A reading attempted for roadmap task 0.12 at `dev` `77d9b92dabb0eaf5ea9c60c2592c7b0d2c02501b`, on branch `wt/lnxcmp` cut from it with no change of source: the Linux and the Windows build at that commit, every output compared byte for byte. Neither build was run through to its outputs, so nothing was compared and the task stays unticked.

| Run | Read |
|---|---|
| The tree's checks, on Windows (Python 3.14.4) | `scripts/check-text.py`: 601 files, ASCII with CRLF line endings (28 self-test cases); `scripts/check-lists.py`: 32 ticked tasks, every summary sentence agrees, the lint 0 findings; `scripts/check-settings.py`: 22 switches and 6 settings read, each documented and written or listed (149 self-test cases); `scripts/check-api.py`: 233 names, 0 differences |
| `python3 scripts/build-linux.py --target src` in WSL 2 (Ubuntu 26.04, kernel 6.6.87.2; Python 3.14.4), with Open Watcom 2's `binl64` and NASM 3.02's Linux build, and the sibling worktrees at the commits `src/dos/core.commit` and `class.commit` name | Stopped at the text check, "nothing was built": `git ls-files failed in ... (exit 128): fatal: not a git repository`. The repository is a linked worktree whose `.git` file names a Windows path, and git in WSL 2 does not resolve it; a fresh clone at the commit, and clones of the two sibling checkouts at their commits, as the earlier readings above used, were not available to this reading |
| `scripts\build.ps1 -Target src` on Windows | Not run: the reading was made where a PowerShell script cannot be started |
| The outputs of the two builds | Nothing compared: neither build produced them |

## The Windows and Linux source builds at `dev` (task 0.12)

Both builds read commit `f0ccadbd4c0c02577579135266b3ae768fa549ff`, the final commit of the build
scripts on this branch. The Windows build ran in the branch's work tree. The
Linux build ran in WSL 2 on a copy of the tree's tracked files made into a
fresh repository, so the commit the script reads there is the copy's own; the
files are those of the commit named.

The serial and Win386 host models and the other models that run on their
own stacks use Watcom's `-s` to disable its process stack check in the
Linux build. The audio tool's model supplies the DOS attribute `_A_NORMAL` on
Linux. `scripts/build.sh` links `rdcuxfd.obj` after the xHCI units, as
`scripts/build.ps1` does. Both builds used rdc-usb-core at
`4e47f1d4a81e9598a5a4fa51260c653f34571be5` and rdc-usb-function-drivers at
`29197a025e7df57632920facd8128fc084bcadb1`.

| Run | Read |
|---|---|
| `scripts/build.ps1 -Target src` on a Windows host, with `DOSJ=16` | Exit 0 |
| `python3 scripts/build-linux.py --target src` in a WSL 2 Ubuntu 26.04 guest | Exit 0 |

The Linux build used Open Watcom 2's `binl64` from the same release as the
Windows kit, the build of commit `384387dcd4e58e7ad0f447fc2d89678274f1e810`.
The archive `ow-snapshot.tar.xz` is on the [Open Watcom 2 releases page](https://github.com/open-watcom/open-watcom-v2/releases)
and has SHA-256 `89e90b7544cf3ea4a38124ec4c104a5027f31101405d7115c3f833daa465bb48`.
The full Linux source build used the Windows kit's NASM 3.02, with
`NASM` set to the WSL path of `nasm.exe`. WSL called it directly without
a wrapper, and every unit built. `build-linux.py` passes the lines of the
ASCII CRLF `build.sh` to bash with their CRs removed.

### The output files

The two builds' SHA-256 summaries list 38 targets. 37 have identical
bytes and hashes, including the release and test `RDCUCORE.BIN`, `RDCUDOS.SYS`,
`test/RDCUDOSF.SYS`, the two Win386 VxDs `win/RDCUENH.386` and
`win/RDCUW30.386`, and the four targets added to the summaries
(`win/RDCUCOMM.DRV`, `win/RDCUCMT.EXE`, `win/OEMSETUP.INF` and
`test/AUDTEST.EXE`). The one that differs is `test/TOOLTEST.EXE`.

| Output | Bytes (Windows / Linux if different) | Windows SHA-256 | Linux SHA-256 |
|---|---:|---|---|
| `win/OEMSETUP.INF` | 507 | `27a17a7e31c94cd19b7775950f28042be5b9173bed210b4b337dbfdf62a15c1c` | Same |
| `win/RDCUBEEP.DRV` | 11548 | `7ef6719e4bf5bcc9c41726c581c0a1c558d78ef001a84a0e2d0fbc7374400e1f` | Same |
| `win/RDCUCAM.EXE` | 44054 | `695b5b5f017ea542ac212c47555edcf953f8fc14ed80cd298eebdcc7760d3de7` | Same |
| `win/RDCUCMT.EXE` | 26714 | `b51ec3e1c4e249e9a907b30250be37d87eb5151e4c39131e9354ea6995a661fe` | Same |
| `win/RDCUCOMM.DRV` | 24896 | `9ee3d2e2bade38f8425d416f768aa919909e170452d682b70e432cc5b9510828` | Same |
| `win/RDCUENH.386` | 16335 | `fb1fd32b869ffa80789a0468af84afe0dee81cd05850b3752185759586cd421f` | Same |
| `win/RDCUGRP.EXE` | 4134 | `8a59876608cd8df6556c8b59e73f5aafe0103051ef8912ac05f989820c48799f` | Same |
| `win/RDCUMIX.EXE` | 28450 | `0af71669813e25e1a71c6216f25e9099c6ea09648ca7594151f3b18347fef943` | Same |
| `win/RDCUMOUS.DRV` | 2598 | `f50ddebc0264c69b6095d55b688b584cde47b4c088fb06028e2d5b28e2b7ea9d` | Same |
| `win/RDCUSND.DRV` | 16758 | `c29ce35099b10ab4dc79d70673c48219b08c3bf014303e875f6e85c08fe10987` | Same |
| `win/RDCUTR12.EXE` | 91840 | `d85e381f0e52d8a9c060c8c38a432e10b35da6bd5dfc46543f3a321872477008` | Same |
| `win/RDCUTR16.EXE` | 90474 | `fcb7f8b343ff1275dbbecb8e6f04da09d5f79fe9b4ced7408b82f46b02dc02a1` | Same |
| `win/RDCUW30.386` | 16335 | `eaccc832da8dfe3f7e3107d64d55658388b45553a84e3b7dfded28490caca540` | Same |
| `win/RDCUWHL.EXE` | 10030 | `e051edec4cd0888a2d08d00a8ef9b5730feb3c370aa518e38bf76c422ec539e1` | Same |
| `RDCUATST.EXE` | 47174 | `5583119c44748c2e6683dc7f6d3a39df631c1bd98b10cc2e9f3583d42fbf8ba1` | Same |
| `RDCUBNCH.EXE` | 22760 | `e7d8315d74430dc4fc522a6857de5b8fb7963085687dd85f2213e5cadbbedc9a` | Same |
| `RDCUBOOT.BIN` | 13508 | `9248ba840117baba4f7d0a58ddfa6e33b1d64c3d9d01358ace516905a37c2958` | Same |
| `RDCUCD.SYS` | 966 | `fc1c6059ff2a06c0812628b5f221babcf992cc71d0555a5466d35abb50ac16dc` | Same |
| `RDCUCORE.BIN` | 1050880 | `9a8b8a7d2cc4099449b0298a82dbd06261bd1eba37762dbb62f7d7d139fd352b` | Same |
| `RDCUDOS.SYS` | 57312 | `fac9b9391d0119067adcc6be9a1d6d795d107eac0447611a77a6b7e007e5b37f` | Same |
| `RDCUINS.EXE` | 123766 | `4a772d66f508d3f910cdd387110f20b27cf64ff6c338ae04064a681e7ed848db` | Same |
| `RDCUMKB.EXE` | 31438 | `3417fbb49a9894303d3bfb6d3cb3a8c4ea1fe715850c27f0d6012296e99f42e5` | Same |
| `RDCUSERP.EXE` | 13566 | `a9ef83decbe767155e67d55d69cb22cf83738ad10ecf279333b0a2ed63a9a9d2` | Same |
| `RDCUTRDO.EXE` | 64546 | `160284bafd1d899f7622d26458a9eda3ce769ddac9c186d6720e6e6b5c8ab7eb` | Same |
| `RDCUTRFS.EXE` | 90988 | `1563885883e4b960e3bcd0ade6e1b4bdeb5b1044238f0bf2b054faadb152488d` | Same |
| `RDCUUNI.EXE` | 114796 | `8b98bd256329d29ad13b66e850501e8e7b5a984fa58d0dfce2119d2635e4a428` | Same |
| `RDCUWAPI.COM` | 4644 | `41494947bc0e97ff2b76a64579702460c935eaa2872cfdd3964d0e47ffaea649` | Same |
| `RDCUXFER.EXE` | 24442 | `ba7421ad94aa58e28c27d37cdbaf43d9205c5d612576ca7bebf757cb96023956` | Same |
| `test/AUDTEST.EXE` | 39814 | `0aafbd038dfa6dc9c6e0cee0b811c4d5ba5f8424c201602c0b096b1fcd4d784d` | Same |
| `test/BNCHTEST.EXE` | 24724 | `8437ff3b614a86c68903910deb9fcf40424353bcc58a27fac944c91f8933fcce` | Same |
| `test/MIXTEST.EXE` | 50264 | `3fdc01b0f03b454e60b5c31ebb7d6524ea6ee7f4a2348d18ff72b8b3d1ec1169` | Same |
| `test/MKBTEST.EXE` | 49116 | `864b1713000159c4db7b3e6204d2ff9c6375e2653c8fcfe882360d551cd969a4` | Same |
| `test/RDCUBOOT.BIN` | 13508 | `9248ba840117baba4f7d0a58ddfa6e33b1d64c3d9d01358ace516905a37c2958` | Same |
| `test/RDCUBS.BIN` | 512 | `57cb123c0bbd1f110c98fa379284d9bd53c34a06c0fb1a106bec3d965ad522dd` | Same |
| `test/RDCUCORE.BIN` | 1052944 | `83921341f027ae9e99fab0b83f9bba0057c4ea3e25029da462c160dbcde63e5d` | Same |
| `test/RDCUDOSF.SYS` | 57392 | `c3a5b9a94a3f8b4b5af0fee686f69f48aa3ca5d251cd74ab57a9b2495f0c565b` | Same |
| `test/TOOLTEST.EXE` | 161396 / 161382 | `ff6093167f69b74373ffefa51a133fd86f602abc2cfebf3802b9b097ee52e030` | `4b0f4b4f80cb95fe68d4bb9c997257281e359eaca18f2836fe82a988316b0227` |
| `test/TREETEST.EXE` | 92086 | `5f1b1a1f03b2a247eb5690429db27f4e6d072a33cd576e2e60461618c3a103d0` | Same |

- The package identity in `RDCUDOS.SYS`, `test/RDCUDOSF.SYS`,
  `win/RDCUENH.386` and `win/RDCUW30.386` is the same in both builds at this
  commit, so there are no differing identity bytes to list.
  `scripts/rdcu-package.py` hashes both build scripts, and both builds ran
  with the final scripts.

- `test/TOOLTEST.EXE` embeds two absolute source paths through `__FILE__`
  in `CHECK`, from `tests/dostool/tooltest.c` and `tests/dostool/trvec.c`.
  Each path was seven bytes shorter on the Linux build path used. This test
  program is not shipped.

**Not read:** The Linux reading used NASM through interop and did not cover the
native Linux NASM build or the candidate target (`--target candidate` or the
candidate part of `--target all`, corresponding to `-Target candidate` or
`-Target all` on Windows).

## The DOS pool maximum after the serial bridges

Design record 0016, section 13.8, question 1180 set the maximum for that build
to `/POOL:7040` for the 8 MiB core window. The pool model passed 4,067,945
checks across 802 sizes. The split check found room for the modeled heap
and DMA allocations at the maximum, with 2,816 KiB of heap and 1,056 DMA
pages. The shell model passed 182 checks, including the API 0.9 transfer
reservation fallback at the maximum.

## The DOS pool maximum with cameras

The camera build used rdc-usb-core at `a4db21a3` and
rdc-usb-function-drivers at `36960afa`, which carries the video core's
host-set transfer limit. The 8 MiB core window leaves the following
room after the image, BSS, stack and paging tables.

| Image | File bytes | Bytes with BSS and stack | Pool ceiling, KB | Spare at 6720 KB |
|---|---:|---:|---:|---:|
| Release | 1305648 | 1487296 | 6720 | none |
| Test | 1307600 | 1489712 | 6720 | none |

The build sets `RDCU_POOL_MAX` to 6720 KB. At that setting the pool
split gives the heap 2688 KB and DMA 1008 pages. The split check found
room for the modeled startup allocations at every pool placement.

**The test image has its own most.** `RDCU_POOL_MAX` stays 6720 KB for the
release image. The test image, which nobody receives, no longer fits with
that at its size (its diagnostics make it larger), so its build holds
`/POOL:n` to 6656 KB (`RDCU_TEST_POOL_MOST` for `out/dos/test`'s two
drivers) and checks that image at 6656 KB; the size lines print each image
with its own number. Readings at `/POOL:6720` are made with the release
image. The test image's camera refusal line still names 6720, its core
being built with the release's figure.

At that reading, when both images were held to 6720 KB, the images were
counted in whole pages of 4 KB. The release image can grow
by 3,648 bytes and the test image by 1,232 before the pool ceiling falls
to 6716 KB and the build stops at its window check. The image must then
get smaller, or `RDCU_POOL_MAX` lower. An earlier test image of this
branch, 2,112 bytes larger, was stopped there. The camera listing's
tables of free runs were then cut by that much, to 128 heap runs and 504
page runs, half of the largest pool's 1,008 pages.

The camera planner previews a queue of 120 ms in at most 29 transfers and
the glue passes the same figures to the video core (`QueueMs`, `XferMax`).
The preview uses the core's transfer and packet counts and its frame
buffer sizes, and counts the controller core's own allocations for the
pipe (record 0036). The host fixture plans usb-uvc's five modes on the
splits of the default pool (1,536 KB of heap, 576 pages) and of the
largest, on EHCI and on xHCI, and checks each mode's least heap (camera
testing record). 160 x 120 and both 320 x 240 modes fit the default pool.
Motion-JPEG 640 x 480 fits the largest pool only. Isochronous YUY2
640 x 480 at 30 frames a second is refused in every pool, as its 76 ms
preview is short of the timing's 98. The fixtures exercise EHCI and xHCI
with grants below, at and above the timing threshold and verify that a
short grant reports both queue durations. They also check a short
buffered queue, the UHCI and OHCI grants the pinned cores give (512 and
328 packets), the bus's rate, which refuses the YUY2 modes at full speed,
and that the queue target, the xHCI grant and the admission's rule fit
together.

## The DOS pool maximum with UAS

The full build with rdc-usb-core at `4e47f1d4` stopped at the release
image's core-window check. The image occupied 1,180 KiB with its BSS,
stack and paging tables, leaving 7,012 KiB for the pool. A header
check of the existing release and test images found the same 7,012 KiB
ceiling for both. At that build's `/POOL:6976`, both left 36 KiB in the window
(record 0046, section 5, question 1147). The pool model passed 3,963,875
checks across 786 sizes. The split check found 2,788 KiB of heap and
1,047 DMA pages at the maximum. The shell model passed 203 checks,
including the upper clamp and the generic transfer reservation fallback.

## Not read

- A division by zero through the 32-bit helpers on the build host (it would end the test program): the helpers use the processor's `DIV`, and the 16-bit test reads the divide error on its interpreter only.
