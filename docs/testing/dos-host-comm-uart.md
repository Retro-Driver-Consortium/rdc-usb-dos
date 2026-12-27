# The communications driver's UARTs

Host readings for design record 0016, sections 5.3 and 5.7, step 7a of
section 13.3 (roadmap task 14.9). The source is built into the host model.
The driver and its NASM interrupt entry are later steps.

| Item | Built or exercised |
|---|---|
| `src/comm/rdcucomu.h` and `src/comm/rdcucomu.c` | UART probe and register save and restore, DCB programming, bounded interrupt service, FIFO and byte transfers, modem outputs and break, and the queue timer and transmit restart. Port access uses callbacks. The caller owns the vector and PIC and serializes access to the port and queue. It masks the port's IRQ at the PIC before probing and accounts for any latched request before restoring the previous mask. |
| Register and DCB rules | Windows 3.1 DDK COMM sample, `286/COMM`, as identified in [comm-exports.md](comm-exports.md). `INS8250.INC` gives the register layout, including the MSR delta bits and OUT2. The Windows 95 DDK's `COMM/SAMPLES/SERIAL/INS8250.INC` also identifies IIR bit 7 as the FIFO enable indication on both 16550 versions and bit 6 as specific to the 16550A. `IBMSETUP.ASM`'s SetCom300 gives the indexed divisors and integer division for numeric baud. LCR's stop bit selects 1.5 stop bits with five data bits and two with wider words. On Windows 3.0, the stock driver's DCB sweep and its DDK's `IBMCOM.ASM` (`SetCom300` and `SetCom400`) give numeric baud from 2 to 19200 and acceptance of five data bits with `StopBits=2`. RDC retains the requested value and programs 1.5 physical stop bits. The Windows 3.1 path keeps its numeric minimum of 3, indexed divisors and `IE_DEFAULT` for five data bits with `StopBits=2`. Open requires both queues. |
| FIFO | The 16550A uses the DDK's 14-byte trigger when FIFO use is permitted. The original 16550 runs in byte mode while open. Close restores the saved FIFO enable bit on either chip. FCR is write-only, so close selects the DDK's trigger when restoring an enabled FIFO. |
| `tests/dos-host/comumodel.c` | Models the 8250 without scratch, 16450, original 16550 and 16550A, plus absent and stuck ports. Checks cover the IER mask with OUT2 set and clear, including each of the four interrupt enable bits on its own, DLAB and LCR restoration in the idle check, probe and register restoration, IER and LCR at the instant OUT2 is restored, the caller's masked window for a modeled falling OUT2 edge, and reassertion of a pending UART interrupt, FIFO resets and trigger levels, character timeout, errors both with and without a byte, IRQ priority and bounded IRQ service with a timer retry, lost THRE, break, modem edges and holds, and flow control. |
| `tests/dos-host/comualter.py` | Each altered copy must match exactly one source span, build a fresh executable and fail a model assertion. |

In the Windows 3.1 DDK's `IBMSETUP.ASM`, `Terminate` masks the IRQ,
generates a loopback receive request with receive interrupts enabled,
clears OUT2, then unmasks the IRQ to service that request. The extra edge
from lowering OUT2 with no pending IIR source is a conservative model
assumption. The IER-before-OUT2 order follows `InitCom60`. PIC masking
is the caller's contract.

## Checks run

| Check | Result |
|---|---|
| WSL GCC with `-m32 -std=c89 -pedantic -Wall -Wextra -Werror` and Open Watcom 2 `wcl386 -bt=linux -l=linux -wx -we` | 229 checks, 0 failures with each compiler. The Windows 3.0 cases check initial and live DCB settings, accepted endpoints and rejected rates, and restoration of the divisor and framing. |
| `comualter.py` with GCC and the Open Watcom 2 Linux build flags | All 66 altered copies compiled and failed a model assertion with each compiler. The Windows 3.0 copies reject the accepted five-bit frame, drop the version when applying the queue DCB, or restore the UART using the Windows 3.1 rule. The idle-check copies cover busy and idle ports with OUT2 set, the IER mask, clearing DLAB for the IER read, and restoring LCR. The receive-data and THRE enable omissions must fail their respective single-bit checks. |
| `scripts/check-text.py` with `python -I -B` | 929 files with ASCII and CRLF, 31 self-test cases in the tree check and 32 in the separate `--self-test` run. |
| `scripts/check-lists.py --check` and `--lint` with `python -I -B` | 79 ticked tasks, all summaries agree, 0 lint findings. |

## Earlier host checks

| Check | Result |
|---|---|
| `comualter.py` with WSL GCC and Open Watcom 2's Linux host flags | Each of the earlier 54 copies compiled and failed a model assertion with both compilers. A command that returned success without writing an executable was rejected even with an old executable present. |
| Open Watcom 2 `wcl386 -wx -we`, Linux and NT host targets | 191 checks and 0 failures in each executable. The NT executable was cross-built from WSL and run on Windows. |
| Open Watcom 2 `wcc -ms -wx -we` | UART and queue objects compile for 16-bit Windows, and the UART object compiles for 16-bit DOS. |
| Shared queue regression | `comqmodel.c` passed all 447 checks with WSL GCC, and `comqalter.py` caught all 94 altered copies with Open Watcom 2's Linux host flags. |
| Standalone UART object, WSL GCC with the same flags plus `-ffreestanding -fno-stack-protector -fno-pic -fno-pie` | Builds cleanly. `nm -u` shows only queue API references. |

From the repository root in WSL, with `work` set to an existing writable
directory, the GCC model and altered copies can be run with:

```sh
gcc -m32 -std=c89 -pedantic -Wall -Wextra -Werror -Isrc/comm \
    tests/dos-host/comumodel.c -o "$work/comumodel"
"$work/comumodel"
python3 -B tests/dos-host/comualter.py --src src/comm/rdcucomu.c \
    --work "$work/alter" -- gcc -m32 -std=c89 -pedantic -Wall -Wextra \
    -Werror '-I{inc}' "-I$PWD/src/comm" "$PWD/tests/dos-host/comumodel.c" \
    -o '{exe}'
```

Both build scripts contain the model and altered-copy steps. The full builds,
guest runs and physical UART readings are outside this record.
