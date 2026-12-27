# 0041: Shared lists and DOS arrival checks

**Status: agreed by the maintainers.** The decisions supersede the workflow
of record 0033 and retire comparisons that depend on rdc-usb-core's former
source mirrors or candidates.

Gather the existing branch additions into the roadmap and design index
before removing the fragment files, gatherer and its tests. Branches and
checks then use the shared files directly.

The WINUSB 1.2 arrival and range maps remain provenance. Check the DOS
candidate against its recorded arrival hashes. Keep the WINUSB 1.4-pre
snapshot and range checks, and the independent USB Tree range check.
Keep the range plan with the DOS wrapper and use the core's generic C
token comparison. Record file hashes and Git blob IDs in the provenance.
For snapshot sources, no public upstream commit is pinned (maintainers:
"Snapshot + hashes only").

`arrival.py check` holds each provenance row to what this repository
can show: the rows are those the candidates, the range maps and record
0024 give, each with that evidence; the file at its arrival commit, the
commit that first adds it; a
snapshot source's SHA-256 to the snapshot's pins and its blob ID to the
1.4-pre candidate's copy; a 1.2 candidate file's source hashes to its
arrived bytes, whose only change is LF to CRLF. The two WINUSB 1.2
sources taken by range only are checked against a clone of WINUSB 1.2
(`--winusb12 DIR`); without one the check names them as not checked.
A candidate manifest whose columns are not the ones the checks read is
refused before any of its rows is read, by the candidate's check and by
the provenance check.
The provenance check requires the whole unsquashed Git history to verify
each file at the commit that first added it.
Each active range map lists its destinations, and the range check holds
that list to the map's ranges, to the files that name the map and, for a
snapshot map, to the provenance rows that name it, so a destination
cannot drop out of the comparison unnoticed.

The DOS candidates, optional WINUSB_SRC build groups and DOS image
source pins retain their existing roles. There is no driver change.

Verify the gathered files against the dry run, run the list checks and
lint, check candidate integrity and run the range self-test and the boot
snapshot range comparison. Build both DOS targets with the pinned source
trees and check the tracked paths for surviving dependencies.
