# Mixed-controller DOS hand-over offer

Design record 0010, section 19.8, Phase 7 slices 4 through 6.

The rig takes the INT 2Fh 1605h and 1606h broadcasts from a diagnostic
WINSIM.COM on MS-DOS 6.22 and FreeDOS 1.4. Each run uses a fresh overlay
over an IDE boot disk, a PS/2 keyboard and QEMU's UHCI, OHCI, EHCI and
xHCI functions. QMP identifies the PCI functions. Before 1605h, WINSIM
reads their configuration DWORDs, including the six raw BARs, by
mechanism 1. The rig compares all four rows and the complete settings
table with the independent reads and the chosen switches.

| Leg | Switches in addition to /WINVXD:31 /R:2 /SPEED:150 | Expected dispositions in UHCI, OHCI, EHCI, xHCI order |
|---|---|---|
| released | /NOEHCI | Released, Released, Excluded, Released |
| candidate | /WIN /NOOHCI /MULTITT | Released, Excluded, Released, Candidate |
| halt | /NOXHCI | Released, Released, Left off, Excluded |

To build the shell, core and WINSIM.COM, run
`tests/dos-host/build-ho19.ps1` with `-CoreDir`, `-ClassDir`, `-Watcom`,
`-Nasm` and `-OutDir` (use `-Repo` for a different checkout).

The diagnostic shell and core use RDCU_TEST_HO19. The candidate leg
leaves xHCI unstarted. The halt leg simulates loss of EHCI halt proof
after stopping the hardware and leaves the function fenced. For each
leg, WINSIM checks the returned SIS and generation before marking the
result Prepared so DOS can restart at 1606h. The rig checks the stop,
the classified offer, the simulated result and the restart in order,
including the number of restarted controllers.

Readings. Single emulator readings, one run per leg and system (six legs:
released, candidate and halt, each on MS-DOS 6.22 and FreeDOS 1.4), all
passed. They are DOS emulator readings with a simulated Prepared and no VxD,
and they run the RDCU_TEST_HO19 image, which takes the 4K INIT buffer path.
The image was built from `17941716` (the DOS commit `cd7305fc` plus a
record typo fix; a rebuild from that commit is byte-identical): RDCUDOS.SYS
49,632 bytes, SHA-256
`3c958bd98ad4ca8453320baa5192e3d0e3484f06abe06983f81d976a42383942`;
RDCUCORE.BIN 896,368 bytes, SHA-256
`8f1483461fb86703535769275f810a7854cf0047ccdad234e705160bd95fea35`;
WINSIM.COM 551 bytes, SHA-256
`bfe34f0ac9bcc41930e0a946e92cda73f80eb73c2f2fb1fd53699aed7f203d6a`.
Dependency pins: rdc-usb-core `e2e4f52f`, rdc-usb-function-drivers
`b0a6d004`. Each leg's checks held: the order of the 1605h stop, offer,
simulated Prepared and 1606h restart, the PCI, unit and BIOS counts, all
four PCI rows against QMP identity, raw configuration and dispositions, and
the scalar and ordered settings against CONFIG.SYS. The guest comparison
through a running protected-mode VxD and a QEMU controller that actually
fails to halt are separate readings.

## Task 7.4 snapshot checks on the build host

At DOS commit `7b953d24` with rdc-usb-core `4e47f1d4` (contract 0.42),
`tests/dos-host/initmodel.py` ran with NASM and returned 0. Its
enhanced-mode INIT and broadcast checks passed, and all 57 altered
handover copies were rejected. These include refusing a failed snapshot,
detecting capture after stop and retiring a revoked offer.

`tests/win386/vxdalter.py` ran with Open Watcom 2 for targets 0300h and
030Ah, NASM for the layout check and the matching C and NASM package
headers from the Prepared build as test fixtures. It returned 0.
The 98 C/NASM and design layout assertions passed. All 93 altered
copies failed their expected checks, including the duplicate DOS letter,
duplicate BIOS number and stale offer generation for both targets.

These host readings cover the existing offer path through Prepared.
Live V86 forwarding, caller range and timeout checks, disk rebinding,
cache ownership and CD service are pending. No guest reading was taken.

## Task 7.4 forwarding step 1 source inspection

At DOS commit `60cb08f4` the offer bounds the hand-over and mouse
objects in conventional memory. It does not supply the resident end
that DOS selects at INIT. The shell can retain through `ser_part`,
`irq_part` or `resident_end`. The forwarding contract needs a source
for the selected bound to check continuation offsets and protect the
resident range from output. This was a source inspection. No forwarding
code, host model run or emulator reading was added.

## Task 7.4 resident extent on the build host

The question 1198 layout 2 offer keeps its 1792-byte size and carries
the DOS INIT segment and cutoff in its last four bytes. The DOS INIT
and broadcast model exercised the 1605h refusal to publish a mismatched
segment or cutoff. The DOS shell assembled with NASM for contract
0.42 as a standalone binary.

The VxD control model ran with Open Watcom and NASM for the 0300h
and 030Ah fixtures. It passed 100 C/NASM and design layout assertions.
All 101 altered copies failed their named checks. The new cases cover
a wrong segment, an extent excluding a required resident object,
an extent beyond the memory limit and acceptance of layout 1 as
Prepared. A valid layout 1 offer received Declined with the VxD Off.

The resident object checks cover the offer block and mouse. The
private forwarding sites and the callback's copy-out checks remain
pending, including the altered copy for an extent excluding a
forwarding site. These are host readings.

## Task 7.4 claim ownership before callback entry

The preceding question 1198 design used a shared resident claim
with first-use VM binding in the forwarding callback. A scratch host protocol check used the same
state transitions for the 0300h and 030Ah fixtures. It compared
Destroy_VM for the owner of an unbound claim with Destroy_VM for
an unrelated VM. Both cases expose the same claim word and absent
binding. Clearing the word in the unrelated case loses a live
claim. Leaving it set in the owner case retains an abandoned claim.

The protocol check returned 0. It exercised the decision's state
transitions, without running VMM. The check establishes the ambiguity of that preceding
design.

## Task 7.4 the hand-over in layout 8 on the build host

These are build-host readings of record 0010, sections 19.2, 19.8, 21.6 and 22.5,
at rdc-usb-core `1703a411` (contract 0.47) and rdc-usb-function-drivers
`fe22b2bc`. No guest was run, and no full build.

The normal shell and the normal `RDCUENH.386` hold the live hand-over; the
diagnostic pair only adds figures on port E9h. `rdcu_vxd_control` was run on both
target fixtures, and on the shell assembled from the sources. The transfer path
was run in the normal and in the diagnostic form.

| Record rule | Host assertion | Altered copy |
| --- | --- | --- |
| 19.8, the layout | The C and NASM sizes and offsets of both parts agree | `wrong-block-size`, `wrong-package-size`, `wrong-package-byte`, `wrong-row-capacity` |
| 19.8, the DOS core's side (`tests/dos-host/ctmodel.c`) | The rows are captured into the tables; after the stop the eligible rows are set in the block, and the tables are stamped with the shell's generation and given by physical address; nothing is finished without a generation, and a new snapshot withdraws the last tables | ctalter's six of the tables and the eligible rows |
| 19.8, a disk's place (`ctmodel.c`) | Behind two hubs and on a root port; no place for a port past its field, a port not known, a chain without a root, a device that left or an owner past the table | ctalter's three of the place |
| 19.8, the VxD's side | Tables absent, past 4 GB, of another size, not mapped, with another signature, own size, version or generation, or a reserved word set: Off, with block and tables unchanged. The same for each wrong row and for eligible rows that differ from the block's | `accept-absent-tables`, `accept-tables-past-4gb`, `accept-tables-size`, `accept-tables-signature`, `accept-tables-own-size`, `accept-tables-version`, `accept-stale-tables`, `accept-tables-reserved`, `accept-missing-eligible-row`, `accept-extra-eligible-row`, and those of each row |
| 22.11, no line is offered yet | An IRQ line or owner in a row: Off | `accept-irq-line`, `accept-irq-owner` |
| 21.6, the delivered declaration | Version, reference, path, zero instance pointer, the offer's offset, the declaration and the path in the resident extent and clear of the mouse block | `accept_startup_failure`, `skip_startup_origin`, `skip_startup_path`, `skip_startup_reference`, `accept_startup_list`, `omit_startup_own_span`, `omit_startup_shared_words`, `omit_startup_path_span`, `path-outside-extent` |
| 21.6, generated constants against the shell | `tests/win386/locator.py`: each constant moved, each declaration byte of the shell changed, a shell truncated before or inside the offer, a marker apart from the stamped offer, a shell with a moved symbol, a misaligned generation word | Each is refused at its named check |
| 19.2, the live session | Controllers, input and disks prepared once at Device_Init and started at Init_Complete; the ordered end stops input first; the last message stops at once; an ended VM is named to the disks | `ignore-preparation-failure`, `ignore-stale-preparation`, `skip-disk-preparation`, `skip-live-start`, `skip-ended-vm`, `fatal-ordered-end` |
| 22.7, Windows 3.0 | The 3.0 image takes its own version and offer and prepares as the 3.1x image does; a refused preparation declines | `swap-target`, `accept-wrong-offer-target`, `ignore-preparation-failure`, on both images |
| 19.8, memory from XMS (`tests/dos-host/initmodel.py`) | A session under a VCPI server, V86 mode at 1605h and real or V86 mode at 1606h: offered, released, DOS started again. A failed allocation, lock, move, unlock or free, and each retry | The XMS part of the hand-over suite |
| 19.8, the memory's proof (`initmodel.py`, `ctmodel.c`) | The block at another physical address than its lock's, or one page of it: declined and released before the stop. The core: each of the 256 pages with its mark, one without, a page it cannot map, another size, address or first mark | `offer-without-the-proof`, `mark-the-first-page-alone`, `mark-the-block's-start`, `forget-a-refused-move`; ctalter's four of the proof |
| 22.5, the terminal result | DOS starts USB again after a safe answer in which each eligible row is clean with its proof and no other row says anything, or no row was eligible. It keeps USB off and the memory locked for no safe answer, a stale generation, a fenced row, a row without its proof, with a line, an eligible row without an answer, or an answer of another row | `release-without-terminal-proof`, `release-without-irq-proof`, `restart-terminal-fence`, `accept-fence-with-irq-proof`, `accept-a-virtualized-line`, `accept-a-partial-result`, `accept-an-extraneous-row`, `want-an-answer-of-every-row`, `release-stale`, `release-pending` |
| 22.7, the notices (`initmodel.py`, `ctmodel.c`) | Windows 3.0: said once, after DOS's start, which is waited for; under /WIN without one. Nothing where a controller did not start again, where DOS had none, after the limit, or after a clean exit of Windows. A stop that is not proved clean: said past the closed gate, which is closed again | `forget-the-notice`, `stop-at-a-wait`, `ask-past-a-closed-gate`, `leave-the-gate-open`, `forget-that-usb-stays-off`; ctalter's seven of the notices |
| 19.2, the letters | Kept at 1605h and at each tick while the stop runs and until the V86 entry is published or the offer declined; given up at 1605h without an offer | `letters-cleared-at-1605`, `letters-cleared-by-a-tick`, `letters-cleared-before-the-answer`, `letters-kept-from-windows`, `letters-kept-without-an-offer` |
| 21.2, the route | DOS's route before the stop, the closed route after an accepted 1605h, DOS's again at 1606h | `omit-reset-at-1605`, `repeat-reset-at-publish`, `keep-control-at-exit`, `omit-closed-route` |
| 22.10, the mouse driver | It looks for the VxD in enhanced mode in the normal build | `drv-without-the-endpoint` |

`vxdalter.py` rejected 133 altered copies, the 13 of the transfer path among them,
and those 13 again in the diagnostic form. `ctmodel.c` passed 1,134 checks and
`ctalter.py` rejected 320 altered copies. The hand-over suite of `initmodel.py`
rejected 79 altered copies and 39 more of the memory and the result. `enhinalt.py`
passed.

Both forms of both images were linked as the build links them. Each normal image
has exactly its units, no diagnostic symbol and no marker, and the altered images
were refused; the calls of all four are those of their lists. By NASM's map the
normal shell's resident part ends at `7F7Ah` (32,634 bytes) and the diagnostic one's
at `818Ah`; before Phase 7's disks they ended at `85E2h` and `8936h`. INIT's buffer
starts at `E3E0h` in the normal shell, which leaves 3,104 bytes of the 64 KB segment
after its 4 KB.

## Task 7.4 forwarded disk requests on the build host

These are build-host readings of record 0010, sections 9 and 21, at
rdc-usb-core `1703a411` (contract 0.47) and rdc-usb-function-drivers
`fe22b2bc`. No guest was run, and no full build.

`tests/win386/diskmod.c` passed its 27 scenarios and `diskalt.py` rejected its
50 altered copies, each in the scenario named for it.

| Record rule | Host assertion | Altered copies |
| --- | --- | --- |
| 9, the letter goes on | Read, write, write with verify, both generic IOCTL queries, flush, stop and close. The unit is unmarked for the same disk, whichever stick comes first, and a request waits for it | `answer-before-the-disk-is-back`, `letter-to-its-likeness`, `changed-for-the-same-disk`, `leave-the-units` |
| 9, a disk that does not come back, or comes back changed | A disk back at its place is served at once, also beside a reader that never settles. The wait for another ends once the devices have settled, or at its limit; a changed volume is refused every write, and no byte of it changes | `decide-at-once`, `wait-for-ever`, `wait-when-all-are-back`, `serve-once-settled`, `letters-before-the-look`, `same-for-another-volume`, `drop-a-write-as-done` |
| 9, the BIOS disks | INT 13h reads and writes over several pieces, the carry, the functions of the resident service, a disk gone | `carry-left-clear`, `second-piece-at-the-first`, `short-edd-packet`, `edd-into-the-driver` |
| 9, the place | A copy of DOS's stick by every byte, on another port, comes 1.5 s before it: a write that waited from the start is made on DOS's stick alone, by letter and by BIOS number. DOS's stick on another hub port, at a port not known, with two rows alike or with a first sector that cannot be read, and a stick of the same make and volume in its socket: not written. A BIOS disk in that socket with another identity: not served | `letter-at-any-port`, `letter-at-any-hub-port`, `letter-without-a-place`, `a-letter-each-for-equal-rows`, `serve-a-bios-twin`, `serve-a-bios-disk-moved`, `serve-another-bios-disk` |
| 9, a disk DOS served over UAS (`tests/dos-host/ctlink.c`, `uasmodel.h`) | One device, first bound by the DOS driver over UAS, then as the VxD binds storage: over Bulk-Only with the same identity, logical unit, size and sector. One with no Bulk-Only setting, or with it on another setting than the default, gets no slot, no command and no write; `missed` of `diskmod.c` is what DOS then sees | None; uasalter's `no-usb-identity` alters the identity both use |
| 21.2, a call that is inside when the entry closes | It is answered, and nothing is written into the driver's own memory | `late-call-into-the-driver` |
| 21.2 and 21.3, one request | A stick pulled during a write, a command that never ends, a VM that ends, a nested call: an error, the buffer kept, nothing written to a VM that ended | The rest of `diskalt.py` |
| 21.3, the stop | The caches written with the controllers running and the entry withdrawn; a failed cache, a disk gone before it was asked or a request that never ends gives no clean exit | `forget-an-absent-slot`, `watch-before-the-flush`, `flush-with-the-entry-open`, `forget-a-failed-flush`, `flush-beside-a-command` |
| 21.1, the stubs | `tests/dos-host/initmodel.py`: a published entry is called with its selector by Strategy and by a served INT 13h, on a stack given back whole, and not called without one. Strategy on the closed route answers 8102h, clears the count of 04h, 08h and 09h only and leaves `reqptr`; Interrupt changes nothing; the accepted 1605h selects the closed route with and without an offer. `tests/dos-host/shellvec.py`: DOS's flags and registers | `strategy-never-forwards`, `int13-never-forwards`, `closed-strategy-stores-reqptr`, `closed_route_reads_reqptr_in_interrupt`, `omit-closed-route`, with `repeat-reset-at-publish` |
| 9, the first sector's CRC | `tests/dos-host/blkmodel.c`: known once read, followed by a write, not known after a failed one, with 512- and 4,096-byte blocks. `tests/dos-host/ctmodel.c`: carried for a mounted unit and a BIOS disk | fsalter "the first sector's CRC not kept", "the CRC of any sector kept", "a failed write's sector taken as known"; ctalter's three of the first sector |
| 21.5 obligation 4, the 64 KB block | `tests/dos-host/cdmodel.c`: a READ block above 64 KB, a READ of no blocks with data and a length that is not whole blocks are refused before dispatch, and a READ(12) of 64 KB blocks is dispatched | cdalter "packet: a READ block above 64 KB refused before dispatch" |
| 21.5 obligation 10, sense | `cdmodel.c`: descriptor format taken apart; padding past the additional length absent; ASC within the length and ASCQ past it; an unknown response code is no sense | cdalter "sense: padding past the additional length is absent", "sense: ASC within the length, ASCQ past it", "sense: descriptor format taken apart" |

The stop's model passed 27 scenarios and rejected 35 altered copies, and
`shellvec.py` rejected 73. RDCUENH.386 links, and its header, dispatch and import
checks pass.
