# The adapter moved from function drivers

Design record 0040. The source baseline is rdc-usb-function-drivers at
`b721f7e6`; the DOS baseline is `688d700c` and the core pin is `84efca24`.
The final function-driver pin is `b0a6d004`, its independence from
rdc-usb-core (its record 0051), with its dev merged. The adapter-move
runs used `fcddf163`.
These are build-host checks on Windows, with no guest reading.

## Builds and suites

MSVC 6.0 and Open Watcom 2 each built the two moved suites afresh, with
one altered copy at a time and the default 120-second timeout. Each
baseline built with zero warnings.

| Suite | Checks passed on each compiler | Altered copies caught on each compiler |
|---|---:|---:|
| `test-ctadapt.ps1` | 414 | 66 of 66 |
| `test-ctglue.ps1` | 181 | 32 of 32 |

The Windows Open Watcom kit was used; the initially named kit contained
Linux executables. The compiler flags are those of the suite scripts and,
for the core images, the exact flags of `scripts/build.ps1`.

The selected DOS host steps were built and run before and after the move,
with the original build commands and separate output directories. No
whole DOS build was run. Both sides gave the same results:

| Host test | Result on each side |
|---|---|
| `hidhostmodel` | 39 checks, zero failures |
| `ctmodel` | 319 checks, zero failures |
| `ctlink` | 53 checks, zero failures |
| `ctpipes` | 57 checks, zero failures |
| `ctpalter` | Four altered copies caught |

`audsize.py --alters` passes with 25 audio and three MIDI core modules:
98,438 bytes of code, 18,109 bytes of data and 18,806 bytes of BSS, total
135,353 bytes. Its three invalid-link self-checks and four altered
measurements are refused. Its lists now give both cores the contract
includes, exclude their WDM host glues, and pass W202 for the audio
header's static feedback helpers as the function-driver tests do.
Altered measurements are compared with the unaltered measurement of the
same run, so a newer core's module count cannot catch every alteration
without testing its effect. The old recorded snapshot and numbers stay.

The storage glue header also compiles by itself over its sole include,
`rdcuclcb.h`, with the core-image flags and no warnings.

## Object and image comparison

Both the release and test `RDCUCORE.BIN` were compiled and linked on each
side. The selected build skips the other host suites; the linker was
invoked from the response file's directory because its response-file
parser refused a bare drive-qualified argument. Link options and object
order were unchanged. Each image's contract header and padded length
were checked by the build's own lines.

All 155 object listings were compared, ignoring only the `Module:` source
path line. Of the fourteen specifically selected objects (the requested
units and the test storage variant), twelve listings are identical;
`rdcumssl` has only the BSS ordering below and `rdcuapid` has only its
20-byte function-driver commit constant changed. The broader comparison
adds one other difference, `rdcucdl`'s BSS ordering. No instruction or
other initialized data differs in the object listings.

| Object | Symbols | BSS offsets before | BSS offsets after |
|---|---|---|---|
| `rdcumssl` | `FreezeMs`, `QueueHead`, `SlArrivalCount` | `416C`, `4170`, `4174` | `4174`, `416C`, `4170` |
| `rdcucdl` | `said`, `hist`, `drv` | `20`, `40`, `A0` | `40`, `60`, `20` |

These are compiler allocation differences after the storage header's
declarations were removed. Each segment's size is unchanged. In each raw
image exactly 49 bytes differ: 20 bytes of the function-driver pin and
29 bytes in references to these six variables, including array-field
offsets. Every changed reference was checked against the corresponding
old and new address. The release images are each 822,880 bytes; the test
images are each 823,616 bytes. The images are not byte-identical.

The host executables `hidhostmodel`, `ctmodel` and `ctpipes` are identical
after clearing only PE TimeDateStamp and CheckSum. `ctlink` then has only
11 changed bytes, each in a reference to the three reordered storage
variables. All four host programs were run successfully on both sides.

## Other checks

- Thirteen moved source and test files match their origin, with checkout
  line endings normalized and the two explicit storage glue includes
  removed for comparison. The moved declaration block is exact;
  `altpar.ps1` is unchanged and the existing test-cache helper matches.
- The two suite scripts, `build.ps1` and `altpar.ps1` parse without errors.
- `check-types.py`: four self-tests pass, and the two contract headers
  agree after comments and whitespace are normalized.
- Text, lists, switches, API, kits, settings and fragment checks pass.
  The import check reads twelve existing candidate modules with zero
  failures; its 24 self-test cases pass. Those modules were not rebuilt.

The temporary-folder checks used a local wrapper requesting ordinary
folder permissions; the sandbox refused access inside Python's private
mode folders. Existing checks' internal Git directory arguments were
translated to subprocess working directories, without changing the
tracked checks. An optional shell syntax check could not start because
its runtime's shared-memory mapping was refused by the sandbox.

The final function-driver comparison, run in that repository, was:

```
git diff fcddf163 b0a6d00466df83201af2cb9d6764ef8acffdcc10 -- src/basic/storage src/basic/hid src/basic/cdrom src/include src/common
```

Of these five folders, only `src/basic/storage` differs: 27 files,
7,210 insertions and 35 deletions. Most changes add boot-disk support
and change WDM front ends and upper sides that the DOS image does not
compile. The compiled slot layer `rdcumssl.c` also adds
`UsbScsiSlotUnit`, declared in `rdcumssc.h`; it returns a present slot's
unit or NULL for an invalid or absent slot. The final-pin comparison
below measures this change. No reference worktree was changed.

## Core pin at contract 0.25

Record 0040 moves the core pin from `84efca24` to `768da719`, contract
0.25 (rdc-usb-core's record 0073). The DOS host and both adapter models
zero the whole `RDCU_START`, give its current `sizeof` and explicitly
leave `Firmware` 0. The host model checks that field with the other
start fields. These are build-host readings, with no guest reading.

Both MSVC 6.0 and Open Watcom 2 rebuilt the adapter suite: 414 checks
passed and 66 of 66 altered copies were caught on each. Both rebuilt
the glue suite: 181 checks passed and 32 of 32 altered copies were
caught on each. Each baseline had zero build warnings. The suites'
default 120-second bound caught five adapter copies (one on MSVC,
four on Open Watcom) and seven glue copies (three on MSVC, four on
Open Watcom); the other catches ended before the bound.

The selected Open Watcom host steps used the build's commands against
the new core and the function-driver checkout at `8facf192`. Its
consumed folders at that reading differed from `fcddf163` only in
documentation and a header comment. The later final-pin differences
from `fcddf163` are listed above.

| Host test | Checks passed | Altered copies caught |
|---|---:|---:|
| `hidhostmodel` | 39 | - |
| `ctmodel` and `ctalter` | 319 | 157 of 157 |
| `ctlink` | 53 | - |
| `ctpipes` and `ctpalter` | 57 | 4 of 4 |
| `cdmodel` | 124 | - |
| `ejmodel` | 56 | - |

Both release and test `RDCUCORE.BIN` compiled and linked with the build's
exact commands. The build's header and padding checks passed: both
headers carry contract 0.25 at +44, and their padded lengths are
826,048 and 826,784 bytes respectively. Each contains the new core pin
once. Of 154 object listings compared with the prior adapter-move
build, 128 are identical and 26 differ, ignoring the source path line;
the former core's discovery object is no longer built. This is a core
update, with no claim of identical code or images.

The type check passed its four self-tests and found the contract types
equal. Text (845 files, 28 self-tests), lists (69 ticked tasks), API
(410 names, zero differences), switches (49 switches of nine programs,
39 self-tests) and fragments (four fragments of two shared lists)
passed. No whole DOS build was run, no other worktree was changed,
and no commit was made.

## Final pins

A fresh build-host run used core `768da719` and function drivers
`b0a6d00466df83201af2cb9d6764ef8acffdcc10`. Both reference checkouts
were clean at those commits at the start and end. The type check passed
four self-tests and found the contract types equal.

MSVC 6.0 and Open Watcom 2 each passed 414 adapter checks and caught
66 of 66 altered copies, then passed 181 glue checks and caught 32 of
32 altered copies. All four baselines had zero build warnings. The
120-second bound caught one adapter copy on MSVC, four on Open Watcom,
and four glue copies on Open Watcom. Compiler runs and altered copies
ran one at a time.

The selected host steps passed with zero failures: `hidhostmodel` 39
checks, `ctmodel` 319, `ctlink` 53, `ctpipes` 57, `cdmodel` 124 and
`ejmodel` 56. `ctalter` caught 157 of 157 copies and `ctpalter` four of
four. With the MIDI include folder supplied to audio compilation,
`audsize.py --alters` measured 26 audio and four MIDI modules:
113,661 bytes of code, 18,585 bytes of data and 18,806 bytes of BSS,
total 151,052 bytes. All three invalid-link self-checks and all four
altered measurements were refused. This retained measurement-harness
fix is needed by the composite audio/MIDI function table's
`rdcumden.h` include; no driver source fix was needed.

Release and test `RDCUCORE.BIN` compiled and linked using the build's
exact commands. Both contract words at +44 are `00000019` (0.25);
the padded lengths are 826,080 and 826,816 bytes. Each contains each
requested pin exactly once; neither map names a C runtime library.
Against the preserved prior final-pin build, 149 of 154 object listings
are identical after ignoring only the source path line. The five
others are `rdcuapid`, `rdcucdl`, `rdcustor` and `rdcustot` (BSS order)
and `rdcumssl` (the new accessor and BSS order). No image identity is
claimed. These are build-host checks, with no guest reading, whole DOS
build or commit.
