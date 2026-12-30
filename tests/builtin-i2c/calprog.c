/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The run of RDCULAPC.EXE (src/builtin/dos/calib/rdculapc.c, design record 0062, section 6) on
   a model of the peer block, the clock, the keyboard and a person at a panel. */
#define LAP_NAMES
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdculapc.h"
#include "rdchcrc.h"
#include "../../src/builtin/dos/rdculaps.h"

static unsigned char payload[510], records[256], filed[CAL_FILE_MAX];
static unsigned long tick, limit = 60000;
static unsigned filed_length, saves, stored, cleared, beats_late;
static int save_works = 1, key_at = -1, key_code = 27;
static char said[200], page[25][81];
static unsigned char last_beat;
static unsigned long last_beat_tick;

/* the panel: raw = ax * x + ay * y + a0, in 1/4096 */
static long raw[6] = { 4096, 0, 0, 0, 4096, 0 };
/* the person: 0 follows the marks, 1 never touches, 2 leaves the finger down for good, 3 touches
   the same place each time, 4 slips once on each mark, 5 uses two fingers, 6 misses the last,
   7 follows the marks for one round, then never again */
static int person;
static unsigned slot = 1;               /* the screen that is touched */
static unsigned touch_time, mark_seen, marks;
static int mark_x, mark_y, finger;

static unsigned char get(unsigned at) { return payload[at]; }
static void put(unsigned at, unsigned char v)
{
    if (at == LAP_BEAT && v != last_beat) {
        last_beat = v;
        last_beat_tick = tick;
    }
    payload[at] = v;
}
static void fits(const unsigned char *n, const unsigned char *r)
{
    ++stored;
    memcpy(payload + LAP_FIT_NAMES, n, 48);
    memcpy(records, r, 256);
}
static void read_fits(unsigned char *n, unsigned char *r)
{
    memcpy(n, payload + LAP_FIT_NAMES, 48);
    memcpy(r, records, 256);
}
static unsigned long ticks(void) { return tick; }
static int key(void)
{
    if (key_at >= 0 && tick >= (unsigned long)key_at) { key_at = -1; return key_code; }
    return 0;
}
static unsigned short at_panel(int which, long x, long y)
{
    long v = raw[which * 3] * (x >> 4) + raw[which * 3 + 1] * (y >> 4);
    v = (v >> 8) + raw[which * 3 + 2];
    return (unsigned short)(v < 0 ? 0 : v > 65535 ? 65535 : v);
}
static void give(long x, long y, unsigned flags)
{
    unsigned at = slot == 5 ? LAP_SERIAL + LAP_SER_SAMPLE : LAP_SAMPLE;
    unsigned short rx = at_panel(0, x, y), ry = at_panel(1, x, y);
    if (payload[LAP_ASK] != LAP_ASK_ANY && payload[LAP_ASK] != slot) return;
    payload[at] = (unsigned char)rx; payload[at + 1] = (unsigned char)(rx >> 8);
    payload[at + 2] = (unsigned char)ry; payload[at + 3] = (unsigned char)(ry >> 8);
    payload[at + 4] = (unsigned char)(flags | slot << LAP_S_SCREEN);
    ++payload[at + 5];
    finger = flags & LAP_S_DOWN;
}
static void idle(void)
{
    long x, y;

    if (++tick > limit) { printf("the program does not end\n"); exit(3); }
    if (!payload[LAP_ASK]) return;
    if (tick - last_beat_tick > 18) ++beats_late;
    ++touch_time;
    if (payload[LAP_ASK] == LAP_ASK_ANY) {              /* "touch the screen" */
        if (person == 1) return;
        if (touch_time == 20) give(20000, 20000, LAP_S_DOWN);
        return;
    }
    if (finger && person != 2 && touch_time == 5) { give(x = 20000, 20000, 0); return; }
    if (!mark_seen || person == 1) return;
    if (person == 7 && marks > 5) return;
    x = (2L * mark_x + 1) * 65535 / 160;
    y = (2L * mark_y + 1) * 65535 / 50;
    if (person == 3) x = y = 30000 + marks % 5 * 50;
    if (person == 6 && marks % 5 == 0) x += 6000;
    if (person == 4 && touch_time < 16) x += 5000;
    if (touch_time >= 10 && (touch_time < 34 || person == 2) && (person != 2 || touch_time == 10))
        give(x + touch_time % 3 * 40, y, LAP_S_DOWN | (person == 5 ? LAP_S_MORE : 0));
    if (touch_time == 34 && person != 2) give(x, y, 0);
}
static void clear(void) { memset(page, 0, sizeof(page)); ++cleared; mark_seen = 0; }
static void text(unsigned row, unsigned col, const char *s)
{
    assert(row < 25 && col + strlen(s) <= 80);
    if (!strcmp(s, "-+-")) {
        mark_seen = 1; mark_x = (int)col + 1; mark_y = (int)row; touch_time = 0; ++marks;
    }
    memcpy(page[row] + col, s, strlen(s));
}
static void say(const char *s) { assert(!payload[LAP_ASK]); strcpy(said, s); }
/* The folder: RDCULAP.INI and RDCULAP.NEW, each with a length, 0 for none. After every step one of
   them is whole, or neither was there at the start. */
static char files[2][CAL_FILE_MAX];
static unsigned lengths[2], had_one;
static int fails;                       /* 1 write, 2 erase, 3 the rename to INI, 4 all from the write on */
static unsigned which(const char *n) { assert(!strcmp(n, "RDCULAP.INI") || !strcmp(n, "RDCULAP.NEW")); return n[8] == 'N'; }
static int is_whole(unsigned i) { return lengths[i] && !strncmp(files[i], "; Touch", 7) && files[i][lengths[i] - 1] == '\n'; }
static void one_is_whole(void) { if (had_one) assert(lengths[0] ? is_whole(0) : is_whole(1)); }
static int write_file(const char *n, const char *s, unsigned length)
{
    unsigned i = which(n);
    ++saves;
    assert(!stored && length <= CAL_FILE_MAX && i == 1);
    lengths[i] = 0;
    one_is_whole();
    memcpy(files[i], s, length);
    lengths[i] = fails == 1 || !save_works ? length / 2 : length;
    one_is_whole();
    return lengths[i] == length;
}
static int exists(const char *n) { return lengths[which(n)] != 0; }
static int erase(const char *n)
{
    if (fails == 2 && !which(n)) return 0;
    lengths[which(n)] = 0;
    one_is_whole();
    return 1;
}
static int rename_file(const char *a, const char *b)
{
    unsigned i = which(a), j = which(b);
    if (fails == 3 || lengths[j] || !lengths[i]) return 0;
    memcpy(files[j], files[i], lengths[j] = lengths[i]);
    lengths[i] = 0;
    one_is_whole();
    return 1;
}
static const struct cal_io io = { 80, 25, get, put, fits, read_fits, ticks, key, idle, clear, text, say, write_file, exists, erase, rename_file };

static void name(unsigned at, unsigned char id)
{
    memset(payload + at, 0, 12);
    if (!id) return;
    payload[at] = 1; payload[at + 1] = 0x2C; payload[at + 2] = id;
}
static void seen(unsigned i, unsigned char id) { name(LAP_SEEN + i * 12, id); }
static void old_fit(unsigned i, unsigned char id)
{
    struct rdch_cal_record r = {0};
    r.mode = 2; r.points = 4; r.q[0] = 16384 - i; r.q[4] = 16384; r.revision = 1;
    name(LAP_FIT_NAMES + i * 12, id);
    assert(rdch_cal_encode(records + i * 64, 64, &r));
}
/* The fit of place i maps the panel's fault away. */
static void maps(unsigned i, unsigned char id)
{
    static const long places[][2] = { {8000, 8000}, {60000, 8000}, {8000, 60000}, {33000, 41000} };
    struct rdch_cal_record r;
    struct rdch_cal_point in, out;
    unsigned k;

    assert(payload[LAP_FIT_NAMES + i * 12 + 2] == id && payload[LAP_FIT_NAMES + i * 12] == 1);
    assert(rdch_cal_decode(&r, records + i * 64, 64, 1) == RDCH_SEAL_VALID && r.mode == 2);
    assert(lap_fit_check(payload + LAP_FIT_NAMES + i * 12, records + i * 64) ==
           (payload[LAP_FIT_NAMES + i * 12 + 6] | (unsigned)payload[LAP_FIT_NAMES + i * 12 + 7] << 8));
    for (k = 0; k < 4; ++k) {
        in.x = at_panel(0, places[k][0], places[k][1]);
        in.y = at_panel(1, places[k][0], places[k][1]);
        rdch_cal_apply_affine(r.q, in, &out);
        assert(labs(out.x - places[k][0]) < 400 && labs(out.y - places[k][1]) < 400);
    }
}
/* The file holds what is in force, as RDCULAP.SYS reads it. */
static void file_is(unsigned fits_there)
{
    unsigned lines = 0, i, k;
    char *p = (char *)filed;

    i = !lengths[0];                    /* as RDCULAP.SYS looks */
    memcpy(filed, files[i], filed_length = lengths[i]);

    filed[filed_length] = 0;
    for (p = strstr(p, "Fit="); p; p = strstr(p, "Fit=")) {
        ++lines;
        assert(p[28] == ',' && !memcmp(p + 157, "\r\n", 2));
        for (i = 0; i < 4; ++i) {
            char want[25];
            for (k = 0; k < 12; ++k) sprintf(want + 2 * k, "%02X", payload[LAP_FIT_NAMES + i * 12 + k]);
            if (!memcmp(want, p + 4, 24)) break;
        }
        assert(i < 4);
        for (k = 0; k < 64; ++k) {
            unsigned v;
            assert(sscanf(p + 29 + 2 * k, "%2X", &v) == 1 && v == records[i * 64 + k]);
        }
        p += 157;
    }
    assert(lines == fits_there);
}
static int run(int reset)
{
    unsigned char was[48], rec[256];
    int result;

    memcpy(was, payload + LAP_FIT_NAMES, 48);
    memcpy(rec, records, 256);
    result = cal_run(&io, reset);
    assert(!payload[LAP_ASK] && !beats_late && said[0]);
    if (result != CAL_OK) assert(!stored && !memcmp(was, payload + LAP_FIT_NAMES, 48) && !memcmp(rec, records, 256));
    else assert(stored == 1 && saves == 1);
    return result;
}

int main(int argc, char **argv)
{
    const char *what = argc > 1 ? argv[1] : "";

    raw[0] = -4096; raw[2] = 65535; raw[4] = 3200; raw[5] = 6000;       /* mirrored, and short */
    payload[LAP_BEAT] = 200;
    if (!strcmp(what, "good")) {
        old_fit(2, 9);
        seen(0, 7);
        assert(run(0) == CAL_OK && marks == 5);
        maps(0, 7);
        assert(payload[LAP_FIT_NAMES + 24 + 2] == 9);
        file_is(2);
    } else if (!strcmp(what, "turned")) {       /* X and Y exchanged */
        raw[0] = 0; raw[1] = 4096; raw[2] = 0; raw[3] = -4096; raw[4] = 0; raw[5] = 65535;
        seen(0, 7); old_fit(1, 7);
        assert(run(0) == CAL_OK);
        maps(1, 7);
        file_is(1);
    } else if (!strcmp(what, "slip")) {
        person = 4;
        seen(0, 7);
        assert(run(0) == CAL_OK);
        maps(0, 7);
    } else if (!strcmp(what, "full")) {         /* the place of a screen that is not there */
        old_fit(0, 7); old_fit(1, 8); old_fit(2, 9); old_fit(3, 10);
        seen(0, 7); seen(1, 8); seen(2, 11); seen(3, 10);
        slot = 3;
        assert(run(0) == CAL_OK);
        maps(2, 11);
        file_is(4);
    } else if (!strcmp(what, "serial")) {
        name(LAP_SERIAL + LAP_SER_NAME, 5);
        payload[LAP_SERIAL + LAP_SER_NAME] = LAP_KIND_SERIAL;
        seen(0, 7);
        slot = 5;
        assert(run(0) == CAL_OK);
        assert(payload[LAP_FIT_NAMES] == LAP_KIND_SERIAL);
    } else if (!strcmp(what, "nonsense")) {     /* refused, over and over; the old one stays */
        person = argc > 2 ? atoi(argv[2]) : 3;
        old_fit(0, 7); seen(0, 7);
        key_at = 2000;
        assert(run(0) == CAL_STOPPED && marks > 5 && !saves);
    } else if (!strcmp(what, "again")) {        /* a finger that is left on it is told once */
        person = 7;
        seen(0, 7);
        raw[0] = 0;                             /* no X at all */
        assert(run(0) == CAL_STOPPED && marks == 6 && strstr(said, "minute"));
    } else if (!strcmp(what, "alone")) {
        person = argc > 2 ? atoi(argv[2]) : 1;
        seen(0, 7);
        if (argc > 3) seen(1, 8);
        assert(run(0) == CAL_STOPPED && strstr(said, "minute") && tick >= 1092 && tick < 1200);
    } else if (!strcmp(what, "two fingers")) {
        person = 5;
        seen(0, 7);
        key_at = 500;
        assert(run(0) == CAL_STOPPED && marks == 1);
    } else if (!strcmp(what, "stop")) {         /* at every moment */
        seen(0, 7); old_fit(0, 7);
        key_at = atoi(argv[2]);
        key_code = argc > 3 ? 3 : 27;
        assert(run(0) == CAL_STOPPED && strstr(said, "stopped") && !saves);
    } else if (!strcmp(what, "unsaved")) {
        seen(0, 7); old_fit(0, 7);
        save_works = 0;
        assert(run(0) == CAL_FAILED && saves == 1);
    } else if (!strcmp(what, "files")) {        /* how: 1 to 3 a step fails, 4 an old save was cut short */
        int how = atoi(argv[2]);
        seen(0, 7); old_fit(0, 7);
        strcpy(files[how == 4], "; Touch old\n");
        lengths[how == 4] = 12;
        had_one = 1;
        fails = how;
        if (how == 1 || how == 2) {
            assert(run(0) == CAL_FAILED && lengths[0] == 12 && !lengths[1]);
        } else {
            assert(run(0) == CAL_OK);
            file_is(1);
            assert(how == 3 ? !lengths[0] : !lengths[1]);
        }
    } else if (!strcmp(what, "reset")) {
        seen(0, 7); old_fit(0, 9); old_fit(3, 7);
        assert(run(1) == CAL_OK && !payload[LAP_FIT_NAMES + 36] && payload[LAP_FIT_NAMES] == 1);
        file_is(1);
    } else if (!strcmp(what, "nothing")) {
        assert(run(0) == CAL_NONE && !cleared);
        said[0] = 0;
        seen(0, 7);
        assert(run(1) == CAL_NONE && strstr(said, "no calibration"));
    } else return 2;
    return 0;
}
