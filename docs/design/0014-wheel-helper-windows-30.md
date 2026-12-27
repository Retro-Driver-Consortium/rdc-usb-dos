# 0014: The wheel helper's autoscroll on Windows 3.0

**Status: proposed, built.** Roadmap task 6.3. It carries the one patch design record 0013 calls small (its T1). It has no question: nothing a user sees changes but that Windows 3.0 goes on.

**Rests on:** record 0006 (the helper); record 0013, T1; the Windows 3.1 kit's description of `SetWindowPos` and of `WS_EX_TOPMOST`, which are new in 3.1; the behaviour WINUSB 1.4-pre's `src/win/winwheel.c` states (SHA-256 in record 0013, section 8). Written from those; none of its text is taken.

## 1. The change

**The fault.** Autoscroll (the wheel clicked over a window that scrolls, on by default) puts a small window under the held cursor. `mark_show` makes it with `WS_EX_TOPMOST` and, each time autoscroll starts, gives `HWND_TOPMOST`, which is -1, to `SetWindowPos`. Windows 3.0 has neither; it takes -1 for a window's handle. The first time nothing shows; after some times Windows 3.0 stops answering (section 2). WINUSB 1.4-pre's comment says it ends in an Unrecoverable Application Error; here it was read as a stop, in real and in standard mode.

**The change.** `src/wintools/rdcuwver.h`, written new: `rdcu_has_topmost(ver)`, 1 for the low word of `GetVersion` at 3.10 or later, with no Windows header so that the host test builds it. `rdcuwhl.c` asks it once, in `WinMain`, and where it is 0 makes the window without `WS_EX_TOPMOST` and puts it at `HWND_TOP`. Four edits of the range map with their reason (after `winwheel.c`'s lines 14 and 453, at lines 202 and 205) and one added line of the insert after 35. `GETVERSION` is already in the import list (the start code's).

**Not changed:** Windows 3.1 and later, which take the path they took; the mouse driver; the DOS driver.

## 2. How it is tested

- **Host test** `tests/wintools/wvertest.c`: nine versions, 3.0 and 3.10 among them; with the limit altered to 3.9 one fails. It is built by hand until the build scripts, which another branch changes, run it beside the other host tests.
- **Emulator readings** (`docs/testing/dos-host-win3-autoscroll.md`), `tests/dos-host/whlrun.py`: `readrun.py`'s scenario `win3`, then autoscroll started and ended four times, and a fifth time with the mouse moved. The build before as the measure.
- The settings, text, import and range checks.
