# RDCU_FN_LOGX, the log's combined export (design record 0007, section 16)

`src/dos/rdculgx.c` (the image's ring given to rdc-usb-core's text ring, each line put once, `RDCU_FN_LOG` and `RDCU_FN_LOGX` answered from it), `RDCU_FN_LOGX`'s bounds in `src/common/rdcuapi.c`, and the DOS tool's `/X` (`src/dostools/rdculxf.c`). Read on the build host alone; not read yet in a guest.

The core read: rdc-usb-core at `e83c301f1f6c9d9a67bf50791630c83a7eea4b4f` (`src/dos/core.commit`), its `src/common/usblogx.c` and `usblogw.c` in their seam form.

## Host tests, built with GCC

Each built by GCC in the build host's WSL (`-m32`) while iterating; the build below built them with Open Watcom 2:

- `tests/dos-host/lgxmodel.c` with `rdculgx.c` and the core's two units (`-std=c89 -Wall`): 21 checks, 0 failures.
- `tests/dos-host/apimodel.c` with `rdcuapi.c`: 310 checks, 0 failures, its `RDCU_FN_LOGX` cases and the version 0.8's among them.
- `tests/dostool/tooltest.c` with the tool's files and `rdculxf.c`, against `tests/dostool/expected`: 252 checks, 0 failures, the group LOGX's text the file `LOGX.TXT`, which this run wrote and which was read before it was kept.

## Altered copies

Eleven altered copies of `src/dos/rdculgx.c`, each built with `lgxmodel.c` and the core's units by GCC (`-std=c89 -fsanitize=address`) and run; the unaltered copy passed (21 checks, 0 failures) and every altered copy failed:

| Altered | Failed by |
|---|---|
| the CR before an LF kept | 7 failures |
| the ring never given to `RdcuLogSetup` | 13 failures |
| a long line cut at 254 characters | 1 failure |
| the line not begun again after its LF | the address checker (a write past the gathering buffer) |
| `RDCU_FN_LOG` read as the newest bytes | 1 failure |
| the cursor named as the notes' | 3 failures |
| the cursor's next its epoch | 2 failures |
| the mode not given to the core | 4 failures |
| a refused ask answered as a failure | 2 failures |
| the bytes written not given back | 3 failures |
| the header-only answer refused | 1 failure |

A twelfth, the cursor passed in every mode, was dropped: the core passes a cursor over in modes 0 and 2, so it answers as the unaltered copy does.

## The checks

- `scripts/check-api.py`: 410 names, 0 differences.
- `scripts/arrival/dosranges.py check`: 20 files, 541 ranges, 878 edits, 0 failures; 52 files written new, the four of this record among them.
- `scripts/check-text.py`, `scripts/check-lists.py` and `scripts/gather-fragments.py check`: OK.

## The build

`scripts/build.ps1 -Target src` with Open Watcom 2, on the build host, against rdc-usb-core at the pin and rdc-usb-class-drivers at `13729576` (the pin before `dev` was merged into the branch): exit 0. It began at `bf1c9fef`; `5726b6ac`, the review's fixes (the tool's formatter, `lgxmodel.c`'s two count words, `RDCU_LOGX_F_HEADER_ONLY`), was committed while it ran and before it reached the image, its host tests and the tool, which it built from the files as `5726b6ac` has them; a build from the start at `5726b6ac` was not run. Its lines:

- `apimodel: 310 checks, 0 failures`; `lgxmodel: 21 checks, 0 failures` (Open Watcom 2, `-wx -we`); the DOS tool's host test and its 16-bit build `TOOLTEST.EXE` against `tests/dostool/expected`, `LOGX.TXT` among its texts.
- `check-api: 410 names, 0 differences`.
- `RDCUCORE.BIN`: 526,224 bytes, 675,200 with its BSS and stack; the default pool and `RDCU_POOL_MAX` 3392 KB fit (the test image 526,944 and 675,920).
- `RDCUTRDO.EXE`: 55,782 bytes, within the tool's budget of 65,536.
- Each import check: 0 failures.

After it, `dev` was merged into the branch with no conflict; `check-api.py`, `dosranges.py check`, `check-text.py`, `check-lists.py` and `gather-fragments.py check` were run again on the merge, each OK, and the build was not run again.

## Not run

- The build after the merge of `dev`.
- In a guest: `RDCUTRDO /X` and `/L` on MS-DOS and FreeDOS over the xHCI or EHCI controller. These readings wait for the release's final round of guest readings.
