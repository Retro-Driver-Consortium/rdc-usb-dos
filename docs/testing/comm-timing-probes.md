# COMM timer and printer BIOS probes

Design record 0016, sections 14.5, 14.6, 14.9, 14.10 and 14.13. The rigs
collect S1c cadence and the first S4 slice's INT 17h call-time evidence
on MS-DOS 6.22 with Windows 3.0 real and standard mode and Windows 3.1
standard mode. Each completed leg is a single emulator reading.

RDCUPT17 times sixteen LPT1 calls for each of AH=00h (write), 01h
(initialize) and 02h (status). It samples the BIOS tick at 40h:6Ch
and reads back PIT channel 0 status and count. The OUT bit locates
the half-cycle in mode 3. A pending IRQ0 is included in the epoch.
The test expects the BIOS divisor of 65,536 and a bare DOS boot.
Samples include clock-read overhead. The raw return is summarized
by its bitwise AND and OR and counts of busy (bit 7 clear) and
timeout (bit 0 set).

The native fixture uses QEMU's file-backed ISA parallel port. It can
provide ready output and its ordinary strobe/acknowledge handshake.
This rig has no backend control to hold BUSY or force a BIOS timeout.
It also records a probe-owned hook returning synthetic busy and
timeout bytes, and a separate hook which waits 9,546 PIT clocks
(about 8 ms) and then chains to the previous vector. Synthetic return
times cannot bound a real BIOS polling timeout. A controlled physical
or emulated held-BUSY fixture is still needed for that reading.

RDCUPT17 leaves the delay hook resident when run with /KEEP. The
hook recognizes a private presence query and otherwise delays LPT1
functions 0 through 2. Reboot the isolated test guest to clear it.

RDCUTIM asks SYSTEM and USER for 20 ms. Four consecutive 30-second
windows measure SYSTEM callback cadence and task delivery of its
posts, WM_TIMER cadence, and both paths with a chained LPT1 call
per task delivery. The SYSTEM callback only timestamps and posts.
The loaded SYSTEM leg makes the BIOS call in the receiving window
procedure, following section 14.6's task-side requirement. The
loaded WM_TIMER leg makes it in the WM_TIMER handler. The function
rotates among write, initialize and status. Standard mode uses
DPMI 0300h and real mode uses direct INT 17h. The presence query
must traverse the same path before measurement starts. Windows samples
the four BIOS scenarios separately before the cadence phases. The
resident hook's private selector sets the scenario and leaves the delay
and chain selected for the loaded phases.

Windows and the delay hook use PIT channel 2, mode 2, with speaker
output disabled. The Windows probe calibrates the Pentium timestamp
counter against the latched PIT and uses it to resolve complete
PIT revolutions. It checks the phase against that estimate. The
isolated fixture dedicates channel 2 to the probes. It exits Windows
after the capture. The clock code uses the 8254 read-back command and
mode 2/3 counters (Intel 8254, Control Word and Modes 2 and 3), and
the BIOS tick and printer services described in the IBM PC AT BIOS
interface. The probes measure invocation and duration for the same
interrupt vectors as the COMM driver's section 14.6 entries, with the
same DPMI frame layout and direct INT 17h register arguments. The
driver's entry itself provides the evidence for close admission and
the one-admitted-call allowance. It checks the reservation and clock
under an IRQ mask before STI immediately followed by INT.

The files report PIT cycles at 1,193,182 Hz, with extrema, count and
sum, and the rounded-down mean for BIOS calls. The host summary
converts to milliseconds, reports counts strictly above 40 and 60 ms,
and rounds the worst observed service
gap up to bytes per direction at 115,200 8N1 (11,520 bytes/s).
Observed BIOS maxima are evidence for the admitted call's slack
past the drain deadline. They do not establish a universal bound.
The probe does not read USB worker throughput or prove the idle
stream gate.

The headless rig boots with no USB driver, installs the hook, and
uses the Win16 probe as the Windows shell. It keeps the raw output
files, printer bytes, screen and overlay. QEMU uses a Pentium under
TCG with fixed instruction-count scaling. The Windows output records
its reported version and mode. The DOS command processor records its
version before Windows starts.

Cadence includes the initial gap from the phase start. The trailing
gap is reported separately as a lower bound on time without service.
Post latency is measured from the SYSTEM callback to entry into the
task handler. Dispatched, failed and unserviced posts are accounted for
within the sampling window. The trailing task gap contributes to the
burst estimate.

## Windows 3.0 real mode

A single QEMU emulator reading on MS-DOS 6.22 and Windows 3.0 real mode
(`dosser-tim-30rm-r2.log`) measured an unloaded SYSTEM callback mean
of 54.9 ms (about 18.2 Hz) for a 20 ms request, with a 55.0 ms
maximum. Post latency was 0.08-0.34 ms. The measured task gap called
for 636 bytes per direction per turn at 115,200 8N1.

The simulated busy and timeout INT 17h calls took 0.017-0.021 ms across
the DOS and Windows measurements. Native Windows AH=00h calls took
0.057-0.058 ms. Calls with the 8 ms chained hook took 8.03-8.20 ms.

## Windows 3.0 and 3.1 standard mode

Two QEMU emulator readings on MS-DOS 6.22, Windows 3.0 standard mode at
16 MB (`dosser-tim-30sm-r3.log`) and Windows 3.1 standard mode
(`dosser-tim-31sm-r3.log`), both ran to exit 0 in 15 and 28 seconds.

| Reading | 3.0 standard | 3.1 standard |
|---|---|---|
| SYSTEM callback mean, 20 ms request | 54.9 ms, maximum 55.0 ms | 54.8 ms, maximum 55.0 ms |
| Task handler mean (unloaded, user, system load) | 54.9, 54.9, 54.9 ms | 54.8, 54.9, 54.9, 54.9 ms |
| Task maximum | 55.3 ms | 55.2 ms |
| Post latency from the callback to the task | 0.08-0.37 ms | 0.09-0.27 ms |
| Failed or unserviced posts | 0 | 0 |
| Burst to cover a turn | 636-637 bytes per direction at 115,200 8N1 | 636 bytes |

The timer did not run faster than the 54.9 ms tick in either mode: the
20 ms request is served at the BIOS tick. The shortest single gaps
(41.3 ms and 4.4 ms, with 22.9 ms under system load in 3.0) are the
first interval after a phase starts, not a cadence. The trailing gap
is a lower bound, 6.2-51.0 ms.

INT 17h calls in a DOS program and in the Windows program: native
status calls 0.024-0.054 ms in DOS, 0.096-0.126 ms in 3.0 standard
and 0.109-0.147 ms in 3.1 standard; simulated busy and timeout calls
0.020-0.021 ms in DOS, 0.085 ms in 3.0 and 0.097-0.098 ms in 3.1;
calls with the 8 ms chained hook 8.04-8.20 ms in DOS and Windows,
8.1-8.5 ms at the extremes in 3.1. Under system and user load the
chained calls kept 8.10-8.14 ms with 182 calls, all in the same
status.
