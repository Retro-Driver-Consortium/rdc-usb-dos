/* rdcucamc.c - the camera program's parts that call nothing of Windows (roadmap
   Phase 9, task 9.2; design record 0036, section 6): the command line's options, a
   file's name, the end of a saved file, the little-endian words and the DIB and AVI
   headers, the colour conversion and the preview's geometry, shared with
   tests/wintools/camtest.c.
   From WINUSB 1.4-pre's src/win/wincam.c (WINCAM.EXE), SHA-256
   e6535b8fad94543d4742aee381d266d7fae98b3dcc11f26f4d1ebd9142110303, which carries
   no notice of its own; its lines placed by scripts/arrival/camprog-ranges.json. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "rdcucamc.h"

/* color conversion: YUY2 / NV12 (BT.601, 16..235) */
static short ytab[256], vrt[256], ugt[256], vgt[256], ubt[256];
static unsigned char clampt[1024];

/* the dither's tables, written by cam_tables and read by the preview */
unsigned char cam_dith[16][256];
signed char cam_bayer4[16];

unsigned char cam_clamp(int v)
{
    return clampt[(v) + 384];
}

const unsigned char cam_vga[16][3] = {
    { 0, 0, 0 }, { 128, 0, 0 }, { 0, 128, 0 }, { 128, 128, 0 }, { 0, 0, 128 }, { 128, 0, 128 }, { 0, 128, 128 },
    { 192, 192, 192 }, { 128, 128, 128 }, { 255, 0, 0 }, { 0, 255, 0 }, { 255, 255, 0 }, { 0, 0, 255 },
    { 255, 0, 255 }, { 0, 255, 255 }, { 255, 255, 255 }
};

void cam_tables(unsigned char *vga_lut)
{
    int i, k;
    static const unsigned char bayer[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
    for (i = 0; i < 256; i++) {
        long y = i - 16, c = i - 128;
        ytab[i] = (short)((y * 76284L + 32768L) >> 16);        /* 1.164 */
        vrt[i] = (short)((c * 104597L + 32768L) >> 16);        /* 1.596 */
        ugt[i] = (short)((-c * 25675L + 32768L) >> 16);        /* 0.392 */
        vgt[i] = (short)((-c * 53279L + 32768L) >> 16);        /* 0.813 */
        ubt[i] = (short)((c * 132201L + 32768L) >> 16);        /* 2.017 */
    }
    for (i = 0; i < 1024; i++) clampt[i] = (unsigned char)(i < 384 ? 0 : i > 384 + 255 ? 255 : i - 384);
    /* 16 colors: nearest VGA color of each 4-bit RGB, dither offsets */
    if (vga_lut)
        for (i = 0; i < 4096; i++) {
            int r = (i >> 8) * 17, g = ((i >> 4) & 15) * 17, b = (i & 15) * 17, c, best = 0;
            long bd = 0x7FFFFFFFL;
            for (c = 0; c < 16; c++) {
                long dr = r - cam_vga[c][0], dg = g - cam_vga[c][1], db = b - cam_vga[c][2];
                long d = dr * dr * 3 + dg * dg * 4 + db * db * 2;
                if (d < bd) {
                    bd = d;
                    best = c;
                }
            }
            vga_lut[i] = (unsigned char)best;
        }
    for (k = 0; k < 16; k++) cam_bayer4[k] = (signed char)((bayer[k] - 8) * 3);
    /* ordered dither to 6 levels per channel (8-bit displays) */
    for (k = 0; k < 16; k++)
        for (i = 0; i < 256; i++) {
            int v = (i * 5 * 16 + bayer[k] * 255 / 1) / (255 * 16);
            cam_dith[k][i] = (unsigned char)(v > 5 ? 5 : v);
        }
}

void cam_yuv_row(unsigned char *o, const unsigned char *py, const unsigned char *puv, int w,
                    int yuy2)
{
    int x;
    for (x = 0; x < w; x += 2, o += 6) {
        int y0, y1, u, v, r, g, b;
        if (yuy2) {
            y0 = ytab[py[0]];
            u = py[1];
            y1 = ytab[py[2]];
            v = py[3];
            py += 4;
        } else {
            y0 = ytab[py[0]];
            y1 = ytab[py[1]];
            py += 2;
            u = puv[0];
            v = puv[1];
            puv += 2;
        }
        r = vrt[v];
        g = ugt[u] + vgt[v];
        b = ubt[u];
        o[0] = CLP(y0 + b);
        o[1] = CLP(y0 + g);
        o[2] = CLP(y0 + r);
        if (x + 1 < w) {
            o[3] = CLP(y1 + b);
            o[4] = CLP(y1 + g);
            o[5] = CLP(y1 + r);
        }
    }
}

int cam_raw_ok(int yuy2, long w, long h, unsigned long framelen)
{
    unsigned long need;
    if (w < 1 || w > CAM_RAWW || h < 1 || h > CAM_RAWH) return 0;
    if ((w & 1) || (!yuy2 && (h & 1))) return 0;   /* a pair of pixels shares its chroma */
    need = (unsigned long)w * (unsigned long)h;
    need = yuy2 ? need * 2UL : need * 3UL / 2UL;
    return need <= framelen;
}

unsigned long cam_frame_us(unsigned long ms, unsigned long frames)
{
    unsigned long n;
    if (frames < 2 || !ms) return 0;
    n = frames - 1;
    return ms / n * 1000UL + ms % n * 1000UL / n;
}

/* the preview's geometry for a w x h frame in an aw x ah area: the scale down (pk),
   the scale up (pf) only where it is not scaled down, and a strip's rows */
void cam_layout(int w, int h, int aw, int ah, int bpp, struct cam_layout *l)
{
    int pk = 1, pf = 1;
    unsigned stride, spr;
    /* no picture, or no area to show it in (a minimized window has none): no preview,
       but the scales stay at least 1, since the program divides a frame's size by pk
       and steps its rows by it; its test for a preview is pw, not pk */
    if (w <= 0 || h <= 0 || aw <= 0 || ah <= 0) {
        l->pk = l->pf = 1;
        l->pw = l->ph = 0;
        l->stride = l->spr = 0;
        return;
    }
    while ((w / pk > aw || h / pk > ah) && pk < 16) pk++;
    while (pk == 1 && w * (pf + 1) <= aw && h * (pf + 1) <= ah && pf < 4) pf++;
    stride = (unsigned)(((((long)(w / pk) * bpp + 7) / 8) + 3) & ~3L);
    if (!stride) stride = 4;
    spr = CAM_STRIPMAX / stride;
    if (!spr) spr = 1;
    l->pk = pk;
    l->pf = pf;
    l->pw = w / pk;
    l->ph = h / pk;
    l->stride = stride;
    l->spr = spr;
}

void cam_put16(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}

void cam_put32(unsigned char *p, unsigned long v)
{
    cam_put16(p, (unsigned)v);
    cam_put16(p + 2, (unsigned)(v >> 16));
}

/* a file name <folder>\<base>NNN.<ext>, cut where the buffer is too small */
void cam_name(char *out, unsigned size, const char *folder, const char *base,
              const char *ext, int n)
{
    static const char digits[] = "0123456789";
    char num[4];
    unsigned l = 0;
    int k;
    if (n < 0 || n > 999) n = 999;
    if (!size) return;
    size--;
    for (k = 0; folder[k] && l < size; k++) out[l++] = folder[k];
    if (l && out[l - 1] != '\\' && out[l - 1] != ':' && l < size) out[l++] = '\\';
    for (k = 0; base[k] && l < size; k++) out[l++] = base[k];
    num[0] = digits[n / 100 % 10];
    num[1] = digits[n / 10 % 10];
    num[2] = digits[n % 10];
    num[3] = 0;
    for (k = 0; num[k] && l < size; k++) out[l++] = num[k];
    if (l < size) out[l++] = '.';
    for (k = 0; ext[k] && l < size; k++) out[l++] = ext[k];
    out[l] = 0;
}

/* the end of a saved file: the stream's remaining bytes are written as it closes, so
   a close that fails is a failed save; an error seen before it is kept */
int cam_save_close(FILE *f, int err)
{
    if (ferror(f)) err = 1;
    if (fclose(f) != 0) err = 1;
    return err ? -1 : 0;
}

/* a bounded text: a byte is kept back for the zero, so nothing is written past size - 1 */
struct ctext {
    char *p;
    unsigned size, n;
};

static void cput(struct ctext *t, char c)
{
    if (t->n + 1 < t->size) t->p[t->n++] = c;
}

static void cstr(struct ctext *t, const char *s)
{
    while (*s) cput(t, *s++);
}

static void cnum(struct ctext *t, unsigned long v, int width, int neg)
{
    char d[24];
    int k = 0;
    do {
        d[k++] = (char)('0' + (int)(v % 10));
        v /= 10;
    } while (v);
    if (neg) width--;               /* the sign counts in the width, as printf's does */
    while (k < width && k < (int)sizeof(d) - 1) d[k++] = '0';
    if (neg) d[k++] = '-';
    while (k) cput(t, d[--k]);
}

unsigned cam_format(char *out, unsigned size, const char *fmt, ...)
{
    struct ctext t;
    va_list ap;
    int lng, width;
    if (!size) return 0;
    t.p = out;
    t.size = size;
    t.n = 0;
    va_start(ap, fmt);
    while (*fmt) {
        char c = *fmt++;
        if (c != '%') {
            cput(&t, c);
            continue;
        }
        if (*fmt == '%') {
            fmt++;
            cput(&t, '%');
            continue;
        }
        lng = 0;
        width = 0;
        while (*fmt >= '0' && *fmt <= '9') width = width * 10 + (*fmt++ - '0');
        if (*fmt == 'l') {
            lng = 1;
            fmt++;
        }
        c = *fmt;
        if (c) fmt++;
        switch (c) {
        case 's':
            cstr(&t, va_arg(ap, const char *));
            break;
        case 'c':
            cput(&t, (char)va_arg(ap, int));
            break;
        case 'd':
            if (lng) {
                long lv = va_arg(ap, long);
                if (lv < 0) cnum(&t, (unsigned long)(-(lv + 1)) + 1, width, 1);
                else cnum(&t, (unsigned long)lv, width, 0);
            } else {
                int iv = va_arg(ap, int);
                if (iv < 0) cnum(&t, (unsigned long)(-(iv + 1)) + 1, width, 1);
                else cnum(&t, (unsigned long)iv, width, 0);
            }
            break;
        case 'u':
            if (lng) cnum(&t, va_arg(ap, unsigned long), width, 0);
            else cnum(&t, (unsigned long)va_arg(ap, unsigned int), width, 0);
            break;
        default:                    /* an unknown specifier is kept as it is */
            cput(&t, '%');
            if (c) cput(&t, c);
            break;
        }
    }
    va_end(ap);
    out[t.n] = 0;
    return t.n;
}

void cam_dib_header(unsigned char *b, int w, int h, unsigned long comp)
{
    memset(b, 0, 40);
    cam_put32(b, 40);
    cam_put32(b + 4, (unsigned long)w);
    cam_put32(b + 8, (unsigned long)h);
    cam_put16(b + 12, 1);
    cam_put16(b + 14, 24);
    cam_put32(b + 16, comp);
    cam_put32(b + 20, comp ? (unsigned long)w * h * 3 : (unsigned long)cam_stride(w) * (unsigned long)h);
}

/* a 24-bit row's bytes, padded to a multiple of 4 */
unsigned cam_stride(int w)
{
    return (unsigned)(((unsigned long)w * 3 + 3) & ~3UL);
}

void cam_avi_header(unsigned char *b, const struct cam_avi *a)
{
    unsigned long us = a->us, len = a->frames;
    int w = a->w, h = a->h;
    memset(b, 0, CAM_AVI_HDR);
    memcpy(b, "RIFF", 4);
    cam_put32(b + 4, CAM_AVI_HDR - 8 + a->bytes + (a->frames ? 8 + a->frames * 16 : 8));
    memcpy(b + 8, "AVI LIST", 8);
    cam_put32(b + 16, 192);
    memcpy(b + 20, "hdrlavih", 8);
    cam_put32(b + 28, 56);
    cam_put32(b + 32, us);                                      /* dwMicroSecPerFrame */
    cam_put32(b + 36, a->maxchunk / (us / 1000 + 1) * 1000);    /* dwMaxBytesPerSec */
    cam_put32(b + 44, 0x10);                                    /* AVIF_HASINDEX */
    cam_put32(b + 48, len);
    cam_put32(b + 56, 1);                                       /* streams */
    cam_put32(b + 60, a->maxchunk);
    cam_put32(b + 64, (unsigned long)w);
    cam_put32(b + 68, (unsigned long)h);
    memcpy(b + 88, "LIST", 4);
    cam_put32(b + 92, 116);
    memcpy(b + 96, "strlstrh", 8);
    cam_put32(b + 104, 56);
    memcpy(b + 108, "vids", 4);
    memcpy(b + 112, a->mjpg ? "MJPG" : "DIB ", 4);
    cam_put32(b + 128, us);                                     /* dwScale */
    cam_put32(b + 132, 1000000UL);                              /* dwRate */
    cam_put32(b + 140, len);
    cam_put32(b + 144, a->maxchunk);
    cam_put32(b + 148, 0xFFFFFFFFUL);                           /* dwQuality */
    cam_put16(b + 160, (unsigned)w);
    cam_put16(b + 162, (unsigned)h);
    memcpy(b + 164, "strf", 4);
    cam_put32(b + 168, 40);
    cam_dib_header(b + 172, w, h, a->mjpg ? 0x47504A4DUL : 0);   /* 'MJPG' */
    memcpy(b + 212, "LIST", 4);
    cam_put32(b + 216, 4 + a->bytes);
    memcpy(b + 220, "movi", 4);
}


void cam_parse(const char *p, struct cam_opts *o)
{
    char w[16];
    int n;
    for (;;) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        for (n = 0; *p && *p != ' ' && *p != '\t'; p++)
            if (n < (int)sizeof(w) - 1) w[n++] = *p >= 'a' && *p <= 'z' ? (char)(*p - 32) : *p;
        w[n] = 0;
        if (!strcmp(w, "/SNAP")) o->snap = 1;
        else if (!strcmp(w, "/QUIT")) o->quit = 1;
        else if (!strcmp(w, "/MODE") || !strcmp(w, "/REC")) {
            int v = 0, rec = w[1] == 'R';
            while (*p == ' ' || *p == '\t') p++;
            while (*p >= '0' && *p <= '9') {
                int d = *p++ - '0';
                v = v > (32767 - d) / 10 ? 32767 : v * 10 + d;     /* a 16-bit int stays whole */
            }
            /* a number with other characters joined to it is no number: passed over */
            if (*p && *p != ' ' && *p != '\t' && *p != '/') continue;
            if (rec) o->rec = v > 0 ? v : 10;
            else o->mode = v;
        }
    }
}

/* a comes before b: a larger picture, at one size Motion-JPEG, else the first listed */
static int cam_before(const struct rdcu_cammode *m, int a, int b)
{
    unsigned long x = (unsigned long)m[a].w * m[a].h, y = (unsigned long)m[b].w * m[b].h;
    int j = m[a].type == RDCU_CAM_MJPEG, k = m[b].type == RDCU_CAM_MJPEG;
    if (x != y) return x > y;
    if (j != k) return j;
    return a < b;
}

int cam_first_mode(const struct rdcu_cammode *m, int n, unsigned widest)
{
    int i, first = -1;
    for (i = 0; i < n; i++)
        if (m[i].maxsize && m[i].w <= widest && (first < 0 || cam_before(m, i, first)))
            first = i;
    return first;
}

int cam_next_mode(const struct rdcu_cammode *m, int n, int at, unsigned widest)
{
    int i, next = -1;
    for (i = 0; i < n; i++)
        if (m[i].maxsize && m[i].w <= widest && cam_before(m, at, i) && (next < 0 || cam_before(m, i, next)))
            next = i;
    return next;
}
