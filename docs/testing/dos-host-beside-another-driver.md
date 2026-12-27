# Another DOS USB driver beside this one, read in QEMU

The guest cases that tested the WINUSB query were removed with the query
under the maintainers' amended D12 decision. The readings below are kept
as history. See design record 0008, section 11.

Design record 0008, section 10 (roadmap tasks 1.11 and 4.5; questions 121 to 128 and 563 to 566): the table of the controllers this driver leaves to another driver or to the BIOS, its answer to rdc-usb-core and to this host's own scans, the groups of an EHCI and its companions, WINUSB's list, and the line of an OS-owned semaphore set before the driver. **Every reading here is an emulator reading, in QEMU, each configuration read once on each system (single).** The table's cases were first read, before the shell's part was built, on a reading's own build of the image that is given the block the shell is to fill (the first four sections below); the shell's part (`/HC:` and `/NOHC:` read from `CONFIG.SYS`, WINUSB's own answer to INT 2Fh `D400h`, and `/NOMSC`'s EDD read) was then built and the same cases were read again on the release image (the last section before "Not read").

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/a3` at `80dbcd2` (`dev` at `315e9a7` merged in, which changes no file the images are built from). The images were built by the image steps of `scripts\build.ps1 -Target src` alone (the same compiles and link, not the whole build): `RDCUDOS.SYS` 31,248 bytes, `48aeda6e41d78d427023dac120af76503b1fb2812e1149b7ecb0f729e9eb328a`; `RDCUCORE.BIN` 223,920 bytes, `db4849875ba054ad97ccb1cf5f85ce6d5a7a06c710bd6801cc5d0ccf8ab1deb0` |
| The reading's own builds | `src/dos/rdcuusb.c` compiled again with `-DRDCU_TEST_HIDE` and a header forced in (`-fi=`) that defines the block's `RDCU_TEST_` macros, the image linked again; each `RDCUCORE.BIN` 224,224 bytes: WINUSB's answer listing `00:03.0` (AL `FFh`, BX `3357h`, magic `42433357h`, version `0120h`) `5f2f55124cb9fc07e785f4390992c60aed3acb1108127ef622ad9d911db2d8d9`; `/NOHC:00:1d.0` `a990f7db74081a1a60804a467edebf060fa92d22ea6dd3944142633b207b3801`; `/NOHC:00:1d.7` `ca1af74dbd6b2ce660cdfb2a198ebe5a3aaba3594a923a1fa074b8c074d15856`; `/HC:00:1d.1` `010e05ec69cc25c78b908e177543a6d44b4d2944d443d4d72b8c6d244e7b547e`; `/NOHC:00:1d.7,` (a list that cannot be read) `e4d739aa9763a9d469a21cae02fffaf7a18d61f2532551b2c5f0d452dc19c2ec`. `RDCUDOS.SYS` the build's |
| rdc-usb-core, rdc-usb-class-drivers | Commits `7b54ca02d135c7948bfaebc1867ae0c9457986a1` and `a049a7f3b3d92fc0c969ee62ad112ef460218515` (the pins), compiled unmodified |
| WINUSB 1.2 | `candidate/winusb` built by `scripts\build.ps1` with `WINUSB_SRC` at `931b07fed072d1234be0c9c70c0760d43a746722`: `WINUSB.SYS` `36fa0dfeaf31adc934c3c49af98c84fc199029fd2f0c396104be73b8e8557933`, `WINUCORE.BIN` `bfaedef39d6d707d8ba0f64cf12d8d44e701887b87a9088f6b465fd4d77b170a`, the hashes `dos-host-tablet.md` records |
| The DOS tool | `RDCUINFO.EXE` `f2939ed9a41c48dce97e367e3fd1367f2be0024a2f7937e697a2e74504ab7fe5` and `TOOLTEST.EXE` `61ac53a7895ba33666ecad4c555898f521be32b34a082d1fe0363ca5ab45c26f`, built from `dev`'s `src/dostools`, which this branch does not change |
| The checks | `hidemodel` 432 checks, 0 failures, and `poolmodel` 1,415,194 checks, 0 failures (Open Watcom 2, the command lines of `scripts\build.ps1`); thirteen altered copies of `rdcuos.c` (the groups dropped, WINUSB's list ignored, `/NOHC` per controller, `/HC` ignored, a list that cannot be read leaving nothing, any version of WINUSB's block read, the header type answered all ones, the line given to the core, the device and function not bounded, the note of both lists dropped, `/HC`'s reason before `/NOHC`'s, WINUSB's list not counted for the refusal of more controllers than the table holds, one past the table taken), each failing `hidemodel` as it must; the text check, 506 files; the settings check, 145 self-test cases |
| The test script | `tests/dos-host/toolmore.py --mode winusb` and `--mode group`, the driver's log and the tool's `/H` held to the patterns named below; the guest's disk a copy of the base image, the base only read |

QEMU 11.1.0 with its SeaBIOS, TCG. MS-DOS 6.22 and FreeDOS 1.4, as in `dos-host-tool.md`.

## The readings

Each row was read on MS-DOS 6.22 and on FreeDOS 1.4, `toolmore: 0 failures` on each but where the row says otherwise. Machine W is `toolmore.py`'s `winusb` machine (PIIX3's UHCI at `00:03.0` with a stick, a qemu-xhci at `00:04.0`, a second stick plugged into it during the reading); machine G is its `group` machine (ICH9's EHCI at `00:1d.7` with its UHCI companions at `00:1d.0` to `00:1d.2`, a stick on the EHCI, a qemu-xhci at `00:04.0` with a keyboard).

| Case (record 0008, section 7) | Machine, image, `CONFIG.SYS` | What was read |
|---|---|---|
| 1: WINUSB first with `/NOXHCI`, this driver after with `/NOUHCI` | W, the release image | Each its own: `/H` lists the UHCI "not taken" and the xHCI "served"; the stick on the xHCI written and stopped, WINUSB's stick on the UHCI listed and written; no line "left alone: /NOHC" or "left alone: WINUSB" in the log; `dos: setting RdcUsbStorageUseUas = 0 (the core's default)` |
| 3: this driver first with `/NOUHCI`, WINUSB after with `/NOXHCI` | W, the release image, `--winusb-after` | The same as case 1 |
| 2, by the table: WINUSB first with `/NOXHCI`, this driver after with no switch, given WINUSB's list | W, the build given WINUSB's answer listing `00:03.0` | `dos: WINUSB answers INT 2Fh D400h: its control block lists 1 controller(s)`, `dos: UHCI 00:03.0: left alone: WINUSB has it`, the same on the screen; `/H` lists the xHCI alone (a function left is not listed, record 0008, section 10.5); WINUSB's stick on the UHCI listed and written, the xHCI's stick written and stopped |
| 4: `/NOHC` on a companion alone | G, the build given `/NOHC:00:1d.0` | `dos: EHCI 00:1d.7 and its companions: kept together, /NOHC 00:1d.0 not obeyed`, `dos: 5 USB controller(s) found, 0 left alone`; `/H` lists all five served |
| 4: `/NOHC` on the EHCI | G, the build given `/NOHC:00:1d.7` | Each of the four left, `/NOHC`; `5 USB controller(s) found, 4 left alone`; `/H` lists the xHCI alone; the interrupt table: `dos: irq: xHCI 00:04.0: line 11 is also 00:1d.2's`, the xHCI polled since its line is shared with another PCI function (question 566) |
| 4: `/HC` on a companion | G, the build given `/HC:00:1d.1` | `dos: /HC 00:1d.1: taken with its EHCI 00:1d.7 and the group's companions`; `dos: xHCI 00:04.0: left alone: not named by /HC`; `/H` lists the EHCI and its three companions served and no xHCI; the interrupt table: `dos: irq: EHCI 00:1d.7: line 11 is also 00:04.0's` |
| A list that cannot be read (question 563) | G, the build given `/NOHC:00:1d.7,` | `dos: /NOHC: its list cannot be read (bb:dd.f,...): no USB controller is taken`, the same on the screen; each of the five left, `5 USB controller(s) found, 5 left alone`; `RDCUDOS: no USB controller started`, and the driver did not stay: the tool says `RDCUDOS.SYS is not loaded.` and exits with 1 for each of its four calls. Judged by the log's patterns; `toolmore.py`'s four exit-code checks of the mode, which want 0, failed as they must here (`toolmore: 4 failures` on each system, those four alone) |
| 7's line, at loading rather than after a restart: WINUSB first with `/NOXHCI`, this driver after with `/NOUHCI` | G, the release image | `dos: EHCI 00:1d.7: its OS-owned semaphore was set before this driver: another driver may have it`; this driver took the EHCI all the same, as question 123 decided, so both drivers drove it in this reading; its stick on the EHCI was given `G:`; `/H` lists the three UHCI "not taken" |

Earlier runs of two rows failed on the reading's own patterns, not on the driver: `--not-log left.alone` for `/NOHC` on a companion also matched `0 left alone`, and a pattern beginning with `/` was rewritten by the shell that started the script as a path; the rows above are the runs made again with `left.alone:` and `(?i)/NOHC`. Every row was then read once more, on both systems, on the images of `80dbcd2` above (an independent review's two findings applied: the refusal of more controllers than the table holds, and the walk of an EHCI's capabilities), with the same results.

## The shell's part, on the release image

Design record 0008, sections 9 and 10.5 to 10.8 (questions 575 to 577). The release image itself, with no reading's own build: `/HC:` and `/NOHC:` read from the `CONFIG.SYS` line into the block the image is handed, WINUSB's own answer to INT 2Fh `D400h` read by the shell, and, with `/NOMSC`, each BIOS disk's EDD 3.0 device path. Every reading is an emulator reading, in QEMU with its SeaBIOS, each case read once on MS-DOS 6.22 and once on FreeDOS 1.4 (single).

| Item | As read |
|---|---|
| This repository | Branch `wt/a3shell` at `9c609fc`. The images were built by the image steps alone (the same compiles and link, not the whole build): `RDCUDOS.SYS` 33,408 bytes, `8e360dcfdba741f8f4bb0888261a5e8f21900def9b2280d7dc1f114fff50ca44`; `RDCUCORE.BIN` 225,056 bytes, `b0fd53150e50a77c1ea203f1dd479d708224367b752eeaa793345ae707a59401`; `RDCUINFO.EXE` `f2939ed9a41c48dce97e367e3fd1367f2be0024a2f7937e697a2e74504ab7fe5` |
| WINUSB 1.2 | The same `WINUSB.SYS` and `WINUCORE.BIN` as above (`36fa0dfe...`, `bfaedef3...`) |
| The checks | `hidemodel` 526 checks, 0 failures; eight altered copies of `rdcuos.c`, each failing it as it must |
| The test script | `toolmore.py --mode winusb` and `--mode group`, the driver's log and the tool's `/H` held to the patterns below. The case of the first row ran on a second machine, every other case on the machine the work was done on (named "work machine" below), so no leg ran on both |

| Case | `CONFIG.SYS` line of this driver | Machine | What was read, on each system |
|---|---|---|---|
| WINUSB first with `/NOXHCI`, WINUSB's own answer | `/NOUHCI` | W, second machine | `dos: WINUSB answers INT 2Fh D400h: its control block lists 1 controller(s)`, `UHCI 00:03.0: left alone: WINUSB has it`; `/H` lists no UHCI; `toolmore: 0 failures` |
| The same | no switch | W, work machine | The same; `toolmore: 0 failures` |
| The same, `/HC` naming the controller WINUSB has | `/HC:00:03.0,00:04.0` | W, work machine | `/HC 00:03.0 not obeyed: WINUSB has it`, `UHCI 00:03.0: left alone: WINUSB has it`, no line "not named by /HC"; `/H` lists no UHCI; `toolmore: 0 failures` |
| WINUSB after this driver | `/NOUHCI` | W, work machine | No "left alone" line naming `/NOHC` or WINUSB and no "WINUSB answers" line (this driver was loaded first, so there was nothing to ask); `toolmore: 0 failures` |
| `/NOHC` on a companion alone | `/NOHC:00:1d.0` | G, work machine | All five controllers were served. See the group rerun below for the current output. `toolmore: 0 failures` |
| `/NOHC` on the EHCI | `/NOHC:00:1D.7` | G, work machine | The EHCI and its three companions were left by `/NOHC`. Only the xHCI was served. `toolmore: 0 failures` |
| `/HC` on a companion | `/hc:00:1d.1` | G, work machine | The EHCI and all three companions were served. The xHCI was left because `/HC` did not name it. `toolmore: 0 failures` |
| Two `/HC:` switches | `/HC:00:1d.7 /HC:00:04.0` | G, work machine | The two lists were joined (question 575) and all five controllers were served. `toolmore: 0 failures` |
| A list that cannot be read: a trailing comma | `/NOHC:00:1d.7,` | G, work machine | `/NOHC: its list cannot be read; no USB controller taken`; each of the five `left alone (/HC or /NOHC cannot be read)`; `5 USB controller(s) found, 5 left alone`; the driver did not stay |
| A list that cannot be read: 103 characters, past the block's 95 | `/NOHC:` and 13 times `00:09.0` joined by commas | G, work machine | The same |
| A list that cannot be read: a blank inside, other text after it | `/NOHC:00:04.0 ,00:1d.7` | G, work machine | The same |
| `/NOMSC` with SeaBIOS giving no EDD device path | `/NOMSC` | G, work machine | `/NOMSC: the BIOS names no USB disk's controller by EDD 3.0`; `dos: storage: /NOMSC: USB storage is not driven`; no "left alone:" line, so no controller was left on its account; the EHCI served; `toolmore: 0 failures` |

For the three rows where the list cannot be read, the driver does not stay, so the tool says it is not loaded and exits with 1 for each of its four calls (`H`, `ST`, `T`, `U`); `toolmore.py`'s four exit-code checks, which want 0, failed as they must: `toolmore: 4 failures` on each system, those four alone (the logs name them). Every other case read `toolmore: 0 failures` on both systems: 24 readings, 18 of them with `0 failures` and 6 with the four expected failures.

Logs kept with the work (not in the repository): the two second-machine legs `wu1-msdos622.txt` and `wu1-fd14.txt`, and the 22 local legs, each with the driver's `e9.log` and the rig's `result.json`.

## Group selection rerun on the release image

One local QEMU reading per case on MS-DOS 6.22 and FreeDOS 1.4, with the same
machine G and switches as above. The release driver and DOS tool were built
from `a02637fa`. The driver and tool sources used here are the same at
`78fe1194`. `RDCUDOS.SYS` SHA-256
`1c7b5672d0962ffdc55540affe48cfa83ab8769ff67504ea9a0a11f40ac9b733`,
`RDCUCORE.BIN` SHA-256
`73c5a7bbc4ef1f4e31ee835ad3ef807faefef7c595c7b6a67825430329a3d491`,
`RDCUTRDO.EXE` SHA-256
`9ef497f37334ee1fb6a3640e73326350e605c1abea6da734db116ec849321fc3`.

The log mirrors each refusal as `dos: screen: RDCUDOS: <type> at <PCI address>: left alone (<reason>)`.
The tool's `/H` lists all five PCI functions, with `served` or
`left by a switch (<reason>)` on each row. Each UHCI's registers line ends
with `companion of controller 5`, pointing to the EHCI's row. The
status's `Controllers` line counts running controllers. Each case checked
all five rows and their dispositions, all three companion links, the
status count, the exact set of log refusals, and exit code 0 for each of
the four tool calls.

| Switches | Controller refusals in the log | Status | MS-DOS 6.22 | FreeDOS 1.4 |
|---|---|---|---|---|
| `/NOHC:00:1d.0` | None. The EHCI and its companions were all served | `5 served, 0 not running` | 15 passed, 0 failed | 15 passed, 0 failed |
| `/NOHC:00:1D.7` | `left alone (/NOHC)` for the three UHCI functions at `00:1d.0` through `00:1d.2` and the EHCI at `00:1d.7`. The xHCI was served | `1 served, 0 not running` | 15 passed, 0 failed | 15 passed, 0 failed |
| `/hc:00:1d.1` | `dos: screen: RDCUDOS: xHCI at 00:04.0: left alone (not named by /HC)`. The EHCI and its companions were all served | `4 served, 0 not running` | 15 passed, 0 failed | 15 passed, 0 failed |
| `/HC:00:1d.7 /HC:00:04.0` | None. Both switches took effect and all five controllers were served | `5 served, 0 not running` | 15 passed, 0 failed | 15 passed, 0 failed |

## Not read

- `/NOMSC`'s EDD path with a BIOS that does name a controller: SeaBIOS names none, so only the fallback was read.
- Case 5 (mice on both drivers with CuteMouse), case 6's standard mode part and File Manager (its 386 enhanced mode part is read below), case 7 after a Ctrl+Alt+Del restart; section 7's machine readings (an Intel 7, 8 or 9 series board, a BIOS emulating a keyboard on a controller left).
- The refusal of more USB controllers than the table holds (32), and an EHCI whose first extended capability is not the legacy support's: QEMU's machines have neither; `hidemodel` alone covers the first, nothing the second.
- The Linux build's line for `hidemodel` (`scripts/build.sh`): not run here.

## `RDCU_FN_HCS` naming whose a controller is (record 0008, section 10.9)

The host tests for this step ran on branch `wt/dlane9` at `2d38acf`, built by `scripts\build.ps1 -Target src` with Open Watcom 2 and NASM, rdc-usb-core and rdc-usb-class-drivers at the pins (`7b54ca02d135c7948bfaebc1867ae0c9457986a1`, `a049a7f3b3d92fc0c969ee62ad112ef460218515`); the build passed (exit 0).

| Item | As read |
|---|---|
| The checks | `hidemodel` 548 checks (its `why_tests` among them), `apimodel` 234 (the version 0.5, `RDCU_FN_INFO`'s version word `0005h`, `why` at `+20`), `tooltest` 216 (`STATUS.TXT` with the controllers left and each reason, and three checks of `win_hcwhy`), `insttest` 406, `bnchtest` 68, each 0 failures; the build's other models and altered copies as before; `check-api.py` 232 names, 0 differences; `scripts/arrival/dosranges.py check` 0 failures, run beside the build against the dev checkout of rdc-usb-core |
| The images | `RDCUDOS.SYS` 33,456 bytes, `57fe8c7686d6d31089594cf498447635cd2133ca0aab9127384282124d69a7bc`; `RDCUCORE.BIN` 233,440 bytes, `4312617bf701781e18e9456342f5a265268776caa0645c1306ca1b4a6260b17f` |
| After `dev` was merged in | `wt/dlane9` at `459d90f` (`dev` at `92b0e69` merged in), the same build, exit 0: `hidemodel` 548, `apimodel` 234, `tooltest` 229 (with `dev`'s new checks of the call's status), `insttest` 431, `bnchtest` 68 checks, each 0 failures; `RDCUDOS.SYS` and `RDCUCORE.BIN` the same bytes and SHA-256 as above; `check-api.py` 232 names, 0 differences; `dosranges.py check` 0 failures, run beside the build as above |
| Before the fix of `apimodel.c` | The same build at `c57a0e7` stopped at `apimodel`: 234 checks, 1 failure, its check of `RDCU_FN_INFO`'s version word still asking `0004h`; `hidemodel` 548 checks, 0 failures |

The group rerun above reads `RDCU_FN_HCS`'s controller dispositions and
switch reasons through `/H`. This step's host tests did not call
`rdcu_api_hcs` itself, which reads the core's controllers and PCI space.
No altered copy of the new code was made.

## In Windows 3.x in 386 enhanced mode

Record 0010 has this as record 0008's case (roadmap task 7.6). Setup refuses
WINUSB (amended D12), so the `CONFIG.SYS` lines were written by hand. One run
each on Windows 3.1 and on Windows for Workgroups 3.11, over MS-DOS 6.22, in
QEMU 11.1.0 (`-machine pc`, `-cpu pentium`, 32 MB, TCG): an emulator reading.
Windows 3.0 was not tried.

Each driver had its own controller. WINUSB loaded first, with
`/USB /NOUHCI /D`, and had a qemu-xhci with a stick. `RDCUDOS.SYS` loaded
after it, with `/WINVXD:31 /NOXHCI`, and had a PIIX3 UHCI with a stick and a
mouse. The other driver was release 1.3 of WINUSB, kept outside this
repository: `USBWIN.SYS` SHA-256 `f5877c45...` and its enhanced mode driver
`USBWIN.386` `7501e288...`. This driver was a kit built at `07cf4fb7` with the
driver images of the sound bridge's `INT 2Fh D400h` change (`d23f5d8c`) laid
over it: `RDCUDOS.SYS` `4f27ce27...`, `RDCUENH.386` `57ff1f81...`,
`RDCUCORE.BIN` `1ffe0e33...`. Windows' mouse driver was `RDCUMOUS.DRV`. The
script is `tests/dos-host/winusbrun.py`.

One run went DOS, Windows, DOS, Windows, DOS. In every one of the five both
sticks had a drive letter, and a 200,000-byte file read from each was the
right one; each stick's file written in every phase was on it at the end, with
the right contents. In Windows the reads and writes were from a DOS session.
This driver's mouse was seen by a DOS program in the DOS phases and moved the
pointer in the two Windows phases. Windows ended both times, and both sticks
and the mouse worked in DOS afterwards. Both systems passed every verdict.
This driver's stick was `D:` before the first Windows session and `K:` after
it, and stayed `K:`.

The controls ran each driver alone on the same machine. The stick then left to
the BIOS was read wrongly inside Windows, and so it was with neither driver:
the BIOS's own USB disk code under Windows' paging. With `SMARTDRV.EXE
/DOUBLE_BUFFER` it was read rightly (Windows 3.1).

Script review: three rounds, each ending with open points. All of them were
fixed; the last two, that the pointer is checked on both axes and that the
contents of the written files are checked, are also in the script's self-test.
The script was then accepted without a further round, for that reason, and the
two runs with both drivers count for task 7.6.
