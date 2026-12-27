# The DOS programs' call status from AX

Design record 0012, section 5; design record 0020, B3 and W10; roadmap question 698. **Host-only; not visible in a guest.** Not read yet in a guest, and no reading is planned: the driver answers `RDCU_E_BUSY` only to a call made while it is inside another call, a DOS device request or an INT 13h transfer (`src/dos/rdcucall.inc`, `.busy`), and `RDCUINFO.EXE` and `RDCUBNCH.EXE` call from the prompt, where none is in progress. That the driver gives its busy answer in `AX` from interrupt handlers is already read in QEMU by `NEST13.COM` (`dos-host-edges.md`, "Calls into the driver from interrupt handlers"), which this change does not touch. No machine was read.

## What was wrong

Both programs read a call's status from the request block after filling it with zeros (`rdcuinfo.c`, `call_api`, and `rdcubnch.c`, `call_api`, each `return req.status;`), as WINUSB 1.2's `wininfo.c` and `dskbench.c` do. The driver's busy answer is `RDCU_E_BUSY` in `AX` alone with the block not written, so a busy answer read as `RDCU_E_OK` and was not tried again; `/E` could then print "Device n can be removed safely." while the driver had not stopped the device (`rdcuinfo.c`, `RDCU_FN_USBEJECT`). Inferred from the code; not seen in a run.

## The host test

`tests/dostool/tooltest.c`, group CALL: `src/dostools/rdcucall.c`'s `rc_call` against a driver modelled on `.busy` (busy answers in `AX` alone, the block not written; any other answer in the block and in `AX`), 13 checks: an answer at once; busy three times then done; busy twice then no such device; busy until the last of the 18 tries after the first, then done; busy at every try (`RDCU_E_BUSY` after 19 calls and 18 waits, the block's status still 0); `RDCU_E_AWAY` not tried again; each try's block filled again over an earlier answer's bytes.

- **Under WSL gcc (`-m32`), while iterating:** `tooltest: 220 checks, 0 failures`; the same test of dev's files, without the group, 207 checks, 0 failures.
- **An altered copy:** `rdcucall.c` with the status read from the block (`intr(q, ctx); st = q->status;`), under WSL gcc: `tooltest: 220 checks, 6 failures`, all six in the group's busy cases (the status of busy twice then no such device and of busy at every try, and the count of calls in four cases). The log is in the task's scratch folder, not tracked.

## The build

The whole build, `scripts\build.ps1 -Target src`, of this change's first commit, `8d2b2ed74be9231f176858aa202c5a1db9ddd9e4`, with rdc-usb-core at `7b54ca02d135c7948bfaebc1867ae0c9457986a1` and rdc-usb-class-drivers at `a049a7f3b3d92fc0c969ee62ad112ef460218515`, exit 0, on the second build machine: `tooltest: 226 checks, 0 failures`; `bnchtest: 68 checks, 0 failures`; `insttest: 406 checks, 0 failures`; every other model test and altered copy as the build runs them, 0 failures (`tscalter` 14 altered copies, `kqalter` 12, `fsalter` 83, `bmalter` 56, `rwalter` 9, `shellvec` 28, each failing as it must). `RDCUINFO.EXE` 49638 bytes, `1b1a00700cd2d9ec4a2d01690648b93b6ec338708b8260143fad4ecc5b1c530e`; `test\TOOLTEST.EXE` 150724 bytes, `bb41d42cf5a0df904f41422de6c6655089afdaaa12dad3985a92234eb291df3e`; `RDCUBNCH.EXE` 22728 bytes, `dc167396c83a67c3da8cdd953e2485642087198aef0b7c333140edbd5a90f8d7`; `RDCUDOS.SYS` 33456 bytes, `a2901720a2c92d5dec4ba034ee04f4268c50107c3e3ff5df2fed406970cbc939` (not changed by this change). `TOOLTEST.EXE` was not run in a guest. The branch's later commits (this record, and dev merged in, which changed documents and `scripts/check-imports.py` only) were not built again.

`dosranges.py check` (run against the local checkout of rdc-usb-core, whose WINUSB mirror the build machine lacks): 0 failures, `rdcuinfo.c` and `rdcubnch.c` 0 differences each, `rdcucall.c` and `rdcucall.h` written new; `dosranges.py make` of the two files gives them byte for byte. Text check and lists check: OK.

**Not read:** either program in a guest; a machine.
