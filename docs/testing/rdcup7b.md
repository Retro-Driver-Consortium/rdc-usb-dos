# Phase 7 build gate host readings

Design record 0010, sections 19.8 and 20.2, tasks 7.2 and 7.9. The
Windows build host used Open Watcom 2, NASM and the pins
`4e47f1d4a81e9598a5a4fa51260c653f34571be5` (core contract 0.42) and
`1c21f9dfda9ca5b8ddeea3ac2cc36dd0858a5864` (function drivers).

## Checks run by the build

- `scripts/build-win386.py` compiled 96 controller and 12 class units
  for each target using the pinned trees. The controller inventory
  includes `xhci_adapt_off.c` and is shared with the DOS build entries.
- `RDCUW30.386` and `RDCUENH.386` linked. Each passed the LE and
  DDB checks (device 6D40h, SDK 030Ah), full BSS span and linked
  near dispatch checks. The read-only DDB copies were refused.
- Both links used exactly the nine services in their respective lists.
  The build always checks the service operands against the pinned
  `hostlib/vxd/services.txt` and checks linked operands against the
  allowlists. The standalone run supplied `RDCU_WIN30_DDK` and
  `RDCU_WIN31_DDK`, so it also checked the applicable public DDK
  `VMM.INC` and `VTD.INC` tables. With neither a setting nor its
  fallback directory, the build reports the DDK absent for that target.
  The 3.0 image had zero VTD real-time operands. Its altered copies
  with VTD service 0005.0007 or an LE import table were refused with
  exit 1.
- Both source build entries run the DOS artifact identity gate after
  linking the DOS images. The Win386 gate checks the pins, contract and
  package ID in both linked VxDs.
- Both source build entries run `rdcupkg.py`. The package suite rejected
  a same-pin stale package generated from a source-only change, a changed pin include, a dirty core USB4 input,
  changes in both class serial trees and a stale class archive whose
  PAX comment named the expected commit. The build walks the pin's
  first-parent history until a scoped inventory or file content differs.
  The current pin's immediate parent was refused because its inventory
  differs.
- `vxdmodel.c` checked nine VMM versions per target and malformed
  offers. A valid offer for a wrong target was declined with the VxD
  Off. Malformed offers were left untouched. The altered target,
  signature, size, layout, package, contract, generation and initial
  result checks failed their expected assertions.
- The DOS INIT model refused same-contract images with mismatched pins
  or package bytes under both API layouts. Bypassing the image identity
  branch failed the mixed-image assertion. The INIT-failure shell also
  passed the matching-image and mixed-image checks.
- Clean Prepared and Declined results allowed a DOS restart. Damaged
  results kept admission closed. Restoring the old Prepared shortcut
  and bypassing the Declined payload check failed their respective
  restart assertions.
- Both linked entries cleared poisoned BSS through dispatch with the
  guard bytes intact. The pre-clear read and shortened linked bound
  were rejected. The DDB and BSS address relocations were checked.
- The pinned executor, clock, heap, PCI, log, COM and VMM helpers
  compiled for both targets, and the applicable shared thunks assembled.
  Both links used the local clock and pool. All nine pinned
  VxD host suites passed. The DOS adapter models rejected early
  timeout and lost wake on both targets.

## Checks run by hand

- The normal and diagnostic DOS shells assembled, and both DOS images
  linked by running the source build's DOS compile and link blocks
  separately on the Windows host. The identity gate read their fields
  and the fields in both VxDs. Each image carried both dependency pins, contract 0.42 and the
  normal package ID. The INIT-failure shell used the normal image ID at
  load time and its own package ID in offers.
- The standalone Win386 gate refused a staged same-pin stale package
  before compiling. Separate altered service tables and allowlists were
  refused when an ordinal, device ID or target changed.
- In a separate pin check scoped to `src/include/rdcuhost.h`, the first
  two parents matched the pin. The next ancestor was refused for
  modified pinned input.

The complete DOS build pipeline, Linux build execution and Windows guest
readings are owed. The poll slice links the controller and class units,
records Starting before controller writes and publishes the V86 entry
at Running. The 7.9-R poisoned second start remains a guest reading.

## Release cut checklist

- Run and record the public DDK service operand cross-check for both
  Win386 targets before cutting a release. Supply the Windows 3.0 and
  3.1 kits through the settings or fallback directories above and
  confirm that both comparisons ran and passed.
