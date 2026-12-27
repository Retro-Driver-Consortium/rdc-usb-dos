# comm

The Windows 3.x communications driver, `RDCUCOMM.DRV` (Phase 14; design record 0016, sections 5.1 to 5.8; the folder decided by question 552). The shared queues are in section 5.4, the UART register code and interrupt entry are in steps 7a and 7b, and the portable dispatch is in step 7e. The driver, printer ports and installer are parts of tasks 14.9 to 14.11.

| File | What it is | From |
|---|---|---|
| `rdcucomq.h` | The interface and the state: Windows 3.1's DCB, COMSTAT, `CE_*`, `EV_*`, `CN_*` and `IE_*` with Windows' own field names, and one `struct rdcu_cq` a port keeps. No Windows header is included and no C runtime function is called, so the same file builds into the 16-bit driver with no library and into the host test | Written new here; the values and the two structures are `WINDOWS.H`'s |
| `rdcucomq.c` | USER's receive and transmit queues and their counts; the receive filters (`fNull`, `fPeChar`, `EofChar`, `EvtChar`, the byte-size mask) and `CE_RXOVER` and `CE_OVERRUN`; XON and XOFF both ways with `XonLim` and `XoffLim`, and RTS and DTR as receive flow; the CTS, DSR and RLSD holds with the DCB's three time-outs; the event word's edges kept apart from the lines' states; the three `WM_COMMNOTIFY` causes, each once until armed again; the DCB's field bounds. No call waits: a held output returns no byte and the byte stays queued | Written new here from the Windows 3.1 DDK's COMM driver sample (`286/COMM`: `DataAvail`, `LineStat`, `$SNDCOM`, `MSRWait`, `XmitEmpty`, `$SETCOM`, `$ENANOTIFY`, `$EVT`, `$EVTGET` and `TimerProc`) and its "Communications Driver" chapter (`DDAG31.TXT`), as each rule in the source names |
| `rdcucomu.h` | One UART's base, IRQ, type, register access callbacks, saved registers and queue, with the calls the driver makes under its interrupt exclusion | Written new here (design record 0016, step 7a) |
| `rdcucomu.c` | Port and FIFO probe, register save and restore, DCB programming, interrupt service, modem outputs, break and lost-transmit-interrupt recovery | Written new here using the Windows 3.1 DDK COMM sample's register definitions, divisor table and interrupt rules |
| `rdcucomi.asm` | The fixed UART interrupt entries and DOS vector install and remove calls. The entry walks the port records for the IRQ, calls the C service and acknowledges the PIC | Written new here from the Windows 3.1 DDK COMM sample's shared-port walk (design record 0016, section 13.3.1) |
| `rdcucomd.h`, `rdcucomd.c` | Portable entry points for the communications calls, host callbacks, UART discovery and lifecycle, notification delivery and dispatch by port kind | Written new here using the Windows 3.1 DDK COMM interface; design record 0016, step 7e |
| `rdcucomm.c` | Windows Pascal exports, BIOS and profile settings, DOS vector callbacks, the SYSTEM timer and USER notifications | Written new here using the Windows 3.1 DDK COMM interface and retail export ABI; step 7e part 2 |
| `rdcucoml.asm` | NE library entry, BIOS selector and machine query, and register-saving SYSTEM timer entry | Written new here; design record 0016, section 13.3.2 |
| `rdcucomm.lnk` | The shared ordinal export and explicit import directives for module `COMM` | Design record 0016, section 5.2 |

The task-side dispatch builds with `-zu` and uses resident storage for
callback arguments. Its host can refuse the first IRQ hook through
`line_ok`. Standard-mode suspend drains the UART transmitter before
handing its vector back. Close and suspend keep the vector installed
through delivery of any pending OUT2 edge. Block I/O releases interrupt
exclusion between groups of up to 16 bytes.

Both builds link `RDCUCOMM.DRV` and check its exports, preloaded fixed
segments and imports. The printer and USB backends are steps 7c and 7d.
The installer and its documentation are step 7g.

Both builds run the queue, UART register, interrupt and dispatch tests and
their altered copies. The readings are in the
[queue test record](../../docs/testing/dos-host-comm-queues.md),
[UART test record](../../docs/testing/dos-host-comm-uart.md),
[interrupt entry test record](../../docs/testing/dos-host-comm-isr.md) and
[dispatch test record](../../docs/testing/dos-host-comm-dispatch.md).
See the [Windows glue record](../../docs/testing/comm-windows-glue.md)
for the built driver's static checks.
