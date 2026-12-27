# Windows 3.x communications driver setup and removal

Design record 0016, step 7g, questions 429 and 430. Roadmap task 14.11.

## Host readings

Open Watcom 2 on Windows built `RDCUINS.EXE` and `RDCUUNI.EXE` as 16-bit
DOS programs using the installer recipe in `scripts/build.ps1`: large
model, warnings as errors, and a 12,288-byte link stack. The independently
linked installer and uninstaller were 109,690 and 101,988 bytes.

The same recipe's native host tests passed 883 checks in `insttest.exe`
and 111 in `winstest.exe`. All 60 installer altered copies reached
their expected failed assertions, including 30 communications alterations.
All 19 Windows detection altered copies were rejected. The installer
runner's simulated DOS handoff check passed.

The communications fixtures exercised both locations of `WIN386.EXE`,
absolute paths, trailing dots and short-name aliases through a DOS
resolver stub, foreign and ambiguous paths, duplicate boot sections
and keys, and references in other sections and on another drive.
An unresolved reference with the owned basename kept the file and its
undo record. An unrelated drive-relative `D:OEMCOMM.DRV` entry was
preserved and left the owned file free for removal.
Disk-backed cases installed twice and uninstalled with a real kept
original. They checked CRLF, LF, CR, and an unterminated final line,
including unrelated changes to a setting or its line ending.

Interruptions before each INI rename rolled back the new driver,
restored the INI's read-only attribute and allowed setup to retry.
An interrupted upgrade restored a read-only driver. With the edited
INI live and the driver missing, recovery published the verified
stage and restored the INI's read-only attribute. Recovery also
rejected a foreign live driver and a staged file with the wrong
fingerprint. An injected failure when restoring attributes after both
swaps left the edited `SYSTEM.INI` and driver live. Setup's diagnostic
reported the live replacements and pending attribute recovery. Recovery
restored the read-only attribute and retired the journal.

Injected attribute-query and delete failures kept the ownership record
for retry. Disk-backed cases called the uninstaller's transaction
sequence from the first edit through package deletion, with host
callbacks for the platform operations. The deferred pass kept all three
Windows driver references from the `CONFIG.SYS` preview. When the COMM
delete failed, the custom directory, `RDCUUNI.EXE`, and the driver line
survived. When restoring attributes failed after the final swap, the
edited `CONFIG.SYS` was already live. Journal recovery restored its
read-only attribute and the separate `RDCUTX.PKG` record supplied the
custom path. Both cases ended with the owned driver, ownership record,
driver line, package files and directory removed and the package record
retired.
With CONFIG.SYS already detached and only the pending record naming the
package, the tests passed /K through the uninstaller entry with host
file and DOS callbacks. A configuration edit failure kept the record and
files. The successful /K retry retired the record and kept the files.
An injected failure deleting RDCUTX.PKG kept the installed uninstaller.
An injected executable deletion failure after RDCUTX.PKG was gone left
RDCUTX.FIN with the custom path. The next call through the uninstaller
entry removed the executable and directory and retired the final record.
The flush callback observed RDCUTX.PKG absent and the executable still
present before the executable deletion callback ran. The reference
assertion counted the drivers reported as referenced by the Windows
deletion callback. The altered copies exercised premature detachment,
loss of config references, loss of either durable path, skipped package
deletion, a pending record kept or ignored on /K, executable deletion
before record retirement, and the missing flush between the two.
The host suite exercised setup's pending-package check with simulated
DOS file queries. Setup and uninstall retired a lone RDCUTX.FIN once
RDCUUNI.EXE was absent, with RDCUDOS.SYS still present. Setup left the
record pending while the executable existed or its path was a directory,
and refused mismatched records. With RDCUTX.PKG and RDCUTX.FIN both
present, a /K retry flushed its keep decision before removing either.
An injected RDCUTX.FIN deletion failure left the final record and the
keep decision after RDCUTX.PKG was gone. A retry without /K retired
both and kept the package. Setup also retired a completed keep
transaction with the package intact. The altered copies caught a setup
check that still required the retained driver to be absent, skipped
publication of the keep decision, and a retry that ignored the decision.
With both records present, an injected failure of the keep record's write
in a /K retry stopped it with no record, package or uninstaller changed;
an altered copy that wrote the record after the cleanup failed that check.

In the earlier host readings, Open Watcom 2 and NASM in WSL built
`RDCUCOMM.DRV` using the driver recipe in `scripts/build.sh`. The export and
map check verified all 21 COMM exports and fixed, preloaded segments, and
refused a redirected ordinal.
The import check accepted all nine distinct imports, and its self-tests
passed. The checked link map contained no C runtime library modules.

The settings check passed with 33 switches, 20 settings, nine sound
settings and 210 self-test cases. The altered sources included padded
INI writes, exact and padded deletions, shadowing parameters with
undefined, unrelated or late macro definitions, and a macro that
changes a writable key to COM1Irq. Three full-tree probes used a macro
to shadow an immutable key, including a macro in a header and a
token paste. The checker rejected all three. The current full-tree
probes rejected shadowing macros from an angle-bracket include and a
macro-expanded include and accepted a binding with a declaration macro
after the final write. Four altered checker copies failed their expected
self-tests when they ignored angle-bracket includes, omitted the
installer include directory, ignored unresolved macro-expanded includes,
or counted declaration macros after the use. The text check
passed on 928 files with 31 self-test cases. The roadmap check found
79 ticked tasks, and lint reported zero findings. The switch and kit
checks passed in the earlier host readings. The [driver test
record](comm-windows-glue.md) covers the communications driver's
profile reads.

## Communications helper installation

The installer host run passed 1,177 checks. All 123 altered copies
failed their named checks, including source refusal, failure of each
copy, repeat setup, upgrade and removal. The Windows detection host
run passed 111 checks and rejected all 19 altered copies.

The host fixtures read /COMM with RDCUCOMM.DRV present and RDCUCSV.EXE
absent from the package. Setup reported the missing helper and refused
the pair. SYSTEM.INI was unchanged and neither file was installed. The
fixtures then failed each source copy in turn. A driver copy failure
left neither destination live. A helper copy failure also removed the
driver stage. Both failures left SYSTEM.INI unchanged, with no staged
files or pending journal.

A fresh setup installed both files and recorded helper ownership. The
second run kept both file contents, the installation record and the
original SYSTEM.RDU. Setup upgraded an older driver-only record by
installing and recording the helper. Uninstall removed the owned pair
and its record. Uninstall also retired the record when the helper was
already absent. Both setup and legacy uninstall preserved a foreign
helper.

The disk fixtures interrupted setup after the driver went live and before
the helper went live. Recovery restored SYSTEM.INI and removed the driver
and helper stage. The fixtures also interrupted a repeat setup before each
of its six renames. Recovery restored both original files. After a live
replacement, recovery restored the helper's read-only attribute and kept
both replacements when cleaning up the remaining rollback copy. A failed
helper deletion restored its attributes and kept the installation record
for a retry.

The DOS installer and uninstaller linked with the installer build recipes
and measured 125,276 and 116,330 bytes. Both communications binaries linked
as Win16 files, passed their export and import checks, and matched the
copies staged beside the DOS installer byte for byte.

## Setup entry and staging

The setup entry refused a package missing the helper with a completed
uninstall record and a pending swap whose original was under its rollback
name. The records and both copies kept their bytes. With both sources
present, the entry recovered the original. Skipping the source check
failed the refusal assertion.

The disk fixtures cut setup before publishing the staging note, after
writing the kept original, edited INI, driver and helper stages, and
before publishing the transaction journal. Recovery cleared the staged
names without changing the live pair or SYSTEM.INI. A partial copy was
kept aside. A failed stage removal kept the staging note and the next
recovery completed the removal. The uninstaller build checks the preview
buffer against all five SYSTEM-relative paths. Restoring the smaller
buffer fails the size assertion at compilation. The DOS installer
linked at 126,088 bytes with a 60,272-byte DGROUP. The uninstaller
linked at 117,142 bytes with a 49,952-byte DGROUP. Both group sizes
include the link stack.

## Guest readings owed

1. On Windows 3.0 real and standard mode and Windows 3.1 standard mode
   over MS-DOS 6.22, run setup first without `/COMM`, then with it. Compare
   `SYSTEM.INI` and the driver files before and after each run. Repeat for
   Windows 3.0 real mode over FreeDOS 1.4.
2. Check setup with an absent key, a stock key with unusual spacing, and an
   OEM replacement. Check an upgrade from the driver-only installation,
   a missing driver or helper in the source package, and that
   Windows for Workgroups 3.11 keeps its driver. On Windows 3.0 or 3.1
   with `WIN386.EXE` in `SYSTEM`, check that setup reports the enhanced-mode
   limits and still installs for standard mode. Plant a communications
   staging or rollback file before setup and compare the package and
   configuration files after setup refuses to proceed.
3. Check the one-line manual reversal and removal with `RDCUUNI`. Verify
   that removal restores the exact line or absence and keeps unrelated
   edits, and that the stock `COMM.DRV` has the same bytes throughout.
   Check that the installed pair is removed when unreferenced and preserved
   when another entry uses either file. Force a communications cleanup failure
   with a custom package directory, then verify that a retry can run
   from that directory and remove it. Repeat with an attribute error
   after publishing the detached `CONFIG.SYS`. On a separate retry use
   `/K` and verify that setup can run again with the package files kept.
   Force a deletion error on RDCUTX.PKG and verify that the installed
   RDCUUNI.EXE can retry the removal. Repeat with a deletion error on
   RDCUUNI.EXE after RDCUTX.PKG is gone. Also check setup after an
   interruption that leaves only the final record and a retained package
   file after executable deletion. Inject a final-record deletion error
   during /K and retry without the switch. Verify that the package stays.
4. Start Windows after setup and removal. Read UART opens in real,
   standard and 386 enhanced mode as in section 13.3.2 of record 0016.
   Read USB serial and BIOS printer operation with their backends as in
   section 5.7, with enhanced-mode USB serial after step B3.

No guest was started for these host readings.
