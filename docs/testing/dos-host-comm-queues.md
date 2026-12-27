# The communications driver's queues, flow control, events and notifications

What was run for design record 0016, section 5.4 (the first part of roadmap task 14.9; questions 855 to 857), and what was read. Host-only so far; the first run found four defects, each fixed. **Not read yet in a guest:** the driver that uses this file is not built.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/comq`, from `dev`: `src/comm/rdcucomq.h` and `src/comm/rdcucomq.c` (written new; no Windows header and no C runtime call), `src/comm/README.md`, `tests/dos-host/comqmodel.c`, `tests/dos-host/comqalter.py`, a step in `scripts/build.ps1` and `scripts/build.sh`, a row in `docs/architecture.md`, and questions 855 to 857 and task 14.9's "Begun" in `docs/roadmap.md` |
| The rules | Windows 3.1's DCB, COMSTAT, `CE_*`, `EV_*`, `CN_*` and `IE_*` and the rules of the receive and transmit paths were read from the Windows 3.1 DDK's COMM driver sample (`286/COMM`: `DataAvail`, `LineStat`, `$SNDCOM`, `MSRWait`, `XmitEmpty`, `$SETCOM`, `$ENANOTIFY`, `$EVT`, `$EVTGET` and `TimerProc`) and its "Communications Driver" chapter (`DDAG31.TXT`); each rule in `rdcucomq.c` names the routine it came from. Nothing of WINUSB 1.4-pre's `wincomm.c` was copied; design record 0016, section 5.4, lists the three faults of it that this file does not have |
| `tests/dos-host/comqmodel.c` | 447 checks over the DCB's and COMSTAT's sizes, offsets and flag bits, the queues and their counts, `CE_RXOVER` and `CE_OVERRUN`, the receive filters, XON and XOFF both ways with `XonLim` and `XoffLim`, RTS and DTR as receive flow, DCB changes made while the far end has been asked to stop, the CTS, DSR and RLSD holds with the DCB's three time-outs, the event edges apart from the lines' states, the three `WM_COMMNOTIFY` causes and their re-arming, and every DCB field's least and greatest |
| `tests/dos-host/comqalter.py` | 94 altered copies, one rule each; each alteration's text was checked to occur exactly once in `rdcucomq.c` |

## The checks

| Check | Read |
|---|---|
| `scripts/check-text.py` | 607 files, ASCII with CRLF line endings; its 28 self-test cases |
| `scripts/check-lists.py --check` and `--lint` | 32 ticked tasks, every summary sentence agrees; 0 findings |
| `scripts/arrival/arrival.py check` | 73 files, 225,466 code tokens and 11,836 script lines compared, 0 permitted regions, 0 differences; the exact comparison 73 files, 41,236 lines, 0 differences |
| `scripts/arrival/dosranges.py check` | 20 files, 535 ranges, 862 edits, 0 failures; the 30 adapted files compared, 0 differences (no file of it changed) |
| The 94 altered copies' texts | Each occurs exactly once in `src/comm/rdcucomq.c` (a check of the source and the alteration list) |
| `tests/dos-host/comqmodel.c` compiled and run under gcc 32-bit C89 (`wslcc.py`: `-m32 -std=c89 -pedantic -Wall -Wextra -Werror`) | 447 checks, 0 failures, exit 0 |
| `tests/dos-host/comqalter.py`'s 94 altered copies, each compiled and run the same way | all 94 compile and fail as they must; none compiled and passed, none failed to compile |
| `tests/dos-host/comqmodel.c` built by Open Watcom 2's `wcl386` with the flags of `scripts/build.ps1` (`-wx -we`) and run | 447 checks, 0 failures, exit 0 |
| `comqalter.py` run with `wcl386` as `scripts/build.ps1` runs it | 94 altered copies, 0 not failed as they must |
| `tests/dos-host/comqmodel.c` built by MSVC 6 (`/W3 /WX`) and run | 447 checks, 0 failures, exit 0 |
| `src/comm/rdcucomq.c` compiled by Open Watcom 2's 16-bit `wcc -ms -wx -we`, and a probe of `rdcucomq.h` under it | compiles clean; the probe's compile-time checks hold: the DCB 25 bytes with each member at WINDOWS.H's offset (`BaudRate` 1 to `TxDelay` 23), the COMSTAT 5 bytes with `cbInQue` at 1 and `cbOutQue` at 3 |

## Windows 3.0 UART baud validation

The Windows 3.0 DDK's COMM sample (`IBMCOM.ASM`, `SetCom300`) and the
stock COM1 capture give a numeric range of 2 through 19200 inclusive.
The UART selects this rule for both DCB validation and application.
The shared queue path keeps the applied DCB when it rejects an invalid
rate. The model checks both endpoints, values just outside them, and
rejection of an indexed rate.

| Check | Result |
|---|---|
| WSL GCC 32-bit C89 and Open Watcom 2 Linux host builds | 461 checks, 0 failures per compiler. |
| `comqalter.py` with both compilers | All 104 altered copies compiled and failed a model assertion per compiler. |

## What the first run found and fixed

Four defects, each fixed in the same round (the first run's 36 failing checks): the `COMSTAT` flags were `unsigned char` bit-fields, which C89 does not have (a GCC extension; now `unsigned`, as the DCB's flags already were); the holds held a HIGH line instead of a LOW one and missed a line's HIGH-to-LOW edge (`hold_mask`, `rdcu_cq_setdcb` and `rdcu_cq_modem`); five model checks read a byte before the error it carried was cleared by `stacom`, contrary to the header's `rdcu_cq_rec` (an error waits, answered -1); and the two XON guards, one in `rx_xon_check` and one in `flow_xon`, hid the "XON sent without an XOFF" altered copy, now one gate in `flow_xon`.

Found later and fixed: the COMSTAT and the DCB are byte-packed exactly as WINDOWS.H packs them, so Windows' own structures can be passed and filled in place; the DCB's WORD members are 16 bits in every build, and each flag keeps Windows' bit (`fBinary` bit 0 to `fDummy2` bit 15); and a received XON is acted on even while the receive queue is full, so an XON still clears the hold the XOFF asked for before the fullness guard drops it. Each is held by its own checks: the two structures' sizes and offsets in `comqmodel.c`, and the full-queue XON its own altered copy.

Found later and fixed, the receive flow across a DCB change: an XOFF already sent was not answered by its XON once a DCB cleared `fInX` (the XON was gated on the DCB of the moment, not on the XOFF sent, as `RecCom47` gates it), so the far end stayed stopped; the XON and XOFF characters were read from the DCB when sent, so a DCB change could send a character the far end was not waiting for; a line whose flow a DCB cleared stayed owed and was raised later over the application's `CLRDTR` or `CLRRTS`; `fInX` enabled after the queue had passed the XOFF point, or on a full queue that takes no byte to ask with, never asked the far end to stop; a DCB raising `XonLim` to the count, and new queues from `rdcu_cq_setque`, did not release what was owed; a second XOFF asked for while the first one's XON still waited to be sent took the one flow slot, so that XON was lost and the far end stayed stopped; and a flush of the receive queue left `CN_RECEIVE` spent, or still due for the bytes flushed, so no further receive notification came. Now the XOFF takes its own character and the XON that answers it when it is asked for, the XON follows any XOFF sent, an XON not yet sent is withdrawn and owed again when the queue asks for an XOFF once more (the far end is still stopped), an XOFF not yet sent is withdrawn when the queue drains (no XON is then owed), a DCB change brings the lines, the XOFF and the release into line with the new DCB at once, and the flush arms the receive trigger again and drops a receive cause still due. Then, the same class on the other paths: new queues from `rdcu_cq_setque` on an open port kept the XOFF point of the old queue's size (a smaller queue overflowed without ever asking the far end to stop) and triggers past the new size; a read that brought the count below the receive trigger left a receive cause still due for the bytes read, which, given later, spent the armed trigger on an empty queue; and an XOFF received under `fOutX` kept the output held after a DCB cleared `fOutX`, when no XON could release it any more. Now new queues take the XOFF point and the triggers from their sizes and drop a receive cause due for the old queue, a read below the trigger drops the cause still due, and a DCB without `fOutX` releases the hold of an XOFF received (the application's `SETXOFF` stays until `SETXON`). And the notifications' re-arming: a trigger of 0 (what a trigger past a queue of ten bytes or less becomes, at the enable or with new queues) had no count below it, so `CN_RECEIVE` was given once and never again, and `CN_TRANSMIT` never; and a transmit cause still due when the trigger was armed again was given later and spent it. Now an emptied receive queue always arms the receive cause (the read, the flush and new queues share one rule), the transmit cause of a trigger of 0 is armed by any byte queued (and at the enable when bytes are already queued) and is due when the queue empties, so one byte at a time, even on a queue of one byte, gives a notice at each emptying, and a transmit cause still due is dropped when its trigger is armed again. Last, the end of the input: an `EofChar` seen in text mode stayed latched after a DCB set `fBinary`, a flush of the receive queue or new queues, so every later byte was dropped as `CE_RXOVER`; now each of the three forgets it. `comqmodel.c`'s DCB-change, flow-slot, flush, read, queue-size, `fOutX`, trigger and end-of-input cases and 29 new altered copies hold each.

## Not run

The whole build, which the DOS batch's build runs, was not run here: `scripts/build.ps1` builds and runs `out\dos\comqmodel.exe` and then `comqalter.py` with the altered copies, and `scripts/build.sh` does the same under Linux; their counts belong to the batch build's log. The host test and its altered copies were built here with the same `wcl386` commands, and the host test once with MSVC 6 (above). The DCB's flag bits under the 16-bit compiler are not checked at compile time (the probe checks offsets and sizes only); `comqmodel.c` checks each flag's bit on the build host.

The follow-up [dispatch record](dos-host-comm-dispatch.md) records the driver rebuild and replay of the earlier Windows 3.0 COM1 captures.
