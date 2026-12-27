# A stick's cache flushed before the controllers stop, read in QEMU

Readings for roadmap task 3.4, the part design record 0002, section 4.28 builds: question 201's option (a), every present disk's cache flushed by SYNCHRONIZE CACHE at the head of the stop made before an APM suspend and at Windows' start in 386 enhanced mode (questions 270 and 271 decided under the maintainers' standing instruction, an independent review checking it and agreeing). **Every reading here is an emulator reading, in QEMU, each configuration read once (single);** none was taken on a machine. No roadmap task is ticked by it.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-flush` at `55d5938` (section 4.28 with each disk's bound check and the controllers' marks during a fence, `dev` merged in at `3fc0329`), by `scripts\build.ps1 -Target src`, no warning: `RDCUDOS.SYS` 30,560 bytes, SHA-256 `8f4c94ffded454121084eb5433a6d345cc1c167fb9cea899f5b8efa0dc1e4562` (the shell is not changed by section 4.28; its size is `dev`'s); `RDCUCORE.BIN` 171,500 bytes, `90393ad857dade418096618f9b121f7f695cae18ec3a06e43c6b084f214e6038`; the test build's `RDCUCORE.BIN` (`out\dos\test`) 171,600 bytes, `e205eee2afbd6ef1474ae209a5fc84873c0771eed325c333aa0f90d267b08852`. The same four runs were first read at `342410b`, before the bound check and the merge, with the same results (every check met, one SYNCHRONIZE CACHE a stop) |
| rdc-usb-core, rdc-usb-class-drivers | Commits `1fbca9085b74d03bff78d8cff3590734262b19fe` and `a5592e746c0df2c2f4a9fc32241936e695b29d18` (the pins of `src/dos/core.commit` and `class.commit`), clones checked out at those commits, compiled unmodified |
| The checks | `blkmodel` 56 checks (its flush case among them), `ejmodel` 23 (its flush cases among them: a slow first disk, then a second passed over with no command), `apimodel` 74, `pitmodel` 900,819, `rtcmodel` 1,480,645, `irqmodel` 252, `keymodel` 146, `poolmodel` 1,415,194, the arithmetic helpers' 102,236 and 9,136, the installer's 212, each 0 failures; the import check 2 binaries, 0 failures, its self-tests as expected; the text check; `scripts/arrival/dosranges.py check` 0 failures and its self-test; `scripts/arrival/arrival.py check` 0 differences and its self-test |
| The test script | `tests/dos-host/readrun.py --scenario stor --variant flush`, with `APMCALL.COM` (`apmcall.asm`) and `WINSIM.COM` (`winsim.asm`) assembled into the guest; each run on a qcow2 overlay over its base image, deleted when the reading was written down |

QEMU 11.1.0 (https://gitlab.com/qemu-project/qemu, commit e470268ff4), its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium -m 32`, four runs at a time, QEMU's trace event `scsi_req_parsed` written to the run's trace file. The base images: MS-DOS 6.22 and FreeDOS 1.4 as in `docs/testing/dos-host-storage-leftovers.md`. The XMS driver alone. The stick is QEMU's `usb-storage` on a 32 MB image with one FAT16 partition, plugged in after loading.

## What was read

Each run: the stick plugged in at the prompt and given a letter; 1 KB and 64 KB written to it and the 64 KB compared by `FC /B`; then `APMCALL S` (INT 15h `5307h`, all devices, suspend: SeaBIOS's APM answers and suspends nothing), the driver's lines and QEMU's count of SYNCHRONIZE CACHE (`command 53`) read, the 64 KB compared again; then `WINSIM` (INT 2Fh `1605h` for 386 enhanced mode, `1606h` 55 ticks later), read the same way; then the stick's image read on the host, QEMU still running.

| DOS | Controller | Checks | APM suspend | Windows' broadcasts | On the host |
|---|---|---|---|---|---|
| MS-DOS 6.22 | `piix3-usb-uhci` | 23 of 23 | flushed, then stopped in 10 ms, started again in 5 ms; SYNCHRONIZE CACHE 0 to 1 | flushed, stopped in 12 ms, started in 5 ms; 1 to 2 | both files equal |
| MS-DOS 6.22 | `usb-ehci` | 23 of 23 | stopped in 48 ms, started in 5 ms; 0 to 1 | stopped in 23 ms, started in 5 ms; 1 to 2 | both equal |
| FreeDOS 1.4 | `qemu-xhci` | 23 of 23 | stopped in 11 ms, started in 222 ms; 0 to 1 | stopped in 2 ms, started in 231 ms; 1 to 2 | both equal |
| FreeDOS 1.4 | `pci-ohci` (the test build) | 23 of 23 | stopped in 18 ms, started in 2 ms; 0 to 1 | stopped in 11 ms, started in 2 ms; 1 to 2 | both equal |

The driver's lines at each stop, in this order, in every run (MS-DOS 6.22 on UHCI shown):

```
dos: blk: slot 0: the device flushed its cache
dos: blk: before the stop: 1 disk(s) flushed, 0 not, 0 passed over at the bound
usbnt: dos: apm: the controllers to be stopped
usbnt: dos: apm: stop 1: the controllers stopped in 10 ms (UsbShutdown 0)
usbnt: dos: apm: start 1: 1 controller(s) started again in 5 ms; heap 87568 bytes in use, DMA pages 10
```

- **The stick's cache is flushed before each stop, once a stop, while the controller still runs:** the flush line comes before "the controllers to be stopped", and QEMU's device received one SYNCHRONIZE CACHE for each, where it had received none before the first (the block layer writes through and sent none of its own). The storage figures count it (`flushes 2 (failed 0, passed over 0)` after the two stops). No fence came, so no controller was marked.
- **The stop and the start are otherwise as before:** the stick goes at the stop and comes again after the start, its letter given again, and the 64 KB file compares equal after each start.

## Not read

- A device that does not answer SYNCHRONIZE CACHE, or answers it slowly enough to bring the stop's fence (question 270), with the controllers then marked failed for the rest of the flush and the mark taken off before the stop; a flush that fails. QEMU's sticks answer at once. The paths are those of the storage core's `UsbScsiSync` and of section 4.15's bound; the per-disk bound check is `ejmodel`'s, the pass over the disks `blkmodel`'s.
- A suspend the driver did not see (`530Bh` with no stop of its own), which makes the same stop, flush first; Windows itself started (only its two broadcasts were made); MS-DOS 7.1; two sticks.
- A restart: no flush is made there (question 271).
- A machine.
