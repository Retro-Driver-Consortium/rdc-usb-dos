# Windows 3.x communications driver UART interrupt entry

Design record 0016, step 7b, and roadmap task 14.9. Build-host readings
for the interrupt entry and vector helpers. Step 7e integrates them into
`RDCUCOMM.DRV` and tests Windows delivery and task switching.

| Host reading | Observed |
|---|---|
| NASM 3.02 and Python 3.14 on Windows, `tests/arith/comisrtest.py` | 6,067 checks, 0 failures. All 49 altered copies assembled and failed. The OMF object is 2,496 bytes and the flat interpreter image is 2,146 bytes. |
| Zero-segment vector regression, `tests/arith/comisrtest.py`, NASM 3.01 and Python 3.14 on WSL | 6,407 checks, 0 failures. All 55 altered copies assembled and failed. The OMF object is 2,587 bytes and the flat interpreter image is 2,212 bytes. |
| Initial step 7b link probe, Open Watcom 2, 16-bit large model | The OMF object linked into a Windows DLL probe with a far cdecl wrapper, the UART and queue C objects, and the 16-bit arithmetic helpers. The map gives 848 bytes of `_COMIRQ` code and 1,284 bytes of `_DATA`, including the 1,024-byte interrupt stack. Disassembly of the C wrapper reads the far pointer's offset and segment at BP+6 and BP+8 and returns with RETF. |
| `i86.py` arithmetic and machine self-tests | 0 failures. The machine checks byte port I/O with immediate and DX ports, far CALL and RETF, live IF changes and segment pushes and pops. |
| `tests/arith/ser14test.py`, same NASM and Python | 16,702 checks, 0 failures, all 11 altered copies refused. |
| Initial step 7b run of `tests/dos-host/comumodel.c`, Open Watcom 2 on Windows | 197 checks, 0 failures, including the C timer drain and its return to idle. |
| `scripts/check-text.py`, including its separate self-test | 909 ASCII and CRLF files, 31 self-test cases in the tree check and 32 in the separate run. |
| `scripts/check-lists.py --check` and `--lint` | 79 ticked tasks, all summaries agree, 0 lint findings. |

The Windows 3.0 parity rebuild repeated the WSL ISR and INT 14h
regressions with NASM 3.01 and Python 3.14. The ISR passed 6,407 checks
and refused all 55 altered copies. INT 14h passed 16,702 checks and
refused all 11 altered copies. See the
[dispatch test record](dos-host-comm-dispatch.md) for the reactivation
cases.

The interpreter models DOS INT 21h vector get and set, PIC ports 20h,
21h, A0h and A1h, and the C service's far call and return. It checks all
15 IRQ entries, both initial states of each mask bit, unrelated mask bits,
DOS call ordering, vector replacement and restoration, and reopen.
Slave installations start with master IRQ 2 both masked and unmasked.
Overlapping slave hooks and a direct IRQ 2 hook exercise cascade ownership
and restoration in both close orders.

Both IRQ 3 and IRQ 4 are exercised with two pending ports, either port
alone, neither port, and a later visit that reasserts the first UART. The
last permitted sweep is exercised both idle and productive. The model
checks that the entry sets both retry bytes only on a productive final
sweep, covering both chaining and the masked line's specific EOI and
IRET. An altered copy that skips the writes only on the masked path is
refused. The model also checks independent vectors and a reentry
injected from the C trap. The trap checks the port pointer, DS, the
private stack, DF and IF.

The saved mask bit and vector segment assign EOI ownership for idle
and claimed walks. An originally masked line or a zero saved segment
gets a specific EOI from RDC and returns by IRET, with one command on
the master for a master IRQ or two commands in slave-then-master-cascade
order for a slave IRQ. The old handler on a masked line is modeled as
IRET only. An originally unmasked line with a nonzero saved segment
chains with zero RDC EOIs. Its old handler is modeled as issuing a
non-specific EOI on each applicable PIC before IRET. The previous
handler on an unmasked line must acknowledge every interrupt it receives,
even if its own sweep finds no work. The DDK sample can chain without EOI when its own sweep
finds nothing (IBMINT.ASM 257-290), which can leave an IRQ claimed by
RDC in service. Sending EOI before chaining can let the previous handler
clear a different in-service level. An idle IRQ on an originally masked
line needs the RDC EOI because the old vector can return without
acknowledging it.

With IRQ 4 initially unmasked and its vector at 0000:0000 or 0000:1234,
both idle and claimed deliveries send the specific EOI and return by
IRET. The model traps any jump to the absent handler. For each vector,
it checks that last close and detach-all with the port still open put
back the vector as found and restore the saved mask bit. It also checks
that detach-all after close leaves the original vector in place and
that no vector points into the driver code.

The step 7e guest readings in standard and 386 enhanced mode must each
include a line left unmasked at install by a serial mouse driver on the
same IRQ. Check that the PIC's in-service bit for the delivered IRQ
clears afterward, including when only RDC claims the IRQ.

**Unmasked line at open: trust, or refuse?** Open for the maintainers.
Recommended is to trust the previous handler with the stated install-time
precondition. If it cannot be met, refuse the install. The alternative
policy leaves all unmasked lines unhooked.

The model keeps both PICs' in-service bits across deliveries. On IRQ 4
and IRQ 12 it seeds lower-priority bits and checks that a claimed
delivery and then an idle delivery each clear only their own active
bits. The test finishes the background interrupts and checks that both
ISRs are empty. The trace checks the number, kind and order of the EOI
commands for each delivery. Altered copies that chain an idle masked
line or acknowledge an unmasked line before chaining are refused.

IRQ 7 and IRQ 15 exercise the ISR read and IRR selection on real and
spurious delivery with both saved mask states. Spurious IRQ 7 sends
no EOI, and spurious IRQ 15 sends only the master cascade EOI.
The chain gets the original frame, registers and
live entry flags. The modeled flag checks cover CF, ZF, SF, OF, DF and IF.
The machine does not keep PF, AF or TF.

From the repository root, run
`python -B tests/arith/comisrtest.py --nasm EXE --work DIR` with the kit
executable and a writable directory. Both build
scripts assemble the OMF and interpreter forms and run the suite beside
the UART register model.
