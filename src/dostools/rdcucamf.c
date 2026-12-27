/* rdcucamf.c - the camera frame files of the DOS camera tool (roadmap Phase 9, task 9.3):
   YUY2 and NV12 frames as 24-bit BMP files, a Motion-JPEG frame as a .JPG file. See
   rdcucamf.h for the formats and the calls.

   Written new in rdc-usb-dos; the colour conversion and the BMP follow WINUSB 1.4-pre's
   src/win/wincam.c (its yuv_row and make_tables, and the photo's header) as read, no line of
   it copied. The choices are roadmap questions 849 to 851. */
#include <string.h>
#include "rdcucamf.h"

/* the colour conversion's tables, made once (BT.601, Y 16 to 235), as WINUSB's camera
   makes them */
static short ytab[256], vrt[256], ugt[256], vgt[256], ubt[256];
static unsigned char clampt[1024];
static int tabs_done;

static void make_tables(void)
{
    int i;
    for (i = 0; i < 256; i++) {
        long y = i - 16, c = i - 128;
        ytab[i] = (short)((y * 76284L + 32768L) >> 16);         /* 1.164 */
        vrt[i] = (short)((c * 104597L + 32768L) >> 16);         /* 1.596 */
        ugt[i] = (short)((-c * 25675L + 32768L) >> 16);         /* 0.392 */
        vgt[i] = (short)((-c * 53279L + 32768L) >> 16);         /* 0.813 */
        ubt[i] = (short)((c * 132201L + 32768L) >> 16);         /* 2.017 */
    }
    for (i = 0; i < 1024; i++)
        clampt[i] = (unsigned char)(i < 384 ? 0 : i > 384 + 255 ? 255 : i - 384);
    tabs_done = 1;
}

#define CLP(v)  clampt[(v) + 384]

/* bytes of a pointer left before its 64 KB segment ends, so that one fwrite never
   crosses a segment boundary; no bound on the flat build host. A long, since the
   whole segment is 65,536 bytes, one past a 16-bit unsigned */
static unsigned long seg_left(const unsigned char CAMF_HUGE *p)
{
#if defined(__WATCOMC__) && (defined(__LARGE__) || defined(__HUGE__))
    return 0x10000UL - (unsigned long)((unsigned long)(const void __far *)(p) & 0xFFFFu);
#else
    (void)p;
    return 0xFFFFFFFFUL;
#endif
}

/* a write of n bytes in pieces a 16-bit size_t takes, and no piece past the end of its
   segment, the tool built in the large model */
static int wr(const struct cf_sink *f, const unsigned char CAMF_HUGE *p, unsigned long n)
{
    while (n) {
        unsigned long k = n > 0xFFF0UL ? 0xFFF0UL : n;
        unsigned long left = seg_left(p);
        if (k > left)
            k = left;
        if (f->write(f->ctx, p, (unsigned)k))
            return -1;
        p += k;
        n -= k;
    }
    return 0;
}

static void put16(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}

static void put32(unsigned char *p, unsigned long v)
{
    put16(p, (unsigned)(v & 0xFFFFUL));
    put16(p + 2, (unsigned)(v >> 16));
}

static unsigned long bmp_stride(unsigned w)
{
    return ((unsigned long)w * 3 + 3) & ~3UL;
}

unsigned long cf_bmp_size(unsigned w, unsigned h)
{
    unsigned long stride = bmp_stride(w), rows = h;
    if (!w || !h || w > CF_MAX_W)
        return 0;
    if (rows > (0xFFFFFFFFUL - CF_BMP_HDR) / stride)
        return 0;
    return CF_BMP_HDR + stride * rows;
}

unsigned long cf_frame_bytes(unsigned w, unsigned h, int fmt)
{
    unsigned long n;
    if (!w || !h)
        return 0;
    if (fmt == CF_YUY2) {
        if ((w & 1) || w > 0xFFFFFFFFUL / 2 / h)
            return 0;
        return 2UL * w * h;
    }
    if (fmt == CF_NV12) {
        if ((w & 1) || (h & 1))
            return 0;
        n = (unsigned long)w * h;
        if (n > 2863311530UL)                   /* n * 3 / 2 past 32 bits */
            return 0;
        return n + n / 2;
    }
    return 0;
}

int cf_bmp_header(unsigned char *hdr, unsigned w, unsigned h)
{
    unsigned long stride = bmp_stride(w), size = cf_bmp_size(w, h);
    if (!size)
        return CF_E_SIZE;
    memset(hdr, 0, CF_BMP_HDR);
    hdr[0] = 'B';
    hdr[1] = 'M';
    put32(hdr + 2, size);
    put32(hdr + 10, CF_BMP_HDR);
    put32(hdr + 14, 40);                        /* the information header's bytes */
    put32(hdr + 18, w);
    put32(hdr + 22, h);                         /* positive: rows bottom-up */
    put16(hdr + 26, 1);                         /* planes */
    put16(hdr + 28, 24);                        /* bits a pixel */
    put32(hdr + 30, 0);                         /* no compression */
    put32(hdr + 34, stride * h);
    return CF_OK;
}

int cf_row_bgr(unsigned char *out, const unsigned char CAMF_HUGE *yrow,
               const unsigned char CAMF_HUGE *uvrow, unsigned w, int fmt)
{
    unsigned x;
    if (!tabs_done)
        make_tables();
    if (fmt != CF_YUY2 && fmt != CF_NV12)
        return CF_E_FMT;
    if (!w || (w & 1) || w > CF_MAX_W)          /* out is an ordinary pointer */
        return CF_E_SIZE;
    for (x = 0; x < w; x += 2) {
        int y0, y1, u, v;
        short yy0, yy1;
        if (fmt == CF_YUY2) {
            y0 = yrow[0];
            u = yrow[1];
            y1 = yrow[2];
            v = yrow[3];
            yrow += 4;
        } else {
            y0 = yrow[x];
            y1 = yrow[x + 1];
            u = uvrow[x];
            v = uvrow[x + 1];
        }
        yy0 = ytab[y0];
        yy1 = ytab[y1];
        out[0] = CLP(yy0 + ubt[u]);
        out[1] = CLP(yy0 + ugt[u] + vgt[v]);
        out[2] = CLP(yy0 + vrt[v]);
        out[3] = CLP(yy1 + ubt[u]);
        out[4] = CLP(yy1 + ugt[u] + vgt[v]);
        out[5] = CLP(yy1 + vrt[v]);
        out += 6;
    }
    return CF_OK;
}

int cf_bmp_write(const struct cf_sink *f, const unsigned char CAMF_HUGE *frame, unsigned long len,
                unsigned w, unsigned h, int fmt, unsigned char *row)
{
    unsigned char hdr[CF_BMP_HDR];
    static const unsigned char pad[4];
    unsigned long stride, need, y, uvoff, r;
    if (fmt != CF_YUY2 && fmt != CF_NV12)
        return CF_E_FMT;
    need = cf_frame_bytes(w, h, fmt);
    if (!need || !cf_bmp_size(w, h))
        return CF_E_SIZE;
    if (len < need)
        return CF_E_FRAME;
    if (cf_bmp_header(hdr, w, h) != CF_OK)
        return CF_E_SIZE;
    stride = bmp_stride(w);
    uvoff = (unsigned long)w * h;
    if (wr(f, hdr, CF_BMP_HDR))
        return CF_E_IO;
    for (y = h; y-- > 0; ) {
        const unsigned char CAMF_HUGE *yrow, *uvrow = NULL;
        if (fmt == CF_YUY2)
            yrow = frame + y * w * 2;
        else {
            yrow = frame + y * w;
            uvrow = frame + uvoff + (y / 2) * w;
        }
        if (cf_row_bgr(row, yrow, uvrow, w, fmt) != CF_OK)
            return CF_E_SIZE;
        r = (unsigned long)w * 3;
        if (wr(f, row, r))
            return CF_E_IO;
        if (stride > r && wr(f, pad, stride - r))
            return CF_E_IO;
    }
    return CF_OK;
}

int cf_jpg_valid(const unsigned char CAMF_HUGE *frame, unsigned long len)
{
    if (len < 4 || frame[0] != 0xFF || frame[1] != 0xD8
            || frame[len - 2] != 0xFF || frame[len - 1] != 0xD9)
        return 0;
    return 1;
}

int cf_jpg_write(const struct cf_sink *f, const unsigned char CAMF_HUGE *frame, unsigned long len)
{
    if (!cf_jpg_valid(frame, len))
        return CF_E_JPG;
    if (wr(f, frame, len))
        return CF_E_IO;
    return CF_OK;
}

#ifndef CF_NO_STDIO
static int stdio_write(void *ctx, const unsigned char *p, unsigned len)
{
    return fwrite(p, 1, len, ctx) != len || ferror((FILE *)ctx);
}

int cf_bmp_save(FILE *f, const unsigned char CAMF_HUGE *frame, unsigned long len,
                unsigned w, unsigned h, int fmt, unsigned char *row)
{
    struct cf_sink sink;
    sink.write = stdio_write;
    sink.ctx = f;
    return cf_bmp_write(&sink, frame, len, w, h, fmt, row);
}

int cf_jpg_save(FILE *f, const unsigned char CAMF_HUGE *frame, unsigned long len)
{
    struct cf_sink sink;
    sink.write = stdio_write;
    sink.ctx = f;
    return cf_jpg_write(&sink, frame, len);
}
#endif
