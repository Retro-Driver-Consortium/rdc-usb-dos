#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# The host tests of the built-in DOS driver that execute pieces of RDCULAP.SYS and of
# RDCULAP.BIN's DOS glue, brought from rdc-winhid's src/dos/test (docs/legal-provenance.md).
# Linux with gcc -m32, nasm and python3, from the repository's root:
#   tr -d '\r' < tests/builtin-dos/run-host.sh | sh -s -- WINHIDDIR PLATFORMDIR OUT
set -eu
[ "$#" -eq 3 ] || { echo "Usage: sh tests/builtin-dos/run-host.sh WINHIDDIR PLATFORMDIR OUT" >&2; exit 2; }
WINHID=$(CDPATH= cd -- "$1" && pwd)
PLATFORMDIR=$(CDPATH= cd -- "$2" && pwd)
mkdir -p "$3"
OUT=$(CDPATH= cd -- "$3" && pwd)
export WINHID PLATFORMDIR TMPDIR="$OUT"
T=tests/builtin-dos
failed=0
for t in loader routes rollback entry chain; do
  if python3 -B $T/$t.py "$OUT"; then echo "PASS $t"; else echo "FAIL $t"; failed=1; fi
done
exit $failed
