/* rdcucamt.c - the DOS tool's camera view and capture (record 0036, step C4b).
   Written new for the RDC interface and the frame writers. */
#include <string.h>
#include "rdcucamt.h"
#include "rdcucall.h"

unsigned ct_critical(unsigned flags, volatile struct ct_critical_state *state)
{
    state->occurred = 1;
    if (!(flags & (CT_CRIT_FAIL_OK | CT_CRIT_IGNORE_OK)) &&
        (flags & CT_CRIT_RETRY_OK) && state->retries < CT_CRIT_RETRIES) {
        ++state->retries;
        return CT_CRIT_RETRY;
    }
    state->failed = 1;
    if (flags & CT_CRIT_FAIL_OK) return CT_CRIT_FAIL;
    if (flags & CT_CRIT_IGNORE_OK) return CT_CRIT_IGNORE;
    /* DOS can terminate the command here before it can stop the stream. */
    return CT_CRIT_FAIL;
}

static unsigned word(const unsigned char *p)
{
    return p[0] | ((unsigned)p[1] << 8);
}

static unsigned long dword(const unsigned char *p)
{
    return word(p) | ((unsigned long)word(p + 2) << 16);
}

static const char *format(unsigned type)
{
    switch (type) {
    case RDCU_CAM_MJPEG: return "MJPEG";
    case RDCU_CAM_YUY2: return "YUY2";
    case RDCU_CAM_NV12: return "NV12";
    }
    return "unknown";
}

static int list_modes(const struct ct_io *io, const unsigned char *cam, unsigned dev_bytes)
{
    unsigned char *buf = io->buf + dev_bytes;
    unsigned cap = io->capacity - dev_bytes;
    unsigned i;
    unsigned long used;
    int r;

    fprintf(io->out, "Camera %u: %.64s%s\n", (unsigned)cam[RDCU_CAMDEV_ID],
            (const char *)cam + RDCU_CAMDEV_NAME, cam[RDCU_CAMDEV_GONE] ? " (unplugged)" : "");
    if ((r = io->interrupted(io->ctx)) != 0) return r;
    if (cam[RDCU_CAMDEV_GONE]) return RDCU_E_OK;

    /* Use the rest of the buffer so the list of cameras survives each mode query. */
    r = io->call(io->ctx, RDCU_FN_CAM_MODES, cam[RDCU_CAMDEV_ID], 0, buf, cap, &used);
    {
        int interrupted = io->interrupted(io->ctx);
        if (interrupted) return interrupted;
    }
    if (r != RDCU_E_OK) return r;
    if (used > cap || used % RDCU_CAMMODE_BYTES) return CT_FRAME;
    for (i = 0; used >= RDCU_CAMMODE_BYTES; i++, used -= RDCU_CAMMODE_BYTES, buf += RDCU_CAMMODE_BYTES) {
        unsigned long max = dword(buf + RDCU_CAMMODE_MAXSIZE);
        fprintf(io->out, "  Mode %u: %s %u x %u, %lu bytes%s\n", i,
                format(buf[RDCU_CAMMODE_TYPE]), word(buf + RDCU_CAMMODE_W),
                word(buf + RDCU_CAMMODE_H), max, max ? "" : " (not offered)");
        if ((r = io->interrupted(io->ctx)) != 0) return r;
    }
    return RDCU_E_OK;
}

struct frame_reader {
    const struct ct_io *io;
    unsigned id;
    unsigned long off;
    const unsigned char *piece;
    unsigned left;
};

static int read_piece(const struct frame_reader *f, unsigned long off,
                      unsigned char *buf, unsigned cap, unsigned long *used)
{
    int r, interrupted = f->io->interrupted(f->io->ctx);
    if (interrupted) return interrupted;
    r = f->io->call(f->io->ctx, RDCU_FN_CAM_FRAME, f->id, off, buf, cap, used);
    interrupted = f->io->interrupted(f->io->ctx);
    if (interrupted) return interrupted;
    if (r == RDCU_E_OK && (!*used || *used > cap)) return CT_FRAME;
    return r;
}

static int next_piece(struct frame_reader *f, unsigned long end, unsigned cap)
{
    unsigned long used, remain = end - f->off;
    int r;
    if (!remain) return CT_FRAME;
    if (remain < cap) cap = (unsigned)remain;
    r = read_piece(f, f->off, f->io->buf, cap, &used);
    if (r != RDCU_E_OK) return r;
    f->off += used;
    f->piece = f->io->buf;
    f->left = (unsigned)used;
    return RDCU_E_OK;
}

static int take_rows(struct frame_reader *f, unsigned char *dst, unsigned len,
                     unsigned long end)
{
    /* Preserve the two bytes from the header call before reading into the rows. */
    if (f->left) {
        memmove(dst, f->piece, f->left);
        dst += f->left;
        len -= f->left;
        f->left = 0;
    }
    if (len > end - f->off) return CT_FRAME;
    while (len) {
        unsigned long used;
        int r = read_piece(f, f->off, dst, len, &used);
        if (r != RDCU_E_OK) return r;
        f->off += used;
        dst += (unsigned)used;
        len -= (unsigned)used;
    }
    return RDCU_E_OK;
}

static int write_piece(const struct ct_io *io, const unsigned char *buf, unsigned len)
{
    int r = io->interrupted(io->ctx);
    if (r) return r;
    return io->write(io->ctx, buf, len) ? CT_FILE : RDCU_E_OK;
}

static int save_jpg(struct frame_reader *f, unsigned long size)
{
    unsigned char last = 0, prev = 0;
    int r;
    if (size < 4 || f->piece[0] != 0xFF || f->piece[1] != 0xD8) return CT_FRAME;
    for (;;) {
        const unsigned char *p = f->piece;
        unsigned n = f->left;
        prev = n == 1 ? last : p[n - 2];
        last = p[n - 1];
        r = write_piece(f->io, p, n);
        if (r != RDCU_E_OK) return r;
        if (f->off == size) return prev == 0xFF && last == 0xD9 ? RDCU_E_OK : CT_FRAME;
        r = next_piece(f, size, f->io->capacity);
        if (r != RDCU_E_OK) return r;
    }
}

static int save_bmp(struct frame_reader *f, unsigned long size, unsigned w, unsigned h, int fmt)
{
    const struct ct_io *io = f->io;
    unsigned char hdr[CF_BMP_HDR], *raw, *row, *uv = NULL;
    unsigned stride, row_bytes, cap = io->capacity, y;
    unsigned long y_end = size;
    int r;

    if (cf_frame_bytes(w, h, fmt) != size || cf_bmp_header(hdr, w, h) != CF_OK)
        return CT_FRAME;
    row_bytes = w * 3;
    stride = (row_bytes + 3) & ~3U;
    if (cap < 2 * w + stride + (fmt == CF_NV12 ? w : 0)) return CT_NOMEM;
    cap -= 2 * w + stride;
    raw = io->buf + cap;
    row = raw + 2 * w;
    if (fmt == CF_NV12) {
        /* Keep the chroma and conversion rows clear of sequential Y reads. */
        cap -= w;
        uv = io->buf + cap;
        y_end = (unsigned long)w * h;
    }
    memset(row + row_bytes, 0, stride - row_bytes);
    r = write_piece(io, hdr, sizeof(hdr));
    for (y = 0; r == RDCU_E_OK && y < h; y++) {
        const unsigned char *src = raw;
        unsigned long pos = CF_BMP_HDR + (unsigned long)(h - 1 - y) * stride;
        if (fmt == CF_YUY2 || !(y & 1)) {
            r = take_rows(f, raw, 2 * w, y_end);
            if (r != RDCU_E_OK) break;
            if (uv) {
                unsigned long used;
                /* The final UV read ends the hold. Both Y rows are already here. */
                r = read_piece(f, y_end + (unsigned long)(y / 2) * w, uv, w, &used);
                if (r != RDCU_E_OK) break;
                if (used != w) { r = CT_FRAME; break; }
            }
        } else {
            src += w;
        }
        if (cf_row_bgr(row, src, uv, w, fmt) != CF_OK) { r = CT_FRAME; break; }
        if (io->seek(io->ctx, pos)) { r = CT_FILE; break; }
        r = write_piece(io, row, stride);
    }
    return r;
}

static int remove_path(const struct ct_io *io, const char *path)
{
    unsigned critical;
    int r = io->remove(io->ctx, path, &critical);
    if ((!r && !critical) || io->destination(io->ctx, path) == 0)
        return RDCU_E_OK;
    fprintf(io->out, "Could not confirm removal of camera file: %s\n", path);
    return CT_REMOVE;
}

static int uncertain_create(const struct ct_io *io, const char *path)
{
    /* An ambiguous create might have found someone else's file. Only probe it. */
    if (io->destination(io->ctx, path) != 0)
        fprintf(io->out, "Could not confirm removal of camera file: %s\n", path);
    return CT_FILE;
}

static int publish(const struct ct_io *io, const char *file)
{
    int exists = io->destination(io->ctx, file), r;
    char *backup = io->backup;

    if (exists < 0) return CT_FILE;
    if (exists) {
        backup[0] = 0;
        r = io->reserve(io->ctx, file, backup);
        if (r == CT_UNCERTAIN) return uncertain_create(io, backup);
        if (backup[0] && remove_path(io, backup)) return CT_REMOVE;
        if (r) return r;
    }
    r = io->interrupted(io->ctx);
    if (r) return r;
    /* DOS rename refuses an existing name. Keep the original until commit. */
    if (exists) {
        r = io->rename(io->ctx, file, backup);
        if (r == CT_UNCERTAIN) return CT_RESTORE;
        if (r) return r;
    }
    r = io->interrupted(io->ctx);
    if (!r) r = io->rename(io->ctx, io->temp, file);
    if (r == CT_UNCERTAIN) {
        /* Cancellation can arrive during this call too. The backup is
           still needed, regardless of the rename result DOS returned. */
        if (!io->destination(io->ctx, io->temp)) io->temp[0] = 0;
        if (exists) return CT_RESTORE;
        fprintf(io->out, "Could not confirm publication of camera file: %s\n", file);
        return CT_UNCERTAIN;
    }
    if (r) {
        if (exists) {
            int restored = io->rename(io->ctx, backup, file);
            /* An ignored error can leave the original under either name. */
            if (restored && (restored != CT_UNCERTAIN ||
                io->destination(io->ctx, file) != 1 ||
                io->destination(io->ctx, backup) != 0)) return CT_RESTORE;
        }
        return r;
    }
    io->temp[0] = 0;
    return exists ? remove_path(io, backup) : RDCU_E_OK;
}

static int capture(const struct ct_io *io, unsigned id, unsigned mode, const char *file, int *stop_status)
{
    struct frame_reader f;
    unsigned long size, used;
    unsigned w, h, type, waits = 0;
    int r, interrupted, tries, opened = 0;

    r = io->call(io->ctx, RDCU_FN_CAM_START, id, mode, NULL, 0, &used);
    if (r != RDCU_E_OK) {
        interrupted = io->interrupted(io->ctx);
        if (interrupted) return interrupted;
        return r == RDCU_E_SMALL || r == RDCU_E_UNSUPPORTED ? CT_MODE : r;
    }
    f.io = io;
    f.id = id;
    /* Two bytes suffice for SOI and never cross into the UV plane. */
    do {
        r = read_piece(&f, 0, io->buf, RDCU_FRAME_BYTES + 2, &used);
        if (r != RDCU_E_BUSY) break;
        io->wait(io->ctx);
        if (++waits == 201) { r = CT_TIMEOUT; break; }
    } while (1);
    if (r == RDCU_E_OK && used != RDCU_FRAME_BYTES + 2) r = CT_FRAME;
    if (r == RDCU_E_OK) {
        size = dword(io->buf + RDCU_FRAME_SIZE);
        w = word(io->buf + RDCU_FRAME_W);
        h = word(io->buf + RDCU_FRAME_H);
        type = io->buf[RDCU_FRAME_TYPE];
        if (size < 2) {
            r = CT_FRAME;
        } else if ((r = io->open(io->ctx, file)) == 0) {
            opened = 1;
            f.off = f.left = 2;
            f.piece = io->buf + RDCU_FRAME_BYTES;
            switch (type) {
            case RDCU_CAM_MJPEG: r = save_jpg(&f, size); break;
            case RDCU_CAM_YUY2: r = save_bmp(&f, size, w, h, CF_YUY2); break;
            case RDCU_CAM_NV12: r = save_bmp(&f, size, w, h, CF_NV12); break;
            default: r = CT_FRAME;
            }
        } else if (r != CT_UNCERTAIN) {
            r = CT_FILE;
        }
    }
    for (tries = 0;; tries++) {
        *stop_status = io->call(io->ctx, RDCU_FN_CAM_STOP, id, 0, NULL, 0, &used);
        if (*stop_status != RDCU_E_BUSY || tries == RC_TRIES) break;
        io->wait(io->ctx);
    }
    if (r == RDCU_E_OK) r = *stop_status;
    if (opened && io->close(io->ctx) && r == RDCU_E_OK) r = CT_FILE;
    if (r == CT_UNCERTAIN && !opened) {
        r = uncertain_create(io, io->temp);
        io->temp[0] = 0;
    }
    interrupted = io->interrupted(io->ctx);
    if (interrupted) r = interrupted;
    if (io->temp[0]) {
        if (r == RDCU_E_OK) r = publish(io, file);
        if (r != RDCU_E_OK && io->temp[0] && remove_path(io, io->temp) && r != CT_RESTORE)
            r = CT_REMOVE;
    }
    if (r == CT_RESTORE)
        fprintf(io->out, "Backup path for the original camera file: %s\n", io->backup);
    return r;
}

int ct_run(const struct ct_io *io, unsigned mode, const char *file, int *stop_status)
{
    unsigned long used;
    unsigned pos;
    int r, interrupted, listed = 0;
    const unsigned char *cam;
    *stop_status = RDCU_E_OK;
    io->temp[0] = 0;
    interrupted = io->interrupted(io->ctx);
    if (interrupted) return interrupted;
    r = io->call(io->ctx, RDCU_FN_CAM_DEVS, 0, 0, io->buf, io->capacity, &used);
    interrupted = io->interrupted(io->ctx);
    if (interrupted) return interrupted;
    if (r == RDCU_E_OK) {
        if (used > io->capacity || used % RDCU_CAMDEV_BYTES) return CT_FRAME;
        for (pos = 0; used - pos >= RDCU_CAMDEV_BYTES; pos += RDCU_CAMDEV_BYTES) {
            cam = io->buf + pos;
            if (file) {
                if (!cam[RDCU_CAMDEV_GONE])
                    return capture(io, cam[RDCU_CAMDEV_ID], mode, file, stop_status);
            } else {
                r = list_modes(io, cam, (unsigned)used);
                if (r != RDCU_E_OK && r != RDCU_E_NODEV) return r;
                listed = 1;
            }
        }
    } else if (r != RDCU_E_NODEV) {
        return r;
    }
    if (!listed) fprintf(io->out, "No USB camera is present.\n");
    interrupted = io->interrupted(io->ctx);
    if (interrupted) return interrupted;
    return file ? CT_ABSENT : RDCU_E_OK;
}

const char *ct_message(int status)
{
    switch (status) {
    case CT_CANCEL: return "Camera command cancelled.";
    case CT_NOMEM: return "Not enough DOS memory for the camera frame.";
    case CT_TIMEOUT: return "No camera frame arrived.";
    case CT_MODE: return "Camera mode is not offered. See the driver's log.";
    case CT_FRAME: return "Invalid camera data.";
    case CT_FILE: return "Could not save the camera frame.";
    }
    return NULL;
}
