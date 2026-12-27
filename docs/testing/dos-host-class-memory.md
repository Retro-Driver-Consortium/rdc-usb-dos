# The class memory's large blocks, the camera view and the sound test in a guest

What was read for question 1170 (design record 0036, section 11.6; roadmap
task 3.6-R), the DOS tool's `/C` and the sound test program where no such
device is there (records 0036, section 11.7, and 0035, section 13.6), and the
settings file's path (record 0035, section 13.8).

**Every reading is an emulator reading, in QEMU, single,** on MS-DOS 6.22 and
FreeDOS 1.4. None is of a real machine, a real drive, a camera or a sound
device.

## What was run

| | |
|---|---|
| The build | `scripts/build.ps1 -Target src` at `d51e6f0e`, exit 0; rdc-usb-core `9c407d0c`, rdc-usb-function-drivers `1c21f9df` |
| `RDCUDOS.SYS` | 52,096 bytes, SHA-256 `9f203370ab4e109430458f8714b8ccc10fd25ab7de8b79d649a4c153fe821690` |
| `RDCUCORE.BIN` | 938,816 bytes, `766677f97d0e0aa8e5a2517eaac4b975b8ab92fefe10c847380c8f832aa1e462` |
| `RDCUCD.SYS` | 966 bytes, `fc1c6059ff2a06c0812628b5f221babcf992cc71d0555a5466d35abb50ac16dc` |
| `RDCUTRDO.EXE` | 64,546 bytes, `717a5083dd2ad38989ae04beab64d6f7efbc0ae158956162b2b3e4253627565b` |
| `RDCUATST.EXE` | 47,174 bytes, `5b5f406f8dbb5c9e57954a98978a37a4f4163840864776d3515aacc77b211e9c` |

The rigs are those of the branch after that build. Up to these readings only
the rigs changed; no source of an output changed.

Since these readings two outputs changed, and neither is read here: the DOS
tool no longer prints a controller's port count where it is 0 (above, `0 ports`
was seen), and a class core's line now ends in the driver's log (record 0002,
the log's ring). Both were read with the build of the serial ports' step 2b
([record](dos-serial-integration.md)).

## The CD drive on every controller

`tests/dos-host/cdrun.py --scenario basic`, real mode, `usb-storage` CD: the
drive found at loading and given `D:`, the directory, a file typed, 8 MB
copied and compared by `FC /B` in the guest and on the host, the IOCTL and
audio calls' answers. These are the first CD readings on OHCI. Every check
held, 25 of 25 in each leg. The time is from the command typed to the prompt.

| Controller | MS-DOS 6.22 | FreeDOS 1.4 |
|---|---|---|
| UHCI | 25 of 25, 8 MB in 17.9 s | 25 of 25, 17.0 s |
| OHCI | 25 of 25, 9.7 s | 25 of 25, 8.5 s |
| EHCI | 25 of 25, 10.9 s | 25 of 25, 8.8 s |
| xHCI | 25 of 25, 8.8 s | 25 of 25, 8.2 s |

## The rest of the driver with the same build

| Reading | Where | Result |
|---|---|---|
| Storage, `hostrun.py --part 5` | MS-DOS 6.22 on EHCI; FreeDOS 1.4 with VCPI on xHCI | 52 of 52; 52 of 52 |
| The keyboard, `hostrun.py --part 6`, and the mouse with the driver's INT 33h, `--part 7` | MS-DOS 6.22 on UHCI; FreeDOS 1.4 on xHCI | 37 of 37 and 42 of 42 on each. Every key the rig typed was found in QEMU's capture of the USB keyboard, with what the screen showed; the rig was `hostrun.py` of branch `wt/dosab-ser2b` at `e6f4a85b`, which reads that capture (design record 0003). Read first with this branch's rig: every check that could run held, and the ten keyboard checks of each part could not run, the image logging no key |
| The DOS tool, `toolrun.py` | MS-DOS 6.22 on UHCI; FreeDOS 1.4 on xHCI | Every view and exit code; the second stick stopped, taken out and gone from the tree |
| The programming interface, `fnrun.py --calls` | MS-DOS 6.22 on UHCI | Every call |

## No camera, no sound device, and the settings file's path

`tests/dos-host/nodevrun.py`. `/C` and `RDCUATST` with no argument say that no
device is there and return 0. `/C` with a file returns 3, a wrong command line
1, and the sound test's commands that need a device 1. None left a file.
`RDCUATST LOG` shows the driver's log, with the settings file's line in it.

The path `RDCU_FN_AUD_VOLS` gives, asked with another directory current:

| `DEVICE=` line | Where | The path given |
|---|---|---|
| `RDCU\RDCUDOS.SYS` | MS-DOS 6.22 on UHCI; FreeDOS 1.4 on xHCI | `C:\RDCU\RDCUSND.VOL` |
| `RDCUDOS.SYS` | MS-DOS 6.22 on OHCI; FreeDOS 1.4 on EHCI | `C:\RDCUSND.VOL` |

## What the first runs showed

Each first failure was the rig's, and the rig was put right before the leg was
run again: the CD harness did not give its guest an option the shared class
reads; the program that makes one call did not write its last line; the EHCI
machine was given a companion that QEMU's `usb-ehci` does not take; and the
rigs of the tool and of the interface still expected what an earlier image
showed (a hub listed on every controller, port counts, log lines ended by CR
and LF, no camera view). With the image on the host contract the xHCI core
alone lists a hub, and no controller gives a port count (record 0002, section
4.47).

One fault of the driver was seen, older than this build: a line of a class
core has no end in the log, so the next line follows it on the same row, and
lines that come before another ends it can be left out.

## What was not read

A class block of 64 KB or more taken from whole pages: these readings hold
that the CD and storage paths work with the change, and the host models hold
the page path. A camera or a sound device. Ctrl+Break and a critical error
during a capture (record 0036, section 11.7). The audio calls on a real
drive. A real machine.
