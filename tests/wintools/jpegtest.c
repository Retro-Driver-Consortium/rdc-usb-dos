/* jpegtest.c - the host test of the camera program's baseline JPEG decoder
   (src/wintools/rdcujpeg.c; roadmap Phase 9): the baseline frames of jpegvec.inc, one or
   three components, the standard Huffman tables carried by the decoder where a frame has
   none, restart intervals, a frame in pieces, rows and pixels stepped over, and the
   refusals (a progressive frame, a buffer that is no JPEG).

   Modelled on WINUSB 1.4-pre's src/nt/test/host/cam/tjpeg.c, which decodes a file and
   writes a PPM; here the frames and the expected rows are in the test, so that it runs
   with no file and no reference decoder.

   Written new in rdc-usb-dos; test code, not a driver of this project.

   Built for the build host and run by scripts/build.ps1 and scripts/build.sh; a failure
   stops the build. Usage: jpegtest. Exit 0 when every check passes, 1 otherwise. */
#include <stdio.h>
#include <string.h>
#include "rdcujpeg.h"
#include "jpegvec.inc"

static int checks, fails;

static void check(int cond, const char *what, int line)
{
    checks++;
    if (!cond) {
        fails++;
        printf("FAIL jpegtest.c:%d: %s\n", line, what);
    }
}
#define CHECK(c, w) check((c) != 0, (w), __LINE__)

#define MAXW        32
#define MAXROWS     32

struct sink {
    unsigned char row[MAXROWS][MAXW * 3];
    int got[MAXROWS];
    int npix;                   /* the pixels a row holds: every xstep-th of the frame's */
    int all;
};

static int npixels(int w, int xs)
{
    return (w + xs - 1) / xs;
}

static void rowfn(void *ctx, int y, const unsigned char FAR *bgr)
{
    struct sink *s = (struct sink *)ctx;
    int n = s->npix * 3;
    if (y < 0 || y >= MAXROWS || n > (int)sizeof(s->row[0]))
        return;
    memcpy(s->row[y], bgr, (size_t)n);
    s->got[y] = n;
    s->all++;
}

static void sink_init(struct sink *s, int w, int xstep)
{
    memset(s, 0, sizeof(*s));
    s->npix = npixels(w, xstep);
}

/* the frame as one piece */
static void in_one(struct jin *in, const unsigned char *frame, unsigned long size,
                   int ystep, int xstep)
{
    memset(in, 0, sizeof(*in));
    in->p = frame;
    in->left = (unsigned)size;
    in->size = size;
    in->ystep = ystep;
    in->xstep = xstep;
}

struct pieces {
    const unsigned char *frame;
    unsigned long size, pos;
    unsigned piece;
};

/* the frame in pieces of 'piece' bytes, through the input's more() */
static int more_pieces(struct jin *in)
{
    struct pieces *p = (struct pieces *)in->ctx;
    unsigned long k;
    if (in->pos >= in->size)
        return 0;
    k = in->size - in->pos;
    if (k > p->piece)
        k = p->piece;
    in->p = p->frame + in->pos;
    in->left = (unsigned)k;
    return 1;
}

static void in_pieces(struct jin *in, struct pieces *p, const unsigned char *frame,
                      unsigned long size, unsigned long piece, int ystep, int xstep)
{
    memset(in, 0, sizeof(*in));
    p->frame = frame;
    p->size = size;
    p->pos = 0;
    p->piece = (unsigned)piece;
    in->ctx = p;
    in->size = size;
    in->more = more_pieces;
    in->ystep = ystep;
    in->xstep = xstep;
}

/* every row the decoder gave, and only those asked for, against the expected rows */
static void check_image(const char *what, struct sink *s, const unsigned char *want,
                        int w, int h, int ystep, int xstep)
{
    int y, x, n = npixels(w, xstep);
    char label[96];
    for (y = 0; y < h; y++) {
        sprintf(label, "%s: row %d", what, y);
        if (ystep > 1 && y % ystep) {
            check(s->got[y] == 0, label, __LINE__);
            continue;
        }
        check(s->got[y] == n * 3, label, __LINE__);
        if (s->got[y] != n * 3)
            continue;
        for (x = 0; x < n; x++)
            if (memcmp(s->row[y] + x * 3, want + (y * w + x * xstep) * 3, 3)) {
                check(0, label, __LINE__);
                break;
            }
        if (x == n)
            check(1, label, __LINE__);
    }
}

/* the rows of a frame whose inverse DCT is the mathematical one, within tol */
static void check_image_tol(const char *what, struct sink *s, const unsigned char *want,
                            int w, int h, int tol)
{
    int y, x, n = npixels(w, 1);
    char label[96];
    for (y = 0; y < h; y++) {
        sprintf(label, "%s: row %d", what, y);
        check(s->got[y] == n * 3, label, __LINE__);
        if (s->got[y] != n * 3)
            continue;
        for (x = 0; x < n * 3; x++)
            if (s->row[y][x] > want[y * w * 3 + x] + tol ||
                    s->row[y][x] + tol < want[y * w * 3 + x]) {
                check(0, label, __LINE__);
                break;
            }
        if (x == n * 3)
            check(1, label, __LINE__);
    }
}

/* altered copies of jpg_grey8 and jpg_rst, made at run time: the frame in ed[], its
   length edn */
static unsigned char ed[(sizeof(jpg_grey8) > sizeof(jpg_rst) ? sizeof(jpg_grey8) : sizeof(jpg_rst)) + 16];
static unsigned edn;

/* the offset of the first marker 0xFF m in the frame, -1 when none */
static int find_marker(const unsigned char *f, unsigned n, int m)
{
    unsigned i;
    for (i = 0; i + 1 < n; i++)
        if (f[i] == 0xFF && f[i + 1] == m)
            return (int)i;
    return -1;
}

static void ed_from(const unsigned char *f, unsigned n)
{
    memcpy(ed, f, n);
    edn = n;
}

static void ed_start(void)
{
    ed_from(jpg_grey8, sizeof(jpg_grey8));
}

/* k bytes taken out at offset at */
static void ed_cut(unsigned at, unsigned k)
{
    memmove(ed + at, ed + at + k, edn - at - k);
    edn -= k;
}

/* k bytes of b put in at offset at */
static void ed_put(unsigned at, const unsigned char *b, unsigned k)
{
    memmove(ed + at + k, ed + at, edn - at);
    memcpy(ed + at, b, k);
    edn += k;
}

/* the altered frame decoded: its result, and the rows given in s */
static int ed_decode_w(struct sink *s, int w)
{
    struct jin in;
    sink_init(s, w, 1);
    in_one(&in, ed, edn, 1, 1);
    return jpg_decode(&in, rowfn, s);
}

static int ed_decode(struct sink *s)
{
    struct jin in;
    sink_init(s, 8, 1);
    in_one(&in, ed, edn, 1, 1);
    return jpg_decode(&in, rowfn, s);
}

/* bits into a frame's entropy data, most significant first, a 0xFF byte stuffed with 0 */
struct bitw {
    unsigned char *f;
    unsigned n;
    unsigned long acc;
    int nb;
};

static void putbits(struct bitw *w, unsigned long v, int len)
{
    while (len--) {
        w->acc = (w->acc << 1) | ((v >> len) & 1);
        if (++w->nb == 8) {
            w->f[w->n++] = (unsigned char)w->acc;
            if ((w->acc & 0xFF) == 0xFF)
                w->f[w->n++] = 0;
            w->acc = 0;
            w->nb = 0;
        }
    }
}

/* a grey 8 by 8 frame with no DHT (so the standard tables), every quantizer 32, DC 0 and all
   63 AC coefficients +1023: the standard luminance code of run 0 size 10 is the 16 bits
   FF83h, DC category 0 the 2 bits 00. Unbounded, its coefficients 32,736 take the inverse
   DCT's second pass past a 32-bit long. Its length; f holds at least 600 bytes */
static unsigned acmax(unsigned char *f)
{
    static const unsigned char head[7] = { 0xFF, 0xD8, 0xFF, 0xDB, 0x00, 0x43, 0x00 };
    static const unsigned char sos[23] = {
        0xFF, 0xC0, 0x00, 0x0B, 0x08, 0x00, 0x08, 0x00, 0x08, 0x01, 0x01, 0x11, 0x00,
        0xFF, 0xDA, 0x00, 0x08, 0x01, 0x01, 0x00, 0x00, 0x3F, 0x00 };
    struct bitw w;
    int i;
    memcpy(f, head, sizeof(head));
    memset(f + sizeof(head), 32, 64);
    memcpy(f + sizeof(head) + 64, sos, sizeof(sos));
    w.f = f;
    w.n = sizeof(head) + 64 + sizeof(sos);
    w.acc = 0;
    w.nb = 0;
    putbits(&w, 0, 2);
    for (i = 0; i < 63; i++) {
        putbits(&w, 0xFF83UL, 16);
        putbits(&w, 1023, 10);
    }
    if (w.nb)
        putbits(&w, 0xFF, 8 - w.nb);
    f[w.n++] = 0xFF;
    f[w.n++] = 0xD9;
    return w.n;
}

/* a grey frame of 1 or 2 blocks (8 or 16 by 8), no DHT, every quantizer 1, each block's DC
   difference +2047 (category 11, the 9 bits 1FEh, then 11 bits of 1) and end of block
   (1010): with two, the second block's DC prediction is 4,094, past an 8-bit image's 11
   bits. Its length; f holds at least 120 bytes */
static unsigned dcover(unsigned char *f, int blocks)
{
    static const unsigned char head[7] = { 0xFF, 0xD8, 0xFF, 0xDB, 0x00, 0x43, 0x00 };
    static const unsigned char sos[23] = {
        0xFF, 0xC0, 0x00, 0x0B, 0x08, 0x00, 0x08, 0x00, 0x10, 0x01, 0x01, 0x11, 0x00,
        0xFF, 0xDA, 0x00, 0x08, 0x01, 0x01, 0x00, 0x00, 0x3F, 0x00 };
    struct bitw w;
    int i;
    memcpy(f, head, sizeof(head));
    memset(f + sizeof(head), 1, 64);
    memcpy(f + sizeof(head) + 64, sos, sizeof(sos));
    f[sizeof(head) + 64 + 8] = (unsigned char)(8 * blocks);     /* the width's low byte */
    w.f = f;
    w.n = sizeof(head) + 64 + sizeof(sos);
    w.acc = 0;
    w.nb = 0;
    for (i = 0; i < blocks; i++) {
        putbits(&w, 0x1FE, 9);
        putbits(&w, 2047, 11);
        putbits(&w, 0xA, 4);
    }
    if (w.nb)
        putbits(&w, 0xFF, 8 - w.nb);
    f[w.n++] = 0xFF;
    f[w.n++] = 0xD9;
    return w.n;
}

/* the altered copies of jpg_grey8 the decoder must refuse, and the ones it must take */
static void malformed(void)
{
    static const unsigned char dri4[6] = { 0xFF, 0xDD, 0x00, 0x04, 0x00, 0x00 };
    static const unsigned char dri5[7] = { 0xFF, 0xDD, 0x00, 0x05, 0x00, 0x00, 0x00 };
    static const unsigned char zero[1] = { 0x00 };
    static const unsigned char ff[1] = { 0xFF };
    struct sink s;
    int sof, sos, eoi, ent;

    ed_start();
    sof = find_marker(ed, edn, 0xC0);
    sos = find_marker(ed, edn, 0xDA);
    eoi = find_marker(ed, edn, 0xD9);
    CHECK(sof > 0 && sos > sof && eoi > sos, "grey 8 by 8: its SOF, SOS and EOI found");
    if (sof <= 0 || sos <= sof || eoi <= sos)
        return;
    ent = sos + 2 + ed[sos + 3];        /* the first entropy byte after the SOS header */
    CHECK(ent + 1 == eoi && ed[sos + 3] == 8 && ed[sof + 3] == 11, "grey 8 by 8: one entropy byte");

    /* the copy unaltered, through the same path: decoded, every row */
    CHECK(ed_decode(&s) == JPG_OK && s.all == 8, "the copy: decoded");
    check_image("the copy", &s, bgr_grey8, 8, 8, 1, 1);

    /* a scan naming Huffman tables 2, which no DHT defined, with and without its
       entropy byte; tables 4 do not exist */
    ed_start();
    ed[sos + 6] = 0x22;
    CHECK(ed_decode(&s) == JPG_BAD && s.all == 0, "undefined tables 2: refused");
    ed_cut((unsigned)ent, 1);
    CHECK(ed_decode(&s) == JPG_BAD && s.all == 0, "undefined tables 2, no entropy: refused");
    ed_start();
    ed[sos + 6] = 0x02;
    CHECK(ed_decode(&s) == JPG_BAD && s.all == 0, "undefined AC table 2: refused");
    ed_start();
    ed[sos + 6] = 0x40;
    CHECK(ed_decode(&s) == JPG_BAD && s.all == 0, "DC table 4: refused");
    ed_start();
    ed[sos + 6] = 0x05;
    CHECK(ed_decode(&s) == JPG_BAD && s.all == 0, "AC table 5: refused");

    /* SOF, SOS and DRI lengths one past their fields */
    ed_start();
    ed[sof + 3] = 12;
    CHECK(ed_decode(&s) == JPG_BAD && s.all == 0, "SOF one byte long: refused");
    ed_start();
    ed[sos + 3] = 9;
    CHECK(ed_decode(&s) == JPG_BAD && s.all == 0, "SOS one byte long: refused");
    ed_start();
    ed_put((unsigned)sos, dri5, sizeof(dri5));
    CHECK(ed_decode(&s) == JPG_BAD && s.all == 0, "DRI one byte long: refused");
    ed_start();
    ed_put((unsigned)sos, dri4, sizeof(dri4));
    CHECK(ed_decode(&s) == JPG_OK && s.all == 8, "DRI of its length, interval 0: decoded");

    /* one component sampled 2 by 2: still one block an MCU in raster order, so the grey
       frames (one block, two blocks, and two with a restart between them) decode as at
       1 by 1 */
    ed_start();
    ed[sof + 11] = 0x22;
    CHECK(ed_decode(&s) == JPG_OK && s.all == 8, "grey 8 by 8 sampled 2 by 2: decoded");
    check_image("grey 8 by 8 sampled 2 by 2", &s, bgr_grey8, 8, 8, 1, 1);
    {
        int f2;
        ed_from(jpg_grey16, sizeof(jpg_grey16));
        f2 = find_marker(ed, edn, 0xC0);
        CHECK(f2 > 0 && ed[f2 + 9] == 1 && ed[f2 + 11] == 0x11, "grey 16 by 8: one component, 1 by 1");
        if (f2 > 0) {
            ed[f2 + 11] = 0x22;
            CHECK(ed_decode_w(&s, 16) == JPG_OK && s.all == 8, "grey 16 by 8 sampled 2 by 2: decoded");
            check_image("grey 16 by 8 sampled 2 by 2", &s, bgr_grey16, 16, 8, 1, 1);
        }
        ed_from(jpg_rst, sizeof(jpg_rst));
        f2 = find_marker(ed, edn, 0xC0);
        CHECK(f2 > 0 && ed[f2 + 9] == 1 && ed[f2 + 11] == 0x11, "restart: one component, 1 by 1");
        if (f2 > 0) {
            ed[f2 + 11] = 0x22;
            CHECK(ed_decode_w(&s, 16) == JPG_OK && s.all == 8, "restart sampled 2 by 2: decoded");
            check_image("restart sampled 2 by 2", &s, bgr_rst, 16, 8, 1, 1);
        }
        ed_start();
    }

    /* a frame taller than 8,192 rows is not taken (the rows' numbers in a 16-bit int) */
    ed_start();
    ed[sof + 5] = 0x20;
    ed[sof + 6] = 0x01;
    CHECK(ed_decode(&s) == JPG_UNSUP && s.all == 0, "8,193 rows: not taken");

    /* a sequential scan's Ss, Se and Ah/Al are 0, 63 and 0 */
    ed_start();
    ed[sos + 7] = 1;
    CHECK(ed_decode(&s) == JPG_BAD && s.all == 0, "Ss 1: refused");
    ed_start();
    ed[sos + 8] = 62;
    CHECK(ed_decode(&s) == JPG_BAD && s.all == 0, "Se 62: refused");
    ed_start();
    ed[sos + 9] = 0x10;
    CHECK(ed_decode(&s) == JPG_BAD, "Ah 1: refused");

    /* the end: a real EOI after the last block, nothing else */
    ed_start();
    ed[eoi + 1] = 0xD0;
    CHECK(ed_decode(&s) == JPG_BAD, "EOI replaced by RST0: refused");
    ed_start();
    ed_cut((unsigned)eoi + 1, 1);
    CHECK(ed_decode(&s) == JPG_BAD, "a lone 0xFF in place of EOI: refused");
    ed_start();
    ed_cut((unsigned)eoi, 2);
    CHECK(ed_decode(&s) == JPG_BAD, "no EOI: refused");
    ed_start();
    ed[eoi + 1] = 0xC4;
    CHECK(ed_decode(&s) == JPG_BAD, "EOI replaced by DHT: refused");
    ed_start();
    ed_put((unsigned)eoi, zero, 1);
    CHECK(ed_decode(&s) == JPG_BAD, "a data byte past the last block: refused");
    ed_start();
    ed_put((unsigned)eoi, ff, 1);
    CHECK(ed_decode(&s) == JPG_OK && s.all == 8, "a fill byte before EOI: decoded");

    /* the quantization tables: the component's table not defined (no DQT, or SOF naming
       table 1), out of range (SOF naming 4, DQT defining 4), or a quantizer of 0 */
    {
        int dqt;
        ed_start();
        dqt = find_marker(ed, edn, 0xDB);
        CHECK(dqt > 0 && ed[dqt + 2] == 0 && ed[dqt + 3] == 0x43 && ed[dqt + 4] == 0x00,
              "grey 8 by 8: one 8-bit DQT of table 0");
        if (dqt > 0) {
            ed_cut((unsigned)dqt, 2 + 0x43);
            CHECK(ed_decode(&s) == JPG_BAD && s.all == 0, "no DQT: refused");
            ed_start();
            ed[sof + 12] = 1;
            CHECK(ed_decode(&s) == JPG_BAD && s.all == 0, "SOF naming quantization table 1: refused");
            ed_start();
            ed[sof + 12] = 4;
            CHECK(ed_decode(&s) == JPG_BAD && s.all == 0, "SOF naming quantization table 4: refused");
            ed_start();
            ed[dqt + 4] = 0x04;
            CHECK(ed_decode(&s) == JPG_BAD && s.all == 0, "DQT defining table 4: refused");
            ed_start();
            ed[dqt + 5] = 0;
            CHECK(ed_decode(&s) == JPG_BAD && s.all == 0, "a quantizer of 0: refused");
        }
    }

    /* a restart interval ends at its last byte: a data byte before RST0 is refused, a
       fill byte before it taken */
    {
        int rst;
        ed_from(jpg_rst, sizeof(jpg_rst));
        CHECK(ed_decode_w(&s, 16) == JPG_OK && s.all == 8, "restart copy: decoded");
        rst = find_marker(ed, edn, 0xD0);
        CHECK(rst > 0, "restart copy: its RST0 found");
        if (rst > 0) {
            ed_put((unsigned)rst, zero, 1);
            CHECK(ed_decode_w(&s, 16) == JPG_BAD, "a data byte before RST0: refused");
            ed_from(jpg_rst, sizeof(jpg_rst));
            ed_put((unsigned)rst, ff, 1);
            CHECK(ed_decode_w(&s, 16) == JPG_OK && s.all == 8, "a fill byte before RST0: decoded");
        }
    }

    /* coefficients past an 8-bit image's: the block of acmax(), its AC coefficients held to
       2047, decoded to the rows the inverse DCT gives those (its own arithmetic, which then
       stays within a 32-bit long: a long that wrapped would give other rows) */
    {
        static const unsigned char want[8][8] = {
            { 255, 0, 255, 0, 255, 0, 255, 255 }, { 0, 255, 0, 168, 0, 0, 0, 0 },
            { 255, 0, 255, 0, 233, 0, 82, 0 },    { 0, 168, 0, 0, 0, 0, 0, 0 },
            { 255, 0, 233, 0, 67, 0, 0, 0 },      { 0, 0, 0, 0, 0, 0, 0, 0 },
            { 255, 0, 82, 0, 0, 0, 0, 0 },        { 255, 0, 0, 0, 0, 0, 0, 0 }
        };
        static unsigned char big[600];
        struct jin in;
        int y, x, same = 1;
        unsigned n = acmax(big);
        CHECK(n > 200 && n < sizeof(big), "the large coefficients' frame made");
        sink_init(&s, 8, 1);
        in_one(&in, big, n, 1, 1);
        CHECK(jpg_decode(&in, rowfn, &s) == JPG_OK && s.all == 8, "large coefficients: decoded");
        for (y = 0; y < 8; y++)
            for (x = 0; x < 24; x++)
                if (s.row[y][x] != want[y][x / 3])
                    same = 0;
        CHECK(same, "large coefficients: the bounded block's rows");
        n = dcover(big, 2);
        CHECK(n > 100 && n < 120, "the DC walk's frame made");
        sink_init(&s, 16, 1);
        in_one(&in, big, n, 1, 1);
        CHECK(jpg_decode(&in, rowfn, &s) == JPG_BAD && s.all == 0, "a DC prediction of 4,094: refused");
        n = dcover(big, 1);                      /* one block: DC 2,047, the edge, taken */
        sink_init(&s, 8, 1);
        in_one(&in, big, n, 1, 1);
        CHECK(jpg_decode(&in, rowfn, &s) == JPG_OK && s.all == 8 && s.row[0][0] == 255,
              "a DC prediction of 2,047: decoded, white");
    }

    /* fields of 0x8000 and above read whole (a 16-bit int would make them negative): a
       COM segment of 32,768 bytes skipped, and a restart interval of 32,768 */
    {
        static unsigned char longf[sizeof(jpg_grey8) + 32800];
        static const unsigned char dri[6] = { 0xFF, 0xDD, 0x00, 0x04, 0x80, 0x00 };
        struct jin in;
        unsigned n = 0;
        int at = find_marker(jpg_grey8, sizeof(jpg_grey8), 0xDA);
        if (at > 0) {
            memcpy(longf, jpg_grey8, (size_t)at);
            n = (unsigned)at;
            longf[n++] = 0xFF;
            longf[n++] = 0xFE;
            longf[n++] = 0x80;
            longf[n++] = 0x00;
            memset(longf + n, 'x', 32766);
            n += 32766;
            memcpy(longf + n, dri, sizeof(dri));
            n += sizeof(dri);
            memcpy(longf + n, jpg_grey8 + at, sizeof(jpg_grey8) - (unsigned)at);
            n += sizeof(jpg_grey8) - (unsigned)at;
        }
        CHECK(n == sizeof(jpg_grey8) + 32770 + 6, "the long segment's frame made");
        sink_init(&s, 8, 1);
        in_one(&in, longf, n, 1, 1);
        CHECK(jpg_decode(&in, rowfn, &s) == JPG_OK && s.all == 8, "a COM of 32,768 and Ri 32,768: decoded");
        check_image("a COM of 32,768 and Ri 32,768", &s, bgr_grey8, 8, 8, 1, 1);
    }
}

int main(void)
{
    struct jin in;
    struct pieces pc;
    struct sink s;
    int w, h, x, y;

    /* the frames and their information */
    in_one(&in, jpg_grey8, sizeof(jpg_grey8), 1, 1);
    w = h = 0;
    CHECK(jpg_info(&in, &w, &h) == JPG_OK && w == 8 && h == 8, "grey 8 by 8: its size");

    in_one(&in, jpg_grey16, sizeof(jpg_grey16), 1, 1);
    w = h = 0;
    CHECK(jpg_info(&in, &w, &h) == JPG_OK && w == 16 && h == 8, "grey 16 by 8: its size");

    in_one(&in, jpg_422, sizeof(jpg_422), 1, 1);
    w = h = 0;
    CHECK(jpg_info(&in, &w, &h) == JPG_OK && w == 16 && h == 8, "4:2:2: its size");

    in_one(&in, jpg_420, sizeof(jpg_420), 1, 1);
    w = h = 0;
    CHECK(jpg_info(&in, &w, &h) == JPG_OK && w == 16 && h == 16, "4:2:0: its size");

    /* the rows */
    sink_init(&s, 8, 1);
    in_one(&in, jpg_grey8, sizeof(jpg_grey8), 1, 1);
    CHECK(jpg_decode(&in, rowfn, &s) == JPG_OK, "grey 8 by 8: decoded");
    check_image("grey 8 by 8", &s, bgr_grey8, 8, 8, 1, 1);

    sink_init(&s, 16, 1);
    in_one(&in, jpg_grey16, sizeof(jpg_grey16), 1, 1);
    CHECK(jpg_decode(&in, rowfn, &s) == JPG_OK, "grey 16 by 8: decoded");
    check_image("grey 16 by 8", &s, bgr_grey16, 16, 8, 1, 1);

    sink_init(&s, 16, 1);
    in_one(&in, jpg_422, sizeof(jpg_422), 1, 1);
    CHECK(jpg_decode(&in, rowfn, &s) == JPG_OK, "4:2:2: decoded");
    check_image("4:2:2", &s, bgr_422, 16, 8, 1, 1);

    sink_init(&s, 16, 1);
    in_one(&in, jpg_420, sizeof(jpg_420), 1, 1);
    CHECK(jpg_decode(&in, rowfn, &s) == JPG_OK, "4:2:0: decoded");
    check_image("4:2:0", &s, bgr_420, 16, 16, 1, 1);

    /* the size the caller's sinks are laid out for: a frame of another size is refused
       before any row is made, so a sink for a larger or smaller picture never reads or
       writes past the row given it */
    sink_init(&s, 8, 1);
    in_one(&in, jpg_grey8, sizeof(jpg_grey8), 1, 1);
    in.wantw = 8;
    in.wanth = 8;
    CHECK(jpg_decode(&in, rowfn, &s) == JPG_OK, "sinks of the frame's own 8 by 8: decoded");
    check_image("sinks of the frame's own 8 by 8", &s, bgr_grey8, 8, 8, 1, 1);
    sink_init(&s, 8, 1);
    in_one(&in, jpg_grey8, sizeof(jpg_grey8), 1, 1);
    in.wantw = 16;
    in.wanth = 8;
    CHECK(jpg_decode(&in, rowfn, &s) == JPG_SIZE && s.all == 0,
          "sinks of 16 by 8 for an 8 by 8 frame: refused before any row");
    sink_init(&s, 8, 1);
    in_one(&in, jpg_grey8, sizeof(jpg_grey8), 1, 1);
    in.wantw = 8;
    in.wanth = 4;
    CHECK(jpg_decode(&in, rowfn, &s) == JPG_SIZE && s.all == 0,
          "sinks of 8 by 4 for an 8 by 8 frame: refused before any row");
    sink_init(&s, 16, 1);
    in_one(&in, jpg_420, sizeof(jpg_420), 1, 1);
    in.wantw = 16;
    in.wanth = 8;
    CHECK(jpg_decode(&in, rowfn, &s) == JPG_SIZE && s.all == 0,
          "sinks of 16 by 8 for a 16 by 16 colour frame: refused before any row");

    /* one AC coefficient: the inverse DCT against its mathematical rows, within two */
    sink_init(&s, 8, 1);
    in_one(&in, jpg_ac, sizeof(jpg_ac), 1, 1);
    CHECK(jpg_decode(&in, rowfn, &s) == JPG_OK, "AC: decoded");
    check_image_tol("AC", &s, bgr_ac, 8, 8, 2);

    /* the restart interval: the second DC prediction starts again at 0 */
    sink_init(&s, 16, 1);
    in_one(&in, jpg_rst, sizeof(jpg_rst), 1, 1);
    CHECK(jpg_decode(&in, rowfn, &s) == JPG_OK, "restart: decoded");
    check_image("restart", &s, bgr_rst, 16, 8, 1, 1);
    CHECK(s.row[0][0] == 0x85 && s.row[0][24] == 0x81, "restart: the second block after a reset");

    /* the standard tables where the frame has none */
    in_one(&in, jpg_nodht, sizeof(jpg_nodht), 1, 1);
    CHECK(jpg_has_dht(&in) == 0, "no DHT: none found");
    in_one(&in, jpg_grey16, sizeof(jpg_grey16), 1, 1);
    CHECK(jpg_has_dht(&in) == 1, "DHT: found");
    sink_init(&s, 16, 1);
    in_one(&in, jpg_nodht, sizeof(jpg_nodht), 1, 1);
    CHECK(jpg_decode(&in, rowfn, &s) == JPG_OK, "no DHT: decoded");
    check_image("no DHT", &s, bgr_grey16, 16, 8, 1, 1);
    CHECK(sizeof(jpg_std_dht) == 420, "the standard tables are 420 bytes");

    /* the frame in pieces of 7 bytes, as Windows' memory crosses a segment */
    sink_init(&s, 16, 1);
    in_pieces(&in, &pc, jpg_420, sizeof(jpg_420), 7, 1, 1);
    CHECK(jpg_decode(&in, rowfn, &s) == JPG_OK, "in pieces: decoded");
    check_image("in pieces", &s, bgr_420, 16, 16, 1, 1);

    /* every second row and every second pixel */
    sink_init(&s, 16, 2);
    in_one(&in, jpg_420, sizeof(jpg_420), 2, 2);
    CHECK(jpg_decode(&in, rowfn, &s) == JPG_OK, "stepped: decoded");
    check_image("stepped", &s, bgr_420, 16, 16, 2, 2);
    CHECK(s.all == 8, "stepped: eight rows given of sixteen");

    /* the refusals */
    in_one(&in, jpg_prog, sizeof(jpg_prog), 1, 1);
    w = h = -1;
    CHECK(jpg_info(&in, &w, &h) == JPG_UNSUP && w == 0 && h == 0, "progressive: refused");
    sink_init(&s, 8, 1);
    in_one(&in, jpg_prog, sizeof(jpg_prog), 1, 1);
    CHECK(jpg_decode(&in, rowfn, &s) == JPG_UNSUP && s.all == 0, "progressive: not decoded");

    in_one(&in, jpg_bad, sizeof(jpg_bad), 1, 1);
    CHECK(jpg_info(&in, &w, &h) == JPG_BAD, "no SOI: refused");
    sink_init(&s, 8, 1);
    in_one(&in, jpg_bad, sizeof(jpg_bad), 1, 1);
    CHECK(jpg_decode(&in, rowfn, &s) == JPG_BAD && s.all == 0, "no SOI: not decoded");

    in_one(&in, jpg_baddht, sizeof(jpg_baddht), 1, 1);
    w = h = -1;
    CHECK(jpg_info(&in, &w, &h) == JPG_BAD, "oversubscribed DHT: refused");
    sink_init(&s, 8, 1);
    in_one(&in, jpg_baddht, sizeof(jpg_baddht), 1, 1);
    CHECK(jpg_decode(&in, rowfn, &s) == JPG_BAD && s.all == 0, "oversubscribed DHT: not decoded");

    /* the sampling factors 4:3:1 in a 32 by 8 frame: the Cb plane is 24 samples a row
       and the Cr plane 8, so the upsampling must stay within them; every pixel grey 128 */
    sink_init(&s, 32, 1);
    in_one(&in, jpg_samp431, sizeof(jpg_samp431), 1, 1);
    CHECK(jpg_decode(&in, rowfn, &s) == JPG_OK, "4:3:1: decoded");
    for (y = 0; y < 8; y++) {
        char label[40];
        int ok = 1;
        sprintf(label, "4:3:1: row %d grey", y);
        CHECK(s.got[y] == 32 * 3, label);
        if (s.got[y] != 32 * 3)
            continue;
        for (x = 0; x < 32 * 3; x++)
            if (s.row[y][x] != 0x80) ok = 0;
        CHECK(ok, label);
    }

    /* the scan naming one component three times leaves the other two planes undecoded */
    sink_init(&s, 8, 1);
    in_one(&in, jpg_dupcomp, sizeof(jpg_dupcomp), 1, 1);
    CHECK(jpg_decode(&in, rowfn, &s) == JPG_BAD && s.all == 0, "a scan component named twice: refused");

    /* a segment whose declared length is shorter than its fixed or variable fields */
    sink_init(&s, 8, 1);
    in_one(&in, jpg_shortdqt, sizeof(jpg_shortdqt), 1, 1);
    CHECK(jpg_decode(&in, rowfn, &s) == JPG_BAD && s.all == 0, "a short DQT: refused");
    sink_init(&s, 8, 1);
    in_one(&in, jpg_shortdht, sizeof(jpg_shortdht), 1, 1);
    CHECK(jpg_decode(&in, rowfn, &s) == JPG_BAD && s.all == 0, "a short DHT: refused");
    sink_init(&s, 8, 1);
    in_one(&in, jpg_shortdri, sizeof(jpg_shortdri), 1, 1);
    CHECK(jpg_decode(&in, rowfn, &s) == JPG_BAD && s.all == 0, "a short DRI: refused");
    sink_init(&s, 8, 1);
    in_one(&in, jpg_shortsof, sizeof(jpg_shortsof), 1, 1);
    CHECK(jpg_decode(&in, rowfn, &s) == JPG_BAD && s.all == 0, "a short SOF: refused");
    sink_init(&s, 8, 1);
    in_one(&in, jpg_shortsos, sizeof(jpg_shortsos), 1, 1);
    CHECK(jpg_decode(&in, rowfn, &s) == JPG_BAD && s.all == 0, "a short SOS: refused");

    /* entropy that ends before the image, and an early EOI, must not fabricate pixels */
    sink_init(&s, 8, 1);
    in_one(&in, jpg_trunc, sizeof(jpg_trunc), 1, 1);
    CHECK(jpg_decode(&in, rowfn, &s) == JPG_BAD && s.all == 0, "entropy cut short: refused");
    sink_init(&s, 8, 1);
    in_one(&in, jpg_eoi, sizeof(jpg_eoi), 1, 1);
    CHECK(jpg_decode(&in, rowfn, &s) == JPG_BAD && s.all == 0, "an early EOI: refused");

    malformed();

    printf("jpegtest: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
