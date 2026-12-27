# The enhanced mode driver's second start (task 7.9-R)

Task 7.9 and its reading, task 7.9-R; design record 0010, section 3, reading E4
of its section 14, and its section 20.9; WINUSB's issue 13
(`docs/testing/winusb-issues.md`). It states what the reading settles and how it
is read; "Readings" holds what was read and what is still owed.

## What the reading settles

- Whether, at the second start of `WIN` in one DOS session, on Windows 3.1 and on
  Windows for Workgroups 3.11, the enhanced mode image's BSS still holds the first
  session's data when `Sys_Critical_Init` arrives: the count before the clear in
  the `RDCUVXD: Z` line. WINUSB's issue 13 reports that it does on Windows for
  Workgroups 3.11 in an emulator.
- That the clear removes all of it (the count after the clear is zero, and so is
  the count of dwords that are not zero) and that
  the second session runs as the first: the same Prepared or Declined result,
  Program Manager reached, Windows' exit back to DOS, and the DOS driver serving
  USB again after each exit.
- Whether the loader writes the initialized data from the file at each start
  (the fourth field of the `RDCUVXD: Z` line is 0). The rule of section 3 rests on
  it: a datum needed before the clear is kept in initialized data.
- Not settled here: live controller service in Windows, which stays closed under
  question 1127, and Windows 3.0, whose image declined when this was written (record 0010, section 22.7);
  the host checks of task 7.9 cover the rule for both images.

## How it will be read

- Images: both images built by `scripts/build-win386.py --poison` at the final
  build of the branch that carries the reading, outside `out`, paired with the
  normal DOS shell of the same build; the record names the build and the hashes
  of the files read.
- Guests: emulator readings, MS-DOS 6.22 with Windows 3.1 (32 MB, `/WINVXD:31`)
  and with Windows for Workgroups 3.11 (`/WINVXD:31`), port `E9h` on
  the emulator's debug console, UHCI with the USB keyboard at boot.
- In one DOS session: `WIN`, the exit, `WIN` again, the exit. The `E9h` log is to
  hold, in order: at the first start
  `RDCUVXD: Z 00000000 00000000 n 00000000 00000000`, at the first exit
  `RDCUVXD: F n`, and at the second start `RDCUVXD: Z b 00000000 n s 00000000`,
  where `n` is the BSS's dwords, `b` the pattern left from the first session, `s`
  the stale field and the last field the dwords that the clear did not make zero,
  which also counts one of which a part was left. Each value is eight hexadecimal
  digits.
- The clear, the fill and the counts take their bounds from the same two linked
  marks. That these are the first and the last dword of the whole BSS is not read
  in the guest: `scripts/build-win386.py` holds each linked image's map to it and
  refuses an image where anything of the BSS lies outside them.
- A control of the same two starts with the normal images, Program Manager
  reached each time.
- The rig: `tests/dos-host/enhancedrun.py --reading input-poison`, with
  `--driver` the normal DOS pair and `--vxd` the poison images. It starts `WIN`
  twice in one DOS session, uses the USB mouse and keyboard in each, and checks
  the lines above and their order. The value `b` is recorded and is no pass or
  failure. `--reading input-normal`, with `--vxd` the normal images, is the
  control.

## Readings

Emulator readings (QEMU, UHCI, MS-DOS 6.22, 32 MB), one run each, with
`--reading input-poison`; every one of the rig's 37 checks passed on each. The
images were from before the `Z` line's fifth field, so that a clear that left a
part of a dword would not have shown:

| Windows | Lines on port `E9h`, both starts |
|---|---|
| 3.1 | first `Z 00000000 00000000 0000327B 00000000`, `F 0000327B`; second `Z 0000322E 00000000 0000327B 00000000`, `F 0000327B` |
| for Workgroups 3.11 | the same lines |

So on both, the second start found `0000322Eh` of the `0000327Bh` dwords of BSS
still holding the pattern at `Sys_Critical_Init`, the clear left none, the one
initialized datum the probe watches was as the file has it (the last field 0),
Program Manager was reached twice and DOS served USB after each exit. In these
readings the loader did not clear the BSS, which is what WINUSB's issue 13
reports.

Images, built from rdc-usb-dos `263ee5dc` with rdc-usb-core `1703a411` and
rdc-usb-function-drivers `fe22b2bc`, SHA-256:

- `RDCUENH.386`: `8034cb9b6d25ed5ae035f60ab55f870221e48a79db3aa8f755ef960abb283d65`
- `RDCUDOS.SYS`: `64319771396360b1078455436323b92b00e715267732570f95a41434fd5113f1`
- `RDCUCORE.BIN`: `c23c590c16a0157bde90017b3d263d600158eee70575e116df041eb085a3d871`

Owed: the same with images that write the fifth field; the control with the normal images (`--reading input-normal`), which needs
images built without the diagnostic output, and a rerun at the final build of
the branch that carries task 7.9-R. No machine was read.
