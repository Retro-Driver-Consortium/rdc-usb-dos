/* camttest.c - the DOS camera command with a fake driver, clock and break handler.
   Written new in rdc-usb-dos (record 0036, step C4b). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdcucamt.h"
#include "rdcucall.h"

#define CAP 24576U
#define JPG_SIZE 80000UL
#define VGA_W 640
#define VGA_H 480
#define WIDE_W 4096
#define WIDE_H 4
#define VGA_PIXELS (640UL * 480)

enum stage {
    NONE, DEVS, MODES, START, WAIT, FIRST, LATER, STOP, OPEN, WRITE, SEEK, CLOSE, PUBLISH, BACKED_UP, FINAL_RENAME
};

static unsigned char buf[CAP + 1];
static int checks, fails;
static char logpath[FILENAME_MAX], temp[FILENAME_MAX], reference[FILENAME_MAX];
static char temp_path[FILENAME_MAX], backup[FILENAME_MAX], backup_path[FILENAME_MAX];
static unsigned char vga_frame[VGA_PIXELS * 2], vga_row[WIDE_W * 3];

struct fake {
    int dev_status, start_status, stop_status, busy, fail_piece, empty_piece, short_header;
    int fail_open, fail_write, fail_seek, fail_close, fail_remove, fail_publish, fail_restore, critical_write, critical_publish;
    int critical_move, critical_restore, over_piece, probe_error, path_probes;
    int critical_remove, retry_write, wide, remove_probes;
    unsigned long dev_length, mode_length;
    int type, vga, split_tail, bad_soi, bad_eoi, held;
    int cancel_at, cancelled, active, bad, starts, stops, waits, frames, pieces, modes;
    int opens, writes, closes, removes, published, moved, rollback, stop_result;
    unsigned capacity;
    struct ct_critical_state crit;
    unsigned long jpg_written;
    unsigned long offsets[5];
    FILE *file;
};

static void check(int ok, const char *name)
{
    checks++;
    if (!ok) {
        printf("FAIL %s\n", name);
        fails++;
    }
}

static void event(struct fake *f, int stage)
{
    if (f->cancel_at == stage) f->cancelled = 1;
}

static void put16(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}

static void put32(unsigned char *p, unsigned long v)
{
    put16(p, (unsigned)v);
    put16(p + 2, (unsigned)(v >> 16));
}

static unsigned char pixel(unsigned long pos, unsigned long size)
{
    if (pos == 0 || pos == size - 2) return 0xFF;
    if (pos == 1) return 0xD8;
    if (pos == size - 1) return 0xD9;
    return (unsigned char)(pos % 251);
}

static int request(void *ctx, unsigned fn, unsigned id, unsigned long arg,
                   unsigned char *p, unsigned cap, unsigned long *used)
{
    struct fake *f = ctx;
    unsigned long n, size, i;
    unsigned w = f->wide ? WIDE_W : f->vga ? VGA_W : 2;
    unsigned h = f->wide ? WIDE_H : f->vga ? VGA_H : 2;
    unsigned char *m;
    static const unsigned char yuy2[] = {16, 128, 235, 128, 235, 128, 16, 128};
    static const unsigned char nv12[] = {16, 235, 235, 16, 128, 128};

    *used = 0;
    switch (fn) {
    case RDCU_FN_CAM_DEVS:
        event(f, DEVS);
        if (f->dev_status) return f->dev_status;
        *used = 3 * RDCU_CAMDEV_BYTES;
        memset(p, 0, (size_t)*used);
        p[RDCU_CAMDEV_ID] = 2;
        p[RDCU_CAMDEV_GONE] = 1;
        strcpy((char *)p + RDCU_CAMDEV_NAME, "Unplugged");
        p += RDCU_CAMDEV_BYTES;
        p[RDCU_CAMDEV_ID] = 7;
        p[RDCU_CAMDEV_NMODES] = 3;
        strcpy((char *)p + RDCU_CAMDEV_NAME, "Desk");
        p += RDCU_CAMDEV_BYTES;
        p[RDCU_CAMDEV_ID] = 9;
        p[RDCU_CAMDEV_NMODES] = 1;
        memset(p + RDCU_CAMDEV_NAME, 'Z', 64);
        if (f->dev_length) *used = f->dev_length;
        return RDCU_E_OK;
    case RDCU_FN_CAM_MODES:
        if ((f->modes == 0 && id != 7) || (f->modes == 1 && id != 9)) f->bad++;
        f->modes++;
        event(f, MODES);
        *used = (id == 7 ? 3 : 1) * RDCU_CAMMODE_BYTES;
        memset(p, 0, (size_t)*used);
        for (i = 0; i < *used / RDCU_CAMMODE_BYTES; i++) {
            m = p + i * RDCU_CAMMODE_BYTES;
            m[RDCU_CAMMODE_TYPE] = i == 0 ? RDCU_CAM_MJPEG : i == 1 ? RDCU_CAM_YUY2 : RDCU_CAM_NV12;
            put16(m + RDCU_CAMMODE_W, 320);
            put16(m + RDCU_CAMMODE_H, 240);
            put32(m + RDCU_CAMMODE_MAXSIZE, i == 0 ? 70000UL : i == 1 ? 153600UL : 0UL);
        }
        if (f->mode_length) *used = f->mode_length;
        return RDCU_E_OK;
    case RDCU_FN_CAM_START:
        if (id != 7 || arg != 1 || p || cap || f->active) f->bad++;
        f->starts++;
        event(f, START);
        if (f->start_status) return f->start_status;
        f->active = 1;
        return RDCU_E_OK;
    case RDCU_FN_CAM_STOP:
        if (id != 7 || arg || p || cap || !f->active) f->bad++;
        f->stops++;
        if (f->stop_status == RDCU_E_OK) f->active = f->held = 0;
        event(f, STOP);
        return f->stop_status;
    case RDCU_FN_CAM_FRAME:
        if (id != 7 || !f->active || cap > CAP || (arg && !f->held)) {
            f->bad++;
            return RDCU_E_IO;
        }
        if (f->type == RDCU_CAM_MJPEG && arg != f->jpg_written) f->bad++;
        f->frames++;
        if (f->frames <= f->busy) {
            if (arg) f->bad++;
            return RDCU_E_BUSY;
        }
        if (f->pieces < 5) f->offsets[f->pieces] = arg;
        f->pieces++;
        event(f, arg ? LATER : FIRST);
        if (f->pieces == f->fail_piece) return RDCU_E_IO;
        if (f->pieces == f->empty_piece) return RDCU_E_OK;
        size = f->type == RDCU_CAM_MJPEG ? JPG_SIZE : f->type == RDCU_CAM_YUY2 ? 8 : 6;
        if (f->wide || f->vga) size = (unsigned long)w * h * (f->type == RDCU_CAM_YUY2 ? 4 : 3) / 2;
        if (arg >= size) return RDCU_E_IO;
        if (!arg) {
            memset(p, 0, RDCU_FRAME_BYTES);
            put32(p + RDCU_FRAME_SIZE, size);
            put16(p + RDCU_FRAME_W, w);
            put16(p + RDCU_FRAME_H, h);
            f->held = 1;
            p[RDCU_FRAME_TYPE] = (unsigned char)f->type;
            *used = RDCU_FRAME_BYTES;
            if (f->short_header) { --*used; return RDCU_E_OK; }
        }
        n = size - arg;
        if (n > cap - *used) n = cap - *used;
        if (f->vga && n > 1021) n = 1021;
        if (f->split_tail && n > 1 && arg + n == size) n--;
        if (arg + n == size) f->held = 0;
        for (i = 0; i < n; i++)
            p[*used + i] = f->wide || f->vga ? vga_frame[arg + i]
                         : f->type == RDCU_CAM_MJPEG ? pixel(arg + i, size)
                         : f->type == RDCU_CAM_YUY2 ? yuy2[arg + i] : nv12[arg + i];
        if (!arg && f->bad_soi) p[*used] = 0;
        if (arg + n == size && f->bad_eoi) p[*used + n - 1] = 0;
        *used += n;
        if (f->pieces == f->over_piece) *used = cap + 1UL;
        return RDCU_E_OK;
    }
    f->bad++;
    return RDCU_E_BADFN;
}

static void wait_tick(void *ctx)
{
    struct fake *f = ctx;
    f->waits++;
    event(f, WAIT);
}

static int interrupted(void *ctx)
{
    struct fake *f = ctx;
    return f->cancelled ? CT_CANCEL : f->crit.failed ? CT_FILE : 0;
}

static int open_frame(void *ctx, const char *file)
{
    struct fake *f = ctx;
    (void)file;
    if (!f->active) f->bad++;
    event(f, OPEN);
    if (f->fail_open) return -1;
    f->file = fopen(temp_path, "w+b");
    if (!f->file) return -1;
    strcpy(temp, temp_path);
    f->opens++;
    return 0;
}

static int write_frame(void *ctx, const unsigned char *p, unsigned len)
{
    struct fake *f = ctx;
    f->writes++;
    event(f, WRITE);
    if (f->fail_write) {
        fwrite(p, 1, 1, f->file);
        return -1;
    }
    if (f->retry_write && f->writes == 1) {
        /* The retried DOS write resumes and returns a full count. */
        if (ct_critical(CT_CRIT_RETRY_OK, &f->crit) != CT_CRIT_RETRY) f->bad++;
    }
    if (fwrite(p, 1, len, f->file) != len) return -1;
    if (f->critical_write) {
        /* DOS IGNORE can return apparent success. */
        if (ct_critical(CT_CRIT_IGNORE_OK, &f->crit) != CT_CRIT_IGNORE) f->bad++;
    }
    if (f->type == RDCU_CAM_MJPEG) f->jpg_written += len;
    return 0;
}

static int seek_frame(void *ctx, unsigned long off)
{
    struct fake *f = ctx;
    event(f, SEEK);
    return f->fail_seek || fseek(f->file, (long)off, SEEK_SET);
}

static int close_frame(void *ctx)
{
    struct fake *f = ctx;
    f->closes++;
    event(f, CLOSE);
    return fclose(f->file) || f->fail_close;
}

static int no_file(const char *path);

static int destination(void *ctx, const char *file)
{
    struct fake *f = ctx;
    if (f->active || f->closes != 1) f->bad++;
    event(f, PUBLISH);
    if (f->rollback) {
        f->path_probes++;
        if (f->probe_error == (strcmp(file, backup_path) ? 1 : 2)) return -1;
    }
    if ((f->critical_remove && f->removes && !strcmp(file, temp_path)) ||
        (f->critical_remove == 4 && f->published && !strcmp(file, backup_path))) {
        f->remove_probes++;
        if (f->critical_remove == 3) return -1;
    }
    return !no_file(file);
}

static int reserve_backup(void *ctx, const char *file, char *path)
{
    FILE *placeholder;
    (void)ctx;
    (void)file;
    strcpy(path, backup_path);
    placeholder = fopen(path, "wb");
    return !placeholder || fclose(placeholder) ? CT_FILE : RDCU_E_OK;
}

static int rename_frame(void *ctx, const char *from, const char *to)
{
    struct fake *f = ctx;
    if (no_file(from) || !no_file(to)) { f->bad++; return CT_FILE; }
    if (!strcmp(from, temp_path)) {
        if (f->fail_publish) return CT_FILE;
        event(f, FINAL_RENAME);
        f->published++;
        if (f->critical_publish) {
            ct_critical(CT_CRIT_IGNORE_OK, &f->crit);
            if (f->critical_publish == 1 && rename(from, to)) f->bad++;
            return CT_UNCERTAIN;
        }
    } else if (!strcmp(from, backup_path)) {
        f->rollback++;
        if (f->fail_restore) return CT_FILE;
        if (f->critical_restore) {
            ct_critical(CT_CRIT_IGNORE_OK, &f->crit);
            if (f->critical_restore == 1 && rename(from, to)) f->bad++;
            if (f->critical_restore == 3) {
                FILE *copy = fopen(to, "wb");
                if (!copy) f->bad++;
                else { fputc('X', copy); fclose(copy); }
            }
            return CT_UNCERTAIN;
        }
    } else if (!strcmp(to, backup_path)) {
        f->moved++;
        event(f, BACKED_UP);
        if (f->critical_move) {
            ct_critical(CT_CRIT_IGNORE_OK, &f->crit);
            if (rename(from, to)) f->bad++;
            return CT_UNCERTAIN;
        }
    }
    return rename(from, to) ? CT_FILE : 0;
}

static int remove_frame(void *ctx, const char *path, unsigned *critical)
{
    struct fake *f = ctx;
    *critical = 0;
    if (!strcmp(path, temp_path)) {
        f->removes++;
        if (f->fail_remove) return -1;
        if (f->critical_remove) {
            f->crit.occurred = 0;
            ct_critical(CT_CRIT_IGNORE_OK, &f->crit);
            *critical = f->crit.occurred;
            if (f->critical_remove != 1 && remove(path)) f->bad++;
            return 0;   /* DOS reported success even though INT 24h fired. */
        }
    }
    if (f->critical_remove == 4 && f->published && !strcmp(path, backup_path)) {
        ct_critical(CT_CRIT_IGNORE_OK, &f->crit);
        *critical = f->crit.occurred;
        return 0;
    }
    return remove(path);
}

static int run(struct fake *f, const char *file, char *lines, unsigned n)
{
    struct ct_io io;
    int status;
    size_t got;
    io.ctx = f;
    io.buf = buf;
    io.capacity = f->capacity;
    io.call = request;
    io.wait = wait_tick;
    io.interrupted = interrupted;
    io.open = open_frame;
    io.write = write_frame;
    io.seek = seek_frame;
    io.close = close_frame;
    io.temp = temp;
    io.backup = backup;
    io.destination = destination;
    io.reserve = reserve_backup;
    io.rename = rename_frame;
    io.remove = remove_frame;
    io.out = fopen(logpath, "w+b");
    if (!io.out) { puts("Cannot open host test output"); exit(2); }
    status = ct_run(&io, 1, file, &f->stop_result);
    if (lines) {
        rewind(io.out);
        got = fread(lines, 1, n - 1, io.out);
        lines[got] = 0;
    }
    fclose(io.out);
    remove(logpath);
    return status;
}

static void init(struct fake *f)
{
    memset(f, 0, sizeof(*f));
    f->type = RDCU_CAM_MJPEG;
    f->capacity = CAP;
}

static int no_file(const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file) return 1;
    fclose(file);
    return 0;
}

static int jpg(const char *path)
{
    FILE *file = fopen(path, "rb");
    unsigned long i;
    int ok;
    if (!file) return 0;
    for (i = 0; i < JPG_SIZE; i++)
        if (fgetc(file) != pixel(i, JPG_SIZE)) break;
    ok = i == JPG_SIZE && fgetc(file) == EOF;
    fclose(file);
    return ok;
}

static int bmp(const char *path)
{
    static const unsigned char rows[] = {255,255,255, 0,0,0, 0,0, 0,0,0, 255,255,255, 0,0};
    unsigned char data[CF_BMP_HDR + sizeof(rows)];
    FILE *file = fopen(path, "rb");
    int ok;
    if (!file) return 0;
    ok = fread(data, 1, sizeof(data), file) == sizeof(data) && fgetc(file) == EOF
         && data[0] == 'B' && data[1] == 'M' && data[28] == 24
         && !memcmp(data + CF_BMP_HDR, rows, sizeof(rows));
    fclose(file);
    return ok;
}

static int large_bmp(const char *path, unsigned w, unsigned h, int fmt)
{
    FILE *expected = fopen(reference, "w+b"), *got = fopen(path, "rb");
    int ok = 0, a, b;
    if (expected && got &&
        cf_bmp_save(expected, vga_frame, cf_frame_bytes(w, h, fmt), w, h, fmt, vga_row) == CF_OK) {
        rewind(expected);
        do {
            a = fgetc(expected);
            b = fgetc(got);
        } while (a == b && a != EOF);
        ok = a == b && !ferror(expected) && !ferror(got);
    }
    if (expected) fclose(expected);
    if (got) fclose(got);
    remove(reference);
    return ok;
}

int main(int argc, char **argv)
{
    static const char * const cancel_names[] = {
        "Ctrl+C before enumeration", "Ctrl+C during enumeration", "Ctrl+C during modes",
        "Ctrl+C during start", "Ctrl+C during the wait", "Ctrl+C on first piece",
        "Ctrl+C on later piece", "Ctrl+C during stop",
        "Ctrl+C while opening the file", "Ctrl+C while writing the file", "Ctrl+C while seeking",
        "Ctrl+C while closing the file", "Ctrl+C before the final rename"
    };
    struct fake f;
    const char *path;
    FILE *old;
    char lines[512];
    int stage, status;
    unsigned flags, n;
    struct ct_critical_state crit;
    unsigned long i;

    if (argc != 2) return 2;
    path = argv[1];
    if (strlen(path) + sizeof(".ref") > sizeof(logpath)) return 2;
    sprintf(logpath, "%s.txt", path);
    sprintf(temp_path, "%s.tmp", path);
    sprintf(backup_path, "%s.bak", path);
    sprintf(reference, "%s.ref", path);
    remove(temp_path);
    for (i = 0; i < sizeof(vga_frame); i++) vga_frame[i] = (unsigned char)(i % 251);
    remove(path);
    remove(backup_path);
    for (flags = 0; flags < 8; flags++) {
        static const unsigned replies[] = {CT_CRIT_FAIL, 3, 1, 3, 0, 3, 0, 3};
        memset(&crit, 0, sizeof(crit));
        for (n = 0; n < 4; n++) {
            unsigned want = flags == 2 && n == 3 ? CT_CRIT_FAIL : replies[flags];
            crit.occurred = 0;
            check(ct_critical((flags << 3) | 0x87, &crit) == want && crit.failed == (want != CT_CRIT_RETRY) &&
                  crit.occurred,
                  "INT 24h action for the advertised flags and retry count");
        }
        check(crit.retries == (flags == 2 ? 3U : 0U), "INT 24h spends retries only where permitted");
    }
    init(&f);
    check(run(&f, NULL, lines, sizeof(lines)) == RDCU_E_OK && f.modes == 2 && !f.bad &&
          !strcmp(lines, "Camera 2: Unplugged (unplugged)\n"
                 "Camera 7: Desk\n"
                 "  Mode 0: MJPEG 320 x 240, 70000 bytes\n"
                 "  Mode 1: YUY2 320 x 240, 153600 bytes\n"
                 "  Mode 2: NV12 320 x 240, 0 bytes (not offered)\n"
                 "Camera 9: ZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZ\n"
                 "  Mode 0: MJPEG 320 x 240, 70000 bytes\n"), "all cameras and modes");
    init(&f);
    f.dev_status = RDCU_E_NODEV;
    check(run(&f, NULL, lines, sizeof(lines)) == RDCU_E_OK &&
          !strcmp(lines, "No USB camera is present.\n"), "NODEV list");
    check(run(&f, path, lines, sizeof(lines)) == CT_ABSENT &&
          !strcmp(lines, "No USB camera is present.\n") && !f.starts && no_file(path), "NODEV capture");
    init(&f);
    f.start_status = RDCU_E_SMALL;
    status = run(&f, path, NULL, 0);
    check(status == CT_MODE && strstr(ct_message(status), "not offered") &&
          !f.active && !f.stops && no_file(path), "mode refused");
    init(&f);
    f.start_status = RDCU_E_UNSUPPORTED;
    status = run(&f, path, NULL, 0);
    check(status == CT_MODE && !f.active && !f.stops && no_file(path), "mode refused for its timing");
    init(&f);
    f.busy = 200;
    check(run(&f, path, NULL, 0) == RDCU_E_OK && f.waits == 200 &&
          f.frames == 205 && f.stops == 1 && !f.active && !f.bad && jpg(path), "frame after 200 waits");
    check(f.pieces == 5 && f.offsets[0] == 0 && f.offsets[1] == 2 &&
          f.offsets[4] == 2UL + 3UL * CAP, "piece offsets across 64 KB");
    remove(path);
    init(&f);
    f.busy = 201;
    check(run(&f, path, NULL, 0) == CT_TIMEOUT && f.waits == 201 &&
          f.frames == 201 && f.stops == 1 && !f.active && no_file(path), "timeout at 201 waits");
    init(&f);
    f.fail_piece = 2;
    check(run(&f, path, NULL, 0) == RDCU_E_IO && f.stops == 1 &&
          !f.active && f.opens == 1 && f.writes == 1 && f.closes == 1 &&
          no_file(path) && no_file(temp_path), "middle piece failure leaves no partial file");
    old = fopen(path, "wb");
    if (!old) return 2;
    fputc('X', old);
    fclose(old);
    init(&f);
    f.fail_piece = 2;
    status = run(&f, path, NULL, 0);
    old = fopen(path, "rb");
    check(status == RDCU_E_IO && old && fgetc(old) == 'X' && fgetc(old) == EOF && no_file(temp_path),
          "middle piece failure preserves existing file");
    if (old) fclose(old);
    init(&f);
    f.cancel_at = WRITE;
    status = run(&f, path, NULL, 0);
    old = fopen(path, "rb");
    check(status == CT_CANCEL && old && fgetc(old) == 'X' && fgetc(old) == EOF && no_file(temp_path),
          "cancellation preserves existing file");
    if (old) fclose(old);
    init(&f);
    f.fail_publish = 1;
    status = run(&f, path, NULL, 0);
    old = fopen(path, "rb");
    check(status == CT_FILE && f.moved == 1 && f.rollback == 1 && !f.bad &&
          old && fgetc(old) == 'X' && fgetc(old) == EOF && no_file(temp_path) && no_file(backup_path),
          "failed publication restores the original after it was moved");
    if (old) fclose(old);
    init(&f);
    f.cancel_at = BACKED_UP;
    status = run(&f, path, NULL, 0);
    old = fopen(path, "rb");
    check(status == CT_CANCEL && f.moved == 1 && f.rollback == 1 && !f.bad &&
          old && fgetc(old) == 'X' && fgetc(old) == EOF && no_file(temp_path) && no_file(backup_path),
          "cancellation after moving the original rolls back");
    if (old) fclose(old);
    init(&f);
    f.critical_move = 1;
    status = run(&f, path, lines, sizeof(lines));
    old = fopen(backup_path, "rb");
    check(status == CT_RESTORE && f.moved == 1 && !f.published && !f.rollback && !f.bad &&
          old && fgetc(old) == 'X' && fgetc(old) == EOF && no_file(path) && no_file(temp_path) &&
          strstr(lines, backup_path), "ignored first rename error keeps and reports the backup");
    if (old) fclose(old);
    rename(backup_path, path);
    init(&f);
    f.fail_publish = f.fail_restore = 1;
    status = run(&f, path, lines, sizeof(lines));
    old = fopen(backup_path, "rb");
    check(status == CT_RESTORE && f.moved == 1 && f.rollback == 1 && !f.bad &&
          old && fgetc(old) == 'X' && fgetc(old) == EOF && no_file(path) && no_file(temp_path) &&
          strstr(lines, backup_path), "failed rollback keeps and reports the original at its backup path");
    if (old) fclose(old);
    remove(backup_path);
    for (stage = 1; stage <= 5; stage++) {
        old = fopen(path, "wb");
        if (!old) return 2;
        fputc('X', old);
        fclose(old);
        init(&f);
        f.fail_publish = 1;
        f.critical_restore = stage == 4 ? 3 : stage == 2 ? 2 : 1;
        f.probe_error = stage == 3 ? 1 : stage == 5 ? 2 : 0;
        status = run(&f, path, lines, sizeof(lines));
        old = fopen(stage == 2 ? backup_path : path, "rb");
        check(status == (stage == 1 ? CT_FILE : CT_RESTORE) && f.rollback == 1 &&
              f.crit.failed && f.path_probes == (stage == 2 || stage == 3 ? 1 : 2) && !f.bad &&
              old && fgetc(old) == 'X' && fgetc(old) == EOF && no_file(temp_path) &&
              (stage == 1 ? no_file(backup_path) : strstr(lines, backup_path) != NULL),
              "ignored restore error is resolved only by reliable path checks");
        if (old) fclose(old);
        remove(path);
        remove(backup_path);
    }
    for (stage = 1; stage <= 3; stage++) {
        old = fopen(path, "wb");
        if (!old) return 2;
        fputc('X', old);
        fclose(old);
        init(&f);
        f.critical_publish = stage == 3 ? 2 : stage;
        if (stage == 3) f.cancel_at = FINAL_RENAME;
        status = run(&f, path, lines, sizeof(lines));
        old = fopen(backup_path, "rb");
        check(status == CT_RESTORE && f.moved == 1 && f.published == 1 && !f.bad &&
              old && fgetc(old) == 'X' && fgetc(old) == EOF && no_file(temp_path) &&
              f.removes == (stage != 1) && f.cancelled == (stage == 3) && strstr(lines, backup_path),
              "ignored final rename error keeps the backup and cleans up the temporary name");
        if (old) fclose(old);
        remove(backup_path);
    }
    for (stage = 1; stage <= 2; stage++) {
        remove(path);
        init(&f);
        f.critical_publish = stage;
        status = run(&f, path, lines, sizeof(lines));
        check(status == CT_UNCERTAIN && f.published == 1 && !f.moved && !f.bad &&
              (stage == 1 ? jpg(path) : no_file(path)) && no_file(temp_path) &&
              strstr(lines, "Could not confirm publication") && strstr(lines, path),
              "uncertain publication reports the destination with or without a rename");
    }
    old = fopen(path, "wb");
    if (!old) return 2;
    fputc('X', old);
    fclose(old);
    init(&f);
    check(run(&f, path, NULL, 0) == RDCU_E_OK && f.published == 1 && f.moved == 1 &&
          !f.rollback && jpg(path) && no_file(temp_path) && no_file(backup_path),
          "successful capture replaces existing file");
    init(&f);
    f.critical_remove = 4;
    status = run(&f, path, lines, sizeof(lines));
    check(status == CT_REMOVE && f.remove_probes == 1 && f.published == 1 &&
          !f.bad && jpg(path) && no_file(temp_path) && !no_file(backup_path) &&
          strstr(lines, backup_path), "uncertain deletion reports the original file's backup path");
    remove(path);
    remove(backup_path);
    for (stage = NONE; stage <= PUBLISH; stage++) {
        init(&f);
        f.cancel_at = stage;
        f.cancelled = stage == NONE;
        f.busy = stage == WAIT;
        if (stage == SEEK) f.type = RDCU_CAM_YUY2;
        status = run(&f, stage == MODES ? NULL : path, NULL, 0);
        check(status == CT_CANCEL && !f.active && !f.bad && f.stops == (stage >= START) &&
              f.closes == f.opens &&
              f.removes == f.opens && no_file(path) && no_file(temp_path) &&
              (stage != START || f.frames == 0) && (stage != WAIT || f.frames == 1) &&
              (stage != OPEN || !f.writes) &&
              (stage != SEEK || f.writes == 1), cancel_names[stage]);
    }
    init(&f);
    f.type = RDCU_CAM_YUY2;
    check(run(&f, path, NULL, 0) == RDCU_E_OK && bmp(path) && f.stops == 1, "YUY2 to BMP");
    remove(path);
    init(&f);
    f.type = RDCU_CAM_NV12;
    check(run(&f, path, NULL, 0) == RDCU_E_OK && bmp(path) && f.stops == 1, "NV12 to BMP");
    remove(path);
    init(&f);
    f.capacity = 4 * RDCU_CAMDEV_BYTES - 1;
    f.dev_length = 4 * RDCU_CAMDEV_BYTES;
    check(run(&f, path, NULL, 0) == CT_FRAME && !f.starts, "camera list overreports capacity");
    init(&f);
    f.dev_length = RDCU_CAMDEV_BYTES + 1;
    check(run(&f, NULL, NULL, 0) == CT_FRAME && !f.modes, "partial camera record");
    init(&f);
    f.capacity = 3 * RDCU_CAMDEV_BYTES + 3 * RDCU_CAMMODE_BYTES;
    f.mode_length = 4 * RDCU_CAMMODE_BYTES;
    check(run(&f, NULL, NULL, 0) == CT_FRAME && f.modes == 1, "mode list overreports remaining capacity");
    init(&f);
    f.mode_length = RDCU_CAMMODE_BYTES + 1;
    check(run(&f, NULL, NULL, 0) == CT_FRAME && f.modes == 1, "partial mode record");
    init(&f);
    f.over_piece = 2;
    f.fail_piece = 3;
    check(run(&f, path, NULL, 0) == CT_FRAME && f.pieces == 2 && f.writes == 1 &&
          f.stops == 1 && no_file(temp_path), "later piece overreports capacity");
    init(&f);
    f.short_header = 1;
    check(run(&f, path, NULL, 0) == CT_FRAME && f.stops == 1 && no_file(path), "short header");
    init(&f);
    f.empty_piece = 2;
    check(run(&f, path, NULL, 0) == CT_FRAME && f.stops == 1 && no_file(path), "empty later piece");
    init(&f);
    f.capacity = 512;
    f.vga = 1;
    f.type = RDCU_CAM_YUY2;
    check(run(&f, path, NULL, 0) == CT_NOMEM && f.stops == 1 && no_file(path), "rows do not fit in the call buffer");
    init(&f);
    f.stop_status = RDCU_E_BUSY;
    check(run(&f, path, NULL, 0) == RDCU_E_BUSY && f.stop_result == RDCU_E_BUSY &&
          f.stops == RC_TRIES + 1 && f.waits == RC_TRIES && f.active && !f.bad &&
          no_file(path) && no_file(temp_path), "busy stop exhausts its retries without publishing");
    init(&f);
    f.fail_piece = 2;
    f.stop_status = RDCU_E_BUSY;
    check(run(&f, path, NULL, 0) == RDCU_E_IO && f.stop_result == RDCU_E_BUSY &&
          f.stops == RC_TRIES + 1 && f.waits == RC_TRIES && f.active && !f.bad &&
          no_file(path) && no_file(temp_path), "capture and exhausted stop failures are both preserved");
    init(&f);
    f.critical_write = 1;
    check(run(&f, path, NULL, 0) == CT_FILE && f.crit.failed && f.stops == 1 && !f.active &&
          f.closes == 1 && !f.bad && no_file(path) && no_file(temp_path),
          "ignored DOS write error stops capture and removes temporary file");
    init(&f);
    f.retry_write = 1;
    check(run(&f, path, NULL, 0) == RDCU_E_OK && f.crit.occurred && !f.crit.failed &&
          f.stops == 1 && !f.active && !f.bad && jpg(path) && no_file(temp_path),
          "a successful DOS write retry publishes the frame");
    remove(path);
    init(&f);
    f.fail_open = 1;
    check(run(&f, path, NULL, 0) == CT_FILE && f.stops == 1 && !f.closes && no_file(path), "open failure");
    init(&f);
    f.fail_write = 1;
    check(run(&f, path, NULL, 0) == CT_FILE && f.stops == 1 && f.closes == 1 &&
          f.removes == 1 && no_file(path), "short write removes partial file");
    init(&f);
    f.fail_close = 1;
    check(run(&f, path, NULL, 0) == CT_FILE && f.stops == 1 && f.removes == 1 &&
          no_file(path) && no_file(temp_path), "close failure removes output");
    init(&f);
    f.fail_write = f.fail_remove = 1;
    check(run(&f, path, NULL, 0) == CT_REMOVE && f.stops == 1 && no_file(path) && !no_file(temp_path), "remove failure");
    remove(temp_path);
    init(&f);
    for (stage = 1; stage <= 3; stage++) {
        init(&f);
        f.fail_write = 1;
        f.critical_remove = stage;
        status = run(&f, path, lines, sizeof(lines));
        check(status == (stage == 2 ? CT_FILE : CT_REMOVE) && f.remove_probes == 1 &&
              f.stops == 1 && !f.bad && no_file(path) && no_file(temp_path) == (stage != 1) &&
              (stage == 2 ? !*lines : strstr(lines, temp_path) != NULL),
              "uncertain deletion requires a clean absence query or reports the exact path");
        if (stage == 1) remove(temp_path);
    }
    init(&f);
    f.fail_publish = 1;
    check(run(&f, path, NULL, 0) == CT_FILE && no_file(path) && no_file(temp_path),
          "failed rename removes temporary file");
    init(&f);
    f.type = RDCU_CAM_YUY2;
    f.fail_seek = 1;
    check(run(&f, path, NULL, 0) == CT_FILE && f.stops == 1 && no_file(path) && no_file(temp_path),
          "seek failure removes temporary file");
    init(&f);
    f.split_tail = 1;
    check(run(&f, path, NULL, 0) == RDCU_E_OK && jpg(path) && !f.bad, "JPEG EOI split across pieces");
    remove(path);
    for (stage = 0; stage < 2; stage++) {
        init(&f);
        f.bad_soi = !stage;
        f.bad_eoi = stage;
        check(run(&f, path, NULL, 0) == CT_FRAME && f.stops == 1 && no_file(path) && no_file(temp_path)
              && (stage || !f.writes), stage ? "bad JPEG EOI" : "bad JPEG SOI");
    }
    for (stage = CF_YUY2; stage <= CF_NV12; stage++) {
        init(&f);
        f.vga = 1;
        f.type = stage == CF_YUY2 ? RDCU_CAM_YUY2 : RDCU_CAM_NV12;
        status = run(&f, path, NULL, 0);
        check(status == RDCU_E_OK && !f.bad && f.pieces > VGA_H && f.stops == 1 &&
              f.published == 1 && no_file(temp_path) && large_bmp(path, VGA_W, VGA_H, stage),
              stage == CF_YUY2 ? "640x480 YUY2 BMP matches whole-frame conversion"
                               : "640x480 NV12 BMP matches whole-frame conversion");
        remove(path);
        init(&f);
        f.vga = 1;
        f.type = stage == CF_YUY2 ? RDCU_CAM_YUY2 : RDCU_CAM_NV12;
        f.fail_piece = 100;
        check(run(&f, path, NULL, 0) == RDCU_E_IO && f.stops == 1 && f.writes > 1 &&
              f.closes == 1 && no_file(path) && no_file(temp_path),
              stage == CF_YUY2 ? "YUY2 piece failure cleans up BMP" : "NV12 piece failure cleans up BMP");
    }
    init(&f);
    f.wide = 1;
    f.type = RDCU_CAM_NV12;
    check(run(&f, path, NULL, 0) == RDCU_E_OK && !f.bad &&
          f.stops == 1 && large_bmp(path, WIDE_W, WIDE_H, CF_NV12),
          "4096-pixel NV12 rows fit exactly and produce the whole-frame BMP");
    remove(path);
    printf("camttest: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
