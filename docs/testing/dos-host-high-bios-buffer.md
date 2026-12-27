# BIOS disk reads with the DOS driver loaded high

Design record [0002, section 4.49](../design/0002-dos-driver.md#449-the-bios-disks-read-through-borrowed-conventional-memory-when-the-driver-is-loaded-high-a-limit-removed-the-maintainers-rule-fix-properly-rather-than-defer), issue [0002](../issues/0002-freedos-jemm386-high-usb-boot-disk-lost.md) and roadmap task 3.5.

## Guest readings

The build of this change ran in QEMU with SeaBIOS. Each row is a single emulator reading.

| Guest and driver load | USB disk | Observed |
|---|---|---|
| FreeDOS 1.4, HIMEMX, JEMM386, `DOS=HIGH,UMB`, `DEVICEHIGH=` | EHCI stick numbered by the BIOS at boot | `conv at 9008`. The stick was matched and served. File copies compared equal. |
| FreeDOS 1.4, HIMEMX, JEMM386, `DOS=UMB`, `DEVICEHIGH=` | EHCI stick numbered by the BIOS at boot | `conv at 9008`. The stick was matched and served. |
| FreeDOS 1.4, HIMEMX, JEMM386, `DEVICEHIGH=` | UHCI USB boot disk | BIOS drive `80h` was matched and served. It was served again after a restart. |
| MS-DOS 6.22, HIMEM, EMM386, `DEVICEHIGH=` | EHCI stick numbered by the BIOS at boot | The stick was matched and served. INIT exposed one owned conventional block, owned by the running loader. The tail fallback logged `conv at 8d61 (tail)`, with the INT 30h handler at 1c10h far below it; read again on the build of this change on EHCI and UHCI. |
| MS-DOS 6.22, EMM386, `DEVICE=` | EHCI stick numbered by the BIOS at boot | Low-load control passed. |
| FreeDOS 1.4, JEMM386, `DEVICE=` | UHCI USB boot disk | Low-load control passed. |

The marker drivers `MARK1` and `MARK2`, placed before and after `RDCUDOS.SYS`, ran in order and DOS reached the prompt.

An earlier build of this change logged `own (no room) ... owner=8e71 ... why=owner` on the same configuration: the single INIT arena entry (header 025Bh, end 9FFFh) was owned by the running SYSINIT loader's PSP-like segment, 10h paragraphs below the INIT-entry SS, which the then owner test refused; the owner rule was changed to it and the reading above followed.

## Configurations without a reading

- MS-DOS 6.22 booted from the UHCI USB disk with EMM386 and the driver loaded high. The guest stopped before the driver's banner. The rig also stalls without this driver, as recorded in [the USB boot test](dos-host-usb-boot.md).
- MS-DOS 7.1. The rig could not read the qcow2 base.
- DBLSPACE and DRVSPACE preloads, the `pmemsave` dump before and after INIT, the MS-DOS 7.x logo check (the logo keeps animating through INIT), DR-DOS, QEMM and 386MAX.

## Host results

- `bsmodel` passed 101 checks with zero failures. It exercises the MCB walk, bounds and vectors, the observed MS-DOS 6.22 owner, both ends of the owner window, the return CS fallback and the single-block requirement.
- `bsalter` rejected all 38 altered copies, including the old vector pull-down, a relaxed MCB count, the old owner 0008h test and an owner test that always accepts.
- `biosread` passed 11 cases on the 386 interpreter and rejected all 10 altered copies. It checks the VCPI mapping, buffer restoration, read and retry paths, and the low-load control.
- `stagroom` passed the linked INIT layout checks. It measured 2800 bytes of room at two ports and 992 at four, above the floors of 2720 and 912 bytes.
