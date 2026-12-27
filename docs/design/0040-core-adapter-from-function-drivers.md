# 0040: the adapter over rdc-usb-core and the class glues, from rdc-usb-function-drivers (roadmap task 1.16)

Proposed, written with its code; the decision it carries out is the maintainers' own (section 1). Its questions are the roadmap's 1076 to 1078, put for decision under the maintainers' standing instruction by their recommended option, an independent review agreeing. Host-only; not visible in a guest.

## 1. What asks for it

The maintainers' decision: rdc-usb-function-drivers is independent of rdc-usb-core, now, for release 1, and the adapter of the class-driver contract's lower edge over rdc-usb-core comes here, with its host tests. This repository combines everything, rdc-usb-core and rdc-usb-function-drivers' cores, for the stacks that have no Windows USB stack below them; it pins both rdc-usb-core and rdc-usb-function-drivers' contract, and rdc-usb-function-drivers pins nothing (its record 0051). It reverses, for this adapter, that repository's question 49, which had put it there.

What does not change: the drivers this repository builds, the cores they take from rdc-usb-function-drivers' checkout at the commit `src/dos/class.commit` names and from rdc-usb-core's at the commit `src/dos/core.commit` names, and the contract they are built on (record 0002, sections 4.44 and 4.47.3).

## 2. What comes (question 1076)

Into `src/adapt`, as they stood in rdc-usb-function-drivers' `dev` before its record 0051 (their design is that repository's record 0008, sections 18 and 19, and record 0016, which stay there as their history):

- `rdcuclad.c` and `rdcuclac.h`, the adapter's contract form over rdc-usb-core's `rdcuhost.h`; `rdcuclch.c` and `rdcuclch.h`, the twin of the seam host over the contract's services; `rdcuclcb.c` and `rdcuclcb.h`, the class binding;
- `rdcumssg.c`, the storage core's glue, and `rdcuhdsg.c` and `rdcuhdsg.h`, the HID core's glue;
- `rdcumssg.h`, new: the storage glue's declarations, which rdc-usb-function-drivers' `rdcumssn.h` carried until its record 0051, word for word, over `rdcuclcb.h` alone.

Into `tests/adapt`: `rdcuclcd.c`, `rdcuclgd.c`, `rdcuclgm.c` and `rdcuclgm.h`; into `scripts`: `test-ctadapt.ps1` and `test-ctglue.ps1`, which run them, and `altpar.ps1`, the altered-copy runner they use.

Each file is the same as it was there but for the lines named in `docs/legal-provenance.md`. The sources of this repository that relied on rdc-usb-function-drivers' headers to bring in the HID glue's header or the storage glue's declarations include `rdcuhdsg.h` or `rdcumssg.h` themselves.

## 3. The pins (question 1078)

`src/dos/class.commit` names a commit of rdc-usb-function-drivers at or after its record 0051; the folders it checks are `src/basic/storage`, `src/basic/hid`, `src/basic/cdrom`, `src/include` and `src/common`, no longer `src/adapt`. `src/dos/core.commit` now names `768da719`, rdc-usb-core's dev at contract 0.25 (its record 0073). Every `RDCU_START` is zeroed and filled at its 0.25 size with `Firmware` 0.

rdc-usb-function-drivers now has its own `src/include/rdcutypes.h`, a copy of rdc-usb-core's with the same name and include guard; a translation unit here that includes both gets the first its include path finds. `scripts/check-types.py`, run beside the pin checks by `scripts/build.ps1` and `scripts/build.sh`, stops the build when the two differ in anything but comments and white space.

## 4. The builds and the suites (question 1077)

`scripts/build.ps1` and `scripts/build.sh` compile the adapter and the glues from `src/adapt` and the rest of rdc-usb-function-drivers' units from its checkout, each list with its two roots. `scripts\build.ps1 -Target src` runs `test-ctadapt.ps1` and `test-ctglue.ps1` with Open Watcom after the pin checks; `build.sh` runs neither.

## 5. Tests

Host-only; not visible in a guest: the drivers' code is the same, built from another folder. `docs/testing/adapter-from-function-drivers.md` records the moved suites on both compilers with their altered copies, the host steps that compile the adapter, `scripts/check-types.py` and the comparison of the objects built before and after.

## 6. Questions

1076 to 1078, worded in the roadmap, each put for decision under the maintainers' standing instruction by its recommended option, an independent review agreeing. 1079 to 1083 are not used.
