# The end of a DOS box on Windows 3.1 (386 enhanced mode)

A DOS box's end stood about 100 s where no stick had a letter. The enhanced
mode driver waited at every DOS box end for its work stack, which was in a
timed wait of a device's start-up, with interrupts off, so VTD's time stood.
Fixed: the wait is made only for a machine that called a part, is bounded at
2 s, and that machine's locked memory is unlocked at its end.

Guest readings, emulator only; the time until Windows' screen after `WIN` was
typed (pictures every 10 s from 25 s):

- Windows 3.1, UHCI (hub, mouse), no stick, without the fix (kit df5-rc1-k):
  about 95 s, one run.
- The same with the fix: 25 s or sooner; one run on a build of the fix, two on
  kit df5-rc3-k.
- Windows for Workgroups 3.11, the same, kit df5-rc3-k: 25 s or sooner, one
  run.
- xHCI never showed the wait, also without the fix (one run per layout: a mouse
  on a root port; with a hub).
- A DOS box playing through a sound ring, closed by force (Ctrl+Alt+Del,
  Enter) 0.3 s after a stick was plugged in: Windows' screen after 1.0 s, a new
  box played and closed, DOS read the first stick; with and without the fix
  alike (one run each). It did not reach the 2 s bound, which only the host
  model covers.

Limit kept: the clock stands while interrupts are off.

The runs above of the wait (no stick, Windows for Workgroups, the forced close)
used a test-only addition to the rig; it had no independent review.

## Two switches, Windows 3.1

Kit df5-rc3-k, rig `wt/dos-vxset-rig` at `3dfa9f70` (reviewed), one run each,
emulator only, every check passed:

- `/SPEED:50` (OHCI): a move of (100, 60) counts moved the pointer (50, 30)
  pixels, and 40 single counts (20, 20); without the switch (99, 60) and
  (40, 40).
- `/NOMSC` (EHCI): no bulk transfer to the stick from plug to the end, and the
  DOS box read no stick as `D:`; without the switch `D:` was read in the DOS
  box.
