#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Host tests of the I2C part of the built-in DOS driver: RDCULAPI.MOD's peer block
# and the event ring's reader and the I2C keyboard's keys in RDCULAP.BIN.
# Linux with gcc -m32, from the repository's root:
#   tr -d '\r' < tests/builtin-i2c/run-host.sh | sh -s -- WINHIDDIR PLATFORMDIR OUT
set -eu
[ "$#" -eq 3 ] || { echo "Usage: sh tests/builtin-i2c/run-host.sh WINHIDDIR PLATFORMDIR OUT" >&2; exit 2; }
WINHID=$(CDPATH= cd -- "$1" && pwd)
PLATFORMDIR=$(CDPATH= cd -- "$2" && pwd)
mkdir -p "$3"
OUT=$(CDPATH= cd -- "$3" && pwd)
export TMPDIR="$OUT"
ulimit -c 0
T=tests/builtin-i2c
failed=0

if cc -m32 -std=c89 -Wall -Wextra -Werror -D__watcall= -DRDCH_MOD_TEST \
    -I"$WINHID/src/include" -Isrc/builtin/dos/mod -I"$WINHID/src/core/calib" -I"$WINHID/src/core/store" \
    -I"$WINHID/src/core/touch/host" -I"$PLATFORMDIR/src/common/winusb9x" $T/modpeer.c src/builtin/dos/mod/rdculapi.c \
    "$WINHID/src/core/calib/calib.c" "$WINHID/src/core/store/inifmt.c" "$WINHID/src/core/store/rdchcrc.c" \
    -o "$OUT/modpeer"; then
    for c in "" calibration evidence replace withdraw slot-read boundary; do
        if "$OUT/modpeer" $c; then echo "PASS modpeer $c"; else echo "FAIL modpeer $c"; failed=1; fi
    done
else
    echo "FAIL modpeer build"; failed=1
fi

# The touch screens: the pin's engine under rdculapis.c, and altered copies that have to fail.
C="$WINHID/src/core"
INC="-I$WINHID/src/include -Isrc/builtin/dos/mod -I$C/calib -I$C/store -I$C/touch/host -I$PLATFORMDIR/src/common/winusb9x"
screens() { # SOURCE OUTPUT
    cc -m32 -Wall -Wextra -D__watcall= -DRDCH_MOD_TEST $INC "$1" "$OUT/common.o" -o "$2" 2>"$OUT/screens.log"
}
fixed() {
    cc -m32 -w -c -DTouchHostInit=lap_engine_init $INC "$C/touch/host/touchhost.c" -o "$OUT/engine.o" &&
    for f in $T/screens.c src/builtin/dos/mod/rdculapi.c "$C/touch/core/twcfg.c" "$C/touch/core/twgest.c" \
        "$C/touch/core/twhid.c" "$C/calib/calib.c" "$C/store/inifmt.c" "$C/store/rdchcrc.c"; do
        cc -m32 -w -c -D__watcall= -DRDCH_MOD_TEST $INC "$f" -o "$OUT/part-$(basename "$f" .c).o" || return 1
    done
    ld -m elf_i386 -r -o "$OUT/common.o" "$OUT/engine.o" "$OUT"/part-*.o
}
if fixed &&
    screens src/builtin/dos/mod/rdculapis.c "$OUT/screens"; then
    for c in gestures names fits capture dead pens; do
        if "$OUT/screens" $c; then echo "PASS screens $c"; else echo "FAIL screens $c"; failed=1; fi
    done
    altered() { # CASE NAME SED
        sed "$3" src/builtin/dos/mod/rdculapis.c > "$OUT/altered.c"
        if cmp -s "$OUT/altered.c" src/builtin/dos/mod/rdculapis.c; then echo "FAIL altered $2: nothing changed"; failed=1; return; fi
        if ! screens "$OUT/altered.c" "$OUT/altered"; then echo "FAIL altered $2: build"; failed=1; return; fi
        if "$OUT/altered" $1 2>/dev/null; then echo "FAIL altered $2: passes"; failed=1; else echo "PASS altered $2"; fi
    }
    altered capture "no release" 's/^    TouchHostRelease(s->state);//'
    altered capture "no hold" 's/^    s->hold\[0\] = s->down\[0\];//'
    altered capture "no lease" 's/^    if (tick - beat_tick >= LAP_LEASE_TICKS) now = 0;//'
    altered capture "midnight" 's/ || tick < beat_tick//'
    altered capture "all are read" 's/asked == LAP_ASK_ANY || .*;/1);/'
    altered fits "any name" 's/lap_same_name(fits\[i\].name, s->name)/1/'
    altered fits "the check is not looked at" 's/lap_fit_check(name, bytes) !=/0 \&\& 1 !=/'
    altered fits "no late fit" 's/^    fit(&screens\[i\]);//'
    altered fits "a fit stays" 's/^    TouchHostSetFit(s->state, 0);//'
    altered fits "every fit is set again" 's/if (k == 6) return;//'
    altered dead "a dead screen holds its button" 's/tick - s->bad_tick < LAP_DEAD_TICKS/1/'
    altered dead "one failure is enough" 's/tick - s->bad_tick < LAP_DEAD_TICKS/0/'
    altered pens "a pen lifts the finger" 's/tool = f->app == TW_APP_PEN;/tool = 0;/'
    altered gestures "three fingers click" 's/if (tool || (f->n <= 2 .*/return 0;/'
    altered names "gone is told" 's/screens\[i\].state ? screens\[i\].name\[k\] : 0/screens[i].name[k]/'
    altered names "a name without a path" 's/n ? rdch_crc32(0, path, n) : .*;/rdch_crc32(0, "x", 1);/'
else
    cat "$OUT/screens.log"; echo "FAIL screens build"; failed=1
fi

# RDCULAPC.EXE's run on a model of the block, the clock, the keyboard and the person.
calprog() { # SOURCE OUTPUT
    cc -m32 -Wall -Wextra -Isrc/builtin/dos/calib $INC $T/calprog.c "$1" "$OUT/part-calib.o" "$OUT/part-inifmt.o" \
        "$OUT/part-rdchcrc.o" -o "$2" 2>"$OUT/calprog.log"
}
S=src/builtin/dos/calib/rdculapc.c
if calprog $S "$OUT/calprog"; then
    while read -r c; do
        if [ "$c" = two ]; then set -- "two fingers"; else set -- $c; fi
        if "$OUT/calprog" "$@"; then echo "PASS calprog $c"; else echo "FAIL calprog $c"; failed=1; fi
    done <<END
good
turned
slip
full
serial
nonsense 3
nonsense 6
again
alone 1
alone 2
alone 1 two
two
stop 1
stop 40
stop 90
stop 95
stop 60 c
unsaved
files 1
files 2
files 3
files 4
reset
nothing
END
    sed 's/"\.\.\/rdculaps.h"/"rdculaps.h"/' $S > "$OUT/calplain.c"
    altered() { # CASE NAME SED
        sed "$3" $S | sed 's/"\.\.\/rdculaps.h"/"rdculaps.h"/' > "$OUT/calaltered.c"
        cmp -s "$OUT/calaltered.c" "$OUT/calplain.c" && { echo "FAIL altered $2: nothing changed"; failed=1; return; }
        if ! cc -m32 -w -Isrc/builtin/dos/calib $INC -Isrc/builtin/dos -c "$OUT/calaltered.c" -o "$OUT/calaltered.o" 2>"$OUT/calprog.log" ||
            ! cc -m32 -w -Isrc/builtin/dos/calib $INC $T/calprog.c "$OUT/calaltered.o" "$OUT/part-calib.o" "$OUT/part-inifmt.o" "$OUT/part-rdchcrc.o" -o "$OUT/calaltered"; then
            cat "$OUT/calprog.log"; echo "FAIL altered $2: build"; failed=1; return
        fi
        if "$OUT/calaltered" $1 >/dev/null 2>&1; then echo "FAIL altered $2: passes"; failed=1; else echo "PASS altered $2"; fi
    }
    altered "nonsense 6" "the fifth mark is not compared" 's/if (!distant(mapped.x, mid.x) .*/return STEP_OK;/'
    altered "nonsense 3" "a fit refused is taken" 's/^            continue;/            return STEP_OK;/'
    altered "alone 1" "no minute" 's/ALONE_TICKS ? STEP_ALONE/ALONE_TICKS ? STEP_OK/'
    altered "alone 2" "a finger left down holds it" 's/^    while (sample(at).flags & LAP_S_DOWN)/    while (touched_at = io->ticks(), sample(at).flags \& LAP_S_DOWN)/'
    altered "two" "two fingers count" 's/(LAP_S_DOWN | LAP_S_MORE)) != LAP_S_DOWN/LAP_S_DOWN) != LAP_S_DOWN/'
    altered "unsaved" "in force before the file" 's/^    if (!save(file/    io->fits(names, records); &/'
    altered "files 2" "the old file is not asked for" 's/^    if (io->exists(INI) \&\& !io->erase(INI)) {/    io->erase(INI); if (0) {/'
    altered "files 4" "the only file is written over" 's/^    if (!io->exists(INI) \&\& io->exists(NEW) .*//'
    altered "full" "any place is taken" 's/if (!still_there(names + i \* LAP_NAME_SIZE)) at = i;/at = i;/'
    altered "slip" "a slip is counted" 's/> SLIP/> 65535/g'
    altered "good" "no beat" 's/^        io->put(LAP_BEAT, ++beat);//'
else
    cat "$OUT/calprog.log"; echo "FAIL calprog build"; failed=1
fi

# The serial touch screen on a model of the port, and altered copies.
cat > "$OUT/low.h" <<END
extern unsigned char low[];
#define SER_LOW(address) (low + (address))
END
SER="-m32 -w -fno-builtin -D__cdecl= -D__watcall= -Isrc/builtin/dos -I$C/touch/core $INC -I$PLATFORMDIR/src/host/9x/core -I$PLATFORMDIR/include"
serial() { # SOURCE-U SOURCE-T OUTPUT
    cc $SER -include "$OUT/low.h" -c "$1" -o "$OUT/seru.o" && cc $SER -c "$2" -o "$OUT/sert.o" &&
        cc -m32 "$OUT/sermain.o" "$OUT/seru.o" "$OUT/sert.o" "$OUT/twser.o" "$OUT/part-rdchcrc.o" "$OUT/part-calib.o" "$OUT/part-inifmt.o" -o "$3"
}
U=src/builtin/dos/rdculapu.c
P=src/builtin/dos/rdculapt.c
if cc $SER -c $T/serial.c -o "$OUT/sermain.o" && cc $SER -c "$C/touch/core/twser.c" -o "$OUT/twser.o" && serial $U $P "$OUT/serial"; then
    n=0
    while [ $n -lt 22 ]; do
        "$OUT/serial" switch $n || { echo "FAIL serial switch $n"; failed=1; }
        [ $n -ge 12 ] || "$OUT/serial" refused $n || { echo "FAIL serial refused $n"; failed=1; }
        n=$((n + 1))
    done
    for c in pointer route faults storm taken set windows "windows stacks" fit "fit at start" read "read any" "press lost"; do
        case $c in fit\ at*|press*) set -- "$c";; *) set -- $c;; esac
        if "$OUT/serial" "$@"; then echo "PASS serial $c"; else echo "FAIL serial $c"; failed=1; fi
    done
    altered() { # FILE CASE NAME SED
        sed "$4" "$1" > "$OUT/seraltered.c"
        cmp -s "$OUT/seraltered.c" "$1" && { echo "FAIL altered $3: nothing changed"; failed=1; return; }
        if [ "$1" = $U ]; then serial "$OUT/seraltered.c" $P "$OUT/seralt"; else serial $U "$OUT/seraltered.c" "$OUT/seralt"; fi ||
            { echo "FAIL altered $3: build"; failed=1; return; }
        case $2 in fit\ at*|press*) set -- "$1" "$2" "$3" "$2";; *) set -- "$1" "$2" "$3" $2;; esac
        what=$3; shift 3
        if timeout 20 "$OUT/seralt" "$@" >/dev/null 2>&1; then echo "FAIL altered $what: passes"; failed=1; else echo "PASS altered $what"; fi
    }
    altered $U pointer "a position is lost without room" 's/if (!tell(next.down)) return 0;/tell(next.down);/'
    altered $U pointer "a press comes with the motion" 's/if (next.down && !held && !placed)/if (0)/'
    altered $U pointer "a press comes a tick after the motion" 's/^#define SER_PLACED_MS   100 /#define SER_PLACED_MS   1 /'
    altered $P pointer "a touch without an end" 's/>= SILENT_MS ? twfeed_fault(f, out) : 0/>= SILENT_MS ? 0 : 0/'
    altered $U "refused 9" "the other port of the line" 's/^        if (inb((u16)(table.*//'
    altered $U windows "the table's new port is taken" 's/^    if (bases\[setting.com - 1\]) /    if (!table[setting.com - 1]) /'
    altered $U faults "junk is read for ever" 's/if (junk && now - junk_ms >= SER_JUNK_MS) drop(1);/;/'
    altered $U faults "a line error is passed over" 's/if (twfeed_fault(&feed, &out)) position(&out);//'
    altered $U storm "a dropped line is taken again" 's/ || srb->state == SER_DROPPED) return;/) return;/'
    altered $U taken "the owner is not looked at" 's/if (twport_lost(&port, &io)) drop(0);/if (0) ;/'
    altered $U set "a port lost before Windows stays live" 's/^    if (srb->state == SER_ON) {/    if (0) {/'
    altered $U set "a lift that waits is forgotten" 's/^    if (held) pointer_release_ring();//'
    altered $U windows "the port is not given back" 's/^    twport_release(&port, &io);//'
    altered $U "windows stacks" "a program over the vector refuses" 's/^    if (!srb->old || .*/    if (*vector(irq) != srb->old \&\& srb->old) return 1; else {/'
    altered $U fit "the fit's scale" 's/^    v = (v + 1024) >> 11;/    v = (v + 2048) >> 12;/'
    altered $U fit "the check is not looked at" 's/lap_fit_check(fit_name, record) !=/0 \&\& 1 !=/'
    altered $U fit "an odd count is read" 's/(\*settings_seq & 1) || //'
    altered $U fit "the keyboard's settings hold a drag" 's/^    if (was != fitted || (fitted \&\& k < 6)) hold = held;/    hold = held;/'
    altered $U read "no lease" 's/tick - beat_tick < LAP_LEASE_TICKS/1/'
    altered $U read "the finger from before is a sample" 's/^    hold = raw_down;//'
    altered $U "press lost" "a waiting press stays" 's/^    pending = held;  .*/    pending = pending || held; next.down = 1;/'
    altered $P "refused 6" "the interrupt is not proven" 's/^    if (!i || !io->line_fired(io->ctx)) {/    if (0) {/'
    altered $U "refused 10" "a port of the PC's own is taken" 's/table\[i\] < 0x100 || //'
    altered $U "refused 11" "a port past the top is taken" 's/ || table\[i\] > 0xFFF8//'
    altered $U route "the press goes to a reader that saw no move" 's/placed_route != pointer_route()/0/'
    altered $P "refused 2" "an open line is taken" 's/^        !io->line_free(io->ctx, s->irq)) /        0) /'
else
    echo "FAIL serial build"; failed=1
fi

if cc -m32 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unknown-pragmas -fno-builtin -D__cdecl= -D__watcall= \
    -Isrc/builtin/dos -I"$PLATFORMDIR/src/common/winusb9x" -I"$PLATFORMDIR/src/host/9x/core" -I"$PLATFORMDIR/include" \
    -I"$WINHID/src/include" $T/ringread.c src/builtin/dos/rdculapg.c src/builtin/dos/rdculapy.c "$PLATFORMDIR/src/host/9x/core/evring.c" -o "$OUT/ringread"; then
    if "$OUT/ringread"; then echo "PASS ringread"; else echo "FAIL ringread"; failed=1; fi
else
    echo "FAIL ringread build"; failed=1
fi

# The module's side of the keys, alone: what else rdculapic.c names is left out by the linker.
modkeys() {     # name, folder of rdculapic.c
    cc -m32 -w -O1 -ffunction-sections -fdata-sections -Wl,--gc-sections -fno-builtin -no-pie -fno-pie \
        -DPKG_HID -DWIN9X -DRDCH_DOS_MODULE -DHID_I2C_MODULE_KBD -D__cdecl= -D__watcall= -I"$2" -Isrc/builtin/dos/mod \
        -I"$WINHID/src/dos/core" -I"$WINHID/src/core/calib" -I"$WINHID/src/core/store" -I"$WINHID/src/include" \
        -I"$WINHID/src/vxd" -I"$WINHID/src/core/hid" -I"$WINHID/src/core/touch/host" \
        -I"$PLATFORMDIR/src/common/winusb9x" -I"$PLATFORMDIR/include" -I"$PLATFORMDIR/src/host/9x/core" \
        -I"$PLATFORMDIR/src/i2c/i2chid" $T/modkeys.c -o "$OUT/$1"
}
altmod() {      # name, sed expression
    mkdir -p "$OUT/$1.src"
    sed "$2" src/builtin/dos/mod/rdculapic.c > "$OUT/$1.src/rdculapic.c"
    if cmp -s src/builtin/dos/mod/rdculapic.c "$OUT/$1.src/rdculapic.c"; then echo "FAIL modkeys: $1 changes nothing"; failed=1; return; fi
    if ! modkeys "$1" "$OUT/$1.src"; then echo "FAIL modkeys: $1 build"; failed=1; return; fi
    if "$OUT/$1" > /dev/null 2>&1; then echo "FAIL modkeys: $1 passes"; failed=1; else echo "altered copy fails: $1"; fi
}
if modkeys modkeys src/builtin/dos/mod && "$OUT/modkeys"; then echo "PASS modkeys"; else echo "FAIL modkeys"; failed=1; fi
altmod pause-split 's/if (sc\[0\] == 0xE1) {/if (0) {/'
altmod grey-plain 's/flags = WIN_RING_KEY_EXTENDED;/;/'
altmod lights-mixed 's/(f >> 1 \& 3) | (f \& 1) << 2/f/'
altmod rate-bits 's/kept\[6\] >> 3/kept[6] >> 2/'
altmod delay-bits 's/kept\[6\] >> 1 \& 3U/kept[6] \& 3U/'
altmod always-wanted 's/return kept \&\& (kept\[6\] \& 1);/return kept != 0;/'

# The keys (keys.c), then altered copies of the sources, each of which has to fail.
keys() {        # name, folder of rdculapy.c and rdculapg.c
    cc -m32 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unknown-pragmas -fno-builtin -D__cdecl= -D__watcall= \
        -I"$2" -Isrc/builtin/dos -I"$WINHID/src/include" -I"$PLATFORMDIR/src/common/winusb9x" \
        -I"$PLATFORMDIR/src/host/9x/core" -I"$PLATFORMDIR/include" \
        $T/keys.c "$2/rdculapy.c" "$2/rdculapg.c" "$PLATFORMDIR/src/host/9x/core/evring.c" -o "$OUT/$1"
}
alter() {       # name, file, sed expression
    mkdir -p "$OUT/$1.src"
    cp src/builtin/dos/rdculapy.c src/builtin/dos/rdculapg.c "$OUT/$1.src/"
    sed "$3" "src/builtin/dos/$2" > "$OUT/$1.src/$2"
    if cmp -s "src/builtin/dos/$2" "$OUT/$1.src/$2"; then echo "FAIL keys: $1 changes nothing"; failed=1; return; fi
    if ! keys "$1" "$OUT/$1.src"; then echo "FAIL keys: $1 build"; failed=1; return; fi
    if "$OUT/$1" > /dev/null 2>&1; then echo "FAIL keys: $1 passes"; failed=1; else echo "altered copy fails: $1"; fi
}
if keys keys src/builtin/dos && "$OUT/keys"; then echo "PASS keys"; else echo "FAIL keys"; failed=1; fi
alter no-room rdculapy.c 's/if (!wanted || kq_waiting() + (n/if (!wanted || 0 * kq_waiting() + (n/'
alter release-dropped rdculapy.c 's/if (bit(down, n)) send(n, 1);/if (bit(down, n) \&\& kq_waiting() < 12) send(n, 1);/'
alter release-unasked rdculapy.c 's/if (bit(down, n)) send(n, 1);/send(n, 1);/'
alter one-double rdculapy.c 's/++doubles >= 2/++doubles >= 1/'
alter double-kept rdculapy.c 's/if (!ours\[i\].met) doubles = 0;/;/'
alter far-apart rdculapy.c 's/#define KY_NEAR 250 /#define KY_NEAR 2500 /'
alter repeat-counts rdculapy.c 's/if (bit(foreign_down, code)) return;/;/'
alter held-at-let-go rdculapy.c '/^static void let_go/,/^}/s/    keys_up();/    ;/'
alter still-typing rdculapy.c 's/if (gone \&\& !kq_waiting()) state->on = KY_OFF;/if (gone \&\& !kq_waiting()) state->on = KY_ON;/'
alter pause-counted rdculapy.c 's/if (c == 0xE1) { foreign_skip = 2;/if (c == 0xE1) { foreign_skip = 0;/'
alter seq-odd rdculapy.c '0,/    ++peer->settings_seq;/s//    ;/'
alter nokbc rdculapy.c 's/    if (nokbc) {/    if (0) {/'
alter no-port rdculapy.c 's/if (inb(0x64) != 0xFF) break;/break;/'
alter refused-taken rdculapy.c 's/^            wanted = 0;/            ;/'
alter wrapped rdculapy.c 's/        typematics_seen = block->typematics;/        typematics_seen = block->typematics ? block->typematics : 1;/'
alter mods-kept rdculapy.c 's/if (!kq_waiting()) block->mods = mods_down();/;/'
alter mods-early rdculapy.c 's/if (!kq_waiting()) block->mods = mods_down();/block->mods = mods_down();/'
alter keys-wait rdculapg.c '0,/^        take_keys();/s//        ;/'
alter half-full rdculapg.c 's/% count > count \/ 2)/% count > count)/'
alter lost-kept rdculapg.c 's/else if (entry.kind == WIN_RING_RESYNC \&\& (entry.flags \& WIN_RING_ALL_KEYS_UP)) keys_up();/;/'
alter resume-kept rdculapg.c '/^static void release_all/,/^}/s/    keys_up();/    ;/'
if NASM=$(command -v nasm); then
    python3 -B $T/serisr.py --nasm "$NASM" --work "$OUT/serisr" || failed=1
fi
exit $failed
