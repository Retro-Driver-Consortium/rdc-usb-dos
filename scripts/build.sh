# build.sh - the Linux build (roadmap task 0.12; design record 0005, section 6): the same
# targets as scripts/build.ps1, from the same sources, with the same commands and options, by
# Open Watcom 2's Linux binaries (binl64), NASM and Python 3, as WINUSB's own src/build.sh
# builds. Kept in step with build.ps1: a change of one is made in the other.
#
# This file is held to the text rule, ASCII with CRLF line endings (roadmap question 12),
# which bash does not read. It is run by scripts/build-linux.py, which gives bash its text
# with each CR before a LF taken out, the file itself unchanged:
#
#   python3 scripts/build-linux.py [--target candidate|src|all] [--core-dir D] [--class-dir D] [--alter-jobs N]
#
# Environment, as build.ps1's:
#   WATCOM      Open Watcom 2's tree with binl64 (default: tools/watcom of this repository)
#   NASM        Linux nasm (default: tools/nasm/nasm, else nasm on PATH). The Windows
#               kit's nasm.exe 3.02 was read to work when called directly from WSL.
#               NASM versions can differ between the builds.
#   PYTHON      Python 3 (default: python3)
#   WINUSB_SRC  a clone of WINUSB holding the arrival's commit (optional; groups 2 and 3)
#   RDCU_CORE   rdc-usb-core's checkout (default: tools/rdc-usb-core of this repository, else
#               ../rdc-usb-core beside it)
#   RDCU_CLASS  rdc-usb-function-drivers' checkout (default: tools/rdc-usb-function-drivers, else
#               ../rdc-usb-function-drivers)
#
# The targets, groups, host tests and checks are build.ps1's (its head comment): -Target src
# into out/dos, the candidate into out/winusb, every tool's output in each build.log, the host
# tests built with -bt=linux for the build host instead of -bt=nt. The script stops at the
# first failure.

set -e
set -o pipefail
REPO=${RDCU_REPO:?run by scripts/build-linux.py}
TARGET=candidate
CORE_DIR=
CLASS_DIR=
AJ=()
while [ $# -gt 0 ]; do
    case "$1" in
        --target) TARGET=$2; shift 2 ;;
        --core-dir) CORE_DIR=$2; shift 2 ;;
        --class-dir) CLASS_DIR=$2; shift 2 ;;
        --alter-jobs)
            if [ $# -lt 2 ]; then echo "--alter-jobs requires a worker count" >&2; exit 2; fi
            AJ=(--jobs "$2"); shift 2 ;;
        *) echo "unknown argument $1" >&2; exit 2 ;;
    esac
done
case "$TARGET" in candidate|src|all) ;; *) echo "--target candidate, src or all" >&2; exit 2 ;; esac

COMMIT=931b07fed072d1234be0c9c70c0760d43a746722
CAND=$REPO/candidate/winusb
OBJ=$REPO/obj/winusb
S=$OBJ/src
OUT=$REPO/out/winusb
LOG=$OUT/build.log

# kits: a variable that is set wins; else the kit in tools/ (scripts/check-kits.py)
if [ -z "$WATCOM" ] && [ -x "$REPO/tools/watcom/binl64/wcc386" ]; then WATCOM=$REPO/tools/watcom; export WATCOM; fi
if [ -z "$NASM" ] && [ -x "$REPO/tools/nasm/nasm" ]; then NASM=$REPO/tools/nasm/nasm; fi
if [ -z "$WATCOM" ] || [ ! -x "$WATCOM/binl64/wcc386" ]; then
    echo 'Set WATCOM to the Open Watcom 2 tree, or put it in tools/watcom (binl64/wcc386 not found).' >&2; exit 1
fi
W=$WATCOM
NASM=${NASM:-nasm}
command -v "$NASM" > /dev/null || { echo "NASM not found as $NASM; set NASM." >&2; exit 1; }
PY=${PYTHON:-python3}
export PATH=$W/binl64:$PATH
export INCLUDE=$W/h

say() { echo "$1"; echo "$1" >> "$LOG"; }

# the text check (roadmap task 0.4; design record 0005, section 11), once a build, before any
# folder is deleted or copied and any tool is run; a failure stops the build with the outputs
# of the build before left as they were; its lines go into each target's log once that log is
# begun (text_log); Python that cannot be started (exit 126 or 127) or any exit but 0 stops it
TEXT_RC=0
TEXT_OUT=$("$PY" -I -B "$REPO/scripts/check-text.py" 2>&1) || TEXT_RC=$?
echo "$TEXT_OUT" | sed 's/^/  /'
if [ "$TEXT_RC" -ne 0 ]; then echo "the text check failed ($TEXT_RC); nothing was built" >&2; exit 1; fi
# the settings check (task 0.5; design record 0005, section 12), once a build, after the text
# check and before any folder is deleted or copied: every switch and setting a driver reads
# written by the installer and documented in docs/using; launched and held as the text check is
SET_RC=0
SET_ARGS=()
if [ -n "$CLASS_DIR" ] && [ "$TARGET" != candidate ]; then SET_ARGS=(--class-dir "$CLASS_DIR"); fi
SET_OUT=$("$PY" -I -B "$REPO/scripts/check-settings.py" "${SET_ARGS[@]}" 2>&1) || SET_RC=$?
echo "$SET_OUT" | sed 's/^/  /'
if [ "$SET_RC" -ne 0 ]; then echo "the settings check failed ($SET_RC); nothing was built" >&2; exit 1; fi
# Check the generated DOS INI files and the pinned core and class settings.
INI_OUT=
if [ "$TARGET" != candidate ]; then
    INI_RC=0
    INI_ARGS=("${SET_ARGS[@]}")
    if [ -n "$CORE_DIR" ]; then INI_ARGS+=(--core "$CORE_DIR"); fi
    INI_OUT=$("$PY" -I -B "$REPO/scripts/check-ini-template.py" --shipping-only "${INI_ARGS[@]}" 2>&1) || INI_RC=$?
    echo "$INI_OUT" | sed 's/^/  /'
    if [ "$INI_RC" -ne 0 ]; then echo "the DOS INI drift check failed ($INI_RC); nothing was built" >&2; exit 1; fi
fi
# the switches check (scripts/check-switches.py; roadmap task 12.1), after the settings check
# and held as it is: the switches of the installer, the tools, the CD device and the loader,
# taken from their source, each documented in its program's section of docs/using
SW_RC=0
SW_OUT=$("$PY" -I -B "$REPO/scripts/check-switches.py" 2>&1) || SW_RC=$?
echo "$SW_OUT" | sed 's/^/  /'
if [ "$SW_RC" -ne 0 ]; then echo "the switches check failed ($SW_RC); nothing was built" >&2; exit 1; fi
# the lists check (scripts/check-lists.py): the roadmap's sentence of ticked tasks agrees with
# its ticked lines, or the build stops; the status lint follows and only warns
LIST_RC=0
LIST_OUT=$("$PY" -I -B "$REPO/scripts/check-lists.py" --check 2>&1) || LIST_RC=$?
LIST_OUT="$LIST_OUT
$("$PY" -I -B "$REPO/scripts/check-lists.py" --lint 2>&1 || true)"
echo "$LIST_OUT" | sed 's/^/  /'
if [ "$LIST_RC" -ne 0 ]; then echo "the lists check failed ($LIST_RC); nothing was built" >&2; exit 1; fi
# the titles check (scripts/check-titles.py): every program's title is "RDC <program> <version>"
TITLE_RC=0
TITLE_OUT=$("$PY" -I -B "$REPO/scripts/check-titles.py" 2>&1) || TITLE_RC=$?
echo "$TITLE_OUT" | sed 's/^/  /'
if [ "$TITLE_RC" -ne 0 ]; then echo "the titles check failed ($TITLE_RC); nothing was built" >&2; exit 1; fi
# the kit check (scripts/check-kits.py), after the lists check: every script that reads a kit or
# a checkout from the environment also looks in tools/ when the variable is not set; its
# self-test runs first
KIT_RC=0
KIT_OUT=$("$PY" -I -B "$REPO/scripts/check-kits.py" 2>&1) || KIT_RC=$?
echo "$KIT_OUT" | sed 's/^/  /'
if [ "$KIT_RC" -ne 0 ]; then echo "the kit check failed ($KIT_RC); nothing was built" >&2; exit 1; fi
# the key log check (scripts/check-keylog.py), with its self-test before the source scan
KEYLOG_RC=0
KEYLOG_ARGS=()
if [ "$TARGET" = candidate ]; then
    KEYLOG_ARGS=(--src-only)
elif [ -n "$CLASS_DIR" ]; then
    KEYLOG_ARGS=(--class-dir "$CLASS_DIR")
fi
KEYLOG_OUT=$("$PY" -I -B "$REPO/scripts/check-keylog.py" "${KEYLOG_ARGS[@]}" 2>&1) || KEYLOG_RC=$?
echo "$KEYLOG_OUT" | sed 's/^/  /'
if [ "$KEYLOG_RC" -ne 0 ]; then echo "the key log check failed ($KEYLOG_RC); nothing was built" >&2; exit 1; fi
# the keyboard controller command check scans src in every target
KBC_RC=0
KBC_OUT=$("$PY" -I -B "$REPO/scripts/check-kbc.py" 2>&1) || KBC_RC=$?
echo "$KBC_OUT" | sed 's/^/  /'
if [ "$KBC_RC" -ne 0 ]; then echo "the kbc check failed ($KBC_RC); nothing was built" >&2; exit 1; fi
# the hand-over offer's structure held to its version (design record 0010, section 19)
HO_RC=0
HO_OUT=$("$PY" -I -B "$REPO/scripts/check-handover.py" 2>&1) || HO_RC=$?
echo "$HO_OUT" | sed 's/^/  /'
if [ "$HO_RC" -ne 0 ]; then echo "the hand-over layout check failed ($HO_RC); nothing was built" >&2; exit 1; fi
# the download's and the manual's checks (design record 0048, section 10.7): the download's
# test, the manual's test, the manual held to its assembly and the page check. A check that is not in the tree stops the build
for c in tests/dist/disttest.py tests/using/usingtest.py "scripts/rdcu-manual.py --check" scripts/check-using.py "scripts/rdcu-matrix.py --check"; do
    if [ ! -f "$REPO/${c%% *}" ]; then echo "the check ${c%% *} is not in this tree; nothing was built" >&2; exit 1; fi
    DOC_RC=0
    # shellcheck disable=SC2086
    DOC_OUT=$("$PY" -I -B "$REPO/"$c 2>&1) || DOC_RC=$?
    echo "$DOC_OUT" | sed 's/^/  /'
    if [ "$DOC_RC" -ne 0 ]; then echo "the check $c failed ($DOC_RC); nothing was built" >&2; exit 1; fi
done
# the timer entry's request and result numbers: the header's own, and every copy of them
TIMER_RC=0
TIMER_OUT=$("$PY" -I -B "$REPO/scripts/check-timer-requests.py" 2>&1) || TIMER_RC=$?
echo "$TIMER_OUT" | sed 's/^/  /'
if [ "$TIMER_RC" -ne 0 ]; then echo "the timer request check failed ($TIMER_RC); nothing was built" >&2; exit 1; fi
text_log() {
    echo "> $PY -I -B $REPO/scripts/check-text.py" >> "$LOG"; echo "$TEXT_OUT" >> "$LOG"
    echo "> $PY -I -B $REPO/scripts/check-settings.py" >> "$LOG"; echo "$SET_OUT" >> "$LOG"
    if [ -n "$INI_OUT" ]; then
        echo "> $PY -I -B $REPO/scripts/check-ini-template.py" >> "$LOG"
        echo "$INI_OUT" >> "$LOG"
    fi
    echo "> $PY -I -B $REPO/scripts/check-switches.py" >> "$LOG"; echo "$SW_OUT" >> "$LOG"
    echo "> $PY -I -B $REPO/scripts/check-lists.py --check, --lint" >> "$LOG"; echo "$LIST_OUT" >> "$LOG"
    echo "> $PY -I -B $REPO/scripts/check-titles.py" >> "$LOG"; echo "$TITLE_OUT" >> "$LOG"
    echo "> $PY -I -B $REPO/scripts/check-kits.py" >> "$LOG"; echo "$KIT_OUT" >> "$LOG"
    echo "> $PY -I -B $REPO/scripts/check-keylog.py" >> "$LOG"; echo "$KEYLOG_OUT" >> "$LOG"
    echo "> $PY -I -B $REPO/scripts/check-kbc.py" >> "$LOG"; echo "$KBC_OUT" >> "$LOG"
    echo "> $PY -I -B $REPO/scripts/check-handover.py" >> "$LOG"; echo "$HO_OUT" >> "$LOG"
    echo "> $PY -I -B $REPO/scripts/check-timer-requests.py" >> "$LOG"; echo "$TIMER_OUT" >> "$LOG"
}

# run a tool with its output in the log and on the screen; a failure stops the build
run() {
    echo "> $*" >> "$LOG"
    local o rc=0
    o=$("$@" 2>&1) || rc=$?
    if [ -n "$o" ]; then echo "$o" >> "$LOG"; echo "$o" | sed 's/^/  /'; fi
    if [ $rc -ne 0 ]; then echo "$1 failed ($rc); see $LOG" >&2; exit 1; fi
}

# no C runtime module in a map (roadmap task 0.14): with "all", no library named at all.
# The map must be a readable file, and only grep's exit 1 is "no match": any other exit
# (2, a map it could not read) stops the build (design record 0005, section 3.3)
no_runtime() {
    local pat='clib[0-9a-z]*\.lib\((i8[mds]|i4[md])\)' rc=0
    [ "$2" = all ] && pat='clib[0-9a-z]*\.lib'
    if [ ! -f "$1" ] || [ ! -r "$1" ]; then
        echo "$1 is not a readable map; the C runtime check cannot read it" >&2; exit 1
    fi
    grep -q -E "$pat" "$1" || rc=$?
    if [ $rc -eq 0 ]; then
        echo "$1 links a C runtime library module: $(grep -m1 -E "$pat" "$1")" >&2; exit 1
    elif [ $rc -ne 1 ]; then
        echo "grep could not read $1 (exit $rc); the C runtime check failed" >&2; exit 1
    fi
    echo "no C runtime library module in $1" >> "$LOG"
}

# the host tests of the arithmetic helpers (design record 0005, section 4), once a build
ARITH_DONE=0
arith_tests() {
    [ $ARITH_DONE = 1 ] && return 0
    local AO=$REPO/obj/arith TA=$REPO/tests/arith
    rm -rf "$AO"; mkdir -p "$AO"
    run "$PY" -B "$TA/arvec.py" header "$AO/ar32vec.h"
    run "$NASM" -f obj -o "$AO/rdcuar32.obj" "$REPO/src/common/rdcuar32.asm"
    run "$NASM" -f obj -o "$AO/ar32reg.obj" "$TA/ar32reg.asm"
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$REPO/src/dos" "-I$AO" "-fo=$AO/" "-fe=$AO/ar32test" "-fm=$AO/ar32test.map" "$TA/ar32test.c" "$AO/rdcuar32.obj" "$AO/ar32reg.obj"
    no_runtime "$AO/ar32test.map"
    grep -q 'rdcuar32.obj' "$AO/ar32test.map" || { echo "$AO/ar32test.map names no rdcuar32.obj" >&2; exit 1; }
    run "$AO/ar32test"
    run "$NASM" -f bin -DRDCU_AR_FLAT -o "$AO/rdcuar16.bin" "$REPO/src/sound/rdcuar16.asm"
    run "$PY" -B "$TA/arvec.py" test16 "$AO/rdcuar16.bin"
    ARITH_DONE=1
}

sha() { sha256sum "$1" | cut -d' ' -f1; }

# ---- the target src: src/dos and src/common, the DOS host
if [ "$TARGET" != candidate ]; then
    DS=$REPO/src/dos
    POOL_MAX_KB=$(sed -n 's/^RDCU_INI_DOSPOOLKB_MAX[[:space:]]*equ[[:space:]]*\([0-9][0-9]*\).*/\1/p' "$DS/rdcuikey.inc")
    [ -n "$POOL_MAX_KB" ] || { echo "No DOS pool bound in src/dos/rdcuikey.inc." >&2; exit 1; }
    POOL_DEF="-DRDCU_POOL_MAX_KB=$POOL_MAX_KB"
    TEST_POOL_MOST=6592         # the test image's own most (docs/testing/build-checks.md)
    DO=$REPO/obj/dos
    DOUT=$REPO/out/dos
    rm -rf "$DO" "$DOUT"; mkdir -p "$DO" "$DOUT/test"
    LOG=$DOUT/build.log
    echo "build of src/dos" > "$LOG"
    text_log
    if [ -z "$CORE_DIR" ] && [ -z "$RDCU_CORE" ] && [ -f "$REPO/tools/rdc-usb-core/src/include/rdcuhost.h" ]; then CORE_DIR=$REPO/tools/rdc-usb-core; fi
    [ -n "$CORE_DIR" ] || CORE_DIR=${RDCU_CORE:-$REPO/../rdc-usb-core}
    [ -f "$CORE_DIR/src/include/rdcuhost.h" ] || { echo "No rdc-usb-core at $CORE_DIR (src/include/rdcuhost.h; --core-dir or RDCU_CORE)." >&2; exit 1; }
    CORE_DIR=$(cd "$CORE_DIR" && pwd)
    HEAD=$("$PY" -I -B "$REPO/scripts/rdcu-package.py" --verify core --tree "$CORE_DIR") || exit 1
    echo "$HEAD" > "$DOUT/core.commit.built"
    CORE_UNITS=()
    while IFS= read -r pattern; do
        pattern=${pattern%$'\r'}
        case "$pattern" in ''|\#*) continue ;; esac
        for unit in "$CORE_DIR"/$pattern; do
            [ -f "$unit" ] || { echo "No core sources match $pattern" >&2; exit 1; }
            CORE_UNITS+=("$unit")
        done
    done < "$REPO/scripts/rdcucore.txt"
    run "$PY" -I -B "$REPO/scripts/gen-ini-template.py" --core "$CORE_DIR" --test
    # the ASM4242's SMBIOS route (design record 0034, section 11.5; question 965): built where the core holds its
    # SMBIOS half, src/usb4/cm_oscs.c (its task 5.7; the pin holds it from lane D0b, section 11.7), else left out
    OSCU="cm_osc cm_oscc"
    OSCD="-DXHCI_FLAVOUR_QEMU -DRDCU_OSC_MODEL"
    OSCDEF=""
    OSCSM=""
    if [ -f "$CORE_DIR/src/usb4/cm_oscs.c" ]; then
        OSCU="$OSCU cm_oscs"; OSCD="$OSCD -DRDCU_OSCS"; OSCDEF="-DRDCU_OSCS"; OSCSM="--smbios"
        say "the ASM4242's SMBIOS route built: the core holds src/usb4/cm_oscs.c"
    else
        say "the ASM4242's SMBIOS route left out: the core holds no src/usb4/cm_oscs.c"
    fi
    if [ -z "$CLASS_DIR" ] && [ -z "$RDCU_CLASS" ] && [ -f "$REPO/tools/rdc-usb-function-drivers/src/basic/storage/rdcumsco.c" ]; then CLASS_DIR=$REPO/tools/rdc-usb-function-drivers; fi
    [ -n "$CLASS_DIR" ] || CLASS_DIR=${RDCU_CLASS:-$REPO/../rdc-usb-function-drivers}
    [ -f "$CLASS_DIR/src/basic/storage/rdcumsco.c" ] || { echo "No rdc-usb-function-drivers at $CLASS_DIR (src/basic/storage/rdcumsco.c; --class-dir or RDCU_CLASS)." >&2; exit 1; }
    CLASS_DIR=$(cd "$CLASS_DIR" && pwd)
    CHEAD=$("$PY" -I -B "$REPO/scripts/rdcu-package.py" --verify class --tree "$CLASS_DIR") || exit 1
    echo "$CHEAD" > "$DOUT/class.commit.built"
    run "$PY" -I -B "$REPO/scripts/check-types.py" --class "$CLASS_DIR" --core "$CORE_DIR"
    # test-ctadapt.ps1 and test-ctglue.ps1 need PowerShell; run them through build.ps1.
    # the PIT clock's and the interrupt line table's model tests on the build host
    TD=$REPO/tests/dos-host
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we -DRDCU_PIT_MODEL "-I$TD" "-fo=$DO/" "-fe=$DO/pitmodel" "$TD/pitmodel.c" "$DS/rdcupit.c"
    run "$DO/pitmodel"
    # the real-time clock's cross-check's model test (record 0002, section 4.22)
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we -DRDCU_PIT_MODEL -DRDCU_RTC_MODEL "-I$TD" "-fo=$DO/" "-fe=$DO/rtcmodel" "$TD/rtcmodel.c" "$DS/rdcupit.c" "$DS/rdcurtc.c"
    run "$DO/rtcmodel"
    # the counter path's model test, rdcuplat.c's calibration, clock and wait (record 0002, section 4.43), and its altered copies
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$DS" "-fo=$DO/" "-fe=$DO/tscmodel" "$TD/tscmodel.c"
    run "$DO/tscmodel"
    INCLUDE=$W/lh run "$PY" -B "$TD/tscalter.py" "${AJ[@]}" --src "$DS/rdcuplat.c" --work "$DO/tscalter" -- wcl386 -q -bt=linux -l=linux -w0 -ox "-I{inc}" "-I$DS" "-fo={inc}/" "-fe={exe}" "$TD/tscmodel.c"
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we -DRDCU_IRQ_MODEL "-I$TD" "-I$DS" "-fo=$DO/" "-fe=$DO/irqmodel" "$TD/irqmodel.c" "$DS/rdcuirq.c"
    run "$DO/irqmodel"
    # and its altered C and shell copies (record 0004, sections 14.7 and 15.1)
    INCLUDE=$W/lh run "$PY" -B "$TD/irqalter.py" "${AJ[@]}" --src "$DS/rdcuirq.c" --nasm "$NASM" --work "$DO/irqalter" -- wcl386 -q -bt=linux -l=linux -w0 -DRDCU_IRQ_MODEL "-I$TD" "-I$DS" "-fo={dir}/" "-fe={exe}" "$TD/irqmodel.c" "{src}"
    # the Thunderbolt and USB4 host interfaces and the hot plug's ports (design record 0034, lane D1),
    # with rdc-usb-core's src/usb4/tbt_hw.c, and its altered copies, each of which tbdmodel.c must fail
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$CORE_DIR/src/include" "-I$CORE_DIR/src/usb4" "-I$DS" "-fo=$DO/" "-fe=$DO/tbdmodel" "$TD/tbdmodel.c" "$DS/rdcutbd.c" "$CORE_DIR/src/usb4/tbt_hw.c"
    run "$DO/tbdmodel"
    INCLUDE=$W/lh run "$PY" -B "$TD/tbdalter.py" "${AJ[@]}" --src "$DS/rdcutbd.c" --work "$DO/tbdalter" -- wcl386 -q -bt=linux -l=linux -w0 "-I$CORE_DIR/src/include" "-I$CORE_DIR/src/usb4" "-I$DS" "-fo={dir}/" "-fe={exe}" "$TD/tbdmodel.c" "{src}" "$CORE_DIR/src/usb4/tbt_hw.c"
    # the services of rdc-usb-core's host contract for the handles of its rdcutbt.h and their work
    # contexts (design record 0034, sections 3.1 and 3.2, lane D2), with the image's own switch;
    # the core's adapter and tier A over them on the core's fake fabric; and the altered copies of
    # rdcutsv.c and rdcuctx.c, each of which svcmodel.c must fail; src/dos not on the include path
    # These models and their altered copies run C on work stacks outside the
    # Linux runtime's process stack bounds.
    run "$NASM" -f obj -o "$DO/swthost.obj" "$DS/rdcuswt.asm"
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -s -wx -we "-I$CORE_DIR/src/include" "-fo=$DO/" "-fe=$DO/svcmodel" "$TD/svcmodel.c" "$DS/rdcutsv.c" "$DS/rdcuctx.c" "$DO/swthost.obj"
    run "$DO/svcmodel"
    # and on the contract (question 919): rdcutsv.c's own names behind tsvfwd.c, the host's one service set's model
    mkdir -p "$DO/svccon"
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -s -wx -we -DRDCU_ON_CONTRACT "-I$CORE_DIR/src/include" "-fo=$DO/svccon/" "-fe=$DO/svccon/svcmodel" "$TD/svcmodel.c" "$TD/tsvfwd.c" "$DS/rdcutsv.c" "$DS/rdcuctx.c" "$DO/swthost.obj"
    run "$DO/svccon/svcmodel"
    INCLUDE=$W/lh run "$PY" -B "$TD/svcalter.py" "${AJ[@]}" --src "$DS" --work "$DO/svcalter" -- wcl386 -q -bt=linux -l=linux -s -w0 "-I$CORE_DIR/src/include" "-fo={dir}/" "-fe={exe}" "$TD/svcmodel.c" "{tsv}" "{ctx}" "$DO/swthost.obj"
    mkdir -p "$DO/svcfab"
    FAB=""
    for u in rdcutbt tbt_u4cm tbt_xdp tbt_hw tbt_icm tbt_ring cm_live cm_vals rdcutbv cm_status; do FAB="$FAB $CORE_DIR/src/usb4/$u.c"; done
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -s -w0 "-I$CORE_DIR/src/include" "-I$CORE_DIR/src/usb4" "-I$CORE_DIR/tests/xhci98" "-fo=$DO/svcfab/" "-fe=$DO/svcfab/svcfab" "$TD/svcfab.c" "$DS/rdcutsv.c" "$DS/rdcuctx.c" "$DO/swthost.obj" $FAB "$CORE_DIR/tests/xhci98/u4_fakefab.c"
    run "$DO/svcfab/svcfab"
    # rdcuplt.h on the DOS host (design record 0034, sections 3.1 and 3.2): tplmodel.c fakes
    # every host call rdcutpl.c makes and holds the wrappers' answers and bounds
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$REPO/src/common" "-I$DS" "-I$CORE_DIR/src/include" "-fo=$DO/" "-fe=$DO/tplmodel" "$TD/tplmodel.c" "$DS/rdcutpl.c"
    run "$DO/tplmodel"
    INCLUDE=$W/lh run "$PY" -B "$TD/logmodel.py" --dos "$DS" --work "$DO/logmodel" -- wcl386 -q -bt=linux -l=linux -wx -we "-I$DS" "-I$CORE_DIR/src/include" "-fo={dir}/" "-fe={exe}" "$TD/logmodel.c" "{src}"
    # the connection managers on DOS (design record 0034, section 11.3, lane D3): tbmodel.c with rdcutb.c over the
    # core's adapter, tier A and hot plug on its fake fabric and firmware model; tbalter.py's altered copies of rdcutb.c
    mkdir -p "$DO/tbmodel"
    TBU="rdcutbt rdcupcihp tbt_pcihp tbt_brnum tbt_topo tbt_u4cm tbt_xdp tbt_hw tbt_icm tbt_ring cm_live cm_vals rdcutbv cm_status"
    TBS=""
    TBO=""
    for u in $TBU; do TBS="$TBS $CORE_DIR/src/usb4/$u.c"; TBO="$TBO $DO/tbmodel/$u.o"; done
    # (rdcuhp.c, the hot plug's side, linked with them: lane D4; src/common/rdcutbn.c, the view's converter: lane D6)
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -s -w0 "-I$CORE_DIR/src/include" "-I$CORE_DIR/src/usb4" "-I$CORE_DIR/tests/xhci98" "-I$REPO/src/include" "-I$REPO/src/common" "-fo=$DO/tbmodel/" "-fe=$DO/tbmodel/tbmodel" "$TD/tbmodel.c" "$DS/rdcutb.c" "$DS/rdcutbo.c" "$DS/rdcutbd.c" "$DS/rdcutsv.c" "$DS/rdcuhp.c" "$DS/rdcuctx.c" "$REPO/src/common/rdcutbn.c" "$DO/swthost.obj" $TBS "$CORE_DIR/tests/xhci98/u4_fakefab.c"
    run "$DO/tbmodel/tbmodel"
    for u in tbmodel rdcutbo rdcutbd rdcutsv rdcuhp rdcuctx rdcutbn u4_fakefab; do TBO="$TBO $DO/tbmodel/$u.o"; done
    INCLUDE=$W/lh run "$PY" -B "$TD/tbalter.py" "${AJ[@]}" --src "$DS" --work "$DO/tbalter" -- wcl386 -q -bt=linux -l=linux -s -w0 "-I$CORE_DIR/src/include" "-I$CORE_DIR/src/usb4" "-I$REPO/src/common" "-fo={dir}/" "-fe={exe}" "{tb}" $TBO "$DO/swthost.obj"
    # the Thunderbolt and USB4 view's converter (design record 0034, sections 7.1 and 11.6, lane D6): tbnmodel.c with
    # src/common/rdcutbn.c over views built in memory (the view's cases where rdc-usb-core's rdcutbt.h has it, contract
    # 0.17); tbnalter.py's altered copies of rdcutbn.c
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$CORE_DIR/src/include" "-I$REPO/src/include" "-I$REPO/src/common" "-fo=$DO/" "-fe=$DO/tbnmodel" "$TD/tbnmodel.c" "$REPO/src/common/rdcutbn.c"
    run "$DO/tbnmodel"
    INCLUDE=$W/lh run "$PY" -B "$TD/tbnalter.py" "${AJ[@]}" --src "$REPO/src/common/rdcutbn.c" --work "$DO/tbnalter" -- wcl386 -q -bt=linux -l=linux -w0 "-I$CORE_DIR/src/include" "-I$REPO/src/include" "-I$REPO/src/common" "-fo={dir}/" "-fe={exe}" "$TD/tbnmodel.c" "{src}"
    # the second options word's switches to the two settings tables (design record 0034, lane D5):
    # rdcutbo.c, pure, and its altered copies, each of which tbomodel.c must fail
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$DS" "-fo=$DO/" "-fe=$DO/tbomodel" "$TD/tbomodel.c" "$DS/rdcutbo.c"
    run "$DO/tbomodel"
    INCLUDE=$W/lh run "$PY" -B "$TD/tboalter.py" "${AJ[@]}" --src "$DS/rdcutbo.c" --work "$DO/tboalter" -- wcl386 -q -bt=linux -l=linux -w0 "-I$DS" "-fo={dir}/" "-fe={exe}" "$TD/tbomodel.c" "{src}"
    # whether the BIOS uses a USB controller, read at INIT under /WIN (design record 0010, section
    # 19.8): rdcubusb.c over the model's own configuration space and registers, and its altered copies
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we -DRDCU_BUSB_MODEL "-I$DS" "-fo=$DO/" "-fe=$DO/busbmodel" "$TD/busbmodel.c" "$DS/rdcubusb.c"
    run "$DO/busbmodel"
    INCLUDE=$W/lh run "$PY" -B "$TD/busbalter.py" "${AJ[@]}" --src "$DS/rdcubusb.c" --work "$DO/busbalter" -- wcl386 -q -bt=linux -l=linux -w0 -DRDCU_BUSB_MODEL "-I$DS" "-fo={dir}/" "-fe={exe}" "$TD/busbmodel.c" "{src}"
    # PCI Express hot plug on DOS (design record 0034, section 11.4, lane D4): hpmodel.c with rdcuhp.c over the core's
    # hot plug and its own host test's configuration space (tests/host/test_pcihp.c, its model alone); hpalter.py's
    # altered copies of rdcuhp.c
    mkdir -p "$DO/hpmodel"
    HPU="rdcupcihp tbt_pcihp tbt_brnum tbt_topo"
    HPS=""
    HPO=""
    for u in $HPU; do HPS="$HPS $CORE_DIR/src/usb4/$u.c"; HPO="$HPO $DO/hpmodel/$u.o"; done
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -s -w0 "-I$CORE_DIR/src/include" "-I$CORE_DIR/src/usb4" "-I$CORE_DIR/tests/xhci98" "-I$CORE_DIR/tests/host" "-fo=$DO/hpmodel/" "-fe=$DO/hpmodel/hpmodel" "$TD/hpmodel.c" "$DS/rdcuhp.c" "$DS/rdcutsv.c" "$DS/rdcuctx.c" "$DO/swthost.obj" $HPS
    run "$DO/hpmodel/hpmodel"
    for u in hpmodel rdcutsv rdcuctx; do HPO="$HPO $DO/hpmodel/$u.o"; done
    INCLUDE=$W/lh run "$PY" -B "$TD/hpalter.py" "${AJ[@]}" --src "$DS" --work "$DO/hpalter" -- wcl386 -q -bt=linux -l=linux -s -w0 "-I$CORE_DIR/src/include" "-I$CORE_DIR/src/usb4" "-fo={dir}/" "-fe={exe}" "{hp}" $HPO "$DO/swthost.obj"
    # the NVMe disks (design record 0052, section 15), as build.ps1: the command core on the controller model and
    # nvalter.py's altered copies of the core; the DOS host and the block glue (nvdtest.c over rdcunvd.c, rdcunvb.c, the
    # core, rdcuctx.c and the model) and nvdalter.py's altered copies of rdcunvd.c and rdcunvb.c
    NVT=$REPO/tests/nvme
    mkdir -p "$DO/nvtest" "$DO/nvdtest"
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$DS" "-I$REPO/src/nvme" "-I$NVT" "-fo=$DO/nvtest/" "-fe=$DO/nvtest/nvtest" "$NVT/nvtest.c" "$NVT/nvmodel.c" "$REPO/src/nvme/rdcunvc.c" "$REPO/src/nvme/rdcunvs.c"
    run "$DO/nvtest/nvtest"
    INCLUDE=$W/lh run "$PY" -B "$NVT/nvalter.py" "${AJ[@]}" --src "$REPO/src/nvme" --work "$DO/nvalter" -- wcl386 -q -bt=linux -l=linux -w0 "-I$DS" "-I$REPO/src/nvme" "-I$NVT" "-fo={dir}/" "-fe={exe}" "$NVT/nvtest.c" "$NVT/nvmodel.c" "{s}" "{c}"
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -s -wx -we "-I$DS" "-I$REPO/src/nvme" "-I$REPO/src/common" "-I$NVT" "-fo=$DO/nvdtest/" "-fe=$DO/nvdtest/nvdtest" "$NVT/nvdtest.c" "$NVT/nvmodel.c" "$DS/rdcunvd.c" "$REPO/src/nvme/rdcunvb.c" "$REPO/src/nvme/rdcunvc.c" "$REPO/src/nvme/rdcunvs.c" "$DS/rdcuctx.c" "$DO/swthost.obj"
    run "$DO/nvdtest/nvdtest"
    NVDO=""
    for u in nvdtest nvmodel rdcunvc rdcunvs rdcuctx; do NVDO="$NVDO $DO/nvdtest/$u.o"; done
    INCLUDE=$W/lh run "$PY" -B "$NVT/nvdalter.py" "${AJ[@]}" --src "$REPO" --work "$DO/nvdalter" -- wcl386 -q -bt=linux -l=linux -s -w0 "-I$DS" "-I$REPO/src/nvme" "-I$REPO/src/common" "-I$NVT" "-fo={dir}/" "-fe={exe}" "{d}" "{b}" $NVDO "$DO/swthost.obj"
    # the ASM4242's platform handover on DOS (design record 0034, section 11.5, lane D7): oscmodel.c with rdcuosc.c
    # over the core's ACPI half and, where the core holds it, its SMBIOS half, in the core's qemu flavour, with the
    # emulator's three SSDTs written by oscemu.py from the core's own host test; oscalter.py's altered copies of rdcuosc.c
    mkdir -p "$DO/oscmodel"
    run "$PY" -B "$TD/oscemu.py" --core "$CORE_DIR" --out "$DO/oscmodel/oscemu.h"
    OSCS=""
    OSCO=""
    for u in $OSCU; do OSCS="$OSCS $CORE_DIR/src/usb4/$u.c"; OSCO="$OSCO $DO/oscmodel/$u.o"; done
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -w0 $OSCD "-I$CORE_DIR/src/include" "-I$CORE_DIR/src/usb4" "-I$DO/oscmodel" "-fo=$DO/oscmodel/" "-fe=$DO/oscmodel/oscmodel" "$TD/oscmodel.c" "$DS/rdcuosc.c" $OSCS
    run "$DO/oscmodel/oscmodel"
    INCLUDE=$W/lh run "$PY" -B "$TD/oscalter.py" "${AJ[@]}" --src "$DS" --work "$DO/oscalter" $OSCSM -- wcl386 -q -bt=linux -l=linux -w0 $OSCD "-I$CORE_DIR/src/include" "-I$CORE_DIR/src/usb4" "-I$DO/oscmodel" "-fo={dir}/" "-fe={exe}" "$TD/oscmodel.c" "{osc}" $OSCO
    # the key translation's model test (design record 0003, sections 3.1 and 3.2)
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$REPO/src/common" "-I$DS" "-fo=$DO/" "-fe=$DO/keymodel" "$TD/keymodel.c" "$REPO/src/common/rdcukey.c"
    run "$DO/keymodel"
    # the pointer speed's model test (design record 0003, section 6.2)
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$REPO/src/common" "-I$DS" "-fo=$DO/" "-fe=$DO/spdmodel" "$TD/spdmodel.c" "$REPO/src/common/rdcuspd.c"
    run "$DO/spdmodel"
    # the keyboard controller's queue's drain (record 0003, section 6.10), and its altered copies
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$REPO/src/common" "-I$DS" "-fo=$DO/" "-fe=$DO/kqmodel" "$TD/kqmodel.c"
    run "$DO/kqmodel"
    INCLUDE=$W/lh run "$PY" -B "$TD/kqalter.py" "${AJ[@]}" --src "$DS/rdcukq.c" --work "$DO/kqalter" -- wcl386 -q -bt=linux -l=linux -w0 "-I{inc}" "-I$REPO/src/common" "-I$DS" "-fo={inc}/" "-fe={exe}" "$TD/kqmodel.c"
    # the HID core's DOS side (design record 0003): the key events' pacing and ring, the lock state's order, the
    # typematic setting and the pointer events' buttons, the core's and the class's calls faked
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we -DRDCU_ON_CONTRACT "-I$REPO/src/common" "-I$DS" "-I$CORE_DIR/src/include" "-I$CLASS_DIR/src/include" "-I$CLASS_DIR/src/basic/hid" "-I$REPO/src/adapt" "-I$CLASS_DIR/src/common" "-fo=$DO/" "-fe=$DO/hidhostmodel" "$TD/hidhostmodel.c" "$DS/rdcuhid.c"
    run "$DO/hidhostmodel"
    INCLUDE=$W/lh run "$PY" -B "$TD/hidhostalter.py" "${AJ[@]}" --src "$DS/rdcuhid.c" --work "$DO/hidhostalter" -- wcl386 -q -bt=linux -l=linux -w0 -DRDCU_ON_CONTRACT "-I$REPO/src/common" "-I$DS" "-I$CORE_DIR/src/include" "-I$CLASS_DIR/src/include" "-I$CLASS_DIR/src/basic/hid" "-I$REPO/src/adapt" "-I$CLASS_DIR/src/common" "-fo={dir}/" "-fe={exe}" "$TD/hidhostmodel.c" "{src}"
    run "$PY" -B "$TD/keylogtest.py"
    run "$PY" -B "$TD/serrun.py" --self-test --work "$DO"
    run "$PY" -B "$TD/nodevrun.py" --self-test
    run "$PY" -B "$TD/toolrun.py" --self-test
    run "$PY" -B "$TD/fnrun.py" --self-test --nasm "$NASM"
    run "$PY" -B "$TD/keylogalter.py" "${AJ[@]}" --work "$DO/keylogalter"
    # the communications driver's queues, flow control, events and notifications (record 0016, section 5.4), and their altered copies
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$REPO/src/comm" "-fo=$DO/" "-fe=$DO/comqmodel" "$TD/comqmodel.c"
    run "$DO/comqmodel"
    INCLUDE=$W/lh run "$PY" -B "$TD/comqalter.py" "${AJ[@]}" --src "$REPO/src/comm/rdcucomq.c" --work "$DO/comqalter" -- wcl386 -q -bt=linux -l=linux -w0 "-I{inc}" "-I$REPO/src/comm" "-fo={inc}/" "-fe={exe}" "$TD/comqmodel.c"
    # the UART register model (record 0016, step 7a) and its altered copies
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$REPO/src/comm" "-fo=$DO/" "-fe=$DO/comumodel" "$TD/comumodel.c"
    run "$DO/comumodel"
    INCLUDE=$W/lh run "$PY" -B "$TD/comualter.py" "${AJ[@]}" --src "$REPO/src/comm/rdcucomu.c" --work "$DO/comualter" -- wcl386 -q -bt=linux -l=linux -w0 "-I{inc}" "-I$REPO/src/comm" "-fo={inc}/" "-fe={exe}" "$TD/comumodel.c"
    # the fixed UART interrupt entry and vector helpers (record 0016, step 7b)
    run "$PY" -B "$REPO/tests/arith/comisrtest.py" --nasm "$NASM" --work "$DO/comisr"
    # the portable communications dispatch (record 0016, step 7e)
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$REPO/src/comm" "-fo=$DO/" "-fe=$DO/comdmodel" "$TD/comdmodel.c"
    run "$DO/comdmodel"
    INCLUDE=$W/lh run "$PY" -B "$TD/comdalter.py" "${AJ[@]}" --src "$REPO/src/comm/rdcucomd.c" --work "$DO/comdalter" -- wcl386 -q -bt=linux -l=linux -w0 "-I{inc}" "-I$REPO/src/comm" "-fo={inc}/" "-fe={exe}" "$TD/comdmodel.c"
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$REPO/src/comm" "-fo=$DO/" "-fe=$DO/complmodel" "$TD/complmodel.c"
    run "$DO/complmodel"
    INCLUDE=$W/lh run "$PY" -B "$TD/complalter.py" "${AJ[@]}" --src "$REPO/src/comm/rdcucomd.c" --work "$DO/complalter" -- wcl386 -q -bt=linux -l=linux -w0 "-I{inc}" "-I$REPO/src/comm" "-fo={inc}/" "-fe={exe}" "$TD/complmodel.c"
    # the pool's model test, rdcuos.c at every size /POOL:n gives (record 0002, section 2; task 1.15), with rdcuirq.c for its rdcu_hc_leave (section 4.27)
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we -DRDCU_ON_CONTRACT "-I$DS" "-I$CORE_DIR/src/include" "-fo=$DO/" "-fe=$DO/poolmodel" "$POOL_DEF" "$TD/poolmodel.c" "$DS/rdcuos.c" "$DS/rdcuirq.c"
    run "$DO/poolmodel"
    INCLUDE=$W/lh run "$PY" -B "$TD/bigalter.py" "${AJ[@]}" --src "$DS/rdcuos.c" --work "$DO/bigalter" -- wcl386 -q -bt=linux -l=linux -w0 -DRDCU_ON_CONTRACT "$POOL_DEF" "-I$DS" "-I$CORE_DIR/src/include" "-fo={dir}/" "-fe={exe}" "$TD/poolmodel.c" "{src}" "$DS/rdcuirq.c"
    # Serial glue on the real core and class adapter, with a fake USB lower edge.
    run "$NASM" -f obj -o "$DO/sermodel-swt.obj" "$DS/rdcuswt.asm"
    SER="$CLASS_DIR/src/class/serial"
    # The pinned bridges and their vectors (record 0016, section 13.8).
    SER_MODULES=()
    for unit in ftdi/rdcusrft ftdi/rdcusrfb pl2303/rdcusrpl cp210x/rdcusrcp ch34x/rdcusrcx; do
        SER_MODULES+=("$CLASS_DIR/src/manufacturer/serial/$unit.c")
    done
    # The pinned class's serial test model names every family module.
    SER_TEST_MODULES=("${SER_MODULES[@]}")
    for unit in ark3116/rdcusrar belkin_sa/rdcusrbs f81232/rdcusrfn mct_u232/rdcusrmt moschip/rdcusrmc oti6858/rdcusrot xr_serial/rdcusrxr; do
        SER_TEST_MODULES+=("$CLASS_DIR/src/manufacturer/serial/$unit.c")
    done
    srv_flags=()
    # The library itself is probed, not the shim, so that an error in the shim
    # fails the vector build below instead of dropping the guard page.
    cat > "$DO/srvprobe.c" <<'EOF'
#include <sys/mman.h>
int main(void)
{
    char *p = (char *)mmap(0, 131072, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return p == (char *)MAP_FAILED || mprotect(p + 65536, 65536, PROT_NONE) != 0;
}
EOF
    if ! INCLUDE=$W/lh wcl386 -q -bt=linux -l=linux "-fo=$DO/" "-fe=$DO/srvprobe" "$DO/srvprobe.c" > "$DO/srvprobe.log" 2>&1; then
        srv_flags=(-DRDCU_SRV_NO_MMAP)
        echo "rdcusrtv: mmap/mprotect unavailable; no guard page (srvprobe.log)"
    fi
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -w3 -wcd=201 "${srv_flags[@]}" "-I$TD/srvwin" "-I$SER" "-fo=$DO/" "-fe=$DO/rdcusrtv" "$CLASS_DIR/tests/host/rdcusrtv.c" "$CLASS_DIR/tests/host/rdcusrtm.c" "$SER/rdcusrac.c" "$SER/rdcusrch.c" "${SER_TEST_MODULES[@]}"
    run "$DO/rdcusrtv"
    # sermodel switches to a separate deferred stack. The Linux runtime checks against the
    # process stack bounds, so compile this model without that check.
    INCLUDE=$W/lh run "$PY" -B "$TD/seralter.py" --nasm "$NASM" --asm "$DS/rdcui14.inc" --glue "$REPO/src/common/rdcusrg.c" --work "$DO/sermodel" -- \
        wcl386 -q -bt=linux -l=linux -s -wx -we -DRDCU_ON_CONTRACT -DRDCU_SER_MODEL -DRDCU_API_V09=1 "-I$REPO/src/include" -DRDCU_CL_BIGMEM "-I{dir}" "-I$DS" "-I$REPO/src/common" "-I$REPO/src/adapt" "-I$CORE_DIR/src/include" "-I$CLASS_DIR/src/include" "-I$CLASS_DIR/src/common" "-I$SER" "-fo={dir}/" "-fe={exe}" \
        "$TD/sermodel.c" "$TD/apimodel.c" "$REPO/src/common/rdcuapi.c" "$REPO/src/common/rdcuxfer.c" "{glue}" "$DS/rdcuos.c" "$SER/rdcusrac.c" "$SER/rdcusrch.c" "$SER/rdcusrpt.c" "$SER/rdcusrcl.c" "${SER_MODULES[@]}" \
        "$REPO/src/adapt/rdcuclad.c" "$REPO/src/adapt/rdcuclch.c" "$REPO/src/adapt/rdcuclcb.c" "$CLASS_DIR/src/common/rdcuclut.c" "$DO/sermodel-swt.obj"
    # the split the driver makes of its pool held to the host model of the allocations (design record 0037, step 3), as build.ps1
    INCLUDE=$W/lh run "$PY" -B "$TD/poolsplit.py" --repo "$REPO" --core "$CORE_DIR" --class "$CLASS_DIR" --wcl wcl386 --host linux --work "$DO/poolsplit"
    # the table of the controllers left to another driver or to the BIOS (design record 0008, section 10)
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we -DRDCU_ON_CONTRACT "-I$DS" "-I$CORE_DIR/src/include" "-fo=$DO/" "-fe=$DO/hidemodel" "$TD/hidemodel.c" "$DS/rdcuos.c" "$DS/rdcuirq.c"
    run "$DO/hidemodel"
    # and its altered copies of rdcuos.c, each of which hidemodel.c must fail
    # (record 0008, section 10; record 0002, section 4.12's option (b))
    INCLUDE=$W/lh run "$PY" -B "$TD/hidealter.py" "${AJ[@]}" --src "$DS/rdcuos.c" --work "$DO/hidealter" -- wcl386 -q -bt=linux -l=linux -w0 -DRDCU_ON_CONTRACT "-I$DS" "-I$CORE_DIR/src/include" "-fo={dir}/" "-fe={exe}" "$TD/hidemodel.c" "{src}" "$DS/rdcuirq.c"
    # The test image's frame clock check (design record 0002, section 4.47.10).
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we -DRDCU_TEST_BUILD "-I$DS" "-I$CORE_DIR/src/include" "-fo=$DO/" "-fe=$DO/framemodel" "$TD/framemodel.c"
    run "$DO/framemodel"
    INCLUDE=$W/lh run "$PY" -B "$TD/framealter.py" "${AJ[@]}" --src "$DS/rdcufrm.c" --work "$DO/framealter" -- wcl386 -q -bt=linux -l=linux -wx -we -DRDCU_TEST_BUILD "-I{dir}" "-I$DS" "-I$CORE_DIR/src/include" "-fo={dir}/" "-fe={exe}" "$TD/framemodel.c"
    # the host on rdc-usb-core's contract (record 0002, section 4.47), as build.ps1
    # (the class side's headers too, which rdcuapid.c's contract form includes: section 4.47.3)
    CL_BIGMEM=-DRDCU_CL_BIGMEM
    CTCL="-DRDCUMS_TAKE_LOST -I$CLASS_DIR/src/basic/storage -I$CLASS_DIR/src/basic/uas -I$CLASS_DIR/src/basic/hid -I$CLASS_DIR/src/basic/cdrom -I$CLASS_DIR/src/include -I$CLASS_DIR/src/common -I$REPO/src/adapt"
    CT_SER_DIR="$CLASS_DIR/src/class/serial"
    CT_AUDIO_INC=("-I$CLASS_DIR/src/class/audio" "-I$CLASS_DIR/src/class/midi")
    CT_AUDIO_UNITS=()
    for u in "$CLASS_DIR"/src/class/audio/*.c "$CLASS_DIR"/src/class/midi/*.c; do
        case "${u##*/}" in rdcuauwg.c|rdcumdwg.c) continue ;; esac
        CT_AUDIO_UNITS+=("$u")
    done
    CT_LINK_SERIAL=("-I$CT_SER_DIR" "$REPO/src/common/rdcusrg.c")
    for unit in rdcusrac rdcusrch rdcusrpt rdcusrcl; do
        CT_LINK_SERIAL+=("$CT_SER_DIR/$unit.c")
    done
    CT_LINK_SERIAL+=("${SER_MODULES[@]}")
    CT_SERIAL=("${CT_LINK_SERIAL[@]}" "$REPO/src/adapt/rdcuclad.c"
        "$REPO/src/adapt/rdcuclch.c" "$CLASS_DIR/src/common/rdcuclut.c")
    # with the core's src/usb4 units of the Thunderbolt handles: one set of services for both (record 0034, section 11.2; question 919)
    CTU4=""
    for u in rdcutbt rdcupcihp tbt_pcihp tbt_brnum tbt_topo tbt_u4cm tbt_xdp tbt_hw tbt_icm tbt_ring cm_live cm_vals rdcutbv cm_status; do CTU4="$CTU4 $CORE_DIR/src/usb4/$u.c"; done
    # and rdc-usb-function-drivers' units the image on the contract links, with rdcuclb.c in ctlink.c (section 4.47.3)
    for u in adapt/rdcuclad adapt/rdcuclch adapt/rdcuclcb common/rdcuclut common/rdcuclsx common/rdcuscmd basic/hid/rdcuhdco basic/hid/rdcuhdrp basic/hid/rdcuhdtp basic/hid/rdcuhdsg adapt/rdcumsux basic/storage/rdcumscw basic/storage/rdcumssl basic/storage/rdcumssg basic/storage/rdcumssv adapt/rdcuuasx basic/uas/rdcuasiu basic/uas/rdcuasdc basic/uas/rdcuasmu basic/uas/rdcuasrp basic/cdrom/rdcuomc; do
        case "$u" in
            adapt/*|*/rdcuhdsg|*/rdcumssg) CTU4="$CTU4 $REPO/src/adapt/${u##*/}.c" ;;
            *) CTU4="$CTU4 $CLASS_DIR/src/$u.c" ;;
        esac
    done
    # the class side's pipe operations on rdc-usb-core's xHCI device layer (design record 0037, gap P), and the
    # altered copies of the reset's upcalls, each of which ctpipes.c must fail, as build.ps1
    CTP="$TD/ctpipes.c $CORE_DIR/src/common/rdcufront.c $CORE_DIR/src/common/rdcupsw.c $CORE_DIR/src/xhci/xhci_pipe.c $REPO/src/adapt/rdcuclad.c $REPO/src/adapt/rdcuclcb.c $REPO/src/adapt/rdcuclch.c $CLASS_DIR/src/common/rdcuclut.c"
    CTAPI_INCLUDES=("-I$REPO/src/common" "-I$REPO/src/include")
    CTAPI_SOURCES=("$REPO/src/common/rdcuxfer.c" "$DS/rdcuxfd.c")
    CTAPI=("${CTAPI_INCLUDES[@]}" "${CTAPI_SOURCES[@]}")
    run "$PY" -B "$TD/inilayout.py" "$NASM" "$DS" "$DO/inilayout.bin"
    for api_version in 0 1; do
        CTWORK="$DO/ct-v$api_version"
        mkdir -p "$CTWORK/ctlink" "$CTWORK/ctpipes"
        CT_MODEL=("${CT_SERIAL[@]}")
        if [ "$api_version" = 1 ]; then
            CT_MODEL+=("$CLASS_DIR/src/basic/hid/rdcuhdco.c" "$CLASS_DIR/src/basic/hid/rdcuhdrp.c"
                "$CLASS_DIR/src/basic/hid/rdcuhdtp.c")
        fi
        INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we -DRDCU_ON_CONTRACT "-I$TD" "-I$DS" "-I$CORE_DIR/src/include" "-I$CORE_DIR/src/common" "-I$REPO/src/common" "-I$REPO/src/include" $CTCL "-fo=$CTWORK/" "-fe=$CTWORK/ctmodel" "-DRDCU_API_V09=$api_version" "$TD/ctmodel.c" "$DS/rdcuxfd.c" "$CORE_DIR/src/common/rdcupsw.c" "$REPO/src/common/rdcuapi.c" "$REPO/src/common/rdcuxfer.c" "${CT_MODEL[@]}"
        if [ "$api_version" = 1 ]; then
            mkdir -p "$DO/ct-test"
            INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we -DRDCU_ON_CONTRACT -DRDCU_TEST_BUILD "-I$TD" "-I$DS" "-I$CORE_DIR/src/include" "-I$CORE_DIR/src/common" "-I$REPO/src/common" "-I$REPO/src/include" $CTCL "-fo=$DO/ct-test/" "-fe=$DO/ct-test/ctmodel" "-DRDCU_API_V09=$api_version" "$TD/ctmodel.c" "$DS/rdcuxfd.c" "$CORE_DIR/src/common/rdcupsw.c" "$REPO/src/common/rdcuapi.c" "$REPO/src/common/rdcuxfer.c" "${CT_MODEL[@]}" "$DS/rdcufrm.c"
        fi
        run "$CTWORK/ctmodel"
        INCLUDE=$W/lh run "$PY" -B "$TD/ctalter.py" "${AJ[@]}" --api-version "$api_version" --dos "$DS" --work "$CTWORK/ctalter" -- wcl386 -q -bt=linux -l=linux -w0 -DRDCU_ON_CONTRACT "-I{dir}" "-I$TD" "-I$DS" "-I$CORE_DIR/src/include" "-I$CORE_DIR/src/common" "-I$REPO/src/common" "-I$REPO/src/include" $CTCL "-fo={dir}/" "-fe={exe}" "-DRDCU_API_V09=$api_version" "$TD/ctmodel.c" "$DS/rdcuxfd.c" "$CORE_DIR/src/common/rdcupsw.c" "$REPO/src/common/rdcuapi.c" "$REPO/src/common/rdcuxfer.c" "${CT_MODEL[@]}"
        CTLINK_FLAGS=(-q -bt=linux -l=linux -w0 -DRDCU_ON_CONTRACT "$POOL_DEF" "$CL_BIGMEM" "-DRDCU_API_V09=$api_version" "-I$TD" "-I$DS" "-I$CORE_DIR/src/include" "-I$CORE_DIR/src/usb4" "-I$CORE_DIR/src/xhci" "-I$CORE_DIR/src/common" $CTCL "${CTAPI_INCLUDES[@]}")
        INCLUDE=$W/lh run wcl386 "${CTLINK_FLAGS[@]}" "${CT_AUDIO_INC[@]}" "${CTAPI_SOURCES[@]}" "-fo=$CTWORK/ctlink/" "-fe=$CTWORK/ctlink/ctlink" "$TD/ctlink.c" "${CORE_UNITS[@]}" $CTU4 "${CT_LINK_SERIAL[@]}" "${CT_AUDIO_UNITS[@]}"
        INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -w0 -DRDCU_ON_CONTRACT "$POOL_DEF" "$CL_BIGMEM" "-DRDCU_API_V09=$api_version" "-I$TD" "-I$DS" "-I$CORE_DIR/src/include" "-I$CORE_DIR/src/xhci" "-I$CORE_DIR/src/common" $CTCL "${CTAPI[@]}" "-fo=$CTWORK/ctpipes/" "-fe=$CTWORK/ctpipes/ctpipes" $CTP
        say "DOS contract link and pipe checks with RDCU_API_V09=$api_version"
        run "$CTWORK/ctlink/ctlink"
        if [ "$api_version" = 0 ]; then
            INCLUDE=$W/lh run "$PY" -B "$TD/uasalter.py" --core "$CORE_DIR" --adapt "$REPO/src/adapt" --objects "$CTWORK/ctlink" --work "$CTWORK/uasalter" -- wcl386 "${CTLINK_FLAGS[@]}" "${CT_AUDIO_INC[@]}"
        fi
        run "$CTWORK/ctpipes/ctpipes"
        INCLUDE=$W/lh run "$PY" -B "$TD/ctpalter.py" "${AJ[@]}" --dos "$DS" --work "$CTWORK/ctpalter" -- wcl386 -q -bt=linux -l=linux -w0 -DRDCU_ON_CONTRACT "$POOL_DEF" "$CL_BIGMEM" "-DRDCU_API_V09=$api_version" "-I{dir}" "-I$TD" "-I$DS" "-I$CORE_DIR/src/include" "-I$CORE_DIR/src/xhci" "-I$CORE_DIR/src/common" $CTCL "${CTAPI[@]}" "-fo={dir}/" "-fe={exe}" $CTP
    done
    # the interface's dispatch's model test (design record 0007; record 0011, section 15, step 2)
    INCLUDE=$W/lh run wcl386 -q -DRDCU_API_V09=1 -bt=linux -l=linux -wx -we "-I$REPO/src/common" "-I$REPO/src/include" "-fo=$DO/" "-fe=$DO/apimodel" "$TD/apimodel.c" "$REPO/src/common/rdcuapi.c" "$REPO/src/common/rdcuxfer.c"
    INCLUDE=$W/lh run wcl386 -q -DRDCU_API_V09=0 -bt=linux -l=linux -wx -we "-I$REPO/src/common" "-I$REPO/src/include" "-fo=$DO/" "-fe=$DO/api08" "$TD/apimodel.c" "$REPO/src/common/rdcuapi.c" "$REPO/src/common/rdcuxfer.c"
    INCLUDE=$W/lh run wcl386 -q -DRDCU_DOS_AUDIO -DRDCU_API_V09=1 -bt=linux -l=linux -wx -we "-I$CLASS_DIR/src/class/audio" "-I$REPO/src/common" "-I$REPO/src/include" "-fo=$DO/" "-fe=$DO/audapi" "$TD/apimodel.c" "$REPO/src/common/rdcuapi.c" "$REPO/src/common/rdcuxfer.c"
    run "$DO/audapi"
    INCLUDE=$W/lh run "$PY" -B "$TD/apialter.py" "${AJ[@]}" --audio --src "$REPO/src/common/rdcuapi.c" --work "$DO/audalter" -- wcl386 -q -DRDCU_DOS_AUDIO -DRDCU_API_V09=1 -bt=linux -l=linux -w0 "-I$CLASS_DIR/src/class/audio" "-I$REPO/src/common" "-I$REPO/src/include" "-fo={dir}/" "-fe={exe}" "$TD/apimodel.c" "{src}" "$REPO/src/common/rdcuxfer.c"
    INCLUDE=$W/lh run "$PY" -B "$TD/audwalter.py" --worker "$DS/rdcuusbc.c" --api "$DS/rdcuapid.c" --class "$CLASS_DIR" --work "$DO/audworker" --target linux
    INCLUDE=$W/lh run "$PY" -B "$TD/audring.py" --target linux --class "$CLASS_DIR" --work "$DO/audring"
    INCLUDE=$W/lh run "$PY" -B "$TD/vsndmodel.py" --target linux --class "$CLASS_DIR" --work "$DO/vsndmodel"
    INCLUDE=$W/lh run "$PY" -B "$TD/prbmodel.py" --target linux --work "$DO/prbmodel"
    INCLUDE=$W/lh run "$PY" -B "$TD/audbridge.py" --target linux --class "$CLASS_DIR" --work "$DO/audbridge"
    INCLUDE=$W/lh run "$PY" -B "$TD/audclass.py" "$REPO" --target linux --class "$CLASS_DIR" --core "$CORE_DIR" --work "$DO/audclass"
    run "$DO/apimodel"
    run "$DO/api08"
    # The camera glue's model and its altered copies run on every build.
    CAM_VIDEO=$CLASS_DIR/src/class/video
    CAM_INC=("$POOL_DEF" "-I$REPO/src/common" "-I$REPO/src/include" "-I$CAM_VIDEO" "-I$CLASS_DIR/src/include" "-I$REPO/src/adapt" "-I$CORE_DIR/src/include")
    CAM_MODEL=("$TD/apimodel.c" "$TD/camgmod.c" "$REPO/src/common/rdcuapi.c" "$REPO/src/common/rdcuxfer.c" "$REPO/src/common/rdcucamp.c")
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we -DRDCU_API_V09=1 -DRDCU_CAM_GLUE "${CAM_INC[@]}" "-fo=$DO/" "-fe=$DO/camgmod" "${CAM_MODEL[@]}" "$REPO/src/common/rdcucamg.c"
    run "$DO/camgmod"
    INCLUDE=$W/lh run "$PY" -B "$TD/camgaltr.py" "${AJ[@]}" --src "$REPO/src/common/rdcucamg.c" --work "$DO/camgaltr" -- wcl386 -q -bt=linux -l=linux -w0 -DRDCU_API_V09=1 -DRDCU_CAM_GLUE "${CAM_INC[@]}" "-fo={inc}/" "-fe={exe}" "${CAM_MODEL[@]}" "{src}"
    # the service pass on the real class binding (record 0036)
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we -DRDCU_ON_CONTRACT -DRDCU_CAM_GLUE "${CAM_INC[@]}" "-I$CLASS_DIR/src/common" "-fo=$DO/" "-fe=$DO/camsvcmod" "$TD/camsvcmod.c" "$REPO/src/adapt/rdcuclch.c" "$CLASS_DIR/src/common/rdcuclut.c" "$REPO/src/common/rdcucamg.c" "$REPO/src/common/rdcucamp.c"
    run "$DO/camsvcmod"
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "${CAM_INC[@]}" "-fo=$DO/" "-fe=$DO/camprmod" "$TD/camprmod.c" "$REPO/src/common/rdcucamp.c"
    run "$DO/camprmod"
    INCLUDE=$W/lh run "$PY" -B "$TD/camprltr.py" "${AJ[@]}" --src "$REPO/src/common/rdcucamp.c" --work "$DO/camprltr" -- wcl386 -q -bt=linux -l=linux -w0 "${CAM_INC[@]}" "-fo={inc}/" "-fe={exe}" "$TD/camprmod.c" "{src}"
    INCLUDE=$W/lh run "$PY" -B "$TD/apialter.py" "${AJ[@]}" --src "$REPO/src/common/rdcuapi.c" --work "$DO/apialter" -- wcl386 -q -DRDCU_API_V09=1 -bt=linux -l=linux -w0 "-I$REPO/src/common" "-I$REPO/src/include" "-fo={dir}/" "-fe={exe}" "$TD/apimodel.c" "{src}" "$REPO/src/common/rdcuxfer.c"
    INCLUDE=$W/lh run "$PY" -B "$TD/apialter.py" "${AJ[@]}" --flag-off --src "$REPO/src/common/rdcuapi.c" --work "$DO/api08alter" -- wcl386 -q -DRDCU_API_V09=0 -bt=linux -l=linux -w0 "-I$REPO/src/common" "-I$REPO/src/include" "-fo={dir}/" "-fe={exe}" "$TD/apimodel.c" "{src}" "$REPO/src/common/rdcuxfer.c"
    # Generic ownership, FIFO reads and benchmark on one-active and queued cores (record 0045).
    INCLUDE=$W/lh run wcl386 -q -DRDCU_XFER_MODEL -bt=linux -l=linux -wx -we "-I$REPO/src/common" "-I$REPO/src/include" "-fo=$DO/" "-fe=$DO/xfermodel" "$TD/xfermodel.c" "$REPO/src/common/rdcuxfer.c"
    run "$DO/xfermodel"
    INCLUDE=$W/lh run "$PY" -B "$TD/xferalter.py" "${AJ[@]}" --min-copies 120 --src "$REPO/src/common/rdcuxfer.c" --work "$DO/xferalter" -- wcl386 -q -DRDCU_XFER_MODEL -bt=linux -l=linux -w0 "-I$REPO/src/common" "-I$REPO/src/include" "-fo={dir}/" "-fe={exe}" "$TD/xfermodel.c" "{src}"
    # Interrupt reads through the pinned UHCI core, the DOS layer and the adapter.
    UHCI_DIR=$DO/uhcixfer
    mkdir -p "$UHCI_DIR"
    UHCI_FLAGS=(-q -bt=linux -l=linux -wx -we -DRDCU_ON_CONTRACT -DRDCU_API_V09=1
        "-I$CORE_DIR/src/include" "-I$CORE_DIR/src/common" "-I$CORE_DIR/src/uhci" "-I$CORE_DIR/tests/host"
        "-I$REPO/src/common" "-I$REPO/src/include" "-I$DS" "-I$REPO/src/adapt" "-I$CLASS_DIR/src/include")
    UHCI_SOURCES=("$TD/uhcixfer.c" "$REPO/src/common/rdcuxfer.c" "$REPO/src/adapt/rdcuclad.c"
        "$REPO/src/adapt/rdcuclch.c" "$CORE_DIR/tests/host/fakehost.c")
    for unit in rdcufront rdcudev rdcuctl rdcukept usbxfer usbenum usbhub usbclass usbutil dmapool usbsched usblogw usbiso rdcuiso; do
        UHCI_SOURCES+=("$CORE_DIR/src/common/$unit.c")
    done
    INCLUDE=$W/lh run wcl386 "${UHCI_FLAGS[@]}" "-fo=$UHCI_DIR/" "-fe=$UHCI_DIR/uhcixfer" "${UHCI_SOURCES[@]}" "$DS/rdcuxfd.c"
    run "$UHCI_DIR/uhcixfer"
    INCLUDE=$W/lh run "$PY" -B "$TD/xferalter.py" "${AJ[@]}" --uhci --src "$DS/rdcuxfd.c" --work "$UHCI_DIR/alter" -- wcl386 "${UHCI_FLAGS[@]}" '-fo={dir}/' '-fe={exe}' "${UHCI_SOURCES[@]}" '{src}'
    # the log on rdc-usb-core's text ring and export (record 0007, section 16), as build.ps1
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$CORE_DIR/src/include" "-I$CORE_DIR/src/common" "-I$DS" "-fo=$DO/" "-fe=$DO/lgxmodel" "$TD/lgxmodel.c" "$DS/rdculgx.c" "$CORE_DIR/src/common/usblogx.c" "$CORE_DIR/src/common/usblogw.c"
    run "$DO/lgxmodel"
    # the mixer settings file's parser (record 0035, section 5) on the build host, and its
    # altered copies, each of which the model must fail
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$REPO/src/common" "-I$REPO/src/include" "-fo=$DO/" "-fe=$DO/inimodel" "$TD/inimodel.c" "$REPO/src/common/rdcuini.c"
    run "$DO/inimodel"
    INCLUDE=$W/lh run "$PY" -B "$TD/inialter.py" "${AJ[@]}" --src "$REPO/src/common/rdcuini.c" --work "$DO/inialter" -- wcl386 -q -bt=linux -l=linux -w0 "-I$REPO/src/common" "-I$REPO/src/include" "-I{inc}" "-fo={inc}/" "-fe={exe}" "$TD/inimodel.c" "{src}"
    # the CD link's and the MSCDEX half's model test (design record 0011, section 11)
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we -DRDCU_ON_CONTRACT "-I$REPO/src/common" "-I$DS" "-I$CLASS_DIR/src/basic/cdrom" "-I$CLASS_DIR/src/basic/storage" "-I$CLASS_DIR/src/include" "-I$CLASS_DIR/src/common" "-I$REPO/src/adapt" "-I$CLASS_DIR/tests/host" "-I$CORE_DIR/src/include" "-fo=$DO/" "-fe=$DO/cdmodel" "$TD/cdmodel.c" "$REPO/src/common/rdcucdx.c" "$REPO/src/common/rdcucdl.c" "$CLASS_DIR/src/basic/cdrom/rdcucdco.c" "$CLASS_DIR/src/basic/cdrom/rdcucdmc.c" "$CLASS_DIR/tests/host/rdcucdtf.c"
    run "$DO/cdmodel"
    INCLUDE=$W/lh run "$PY" -B "$TD/cdalter.py" "${AJ[@]}" --src "$REPO/src/common/rdcucdl.c" --work "$DO/cdalter" -- wcl386 -q -bt=linux -l=linux -w0 -DRDCU_ON_CONTRACT "-I$REPO/src/common" "-I$DS" "-I$CLASS_DIR/src/basic/cdrom" "-I$CLASS_DIR/src/basic/storage" "-I$CLASS_DIR/src/include" "-I$CLASS_DIR/src/common" "-I$REPO/src/adapt" "-I$CLASS_DIR/tests/host" "-I$CORE_DIR/src/include" "-fe={exe}" "$TD/cdmodel.c" "$REPO/src/common/rdcucdx.c" "{src}" "$CLASS_DIR/src/basic/cdrom/rdcucdco.c" "$CLASS_DIR/src/basic/cdrom/rdcucdmc.c" "$CLASS_DIR/tests/host/rdcucdtf.c"
    # the block layer's model test, and a storage device stopped for its removal (record 0002, section 4.25)
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$REPO/src/common" "-I$DS" "-fo=$DO/" "-fe=$DO/blkmodel" "$TD/blkmodel.c" "$REPO/src/common/rdcublk.c"
    run "$DO/blkmodel"
    INCLUDE=$W/lh run "$PY" -B "$TD/fsalter.py" "${AJ[@]}" --src "$REPO/src/common/rdcublk.c" --work "$DO/fsalter" -- wcl386 -q -bt=linux -l=linux -w0 "-I$REPO/src/common" "-I$DS" "-fo={inc}/" "-fe={exe}" "$TD/blkmodel.c" "{inc}/rdcublk.c"
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we -DRDCU_ON_CONTRACT "-I$DS" "-I$CLASS_DIR/src/basic/storage" "-I$CLASS_DIR/src/include" "-I$CLASS_DIR/src/common" "-I$REPO/src/adapt" "-I$CORE_DIR/src/include" "-fo=$DO/" "-fe=$DO/ejmodel" "$TD/ejmodel.c"
    run "$DO/ejmodel"
    # the host test of the checks of RDCUCORE.BIN's header and length (record 0002, section 4.38)
    run "$NASM" -f obj "-I$DS/" -o "$DO/loadmdl.obj" "$TD/loadmdl.asm"
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-fo=$DO/" "-fe=$DO/loadmodel" "$TD/loadmodel.c" "$DO/loadmdl.obj"
    run "$DO/loadmodel"
    # the take-over's match of a disk to a BIOS disk (record 0002, sections 4.5 and 4.34), and its altered copies
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$REPO/src/common" "-I$DS" "-I$REPO/src/include" "-fo=$DO/" "-fe=$DO/bmmodel" "$TD/bmmodel.c"
    run "$DO/bmmodel"
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$DS" "-fo=$DO/" "-fe=$DO/bsmodel" "$TD/bsmodel.c"
    run "$DO/bsmodel"
    INCLUDE=$W/lh run "$PY" -B "$TD/bsalter.py" "${AJ[@]}" --src "$DS/rdcubscr.c" --work "$DO/bsalter" -- wcl386 -q -bt=linux -l=linux -w0 "-I{dir}" "-I$DS" "-fo={dir}/" "-fe={exe}" "$TD/bsmodel.c"
    INCLUDE=$W/lh run "$PY" -B "$TD/bmalter.py" "${AJ[@]}" --src "$DS/rdcubm.c" --work "$DO/bmalter" -- wcl386 -q -bt=linux -l=linux -w0 "-I$REPO/src/common" "-I{inc}" "-I$DS" "-I$REPO/src/include" "-fo={inc}/" "-fe={exe}" "$TD/bmmodel.c"
    # INIT's proof lines worded by the image (record 0002, section 4.50), and its altered copies
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$REPO/src/common" "-I$DS" "-fo=$DO/" "-fe=$DO/rptmodel" "$TD/rptmodel.c"
    run "$DO/rptmodel"
    INCLUDE=$W/lh run "$PY" -B "$TD/rptalter.py" "${AJ[@]}" --src "$DS/rdcurpt.c" --work "$DO/rptalter" -- wcl386 -q -bt=linux -l=linux -w0 "-I$REPO/src/common" "-I{inc}" "-I$DS" "-fo={inc}/" "-fe={exe}" "$TD/rptmodel.c"
    # a departure a served disk's own command meets (record 0015), and the altered copies of rdcurw.c and rdcubm.c
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$REPO/src/common" "-I$CLASS_DIR/src/common" "-I$DS" "-fo=$DO/" "-fe=$DO/rwmodel" "$TD/rwmodel.c" "$REPO/src/common/rdcublk.c" "$CLASS_DIR/src/common/rdcuscmd.c"
    run "$DO/rwmodel"
    INCLUDE=$W/lh run "$PY" -B "$TD/rwalter.py" "${AJ[@]}" --src "$DS" --work "$DO/rwalter" -- wcl386 -q -bt=linux -l=linux -w0 "-I$REPO/src/common" "-I$CLASS_DIR/src/common" "-I{inc}" "-I$DS" "-fo={inc}/" "-fe={exe}" "$TD/rwmodel.c" "$REPO/src/common/rdcublk.c" "$CLASS_DIR/src/common/rdcuscmd.c"
    # the disks held across an APM suspend, with the slots' watch (record 0002, section 4.42)
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$REPO/src/common" "-I$DS" "-fo=$DO/" "-fe=$DO/holdmodel" "$TD/holdmodel.c"
    run "$DO/holdmodel"
    # the core contract's version (design record 0002, section 4.14): from the core's
    # src/include/rdcuhost.h, into the image's header and the shell's check at loading
    HOSTH=$CORE_DIR/src/include/rdcuhost.h
    CMAJ=$(sed -n -E 's/^#define[[:space:]]+RDCU_CONTRACT_MAJOR[[:space:]]+([0-9]+)UL.*/\1/p' "$HOSTH" | tr -d '\r')
    CMIN=$(sed -n -E 's/^#define[[:space:]]+RDCU_CONTRACT_MINOR[[:space:]]+([0-9]+)UL.*/\1/p' "$HOSTH" | tr -d '\r')
    if [ "$(echo "$CMAJ" | wc -w)" != 1 ] || [ "$(echo "$CMIN" | wc -w)" != 1 ]; then
        echo "No RDCU_CONTRACT_MAJOR and MINOR in $HOSTH." >&2; exit 1
    fi
    CONTRACT=$(printf '%08X' $(( (CMAJ << 16) | CMIN )))
    CONTRACT_DEF=-DRDCU_CONTRACT=0x$CONTRACT
    SETTINGS_COUNT=$(sed -nE 's/^#define[[:space:]]+RDCU_SET_COUNT[[:space:]]+([0-9]+)UL[[:space:]]*$/\1/p' "$HOSTH" | tr -d '\r')
    case "$SETTINGS_COUNT" in
        ''|*[!0-9]*) echo 'Expected one numeric RDCU_SET_COUNT in rdcuhost.h.' >&2; exit 1 ;;
    esac
    OFFER_COUNT_DEF="-DRDHO_CORE_SETTING_COUNT=$SETTINGS_COUNT"
    # The shipped build uses interface 0.13. Set RDCU_API_V09=0 for a 0.8 comparison image.
    API_VERSION=${RDCU_API_V09:-1}
    case $API_VERSION in
        0|1) ;;
        *) echo 'RDCU_API_V09 must be 0 or 1.' >&2; exit 2 ;;
    esac
    API_DEF="-DRDCU_API_V09=$API_VERSION"
    say "the core contract's version $CMAJ.$CMIN ($CONTRACT_DEF), from rdc-usb-core's src/include/rdcuhost.h"
    arith_tests
    # the interface's two headers held to one list (design record 0007, section 3.6)
    run "$PY" -B "$REPO/scripts/check-api.py" --self-test
    run "$PY" -B "$REPO/scripts/check-api.py"
    # the programmer's guide held to the header, and its examples compiled in every combination it names
    run "$PY" -B "$REPO/scripts/check-devguide.py" --self-test
    WATCOM=$W run "$PY" -B "$REPO/scripts/check-devguide.py" --nasm "$NASM" --work "$DO/devguide"
    # the link block of the hand-over to the Windows 9x boot VxD held to one layout (record 0051, section 6.1)
    INCLUDE=$W/lh run "$PY" -B "$REPO/scripts/check-bhl.py" --self-test --nasm "$NASM" --class "$CLASS_DIR" --work "$DO/bhlself" -- wcl386 -q -bt=linux -l=linux -wx -we "-I{inc}" "-I{fd}" "{def}" "-fo={dir}/" "-fe={exe}" "{src}"
    INCLUDE=$W/lh run "$PY" -B "$REPO/scripts/check-bhl.py" --nasm "$NASM" --class "$CLASS_DIR" --work "$DO/bhl" -- wcl386 -q -bt=linux -l=linux -wx -we "-I{inc}" "-I{fd}" "{def}" "-fo={dir}/" "-fe={exe}" "{src}"
    run "$PY" -B "$REPO/scripts/check-ptr.py" --self-test
    run "$PY" -B "$REPO/scripts/check-ptr.py"
    # the commits the image is built from, for RDCU_FN_INFO (design record 0007, section 3.4)
    hexb() { grep -v -E '^[[:space:]]*(#|$)' "$1" | tr -d '\r' | sed -E 's/^[[:space:]]+//; s/[[:space:]]+$//' | sed -E 's/(..)/0x\1, /g; s/, $//'; }
    printf '/* written by scripts/build.sh: the commits src/dos/core.commit and class.commit name */\n#define RDCU_CORE_COMMIT %s\n#define RDCU_CLASS_COMMIT %s\n' \
        "$(hexb "$DS/core.commit")" "$(hexb "$DS/class.commit")" > "$DO/rdcupins.h"
    printf '#define RDCU_CAM_POOL_MAX %s\n' "$POOL_MAX_KB" >> "$DO/rdcupins.h"
    run "$PY" -I -B "$TD/pkgmodel.py" --script "$REPO/scripts/rdcu-package.py" --work "$DO/pkgmodel"
    run "$PY" -I -B "$REPO/scripts/rdcu-package.py" --out "$DO"
    run "$NASM" -f bin "-I$DS/" "-I$REPO/src/include/" "-I$DO/" $CONTRACT_DEF "$OFFER_COUNT_DEF" "$API_DEF" --before "[map symbols $DO/rdcudos.map]" -o "$DOUT/RDCUDOS.SYS" "$DS/rdcudos.asm"
    # the symbol map, for Setup's memory figure (design record 0048, section 10.6), leaves the
    # image as it is: the shell assembled without it is the same bytes
    run "$NASM" -f bin "-I$DS/" "-I$REPO/src/include/" "-I$DO/" $CONTRACT_DEF "$OFFER_COUNT_DEF" "$API_DEF" -o "$DO/rdcudos-nomap.sys" "$DS/rdcudos.asm"
    run cmp "$DO/rdcudos-nomap.sys" "$DOUT/RDCUDOS.SYS"
    # the room left in the shell's segment, for whoever adds to it (record 0002, section 4.54)
    run "$PY" -I -B "$REPO/scripts/shell-room.py" "$DO/rdcudos.map"
    # the link to the Windows 9x boot VxD (record 0051, section 6) in the 0.8 shell, WINBOOT on, not shipped
    run "$NASM" -f bin "-I$DS/" "-I$REPO/src/include/" "-I$DO/" $CONTRACT_DEF "$OFFER_COUNT_DEF" -DRDCU_API_V09=0 -DRDCU_WINBOOT_ON=1 -o "$DO/rdcudosb.sys" "$DS/rdcudos.asm"
    # the shell's resident offsets the enhanced mode VxD finds its startup declaration by
    # (design record 0010, section 21.6), checked against the built shell below
    run "$PY" -I -B "$REPO/scripts/rdcu-package.py" --locator "$DO" --nasm "$NASM" --contract "0x$CONTRACT" --settings-count "$SETTINGS_COUNT"
    # its A20, INT 13h return and processor test, the driver's own lines run on an interpreter
    # (design record 0013, sections 3.1 to 3.3)
    run "$PY" -B "$REPO/tests/dos-host/shellvec.py" "${AJ[@]}" --nasm "$NASM" --work "$DO/shellvec"
    # the handlers' pointers put back at INT 19h (design record 0019)
    run "$PY" -B "$TD/rstunhook.py" --nasm "$NASM" --work "$DO/rstunhook"
    run "$PY" -B "$TD/shellapi.py" --nasm "$NASM" --work "$DO/shellapi" --obj "$DO" --contract "0x$CONTRACT" --api-version "$API_VERSION" --built "$DOUT/RDCUDOS.SYS" --settings-count "$SETTINGS_COUNT"
    # the CD device's requests, to the image and to the VxD (design record 0010, section 21.1)
    run "$PY" -B "$TD/cdstub.py" "${AJ[@]}" --nasm "$NASM" --work "$DO/cdstub" --obj "$DO" --contract "0x$CONTRACT" --settings-count "$SETTINGS_COUNT"
    run "$PY" -B "$TD/mousrdr.py" --nasm "$NASM" --work "$DO/mousrdr"
    run "$PY" -B "$TD/kbcmodel.py" --nasm "$NASM" --work "$DO/kbcmodel"
    run "$PY" -B "$REPO/tests/dos-host/initroom.py" --nasm "$NASM" --src "$DS" --include "$REPO/src/include" --obj "$DO" --contract "0x$CONTRACT" --api-version "$API_VERSION" --settings-count "$SETTINGS_COUNT"
    # the driver in an upper memory block smaller than its file (record 0002, section 4.56)
    run "$PY" -B "$TD/initfits.py" --nasm "$NASM" --src "$DS" --include "$REPO/src/include" --obj "$DO" --contract "0x$CONTRACT" --api-version "$API_VERSION" --settings-count "$SETTINGS_COUNT"
    run "$PY" -B "$TD/stagroom.py" --nasm "$NASM" --work "$DO/stagroom" --obj "$DO" --contract "0x$CONTRACT" --settings-count "$SETTINGS_COUNT"
    run "$PY" -B "$TD/earlyroom.py" --nasm "$NASM" --src "$DS" --include "$REPO/src/include" --obj "$DO" --contract "0x$CONTRACT" --api-version "$API_VERSION" --settings-count "$SETTINGS_COUNT"
    run "$PY" -B "$TD/pinread.py"
    run "$PY" -B "$TD/irqshmodel.py" --nasm "$NASM" --work "$DO/irqshmodel"
    run "$PY" -B "$TD/rtcauto.py" --nasm "$NASM" --work "$DO/rtcauto"
    run "$PY" -B "$TD/pend16.py" --nasm "$NASM" --work "$DO/pend16"
    # INT 14h of the USB serial ports, not yet in the driver, on the 8086 machine of
    # tests/arith/i86.py over a fake request loop, with its altered copies (design record 0016,
    # section 8, step 3)
    run "$PY" -B "$REPO/tests/arith/ser14test.py" --nasm "$NASM" --work "$DO/ser14"
    # RDCUDOS.SYS's INIT half of the hand-over from RDCUBOOT.BIN (ldr_ask, ldr_stop, ldr_check,
    # ldr_drvstop, ldr_bootmore, ldr_back and rdcu_fail), the driver's own lines run on the 386
    # interpreter, with its altered copies (design record 0017, section 10.5, step 5)
    # The INIT model also runs the streamed RDCUSBD.INI parser and its altered copies.
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$DS" "-fo=$DO/" "-fe=$DO/iniimage" "$TD/iniimage.c" "$DS/rdcuini3.c"
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we -DRDCU_TEST_BUILD "-I$DS" "-fo=$DO/" "-fe=$DO/iniimage-test" "$TD/iniimage.c" "$DS/rdcuini3.c"
    INCLUDE=$W/lh run "$PY" -B "$REPO/tests/win386/vxdalter.py" --snapshot-model --wcl wcl386 --host linux --nasm "$NASM" --work "$DO/ini-vxd" --core "$CORE_DIR/src/include" --package "$DO"
    run "$PY" -B "$REPO/tests/dos-host/initmodel.py" "${AJ[@]}" --nasm "$NASM" --work "$DO/initmodel" --contract "0x$CONTRACT" --host-header "$HOSTH" --ini-parsers "$DO/iniimage" "$DO/iniimage-test" --ini-models "$DO/ct-v1/ctmodel" "$DO/ct-test/ctmodel" "$DO/ini-vxd/vxdmodel"
    run "$PY" -B "$REPO/tests/dos-host/biosread.py" "${AJ[@]}" --nasm "$NASM" --work "$DO/biosread"
    run "$PY" -B "$TD/boundrig.py" self-test
    # RDCUDOS.SYS's check of the disk DOS started from (rdcu_bootdisk and bd_bootusb), the driver's
    # own lines run on the 386 interpreter, with its altered copies (design record 0002, section
    # 4.12's option (b); record 0008, section 10.10)
    run "$PY" -B "$REPO/tests/dos-host/bootdmodel.py" "${AJ[@]}" --nasm "$NASM" --work "$DO/bootdmodel"
    # the shell's request for INIT's proof lines and their print (record 0002, section 4.50)
    run "$PY" -B "$REPO/tests/dos-host/rptext.py" "${AJ[@]}" --nasm "$NASM" --work "$DO/rptext"
    # the service of the BIOS's USB boot disk: the hold, the ORIG13 entry, the CHS checks and
    # INIT's half (design record 0051, section 4)
    run "$PY" -B "$REPO/tests/dos-host/bhmodel.py" "${AJ[@]}" --nasm "$NASM" --work "$DO/bhmodel"
    # the DOS side of the link to the Windows 9x boot VxD (design record 0051, section 6)
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$DS" "-I$REPO/src/include" "-I$CLASS_DIR/src/include" "-fo=$DO/" "-fe=$DO/wbmodel" "$TD/wbmodel.c"
    run "$DO/wbmodel"
    INCLUDE=$W/lh run "$PY" -B "$TD/wbalter.py" "${AJ[@]}" --src "$DS/rdcuwbl.c" --work "$DO/wbalter" -- wcl386 -q -bt=linux -l=linux -w0 "-I{dir}" "-I$REPO/src/include" "-I$CLASS_DIR/src/include" "-fo={dir}/" "-fe={exe}" "$TD/wbmodel.c"
    run "$PY" -B "$TD/wbshmodel.py" "${AJ[@]}" --nasm "$NASM" --work "$DO/wbshmodel"
    # the disks found again after Windows (record 0002, section 4.16)
    run "$PY" -B "$TD/backmodel.py" --nasm "$NASM" --work "$DO/backmodel"
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$DS" "-fo=$DO/" "-fe=$DO/backmodel.exe" "$TD/backmodel.c"
    run "$DO/backmodel.exe"
    # the take-back after Windows 3.x from the USB disk (record 0051, section 5.5), not yet linked
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$DS" "-fo=$DO/" "-fe=$DO/wbvmodel" "$TD/wbvmodel.c"
    run "$DO/wbvmodel"
    INCLUDE=$W/lh run "$PY" -B "$TD/wbvalter.py" "${AJ[@]}" --src "$DS/rdcuwbv.c" --work "$DO/wbvalter" -- wcl386 -q -bt=linux -l=linux -w0 "-I{dir}" "-fo={dir}/" "-fe={exe}" "$TD/wbvmodel.c"
    # the CD device for MSCDEX (design record 0011, section 5)
    run "$NASM" -f bin "-I$REPO/src/include/" -o "$DOUT/RDCUCD.SYS" "$REPO/src/cdrom/rdcucd.asm"
    # RDCUWAPI.COM (design record 0007, section 14): its host test, then the program
    run "$PY" -B "$REPO/tests/dos-host/wapitest.py" --nasm "$NASM" --work "$DO/wapitest"
    run "$NASM" -f bin "-I$REPO/src/include/" -o "$DOUT/RDCUWAPI.COM" "$REPO/src/dostools/rdcuwapi.asm"
    # WINUSB's options for its core image (its build.sh), stack checking off (-s), and each
    # function in a segment of its own (-zm), so that the link leaves out what nothing calls
    # (design record 0002, section 4.52)
    CF="-q -bt=windows -mf -s -zl -zm -ox -wx -we -zp4 -ei -I$DS"
    CI="-I$CORE_DIR/src/include"
    # the class-driver contract, its adapter's contract form, the seam host's twin and the helpers
    # (record 0002, sections 4.44 and 4.47.3)
    UI="-I$CLASS_DIR/src/include -I$CLASS_DIR/src/common -I$REPO/src/adapt"
    KI="-I$CLASS_DIR/src/basic/storage -I$CLASS_DIR/src/basic/uas $UI"
    HI="-I$CLASS_DIR/src/basic/hid $UI"
    DI="-I$CLASS_DIR/src/basic/cdrom"
    MI="-I$REPO/src/common"
    AI="-I$REPO/src/include"
    # the image, on rdc-usb-core's host contract (record 0002, sections 4.47 to 4.47.5), as build.ps1
    # builds and holds it: this host's units, the core's contract build, rdc-usb-function-drivers'
    # contract forms with the cores they bind, and the units of design record 0034, each with
    # RDCU_ON_CONTRACT; no unit of the core's interim seam; its test build into out/dos/test
    CT="-DRDCU_ON_CONTRACT -DRDCU_DOS_AUDIO -DRDCUMS_TAKE_LOST $CL_BIGMEM $API_DEF"
    AUDIO_INC="-I$CLASS_DIR/src/class/audio -I$CLASS_DIR/src/class/midi"
    # the base's side of the sound and camera parts, with each part left out and loaded (design
    # record 0055, section 6), and its altered copies
    PART_CC=(-q -bt=linux -l=linux -wx -we -wcd=202 -DRDCU_ON_CONTRACT -DRDCU_DOS_AUDIO -DRDCU_CL_BIGMEM -DRDCU_API_V09=1 -DRDCU_CAM_GLUE
        "-I$DS" "-I$REPO/src/common" "-I$REPO/src/include" "-I$REPO/src/adapt" "-I$CORE_DIR/src/include" "-I$CLASS_DIR/src/include"
        "-I$CLASS_DIR/src/common" "-I$CLASS_DIR/src/class/video" $AUDIO_INC)
    mkdir -p "$DO/partmodel"
    INCLUDE=$W/lh run wcl386 "${PART_CC[@]}" "-fo=$DO/partmodel/" "-fe=$DO/partmodel/partmodel" "$TD/partmodel.c" "$DS/rdcusndbb.c" "$DS/rdcucambb.c"
    run "$DO/partmodel/partmodel"
    INCLUDE=$W/lh run "$PY" -B "$TD/partalter.py" --src "$DS" --work "$DO/partmodel/alt" -- wcl386 "${PART_CC[@]}" "-fo={dir}/" "-fe={exe}" "$TD/partmodel.c" "{src1}" "{src2}"
    VIDEO="$CLASS_DIR/src/class/video"
    CAM_FLAGS=(-DRDCU_CAM_GLUE "-I$VIDEO" "-I$CLASS_DIR/src/include")
    CFC=$(echo "$CF" | sed "s| -I$DS||")
    OBJS="rdcuent rdcuswt"
    run "$NASM" -f obj "-I$DO/" $CONTRACT_DEF -o "$DO/rdcuent.obj" "$DS/rdcuent.asm"
    run "$NASM" -f obj -o "$DO/rdcuswt.obj" "$DS/rdcuswt.asm"
    # these and the Thunderbolt and USB4 units for size (-os), as build.ps1
    for f in rdcuini3 rdcurtc; do run wcc386 $CF $CT -os "-fo=$DO/$f.obj" "$DS/$f.c"; OBJS="$OBJS $f"; done
    for f in rdcuplat rdcutest rdcupit rdcuirq rdcuctx rdcubusb; do run wcc386 $CF $CT "-fo=$DO/$f.obj" "$DS/$f.c"; OBJS="$OBJS $f"; done
    for f in rdcuos rdcuusb rdcusvc rdcuhcc rdcutpl; do run wcc386 $CF $CT "${CAM_FLAGS[@]}" $CI "-I$CORE_DIR/src/common" $MI $AI $UI $AUDIO_INC "-fo=$DO/$f.obj" "$DS/$f.c"; OBJS="$OBJS $f"; done
    for f in rdcuos rdcusvc rdcuini3; do run wcc386 $CF $CT $CI $MI $AI -DRDCU_TEST_BUILD "-fo=$DO/${f}t.obj" "$DS/$f.c"; done
    for f in rdcuusb rdcuhcc rdcufrm; do run wcc386 $CF $CT "${CAM_FLAGS[@]}" $CI "-I$CORE_DIR/src/common" $MI $AI $UI $AUDIO_INC -DRDCU_TEST_BUILD "-fo=$DO/${f}t.obj" "$DS/$f.c"; done
    run wcc386 $CF $CT $CI $UI $AUDIO_INC "-fi=$DS/rdcusndbd.h" "-fo=$DO/rdcuclb.obj" "$DS/rdcuclb.c"; OBJS="$OBJS rdcuclb"
    run wcc386 $CF $CT $CI $KI $MI "-fo=$DO/rdcustor.obj" "$DS/rdcustor.c"; OBJS="$OBJS rdcustor"
    run wcc386 $CF $CT $CI $KI $MI -DRDCU_TEST_BUILD "-fo=$DO/rdcustot.obj" "$DS/rdcustor.c"
    run wcc386 $CF $CT $CI $HI $MI "-fo=$DO/rdcuhid.obj" "$DS/rdcuhid.c"; OBJS="$OBJS rdcuhid"
    for f in rdcublk rdcukey rdcuspd rdcuapi rdcuxfer rdcuini; do run wcc386 $CF $CT "${CAM_FLAGS[@]}" $MI $AI $AUDIO_INC "-fo=$DO/$f.obj" "$REPO/src/common/$f.c"; OBJS="$OBJS $f"; done
    for f in rdcucamg rdcucamp rdcucamh; do run wcc386 $CF $CT "${CAM_FLAGS[@]}" $MI $AI $CI "-I$REPO/src/adapt" "-I$CLASS_DIR/src/common" "-fi=$DS/rdcucambrn.h" "-fo=$DO/$f.obj" "$REPO/src/common/$f.c"; OBJS="$OBJS $f"; done
    run wcc386 $CF $CT $MI "-fo=$DO/rdcukq.obj" "$DS/rdcukq.c"; OBJS="$OBJS rdcukq"
    run wcc386 $CF $CT $MI $DI $CI "-fo=$DO/rdcucdx.obj" "$REPO/src/common/rdcucdx.c"; OBJS="$OBJS rdcucdx"
    run wcc386 $CF $CT $MI $DI $KI $CI "-fo=$DO/rdcucdl.obj" "$REPO/src/common/rdcucdl.c"; OBJS="$OBJS rdcucdl"
    run wcc386 $CF $CT "${CAM_FLAGS[@]}" "-I$CLASS_DIR/src/common" "-fi=$DS/rdcucambrn.h" "-fo=$DO/rdcuvdco.obj" "$VIDEO/rdcuvdco.c"; OBJS="$OBJS rdcuvdco"
    # the sound and camera parts' tables and the base's side of them (design record 0055, section 6)
    run wcc386 $CF $CT "${CAM_FLAGS[@]}" $MI $AI $CI "-I$REPO/src/adapt" "-I$CLASS_DIR/src/common" "-fo=$DO/rdcucambb.obj" "$DS/rdcucambb.c"; OBJS="$OBJS rdcucambb"
    run wcc386 $CF $CT "${CAM_FLAGS[@]}" $MI $AI $CI "-I$REPO/src/adapt" "-I$CLASS_DIR/src/common" "-fi=$DS/rdcucambrn.h" "-fo=$DO/rdcucambp.obj" "$DS/rdcucambp.c"; OBJS="$OBJS rdcucambp"
    run wcc386 $CF $CT "${CAM_FLAGS[@]}" $CI $HI $KI $MI $AI $DI "-I$DO" $AUDIO_INC "-fo=$DO/rdcuapid.obj" "$DS/rdcuapid.c"; OBJS="$OBJS rdcuapid"
    # design record 0007, section 16: the log on rdc-usb-core's text ring and export
    run wcc386 $CF $CT $CI "-I$CORE_DIR/src/common" "-fo=$DO/rdculgx.obj" "$DS/rdculgx.c"; OBJS="$OBJS rdculgx"
    # design record 0034's units (sections 3.1, 11.3 and 11.5): the handles' services, the connection
    # managers, the scan, the hot plug, the core's src/usb4 units they reach, the view's converter and the
    # ASM4242's handover with the core's ACPI half and, where the core holds it, its SMBIOS half, those
    # in their qemu flavour for the test image (questions 964 and 965)
    # design record 0055, section 6: the units of the Thunderbolt and USB4 part, linked between
    # its two boundaries; its own units take rdcutbrn.h's names for the entries the base calls
    TBU="rdcutsv rdcutb rdcutbo rdcutbd rdcuhp rdcutbp rdcutbt rdcupcihp tbt_pcihp tbt_brnum tbt_topo tbt_u4cm tbt_xdp tbt_hw tbt_icm tbt_ring cm_live cm_vals rdcutbv cm_status rdcutbn rdcuosc cm_osc cm_oscc cm_oscs cm_oscq cm_osccq cm_oscsq"
    for u in rdcutsv rdcutb rdcutbo rdcutbd rdcuhp rdcutbp; do run wcc386 $CFC -os $CT $CI "-I$CORE_DIR/src/usb4" $MI "-fi=$DS/rdcutbrn.h" "-fo=$DO/$u.obj" "$DS/$u.c"; OBJS="$OBJS $u"; done
    run wcc386 $CFC -os $CT $CI "-I$CORE_DIR/src/usb4" $MI "-fo=$DO/rdcutbb.obj" "$DS/rdcutbb.c"; OBJS="$OBJS rdcutbb"
    # and those of the serial part, after it: rdcusrg.c takes rdcusrbrn.h's names
    # and of the sound and MIDI part and the camera part, between the two
    SNDU="rdcusndbp"
    for u in "$CLASS_DIR"/src/class/audio/*.c "$CLASS_DIR"/src/class/midi/*.c; do n=${u##*/}; n=${n%.c}
        case $n in rdcuauwg|rdcumdwg) ;; *) SNDU="$SNDU $n" ;; esac
    done
    CAMU="rdcucamg rdcucamp rdcucamh rdcuvdco rdcucambp"
    SERU="rdcusrg rdcusrac rdcusrch rdcusrpt rdcusrcl rdcusrft rdcusrfb rdcusrpl rdcusrcp rdcusrcx rdcusrbp"
    for n in 1 2 3 4 5; do run "$NASM" -f obj "-DRDCU_BOUND=$n" -o "$DO/rdcupb$n.obj" "$DS/rdcupart.asm"; done
    for u in rdcutbt rdcupcihp tbt_pcihp tbt_brnum tbt_topo tbt_u4cm tbt_xdp tbt_hw tbt_icm tbt_ring cm_live cm_vals rdcutbv cm_status; do
        run wcc386 $CFC -os $CT $CI "-I$CORE_DIR/src/usb4" "-fo=$DO/$u.obj" "$CORE_DIR/src/usb4/$u.c"; OBJS="$OBJS $u"
    done
    run wcc386 $CFC -os $CT $CI $AI "-fo=$DO/rdcutbn.obj" "$REPO/src/common/rdcutbn.c"; OBJS="$OBJS rdcutbn"
    run wcc386 $CFC -os $CT $CI "-I$CORE_DIR/src/usb4" $OSCDEF "-fo=$DO/rdcuosc.obj" "$DS/rdcuosc.c"; OBJS="$OBJS rdcuosc"
    for u in $OSCU; do
        run wcc386 $CFC -os $CT $CI "-I$CORE_DIR/src/usb4" "-fo=$DO/$u.obj" "$CORE_DIR/src/usb4/$u.c"; OBJS="$OBJS $u"
        run wcc386 $CFC -os $CT $CI "-I$CORE_DIR/src/usb4" -DXHCI_FLAVOUR_QEMU "-fo=$DO/${u}q.obj" "$CORE_DIR/src/usb4/$u.c"
    done
    for f in storage/rdcumsux storage/rdcumscw storage/rdcumssl storage/rdcumssg storage/rdcumssv hid/rdcuhdco hid/rdcuhdrp hid/rdcuhdtp hid/rdcuhdsg cdrom/rdcucdco cdrom/rdcucdmc uas/rdcuuasx uas/rdcuasiu uas/rdcuasdc uas/rdcuasmu uas/rdcuasrp cdrom/rdcuomc; do
        n=${f#*/}
        case "$n" in
            rdcuhdsg|rdcumssg|rdcuuasx|rdcumsux) source="$REPO/src/adapt/$n.c" ;;
            *) source="$CLASS_DIR/src/basic/$f.c" ;;
        esac
        run wcc386 $CF $CT $KI $HI $DI $CI "-fo=$DO/$n.obj" "$source"; OBJS="$OBJS $n"
    done
    for f in adapt/rdcuclad adapt/rdcuclch adapt/rdcuclcb common/rdcuclut common/rdcuclsx common/rdcuscmd; do
        n=${f#*/}
        case "$f" in
            adapt/*) source="$REPO/src/$f.c" ;;
            *) source="$CLASS_DIR/src/$f.c" ;;
        esac
        run wcc386 $CF $CT $CI $UI "-fo=$DO/$n.obj" "$source"; OBJS="$OBJS $n"
    done
    # the image's class memory twin, read as build.ps1 reads it
    for s in rdcu_big_alloc rdcu_big_free; do
        grep -aq "$s" "$DO/rdcuclch.obj" || { echo "rdcuclch.obj does not call $s; was it built without $CL_BIGMEM?" >&2; exit 1; }
    done
    # The serial core is built for the contract image only (record 0016, step 2).
    SERIAL_DIR="$CLASS_DIR/src/class/serial"
    # The sound and MIDI engine is part of the contract image (record 0035, S2a).
    run "$NASM" -f obj -o "$DO/rdcuar32.obj" "$REPO/src/common/rdcuar32.asm"
    OBJS="$OBJS rdcuar32"
    for u in "$CLASS_DIR"/src/class/audio/*.c "$CLASS_DIR"/src/class/midi/*.c; do
        n=${u##*/}; n=${n%.c}
        case "$n" in rdcuauwg|rdcumdwg) continue ;; esac
        run wcc386 $CFC $CT -wcd=202 $CI $UI $AUDIO_INC "-fi=$DS/rdcusndbrn.h" "-fo=$DO/$n.obj" "$u"
        OBJS="$OBJS $n"
    done
    run wcc386 $CFC $CT -wcd=202 $CI $UI $AUDIO_INC "-fo=$DO/rdcusndbb.obj" "$DS/rdcusndbb.c"; OBJS="$OBJS rdcusndbb"
    run wcc386 $CFC $CT -wcd=202 $CI $UI $AUDIO_INC "-fi=$DS/rdcusndbrn.h" "-fo=$DO/rdcusndbp.obj" "$DS/rdcusndbp.c"; OBJS="$OBJS rdcusndbp"
    run wcc386 $CF $CT $CI $UI "-I$SERIAL_DIR" $MI $AI "-fi=$DS/rdcusrbrn.h" "-fo=$DO/rdcusrg.obj" "$REPO/src/common/rdcusrg.c"; OBJS="$OBJS rdcusrg"
    run wcc386 $CF $CT $CI $UI "-I$SERIAL_DIR" $MI $AI "-fo=$DO/rdcusrbb.obj" "$DS/rdcusrbb.c"; OBJS="$OBJS rdcusrbb"
    run wcc386 $CF $CT $CI $UI "-I$SERIAL_DIR" $MI $AI "-fi=$DS/rdcusrbrn.h" "-fo=$DO/rdcusrbp.obj" "$DS/rdcusrbp.c"; OBJS="$OBJS rdcusrbp"
    for f in rdcusrac rdcusrch rdcusrpt rdcusrcl; do
        run wcc386 $CF $CT $CI $UI "-I$SERIAL_DIR" "-fo=$DO/$f.obj" "$SERIAL_DIR/$f.c"; OBJS="$OBJS $f"
    done
    # The pinned bridge modules (record 0016, section 13.8).
    for unit in ftdi/rdcusrft ftdi/rdcusrfb pl2303/rdcusrpl cp210x/rdcusrcp ch34x/rdcusrcx; do
        f=${unit##*/}
        run wcc386 $CF $CT $CI $UI "-I$SERIAL_DIR" "-fo=$DO/$f.obj" "$CLASS_DIR/src/manufacturer/serial/$unit.c"; OBJS="$OBJS $f"
    done
    for unit in "${CORE_UNITS[@]}"; do
        n=${unit##*/}; n=${n%.c}
        extra=()
        case "$unit" in */src/xhci/*) extra=(-wcd=202 "-I$CORE_DIR/src/xhci" "-I$CORE_DIR/src/common") ;; esac
        run wcc386 $CF $CT $CI "${extra[@]}" "-fo=$DO/$n.obj" "$unit"; OBJS="$OBJS $n"
    done
    run wcc386 $CF $CT $CI $MI $AI "-fo=$DO/rdcuxfd.obj" "$DS/rdcuxfd.c"; OBJS="$OBJS rdcuxfd"
    # the NVMe disks behind a tunnel (design record 0052, section 7): the command core, the block glue and
    # the DOS host, inside RDCUDOS.SYS's image
    for f in rdcunvc rdcunvs rdcunvb; do run wcc386 $CF $CT "-I$REPO/src/nvme" $MI "-fo=$DO/$f.obj" "$REPO/src/nvme/$f.c"; OBJS="$OBJS $f"; done
    run wcc386 $CF $CT "-I$REPO/src/nvme" $MI "-fo=$DO/rdcunvd.obj" "$DS/rdcunvd.c"; OBJS="$OBJS rdcunvd"
    mkdir -p "$DOUT/test"
    for v in ":rdcuos:rdcusvc:rdcustor:core" "/test:rdcuost:rdcusvct:rdcustot:coret"; do
        sub=${v%%:*}; rest=${v#*:}; os=${rest%%:*}; rest=${rest#*:}; sv=${rest%%:*}; rest=${rest#*:}; st=${rest%%:*}; nm=${rest#*:}
        {
            echo "format raw bin"
            echo "name $DOUT$sub/RDCUCORE.BIN"
            echo "option offset=0x80004000"
            echo "option nodefaultlibs, eliminate, quiet, verbose, map=$DO/$nm.map"
            echo "disable 1023"
            # the header, which only the shell and the loader read, and all it names
            echo "reference _rdcucore_header"
            echo "reference _rdcu_part_list"
            echo "order clname CODE segment _HDR clname DATA clname BSS segment _BSSHEAD clname STACK clname ZZEND"
            part=
            serpart=
            sndpart=
            campart=
            for f in $OBJS; do
                [ $f = rdcuos ] && f=$os; [ $f = rdcusvc ] && f=$sv; [ $f = rdcustor ] && f=$st
                if [ -n "$sub" ]; then
                    case "$f" in rdcuusb|rdcuhcc|rdcuini3) f=${f}t ;; esac
                    case " $OSCU " in *" $f "*) f=${f}q ;; esac
                fi
                case " $TBU " in *" $f "*) part="$part $f" ;; *) case " $SERU $SNDU $CAMU " in *" $f "*) case " $SERU " in *" $f "*) serpart="$serpart $f" ;; esac; case " $SNDU " in *" $f "*) sndpart="$sndpart $f" ;; esac; case " $CAMU " in *" $f "*) campart="$campart $f" ;; esac ;; *) echo "file $DO/$f.obj" ;; esac ;; esac
            done
            if [ -n "$sub" ]; then echo "file $DO/rdcufrmt.obj"; fi
            # the parts last, between their boundaries (record 0055, section 6.1)
            echo "file $DO/rdcupb1.obj"
            for f in $part; do echo "file $DO/$f.obj"; done
            echo "file $DO/rdcupb2.obj"
            for f in $sndpart; do echo "file $DO/$f.obj"; done
            echo "file $DO/rdcupb3.obj"
            for f in $campart; do echo "file $DO/$f.obj"; done
            echo "file $DO/rdcupb4.obj"
            for f in $serpart; do echo "file $DO/$f.obj"; done
            echo "file $DO/rdcupb5.obj"
        } > "$DO/$nm.lnk"
        run wlink "@$DO/$nm.lnk"
        # the parts a load can leave out, held on the link (design record 0055, section 6.4)
        run "$PY" -I -B "$REPO/scripts/check-parts.py" --lnk "$DO/$nm.lnk" --map "$DO/$nm.map" --image "$DOUT$sub/RDCUCORE.BIN"
        # every class row the image registers has its place in the table (rdcuclcb.h)
        run "$PY" -I -B "$REPO/scripts/check-class-rows.py" --wdis "$W/binl64/wdis" --image "$DOUT$sub/RDCUCORE.BIN" --lnk "$DO/$nm.lnk"
        no_runtime "$DO/$nm.map" all
    done
    # The removal hook and frame clock check are in the test image alone (questions 370 and 1143).
    # The shipping parser recognizes the test-only key for its diagnostic.
    for s in 'made after the hold' 'no command sent' 'dos: frame clock: '; do
        ! grep -aqF "$s" "$DOUT/RDCUCORE.BIN" || { echo "'$s' is in the release image" >&2; exit 1; }
        grep -aqF "$s" "$DOUT/test/RDCUCORE.BIN" || { echo "'$s' is not in the test image" >&2; exit 1; }
    done
    say 'the removal and frame clock diagnostics are in the test image alone'
    # each image's header carries the version the shell checks (record 0002, section 4.14), is made as
    # long as its header says (section 4.38), and fits the core window (8 MB in two page tables since
    # design record 0042, section 3.3) with the default pool and with rdcuinit.inc's RDCU_POOL_MAX, as
    # build.ps1 holds it (design record 0034, sections 3.1 and 11.3; questions 878 and 928); the window
    # and the default pool read from the sources that set them
    POOLMAX=$POOL_MAX_KB
    WINDOW=$(sed -n 's/^CORE_WINDOW[[:space:]]*equ[[:space:]]*\([0-9A-Fa-f]*\)h.*/\1/p' "$DS/rdcuinit.inc")
    [ -n "$WINDOW" ] || { echo "No CORE_WINDOW in src/dos/rdcuinit.inc." >&2; exit 1; }
    WINDOW=$(( 0x$WINDOW ))
    POOLDEF=$(sed -n 's/^CORE_POOL[[:space:]]*equ[[:space:]]*\([0-9]*\) \* 1024.*/\1/p' "$DS/rdcudos.asm")
    [ -n "$POOLDEF" ] || { echo "No CORE_POOL in src/dos/rdcudos.asm." >&2; exit 1; }
    for t in "$DOUT/RDCUCORE.BIN" "$DOUT/test/RDCUCORE.BIN"; do
        hv=$(od -An -tx4 -j44 -N4 "$t" | tr -d ' ' | tr 'a-f' 'A-F')
        [ "$hv" = "$CONTRACT" ] || { echo "$t: the header's +44 is $hv, not the contract's version $CONTRACT" >&2; exit 1; }
        len=$(wc -c < "$t")
        pad=$(( $(od -An -tu4 -j8 -N4 "$t") - 0x80004000 - len ))
        if [ "$pad" -lt 0 ] || [ "$pad" -ge 16 ]; then echo "$t: $len bytes, $pad fewer than its header gives" >&2; exit 1; fi
        head -c "$pad" /dev/zero >> "$t"
        [ "$(wc -c < "$t")" -eq $(( len + pad )) ] || { echo "$t: not padded to its header's length" >&2; exit 1; }
        # the test image, which nobody receives, has its own most (rdcuinit.inc, RDCU_TEST_POOL_MOST)
        if [ "$t" = "$DOUT/RDCUCORE.BIN" ]; then most=$POOLMAX mostname=RDCU_POOL_MAX; else most=$TEST_POOL_MOST mostname=RDCU_TEST_POOL_MOST; fi
        end=$(( $(od -An -tu4 -j12 -N4 "$t" | tr -d ' ') - 0x80004000 ))
        tables=$(( (end + 0x4000 + 4095) / 4096 * 4096 ))
        say "$t: $(( len + pad )) bytes, $end with its BSS and stack; with the paging tables $(( tables / 1024 )) KB, the largest pool the window leaves $(( (WINDOW - tables) / 1024 )) KB; the default pool $POOLDEF KB, $mostname $most KB"
        [ $(( tables + POOLDEF * 1024 )) -le $WINDOW ] || { echo "$t: with the default pool it does not fit the core window" >&2; exit 1; }
        [ $(( tables + most * 1024 )) -le $WINDOW ] || { echo "$t: with $mostname it does not fit the core window" >&2; exit 1; }
    done
    say "the images' headers carry the contract's version $CONTRACT at +44"
    run "$NASM" -f bin "-I$DS/" "-I$REPO/src/include/" "-I$DO/" $CONTRACT_DEF "$OFFER_COUNT_DEF" "$API_DEF" -DRDCU_TEST_BUILD "-DRDCU_TEST_POOL_MOST=$TEST_POOL_MOST" -o "$DOUT/test/RDCUDOS.SYS" "$DS/rdcudos.asm"
    # the hand-over's undo read in a guest (design record 0017, section 10.5): a driver whose INIT
    # fails after RDCUBOOT's stop, assembled with RDCU_TEST_INITFAIL into out/dos/test alone; the
    # release driver holds nothing of it
    run "$NASM" -f bin "-I$DS/" "-I$REPO/src/include/" "-I$DO/" $CONTRACT_DEF "$OFFER_COUNT_DEF" "$API_DEF" -DRDCU_TEST_BUILD "-DRDCU_TEST_POOL_MOST=$TEST_POOL_MOST" -DRDCU_TEST_INITFAIL -o "$DOUT/test/RDCUDOSF.SYS" "$DS/rdcudos.asm"
    if grep -aqF 'INIT made to fail' "$DOUT/RDCUDOS.SYS" || ! grep -aqF 'INIT made to fail' "$DOUT/test/RDCUDOSF.SYS"; then
        echo "'INIT made to fail': in the release driver, or not in the test driver" >&2; exit 1
    fi
    say 'the release driver holds nothing of RDCU_TEST_INITFAIL; test/RDCUDOSF.SYS does'
    # the Windows 3.x mouse driver of real and standard mode and the wheel helper (design
    # record 0006), into out/win, as build.ps1 builds them
    WO=$REPO/obj/win
    WOUT=$REPO/out/win
    rm -rf "$WO" "$WOUT"; mkdir -p "$WO" "$WOUT"
    # the DOS driver for built-in devices (design record 0058): its device code from rdc-winhid at
    # src/dos/winhid.commit (RDCU_WINHID) and the platform that commit names (RDCU_PLATFORM)
    run "$PY" -I -B "$REPO/scripts/build-builtin.py" --watcom "$W" --nasm "$NASM" --obj "$WO/builtin" --out "$DOUT"
    run "$PY" -I -B "$REPO/scripts/build-builtin-386.py" --watcom "$W" --nasm "$NASM" --obj "$WO/builtin386" --out "$DOUT"
    # that driver and RDCUDOS.SYS together, on the interpreter, and altered copies of either
    run "$PY" -I -B "$REPO/tests/builtin-dos/together.py" --nasm "$NASM" --core "$CORE_DIR" --gen "$DO" --work "$WO/together"
    run "$PY" -I -B "$REPO/tests/builtin-dos/together.py" --nasm "$NASM" --core "$CORE_DIR" --gen "$DO" --work "$WO/together" --alter
    run "$PY" -I -B "$REPO/tests/builtin-dos/keys.py" --nasm "$NASM" --core "$CORE_DIR" --gen "$DO" --work "$WO/keys"
    run "$PY" -I -B "$REPO/tests/builtin-dos/keys.py" --nasm "$NASM" --core "$CORE_DIR" --gen "$DO" --work "$WO/keys" --alter
    run "$PY" -I -B "$REPO/scripts/rdcu-package.py" --dos "$DOUT" --contract "0x$CONTRACT" --package "$DO" --settings-count "$SETTINGS_COUNT"
    run "$PY" -I -B "$REPO/tests/win386/locator.py" --contract "0x$CONTRACT" --nasm "$NASM" --work "$WO/locator" --settings-count "$SETTINGS_COUNT"
    run "$PY" -I -B "$REPO/tests/win386/rdcupkg.py" --work "$WO/package-check" --core "$CORE_DIR" --classes "$CLASS_DIR"
    # The serial part's layout is interface 0.9's: not in a 0.8 comparison image.
    SERPART=(--part serial)
    [ "${RDCU_API_V09:-1}" = 0 ] && SERPART=()
    run "$PY" -I -B "$REPO/scripts/build-win386.py" "${AJ[@]}" --core-dir "$CORE_DIR" --class-dir "$CLASS_DIR" --watcom "$W" --nasm "$NASM" --obj "$WO/win386" --out "$WOUT" --package-dir "$DO" --part sound --part camera "${SERPART[@]}"
    # the second pair of enhanced mode images, with the bridge for a separately installed Bluetooth
    # stack, and its VxD (record 0054): beside the plain pair under names of their own
    run "$PY" -I -B "$REPO/scripts/build-win386.py" "${AJ[@]}" --bt --core-dir "$CORE_DIR" --class-dir "$CLASS_DIR" --watcom "$W" --nasm "$NASM" --obj "$WO/win386bt" --out "$WO/bt" --package-dir "$DO" --part sound --part camera "${SERPART[@]}"
    cp "$WO/bt/RDCUENH.386" "$WOUT/RDCUENHB.386"
    cp "$WO/bt/RDCUW30.386" "$WOUT/RDCUW30B.386"
    cp "$WO/bt/RDCUBTB.386" "$WOUT/RDCUBTB.386"
    run "$NASM" -f obj "-I$REPO/src/include/" -o "$WO/rdcumous.obj" "$REPO/src/mouse/rdcumous.asm"
    cat > "$WO/rdcumous.lnk" << EOF
format windows dll
name $WOUT/RDCUMOUS.DRV
option modname=MOUSE
option description 'RDCUMOUS USB mouse driver with wheel for Windows 3.x (RDC)'
option quiet, map=$WO/rdcumous.map
segment _TEXT preload fixed
segment _DATA preload fixed
file $WO/rdcumous.obj
export Inquire.1, Enable.2, Disable.3, MouseGetIntVect.4, WEP, RDCUSBSETWHEELWINDOW=SetWheelWindow
export RDCUSBSETWHEELOPTIONS=SetWheelOptions, RDCUSBAUTOSCROLL=AutoScroll, RDCUSBMIDDLEBUTTON=MiddleButton, RDCUSBWHEELACK=WheelAck
import GetVersion KERNEL.3
import GetModuleHandle KERNEL.47
import GetProcAddress KERNEL.50
import GetWinFlags KERNEL.132
EOF
    run wlink "@$WO/rdcumous.lnk"
    no_runtime "$WO/rdcumous.map" all
    cp "$REPO/src/wintools/rdcuwhl.rc" "$WO/rdcuwhl.rc"
    run "$PY" -B -I "$REPO/scripts/mkcur.py" "$WO"
    # the programs' icons, drawn here as the cursors are
    run "$PY" -B -I "$REPO/scripts/mkico.py" "$WO/icons"
    # linked into each Windows program that uses the far heap: it stays in place in real mode
    run wcc -q -ml -zw -bt=windows -ox -s -wx -we "-I$W/h/win" "-fo=$WO/rdcurmh.obj" "$REPO/src/wintools/rdcurmh.c"
    run wcc -q -ml -zw -bt=windows -ox -s -wx "-I$W/h/win" "-I$REPO/src/include" "-fo=$WO/rdcuwhl.obj" "$REPO/src/wintools/rdcuwhl.c"
    (cd "$WO" && run wrc -q -r -bt=windows "-I$W/h/win" "-I$WO/icons" rdcuwhl.rc "-fo=$WO/rdcuwhl.res")
    cat > "$WO/rdcuwhl.lnk" << EOF
system windows
name $WOUT/RDCUWHL.EXE
option quiet, heapsize=1024, stack=8192, map=$WO/rdcuwhl.map
option description 'RDCUWHL wheel, back / forward and autoscroll helper for Windows 3.x (RDC)'
option resource=$WO/rdcuwhl.res
file $WO/rdcuwhl.obj
EOF
    run wlink "@$WO/rdcuwhl.lnk"
    # the installer's part in Windows, the program group helper (design record 0009, section 4.11)
    run wcc -q -ml -zw -bt=windows -ox -s -wx "-I$W/h/win" "-I$REPO/src/installer" "-fo=$WO/rdcugrp.obj" "$REPO/src/installer/rdcugrp.c"
    run wrc -q -r -bt=windows "-I$W/h/win" "-I$WO/icons" "-fo=$WO/rdcugrp.res" "$REPO/src/installer/rdcugrp.rc"
    cat > "$WO/rdcugrp.lnk" << EOF
system windows
name $WOUT/RDCUGRP.EXE
option quiet, heapsize=1024, stack=8192, map=$WO/rdcugrp.map
option description 'RDCUGRP program group helper of the installer for Windows 3.x (RDC)'
option resource=$WO/rdcugrp.res
file $WO/rdcugrp.obj
EOF
    run wlink "@$WO/rdcugrp.lnk"
    # SETUP.EXE, the Windows front end of the installer (design record 0053): its DOS part first,
    # a program of its own held to its host test, then the window with the installer's own modules
    # and the file of choices
    run "$NASM" -w+all -f bin -o "$WO/rdcustub.exe" "$REPO/src/installer/rdcustub.asm"
    run "$PY" -B "$REPO/tests/installer/stubtest.py" "$WO/rdcustub.exe"
    # the enhanced mode admission gate as the installer's programs are compiled with it
    GATE_D=$("$PY" -I -B "$REPO/scripts/rdcu-package.py" --gate-defines) || exit 1
    # -zt=256, and 128 for the engine: its data would not fit DGROUP beside its stack with more
    for f in rdcuwset rdcuchs rdcuwins; do
        run wcc -q -ml -zw -bt=windows -zt=256 -zm -ox -s -wx -we "-I$W/h/win" "-I$REPO/src/installer" $(echo $GATE_D) "-fo=$WO/s_$f.obj" "$REPO/src/installer/$f.c"
    done
    # the DOS Setup's engine, run by the window for a new installation (design record 0053,
    # section 11), and what it needs under Windows
    for f in rdcusetu rdcuwrun rdcuscan rdcupkg rdcuedit rdcuheld rdcuhdos rdcudox rdcudoxp; do
        run wcc -q -ml -zw -bt=windows -zt=128 -zm -ox -s -wx -we "-I$W/h/win" "-I$REPO/src/installer" $(echo $GATE_D) -DRDCU_WINSETUP "-fo=$WO/s_$f.obj" "$REPO/src/installer/$f.c"
    done
    # the engine once more as RDCUUNI, for the removal in the window
    run wcc -q -ml -zw -bt=windows -zt=32 -zm -ox -s -wx -we "-I$W/h/win" "-I$REPO/src/installer" $(echo $GATE_D) -DRDCU_WINSETUP -DUNINST "-fo=$WO/s_rdcuunin.obj" "$REPO/src/installer/rdcusetu.c"
    run wrc -q -r -bt=windows "-I$W/h/win" "-I$REPO/src/installer" "-I$WO/icons" "-fo=$WO/rdcuwset.res" "$REPO/src/installer/rdcuwset.rc"
    cat > "$WO/setup.lnk" << EOF
system windows
name $WOUT/SETUP.EXE
option quiet, eliminate, nofarcalls, heapsize=4096, stack=16384, map=$WO/setup.map, modname=RDCUSETW
option description 'RDC USB for DOS Setup (RDC)'
option stub=$WO/rdcustub.exe
option resource=$WO/rdcuwset.res
file $WO/s_rdcuwset.obj
file $WO/s_rdcuchs.obj
file $WO/s_rdcuscan.obj
file $WO/s_rdcuwins.obj
file $WO/s_rdcupkg.obj
file $WO/s_rdcuedit.obj
file $WO/s_rdcusetu.obj
file $WO/s_rdcuwrun.obj
file $WO/s_rdcuheld.obj
file $WO/s_rdcuhdos.obj
file $WO/s_rdcudox.obj
file $WO/s_rdcudoxp.obj
file $WO/s_rdcuunin.obj
file $WO/rdcurmh.obj
EOF
    run wlink "@$WO/setup.lnk"
    run "$PY" -I -B "$REPO/scripts/check-dgroup.py" "$WO/setup.map"
    # the Windows 3.0 sound driver of real and standard mode (design record 0035, section 6,
    # step S6), as build.ps1 builds it: its pure parts' host test and their altered copies,
    # then the driver with the library entry and this repository's arithmetic helpers
    TS=$REPO/tests/sound
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$REPO/src/sound" "-fo=$WO/" "-fe=$WO/beepmodel" "$TS/beepmodel.c" "$REPO/src/sound/rdcubep.c"
    run "$WO/beepmodel"
    INCLUDE=$W/lh run "$PY" -B "$TS/bepalter.py" "${AJ[@]}" --src "$REPO/src/sound/rdcubep.c" --work "$WO/bepalter" -- wcl386 -q -bt=linux -l=linux -w0 "-I$REPO/src/sound" "-fo={inc}/" "-fe={exe}" "$TS/beepmodel.c" "{src}"
    run "$NASM" -f obj -o "$WO/rdcuar16.obj" "$REPO/src/sound/rdcuar16.asm"
    run "$NASM" -f obj "-I$REPO/src/include/" -o "$WO/rdcusndl.obj" "$REPO/src/sound/rdcusndl.asm"
    INCLUDE=$W/h run wcc -q -ml -zu -s -bt=windows -ox -wx -zl "-I$W/h/win" "-I$REPO/src/include" "-I$REPO/src/sound" "-fo=$WO/rdcubeep.obj" "$REPO/src/sound/rdcubeep.c"
    INCLUDE=$W/h run wcc -q -ml -zu -s -bt=windows -ox -wx -zl "-I$W/h/win" "-I$REPO/src/include" "-I$REPO/src/sound" "-fo=$WO/rdcubep.obj" "$REPO/src/sound/rdcubep.c"
    cat > "$WO/rdcubeep.lnk" << EOF
format windows dll
name $WOUT/RDCUBEEP.DRV
option modname=SOUND
option description 'RDCUBEEP sound driver for Windows 3.0 (RDC)'
option quiet, map=$WO/rdcubeep.map
segment type CODE preload fixed
segment type DATA preload fixed
file $WO/rdcusndl.obj, $WO/rdcubeep.obj, $WO/rdcubep.obj, $WO/rdcuar16.obj
library $W/lib286/win/windows.lib
import CREATESYSTEMTIMER SYSTEM.2, KILLSYSTEMTIMER SYSTEM.3, GETSYSTEMMSECCOUNT SYSTEM.6
export OPENSOUND.1, CLOSESOUND.2, SETVOICEQUEUESIZE.3, SETVOICENOTE.4, SETVOICEACCENT.5
export SETVOICEENVELOPE.6, SETSOUNDNOISE.7, SETVOICESOUND.8, STARTSOUND.9, STOPSOUND.10
export WAITSOUNDSTATE.11, SYNCALLVOICES.12, COUNTVOICENOTES.13, GETTHRESHOLDEVENT.14
export GETTHRESHOLDSTATUS.15, SETVOICETHRESHOLD.16, DOBEEP.17, MYOPENSOUND.18, WEP.19
export ENABLE.20, DISABLE.21
EOF
    run wlink "@$WO/rdcubeep.lnk"
    no_runtime "$WO/rdcubeep.map" all
    # the Windows 3.1 and Windows 3.0 with the Multimedia Extensions sound driver of
    # standard mode (design record 0035, section 6, step S5), as build.ps1 builds it
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$REPO/src/sound" "-fo=$WO/" "-fe=$WO/sndmodel" "$TS/sndmodel.c" "$REPO/src/sound/rdcusndd.c"
    run "$WO/sndmodel"
    INCLUDE=$W/lh run "$PY" -B "$TS/inialter.py" --target linux --work "$WO/inialter"
    INCLUDE=$W/lh run "$PY" -B "$TS/sndalter.py" "${AJ[@]}" --src "$REPO/src/sound/rdcusndd.c" --work "$WO/sndalter" -- wcl386 -q -bt=linux -l=linux -w0 "-I$REPO/src/sound" "-fo={inc}/" "-fe={exe}" "$TS/sndmodel.c" "{src}"
    run "$PY" -B "$REPO/tests/dos-host/irqkeep.py" --root "$REPO"
    INCLUDE=$W/h run wcc -q -ml -zu -s -bt=windows -ox -wx -zl "-I$W/h/win" "-I$REPO/src/include" "-I$REPO/src/sound" "-fo=$WO/rdcusnd.obj" "$REPO/src/sound/rdcusnd.c"
    INCLUDE=$W/h run wcc -q -ml -zu -s -bt=windows -ox -wx -zl "-I$W/h/win" "-I$REPO/src/include" "-I$REPO/src/sound" "-fo=$WO/rdcusndd.obj" "$REPO/src/sound/rdcusndd.c"
    INCLUDE=$W/h run wcc -q -ml -zu -s -bt=windows -ox -wx -zl "-I$W/h/win" "-I$REPO/src/include" "-I$REPO/src/sound" "-fo=$WO/rdcusini.obj" "$REPO/src/sound/rdcusini.c"
    cat > "$WO/rdcusnd.lnk" << EOF
format windows dll
name $WOUT/RDCUSND.DRV
option modname=RDCUSND
option description 'RDCUSND wave, MIDI and aux driver for Windows 3.x (RDC)'
option quiet, map=$WO/rdcusnd.map
segment type CODE preload fixed
segment type DATA preload fixed
file $WO/rdcusndl.obj, $WO/rdcusnd.obj, $WO/rdcusndd.obj, $WO/rdcusini.obj, $WO/rdcuar16.obj
library $W/lib286/win/windows.lib, $W/lib286/win/mmsystem.lib
import GETSYSTEMMSECCOUNT SYSTEM.6
export WEP, DRIVERPROC.1, WODMESSAGE.2, WIDMESSAGE.3, MODMESSAGE.4, MIDMESSAGE.5, AUXMESSAGE.6, TIMERPROC
EOF
    run wlink "@$WO/rdcusnd.lnk"
    no_runtime "$WO/rdcusnd.map" all
    # The Windows 3.x communications driver (design record 0016, step 7e).
    for part in rdcucomm rdcucomd rdcucomq rdcucomu; do
        INCLUDE=$W/h run wcc -q -ml -zu -s -bt=windows -ox -wx -we -zl "-I$W/h/win" "-I$REPO/src/comm" "-fo=$WO/$part.obj" "$REPO/src/comm/$part.c"
    done
    for part in rdcucoml rdcucomi; do
        run "$NASM" -f obj "-I$REPO/src/include/" -o "$WO/$part.obj" "$REPO/src/comm/$part.asm"
    done
    cat > "$WO/rdcucomm.lnk" << EOF
format windows dll
name $WOUT/RDCUCOMM.DRV
option modname=COMM
option description 'RDCUCOMM communications driver for Windows 3.x (RDC)'
option quiet, map=$WO/rdcucomm.map
segment type CODE preload fixed
segment type DATA preload fixed
file $WO/rdcucoml.obj, $WO/rdcucomi.obj, $WO/rdcucomm.obj, $WO/rdcucomd.obj, $WO/rdcucomq.obj, $WO/rdcucomu.obj, $WO/rdcuar16.obj
library $W/lib286/win/windows.lib
@$REPO/src/comm/rdcucomm.lnk
EOF
    run wlink "@$WO/rdcucomm.lnk"
    no_runtime "$WO/rdcucomm.map" all
    run wcc -q -ml -zw -bt=windows -ox -s -wx -we "-I$W/h/win" "-fo=$WO/rdcucsv.obj" "$REPO/src/comm/rdcucsv.c"
    run wrc -q -r -bt=windows "-I$W/h/win" "-I$WO/icons" "-fo=$WO/rdcucsv.res" "$REPO/src/comm/rdcucsv.rc"
    cat > "$WO/rdcucsv.lnk" << EOF
system windows
name $WOUT/RDCUCSV.EXE
option description 'RDCUCSV'
option quiet, heapsize=1024, stack=8192, map=$WO/rdcucsv.map
segment type CODE preload moveable
segment class CODE preload fixed
option resource=$WO/rdcucsv.res
file $WO/rdcucsv.obj
EOF
    run wlink "@$WO/rdcucsv.lnk"
    run "$PY" -B "$TD/commexp.py" "$WOUT/RDCUCOMM.DRV" --map "$WO/rdcucomm.map" --helper "$WOUT/RDCUCSV.EXE" --helper-map "$WO/rdcucsv.map"
    # Design record 0016, step 7f. The probe runs in the guest, the comparer here.
    run wcc -q -ml -zw -bt=windows -ox -s -wx "-I$W/h/win" "-fo=$WO/rdcucmt.obj" "$REPO/src/wintools/rdcucmt.c"
    cat > "$WO/rdcucmt.lnk" << EOF
system windows
name $WOUT/RDCUCMT.EXE
option quiet, heapsize=1024, stack=8192, map=$WO/rdcucmt.map
option description 'RDCUCMT communications comparison program for Windows 3.x (RDC)'
file $WO/rdcucmt.obj
EOF
    run wlink "@$WO/rdcucmt.lnk"

    run wcc -q -ml -5 -zw -bt=windows -ox -s -wx -we "-I$W/h/win" "-I$REPO/src/include" "-fo=$WO/rdcutim.obj" "$REPO/src/wintools/rdcutim.c"
    run "$NASM" -f obj -o "$WO/rdcutima.obj" "$REPO/src/wintools/rdcutim.asm"
    cat > "$WO/rdcutim.lnk" << EOF
system windows
name $WOUT/RDCUTIM.EXE
option quiet, heapsize=1024, stack=8192, map=$WO/rdcutim.map
segment type CODE preload fixed
segment type DATA preload fixed
import CREATESYSTEMTIMER SYSTEM.2, KILLSYSTEMTIMER SYSTEM.3
file $WO/rdcutim.obj
file $WO/rdcutima.obj
EOF
    run wlink "@$WO/rdcutim.lnk"
    run wcc -q -ms -bt=dos -ox -s -wx -we "-I$REPO/src/include" "-fo=$WO/rdcupt17.obj" "$REPO/src/dostools/rdcupt17.c"
    cat > "$WO/rdcupt17.lnk" << EOF
system dos
name $DOUT/RDCUPT17.EXE
option quiet, stack=4096, map=$WO/rdcupt17.map
file $WO/rdcupt17.obj
EOF
    run wlink "@$WO/rdcupt17.lnk"
    run "$PY" -B "$TD/timsum.py" --self-test
    run "$PY" -B "$TD/commcmp.py" --self-test
    run "$PY" -B "$REPO/scripts/check-imports.py" --self-test --work "$WO/importtest" "$WOUT/RDCUMOUS.DRV" "$WOUT/RDCUWHL.EXE" "$WOUT/RDCUGRP.EXE" "$WOUT/SETUP.EXE" "$WOUT/RDCUBEEP.DRV" "$WOUT/RDCUSND.DRV" "$WOUT/RDCUCOMM.DRV" "$WOUT/RDCUCSV.EXE" "$WOUT/RDCUCMT.EXE" "$WOUT/RDCUTIM.EXE"
    run "$PY" -B "$REPO/scripts/check-imports.py" "$WOUT/RDCUMOUS.DRV" "$WOUT/RDCUWHL.EXE" "$WOUT/RDCUGRP.EXE" "$WOUT/SETUP.EXE" "$WOUT/RDCUBEEP.DRV" "$WOUT/RDCUSND.DRV" "$WOUT/RDCUCOMM.DRV" "$WOUT/RDCUCSV.EXE" "$WOUT/RDCUCMT.EXE" "$WOUT/RDCUTIM.EXE"
    # Windows Setup's file for the mouse driver (design record 0006, section 11), as it is
    cp "$REPO/src/installer/OEMSETUP.INF" "$WOUT/OEMSETUP.INF"
    # the installer and the uninstaller (design record 0009), as build.ps1 builds them
    IO=$REPO/obj/installer
    SI=$REPO/src/installer
    TI=$REPO/tests/installer
    rm -rf "$IO"; mkdir -p "$IO" "$IO/run"
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$SI" "-fo=$IO/" "-fe=$IO/guardtest" "$TI/guardtest.c" "$SI/rdcuedit.c" "$SI/rdcupkg.c" "$SI/rdcuwins.c" "$SI/rdcuchs.c"
    mkdir -p "$IO/guard"
    (cd "$IO/guard" && run "$IO/guardtest") || exit 1
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$SI" "-fo=$IO/" "-fe=$IO/insttest" "$TI/insttest.c" "$SI/rdcuedit.c" "$SI/rdcupkg.c" "$SI/rdcuwins.c" "$SI/rdcuchs.c"
    INST_MAP=()
    if [ "${DOSJ_ALTER_FULL:-}" != 1 ]; then INST_MAP=(--map "$IO/checks.map"); fi
    run "$IO/insttest" "$TI/fixtures" "$IO/run" "${INST_MAP[@]}"
    run "$PY" -B "$REPO/tests/dos-host/initmodel.py" "${AJ[@]}" --nasm "$NASM" --work "$DO/initmodel-setup" --contract "0x$CONTRACT" --host-header "$HOSTH" --ini-parsers "$DO/iniimage" "$DO/iniimage-test" --setup-fixtures "$IO/run"
    INCLUDE=$W/lh run "$PY" -B "$TI/instalter.py" "${AJ[@]}" --src "$SI/rdcuedit.c" --fixtures "$TI/fixtures" --work "$IO/alter" "${INST_MAP[@]}" -- wcl386 -q -bt=linux -l=linux -w0 "-I$SI" "-fe={exe}" "$TI/insttest.c" "{src}" "$SI/rdcupkg.c" "$SI/rdcuwins.c" "$SI/rdcuchs.c"
    # the release set, the selector, the other packages and the memory figure as Setup reads
    # them (design record 0048, sections 10.4 to 10.6): rdcupkg.c's host test, then its
    # altered copies
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$SI" "-fo=$IO/" "-fe=$IO/pkgtest" "$TI/pkgtest.c" "$SI/rdcupkg.c"
    mkdir -p "$IO/pkgrun"
    run "$IO/pkgtest" "$IO/pkgrun"
    INCLUDE=$W/lh run "$PY" -B "$TI/pkgalter.py" "${AJ[@]}" --src "$SI/rdcupkg.c" --fixtures "$IO/pkgrun" --work "$IO/pkgalter" -- wcl386 -q -bt=linux -l=linux -w0 "-I$SI" "-fe={exe}" "$TI/pkgtest.c" "{src}"
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$SI" "-fo=$IO/" "-fe=$IO/winstest" "$TI/winstest.c" "$SI/rdcuwins.c"
    run "$IO/winstest" "$TI/fixtures"
    INCLUDE=$W/lh run "$PY" -B "$TI/winsalter.py" "${AJ[@]}" --src "$SI/rdcuwins.c" --fixtures "$TI/fixtures" --work "$IO/winalter" -- wcl386 -q -bt=linux -l=linux -w0 "-I$SI" "-fe={exe}" "$TI/winstest.c" "{src}"
    # the file of choices between SETUP.EXE and Setup (design record 0053, section 3)
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$SI" "-fo=$IO/" "-fe=$IO/chstest" "$TI/chstest.c" "$SI/rdcuchs.c" "$SI/rdcupkg.c"
    run "$IO/chstest"
    INCLUDE=$W/lh run "$PY" -B "$TI/chsalter.py" "${AJ[@]}" --src "$SI/rdcuchs.c" --work "$IO/chsalter" -- wcl386 -q -bt=linux -l=linux -w0 "-I$SI" "-fe={exe}" "$TI/chstest.c" "{src}" "$SI/rdcupkg.c"
    # RDCUDOX.SYS (design record 0053, section 12), as build.ps1 builds it
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$SI" "-fo=$IO/" "-fe=$IO/doxtest" "$TI/doxtest.c" "$SI/rdcudox.c" "$SI/rdcuheld.c" "$SI/rdcudoxp.c" "$SI/rdcuedit.c" "$SI/rdcupkg.c" "$SI/rdcuwins.c"
    run "$IO/doxtest"
    INCLUDE=$W/lh run "$PY" -B "$TI/doxalter.py" "${AJ[@]}" --src "$SI/rdcudox.c" --held "$SI/rdcuheld.c" --work "$IO/doxalter" -- wcl386 -q -bt=linux -l=linux -w0 "-I$SI" "-fe={exe}" "$TI/doxtest.c" "{src}" "{held}" "$SI/rdcudoxp.c" "$SI/rdcuedit.c" "$SI/rdcupkg.c" "$SI/rdcuwins.c"
    for f in rdcudox rdcudoxd; do
        INCLUDE=$W/h run wcc -q -bt=dos -ms -3 -zl -zls -s -os -wx -we "-I$SI" "-fo=$IO/x_$f.obj" "$SI/$f.c"
    done
    run "$NASM" -w+all -w-reloc-abs-word -w-reloc-rel-word -f obj -o "$IO/rdcudoxa.obj" "$SI/rdcudoxa.asm"
    cat > "$IO/rdcudox.lnk" <<EOF
format raw bin
name $IO/RDCUDOX.SYS
option quiet, map=$IO/rdcudox.map, nodefaultlibs
disable 1014, 1023
file $IO/rdcudoxa.obj
file $IO/x_rdcudox.obj
file $IO/x_rdcudoxd.obj
EOF
    run wlink "@$IO/rdcudox.lnk"
    run "$PY" -B "$TI/doximg.py" "$IO/RDCUDOX.SYS" "$IO/rdcudox.map" "$SI/rdcudox.h"
    cp "$IO/RDCUDOX.SYS" "$DOUT/RDCUDOX.SYS"
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$SI" "-fo=$IO/" "-fe=$IO/lapftest" "$TI/lapftest.c"
    run "$IO/lapftest"
    INCLUDE=$W/lh run "$PY" -B "$TI/lapfalter.py" --src "$SI/rdculapf.h" --work "$IO/lapfalter" -- wcl386 -q -bt=linux -l=linux -w0 "-I{inc}" "-I$SI" "-fe={exe}" "$TI/lapftest.c"
    # the full screens' restart question and exit text (design record 0056)
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$SI" "-fo=$IO/" "-fe=$IO/scrtest" "$TI/scrtest.c" "$SI/rdcscr.c"
    run "$IO/scrtest"
    # -zt=256: arrays of 256 bytes or more go to far segments, which keeps DGROUP under 64 KB
    GATE_D=$("$PY" -I -B "$REPO/scripts/rdcu-package.py" --gate-defines) || exit 1
    # -zm and the linker's eliminate: a segment a function, and those nobody calls left out; with
    # -os this keeps the memory the full screens need (design record 0056)
    IC=(-q -ml -bt=dos -zt=256 -ox -os -zm -s -wx -we "-I$SI" $(echo $GATE_D) -DRDC_SCREENS)
    # -zm above also lets this module pass what one 64 KB code segment holds
    INCLUDE=$W/h run wcc "${IC[@]}" "-fo=$IO/rdcuedit.obj" "$SI/rdcuedit.c"
    INCLUDE=$W/h run wcc "${IC[@]}" "-fo=$IO/rdcuwins.obj" "$SI/rdcuwins.c"
    INCLUDE=$W/h run wcc "${IC[@]}" "-fo=$IO/rdcupkg.obj" "$SI/rdcupkg.c"
    INCLUDE=$W/h run wcc "${IC[@]}" "-fo=$IO/rdcuchs.obj" "$SI/rdcuchs.c"
    INCLUDE=$W/h run wcc "${IC[@]}" "-fo=$IO/rdcuscan.obj" "$SI/rdcuscan.c"
    for f in rdcuheld rdcuhdos rdcudox rdcudoxp; do
        INCLUDE=$W/h run wcc "${IC[@]}" "-fo=$IO/$f.obj" "$SI/$f.c"
    done
    # the resident sizes Setup prints (design record 0048, section 10.6), from the release
    # shell's symbol map into the installer's obj folder
    run "$PY" -B "$REPO/scripts/gen-memfig.py" --self-test
    run "$PY" -B "$REPO/scripts/gen-memfig.py" "$DO/rdcudos.map" "$IO/rdcumem.h"
    INCLUDE=$W/h run wcc "${IC[@]}" "-I$IO" "-fo=$IO/rdcuins.obj" "$SI/rdcusetu.c"
    INCLUDE=$W/h run wcc "${IC[@]}" "-I$IO" -DUNINST "-fo=$IO/rdcuuni.obj" "$SI/rdcusetu.c"
    INCLUDE=$W/h run wcc "${IC[@]}" "-fo=$IO/rdcscr.obj" "$SI/rdcscr.c"
    INCLUDE=$W/h run wcc "${IC[@]}" "-fo=$IO/rdcscrd.obj" "$SI/rdcscrd.c"
    cp "$REPO/src/dos/rdcusbd.ini" "$DOUT/RDCUSBD.INI"
    for p in rdcuins:RDCUINS.EXE rdcuuni:RDCUUNI.EXE; do
        cat > "$IO/${p%%:*}.lnk" << EOF
system dos
name $DOUT/${p##*:}
option quiet, eliminate, packcode=57344, stack=12288, map=$IO/${p%%:*}.map
file $IO/${p%%:*}.obj
file $IO/rdcuedit.obj
file $IO/rdcuwins.obj
file $IO/rdcupkg.obj
file $IO/rdcuscan.obj
file $IO/rdcuchs.obj
file $IO/rdcscr.obj
file $IO/rdcuheld.obj
file $IO/rdcuhdos.obj
file $IO/rdcudox.obj
file $IO/rdcudoxp.obj
EOF
        # the screens' DOS side: the installer alone
        [ "${p%%:*}" != rdcuins ] || echo "file $IO/rdcscrd.obj" >> "$IO/rdcuins.lnk"
        run wlink "@$IO/${p%%:*}.lnk"
        run "$PY" -I -B "$REPO/scripts/check-dgroup.py" "$IO/${p%%:*}.map"
        run "$PY" -I -B "$REPO/scripts/check-codeseg.py" "$IO/${p%%:*}.map"
    done
    run "$PY" -I -B "$REPO/scripts/check-codeseg.py" --self-test
    run "$PY" -I -B "$REPO/scripts/check-setupmem.py" --self-test
    run "$PY" -I -B "$REPO/scripts/check-setupmem.py" "$DOUT/RDCUINS.EXE" "$IO/rdcuins.map" "$SI/rdcscrd.c"
    # /COMM takes both files from the directory beside RDCUINS.EXE.
    run cp "$WOUT/RDCUCOMM.DRV" "$WOUT/RDCUCSV.EXE" "$DOUT/"
    # the DOS tool (design record 0012, section 12), as build.ps1 builds it: the host test on
    # tests/dostool/expected, TOOLTEST.EXE into out/dos/test, RDCUTRDO.EXE held to 64 KB
    # on disk and 128 KB of conventional memory
    TO=$REPO/obj/dostool
    SD=$REPO/src/dostools
    TD2=$REPO/tests/dostool
    SINC=$REPO/src/include
    rm -rf "$TO"; mkdir -p "$TO" "$TO/run" "$TO/t16"
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$SINC" "-I$SD" "-I$TD2" "-fo=$TO/" "-fe=$TO/tooltest" \
        "$TD2/tooltest.c" "$TD2/trvec.c" "$SD/rdcufmt.c" "$SD/rdcufs.c" "$SD/rdcudesc.c" "$SD/rdcucall.c" "$SD/rdculxf.c"
    run "$TO/tooltest" "$TD2/expected" "$TO/run"
    TC=(-q -ml -bt=dos -zt=1024 -wx -we "-I$SINC" "-I$SD" "-I$TD2")
    { echo "system dos"; echo "name $DOUT/test/TOOLTEST.EXE"; echo "option quiet, stack=16384, map=$TO/tooltest.map"; } > "$TO/tooltest.lnk"
    for f in "$TD2/tooltest.c" "$TD2/trvec.c" "$SD/rdcufmt.c" "$SD/rdcufs.c" "$SD/rdcudesc.c" "$SD/rdcucall.c" "$SD/rdculxf.c"; do
        b=$(basename "$f" .c)
        INCLUDE=$W/h run wcc "${TC[@]}" "-fo=$TO/t16/$b.obj" "$f"
        echo "file $TO/t16/$b.obj" >> "$TO/tooltest.lnk"
    done
    run wlink "@$TO/tooltest.lnk"
    DC=(-q -ml -bt=dos -ox -os -s -wx -we "-I$SINC" "-I$SD")
    { echo "system dos"; echo "name $DOUT/RDCUTRDO.EXE"; echo "option quiet, stack=8192, map=$TO/rdcuinfo.map"; } > "$TO/rdcuinfo.lnk"
    for b in rdcuinfo rdcufmt rdcufs rdcudesc rdcucall rdculxf rdcucamt rdcucamf; do
        CF=()
        if [ "$b" = rdcucamf ]; then CF=(-dCF_NO_STDIO); fi
        INCLUDE=$W/h run wcc "${DC[@]}" "${CF[@]}" "-fo=$TO/$b.obj" "$SD/$b.c"
        echo "file $TO/$b.obj" >> "$TO/rdcuinfo.lnk"
    done
    run wlink "@$TO/rdcuinfo.lnk"
    run "$PY" -I -B "$REPO/scripts/check-dos-tool.py" --self-test
    INCLUDE=$W/h run "$PY" -I -B "$REPO/scripts/check-dos-tool.py" --test-allocation "$SD/rdcuinfo.c" "$TO/rdcuinfo.lnk"
    run "$PY" -I -B "$REPO/scripts/check-dos-tool.py" "$DOUT/RDCUTRDO.EXE" "$TO/rdcuinfo.map"
    # the disk read benchmark (design record 0020, section 7), as build.ps1 builds it: the host
    # test, BNCHTEST.EXE into out/dos/test, RDCUBNCH.EXE
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$SD" "-fo=$TO/" "-fe=$TO/bnchtest" \
        "$TD2/bnchtest.c" "$SD/rdcubrun.c"
    run "$TO/bnchtest"
    # the DOS camera tool's frame files (roadmap Phase 9, task 9.3), as build.ps1 builds them:
    # the host test over its vectors, then its altered copies of rdcucamf.c, each of which
    # must fail
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$SD" "-fo=$TO/" "-fe=$TO/camftest" \
        "$TD2/camftest.c" "$SD/rdcucamf.c"
    run "$TO/camftest"
    INCLUDE=$W/lh run "$PY" -B "$TD2/camfalter.py" "${AJ[@]}" --src "$SD/rdcucamf.c" --work "$TO/alter" -- \
        wcl386 -q -bt=linux -l=linux -w0 "-I$SD" "-fo={inc}/" "-fe={exe}" "$TD2/camftest.c" "{src}"
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$SINC" "-I$SD" "-fo=$TO/" "-fe=$TO/camttest" \
        "$TD2/camttest.c" "$SD/rdcucamt.c" "$SD/rdcucamf.c"
    run "$TO/camttest" "$TO/camtest.jpg"
    INCLUDE=$W/lh run "$PY" -B "$TD2/camtalter.py" "${AJ[@]}" --src "$SD/rdcucamt.c" --work "$TO/camalter" -- \
        wcl386 -q -bt=linux -l=linux -w0 "-I$SINC" "-I$SD" "-fo={inc}/" "-fe={exe}" "$TD2/camttest.c" "{src}" "$SD/rdcucamf.c"
    INCLUDE=$W/lh run "$PY" -I -B "$TD2/infotest.py" --src "$SD/rdcuinfo.c" --driver "$REPO/src/common/rdcuapi.c" --work "$TO/infotest" -- \
        wcl386 -q -bt=linux -l=linux -wx -we "-I$SINC" "-I$SD" "-fo={inc}/" "-fe={exe}" "{src}" "$SD/rdcudesc.c" "$SD/rdcufmt.c" "$SD/rdcucamt.c" "$SD/rdcucamf.c"
    { echo "system dos"; echo "name $DOUT/test/BNCHTEST.EXE"; echo "option quiet, stack=8192, map=$TO/bnchtest.map"; } > "$TO/bnchtest.lnk"
    for f in "$TD2/bnchtest.c" "$SD/rdcubrun.c"; do
        b=$(basename "$f" .c)
        INCLUDE=$W/h run wcc -q -ml -bt=dos -wx -we "-I$SD" "-fo=$TO/t16/$b.obj" "$f"
        echo "file $TO/t16/$b.obj" >> "$TO/bnchtest.lnk"
    done
    run wlink "@$TO/bnchtest.lnk"
    { echo "system dos"; echo "name $DOUT/RDCUBNCH.EXE"; echo "option quiet, stack=8192, map=$TO/rdcubnch.map"; } > "$TO/rdcubnch.lnk"
    for b in rdcubnch rdcubrun rdcucall; do
        INCLUDE=$W/h run wcc "${DC[@]}" "-fo=$TO/$b.obj" "$SD/$b.c"
        echo "file $TO/$b.obj" >> "$TO/rdcubnch.lnk"
    done
    run wlink "@$TO/rdcubnch.lnk"

    # RDCUXFER.EXE (record 0045, section 7): host test, altered copies and DOS tool.
    XF=$TO/xfertool
    mkdir -p "$XF"
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$SINC" "-I$SD" "-fo=$XF/" "-fe=$XF/xfertest" \
        "$TD2/xfertest.c" "$SD/rdcuxfr.c"
    run "$XF/xfertest"
    INCLUDE=$W/lh run "$PY" -B "$TD2/xfalter.py" "${AJ[@]}" --src "$SD/rdcuxfr.c" --work "$XF/alter" -- \
        wcl386 -q -bt=linux -l=linux -w0 "-I$SINC" "-I$SD" "-fo={inc}/" "-fe={exe}" "$TD2/xfertest.c" "{src}"
    { echo "system dos"; echo "name $DOUT/RDCUXFER.EXE"; echo "option quiet, stack=8192, map=$XF/rdcuxfer.map"; } > "$XF/rdcuxfer.lnk"
    for b in rdcuxfer rdcuxfr rdcucall; do
        INCLUDE=$W/h run wcc "${DC[@]}" "-fo=$XF/$b.obj" "$SD/$b.c"
        echo "file $XF/$b.obj" >> "$XF/rdcuxfer.lnk"
    done
    run wlink "@$XF/rdcuxfer.lnk"

    # RDCUSERP.EXE (record 0047): host model, altered copies and DOS budgets.
    SP=$TO/serptool
    mkdir -p "$SP"
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we -DRDCU_SERP_MODEL "-I$SINC" "-I$SD" "-fo=$SP/" "-fe=$SP/serptest" \
        "$TD2/serptest.c" "$SD/rdcuserp.c" "$SD/rdcucall.c"
    run "$SP/serptest" "$SP/stdout.txt" "$SP/stderr.txt"
    INCLUDE=$W/lh run "$PY" -B "$TD2/serpalter.py" "${AJ[@]}" --src "$SD/rdcuserp.c" --work "$SP/alter" -- \
        wcl386 -q -bt=linux -l=linux -w0 -DRDCU_SERP_MODEL "-I$SINC" "-I$SD" "-fo={dir}/" "-fe={exe}" "$TD2/serptest.c" "{src}" "$SD/rdcucall.c"
    for b in rdcuserp rdcucall; do
        INCLUDE=$W/h run wcc -q -ms -bt=dos -ox -os -s -wx -we "-I$SINC" "-I$SD" "-fo=$SP/$b.obj" "$SD/$b.c"
    done
    { echo "system dos"; echo "name $DOUT/RDCUSERP.EXE"; echo "option quiet, stack=4096, map=$SP/rdcuserp.map";
      echo "file $SP/rdcuserp.obj"; echo "file $SP/rdcucall.obj"; } > "$SP/rdcuserp.lnk"
    run wlink "@$SP/rdcuserp.lnk"
    run "$PY" -I -B "$REPO/scripts/check-serp-size.py" "$DOUT/RDCUSERP.EXE" "$SP/rdcuserp.map"

    # the sound test program's parts that do not depend on the interface (roadmap task 8.7;
    # questions 858 to 860), as build.ps1 builds and tests them: the host test, its altered
    # copies of the two modules, and AUDTEST.EXE into out/dos/test
    AU=$TO/aud
    mkdir -p "$AU" "$AU/t16"
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$SD" "-I$TD2" "-fo=$AU/" "-fe=$AU/audtest" \
        "$TD2/audtest.c" "$SD/rdcuawav.c" "$SD/rdcuacfg.c"
    run "$AU/audtest" "$AU"
    INCLUDE=$W/lh run "$PY" -B "$TD2/audalter.py" "${AJ[@]}" --src "$SD/rdcuawav.c" --work "$AU/alterw" -- wcl386 -q -bt=linux -l=linux -w0 "-I$SD" "-fo={inc}/" "-fe={exe}" "$TD2/audtest.c" "{src}" "$SD/rdcuacfg.c"
    INCLUDE=$W/lh run "$PY" -B "$TD2/audalter.py" "${AJ[@]}" --src "$SD/rdcuacfg.c" --work "$AU/alterc" -- wcl386 -q -bt=linux -l=linux -w0 "-I$SD" "-fo={inc}/" "-fe={exe}" "$TD2/audtest.c" "$SD/rdcuawav.c" "{src}"
    { echo "system dos"; echo "name $DOUT/test/AUDTEST.EXE"; echo "option quiet, stack=8192, map=$AU/audtest.map"; } > "$AU/audtest.lnk"
    for f in "$TD2/audtest.c" "$SD/rdcuawav.c" "$SD/rdcuacfg.c"; do
        b=$(basename "$f" .c)
        INCLUDE=$W/h run wcc -q -ml -bt=dos -wx -we "-I$SD" "-I$TD2" "-fo=$AU/t16/$b.obj" "$f"
        echo "file $AU/t16/$b.obj" >> "$AU/audtest.lnk"
    done
    run wlink "@$AU/audtest.lnk"

    # RDCUATST.EXE (record 0035, step S4b), with its host test and altered copies.
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$SINC" "-I$SD" "-fo=$AU/" "-fe=$AU/atsttest" "$TD2/atsttest.c" "$SD/rdcuatc.c" "$SD/rdcucall.c" "$SD/rdcuawav.c"
    run "$PY" -B "$TD2/atstalter.py" --run "$AU/atsttest" --work "$AU"
    INCLUDE=$W/lh run "$PY" -B "$TD2/atstalter.py" "${AJ[@]}" --src "$SD/rdcuatc.c" --work "$AU/altert" -- wcl386 -q -bt=linux -l=linux -w0 "-I$SINC" "-I{inc}" "-I$SD" "-fo={inc}/" "-fe={exe}" "$TD2/atsttest.c" "{src}" "$SD/rdcucall.c" "$SD/rdcuawav.c"
    { echo "system dos"; echo "name $DOUT/RDCUATST.EXE"; echo "option quiet, stack=8192, map=$AU/rdcuatst.map"; } > "$AU/rdcuatst.lnk"
    for b in rdcuatst rdcuatc rdcuawav rdcuacfg rdcucall; do
        INCLUDE=$W/h run wcc "${DC[@]}" "-fo=$AU/$b.obj" "$SD/$b.c"
        echo "file $AU/$b.obj" >> "$AU/rdcuatst.lnk"
    done
    run wlink "@$AU/rdcuatst.lnk"
    # the USB Tree for Windows 3.x (design record 0024, section 8), as build.ps1 builds it: the
    # host test, TREETEST.EXE into out/dos/test, RDCUTR16.EXE into out/win held to 96 KB, its
    # imports checked
    SW=$REPO/src/wintools
    TW=$REPO/tests/wintools
    TWO=$WO/tree
    mkdir -p "$TWO" "$TO/tw16"
    TRSRC=("$SW/rdcutrls.c" "$SD/rdcufmt.c" "$SD/rdcufs.c" "$SD/rdcudesc.c")
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$SINC" "-I$SD" "-I$SW" "-fo=$TO/" "-fe=$TO/treetest" \
        "$TW/treetest.c" "${TRSRC[@]}"
    run "$TO/treetest" "$TO"
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$SINC" "-I$SD" "-I$SW" "-fo=$TO/" "-fe=$TO/tvtest" \
        "$TW/tvtest.c" "$SW/rdcutrvw.c" "${TRSRC[@]}"
    run "$TO/tvtest" "$TO"
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$SD" "-fo=$TO/" "-fe=$TO/tuitest" \
        "$REPO/tests/dostool/tuitest.c" "$SD/rdcutrui.c"
    run "$TO/tuitest"
    # the camera program's baseline JPEG decoder (roadmap Phase 9, task 9.2), as build.ps1
    # builds it: the host test over the baseline frames of tests/wintools/jpegvec.inc
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$SW" "-I$TW" "-fo=$TO/" "-fe=$TO/jpegtest" \
        "$TW/jpegtest.c" "$SW/rdcujpeg.c"
    run "$TO/jpegtest"
    # the wheel helper's saved pointer speed (record 0024, question 803), as build.ps1 builds and
    # tests it: whltest on the model of the driver and rdcuwhl.c's line, and its altered copies
    WH=$TO/whl
    mkdir -p "$WH"
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$SINC" "-I$SW" "-fo=$WH/" "-fe=$WH/whltest" "$TW/whltest.c"
    run "$WH/whltest" "$SW/rdcuwhl.c"
    INCLUDE=$W/lh run "$PY" -B "$TW/whlalter.py" "${AJ[@]}" --header "$SW/rdcuwspd.h" --source "$SW/rdcuwhl.c" --work "$WH/alter" -- wcl386 -q -bt=linux -l=linux -w0 "-I{hdr}" "-I$SINC" "-I$SW" "-fo={hdr}/" "-fe={exe}" "$TW/whltest.c"
    { echo "system dos"; echo "name $DOUT/test/TREETEST.EXE"; echo "option quiet, stack=16384, map=$TO/treetest.map"; } > "$TO/treetest.lnk"
    for f in "$TW/treetest.c" "${TRSRC[@]}"; do
        b=$(basename "$f" .c)
        INCLUDE=$W/h run wcc -q -ml -bt=dos -zt=1024 -wx -we "-I$SINC" "-I$SD" "-I$SW" "-fo=$TO/tw16/$b.obj" "$f"
        echo "file $TO/tw16/$b.obj" >> "$TO/treetest.lnk"
    done
    run wlink "@$TO/treetest.lnk"
    cat > "$TWO/rdcutree.lnk" << EOF
system windows
name $WOUT/RDCUTR16.EXE
option quiet, heapsize=4096, stack=12288, map=$TWO/rdcutree.map
option description 'RDCUTR16 USB Tree for Windows 3.x (RDC)'
option resource=$TWO/rdcutr16.res
EOF
    for f in "$SW/rdcutree.c" "$SW/rdcutrvw.c" "${TRSRC[@]}"; do
        b=$(basename "$f" .c)
        INCLUDE=$W/h run wcc -q -ml -zw -bt=windows -ox -s -wx -we "-I$W/h/win" "-I$SINC" "-I$SD" "-I$SW" "-fo=$TWO/$b.obj" "$f"
        echo "file $TWO/$b.obj" >> "$TWO/rdcutree.lnk"
    done
    INCLUDE=$W/h run wrc -q -r -bt=windows "-I$W/h/win" "$SW/rdcutree.rc" "-fo=$TWO/rdcutree.res"
    INCLUDE=$W/h run wrc -q -r -bt=windows "-I$W/h/win" "-I$WO/icons" -dTREE_ICON "$SW/rdcutree.rc" "-fo=$TWO/rdcutr16.res"
    echo "file $WO/rdcurmh.obj" >> "$TWO/rdcutree.lnk"
    run wlink "@$TWO/rdcutree.lnk"
    TREESIZE=$(stat -c %s "$WOUT/RDCUTR16.EXE")
    [ "$TREESIZE" -le 98304 ] || { echo "RDCUTR16.EXE is $TREESIZE bytes, past the budget of 98,304 (design record 0024, section 2)." >&2; exit 1; }
    run "$PY" -B "$REPO/scripts/check-imports.py" "$WOUT/RDCUTR16.EXE"
    # The Windows 1/2 and DOS Trees share the views and text layout (record 0043).
    NEO=$REPO/scripts/neoldwin.py
    run "$PY" -B "$NEO" --self-test
    UISRC=("$SD/rdcutrui.c" "$SD/rdcucall.c")
    cat > "$TWO/rdcutr12.lnk" << EOF
system windows
name $WOUT/RDCUTR12.EXE
option quiet, heapsize=4096, stack=12288, map=$TWO/rdcutr12.map
option description 'RDCUTR12 USB Tree for Windows 1.0x and 2.x (RDC)'
option resource=$TWO/rdcutree.res
EOF
    for f in "$SW/rdcutr12.c" "${UISRC[@]}"; do
        b=$(basename "$f" .c)
        INCLUDE=$W/h run wcc -q -ml -zw -bt=windows -ox -s -wx -we "-I$W/h/win" "-I$SINC" "-I$SD" "-I$SW" "-fo=$TWO/$b.obj" "$f"
    done
    # Keep the object order of the Windows 1/2 guest build: it determines the NE layout.
    for b in rdcutr12 rdcutrvw rdcutrls rdcutrui rdcufmt rdcufs rdcudesc rdcucall; do
        echo "file $TWO/$b.obj" >> "$TWO/rdcutr12.lnk"
    done
    echo "file $WO/rdcurmh.obj" >> "$TWO/rdcutr12.lnk"
    run wlink "@$TWO/rdcutr12.lnk"
    run "$PY" -B "$NEO" "$WOUT/RDCUTR12.EXE" --expver 0x0201
    run "$PY" -B "$NEO" "$WOUT/RDCUTR12.EXE" --show --expver 0x0201
    TREE12SIZE=$(stat -c %s "$WOUT/RDCUTR12.EXE")
    [ "$TREE12SIZE" -le 98304 ] || { echo "RDCUTR12.EXE is $TREE12SIZE bytes, past the budget of 98,304 (design record 0043, section 3.2)." >&2; exit 1; }
    run "$PY" -B "$REPO/scripts/check-imports.py" "$WOUT/RDCUTR12.EXE"

    { echo "system dos"; echo "name $DOUT/RDCUTRFS.EXE"; echo "option quiet, stack=12288, map=$TO/rdcutrfs.map"; } > "$TO/rdcutrfs.lnk"
    for f in "$SD/rdcutrfs.c" "$SW/rdcutrvw.c" "${UISRC[@]}" "${TRSRC[@]}"; do
        b=$(basename "$f" .c)
        INCLUDE=$W/h run wcc -q -ml -bt=dos -ox -s -wx -we "-I$SINC" "-I$SD" "-I$SW" "-fo=$TO/tw16/$b.obj" "$f"
        echo "file $TO/tw16/$b.obj" >> "$TO/rdcutrfs.lnk"
    done
    run wlink "@$TO/rdcutrfs.lnk"
    TREEFSSIZE=$(stat -c %s "$DOUT/RDCUTRFS.EXE")
    [ "$TREEFSSIZE" -le 102400 ] || { echo "RDCUTRFS.EXE is $TREEFSSIZE bytes, past the budget of 102,400 (design record 0043, section 5.1)." >&2; exit 1; }
    # the mixer program (design record 0035, section 6; its step S7), as build.ps1 builds and
    # tests it: its host test, the altered copies that must fail, MIXTEST.EXE into
    # out/dos/test, RDCUMIX.EXE into out/win, its imports checked
    MX=$WO/mix
    mkdir -p "$MX" "$TO/mx16"
    MXSRC=("$SW/rdcumixc.c" "$SD/rdcusvol.c" "$REPO/src/common/rdcuini.c")
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$SINC" "-I$REPO/src/common" "-I$SD" "-I$SW" "-fo=$MX/" "-fe=$MX/mixtest" \
        "$TW/mixtest.c" "${MXSRC[@]}"
    run "$MX/mixtest"
    INCLUDE=$W/lh run "$PY" -B "$TW/mixalter.py" "${AJ[@]}" --cfg "$SD/rdcusvol.c" --mixc "$SW/rdcumixc.c" --work "$MX/alter" \
        -- wcl386 -q -bt=linux -l=linux -w0 "-I$SINC" "-I$REPO/src/common" "-I$SD" "-I$SW" "-fo={inc}/" "-fe={exe}" "$TW/mixtest.c" "{cfg}" "{mixc}" "$REPO/src/common/rdcuini.c"
    { echo "system dos"; echo "name $DOUT/test/MIXTEST.EXE"; echo "option quiet, stack=16384, map=$TO/mixtest.map"; } > "$TO/mixtest.lnk"
    for f in "$TW/mixtest.c" "${MXSRC[@]}"; do
        b=$(basename "$f" .c)
        INCLUDE=$W/h run wcc -q -ml -bt=dos -zt=1024 -wx -we "-I$SINC" "-I$REPO/src/common" "-I$SD" "-I$SW" "-fo=$TO/mx16/$b.obj" "$f"
        echo "file $TO/mx16/$b.obj" >> "$TO/mixtest.lnk"
    done
    run wlink "@$TO/mixtest.lnk"
    run wrc -q -r -bt=windows "-I$W/h/win" "-I$WO/icons" "$SW/rdcumix.rc" "-fo=$MX/rdcumix.res"
    cat > "$MX/rdcumix.lnk" << EOF
system windows
name $WOUT/RDCUMIX.EXE
option quiet, heapsize=4096, stack=8192, map=$MX/rdcumix.map
option description 'RDCUMIX USB sound mixer for Windows 3.x (RDC)'
option resource=$MX/rdcumix.res
EOF
    # WINUSB's own flags for its programs (-ox -s), warnings not fatal as its build has them
    for f in "$SW/rdcumix.c" "$REPO/src/sound/rdcusini.c" "${MXSRC[@]}"; do
        b=$(basename "$f" .c)
        INCLUDE=$W/h run wcc -q -ml -zw -bt=windows -ox -s -wx "-I$W/h/win" "-I$SINC" "-I$REPO/src/common" "-I$SD" "-I$SW" "-I$REPO/src/sound" "-fo=$MX/$b.obj" "$f"
        echo "file $MX/$b.obj" >> "$MX/rdcumix.lnk"
    done
    echo "file $WO/rdcurmh.obj" >> "$MX/rdcumix.lnk"
    run wlink "@$MX/rdcumix.lnk"
    run "$PY" -B "$REPO/scripts/check-imports.py" "$WOUT/RDCUMIX.EXE"
    # the camera program (design record 0036, section 6; its step C5), as build.ps1 builds and
    # tests it: its pure parts' host test, the altered copies that must fail, RDCUCAM.EXE into
    # out/win, its imports checked
    CM=$WO/cam
    mkdir -p "$CM"
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$SINC" "-I$SW" "-fo=$CM/" "-fe=$CM/camtest" \
        "$TW/camtest.c" "$SW/rdcucamc.c"
    run "$CM/camtest"
    INCLUDE=$W/lh run "$PY" -B "$TW/camalter.py" "${AJ[@]}" --camc "$SW/rdcucamc.c" --work "$CM/alter" \
        -- wcl386 -q -bt=linux -l=linux -w0 "-I$SINC" "-I$SW" "-fo={inc}/" "-fe={exe}" "$TW/camtest.c" "{camc}"
    cat > "$CM/rdcucam.lnk" << EOF
system windows
name $WOUT/RDCUCAM.EXE
option quiet, heapsize=4096, stack=8192, map=$CM/rdcucam.map
option description 'RDCUCAM USB camera for Windows 3.x (RDC)'
option resource=$CM/rdcucam.res
EOF
    # WINUSB's own flags for its programs (-ox -s), warnings not fatal as its build has them
    for f in "$SW/rdcucam.c" "$SW/rdcucamc.c" "$SW/rdcujpeg.c"; do
        b=$(basename "$f" .c)
        INCLUDE=$W/h run wcc -q -ml -zw -bt=windows -ox -s -wx "-I$W/h/win" "-I$SINC" "-I$SW" "-fo=$CM/$b.obj" "$f"
        echo "file $CM/$b.obj" >> "$CM/rdcucam.lnk"
    done
    INCLUDE=$W/h run wrc -q -r -bt=windows "-I$W/h/win" "-I$WO/icons" "$SW/rdcucam.rc" "-fo=$CM/rdcucam.res"
    echo "file $WO/rdcurmh.obj" >> "$CM/rdcucam.lnk"
    run wlink "@$CM/rdcucam.lnk"
    run "$PY" -B "$REPO/scripts/check-imports.py" "$WOUT/RDCUCAM.EXE"
    # no program here links the far heap without keeping it in place in real mode
    run "$PY" -I -B "$REPO/scripts/check-realheap.py" --self-test
    run "$PY" -I -B "$REPO/scripts/check-realheap.py" --images "$WOUT" "$WO"
    # the loader's boot sector and FAT reader (design record 0017, section 10.1), as build.ps1
    # builds and tests them: RDCUBS.BIN into out/dos/test, the reader's harness, boottest.py's
    # run and its altered copies
    BO=$REPO/obj/boot
    TB=$REPO/tests/boot
    rm -rf "$BO"
    mkdir -p "$BO"
    run "$NASM" -f bin -o "$DOUT/test/RDCUBS.BIN" "$REPO/src/boot/rdcubs.asm"
    run "$NASM" -f bin -I "$REPO/src/boot/" -o "$BO/FATTEST.BIN" "$TB/fattest.asm"
    run "$PY" -B "$TB/boottest.py" run "$DOUT/test/RDCUBS.BIN" "$BO/FATTEST.BIN"
    run "$PY" -B "$TB/boottest.py" alter "${AJ[@]}" --nasm "$NASM" --repo "$REPO" --work "$BO/alter"
    # the loader (record 0017, section 10.2), as build.ps1 builds and tests it: RDCUBOOT.BIN
    # into out/dos/test, its CRC-32 by bootcrc.py, ldrtest.py's run and its altered copies;
    # since step 3 (section 10.3) with the contract's version and NASM's map of the symbols
    run "$NASM" -f bin -I "$REPO/src/boot/" -I "$REPO/src/dos/" $CONTRACT_DEF --before "[map symbols $BO/RDCUBOOT.MAP]" -o "$DOUT/test/RDCUBOOT.BIN" "$REPO/src/boot/rdcuboot.asm"
    run "$PY" -B "$REPO/scripts/bootcrc.py" "$DOUT/test/RDCUBOOT.BIN"
    run "$PY" -B "$TB/ldrtest.py" run "$DOUT/test/RDCUBS.BIN" "$DOUT/test/RDCUBOOT.BIN" --map "$BO/RDCUBOOT.MAP" --contract "0x$CONTRACT" --image-entry "$DOUT/RDCUCORE.BIN" --image-entry "$DOUT/test/RDCUCORE.BIN"
    # A boot rebuild removes $BO while a separate loader suite may still be running.
    LA=$REPO/obj/boot-alter/loader
    run "$PY" -B "$TB/ldrworktest.py" "$BO" "$LA"
    run "$PY" -B "$TB/ldrtest.py" alter "${AJ[@]}" --nasm "$NASM" --repo "$REPO" --work "$LA" --contract "0x$CONTRACT"
    say ''
    # the maker of the start floppy or partition (record 0017, section 10.7), as build.ps1
    # builds and tests it: mkbtest's run over the sector as built and its altered copies,
    # MKBTEST.EXE into out/dos/test, RDCUBS.BIN as a C array, RDCUMKB.EXE, RDCUBOOT.BIN into out/dos
    MO=$BO/mkb
    mkdir -p "$MO/t16"
    INCLUDE=$W/lh run wcl386 -q -bt=linux -l=linux -wx -we "-I$SD" "-fo=$MO/" "-fe=$MO/mkbtest" \
        "$TD2/mkbtest.c" "$SD/rdcumkbs.c"
    run "$MO/mkbtest" "$DOUT/test/RDCUBS.BIN"
    INCLUDE=$W/lh run "$PY" -B "$TD2/mkbalter.py" "${AJ[@]}" --src "$SD/rdcumkbs.c" --work "$MO/alter" -- wcl386 -q -bt=linux -l=linux -w0 "-I$SD" "-fo={inc}/" "-fe={exe}" "$TD2/mkbtest.c" "{src}"
    { echo "system dos"; echo "name $DOUT/test/MKBTEST.EXE"; echo "option quiet, stack=8192, map=$MO/mkbtest.map"; } > "$MO/mkbtest.lnk"
    for f in "$TD2/mkbtest.c" "$SD/rdcumkbs.c"; do
        b=$(basename "$f" .c)
        INCLUDE=$W/h run wcc -q -ml -bt=dos -wx -we "-I$SD" "-fo=$MO/t16/$b.obj" "$f"
        echo "file $MO/t16/$b.obj" >> "$MO/mkbtest.lnk"
    done
    run wlink "@$MO/mkbtest.lnk"
    run "$PY" -B "$REPO/scripts/bin2h.py" "$DOUT/test/RDCUBS.BIN" rdcu_bootsec 512 "$MO/rdcubsec.h"
    { echo "system dos"; echo "name $DOUT/RDCUMKB.EXE"; echo "option quiet, stack=8192, map=$MO/rdcumkb.map"; } > "$MO/rdcumkb.lnk"
    for b in rdcumkb rdcumkbs rdcucall; do
        INCLUDE=$W/h run wcc "${DC[@]}" "-I$MO" "-fo=$MO/$b.obj" "$SD/$b.c"
        echo "file $MO/$b.obj" >> "$MO/rdcumkb.lnk"
    done
    run wlink "@$MO/rdcumkb.lnk"
    cp "$DOUT/test/RDCUBOOT.BIN" "$DOUT/RDCUBOOT.BIN"
    # the enhanced-mode admission gate (design record 0010, section 20.9), as build.ps1 has it
    run "$PY" -I -B "$REPO/scripts/rdcu-package.py" --gate
    if [ -n "${RDCU_SETUP_GATE:-}" ]; then
        say 'trial gate: the release check, which refuses such a build, is not run'
    else
        run "$PY" -I -B "$REPO/scripts/rdcu-package.py" --release "$REPO/out" --maps "$WO/win386"
        run "$PY" -I -B "$REPO/tests/win386/relgate.py" --out "$REPO/out" --work "$WO/relgate" --maps "$WO/win386"
    fi
    # the Windows 3.x drivers relocate themselves (design record 0056), as build.ps1 has it
    for v in RDCUW30.386:rdcuw30:39740:win386 RDCUENH.386:rdcuenh:47932:win386 RDCUW30B.386:rdcuw30:39740:win386bt RDCUENHB.386:rdcuenh:47932:win386bt; do
        IFS=: read -r image mapped most linked <<< "$v"
        run "$PY" -I -B "$REPO/scripts/selfreloc.py" --self-test --keep "$WO/$linked/linked" --nasm "$NASM" --map "$WO/$linked/$mapped.map" --limit "$most" "$WOUT/$image"
    done
    # the release check again, on the files as they ship, as build.ps1 has it
    if [ -z "${RDCU_SETUP_GATE:-}" ]; then
        run "$PY" -I -B "$REPO/scripts/rdcu-package.py" --release "$REPO/out" --maps "$WO/win386" --shipped
    fi
    say 'target               bytes  SHA-256'
    for t in RDCUDOS.SYS RDCUCORE.BIN test/RDCUCORE.BIN RDCUCD.SYS RDCUWAPI.COM ../win/RDCUENH.386 ../win/RDCUW30.386 ../win/RDCUENHB.386 ../win/RDCUW30B.386 ../win/RDCUBTB.386 ../win/RDCUMOUS.DRV ../win/RDCUWHL.EXE ../win/RDCUGRP.EXE ../win/SETUP.EXE ../win/RDCUBEEP.DRV ../win/RDCUSND.DRV RDCUINS.EXE RDCUUNI.EXE RDCUDOX.SYS RDCUSBD.INI RDCUTRDO.EXE test/TOOLTEST.EXE RDCUBNCH.EXE RDCUXFER.EXE RDCUSERP.EXE RDCUATST.EXE test/BNCHTEST.EXE ../win/RDCUTR16.EXE ../win/RDCUTR12.EXE RDCUTRFS.EXE test/TREETEST.EXE ../win/RDCUMIX.EXE test/MIXTEST.EXE ../win/RDCUCAM.EXE test/RDCUBS.BIN test/RDCUBOOT.BIN RDCUBOOT.BIN RDCUMKB.EXE test/MKBTEST.EXE test/RDCUDOSF.SYS ../win/RDCUCOMM.DRV ../win/RDCUCSV.EXE ../win/RDCUCMT.EXE ../win/RDCUTIM.EXE RDCUPT17.EXE ../win/OEMSETUP.INF test/AUDTEST.EXE; do
        say "$(printf '%-19s %6d  %s' "$t" "$(stat -c %s "$DOUT/$t")" "$(sha "$DOUT/$t")")"
    done
    say "rdc-usb-core built at $HEAD; rdc-usb-function-drivers at $CHEAD"
    # the mark of a finished build, which scripts/rdcu-dist.py asks for
    sed -n 's/^#define RDCU_PKG_VERSION[[:space:]]*"\([0-9.]*\)".*/\1/p' "$REPO/src/installer/rdcuver.h" > "$DOUT/build.ok"
    [ "$TARGET" = src ] && exit 0
    LOG=$OUT/build.log
fi

rm -rf "$OBJ" "$OUT"; mkdir -p "$S" "$OUT"
(cd "$CAND" && tar -cf - --exclude=./README.md --exclude=./ARRIVAL.tsv .) | (cd "$S" && tar -xf -)
echo "build of candidate/winusb" > "$LOG"
text_log
arith_tests

# ---- the files that did not arrive, from WINUSB_SRC at the commit
FULL=0
if [ -n "$WINUSB_SRC" ]; then
    FULL=1
    REF=$OBJ/ref
    mkdir -p "$REF"
    have=$(git -C "$WINUSB_SRC" rev-parse "$COMMIT^{commit}" 2> /dev/null || true)
    [ "$have" = "$COMMIT" ] || { echo "WINUSB_SRC does not hold commit $COMMIT" >&2; exit 1; }
    git -C "$WINUSB_SRC" archive --format=tar "$COMMIT" -- src/core src/inc src/vxd src/win | tar -xf - -C "$REF"
    added=0
    while IFS= read -r rel; do
        if [ ! -e "$S/$rel" ]; then
            mkdir -p "$(dirname "$S/$rel")"; cp "$REF/src/$rel" "$S/$rel"; added=$((added + 1))
            echo "from WINUSB_SRC: $rel" >> "$LOG"
        fi
    done < <(cd "$REF/src" && find . -type f | sed 's|^\./||' | LC_ALL=C sort)
    say "WINUSB_SRC: $added files that did not arrive copied into the build's copy"
fi

o=$OBJ/o
mkdir -p "$o/dos" "$o/vxd" "$o/pdr" "$o/win" "$o/tools"
BUILT=""

# ---- group 1: from the candidate alone
run "$NASM" -f bin "-I$S/dos/" -DPKG_USB -o "$OUT/WINUSB.SYS" "$S/dos/winstor.asm"
run "$NASM" -f bin "-I$S/dos/" -o "$OUT/WIN30FIX.COM" "$S/dos/win30fix.asm"
run "$NASM" -f bin -DPKG_USB -o "$OUT/WINUCD.SYS" "$S/dos/wincd.asm"
BUILT="$BUILT WINUSB.SYS WIN30FIX.COM WINUCD.SYS"

VF="-q -bt=windows -mf -s -zl -ox -wx -we -zp4 -ei -nt=_LTEXT -nc=CODE"
run wcc386 $VF "-fo=$o/pdr/winpdr.obj" "$S/pdr/winpdr.c"
run "$NASM" -f obj "-I$S/inc/" -o "$o/pdr/pdrent.obj" "$S/pdr/pdrent.asm"
cat > "$o/pdr/pdr.lnk" << EOF
format windows vxd dynamic
name $OUT/WINUSB.PDR
option nodefaultlibs, quiet, offset=0, map=$o/pdr/pdr.map
option modname=WINUSBPD
option description 'WINUSB port driver for the Windows 95 I/O Supervisor'
segment _LTEXT preload nondiscardable
segment _LDATA preload nondiscardable
export WINPDR_DDB.1
file $o/pdr/pdrent.obj, $o/pdr/winpdr.obj
EOF
run wlink "@$o/pdr/pdr.lnk"
run "$PY" "$S/buildtools/fixvxd.py" "$OUT/WINUSB.PDR"
BUILT="$BUILT WINUSB.PDR"

run "$NASM" -f obj -o "$o/win/winmouse.obj" "$S/win/winmouse.asm"
cat > "$o/win/winmouse.lnk" << EOF
format windows dll
name $OUT/WINMOUSE.DRV
option modname=MOUSE
option description 'WINMOUSE USB and PS/2 mouse driver with wheel for Windows 3.x and 95/98/ME'
option quiet, map=$o/win/winmouse.map
segment _TEXT preload fixed
segment _DATA preload fixed
file $o/win/winmouse.obj
export Inquire.1, Enable.2, Disable.3, MouseGetIntVect.4, WEP, SETWHEELWINDOW=SetWheelWindow
export SETWHEELOPTIONS=SetWheelOptions, AUTOSCROLL=AutoScroll, MIDDLEBUTTON=MiddleButton
import GetVersion KERNEL.3
import GetModuleHandle KERNEL.47
import GetProcAddress KERNEL.50
import GetWinFlags KERNEL.132
EOF
run wlink "@$o/win/winmouse.lnk"
BUILT="$BUILT WINMOUSE.DRV"

SF="-q -ml -zu -s -bt=windows -ox -wx -zl -I$W/h/win -I$S/inc"
# this repository's 32-bit arithmetic helpers in place of clibl.lib's (roadmap task 0.14)
run "$NASM" -f obj -o "$o/win/rdcuar16.obj" "$REPO/src/sound/rdcuar16.asm"
run wcc $SF "-fo=$o/win/winsound.obj" "$S/win/winsound.c"
run "$NASM" -f obj -o "$o/win/winsndlb.obj" "$S/win/winsndlb.asm"
cat > "$o/win/winsound.lnk" << EOF
format windows dll
name $OUT/WINSOUND.DRV
option modname=WINSOUND
option description 'wave,midi,aux,mixer:WINSOUND HD Audio, AC97, Intel DSP and USB Audio'
option quiet, map=$o/win/winsound.map
segment type CODE preload fixed
segment type DATA preload fixed
file $o/win/winsndlb.obj, $o/win/winsound.obj, $o/win/rdcuar16.obj
library $W/lib286/win/windows.lib, $W/lib286/win/mmsystem.lib
export WEP, DRIVERPROC.1, WODMESSAGE.2, WIDMESSAGE.3, MODMESSAGE.4, MIDMESSAGE.5, AUXMESSAGE.6, MXDMESSAGE.7, TIMERPROC
EOF
run wlink "@$o/win/winsound.lnk"
no_runtime "$o/win/winsound.map" all
run wcc $SF "-fo=$o/win/winbeep.obj" "$S/win/winbeep.c"
cat > "$o/win/winbeep.lnk" << EOF
format windows dll
name $OUT/WINBEEP.DRV
option modname=SOUND
option description 'WINBEEP sound driver for Windows 3.0'
option quiet, map=$o/win/winbeep.map
segment type CODE preload fixed
segment type DATA preload fixed
file $o/win/winsndlb.obj, $o/win/winbeep.obj, $o/win/rdcuar16.obj
library $W/lib286/win/windows.lib
import CREATESYSTEMTIMER SYSTEM.2, KILLSYSTEMTIMER SYSTEM.3, GETSYSTEMMSECCOUNT SYSTEM.6
export OPENSOUND.1, CLOSESOUND.2, SETVOICEQUEUESIZE.3, SETVOICENOTE.4, SETVOICEACCENT.5
export SETVOICEENVELOPE.6, SETSOUNDNOISE.7, SETVOICESOUND.8, STARTSOUND.9, STOPSOUND.10
export WAITSOUNDSTATE.11, SYNCALLVOICES.12, COUNTVOICENOTES.13, GETTHRESHOLDEVENT.14
export GETTHRESHOLDSTATUS.15, SETVOICETHRESHOLD.16, DOBEEP.17, MYOPENSOUND.18, WEP.19
export ENABLE.20, DISABLE.21
EOF
run wlink "@$o/win/winbeep.lnk"
no_runtime "$o/win/winbeep.map" all
BUILT="$BUILT WINSOUND.DRV WINBEEP.DRV"

WF="-q -ml -zw -bt=windows -ox -s -wx -I$W/h/win -I$S/inc -I$S/tools"
for c in asall asup asdown asleft asright; do rm -f "$S/win/$c.cur"; done
run "$PY" "$S/tools/mkcur.py" "$S/win"
run wcc $WF "-fo=$o/win/winwheel.obj" "$S/win/winwheel.c"
rcomp() {
    # rc, res, with the Windows headers or not
    if [ "$3" = 1 ]; then
        (cd "$S/win" && run wrc -q -r -bt=windows "-I$W/h/win" "$1" "-fo=$2")
    else
        (cd "$S/win" && run wrc -q -r -bt=windows "$1" "-fo=$2")
    fi
}
rcomp winwheel.rc "$o/win/winwheel.res" 1
cat > "$o/win/winwheel.lnk" << EOF
system windows
name $OUT/WINWHEEL.EXE
option quiet, heapsize=1024, stack=8192
option description 'WINWHEEL mouse wheel, back / forward and autoscroll helper for Windows 3.x and 95/98/ME'
option resource=$o/win/winwheel.res
file $o/win/winwheel.obj
EOF
run wlink "@$o/win/winwheel.lnk"
BUILT="$BUILT WINWHEEL.EXE"

DF="-q -ml -bt=dos -ox -s -wx -I$S/inc -I$S/tools"
for f in wininfo winfmt winfs dskbench audtest; do run wcc $DF "-fo=$o/tools/$f.obj" "$S/tools/$f.c"; done
run wlink system dos name "$OUT/WININFO.EXE" file "$o/tools/wininfo.obj,$o/tools/winfmt.obj,$o/tools/winfs.obj" option "quiet,stack=8192"
run wlink system dos name "$OUT/DSKBENCH.EXE" file "$o/tools/dskbench.obj" option "quiet,stack=4096"
run wlink system dos name "$OUT/AUDTEST.EXE" file "$o/tools/audtest.obj" option "quiet,stack=8192"
run wcc $DF -DWIN_USB "-fo=$o/tools/instusb.obj" "$S/tools/winsetup.c"
run wcc $DF -DWIN_USB -DUNINST "-fo=$o/tools/uninusb.obj" "$S/tools/winsetup.c"
run wlink system dos name "$OUT/INSTUSB.EXE" file "$o/tools/instusb.obj" option "quiet,stack=12288"
run wlink system dos name "$OUT/UNINUSB.EXE" file "$o/tools/uninusb.obj" option "quiet,stack=12288"
BUILT="$BUILT WININFO.EXE DSKBENCH.EXE AUDTEST.EXE INSTUSB.EXE UNINUSB.EXE"

if [ $FULL = 1 ]; then
    # ---- group 2: the programs whose resources are WINUSB's icons
    run wcc $WF "-fo=$o/win/usbtree.obj" "$S/win/usbtree.c"
    rcomp usbtree.rc "$o/win/usbtree.res" 1
    run wcc $WF "-fo=$o/win/winfmtw.obj" "$S/tools/winfmt.c"
    run wcc $WF "-fo=$o/win/winfsw.obj" "$S/tools/winfs.c"
    cat > "$o/win/usbtree.lnk" << EOF
system windows
name $OUT/USBTREE.EXE
option quiet, heapsize=4096, stack=12288
option description 'USBTREE USB device viewer for Windows 3.0 and 3.1'
option resource=$o/win/usbtree.res
file $o/win/usbtree.obj, $o/win/winfmtw.obj, $o/win/winfsw.obj
EOF
    run wlink "@$o/win/usbtree.lnk"
    run wcc $WF -3 "-fo=$o/win/wincam.obj" "$S/win/wincam.c"
    run wcc $WF -3 "-fo=$o/win/camjpeg.obj" "$S/win/camjpeg.c"
    rcomp wincam.rc "$o/win/wincam.res" 1
    cat > "$o/win/wincam.lnk" << EOF
system windows
name $OUT/WINCAM.EXE
option quiet, heapsize=4096, stack=12288
option description 'WINCAM USB camera viewer for Windows 3.0 and 3.1'
option resource=$o/win/wincam.res
option map=$o/win/wincam.map
file $o/win/wincam.obj, $o/win/camjpeg.obj
EOF
    run wlink "@$o/win/wincam.lnk"
    run wcc -q -ml -zw -bt=windows -ox -s -wx "-I$W/h/win" "-I$S/inc" "-fo=$o/win/winmix.obj" "$S/win/winmix.c"
    rcomp winmix.rc "$o/win/winmix.res" 0
    cat > "$o/win/winmix.lnk" << EOF
system windows
name $OUT/WINMIX.EXE
option quiet, heapsize=1024, stack=8192
option description 'WINMIX volume control for WINAUDIO and WINUSB sound devices'
file $o/win/winmix.obj
option resource=$o/win/winmix.res
EOF
    run wlink "@$o/win/winmix.lnk"
    run wcc -q -ml -zw -bt=windows -ox -s -wx "-I$W/h/win" "-fo=$o/win/wingrp.obj" "$S/win/wingrp.c"
    rcomp wingrp.rc "$o/win/wingrp.res" 0
    cat > "$o/win/wingrp.lnk" << EOF
system windows
name $OUT/WINGRP.EXE
file $o/win/wingrp.obj
option quiet, heapsize=1024, stack=4096, resource=$o/win/wingrp.res, description 'WINGRP Program Manager groups for WINDRV'
EOF
    run wlink "@$o/win/wingrp.lnk"
    run "$NASM" -f obj -o "$o/win/windrvci.obj" "$S/win/windrvci.asm"
    rcomp windrvci.rc "$o/win/windrvci.res" 1
    cat > "$o/win/windrvci.lnk" << EOF
format windows dll
name $OUT/WINDRVCI.DLL
option modname=WINDRVCI
option description 'WINDRV device class icons for Windows 95'
option quiet, map=$o/win/windrvci.map
option resource=$o/win/windrvci.res
segment type CODE preload moveable discardable
file $o/win/windrvci.obj
export WEP.1, ENUMPROPPAGES.2, CLASSINSTALL.3
EOF
    run wlink "@$o/win/windrvci.lnk"
    BUILT="$BUILT USBTREE.EXE WINCAM.EXE WINMIX.EXE WINGRP.EXE WINDRVCI.DLL"

    # ---- group 3: the core image and the VxDs
    FILES="winlib pci acpi blk corent usb usbwdm uhci ohci ehci xhci hub hid ptp ps2tp kbc smbtp i2c dwi2c gpio msc uaudio uvc aeng synth nvme nhi tbt icm pcihp cdrom"
    PNPF="pnp pnpusb pnpblk ps2 dsvxd"
    CF="-q -bt=windows -mf -s -zl -ox -wx -we -zp4 -ei -I$S/core -I$S/inc -DWIN_USB"
    for f in $FILES; do run wcc386 $CF "-fo=$o/dos/$f.obj" "$S/core/$f.c"; done
    # this repository's 64-bit arithmetic helpers in place of clib3r.lib's (roadmap task 0.14)
    run "$NASM" -f obj -o "$o/dos/rdcuar32.obj" "$REPO/src/common/rdcuar32.asm"
    run wcc386 $CF "-fo=$o/dos/platdos.obj" "$S/dos/platdos.c"
    run "$NASM" -f obj -o "$o/dos/dosent.obj" "$S/dos/dosent.asm"
    {
        echo "format raw bin"
        echo "name $OUT/WINUCORE.BIN"
        echo "option offset=0x80004000"
        echo "option nodefaultlibs, quiet, map=$o/dos/core.map"
        echo "disable 1023"
        echo "order clname CODE segment _HDR clname DATA clname BSS segment _BSSHEAD clname STACK clname ZZEND"
        echo "file $o/dos/dosent.obj"
        for f in $FILES platdos rdcuar32; do echo "file $o/dos/$f.obj"; done
    } > "$o/dos/core.lnk"
    run wlink "@$o/dos/core.lnk"
    no_runtime "$o/dos/core.map" all
    for f in $FILES; do run wcc386 $CF -nt=_LTEXT -nc=CODE "-fo=$o/vxd/$f.obj" "$S/core/$f.c"; done
    run wcc386 $CF -nt=_LTEXT -nc=CODE "-fo=$o/vxd/platvxd.obj" "$S/vxd/platvxd.c"
    for f in $PNPF; do run wcc386 $CF -nt=_LTEXT -nc=CODE "-I$S/vxd" "-fo=$o/vxd/$f.obj" "$S/vxd/$f.c"; done
    run "$NASM" -f obj "-I$S/inc/" -DPKG_USB -o "$o/vxd/vxdent.obj" "$S/vxd/vxdent.asm"
    run "$NASM" -f obj "-I$S/inc/" -DPKG_USB -DWIN9X -o "$o/vxd/vxdent9x.obj" "$S/vxd/vxdent.asm"
    for v in "WINUSB.386:vxdent::vxd386" "WINUSB.VXD:vxdent9x:dynamic:vxd9x"; do
        IFS=: read -r name ent dyn map <<< "$v"
        {
            echo "format windows vxd $dyn" | sed 's/ *$//'
            echo "name $OUT/$name"
            echo "option nodefaultlibs, quiet, offset=0, map=$o/vxd/$map.map"
            echo "option description 'WINUSB USB, Thunderbolt and touchpad driver for Windows 3.x and 95/98/ME'"
            echo "segment _LTEXT preload nondiscardable"
            echo "segment _LDATA preload nondiscardable"
            echo "export WINCORE_DDB.1"
            echo "file $o/vxd/$ent.obj"
            for f in $FILES platvxd $PNPF; do echo "file $o/vxd/$f.obj"; done
            echo "file $o/dos/rdcuar32.obj"
        } > "$o/vxd/$map.lnk"
        run wlink "@$o/vxd/$map.lnk"
        no_runtime "$o/vxd/$map.map" all
        run "$PY" "$S/buildtools/fixvxd.py" "$OUT/$name"
    done
    BUILT="$BUILT WINUCORE.BIN WINUSB.386 WINUSB.VXD"
fi

# ---- the import check (roadmap task 0.13), after its self-tests
IMP=""
for t in WINUSB.PDR WINMOUSE.DRV WINSOUND.DRV WINBEEP.DRV WINWHEEL.EXE USBTREE.EXE WINCAM.EXE WINMIX.EXE WINGRP.EXE WINDRVCI.DLL WINUSB.386 WINUSB.VXD; do
    case " $BUILT " in *" $t "*) IMP="$IMP $OUT/$t" ;; esac
done
run "$PY" -B "$REPO/scripts/check-imports.py" --self-test --work "$OBJ/importtest" $IMP
run "$PY" -B "$REPO/scripts/check-imports.py" $IMP

# ---- summary, and the comparison with WINUSB's release binaries
say ''
say 'target          bytes   release bytes  same bytes'
declare -A RELH RELN
if [ $FULL = 1 ]; then
    while read -r mode type hash size path; do
        RELH[${path##*/}]=$hash; RELN[${path##*/}]=$size
    done < <(git -C "$WINUSB_SRC" ls-tree -r -l "$COMMIT" bin)
fi
n=0
for t in $BUILT; do
    f=$OUT/$t
    line=$(printf '%-14s %7d' "$t" "$(stat -c %s "$f")")
    if [ -n "${RELH[$t]}" ]; then
        line="$line$(printf '   %12d' "${RELN[$t]}")"
        case "$t" in
            *.386|*.VXD|*.PDR) line="$line  (not compared)" ;;
            *) if [ "$(git hash-object --no-filters "$f")" = "${RELH[$t]}" ]; then line="$line  yes"; else line="$line  no"; fi ;;
        esac
        case " WINSOUND.DRV WINBEEP.DRV WINUCORE.BIN WINUSB.386 WINUSB.VXD " in *" $t "*) line="$line  (own arithmetic helpers)" ;; esac
    fi
    say "$line"
    n=$((n + 1))
done
say "$n targets built into out/winusb"
