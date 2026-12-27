# 0044. Workers for the DOS build's altered copies

The DOS build runs independent altered copies with a per-suite worker limit.
The initmodel, vxdalter and ctadapt suites default to one worker. The
measured four-worker runs gave these suites less than a 20 percent reduction
in elapsed time. The other suite defaults are four workers. DOSJ sets the
limit when present, followed by the build or suite argument. One worker runs
the copies in sequence. The build waits for each suite's verdict.
Earlier one- and four-worker readings were 33.32 and 32.76 seconds for
initmodel, and 153.46 and 219.31 seconds for ctadapt with an 18-second model
run limit.

Each copy owns its assembly and compiler outputs, working folder and compiler
temporary files. The loader uses processes for its Python interpreter work.
Suites that compile and run host models can use threads to supervise the child
programs. The unchanged model is still checked, and each altered copy must
meet its suite's original rejection rule. A copy that passes, times out, or
reports a worker error fails the suite. Normal results identify every copy.
A separate copy deadline reports a stuck worker even if a process launch
never returns to the program timeout. The PowerShell workers have a copy
deadline in addition to their existing model run limit. Those two model
suites count a deliberately looping altered model as a rejection at their
existing run limit.

Give each Python child program 600 seconds and each copy 900 seconds by
default. The installer suite builds and runs copies in separate phases, each
with 900 seconds per program and 1200 seconds per copy. On a build host using
four workers at BelowNormal priority, its unchanged model passed but the first
altered copy exceeded the former 120-second program limit. Use six times the
standalone serial seconds per copy as a sizing guide, with a floor of 300
seconds and extra headroom for host load and slow individual copies. The TSC
runner keeps 600 seconds per program and a copy deadline of twice the program
limit plus 120 seconds because it supervises a build and a run separately.

DOSJ_TIMEOUT_SCALE is a positive finite decimal multiplier, default 1.
It scales the program and copy deadlines in the Python runner, including
suite-specific limits, and the PowerShell copy deadlines. The TSC runner
uses the same scale for its program limit, and the VxD build applies it to
the outer limit for the altered suite. The PowerShell adapter and glue
models still use -TimeoutSec to decide when a looping model is rejected.

Verify the installer and Windows installer runners with their ordinary
fixtures, and check that fractional scales reach the program timeout and
the copy watchdog.

On the Windows host a launch sometimes stalled inside process creation,
including in a serial pipe-model run. Trials of existing images with pipes,
file output, and two scratch locations completed. The cause of the earlier
stall remains unknown. The CT suites keep four copy workers by default
and allow two newly linked models to run at once on Windows. Their output
goes to a file in each copy's folder. DOSJ_CT_LAUNCHES overrides the launch
limit for both CT suites. With Windows Defender stopped, two single ctalter
runs used four workers and matched all 215 verdicts. The two-launch run took
117.09 seconds and the four-launch run took 127.36 seconds. The launch
limit stays at two.

The VxD suite builds a private host model in each copy's directory. The
layout and package headers are prepared before the copies and read by them.
The driver targets are outside the worker loop. On Windows, long starts of
freshly linked models held the shared process-launch lock and delayed other
workers. A model start took 17.71 seconds in the first four-worker profile.
In a repeat profile, the Windows process-creation call itself took up to
6.12 seconds for a model. The cause of the delay inside Windows remains unknown.

Each row gives two Windows wall-time readings in seconds. All runs gave the
same verdicts and diagnostics for 83 altered copies.

| Output capture | Workers | First | Second |
|---|---:|---:|---:|
| Pipes | 1 | 37.55 | 51.10 |
| Pipes | 2 | 39.86 | 33.86 |
| Pipes | 4 | 58.62 | 35.66 |
| Copy-local files | 1 | 33.20 | 45.93 |
| Copy-local files | 4 | 37.75 | 20.19 |

The file-output trial still had a model process-creation call of 8.92 seconds
with four workers. The four-worker readings varied with both capture methods.
The suite keeps pipe capture and defaults to one worker.

The loader's altered-copy model reuses a previously interpreted CRC loop
when the loop instructions, input bytes, registers and flags match. It
preserves the instruction count, including the model's step limit. Workers
first try cases that recently rejected an altered copy. A copy which survives
those cases still runs every other check.

Compare the normal inputs with one and four workers and check that a copy
which passes the model still makes both runs fail. A timing switch for the
build host reports the wall time for each altered-copy suite.

## Installer copies by section

In a single reading at commit `b0ce628a` on the Windows build host, the
installer test took 320.6 seconds. The orchestration section took 318.6
seconds. The other sections took about 2 seconds together. Later, with
Defender's real-time protection off, one whole run of the program built from
commit `0f541f29` took 73 seconds and gave the same output as the program
from commit `b0ce628a`.

The whole-program pass of all 113 copies took 2785 seconds with `--jobs 8`
on that host. The default pass took 87 to 227 seconds there, the lowest
and highest of three readings. Each included the clean whole run. The
host's other load varied between readings. At commit `0f541f29`, both
passes caught all 113 copies and their per-copy verdicts and expected failed assertions matched.
The default pass at commit `e2d5a302` gave the same per-copy verdicts and expected failed assertions.

Each altered copy runs every section where the clean run makes its expected
check. Each set of sections must pass alone in the unaltered program.
A copy runs the whole program if its section set fails alone or if the map
has no match for its expected check. Every copy runs and must fail its
expected check.

A map supplied with `--map` must come from a completed whole run of the
same unaltered test on the same fixtures. A whole run writes the required
trailer only if every check passes. The trailer confirms only that the file
is complete. The caller must ensure the map is current.
The test buffers the check rows and opens the map after all selected sections
finish using their working files.
For selective runs, keep a supplied map outside `WORK/base`, where the
runner clears numbered folders. If a clean section folder cannot be cleared
or created, the runner reports the failure and runs its copies over the
whole program.
Use `--full` or `DOSJ_ALTER_FULL=1` to run every copy over the whole program.
Both forms skip checking the map location, reading the map and generating it.
For each change, check that the default run and `--full` agree for every copy
on whether it is caught and on the expected failed assertion.
Host comparisons found that the output with `FIXTURES` and an optional
`OUTDIR`, with neither new switch, is identical to the earlier program's
output. At commit `0f541f29`, the host checks also covered `--only`, `--map`,
and exit status 2 for an invalid `--only`.
