# EHCI restart, firmware ownership and controller interrupts

These are single emulator readings on MS-DOS 6.22 and FreeDOS 1.4 for
roadmap tasks 1.3-R and 1.4-R. The cooperative and stuck firmware legs
used the EHCI USBLEGSUP model in QEMU 11.1.2. All other legs, including
the earlier polling controls, used stock QEMU 11.1.0.

The driver and core read were built from `88a65753`, the rig as committed
in `73ef3685` and `ccd03499`. The shell's interrupt stubs changed afterwards
with task 1.20 (`2ba6bdee` to `f6152fb0`: a flags save in every stub, the
interrupt block's layout and the shared-line paths), so these `irq` and
`release` legs do not read the stubs as merged. The `irq`, `control` and
`release` legs were taken again on the merged image, except those over OHCI
(see "Retake on the merged image").

## Binaries and logs

The five SHA-256 values below match the header of the readings summary
and were verified against the applicable fields in every job's
`result.json`. All jobs used the same shell. The two OHCI jobs used the
test core and every other job used the release core.

| Binary | SHA-256 |
|---|---|
| RDCUDOS.SYS | `82F23AA5487B728A7F4AB9A450AC1980C3EF1F5F179A5682C318B7EF1830BB96` |
| Release core | `1967B5017DCCBE2104AED9A17DE41B3C7F7A844AD6A1B49384A18AC6C2C3735F` |
| OHCI test core | `1C878CBE019EAF64C2DA6C0386985DE3AC7227E3DD3ED51A7CCC11F0C4D6B99C` |
| Stock QEMU | `DBBF7242E5B0D295E54336C69034A266EE1CC117D7AC6E3060E38BB61651200B` |
| USBLEGSUP QEMU | `652620D0A2F0043E437C856D1E97DCB1E63007BB495A905894D8B8EF908AAEC3` |

Each row records the passing checks in `result.json` and the SHA-256
computed from the saved `e9.log` bytes. The job ID names the evidence
folder, with `msdos622` for MS-DOS 6.22 and `fd14` for FreeDOS 1.4.
The restart and firmware folders also hold `restart.trace`. The IRQ
and IRQ release folders hold `kbc.trace`, which records the keyboard
controller writes during the guest workload.

| Job ID | Checks passed | SHA-256 of `e9.log` |
|---|---|---|
| `q-dosnext-1x-rst-msdos622-ehci-r3` | 58/58 | `0f0e9bb708f8977d3c246dc8007b2c88b8d7285fe08056aa42059cd1d3928106` |
| `q-dosnext-1x-rst-fd14-ehci-r3` | 58/58 | `61932bb9c659d1fe8e8e42cff19c1060b6a5f0d2badb3db77220b46a5ddedb73` |
| `q-dosnext-1x-bios-msdos622-ehci-r3` | 63/63 | `740197dcad1392501f431f27ab359f39ab509e522d0682748f67cde69a296c9d` |
| `q-dosnext-1x-bios-fd14-ehci-r3` | 63/63 | `73bd4aed4ae84c35b936a7ea134ea42de50df091a42707a8b5f537252d548629` |
| `q-dosnext-1x-stuck-msdos622-ehci-r3` | 63/63 | `41df5dc8128f4a1514854dfd5291e96afc72df85fdbe99799996b336e27b38e9` |
| `q-dosnext-1x-stuck-fd14-ehci-r3` | 63/63 | `769d0ca025aa700a2acb086059a9885f4a0b572e77c8b6ea8a1da40cc4dabfbf` |
| `q-dosnext-1x-release-msdos622-ehci-r3` | 29/29 | `70721de9d97d00cccac553faf529d2a13787ec12b504c531c4ffaa242be32817` |
| `q-dosnext-1x-release-fd14-ehci-r3` | 29/29 | `bcd05d695ea56c57584a3e85bf43f64335f3be84519bed4832c0fbb73322a56b` |
| `q-dosnext-1x-irq-msdos622-ehci-r3` | 28/28 | `61c832c3f66a328648fc790caa38d31ccb5ba575451aa8e26ab8cff70bc94d9f` |
| `q-dosnext-1x-irq-fd14-ehci-r3` | 28/28 | `1f83befeed8f13f2dc38816652e528651081f508be8bd027bf98228b393bc938` |
| `q-dosnext-1x-irq-msdos622-uhci-r3` | 28/28 | `777bcb2fadf746f3e5e95ebf9f5158dddeeb2a0501c73111d04bb85e6129dd05` |
| `q-dosnext-1x-irq-fd14-uhci-r3` | 28/28 | `75b73c8d43256dd74eb144954c87d226a0e3389dda4003b22a80115d5feaee7b` |
| `q-dosnext-1x-irq-msdos622-ohci-r3` | 28/28 | `11fb6f0090711cf1fae04f0dd8cf9bef07b2d8b7b267108e0378a80b6ae81ef0` |
| `q-dosnext-1x-irq-fd14-ohci-r3` | 28/28 | `876de41685a090ace1c220427d8928bd7c623dbebb736eeb0eb31fbda0e13454` |
| `q-dosnext-1x-irq-msdos622-xhci-r3` | 28/28 | `6853fbc254c2891d395081e06856e652ac3b7a0af2545954176b5a21f0b52d03` |
| `q-dosnext-1x-irq-fd14-xhci-r3` | 28/28 | `8f98e8bfdfa2cca3c216999b853f0da6dff9008e88e1b8a8a2d9595fd12adbeb` |
| `q-dosnext-1x-control-msdos622-ehci` | 23/23 | `2997c2cc50216fda4fb3116307dff9a7804af2f7fdc4d4835f193d5f8c63b3aa` |
| `q-dosnext-1x-control-fd14-ehci` | 23/23 | `805afbaf190a8073d3e4e0a00f3072fec6bed881f7a532d78d469717f17c0b00` |

## The stop at a restart and firmware hand-back

The `rst`, `bios` and `stuck` legs used
`tests/dos-host/rstrun.py` with a USB keyboard and stick. The driver
stopped at `RTCSTOP K` (Ctrl+Alt+Del seen by the intercept with no
restart following), Ctrl+Alt+Del and `RTCSTOP B` (INT 19h). The checks
found one SYNCHRONIZE CACHE at the stick for each stop, ordered before
EHCI halt, reset and OS Owned clear in the trace. The stopped register
snapshots confirmed halt and ownership clear. The driver reopened its
gate after `RTCSTOP K`, and DOS reached the prompt after Ctrl+Alt+Del.
The rig checked the stick's file contents and the driver's vector
disposition at INT 19h.

In both `bios` legs, the modeled SMM owner held EHCI before the driver
asked for it. The trace shows USBLEGSUP `00010001h` before the request,
`01010001h` on the request and `01000001h` when SMM cooperatively
cleared BIOS Owned. In both `stuck` legs, the owner held BIOS Owned
through the request and the driver's write cleared it on timeout. In
both firmware modes the model took EHCI back at each of the three
stops, with USBLEGSUP back at `00010001h`. These readings cover the
EHCI restart, modeled SMM ownership and forced take-over in 1.3-R
under roadmap decision D63.

The final INT 19h observations reached the stop and the vector
checks. With default MS-DOS interrupt stacks (without `STACKS=0,0`),
the guest did not return to the prompt after the observation. The rig
records this result, as described under the INT 19h limit in the
[driver limits](../using/dos-driver-limits.md). The earlier return to
the prompt with `STACKS=0,0` and the saved vectors support the DOS
stack-handler explanation. FreeDOS also did not return, as in the
earlier no-driver control in [the restart record](dos-host-restart-stop.md).

## Controller interrupts and release

The eight `irq` legs used `tests/dos-host/irqbase.py` with `/IRQ`.
On both systems the driver hooked and unmasked line 10 for EHCI and
UHCI and line 11 for OHCI and xHCI. The PIC counted interrupts under
guest load and the driver recorded interrupts taken by the stub and
claimed by the core. The line stayed in use and delivery was logged
again after Ctrl+Alt+Del. The two earlier EHCI controls ran without
`/IRQ` and showed polling at both loadings.

The two `release` legs used EHCI with `/RTC /IRQ`. `WINSIM.COM`
sent the Windows 386 enhanced-mode INT 2Fh start and end broadcasts
(`1605h` and `1606h`). The driver let go of IRQ 10 at the start
broadcast and retook and unmasked it after the end broadcast. At
`RTCSTOP K` and INT 19h the rig sampled the live IVT entry on both
sides of the shell's release. It found the later DOS handler
preserved and the controller line masked at the PIC on both systems.
The INT 19h samples used for the comparison were taken before the
shell chained to the previous INT 19h handler.

The release jobs exercised the start and end broadcasts from DOS
through `WINSIM.COM`; the actual Windows start is read below.

## Retake on the merged image

Single emulator readings on stock QEMU 11.1.0 (the stock binary above)
with the shell and the release core as built at `49f9473b`, with the stubs
of tasks 1.20 and 1.21. The core is of rdc-usb-core `e2e4f52f`. Each job
checked the staged files against these SHA-256 values before it ran.

| Binary | SHA-256 |
|---|---|
| RDCUDOS.SYS | `EAE4952C3497F37432B54266D8E6A53B877F16D1BCE24CFC5576D442947DD719` |
| Release core | `44974E9E3DB60FF2E8BFD1C3820F998AC92652582D1E1CF0A6BFF756D4EF4674` |

The `irq` and `control` legs ran the rig as at `b9db1f4a` and the `release`
legs as at `5ef15f06`. Each row names its evidence folder, which is the job
ID except in the two `release` rows (below).

| Job ID | Checks passed | SHA-256 of `e9.log` |
|---|---|---|
| `q-dosnext14-irq-irq-msdos622-ehci` | 28/28 | `1713fa84d44f42100a78fc75456079741e2fecc9a45a8cdbb19e992fa35eb01a` |
| `q-dosnext14-irq-irq-fd14-ehci` | 28/28 | `c14d4c6c77647fe6e0e68160d7651829709f5a2d58944bbb58352c0b92bfa2f5` |
| `q-dosnext14-irq-irq-msdos622-uhci` | 28/28 | `84cfc0f489a6a68f59e3c2b293f751e93db9e522a44ff57b4623685084a22d68` |
| `q-dosnext14-irq-irq-fd14-uhci` | 28/28 | `c23260636cbad815f538d5dc2425ae5461d640716f3a814704148b48842dbdbc` |
| `q-dosnext14-irq-irq-msdos622-xhci` | 28/28 | `32541e331ac6b070a418b060134c36cf8237d96fd80d0525650896b35066a186` |
| `q-dosnext14-irq-irq-fd14-xhci` | 28/28 | `6ac4a55dca45231b00719e049082e8b8690551f9efd33f859bfae619843d2d0b` |
| `q-dosnext14-irq-control-msdos622-ehci` | 23/23 | `4b8c2a1a81e902f231395a9b08c6838c6410ce0e129dd66361546f6d0d6a4d63` |
| `q-dosnext14-irq-control-fd14-ehci` | 23/23 | `4ae0f23d4b2e9b6acd047ed1e654aa470dcb3734dd5d448db7b69199daa04dbf` |
| `q-dosnext14-irq-release-msdos622-ehci-r2` | 29/29 | `651672eef52eeed678d8981df52bbc931b2b98c97c4e9ae4b07892e6d1846b4f` |
| `q-dosnext14-irq-release-fd14-ehci-r2` | 29/29 | `b27525e8f89258ea670fc3254b97889a68f9ca9a3648a4bbe2542383ca21e24a` |

- `irq`: on both systems the driver switched on and delivered line 10 for
  EHCI and UHCI and line 11 for xHCI, the core claimed interrupts the stub
  took, and the line was planned and delivered again after Ctrl+Alt+Del.
- `control`: without `/IRQ`, EHCI was polled at both loadings.
- `release`: EHCI with `/RTC /IRQ`. The driver let go of the line at the
  simulated Windows start broadcast and took it again after the end
  broadcast. At `RTCSTOP K` and INT 19h the rig identified the live vector
  and the driver's stub, found the later handler left in place and the line
  masked at the PIC.

The first two `release` jobs of the retake passed 27 of 29 checks each: the
two failed checks were the rig not finding the stub, because it searched for
the stub's bytes as before task 1.20. The rig now follows the present layout
and checks itself against all 16 stubs of the shell (`5ef15f06`). A second
pair of jobs was cut off by a restart of the build host before a result.
Neither pair contributes a passing leg. The rows above are the third pair,
whose queue IDs end `-r3` and whose evidence folders keep the `-r2` names.

## OHCI delivery and the actual Windows start

Single emulator readings on stock QEMU 11.1.0 with the shell and cores as
built at `49f9473b` (no source change to `af40898a`). The two OHCI `irq`
legs used the OHCI test core and the earlier rig (staged at `abacb1b9` with
local rig changes), whose `irq` path is the same as at `af40898a`; they
passed 28 of 28 checks on both systems. The Windows legs ran the rig as at
`af40898a` on MS-DOS 6.22 with `/RTC /IRQ` over EHCI, started a real Windows,
left it with Alt+F4 and read the line and a stick copy afterwards. FreeDOS
has no Windows base, so the Windows legs exist on MS-DOS 6.22 only.

- `win3`, Windows for Workgroups 3.11 in 386 enhanced mode, 22 of 22: the
  driver let go of the line before Windows ran (PIC mask checked while it
  ran) and the RTC was put back; after exit it took the RTC and the line
  again, the PIC and the core counted new interrupts (read after the retake,
  while a program waited outside DOS, with USB keystrokes) and the stick was
  read.
- `wins`, Windows 3.1 in standard mode, 20 of 20: the driver kept the line
  and the RTC across Windows and delivered on the line after exit; the stick
  was read.

| Job ID | Checks passed | SHA-256 of `e9.log` |
|---|---|---|
| `q-dosnext15-irq-irq-msdos622-ohci-r1` | 28/28 | `76b0212f200d6b3384e11b49f7d8de0f77df74131d7f6a73eb058e40b5ab8df8` |
| `q-dosnext15-irq-irq-fd14-ohci-r1` | 28/28 | `bcaa1f57e5abc89cfea6a8086defea3e3e2fb28cdbfbdfde2fb0388aa9aad8a3` |
| `q-dosnext15-irq-wins-msdos622-ehci-r3` | 20/20 | `419afaceecf7ddb0ea48e0aa7ff321e91e943a2233e291062bab42668e77c469` |
| `q-dosnext15-irq-win3-msdos622-ehci-r4` | 22/22 | not taken (the leg ran on the second machine; its result line is in the queue log) |

Earlier attempts did not pass. `wins` `-r1` failed the CPU-mode and
prompt-back checks (since fixed in the rig) and `-r2` failed the after-exit
counts, as did `win3` `-r2`: the rig judged the stub's takes, which an idle
prompt does not produce. `win3` `-r3` died on a QMP socket time-out in the
rig's screen read, with no check failed. The `-r4` rig judges the PIC and
core counters against a value read after the retake, and still fails if the
line is left masked.

## Earlier attempts

The first attempts failed on the test rig. The idle PIC sample could
run before any controller interrupt was counted. The corrected
`irqbase.py` samples after I/O or keyboard workload. The old restart
checks expected interim-seam messages and the runner lacked
`hostrun.QEMU_IMG` for `Apm.compare`. The corrected `rstrun.py`
uses the host-contract messages and the same `qemu-img` as overlay
creation.

The old IVT comparison assumed the vector could never change across
the restart. The old MS-DOS `stop-b` failure came from sampling
during the next bootstrap before DOS had installed its own handler.
The vector read as `085C:00CF` under DOS and as `029B:4633` during
bootstrap. The corrected `irqbase.py` reads both sides of release
before chaining, preserves the post-chain sample as evidence and
passes on both systems. The observed prompt limit is recorded
independently of those rig failures.

An earlier cooperative firmware attempt on MS-DOS stopped when the
queue's SSH session reset. It recorded seven setup checks and the
modeled SMM release. The restart checks and final hashes were missing,
so the partial result contributes no passing leg.
