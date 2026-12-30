/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The run of RDCULAPC.EXE (design record 0062, sections 5 and 6). The driver gives raw
   positions while the beat goes on; the fit is rdc-winhid's rdch_cal_fit_affine. */
#define LAP_NAMES
#include "rdculapc.h"
#include "rdchcrc.h"
#include "../rdculaps.h"
#define same lap_same_name

#define REST_TICKS      9       /* half a second on the mark */
#define SETTLE_TICKS    2       /* the first moments of a touch are not counted */
#define ALONE_TICKS     1092    /* a minute without a touch */
#define SLIP            1600    /* further than this from where it began: the rest begins anew */
#define CLOSE           3277    /* the fifth mark: a twentieth of the screen */
#define MARKS           4

static const struct cal_io *io;
static unsigned char beat;
static unsigned long beat_at, touched_at;

enum { STEP_OK, STEP_STOP, STEP_ALONE, STEP_GONE };

struct sample {
    unsigned short x, y;
    unsigned char flags, count;
};

static unsigned sample_at(unsigned ask)
{
    return ask == LAP_ASK_SERIAL ? LAP_SERIAL + LAP_SER_SAMPLE : LAP_SAMPLE;
}

/* The newest sample; the driver may write one meanwhile. */
static struct sample sample(unsigned at)
{
    struct sample s;

    do {
        s.count = io->get(at + LAP_S_COUNT);
        s.x = (unsigned short)(io->get(at + LAP_S_X) | (unsigned)io->get(at + LAP_S_X + 1) << 8);
        s.y = (unsigned short)(io->get(at + LAP_S_Y) | (unsigned)io->get(at + LAP_S_Y + 1) << 8);
        s.flags = io->get(at + LAP_S_FLAGS);
    } while (s.count != io->get(at + LAP_S_COUNT));
    return s;
}

static void read_from(unsigned ask)
{
    io->put(LAP_BEAT, ++beat);
    io->put(LAP_ASK, (unsigned char)ask);
    beat_at = io->ticks();
}

/* One round of waiting: the beat, the keyboard, the minute. */
static int turn(void)
{
    unsigned long now;
    int key;

    io->idle();
    now = io->ticks();
    if (now - beat_at >= SETTLE_TICKS) {
        io->put(LAP_BEAT, ++beat);
        beat_at = now;
    }
    while ((key = io->key()) != 0)
        if (key == 27 || key == 3) return STEP_STOP;
    return now - touched_at >= ALONE_TICKS ? STEP_ALONE : STEP_OK;
}

/* The names of the screens that are there; nonzero for each. */
static unsigned screens(unsigned char names[LAP_SCREENS + 1][LAP_NAME_SIZE])
{
    unsigned i, k, n = 0;
    unsigned char seq;

    do {
        seq = io->get(LAP_SEEN_SEQ);
        for (i = 0; i < LAP_SCREENS; ++i)
            for (k = 0; k < LAP_NAME_SIZE; ++k)
                names[i][k] = io->get(LAP_SEEN + i * LAP_NAME_SIZE + k);
    } while ((seq & 1) || seq != io->get(LAP_SEEN_SEQ));
    for (k = 0; k < LAP_NAME_SIZE; ++k) names[i][k] = io->get(LAP_SERIAL + LAP_SER_NAME + k);
    for (i = 0; i <= LAP_SCREENS; ++i) n += names[i][0] != 0;
    return n;
}

static int still_there(const unsigned char *name)
{
    unsigned char names[LAP_SCREENS + 1][LAP_NAME_SIZE];
    unsigned i;

    screens(names);
    for (i = 0; i <= LAP_SCREENS; ++i)
        if (same(names[i], name)) return 1;
    return 0;
}

/* Nobody touches it: a touch that is still there from before has to end first. */
static int lifted(unsigned at)
{
    int step = STEP_OK;

    touched_at = io->ticks();           /* a minute for the finger to go, too */
    while (sample(at).flags & LAP_S_DOWN)
        if ((step = turn()) != STEP_OK) return step;
    touched_at = io->ticks();
    return step;
}

/* One finger rests: the mean of its samples. */
static int rest(unsigned at, const unsigned char *name, struct rdch_cal_point *out)
{
    unsigned long began = 0, sx = 0, sy = 0, n = 0;
    unsigned short x = 0, y = 0;
    unsigned char count;
    int step, down = 0;
    struct sample s = sample(at);

    count = s.count;
    for (;;) {
        if ((step = turn()) != STEP_OK) return step;
        if (!still_there(name)) return STEP_GONE;
        s = sample(at);
        if (s.count != count) {
            count = s.count;
            if (s.flags & LAP_S_DOWN) touched_at = io->ticks();
            if ((s.flags & (LAP_S_DOWN | LAP_S_MORE)) != LAP_S_DOWN) {
                down = 0;
                continue;
            }
            if (!down || s.x - (long)x > SLIP || (long)x - s.x > SLIP ||
                s.y - (long)y > SLIP || (long)y - s.y > SLIP) {
                down = 1;
                began = io->ticks();
                x = s.x;
                y = s.y;
                sx = sy = n = 0;
            }
            if (io->ticks() - began >= SETTLE_TICKS) {
                sx += s.x;
                sy += s.y;
                ++n;
            }
        }
        if (!down || io->ticks() - began < REST_TICKS) continue;
        /* a screen that tells changes alone may have told one place */
        out->x = n ? (rdch_u16)(sx / n) : s.x;
        out->y = n ? (rdch_u16)(sy / n) : s.y;
        return STEP_OK;
    }
}

static struct rdch_cal_point place(unsigned col, unsigned row)
{
    struct rdch_cal_point p;
    p.x = (rdch_u16)((2UL * col + 1) * 65535UL / (2UL * io->cols));
    p.y = (rdch_u16)((2UL * row + 1) * 65535UL / (2UL * io->rows));
    return p;
}

static void middle(unsigned row, const char *text)
{
    unsigned n = 0;
    while (text[n]) ++n;
    io->text(row, (io->cols - n) / 2, text);
}

static int distant(rdch_u16 a, rdch_u16 b)
{
    return (a > b ? a - b : b - a) > CLOSE;
}

/* The five marks. A round that does not fit begins again. */
static int measure(unsigned at, const unsigned char *name, struct rdch_cal_record *record)
{
    struct rdch_cal_point source[MARKS], target[MARKS], got, mapped, mid;
    unsigned dx = io->cols / 10, dy = io->rows / 10, i, retry, again = 0;
    int step;

    for (;;) {
        for (i = 0; i <= MARKS; ++i) {
            unsigned col = i == MARKS ? io->cols / 2 : i & 1 ? io->cols - 1 - dx : dx;
            unsigned row = i == MARKS ? io->rows / 2 : i & 2 ? io->rows - 1 - dy : dy;

            io->clear();
            if (again) middle(io->rows / 2 - 4, "The touches did not match the marks. Once more, please.");
            middle(io->rows / 2 - 2, "Touch the cross with one finger and hold it until the cross moves.");
            middle(io->rows / 2 + 3, "Esc stops. The old calibration then stays.");
            io->text(row - 1, col, "|");
            io->text(row, col - 1, "-+-");
            io->text(row + 1, col, "|");
            if ((step = lifted(at)) != STEP_OK) return step;
            if ((step = rest(at, name, &got)) != STEP_OK) return step;
            if (i < MARKS) {
                source[i] = got;
                target[i] = place(col, row);
            }
        }
        again = 1;
        for (i = 0; i < sizeof(*record); ++i) ((unsigned char *)record)[i] = 0;
        if (rdch_cal_fit_affine(record, source, target, io->cols, io->rows, &retry) != RDCH_CAL_FIT_OK)
            continue;
        record->revision = 1;
        rdch_cal_apply_affine(record->q, got, &mapped);
        mid = place(io->cols / 2, io->rows / 2);
        if (!distant(mapped.x, mid.x) && !distant(mapped.y, mid.y)) return STEP_OK;
    }
}

static char *hex(char *p, const unsigned char *b, unsigned n)
{
    static const char digits[] = "0123456789ABCDEF";
    while (n--) {
        *p++ = digits[*b >> 4];
        *p++ = digits[*b++ & 15];
    }
    return p;
}

static char *append(char *p, const char *text)
{
    while (*text) *p++ = *text++;
    return p;
}

#define INI "RDCULAP.INI"
#define NEW "RDCULAP.NEW"

/* At every moment one whole file is there, by one of the two names RDCULAP.SYS reads. */
static int save(const char *text, unsigned length)
{
    /* a save that was cut short: its file is the only one */
    if (!io->exists(INI) && io->exists(NEW) && !io->rename(NEW, INI)) return 0;
    if (!io->write(NEW, text, length)) {
        io->erase(NEW);
        return 0;
    }
    if (io->exists(INI) && !io->erase(INI)) {
        io->erase(NEW);
        return 0;
    }
    (void)io->rename(NEW, INI);         /* where that fails, it is read by its first name */
    return 1;
}

/* The fits as they will be go to the file first, then into force. record: NULL takes it away. */
static int keep(const unsigned char *name, const struct rdch_cal_record *record)
{
    static unsigned char names[LAP_SCREENS * LAP_NAME_SIZE], records[LAP_SCREENS * RDCH_CAL_BYTES];
    static char file[CAL_FILE_MAX];
    unsigned i, k, at = LAP_SCREENS;
    char *p = file;

    io->read_fits(names, records);
    for (i = 0; i < LAP_SCREENS; ++i)
        if (same(names + i * LAP_NAME_SIZE, name)) {    /* once, whatever the file had */
            if (at == LAP_SCREENS) at = i;
            names[i * LAP_NAME_SIZE] = 0;
        }
    if (record) {
        for (i = 0; at == LAP_SCREENS && i < LAP_SCREENS; ++i)
            if (!names[i * LAP_NAME_SIZE]) at = i;
        for (i = 0; at == LAP_SCREENS && i < LAP_SCREENS; ++i)
            if (!still_there(names + i * LAP_NAME_SIZE)) at = i;
        if (at == LAP_SCREENS) at = 0;
        for (k = 0; k < LAP_NAME_SIZE; ++k) names[at * LAP_NAME_SIZE + k] = name[k];
        if (!rdch_cal_encode(records + at * RDCH_CAL_BYTES, RDCH_CAL_BYTES, record)) return 0;
        k = lap_fit_check(names + at * LAP_NAME_SIZE, records + at * RDCH_CAL_BYTES);
        names[at * LAP_NAME_SIZE + LAP_NAME_CHECK] = (unsigned char)k;
        names[at * LAP_NAME_SIZE + LAP_NAME_CHECK + 1] = (unsigned char)(k >> 8);
    }
    p = append(p, "; Touch screens calibrated by RDCULAPC.EXE\r\n[RDCULAP]\r\n");
    for (i = 0; i < LAP_SCREENS; ++i) {
        if (!names[i * LAP_NAME_SIZE]) {
            for (k = 0; k < LAP_NAME_SIZE; ++k) names[i * LAP_NAME_SIZE + k] = 0;
            for (k = 0; k < RDCH_CAL_BYTES; ++k) records[i * RDCH_CAL_BYTES + k] = 0;
            continue;
        }
        p = append(p, "Fit=");
        p = hex(p, names + i * LAP_NAME_SIZE, LAP_NAME_SIZE);
        *p++ = ',';
        p = hex(p, records + i * RDCH_CAL_BYTES, RDCH_CAL_BYTES);
        p = append(p, "\r\n");
    }
    if (!save(file, (unsigned)(p - file))) return 0;
    io->fits(names, records);
    return 1;
}

static int has_fit(const unsigned char *name)
{
    static unsigned char names[LAP_SCREENS * LAP_NAME_SIZE], records[LAP_SCREENS * RDCH_CAL_BYTES];
    unsigned i;

    io->read_fits(names, records);
    for (i = 0; i < LAP_SCREENS; ++i)
        if (same(names + i * LAP_NAME_SIZE, name)) return 1;
    return 0;
}

/* Which screen: the only one, or the one that is touched. ask: what to read from then on. */
static int choose(unsigned char names[LAP_SCREENS + 1][LAP_NAME_SIZE], unsigned count, unsigned *ask)
{
    unsigned char first, serial;
    struct sample s;
    int step;

    if (count == 1) {
        for (*ask = 1; !names[*ask - 1][0]; ++*ask) {}
        return STEP_OK;
    }
    read_from(LAP_ASK_ANY);
    first = sample(LAP_SAMPLE).count;
    serial = sample(LAP_SERIAL + LAP_SER_SAMPLE).count;
    io->clear();
    middle(io->rows / 2, "Touch the screen you want to calibrate. Esc stops.");
    for (;;) {
        if ((step = turn()) != STEP_OK) return step;
        s = sample(LAP_SAMPLE);
        *ask = s.flags >> LAP_S_SCREEN & 7;
        if (s.count != first && (s.flags & LAP_S_DOWN) && *ask && *ask <= LAP_SCREENS) break;
        first = s.count;
        s = sample(LAP_SERIAL + LAP_SER_SAMPLE);
        *ask = LAP_ASK_SERIAL;
        if (s.count != serial && (s.flags & LAP_S_DOWN)) break;
        serial = s.count;
    }
    touched_at = io->ticks();
    return names[*ask - 1][0] ? STEP_OK : STEP_GONE;
}

int cal_run(const struct cal_io *machine, int reset)
{
    static unsigned char names[LAP_SCREENS + 1][LAP_NAME_SIZE];
    struct rdch_cal_record record;
    unsigned count, ask = 0;
    int step;

    io = machine;
    beat = io->get(LAP_BEAT);
    touched_at = io->ticks();
    io->put(LAP_SAMPLE + LAP_S_FLAGS, 0);       /* what an earlier run left */
    io->put(LAP_SERIAL + LAP_SER_SAMPLE + LAP_S_FLAGS, 0);
    count = screens(names);
    if (!count) {
        io->say("RDCULAPC: no touch screen was found.");
        return CAL_NONE;
    }
    step = choose(names, count, &ask);
    if (step == STEP_OK && !reset) {
        read_from(ask);
        step = measure(sample_at(ask), names[ask - 1], &record);
    }
    io->put(LAP_ASK, 0);
    io->clear();
    switch (step) {
    case STEP_STOP:
        io->say("RDCULAPC: stopped. Nothing was changed.");
        return CAL_STOPPED;
    case STEP_ALONE:
        io->say("RDCULAPC: the screen was not touched for a minute. Nothing was changed.");
        return CAL_STOPPED;
    case STEP_GONE:
        io->say("RDCULAPC: the touch screen does not answer any more. Nothing was changed.");
        return CAL_FAILED;
    }
    if (reset && !has_fit(names[ask - 1])) {
        io->say("RDCULAPC: this touch screen has no calibration.");
        return CAL_NONE;
    }
    if (!keep(names[ask - 1], reset ? 0 : &record)) {
        io->say("RDCULAPC: RDCULAP.INI could not be written. Nothing was changed.");
        return CAL_FAILED;
    }
    io->say(reset ? "RDCULAPC: the calibration is removed." : "RDCULAPC: the calibration is saved.");
    return CAL_OK;
}
