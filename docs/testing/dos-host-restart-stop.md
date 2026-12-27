# The stop at a restart, read in QEMU

Design record 0019 (roadmap tasks 1.3 and 3.4; questions 45, 271 and 540 to 544): at Ctrl+Alt+Del in the BIOS's keyboard intercept and at INT 19h the driver makes the APM hook's stop before the BIOS acts (every present disk's cache flushed, the controllers stopped, released and handed back to the BIOS), then keeps its gate closed; after a Ctrl+Alt+Del that no restart follows it opens the gate 18 ticks later with the start owed; at INT 19h it puts back the vectors it hooked where they still point at it. **Every reading here is an emulator reading, in QEMU, each configuration read once (single);** none was taken on a machine. QEMU has no firmware that owns a controller (record 0002, section 4.35): the hand-back is read as the core's call and its outcome, not as a firmware taking a controller back.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/next2` at `0963b7b` (on `dev` at `78adb79`), the shell assembled by the build's own command (`nasm -f bin -Isrc\dos\ -Isrc\include\ -DRDCU_CONTRACT=0x00000006`), no warning: `RDCUDOS.SYS` 32,128 bytes, SHA-256 `2e047c679c5177f6dba6fbee4a894ca3af0bbc2c141b5f92ac1f523f26cd7223`; the same command on `dev` gives `dev`'s build log's `RDCUDOS.SYS` (31,248 bytes, `a3b5b3f21f86ff3d6519d39ea39f5d79f57fcccb17c7557873b58a5979a7e347`), the measure below. `RDCUCORE.BIN` is not changed by the branch: `dev`'s, 216,608 bytes, `8129f58f5eee50c2c2761950db453bccc707c01e9a2257e2cf69c87b65980836`, and the test build's, 217,168 bytes, `94dfa630f45c9ac420b84fbc0f9c3b82d2f3b3b21fe88ad9e9052a9cda27b0a5` (read on OHCI), as `dev`'s whole build at its pins wrote them. No whole build was run on the branch |
| rdc-usb-core, rdc-usb-class-drivers | The pins of `src/dos/core.commit` and `class.commit`, `96f64d3fe05ebcd14e28a1d77524efbb0cb77072` and `7aa690d10280caf6faa0d4a047a6e8c4454550ea` |
| The checks | `scripts/check-text.py`, `check-settings.py`, `check-lists.py --check` and `--lint`, `scripts/arrival/dosranges.py check` (0 failures, the two edits of `rdcudos.asm`'s hooks updated) and `arrival.py check` (0 differences); `tests/dos-host/shellvec.py`, the shell's A20, INT 13h return and processor test on its interpreter, 19,808 checks and 0 failures, its 28 altered copies each refused; `scripts/check-api.py` 215 names, 0 differences. No C file changed, so no model test was run again |
| The test script | `tests/dos-host/rstrun.py` (apmrun.py's run with `RTCSTOP.COM` of `rtcstop.asm` and QEMU's trace event `scsi_req_parsed`), at `8020bf5`, `1361062` and `b83ce5e` (below), each run on a qcow2 overlay over its base image, deleted after the run |

QEMU 11.1.0 (https://gitlab.com/qemu-project/qemu, commit `e470268ff4`) with its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium -m 32`. The base images of `docs/testing/winusb-1.2-baseline.md`, MS-DOS 6.22 and FreeDOS 1.4, HIMEM or HIMEMX alone, `CONFIG.SYS` and the start file of `hostrun.py`'s `config_sys` and `autoexec`. A USB keyboard at boot and a 64 MB stick plugged in at the prompt; each command typed on the USB keyboard (the image's count of key events in the log), or, with `--ps2`, on the PS/2 keyboard.

## How it was read

`rstrun.py`, one run a configuration, in this order: the boot and the stick plugged in, a file written to it and read back; `RTCSTOP K` (INT 15h `AX=4F53h`, carry set, Ctrl and Alt down in the BIOS's flags for the call: a Ctrl+Alt+Del the intercept sees and that no restart follows), the log read 30 s, then the stick written and read again and the keyboard typed at; a 64 KB file written to the stick and at once Ctrl+Alt+Del (QMP's `send-key`), the next loading awaited, the stick written and read; last `RTCSTOP B` (INT 19h), the log read 15 s later, DOS's prompt awaited 240 s, QEMU ended at 300 s where it did not come. Every file written was read back on the host from the stick's image and the overlay and compared. For each stop: its lines in the log in their order (the hook's line, the image's stop asked, the flush, the controllers to be stopped, the hand-back, the gate closed), and QEMU's count of SYNCHRONIZE CACHE commands at the stick before and after.

The runs of the first table were made with the script at `1361062`, its final check, but those marked * (ICH9 and `qemu-xhci` on both systems), made at `8020bf5`, whose order check also asked for the registers after the stop; their order was read again from the lines each run kept (`rstrun.py --recheck`), and every stop of them is in that order.

## The readings

Typed on the USB keyboard but where said; `RDCUCORE.BIN` the test build's on OHCI.

| System | Controller | Checks | The hand-back at each stop | SYNCHRONIZE CACHE, one a stop | DOS's prompt after INT 19h |
|---|---|---|---|---|---|
| MS-DOS 6.22 | `piix3-usb-uhci` | 49 of 49 | `nothing owed to the firmware` | 0 to 1, 1 to 2, 2 to 3 | not within 240 s |
| MS-DOS 6.22 | `pci-ohci` | 49 of 49 | `nothing owed to the firmware` | the same | not within 240 s |
| MS-DOS 6.22 | `usb-ehci` | 49 of 49 | `relinquished, the firmware asked for no SMI` | the same | not within 240 s |
| MS-DOS 6.22 | ICH9's EHCI and three UHCI * | 49 of 49 | each UHCI `nothing owed`, the EHCI `relinquished` | the same | not within 240 s |
| MS-DOS 6.22 | `qemu-xhci` * | 49 of 49 (48 by the check of `8020bf5`, below) | `no USB Legacy Support capability` | the same | not within 240 s |
| MS-DOS 6.22 | `usb-ehci`, typed on the PS/2 keyboard | 38 of 38 | `relinquished` | the same | not within 240 s |
| MS-DOS 6.22 | `usb-ehci`, `STACKS=0,0` | 59 of 59 | `relinquished` | the same | yes; the stick written and read after it |
| FreeDOS 1.4 | `piix3-usb-uhci` | 49 of 49 | `nothing owed` | the same | not within 240 s |
| FreeDOS 1.4 | `pci-ohci` | 49 of 49 | `nothing owed` | the same | not within 240 s |
| FreeDOS 1.4 | `usb-ehci` | 49 of 49 | `relinquished` | the same | not within 240 s |
| FreeDOS 1.4 | ICH9's EHCI and three UHCI * | 49 of 49 | each UHCI `nothing owed`, the EHCI `relinquished` | the same | not within 240 s |
| FreeDOS 1.4 | `qemu-xhci` * | 49 of 49 | `no USB Legacy Support capability` | the same | not within 240 s |
| FreeDOS 1.4 | `qemu-xhci`, typed on the PS/2 keyboard | 38 of 38 | `no USB Legacy Support capability` | the same | not within 240 s |

What every run showed (each once):

- **Ctrl+Alt+Del no restart followed** (`RTCSTOP K`): the hook's line, the stop asked, `slot 0: the device flushed its cache` and `before the stop: 1 disk(s) flushed, 0 not, 0 passed over at the bound`, the controllers stopped, the hand-back made in 0 or 1 ms, `shell: restart: stopped; the gate closed`; then `none followed in 18 ticks: the gate open, the start owed` and the image's start, no second loading; the stick written and read and the keyboard typed at after it. The shell's stop took 5 to 83 calls into the image and 0 or 1 BIOS ticks in these runs.
- **Ctrl+Alt+Del** (typed on the USB keyboard, or on the PS/2 keyboard in the two `--ps2` runs, where the image counted no key event in the whole run): the same lines up to the gate's closing, then the next loading; the 64 KB file written just before it on the stick's image, equal. 3 to 151 calls, 0 or 1 tick.
- **INT 19h**: the same lines up to the gate's closing, then a line for each vector. Put back: INT 16h, 28h, 13h, 33h, 15h and the second INT 13h hook on both systems; on FreeDOS INT 2Fh and 19h as well. Left, another program's handler on them: INT 74h, 09h and 08h on both (MS-DOS's stacks at `07F2` or `07EA`; FreeDOS's handlers at `0070`), INT 2Fh and 19h on MS-DOS. The start INT 19h made did not reach DOS's prompt but in the run with `STACKS=0,0`, where every vector but INT 2Fh and 19h was put back.
- **What the image wrote after the hand-back**: the image marks itself stopped once the hand-back is made, and the shell, answered, closed the gate before the worker had written the registers after the stop and its last line in some stops. In the runs at `1361062` (`image_after_lines`): after `RTCSTOP K` both lines in every run; at Ctrl+Alt+Del both, but neither on FreeDOS's `qemu-xhci` typed on the PS/2 keyboard; at INT 19h the registers in every run and the last line only on `piix3-usb-uhci`. The runs at `8020bf5` kept the last line only (`image_stop_line`): there after `RTCSTOP K`, not at Ctrl+Alt+Del or INT 19h.
- **The next loading after INT 19h** (`STACKS=0,0`, the one start that reached the prompt): the EHCI found halted, as the stop left it (`command 00080000`, `configured 0`, its legacy support `00000001`), where the first loading had found SeaBIOS running it (`command 00080031`, `configured 1`): the same values as the registers the log recorded after the stop, so that this controller kept the stop's state across INT 19h (inferred from these registers alone).

## The measure: INT 19h without this branch

`rstrun.py --only-int19` (the boot, then `RTCSTOP B` alone), each once:

| System | The driver | DOS's prompt after INT 19h |
|---|---|---|
| MS-DOS 6.22 | not loaded | yes |
| MS-DOS 6.22 | `dev`'s (`RDCUDOS.SYS` 31,248 bytes, `a3b5b3f2...`, its INT 19h hooked with `/RTC` only), `STACKS=0,0` | not within 240 s |
| FreeDOS 1.4 | not loaded | not within 240 s |

So on MS-DOS 6.22 the start INT 19h makes reaches DOS without the driver and with the driver when its vectors but INT 2Fh and 19h (another handler on each) are put back, and does not with `dev`'s driver, which puts none back; with MS-DOS's stacks on, whose handlers on INT 08h, 09h and 74h chain to the driver's, it does not. That those handlers are why is inferred from the vectors' values, not traced. On FreeDOS 1.4 the start INT 19h makes did not reach the prompt even without the driver, so the readings there show the stop and the vectors only.

## Again after `dev` was merged

`dev` merged into the branch at `0c861fe` brought the pins to rdc-usb-core `7b54ca02d135c7948bfaebc1867ae0c9457986a1` (contract 0.7) and rdc-usb-class-drivers `a049a7f3b3d92fc0c969ee62ad112ef460218515`, and, under `src/dos`, only the two pin files. The shell assembled again by the same command with `-DRDCU_CONTRACT=0x00000007`: `RDCUDOS.SYS` 32,128 bytes, `63412d91e5719dad88edfc4265d81afc6e533a263a962fa18ad6f7716717013b`; `RDCUCORE.BIN` `dev`'s at those pins, as its whole build wrote it, 218,992 bytes, `10eee650ca830f4e7fae6f377b8c7ff19ce1695b39419999e768ffb3b0fdee51`, and the test build's, 219,536 bytes, `27b1e7169f133b378ae16e09d959d0533cb7dc9c99033c72f5b06c9fe4faa947`; `shellvec.py` again 19,808 checks, 0 failures. `rstrun.py` at `1361062`, each run once:

| System | Controller | Checks | The hand-back | SYNCHRONIZE CACHE | DOS's prompt after INT 19h |
|---|---|---|---|---|---|
| MS-DOS 6.22 | `usb-ehci` | 49 of 49 | `relinquished` | one a stop | not within 240 s |
| MS-DOS 6.22 | `qemu-xhci` | 49 of 49 | `no USB Legacy Support capability` | one a stop | not within 240 s |
| MS-DOS 6.22 | `usb-ehci`, `STACKS=0,0` | 59 of 59 | `relinquished` | one a stop | yes; the stick written and read after it |
| FreeDOS 1.4 | `usb-ehci` | 49 of 49 | `relinquished` | one a stop | not within 240 s |
| FreeDOS 1.4 | `qemu-xhci` | 49 of 49 | `no USB Legacy Support capability` | one a stop | not within 240 s |
| FreeDOS 1.4 | `pci-ohci` | 49 of 49 | `nothing owed` | one a stop | not within 240 s |

The vectors put back and left at INT 19h, and the stop's lines, as in the readings above.

## INT 19h within a Ctrl+Alt+Del's 18 ticks, on the final build

At `b83ce5e` (after `dev`'s merge), an INT 19h that comes while the gate is closed for a Ctrl+Alt+Del closes it for good with no second stop (design record 0019, section 2). The shell assembled as above with `-DRDCU_CONTRACT=0x00000007`: `RDCUDOS.SYS` 32,224 bytes, `6206fff96ccd0580f42db82c8285c19e11b11e6470af744de8d7cc7347e2abfa`; `RDCUCORE.BIN` as in the section before; `shellvec.py` 19,808 checks, 0 failures; `dosranges.py check` 0 failures. `rstrun.py` at `b83ce5e`, each run once:

| System | Run | Checks | As read |
|---|---|---|---|
| MS-DOS 6.22 | `usb-ehci`, `--k-then-b` (`KB.BAT`: `RTCSTOP K`, then at once `RTCSTOP B`) | 5 of 5 | one stop, for the Ctrl+Alt+Del, the hand-back made in 1 ms; then `INT 19h after the stop: the gate closed for good` and the vectors' lines; no `none followed` line and no start of the image before the next loading; DOS's prompt not within 240 s |
| FreeDOS 1.4 | `usb-ehci`, `--k-then-b` | 5 of 5 | the same |
| MS-DOS 6.22 | `usb-ehci`, `STACKS=0,0` | 59 of 59 | as in the first table; DOS's prompt after INT 19h, the stick written and read after it |
| MS-DOS 6.22 | `usb-ehci` | 49 of 49 | as in the first table |
| FreeDOS 1.4 | `qemu-xhci` | 49 of 49 | as in the first table |

After `dev`'s next merge, whose `apmrun.py` reads two more options and a list in its check, `rstrun.py` sets them; read once more on MS-DOS 6.22 with `usb-ehci` on the same build, 49 of 49 checks.

## A restart in a resume event's stop (question 544)

Branch `wt/q544` on `dev` at `3e60cd5`: the restart's stop asked as `RDCU_TA_STOPRS` (design record 0019, section 2, "A restart during a resume event's stop"), the image changed in `rdcuusb.c` and `rdcutest.h`, at `295c3d5`; `8ab84d8` changes only documents and the check of `rstrun.py --resume-restart` (below). Built from `295c3d5`'s sources at the pins above (contract 0.7) by the commands of `scripts\build.ps1 -Target src` for the shell and the two images alone, no warning (the compiler's `-wx -we`): `RDCUDOS.SYS` 32,240 bytes, `b585de9e4cfc5c6ab3d9d06736db8667e343cd00943107efc34801f71bc60153`; `RDCUCORE.BIN` 219,936 bytes, `41372476e55e657334d7584d00920f9398ab4ebfd20870a1bde71c6036412e44`; the test build's 220,496 bytes, `9b7c5bc58674226184f2ccb76e8a7124e2142c9ca605ae3ecc6a059886617653`. The same commands on `dev` at `3e60cd5` give the hashes of the section before (`RDCUDOS.SYS` `6206fff9...`, `RDCUCORE.BIN` `10eee650...`, the test build's `27b1e716...`), so they make what the whole build makes there. No whole build was run on the branch. The reading's builds of the shell, the same command with `-DRDCU_TEST_RSTNH=1` and `=2`: 32,416 bytes, `0c6c742a106f06e6225f1d5facbaec367007f3360c5dc64580f6612c104a9b81`, and 32,400 bytes, `bc293949842e40a64d21300ecedd543f9ec39f482fb4d0ac0cd0a4ffe1e1315f`, each with the branch's `RDCUCORE.BIN`.

The host checks on the branch: `shellvec.py` 19,808 checks, 0 failures, its 28 altered copies each refused; `check-api.py` 215 names, 0 differences; `check-text.py`, `check-settings.py`, `check-lists.py --check` and `--lint` OK (0 findings); `dosranges.py check` 0 failures and `arrival.py check` 0 differences. No model test builds `rdcuusb.c`, so none was run.

The readings were taken on a second machine with the same QEMU (11.1.0, commit `e470268ff4`) and the same base images (SHA-256 `1fb2d50e...` for MS-DOS 6.22, `4aabb08c...` for FreeDOS 1.4, equal to this page's), each run on a qcow2 overlay deleted after it, each configuration once (single).

**The readings of the first table again, with the changed image** (`rstrun.py` at `295c3d5`, typed on the USB keyboard):

| System | Controller | Checks | The hand-back at each stop | SYNCHRONIZE CACHE | DOS's prompt after INT 19h |
|---|---|---|---|---|---|
| MS-DOS 6.22 | `usb-ehci` | 49 of 49 | `relinquished, the firmware asked for no SMI` | one a stop (0 to 1, 1 to 2, 2 to 3) | not within 240 s |
| MS-DOS 6.22 | `qemu-xhci` | 49 of 49 | `no USB Legacy Support capability` | the same | not within 240 s |
| FreeDOS 1.4 | `usb-ehci` | 49 of 49 | `relinquished` | the same | not within 240 s |
| FreeDOS 1.4 | `qemu-xhci` | 49 of 49 | `no USB Legacy Support capability` | the same | not within 240 s |

**A restart in the stop of a resume event no stop of the driver's came before** (`rstrun.py --resume-restart`, `APMFAKE.SYS` loaded before the driver, `APMCALL R`; case 2 at `295c3d5`, case 1 at `8ab84d8`):

| System | Controller | Case | Checks | What the restart's stop found | The hand-back | Stick's SYNCHRONIZE CACHE |
|---|---|---|---|---|---|---|
| MS-DOS 6.22 | `usb-ehci` | 1 | 27 of 27 | `no hand-back asked 1, start asked 0, owed 0, stopped with none 0` | `the BIOS hand-back made in 1 ms (0)`, `relinquished` | 2 |
| MS-DOS 6.22 | `usb-ehci` | 2 | 27 of 27 | `no hand-back asked 0, start asked 0, owed 0, stopped with none 1` | `the BIOS hand-back made after the stop, for the restart, in 1 ms (0)`, `relinquished` | 1 |
| MS-DOS 6.22 | `qemu-xhci` | 1 | 27 of 27 | as case 1 above | `made in 1 ms (0)`, `no USB Legacy Support capability` | 2 |
| MS-DOS 6.22 | `qemu-xhci` | 2 | 27 of 27 | as case 2 above | `made after the stop, for the restart, in 0 ms (0)`, `no USB Legacy Support capability` | 1 |
| FreeDOS 1.4 | `usb-ehci` | 1 | 27 of 27 | as case 1 above | `made in 0 ms (0)`, `relinquished` | 2 |
| FreeDOS 1.4 | `usb-ehci` | 2 | 27 of 27 | as case 2 above | `made after the stop, for the restart, in 0 ms (0)`, `relinquished` | 1 |
| FreeDOS 1.4 | `qemu-xhci` | 1 | 27 of 27 | as case 1 above | `made in 0 ms (0)`, `no USB Legacy Support capability` | 2 |
| FreeDOS 1.4 | `qemu-xhci` | 2 | 27 of 27 | as case 2 above | `made after the stop, for the restart, in 0 ms (0)`, `no USB Legacy Support capability` | 1 |

What every run showed (each once): the resume event's line (`no stop of this driver before it`), `the stop asked`, the test's line, the restart's line, `a restart's stop: the BIOS hand-back owed`, the hand-back, `shell: restart: stopped; the gate closed`, `none followed in 18 ticks: the gate open, the start owed` and the image's start, in that order; no `start follows at once` line between the test's line and the gate's closing; no second loading; the stick written and read after it.

- **Case 1** (the stop asked, not made): the restart's stop is the resume event's stop itself, made with the hand-back. Its flush ended within the stop's first call, before the test's line, in some runs, and after that line in others: in the first round after it on both systems' `usb-ehci` and before it on both systems' `qemu-xhci`, whose runs the first form of the check failed (26 of 27, it asked for the flush after the test's line; the logs show the hand-back made as above); `8ab84d8` drops that order from the check, and all four case 1 runs were read again with it, the flush before the test's line in three of them (all but FreeDOS's `usb-ehci`). The table gives the second round. After the gate opened, the owed start was made and the resume event's own stop and start followed: a second stop, with `no BIOS hand-back: the start follows at once`, and a second flush, hence two SYNCHRONIZE CACHE; the shell's line for that stop gave 88,393 to 103,756 calls and 28 to 30 ticks, the calls refused while the gate was closed counted in it.
- **Case 2** (the stop made with no hand-back, `start follows at once`, before the test's line): the hand-back made alone, no second flush or stop (one SYNCHRONIZE CACHE); the resume event's start, refused while the gate was closed, made once it opened.

### Again after `dev` was merged

`dev` at `d779c23` merged into the branch (`fc3c06b`). The pins stay rdc-usb-core `7b54ca0` and rdc-usb-class-drivers `a049a7f`. The shell and the two images built again by the same commands (no whole build), from the merged sources: `RDCUDOS.SYS` 32,240 bytes, `b585de9e...`; `RDCUCORE.BIN` 224,864 bytes, `243e7ab8...`; the test build's 225,376 bytes, `138032cc...`. The shell builds with `-DRDCU_TEST_RSTNH=1` and `=2` are unchanged by the merge (`0c6c742a...`, `bc293949...`). The same commands on `dev` at `d779c23` give `RDCUCORE.BIN` 223,920 bytes, `db484987...`, the figure `dev`'s own test record gives.

The host checks on the merged branch: `shellvec.py` 19,808 checks, 0 failures, its 28 altered copies each refused; `check-api.py` 215 names, 0 differences; `check-text.py`, `check-settings.py`, `check-lists.py --check` and `--lint` OK (0 findings); `dosranges.py check` 0 failures; `arrival.py check` 0 differences.

The readings, on the second machine with the same QEMU and base images, `rstrun.py` at `fc3c06b`, each configuration once (single), typed on the USB keyboard:

| System | Controller | Run | Checks |
|---|---|---|---|
| MS-DOS 6.22 | `usb-ehci` | the first table's reading | 49 of 49 |
| MS-DOS 6.22 | `qemu-xhci` | the first table's reading | 49 of 49 |
| FreeDOS 1.4 | `usb-ehci` | the first table's reading | 49 of 49 |
| FreeDOS 1.4 | `qemu-xhci` | the first table's reading | 48 of 49, then 49 of 49 on a second run |
| both systems, both controllers | | `--resume-restart`, cases 1 and 2 (8 runs) | 27 of 27 each |

The one failure, FreeDOS 1.4 with `qemu-xhci`: the check "flushed, stopped, handed back, the gate closed, in that order" failed at the Ctrl+Alt+Del. The log has the core's line `BIOS hand-back: no USB Legacy Support capability` for that stop and not the image's line `the BIOS hand-back made in n ms` before the gate closed and the restart; the other stops of the same run, and all three of the second run, have both lines. That the line was written but not yet drained from the log's buffer when the restart came is inferred, not read; it is the same as the case in "What the image wrote after the hand-back" above, and the order check is made on what reached the log. The second run of that configuration, on the merged build, was 49 of 49 with both lines at each of the three stops (once, not a count of how often the first outcome occurs).

## The gate's answer, a start owed, and exact counts (questions 590 to 592)

Branch `wt/rstfix` on `dev` at `3ad1fe5` (where `RDCU_TA_STOPRS` is 10): `rdcu_timed` asks the gate and enters the image with interrupts off throughout, the caller's flags put back on every return (question 590); `rdcu_rst_stop` drops a start owed as it closes the gate (question 591); the reading's build `RDCU_TEST_RSTNH=3` and the exact counts of `rstrun.py --resume-restart` (question 592). Design record 0019, section 2, "The gate's answer and a start owed". `dev` at `70a673a` merged in later (`89265c7`) changes nothing under `src/dos`, `src/common` or `src/include`, so the builds and readings below stand for it.

**Builds.** By the commands of `scripts\build.ps1 -Target src` for the shell and the two images alone (no whole build), at the pins rdc-usb-core `7b54ca0` and rdc-usb-class-drivers `a049a7f`, no warning (the compiler's `-wx -we`). From the branch at `8249c09`: `RDCUDOS.SYS` 32,256 bytes, `d3b0ff3609786cc3464317156714e970b78a5afa876b7dae2784ca1d01e42fac`; with `-DRDCU_TEST_RSTNH=1`, `=2` and `=3`: 32,432 bytes `faefb461...`, 32,416 bytes `46deb4ea...`, 32,496 bytes `6d80717b...`. From `dev` at `3ad1fe5`, the baseline: `RDCUDOS.SYS` 32,240 bytes, `4e656da05b33cbc5ace1dcb1e641009137905eb62b791bad6c40d3e8ad3bb056`; with `=1` and `=2`: 32,416 bytes `43c99a69...`, 32,400 bytes `537d9825...`. `RDCUCORE.BIN` is the same from both, 229,136 bytes, `c856885cbdde5010290a20e8622ee4eba171b13528cb243ec8511410a9e90932` (the test build's 229,680 bytes, `9f3ad7c4...`): the branch does not change the image. An altered copy, the branch with question 591's one line taken out of `rdcu_rst_stop`, built with `=3`: 32,480 bytes, `ca0b9375...`.

**Host checks.** `shellvec.py` 19,808 checks, 0 failures, its 28 altered copies each refused (it does not run `rdcu_timed`); `check-text.py` 515 files, `check-settings.py` and `check-lists.py` (with `--lint`, 0 findings) OK.

**Readings**, on the second machine (QEMU 11.1.0, the same base images as above), `rstrun.py` at `8249c09`, each configuration once (single), typed on the USB keyboard:

| Build | System | Controller | The first table's reading | `--resume-restart` case 1 | case 2 | case 3 |
|---|---|---|---|---|---|---|
| `dev` at `3ad1fe5` | MS-DOS 6.22 | `usb-ehci` | 49 of 49 | 32 of 32 | 32 of 32 | (none in that build) |
| `dev` at `3ad1fe5` | MS-DOS 6.22 | `qemu-xhci` | 49 of 49 | 32 of 32 | 32 of 32 | |
| `dev` at `3ad1fe5` | FreeDOS 1.4 | `usb-ehci` | 49 of 49 | 32 of 32 | 32 of 32 | |
| `dev` at `3ad1fe5` | FreeDOS 1.4 | `qemu-xhci` | 49 of 49 | 32 of 32 | 32 of 32 | |
| the branch | MS-DOS 6.22 | `usb-ehci` | 49 of 49 | 32 of 32 | 32 of 32 | 33 of 33 |
| the branch | MS-DOS 6.22 | `qemu-xhci` | 49 of 49 | 32 of 32 | 32 of 32 | 33 of 33 |
| the branch | FreeDOS 1.4 | `usb-ehci` | 49 of 49 | 32 of 32 | 32 of 32 | 33 of 33 |
| the branch | FreeDOS 1.4 | `qemu-xhci` | 49 of 49 | 29 of 32, see below | 32 of 32 | 33 of 33 |
| the altered copy | MS-DOS 6.22 | `usb-ehci` | | | | 28 of 33 |

- **Case 3 on the branch** (all four): the resume event's stop made with `no BIOS hand-back: the start follows at once`, `the start not asked: the image refused 8 calls`, the test's line, the restart's line, `a restart's stop: the BIOS hand-back owed, no start to follow (no hand-back asked 0, start asked 0, owed 0, stopped with none 1)`, `a restart after a stop made with no BIOS hand-back`, `the BIOS hand-back made after the stop, for the restart, in 1 ms (0)`, the shell's stop in 2 calls and 0 ticks, the gate closed and opened 18 ticks later, then `the start asked` and `start 1`; one flush and one SYNCHRONIZE CACHE in all.
- **The altered copy, case 3:** the restart's stop's first call made the owed start (`the start asked`, then `a restart's stop: ... (no hand-back asked 0, start asked 1, owed 0, stopped with none 0)` and `start 1`), then a second flush and shutdown and the hand-back in that stop (`the BIOS hand-back made in 0 ms (0)`, `stop 2`), the shell's stop in 7,699 calls and 11 ticks, and two SYNCHRONIZE CACHE: the start and second stop question 591 removes. It failed 5 checks: the order, no start before the gate's opening, the counts before the image's next start, the restart's stop finding no start asked, and the SYNCHRONIZE CACHE count.
- **The one failure on the branch, FreeDOS 1.4 with `qemu-xhci`, case 1:** the resume event's stop was made, with no hand-back, within the stop's first call (its `the start follows at once` line before the test's line), so the restart's stop took the path of case 2: the hand-back alone after it (`the BIOS hand-back made after the stop, for the restart, in 0 ms (0)`). That line, and the core's `BIOS hand-back: no USB Legacy Support capability`, came in the log after the shell's `none followed in 18 ticks` line; the image's lines reach the log only as its calls drain them, and none is made while the gate is closed (inferred from the code, not read otherwise). The check of that form asked for the in-stop hand-back of case 1 and counted the hand-back up to the shell's opening line, and failed three checks (the order, one hand-back before the opening, the counts after it). `2cc98a5` changes the check: the hand-back is counted, not ordered, in either form for case 1, and the image's lines are split at the image's own first `the start asked` after the gate's closing; no start, asked or made, may come before the shell's opening line. The run was not taken again.

**The checks of `2cc98a5` again with no guest** (`rstrun.py --recheck-resume`; `resume_checks` holds 8 checks for cases 1 and 2 and 9 for case 3, a run adding three more): on the 20 resume-restart runs above, 8 of 8 or 9 of 9 each, the FreeDOS 1.4 `qemu-xhci` case 1 run included; the altered copy 4 of 9, the same five checks failing; and on the run folders kept from 16 of the resume-restart runs of the sections before (two of each system, controller and case, `RDCU_TA_STOPRS` 9 on the image before the controller interrupt's stage 4), 8 of 8 each. Altered copies of four of those run folders (MS-DOS 6.22 with `usb-ehci` and FreeDOS 1.4 with `qemu-xhci`, cases 1 and 2, one run each), seven each: a second flush line before the gate's closing, a `the start asked` line before it, a start line before it, a start line between the closing and the opening, a second hand-back line before the opening, a flush line after the opening, and one SYNCHRONIZE CACHE more; each of the 28 copies fails, the two start lines by two checks each, every other copy by one.

Question 590 is not visible in a guest: no reading can place a restart between the gate's answer and the image's call on demand. It is read from the code; the readings above take `rdcu_timed` from the timer, the requests, the stops and the starts, with an owed start made after the gate's opening, on both systems, all with a time stamp counter (QEMU's `-cpu pentium`); its path without a counter was not read.

## Not read

- A machine; a firmware that serves USB through SMM and takes a controller back (QEMU models none).
- A restart the driver cannot see (port `64h`, `CF9h`, `92h`, a jump to `FFFF:0000`), and a Ctrl+Alt+Del made by a program that reads the keyboard before the BIOS; a hook on INT 15h's chain that takes the key (`RTCSTOP K` stands in for it).
- A Ctrl+Alt+Del typed while a resume event's stop is being made: the readings above make it from the reading's build of the shell. A restart after the resume event's start was asked and before it was made, and the hand-back alone given up at its 3,000 ms bound: no run met them.
- A restart while a start is owed (`ho_owed` set, after Windows' exit or a start refused eight times): until question 591, from the code, `rdcu_timed` made that start before the restart's first stop call, so the controllers started and were stopped again, and the shell's check of the gate and the entry into the image were not atomic (interrupts enabled between them) until question 590; no run met either. Both are changed on `wt/rstfix` (the section above): the owed start read there by the reading's build case 3; the gate's atomicity not visible in a guest.
- The stop not answered within its ticks at a restart (`shell: restart: the stop not answered in time`): no run met it.
- The driver loaded high, under a memory manager in V86 mode, and with `/RTC`.
