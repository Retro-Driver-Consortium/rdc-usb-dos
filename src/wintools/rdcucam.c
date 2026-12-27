/* rdcucam.c - RDCUCAM.EXE: the camera program (roadmap Phase 9, task 9.2; design
   record 0036, section 6): a USB camera's live picture, a photo as a 24-bit BMP and a
   video as an AVI, on Windows 3.0 in real and standard mode and Windows 3.1 in
   standard mode. Command line: RDCUCAM [/MODE n] [/SNAP] [/REC seconds] [/QUIT]
     /MODE n   picture size n of the list (0 = first)
     /SNAP     a photo of the first picture
     /REC s    a video of s seconds
     /QUIT     close when that is done
   Adapted from WINUSB 1.4-pre's src/win/wincam.c (WINCAM.EXE), SHA-256
   e6535b8fad94543d4742aee381d266d7fae98b3dcc11f26f4d1ebd9142110303, which carries no
   notice of its own; its lines placed by scripts/arrival/camprog-ranges.json.

   The frames come from RDCUDOS.SYS through INT 2Fh (RDCU_FN_CAM_*), in pieces of the DOS
   transfer buffer, into a global memory block. The driver is found and called as record
   0007, section 3.1, has it: INT 2Fh in real mode, DPMI function 0300h in standard mode,
   the request and its buffer in conventional memory from GlobalDosAlloc. In 386 enhanced
   mode it goes the same way, and the DOS driver hands the call to its VxD's camera part
   (record 0036, section 13). The command line's
   parsing, the colour conversion, the picture's geometry, the file names, the end of a
   saved file and the DIB and AVI headers are rdcucamc.c, which its host test runs too. */

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <dos.h>
#include <io.h>
#include <i86.h>
#include "rdcuapi.h"
#include "rdcujpeg.h"
#include "rdcucamc.h"
#include "rdcutitl.h"

#define ID_CAM      101
#define ID_MODE     102
#define ID_START    103
#define ID_PHOTO    104
#define ID_REC      105
#define ID_FOLDER   106
#define ID_STATUS   107
#define ID_FNAME    100
#define NCTL        7
/* conventional memory for the requests: as much as Windows can give, up to 48 KB (the DOS
   memory below 1 MB may be short when many drivers are loaded) */
static unsigned dosbuf = 49152U;
#define DOSBUF      dosbuf
#define DATAOFF     64
#define MAXCAMS     8
#define MAXMODES    32
#define STRIPMAX    32000U
#define MAXSTRIP    64
#define POLLMS      40
#define LISTMS      2000

struct rmcs {
    unsigned long edi, esi, ebp, rsv, ebx, edx, ecx, eax;
    unsigned short flags, es, ds, fs, gs, ip, cs, sp, ss;
};
static unsigned char FAR *pb;   /* the driver's public block (record 0007, section 3.2) */
static unsigned char mplex;     /* its multiplex id */

static HINSTANCE hInst;
static HWND hMain, hCtl[NCTL];
static WORD dos_sel, dos_seg;
static int realmode, have_usb;
static int ctlh, barh;

/* cameras */
static struct rdcu_camdev cams[MAXCAMS];
static int ncams;
static struct rdcu_cammode modes[MAXMODES];
static int nmodes;
static int automode;         /* 1: the mode is the list's own choice, not the user's */
static int cam = -1;                /* index into cams of the selected camera */
static int mode = -1;
static int streaming;
static unsigned long camsig;

/* the current frame */
static HGLOBAL hFrame;
static unsigned long framecap, framelen;
static struct rdcu_frame fhdr;
static WORD ahincr;
static unsigned char __far *fbase;  /* locked frame block */
static int have_frame;

/* picture: preview size, scale, strips of a bottom-up DIB */
static int pw, ph, pk = 1, pf = 1;  /* preview = frame / pk * pf */
static int bpp;                     /* 8: palette display, 24 */
static unsigned stride, spr;        /* bytes per preview row, rows per strip */
static int nstrip;
static unsigned char __far *strip[MAXSTRIP];
static HPALETTE hPal;
static struct {
    BITMAPINFOHEADER h;
    RGBQUAD c[256];
} bmi;
/* the dither's tables are rdcucamc.c's (cam_dith, cam_bayer4) */
static unsigned char far *vga_lut;  /* 4096: r4 g4 b4 -> VGA color */
static RECT prect;                  /* preview area */

/* statistics and recording */
static DWORD fps_t0;
static unsigned fps_n;
static unsigned fps10;              /* frames per second * 10 */
static char folder[128];
static char msg[128];
static int derr;                    /* msg is a decoding error of the last picture */
static int stream_raw;              /* the last YUY2 picture went through without a frame buffer */
static int photo_req;               /* photo of the next streamed picture */
static FILE *avi;
static char aviname[160];
static unsigned long avi_frames, avi_movi, avi_maxchunk, avi_bytes;
static DWORD avi_t0, avi_t1;
static HGLOBAL hIdx;
static unsigned long idxcap;
static int avi_mjpg;

/* command line */
static struct cam_opts opt = { -1, 0, 0, 0 };


static int stream_frame(unsigned long ret);

/* ---------------------------------------------------------------- memory */

/* buffers that keep their address: fixed global blocks (in Windows 3.0 real mode
   moveable memory, the local heap included, may move whenever memory is allocated) */
static void far *galloc(unsigned long n)
{
    HGLOBAL h = GlobalAlloc(GMEM_FIXED | GMEM_ZEROINIT, n);
    return h ? GlobalLock(h) : NULL;
}

static void gfree(void far *p)
{
    HGLOBAL h;
    if (!p) return;
    h = (HGLOBAL)LOWORD(GlobalHandle(FP_SEG(p)));
    GlobalUnlock(h);
    GlobalFree(h);
}

/* ---------------------------------------------------------------- driver calls */

static int wincall(unsigned fn, unsigned long a0, unsigned long a1, unsigned long *retlen)
{
    struct rmcs rm;
    struct rdcu_apireq far *r = (struct rdcu_apireq far *)MK_FP(dos_sel, 0);
    union REGS regs;
    struct SREGS sr;
    if (!dos_sel) return RDCU_E_NOCORE;
    _fmemset(r, 0, sizeof(*r));
    r->fn = fn;
    r->status = 0xFFFF;
    r->arg0 = a0;
    r->arg1 = a1;
    r->buflen = DOSBUF - DATAOFF;
    r->buf = ((unsigned long)dos_seg << 16) | DATAOFF;
    segread(&sr);
    if (realmode) {
        regs.x.ax = ((unsigned)mplex << 8) | RDCU_AL_CALL;
        regs.x.bx = 0;
        sr.es = dos_seg;
        int86x(0x2F, &regs, &regs, &sr);
    } else {
        _fmemset(&rm, 0, sizeof(rm));
        rm.eax = ((unsigned long)mplex << 8) | RDCU_AL_CALL;
        rm.es = dos_seg;
        regs.x.ax = 0x0300;
        regs.x.bx = 0x2F;
        regs.x.cx = 0;
        sr.es = FP_SEG((void far *)&rm);
        regs.x.di = FP_OFF((void far *)&rm);
        int86x(0x31, &regs, &regs, &sr);
    }
    if (retlen) *retlen = r->retlen;
    /* the status in AX, where a busy driver answers and leaves the request as it was
       (record 0007, section 3.3) */
    if (realmode) return (int)(short)regs.x.ax;
    if (regs.x.cflag) return RDCU_E_NOCORE;
    return (int)(short)(rm.eax & 0xFFFF);
}

/* a real-mode interrupt: directly in real mode, else through DPMI function 0300h;
   0, or -1 where DPMI could not make it (its carry set) */
static int rm_int(int n, struct rmcs *rm)
{
    union REGS regs;
    struct SREGS sr;
    segread(&sr);
    if (realmode) {
        regs.x.ax = (unsigned)rm->eax;
        regs.x.bx = (unsigned)rm->ebx;
        regs.x.cx = (unsigned)rm->ecx;
        regs.x.dx = (unsigned)rm->edx;
        regs.x.di = (unsigned)rm->edi;
        sr.es = rm->es;
        int86x(n, &regs, &regs, &sr);
        rm->eax = regs.x.ax;
        rm->ebx = regs.x.bx;
        rm->ecx = regs.x.cx;
        rm->edx = regs.x.dx;
        rm->edi = regs.x.di;
        rm->es = sr.es;
        return 0;
    }
    regs.x.ax = 0x0300;
    regs.x.bx = n;
    regs.x.cx = 0;
    sr.es = FP_SEG((void far *)rm);
    regs.x.di = FP_OFF((void far *)rm);
    int86x(0x31, &regs, &regs, &sr);
    return regs.x.cflag ? -1 : 0;
}

/* the installation answer at multiplex id id: the public block, through a selector of
   DPMI function 0002h in protected mode, or NULL */
static unsigned char FAR *detect(unsigned char id)
{
    struct rmcs rm;
    union REGS regs;
    _fmemset(&rm, 0, sizeof(rm));
    rm.eax = (unsigned long)id << 8;
    if (rm_int(0x2F, &rm)) return NULL;
    if ((rm.eax & 0xFF) != 0xFF || (rm.ebx & 0xFFFF) != RDCU_MX_BX ||
        (rm.ecx & 0xFFFF) != RDCU_MX_CX) return NULL;
    if (realmode) return MK_FP(rm.es, (unsigned)rm.edi);
    regs.x.ax = 0x0002;
    regs.x.bx = rm.es;
    int86(0x31, &regs, &regs);
    if (regs.x.cflag) return NULL;
    return MK_FP(regs.x.ax, (unsigned)rm.edi);
}

/* the driver among the ids C0h to FFh: the block with the signature RDCB and this
   program's major version (record 0007, sections 3.1 and 3.2) */
static unsigned char FAR *find(void)
{
    unsigned id;
    for (id = RDCU_MX_FIRST; id <= 0xFF; id++) {
        unsigned char FAR *b = detect((unsigned char)id);
        if (!b || _fmemcmp(b + RDCU_PB_SIG, "RDCB", 4)) continue;
        if (b[RDCU_PB_VERSION + 1] != RDCU_API_MAJOR) continue;
        mplex = (unsigned char)id;
        return b;
    }
    return NULL;
}


static unsigned char far *dosdata(void)
{
    return (unsigned char far *)MK_FP(dos_sel, DATAOFF);
}

/* ---------------------------------------------------------------- frame memory */

/* pointer to byte 'off' of the locked frame block (more than 64K: selector tiling) */
static unsigned char __far *fptr(unsigned long off)
{
    return (unsigned char __far *)MK_FP(FP_SEG(fbase) + (unsigned)(off >> 16) * ahincr, (unsigned)off);
}

/* bytes from 'off' up to the end of its 64K piece */
static unsigned long fpiece(unsigned long off)
{
    return 0x10000UL - (off & 0xFFFF);
}

static void fcopy_in(unsigned long off, const unsigned char far *src, unsigned long n)
{
    while (n) {
        unsigned long k = fpiece(off);
        if (k > n) k = n;
        _fmemcpy(fptr(off), src, (unsigned)k);
        src += (unsigned)k;
        off += k;
        n -= k;
    }
}

static void fcopy_out(unsigned char far *dst, unsigned long off, unsigned n)
{
    while (n) {
        unsigned long k = fpiece(off);
        if (k > n) k = n;
        _fmemcpy(dst, fptr(off), (unsigned)k);
        dst += (unsigned)k;
        off += k;
        n -= (unsigned)k;
    }
}

static int frame_mem(unsigned long size)
{
    if (size <= framecap && hFrame) return 0;
    if (hFrame) {
        GlobalFree(hFrame);
        hFrame = 0;
        framecap = 0;
    }
    size = (size + 0xFFF) & ~0xFFFUL;
    hFrame = GlobalAlloc(GMEM_MOVEABLE, size);
    if (!hFrame) return -1;
    framecap = size;
    return 0;
}

static void frame_lock(void)
{
    fbase = (unsigned char __far *)GlobalLock(hFrame);
}

static void frame_unlock(void)
{
    if (fbase) GlobalUnlock(hFrame);
    fbase = NULL;
}

/* fetch the newest frame: RDCU_E_OK, RDCU_E_BUSY (none new) or an error */
static int fetch_frame(void)
{
    unsigned long ret, off, size;
    int r;
    r = wincall(RDCU_FN_CAM_FRAME, cams[cam].id, 0, &ret);
    if (r != RDCU_E_OK) return r;
    if (ret < sizeof(struct rdcu_frame)) return RDCU_E_IO;
    _fmemcpy(&fhdr, dosdata(), sizeof(fhdr));
    size = fhdr.size;
    stream_raw = 0;
    if (frame_mem(size)) {
        /* too little memory for the whole frame (Windows 3.0 real mode): YUY2 rows are
           used as they arrive */
        if (fhdr.type == RDCU_CAM_YUY2) return stream_frame(ret);
        return RDCU_E_SMALL;
    }
    frame_lock();
    if (!fbase) return RDCU_E_SMALL;
    off = ret - sizeof(struct rdcu_frame);
    if (off > size) off = size;
    fcopy_in(0, dosdata() + sizeof(struct rdcu_frame), off);
    while (off < size) {
        r = wincall(RDCU_FN_CAM_FRAME, cams[cam].id, off, &ret);
        if (r != RDCU_E_OK || !ret) break;
        if (ret > size - off) ret = size - off;
        fcopy_in(off, dosdata(), ret);
        off += ret;
    }
    frame_unlock();
    framelen = off;
    have_frame = off == size;
    return have_frame ? RDCU_E_OK : RDCU_E_IO;
}

/* ---------------------------------------------------------------- decoding */


typedef void (*rowsink)(void *ctx, int y, const unsigned char far *bgr);

static unsigned char far *rowbuf;   /* source row (raw formats) */
static unsigned char far *rgbrow;   /* converted row */


static int jmore(struct jin *in)
{
    unsigned long k = fpiece(in->pos);
    if (in->pos >= in->size) return 0;
    if (k > in->size - in->pos) k = in->size - in->pos;
    if (k > 0xFFF0UL) k = 0xFFF0UL;
    in->p = fptr(in->pos);
    in->left = (unsigned)k;
    return 1;
}

/* decode the current frame row by row into 'sink'; 0 or an error text */
/* step: every step-th row and pixel; up: raw formats from the last row up (bottom-up
   files are then written in order) */
static const char *decode(rowsink sink, void *ctx, int step, int up)
{
    int y, w = fhdr.w, h = fhdr.h, r, x;
    const char *err = NULL;
    if (!have_frame) return "no picture";
    frame_lock();
    if (!fbase) return "out of memory";
    if (fhdr.type == RDCU_CAM_MJPEG) {
        struct jin in;
        memset(&in, 0, sizeof(in));
        in.size = framelen;
        in.more = jmore;
        in.ystep = in.xstep = step;
        in.wantw = w;                   /* the sink's rows are laid out for the frame */
        in.wanth = h;
        r = jpg_decode(&in, (jrow_fn)sink, ctx);
        if (r == JPG_SIZE) err = "JPEG size differs from the frame";
        else if (r == JPG_UNSUP) err = "unsupported JPEG";
        else if (r == JPG_MEM) err = "out of memory";
        else if (r) err = "damaged JPEG frame";
    } else {
        int k;
        if (!cam_raw_ok(fhdr.type == RDCU_CAM_YUY2, w, h, framelen)) {
            frame_unlock();
            return "unsupported frame size";    /* wider than the row buffers, or short */
        }
        for (k = 0; k < h; k += step) {
            unsigned long off;
            y = up ? h - 1 - k : k;
            if (fhdr.type == RDCU_CAM_NV12) {
                unsigned long uv = (unsigned long)w * h + (unsigned long)(y / 2) * w;
                off = (unsigned long)y * w;
                if ((unsigned long)w * h * 3 / 2 > framelen) break;
                fcopy_out(rowbuf, off, w);
                fcopy_out(rowbuf + 4096, uv, w);
                cam_yuv_row(rgbrow, rowbuf, rowbuf + 4096, w, 0);
            } else {
                off = (unsigned long)y * w * 2;
                if (off + (unsigned long)w * 2 > framelen) break;
                fcopy_out(rowbuf, off, w * 2);
                cam_yuv_row(rgbrow, rowbuf, NULL, w, 1);
            }
            if (step > 1)                               /* every step-th pixel */
                for (x = step; x < w; x += step) _fmemcpy(rgbrow + x / step * 3, rgbrow + x * 3, 3);
            sink(ctx, y, rgbrow);
        }
    }
    frame_unlock();
    return err;
}

/* ---------------------------------------------------------------- preview */

static void free_strips(void)
{
    int i;
    for (i = 0; i < nstrip; i++) {
        gfree(strip[i]);
        strip[i] = NULL;
    }
    nstrip = 0;
    pw = ph = 0;
}

/* the preview's strips for a w x h frame: cam_layout's geometry, a fixed block a strip */
static void layout(int w, int h)
{
    int aw = prect.right - prect.left, ah = prect.bottom - prect.top, i;
    unsigned rows, n;
    struct cam_layout l;
    free_strips();
    cam_layout(w, h, aw, ah, bpp, &l);
    pk = l.pk;
    pf = l.pf;
    pw = l.pw;
    ph = l.ph;
    stride = l.stride;
    spr = l.spr;
    if (!pw) return;        /* no picture area (a minimized window): nothing to show */
    for (i = 0, rows = 0; rows < (unsigned)ph && i < MAXSTRIP; i++, rows += spr) {
        n = (unsigned)ph - rows < spr ? (unsigned)ph - rows : spr;
        strip[i] = (unsigned char far *)galloc((unsigned long)stride * n);
        if (!strip[i]) break;
        _fmemset(strip[i], 0, stride * n);
    }
    nstrip = i;
    if ((unsigned long)nstrip * spr < (unsigned long)ph) ph = (int)((unsigned long)nstrip * spr);
}


static void preview_row(void *ctx, int y, const unsigned char far *bgr)
{
    int oy, s, r, n, x;
    unsigned char far *o;
    (void)ctx;
    if (y % pk) return;
    oy = y / pk;
    if (oy >= ph) return;
    s = oy / spr;
    r = oy % spr;
    n = (s == nstrip - 1) ? ph - s * spr : spr;
    o = strip[s] + (unsigned)(n - 1 - r) * stride;
    if (bpp == 24) {
        _fmemcpy(o, bgr, pw * 3);
    } else if (bpp == 8) {
        const unsigned char *d0;
        int row4 = (oy & 3) * 4;
        for (x = 0; x < pw; x++, bgr += 3) {
            d0 = cam_dith[row4 + (x & 3)];
            *o++ = (unsigned char)(d0[bgr[2]] * 36 + d0[bgr[1]] * 6 + d0[bgr[0]]);
        }
    } else {
        /* 16 colors: ordered dither, nearest VGA color from 4 bits per channel */
        const signed char *b = cam_bayer4 + (oy & 3) * 4;
        for (x = 0; x < pw; x++, bgr += 3) {
            int t = b[x & 3], r = CLP(bgr[2] + t), g = CLP(bgr[1] + t), bl = CLP(bgr[0] + t);
            unsigned char c = vga_lut[((r >> 4) << 8) | ((g >> 4) << 4) | (bl >> 4)];
            if (x & 1) *o++ |= c;
            else *o = (unsigned char)(c << 4);
        }
    }
}

static void paint_picture(HDC dc)
{
    int i, x0, y0, rows;
    HPALETTE op = NULL;
    if (!nstrip) return;
    if (hPal) {
        op = SelectPalette(dc, hPal, FALSE);
        RealizePalette(dc);
    }
    x0 = prect.left + ((prect.right - prect.left) - pw * pf) / 2;
    y0 = prect.top + ((prect.bottom - prect.top) - ph * pf) / 2;
    for (i = 0; i < nstrip; i++) {
        rows = (i == nstrip - 1) ? ph - i * (int)spr : (int)spr;
        bmi.h.biWidth = pw;
        bmi.h.biHeight = rows;
        bmi.h.biSizeImage = (DWORD)stride * rows;
        if (pf == 1)
            SetDIBitsToDevice(dc, x0, y0 + i * (int)spr, pw, rows, 0, 0, 0, rows, strip[i],
                              (BITMAPINFO FAR *)&bmi, DIB_RGB_COLORS);
        else
            StretchDIBits(dc, x0, y0 + i * (int)spr * pf, pw * pf, rows * pf, 0, 0, pw, rows, strip[i],
                          (BITMAPINFO FAR *)&bmi, DIB_RGB_COLORS, SRCCOPY);
    }
    if (op) SelectPalette(dc, op, FALSE);
}

static void discard_row(void *ctx, int y, const unsigned char far *bgr)
{
    (void)ctx;
    (void)y;
    (void)bgr;
}

/* 1 when the picture was decoded, 0 when the frame would not decode: a frame that does
   not is not recorded. With nowhere to show a picture the frame is still decoded when
   a movie is recording, its rows thrown away */
static int show_frame(void)
{
    HDC dc;
    const char *err;
    if (fhdr.w / pk != pw || fhdr.h / pk != ph || !nstrip) {
        layout(fhdr.w, fhdr.h);
        InvalidateRect(hMain, &prect, TRUE);
    }
    if (!nstrip) {
        if (!avi) return 1;
        return decode(discard_row, NULL, 16, 0) == NULL;
    }
    err = decode(preview_row, NULL, pk, 0);
    if (err) {
        lstrcpy(msg, err);
        derr = 1;
        return 0;
    }
    if (derr) {
        msg[0] = 0;
        derr = 0;
    }
    dc = GetDC(hMain);
    paint_picture(dc);
    ReleaseDC(hMain, dc);
    return 1;
}

/* ---------------------------------------------------------------- files */


static void fput32(FILE *f, unsigned long v)
{
    unsigned char b[4];
    cam_put32(b, v);
    fwrite(b, 1, 4, f);
}

static void fput4cc(FILE *f, const char *s)
{
    fwrite(s, 1, 4, f);
}

/* a free name <folder>\<base>NNN.<ext>; 0, or -1 with none free */
static int free_name(char *out, const char *base, const char *ext)
{
    int n;
    OFSTRUCT ofs;
    for (n = 1; n < 1000; n++) {
        cam_name(out, 160, folder, base, ext, n);
        if (OpenFile(out, &ofs, OF_EXIST) == -1) return 0;
    }
    return -1;
}


struct fsink {
    FILE *f;
    int next;                   /* row that follows in the file */
    long base;
    int h;
    unsigned stride;
    int w;
    int bad;                    /* a seek failed: the file is not whole */
};

/* rows to a bottom-up 24-bit DIB in a file */
static void file_row(void *ctx, int y, const unsigned char far *bgr)
{
    struct fsink *s = (struct fsink *)ctx;
    static const unsigned char pad[4];
    if (y >= s->h) return;
    /* rows in file order need no seek (raw formats come bottom-up) */
    if (y != s->next && fseek(s->f, s->base + (long)(s->h - 1 - y) * s->stride, SEEK_SET)) s->bad = 1;
    s->next = y - 1;
    fwrite(bgr, 1, s->w * 3, s->f);
    if (s->stride > (unsigned)s->w * 3) fwrite(pad, 1, s->stride - s->w * 3, s->f);
}


static char photoname[160];

/* a BMP file for the current picture size; 0 or -1 (msg says why) */
static int photo_open(struct fsink *s)
{
    unsigned char hdr[54];
    if (free_name(photoname, "PHOTO", "BMP")) {
        lstrcpy(msg, "No free file name in the folder");
        return -1;
    }
    s->f = fopen(photoname, "wb");
    if (!s->f) {
        cam_format(msg, sizeof(msg), "Cannot create %s", photoname);
        return -1;
    }
    s->next = -2;
    s->bad = 0;
    s->base = 54;
    s->h = fhdr.h;
    s->w = fhdr.w;
    s->stride = cam_stride(fhdr.w);
    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 'B';
    hdr[1] = 'M';
    cam_put32(hdr + 2, 54 + (unsigned long)s->stride * s->h);
    cam_put32(hdr + 10, 54);
    cam_dib_header(hdr + 14, fhdr.w, fhdr.h, 0);
    fwrite(hdr, 1, 54, s->f);
    return 0;
}

static void photo_close(struct fsink *s, const char *err)
{
    /* the bytes still in the stream are written as it closes: a failed close is a
       failed save, and an error already seen is kept */
    if (cam_save_close(s->f, err != NULL || s->bad) && !err) err = "write error (disk full?)";
    if (err) cam_format(msg, sizeof(msg), "%s: %s", photoname, err);
    else cam_format(msg, sizeof(msg), "Saved %s", photoname);
}

static void photo(void)
{
    struct fsink s;
    if (!have_frame) {
        if (streaming && stream_raw) {
            photo_req = 1;                              /* taken from the next picture */
            return;
        }
        lstrcpy(msg, "No picture yet");
        return;
    }
    if (photo_open(&s)) return;
    photo_close(&s, decode(file_row, &s, 1, 1));
}

/* ---- AVI ---- */

#define AVI_HDR     CAM_AVI_HDR

static int avi_bad;                 /* a seek in the movie failed: it is not whole */

static void avi_seek(long pos, int whence)
{
    if (fseek(avi, pos, whence)) avi_bad = 1;
}

static void avi_header(void)
{
    unsigned char b[AVI_HDR];
    struct cam_avi a;
    unsigned long us = 0;
    a.frames = avi_frames;
    a.bytes = avi_bytes;
    a.maxchunk = avi_maxchunk;
    a.w = fhdr.w;
    a.h = fhdr.h;
    a.mjpg = avi_mjpg;
    us = cam_frame_us(avi_t1 - avi_t0, avi_frames);
    if (!us && mode >= 0) us = modes[mode].interval / 10;
    if (!us) us = 66666UL;
    a.us = us;
    cam_avi_header(b, &a);
    avi_seek(0L, SEEK_SET);
    fwrite(b, 1, sizeof(b), avi);
}


static void rec_start(void)
{
    if (!streaming || (!have_frame && !stream_raw)) {
        lstrcpy(msg, "Start the camera first");
        return;
    }
    if (free_name(aviname, "VIDEO", "AVI")) {
        lstrcpy(msg, "No free file name in the folder");
        return;
    }
    avi = fopen(aviname, "w+b");
    if (!avi) {
        cam_format(msg, sizeof(msg), "Cannot create %s", aviname);
        return;
    }
    avi_bad = 0;
    setvbuf(avi, NULL, _IOFBF, 16384);
    avi_mjpg = fhdr.type == RDCU_CAM_MJPEG;
    avi_frames = avi_bytes = avi_maxchunk = 0;
    avi_movi = AVI_HDR - 4;
    idxcap = 0;
    avi_header();
    cam_format(msg, sizeof(msg), "Recording %s", aviname);
}

static void rec_stop(void)
{
    unsigned long i;
    if (!avi) return;
    /* the index goes where the last whole chunk ends, and what a frame that failed left
       behind is cut off */
    avi_seek((long)(AVI_HDR + avi_bytes), SEEK_SET);
    fput4cc(avi, "idx1");
    fput32(avi, avi_frames * 16);
    if (hIdx && avi_frames) {
        unsigned char __far *p = (unsigned char __far *)GlobalLock(hIdx);
        for (i = 0; i < avi_frames; i++) {
            unsigned long e = i * 8;
            unsigned char __far *q = (unsigned char __far *)MK_FP(FP_SEG(p) + (unsigned)(e >> 16) * ahincr,
                                                                  (unsigned)e);
            fput4cc(avi, avi_mjpg ? "00dc" : "00db");
            fput32(avi, 0x10);                              /* AVIIF_KEYFRAME */
            fwrite(q, 1, 8, avi);
        }
        GlobalUnlock(hIdx);
    }
    fflush(avi);
    if (chsize(fileno(avi), ftell(avi))) avi_bad = 1;
    avi_header();
    /* the header and the last frames are flushed as the file closes: only a close
       that succeeds leaves a whole file to report as saved */
    if (cam_save_close(avi, avi_bad)) cam_format(msg, sizeof(msg), "%s: write error (disk full?)", aviname);
    else cam_format(msg, sizeof(msg), "Saved %s, %lu frames", aviname, avi_frames);
    avi = NULL;
    if (hIdx) GlobalFree(hIdx);
    hIdx = 0;
}

static int idx_add(unsigned long off, unsigned long size)
{
    unsigned long e = avi_frames * 8;
    unsigned char __far *p, __far *q;
    if (e + 8 > idxcap) {
        HGLOBAL n = hIdx ? GlobalReAlloc(hIdx, idxcap + 16384, GMEM_MOVEABLE) : GlobalAlloc(GMEM_MOVEABLE, 16384);
        if (!n) return -1;
        hIdx = n;
        idxcap += 16384;
    }
    p = (unsigned char __far *)GlobalLock(hIdx);
    q = (unsigned char __far *)MK_FP(FP_SEG(p) + (unsigned)(e >> 16) * ahincr, (unsigned)e);
    cam_put32((unsigned char *)q, off);
    cam_put32((unsigned char *)q + 4, size);
    GlobalUnlock(hIdx);
    return 0;
}

static unsigned long rec_open_dib(struct fsink *s);
static void rec_close(unsigned long size);

static void rec_frame(void)
{
    unsigned long size, pos, start = AVI_HDR + avi_bytes;
    struct fsink s;
    int dht = 1;
    if (!avi || !have_frame) return;
    if (avi_mjpg != (fhdr.type == RDCU_CAM_MJPEG)) return;
    avi_seek((long)start, SEEK_SET);
    if (avi_mjpg) {
        struct jin in;
        frame_lock();
        if (!fbase) return;
        if (framelen < 4 || fbase[0] != 0xFF || fbase[1] != 0xD8) {    /* no SOI: not a JPEG */
            frame_unlock();
            lstrcpy(msg, "A frame that is no JPEG is not recorded");
            return;
        }
        memset(&in, 0, sizeof(in));
        in.size = framelen;
        in.more = jmore;
        dht = jpg_has_dht(&in);
        size = framelen + (dht ? 0 : sizeof(jpg_std_dht));
        fput4cc(avi, "00dc");
        fput32(avi, size);
        /* cameras leave out the Huffman tables: put the standard ones behind SOI */
        fwrite(fbase, 1, 2, avi);
        if (!dht) fwrite(jpg_std_dht, 1, sizeof(jpg_std_dht), avi);
        for (pos = 2; pos < framelen; ) {
            unsigned long k = fpiece(pos);
            if (k > framelen - pos) k = framelen - pos;
            if (k > 0x8000UL) k = 0x8000UL;
            fwrite(fptr(pos), 1, (unsigned)k, avi);
            pos += k;
        }
        frame_unlock();
    } else {
        const char *e;
        size = rec_open_dib(&s);
        e = decode(file_row, &s, 1, 1);
        if (s.bad) avi_bad = 1;
        if (e) {                    /* the chunk is not committed: the next frame takes its place */
            lstrcpy(msg, e);
            return;
        }
    }
    rec_close(size);
}

/* YUY2 without a frame buffer: the rows go to the preview, a requested photo and the
   movie while the frame is fetched */
static int stream_frame(unsigned long ret)
{
    struct fsink ps, rs;
    unsigned long off, size = fhdr.size, rsize = 0;
    unsigned rowbytes, carry = 0;
    int doph = photo_req, dorec = avi && !avi_mjpg, y = 0, r = RDCU_E_OK, x;
    unsigned char far *src;
    unsigned long n;
    if (!cam_raw_ok(1, fhdr.w, fhdr.h, size)) return RDCU_E_SMALL;
    rowbytes = fhdr.w * 2;
    stream_raw = 1;
    photo_req = 0;
    if (fhdr.w / pk != pw || fhdr.h / pk != ph || !nstrip) {
        layout(fhdr.w, fhdr.h);
        InvalidateRect(hMain, &prect, TRUE);
    }
    if (doph && photo_open(&ps)) doph = 0;
    if (dorec) rsize = rec_open_dib(&rs);
    off = 0;
    src = dosdata() + sizeof(struct rdcu_frame);
    n = ret - sizeof(struct rdcu_frame);
    for (;;) {
        if (n > size - off) n = size - off;
        off += n;
        while (n && y < fhdr.h) {       /* rows past the declared height are not made */
            unsigned k = rowbytes - carry;
            if (k > n) k = (unsigned)n;
            _fmemcpy(rowbuf + carry, src, k);
            carry += k;
            src += k;
            n -= k;
            if (carry < rowbytes) break;
            carry = 0;
            cam_yuv_row(rgbrow, rowbuf, NULL, fhdr.w, 1);
            if (doph) file_row(&ps, y, rgbrow);
            if (dorec) file_row(&rs, y, rgbrow);
            if (nstrip && y % pk == 0) {
                if (pk > 1)
                    for (x = pk; x < fhdr.w; x += pk) _fmemcpy(rgbrow + x / pk * 3, rgbrow + x * 3, 3);
                preview_row(NULL, y, rgbrow);
            }
            y++;
        }
        if (off >= size) break;
        r = wincall(RDCU_FN_CAM_FRAME, cams[cam].id, off, &ret);
        if (r != RDCU_E_OK || !ret) {
            if (r == RDCU_E_OK) r = RDCU_E_IO;
            break;
        }
        src = dosdata();
        n = ret;
    }
    if (doph) photo_close(&ps, y < fhdr.h ? "picture incomplete" : NULL);
    if (dorec && rs.bad) avi_bad = 1;
    if (dorec && y >= fhdr.h) rec_close(rsize);     /* a frame cut short is not kept */
    if (y >= fhdr.h && nstrip) {
        HDC dc = GetDC(hMain);
        paint_picture(dc);
        ReleaseDC(hMain, dc);
    }
    return y >= fhdr.h ? RDCU_E_OK : r;
}

/* an uncompressed frame chunk at the end of the movie: header, the rows go to 's' */
static unsigned long rec_open_dib(struct fsink *s)
{
    unsigned long start = AVI_HDR + avi_bytes, size;
    s->f = avi;
    s->next = -2;
    s->bad = 0;
    s->w = fhdr.w;
    s->h = fhdr.h;
    s->stride = cam_stride(fhdr.w);
    s->base = (long)start + 8;
    size = (unsigned long)s->stride * s->h;
    avi_seek((long)start, SEEK_SET);
    fput4cc(avi, "00db");
    fput32(avi, size);
    return size;
}

/* the chunk of 'size' bytes is written: index, totals */
static void rec_close(unsigned long size)
{
    unsigned long start = AVI_HDR + avi_bytes;
    avi_seek((long)(start + 8 + size), SEEK_SET);
    if (size & 1) fputc(0, avi);
    if (idx_add(start - avi_movi, size)) {
        rec_stop();
        lstrcpy(msg, "Recording stopped: out of memory");
        return;
    }
    if (!avi_frames) avi_t0 = GetTickCount();
    avi_t1 = GetTickCount();
    avi_frames++;
    avi_bytes += 8 + ((size + 1) & ~1UL);
    if (size > avi_maxchunk) avi_maxchunk = size;
    if (ferror(avi)) {
        rec_stop();
        lstrcpy(msg, "Recording stopped: write error (disk full?)");
    }
}

/* ---------------------------------------------------------------- cameras */

static void status(void)
{
    char s[256];
    unsigned n;
    if (!have_usb) {
        SetWindowText(hCtl[6], dos_sel ? "RDCUDOS.SYS is not loaded." : "Not enough conventional memory.");
        return;
    }
    if (!ncams) {
        SetWindowText(hCtl[6], "No camera connected.");
        return;
    }
    s[0] = 0;
    if (streaming && mode >= 0)
        cam_format(s, sizeof(s), "%ux%u %s, %u.%u fps", modes[mode].w, modes[mode].h,
                   modes[mode].type == RDCU_CAM_MJPEG ? "MJPEG" : modes[mode].type == RDCU_CAM_NV12 ? "NV12" : "YUY2",
                   fps10 / 10, fps10 % 10);
    else
        lstrcpy(s, "Stopped");
    if (avi) {
        DWORD t = avi_frames ? (avi_t1 - avi_t0) / 1000 : 0;
        n = (unsigned)strlen(s);
        cam_format(s + n, sizeof(s) - n, "  |  REC %02lu:%02lu, %lu frames", t / 60, t % 60, avi_frames);
    }
    if (msg[0]) {
        n = (unsigned)strlen(s);
        cam_format(s + n, sizeof(s) - n, "  |  %s", msg);
    }
    SetWindowText(hCtl[6], s);
}

static void enable_ctls(void)
{
    EnableWindow(hCtl[0], ncams > 0 && !avi);
    EnableWindow(hCtl[1], nmodes > 0 && !avi);
    EnableWindow(hCtl[2], ncams > 0 && mode >= 0);
    EnableWindow(hCtl[3], have_frame || (streaming && stream_raw));
    EnableWindow(hCtl[4], streaming);
    SetWindowText(hCtl[2], streaming ? "Stop" : "Start");
    SetWindowText(hCtl[4], avi ? "Stop rec." : "Record");
}

static void cam_stop(void)
{
    if (avi) rec_stop();
    if (streaming && cam >= 0) wincall(RDCU_FN_CAM_STOP, cams[cam].id, 0, NULL);
    streaming = 0;
    photo_req = 0;                      /* no stream is left to take it */
    fps10 = 0;
}

static const char *type_name(int t)
{
    return t == RDCU_CAM_MJPEG ? "MJPEG" : t == RDCU_CAM_NV12 ? "NV12" : "YUY2";
}

static void fill_modes(void)
{
    unsigned long ret;
    int i, best;
    char s[64];
    SendMessage(hCtl[1], CB_RESETCONTENT, 0, 0);
    nmodes = 0;
    mode = -1;
    automode = 1;
    if (cam < 0) return;
    if (wincall(RDCU_FN_CAM_MODES, cams[cam].id, 0, &ret) == RDCU_E_OK) {
        nmodes = (int)(ret / sizeof(struct rdcu_cammode));
        if (nmodes > MAXMODES) nmodes = MAXMODES;
        _fmemcpy(modes, dosdata(), nmodes * sizeof(struct rdcu_cammode));
    }
    for (i = 0; i < nmodes; i++) {
        struct rdcu_cammode *m = &modes[i];
        unsigned long f10 = m->interval ? 100000000UL / m->interval : 0;
        cam_format(s, sizeof(s), "%ux%u %s %lu.%lu fps%s", m->w, m->h, type_name(m->type), f10 / 10, f10 % 10,
                   m->maxsize ? "" : " (too large)");
        SendMessage(hCtl[1], CB_ADDSTRING, 0, (LPARAM)(LPSTR)s);
    }
    /* default: the largest picture up to 640x480 */
    best = cam_first_mode(modes, nmodes, CAM_AUTO_WIDEST);
    mode = best;
    if (mode >= 0) SendMessage(hCtl[1], CB_SETCURSEL, mode, 0);
}

/* the camera list; returns nonzero when it changed */
/* a /QUIT is not held for work its camera can no longer do */
static void quit_when_gone(void)
{
    if (!opt.quit) return;
    opt.quit = 0;
    PostMessage(hMain, WM_CLOSE, 0, 0);
}

static int list_cams(void)
{
    unsigned long ret, sig = 0;
    int i, n = 0, keep = -1;
    char s[96];
    struct rdcu_camdev old;
    memset(&old, 0, sizeof(old));
    if (!have_usb) return 0;
    if (wincall(RDCU_FN_CAM_DEVS, 0, 0, &ret) == RDCU_E_OK) {
        n = (int)(ret / sizeof(struct rdcu_camdev));
        if (n > MAXCAMS) n = MAXCAMS;
    }
    for (i = 0; i < n; i++) {
        struct rdcu_camdev far *d = (struct rdcu_camdev far *)dosdata() + i;
        sig = sig * 31 + d->id * 7 + d->gone + 1;
    }
    sig += n;
    if (sig == camsig) return 0;
    camsig = sig;
    if (cam >= 0) old = cams[cam];
    _fmemcpy(cams, dosdata(), n * sizeof(struct rdcu_camdev));
    for (i = 0; i < n; i++)
        if (cam >= 0 && cams[i].id == old.id && !cams[i].gone) keep = i;
    if (cam >= 0 && keep < 0) {
        /* the camera went away */
        if (avi) rec_stop();
        streaming = 0;
        photo_req = 0;
        lstrcpy(msg, "Camera removed");
        quit_when_gone();
    }
    ncams = n;
    SendMessage(hCtl[0], CB_RESETCONTENT, 0, 0);
    for (i = 0; i < n; i++) {
        cam_format(s, sizeof(s), "%d: %s%s", i + 1, (char far *)cams[i].name, cams[i].gone ? " (removed)" : "");
        SendMessage(hCtl[0], CB_ADDSTRING, 0, (LPARAM)(LPSTR)s);
    }
    if (keep >= 0) {
        cam = keep;
        SendMessage(hCtl[0], CB_SETCURSEL, cam, 0);
    } else {
        for (cam = 0; cam < n && cams[cam].gone; cam++) ;
        if (cam == n) cam = -1;
        if (cam >= 0) SendMessage(hCtl[0], CB_SETCURSEL, cam, 0);
        fill_modes();
    }
    return 1;
}

static void cam_start(void)
{
    int r;
    if (cam < 0 || mode < 0) return;
    cam_stop();
    r = wincall(RDCU_FN_CAM_START, cams[cam].id, mode, NULL);
    /* The list's own choice refused for memory: the next smaller sizes, and the
       one that runs is shown. A size the user chose is left as chosen. */
    if (r == RDCU_E_SMALL && automode) {
        int i = mode, next = r;
        /* a smaller one may be refused for the bus's time: it is passed over too */
        while ((next == RDCU_E_SMALL || next == RDCU_E_UNSUPPORTED) &&
               (i = cam_next_mode(modes, nmodes, i, CAM_AUTO_WIDEST)) >= 0)
            next = wincall(RDCU_FN_CAM_START, cams[cam].id, i, NULL);
        /* where none runs, the first refusal is told */
        if (next == RDCU_E_OK || next == RDCU_E_NODEV) r = next;
        if (r == RDCU_E_OK) {
            mode = i;
            SendMessage(hCtl[1], CB_SETCURSEL, mode, 0);
        }
    }
    if (r == RDCU_E_OK) {
        streaming = 1;
        stream_raw = 0;
        msg[0] = 0;
        fps_t0 = GetTickCount();
        fps_n = 0;
        have_frame = 0;
    } else if (r == RDCU_E_SMALL) {
        lstrcpy(msg, "Not enough driver memory for this picture size");
    } else if (r == RDCU_E_NODEV) {
        lstrcpy(msg, "Camera removed");
    } else if (r == RDCU_E_UNSUPPORTED) {
        /* The bus or the timing cannot carry what the camera asks. */
        lstrcpy(msg, "Camera mode is not offered. See the driver's log for /POOL:n or /RTC.");
    } else {
        cam_format(msg, sizeof(msg), "Camera start failed (%d)", r);
    }
}


static void poll(void)
{
    int r;
    DWORD now;
    if (!streaming) return;
    r = fetch_frame();
    if (r == RDCU_E_BUSY) return;
    if (r == RDCU_E_NODEV) {
        list_cams();
        cam_stop();
        lstrcpy(msg, "Camera removed");
        quit_when_gone();
        enable_ctls();
        status();
        return;
    }
    if (r == RDCU_E_SMALL) {
        cam_stop();
        lstrcpy(msg, "Out of memory for the frame");
        status();
        return;
    }
    if (r != RDCU_E_OK) return;
    if (!stream_raw) {
        if (show_frame() && avi) rec_frame();
    }
    if (photo_req && !stream_raw) {     /* asked of a stream that has a whole frame now */
        photo_req = 0;
        photo();
    }
    if (opt.snap) {
        opt.snap = 0;
        photo();
    }
    if (opt.rec > 0 && !avi) {
        rec_start();
        opt.rec = -opt.rec;
    } else if (opt.rec < 0 && avi && avi_frames && avi_t1 - avi_t0 >= (DWORD)-opt.rec * 1000UL) {
        rec_stop();
        opt.rec = 0;
    }
    if (opt.quit && !opt.snap && !photo_req && opt.rec <= 0 && !avi) {
        opt.quit = 0;
        PostMessage(hMain, WM_CLOSE, 0, 0);
    }
    enable_ctls();
    fps_n++;
    now = GetTickCount();
    if (now - fps_t0 >= 2000) {
        fps10 = (unsigned)((unsigned long)fps_n * 10000UL / (now - fps_t0));
        fps_t0 = now;
        fps_n = 0;
    }
    status();
}

/* ---------------------------------------------------------------- folder dialog */

BOOL CALLBACK _export FolderDlgProc(HWND hd, UINT m, WPARAM wp, LPARAM lp)
{
    (void)lp;
    switch (m) {
    case WM_INITDIALOG:
        SetDlgItemText(hd, ID_FNAME, folder);
        SendDlgItemMessage(hd, ID_FNAME, EM_LIMITTEXT, sizeof(folder) - 1, 0);
        return TRUE;
    case WM_COMMAND:
        if (wp == IDOK) {
            GetDlgItemText(hd, ID_FNAME, folder, sizeof(folder));
            EndDialog(hd, 1);
            return TRUE;
        }
        if (wp == IDCANCEL) {
            EndDialog(hd, 0);
            return TRUE;
        }
    }
    return FALSE;
}

static void ask_folder(void)
{
    FARPROC p = MakeProcInstance((FARPROC)FolderDlgProc, hInst);
    if (DialogBox(hInst, MAKEINTRESOURCE(2), hMain, p) == 1) {
        WriteProfileString("RdcUsbCam", "RdcUsbCamFolder", folder);
        cam_format(msg, sizeof(msg), "Photos and videos go to %s", folder);
    }
    FreeProcInstance(p);
}

/* ---------------------------------------------------------------- window */

static void place_ctls(int cx, int cy)
{
    static const int wid[6] = { 140, 176, 52, 52, 80, 64 };
    int i, x = 6;
    for (i = 0; i < 6; i++) {
        MoveWindow(hCtl[i], x, 6, wid[i], i < 2 ? ctlh * 8 : ctlh, TRUE);
        x += wid[i] + 6;
    }
    MoveWindow(hCtl[6], 6, cy - barh + 3, cx - 12, barh - 6, TRUE);
    prect.left = 4;
    prect.top = ctlh + 12;
    prect.right = cx - 4;
    prect.bottom = cy - barh - 2;
}

static void make_palette(HDC dc)
{
    int i;
    bpp = 24;
    if ((GetDeviceCaps(dc, RASTERCAPS) & RC_PALETTE) && GetDeviceCaps(dc, SIZEPALETTE) == 256) {
        LOGPALETTE *lp = (LOGPALETTE *)malloc(sizeof(LOGPALETTE) + 216 * sizeof(PALETTEENTRY));
        if (lp) {
            lp->palVersion = 0x300;
            lp->palNumEntries = 216;
            for (i = 0; i < 216; i++) {
                lp->palPalEntry[i].peRed = (BYTE)(i / 36 * 51);
                lp->palPalEntry[i].peGreen = (BYTE)(i / 6 % 6 * 51);
                lp->palPalEntry[i].peBlue = (BYTE)(i % 6 * 51);
                lp->palPalEntry[i].peFlags = 0;
                bmi.c[i].rgbRed = lp->palPalEntry[i].peRed;
                bmi.c[i].rgbGreen = lp->palPalEntry[i].peGreen;
                bmi.c[i].rgbBlue = lp->palPalEntry[i].peBlue;
                bmi.c[i].rgbReserved = 0;
            }
            hPal = CreatePalette(lp);
            free(lp);
            if (hPal) bpp = 8;
        }
    } else if (GetDeviceCaps(dc, BITSPIXEL) * GetDeviceCaps(dc, PLANES) <= 4 && vga_lut) {
        bpp = 4;
        for (i = 0; i < 16; i++) {
            bmi.c[i].rgbRed = cam_vga[i][0];
            bmi.c[i].rgbGreen = cam_vga[i][1];
            bmi.c[i].rgbBlue = cam_vga[i][2];
            bmi.c[i].rgbReserved = 0;
        }
    }
    memset(&bmi.h, 0, sizeof(bmi.h));
    bmi.h.biSize = sizeof(BITMAPINFOHEADER);
    bmi.h.biPlanes = 1;
    bmi.h.biBitCount = (WORD)bpp;
    bmi.h.biClrUsed = bpp == 8 ? 216 : bpp == 4 ? 16 : 0;
}

static void paint(HWND hwnd)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    if (nstrip && (have_frame || stream_raw)) {
        paint_picture(dc);
    } else {
        const char *t = !dos_sel ? "Not enough conventional memory for the requests to RDCUDOS.SYS." :
                        !have_usb ? "RDCUDOS.SYS is not loaded. Load it from CONFIG.SYS." :
                        !ncams ? "No camera connected. Plug in a USB camera (UVC)." :
                        streaming ? "Waiting for the first picture..." : "Choose a picture size and press Start.";
        /* the picture area is cleared first: an update without erasing (Start / Stop
           pressed several times) must not draw a message over the previous one */
        FillRect(dc, &prect, (HBRUSH)(COLOR_BTNFACE + 1));
        SetBkMode(dc, TRANSPARENT);
        DrawText(dc, t, -1, &prect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    EndPaint(hwnd, &ps);
}

LRESULT CALLBACK _export MainProc(HWND hwnd, UINT m, WPARAM wp, LPARAM lp)
{
    switch (m) {
    case WM_CREATE: {
        static const char *cls[NCTL] = { "COMBOBOX", "COMBOBOX", "BUTTON", "BUTTON", "BUTTON", "BUTTON", "STATIC" };
        static const char *txt[NCTL] = { "", "", "Start", "Photo", "Record", "Folder...", "" };
        static const DWORD sty[NCTL] = { CBS_DROPDOWNLIST | WS_VSCROLL, CBS_DROPDOWNLIST | WS_VSCROLL, BS_PUSHBUTTON,
                                         BS_PUSHBUTTON, BS_PUSHBUTTON, BS_PUSHBUTTON, SS_LEFT };
        TEXTMETRIC tm;
        HDC dc = GetDC(hwnd);
        int i;
        GetTextMetrics(dc, &tm);
        make_palette(dc);
        ReleaseDC(hwnd, dc);
        ctlh = tm.tmHeight + 10;
        barh = tm.tmHeight + 8;
        for (i = 0; i < NCTL; i++)
            hCtl[i] = CreateWindow(cls[i], txt[i], WS_CHILD | WS_VISIBLE | sty[i] | (i < 6 ? WS_TABSTOP : 0), 0, 0, 10,
                                   10, hwnd, (HMENU)(ID_CAM + i), hInst, NULL);
        return 0;
    }
    case WM_SIZE:
        place_ctls(LOWORD(lp), HIWORD(lp));
        if (have_frame) layout(fhdr.w, fhdr.h);
        if (have_frame && nstrip) show_frame();
        InvalidateRect(hwnd, NULL, TRUE);
        return 0;
    case WM_GETMINMAXINFO:
        ((MINMAXINFO FAR *)lp)->ptMinTrackSize.x = 440;
        ((MINMAXINFO FAR *)lp)->ptMinTrackSize.y = 240;
        return 0;
    case WM_COMMAND:
        switch (wp) {
        case ID_CAM:
            if (HIWORD(lp) == CBN_SELCHANGE) {
                int c = (int)SendMessage(hCtl[0], CB_GETCURSEL, 0, 0);
                if (c != cam && c >= 0) {
                    cam_stop();
                    cam = c;
                    fill_modes();
                }
            }
            break;
        case ID_MODE:
            if (HIWORD(lp) == CBN_SELCHANGE) {
                int k = (int)SendMessage(hCtl[1], CB_GETCURSEL, 0, 0);
                if (k >= 0 && k != mode) {
                    int was = streaming;
                    mode = k;
                    automode = 0;
                    if (was) cam_start();
                }
            }
            break;
        case ID_START:
            if (streaming) cam_stop();
            else cam_start();
            break;
        case ID_PHOTO:
            photo();
            break;
        case ID_REC:
            if (avi) rec_stop();
            else rec_start();
            break;
        case ID_FOLDER:
            ask_folder();
            break;
        }
        enable_ctls();
        status();
        InvalidateRect(hwnd, &prect, FALSE);
        return 0;
    case WM_TIMER:
        if (wp == 2) {
            if (list_cams()) {
                enable_ctls();
                status();
                InvalidateRect(hwnd, &prect, TRUE);
            }
        } else {
            poll();
        }
        return 0;
    case WM_PAINT:
        paint(hwnd);
        return 0;
    case WM_QUERYNEWPALETTE:
        if (hPal) {
            HDC dc = GetDC(hwnd);
            HPALETTE op = SelectPalette(dc, hPal, FALSE);
            int n = RealizePalette(dc);
            SelectPalette(dc, op, FALSE);
            ReleaseDC(hwnd, dc);
            if (n) InvalidateRect(hwnd, NULL, FALSE);
            return n;
        }
        break;
    case WM_PALETTECHANGED:
        if (hPal && (HWND)wp != hwnd) InvalidateRect(hwnd, &prect, FALSE);
        return 0;
    case WM_DESTROY:
        cam_stop();
        KillTimer(hwnd, 1);
        KillTimer(hwnd, 2);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(hwnd, m, wp, lp);
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hprev, LPSTR cmd, int show)
{
    WNDCLASS wc;
    MSG m;
    DWORD d;
    int cx = GetSystemMetrics(SM_CXSCREEN), cy = GetSystemMetrics(SM_CYSCREEN), w, h;
    hInst = hi;
    cam_parse(cmd, &opt);
    realmode = !(GetWinFlags() & WF_PMODE);
    ahincr = (WORD)(DWORD)GetProcAddress(GetModuleHandle("KERNEL"), "__AHINCR");
    if (!ahincr) ahincr = realmode ? 0x1000 : 8;
    vga_lut = (unsigned char far *)galloc(4096);
    cam_tables(vga_lut);
    if (realmode) LockData(0);                          /* far pointers into DGROUP stay valid */
    jpg_alloc = galloc;
    jpg_free = gfree;
    rowbuf = (unsigned char far *)galloc(8192);
    rgbrow = (unsigned char far *)galloc(4096 * 3);
    if (!rowbuf || !rgbrow) return 0;
    GetProfileString("RdcUsbCam", "RdcUsbCamFolder", "C:\\", folder, sizeof(folder));
    if (!hprev) {
        memset(&wc, 0, sizeof(wc));
        wc.lpfnWndProc = MainProc;
        wc.hInstance = hi;
        wc.hIcon = LoadIcon(hi, MAKEINTRESOURCE(1));
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = "RDCUCAM";
        if (!RegisterClass(&wc)) return 0;
    }
    for (d = 0; !d && dosbuf >= 8192U; dosbuf -= 8192U) {
        d = GlobalDosAlloc(dosbuf);
        if (d) break;
    }
    dos_sel = LOWORD(d);
    dos_seg = HIWORD(d);
    pb = dos_sel ? find() : NULL;
    have_usb = pb != NULL;
    w = cx - 40 > 700 ? 700 : cx - 40;
    h = cy - 40 > 560 ? 560 : cy - 40;
    hMain = CreateWindow("RDCUCAM", RDCU_TITLE_CAMERA, WS_OVERLAPPEDWINDOW, (cx - w) / 2, (cy - h) / 3, w, h, NULL,
                         NULL, hi, NULL);
    ShowWindow(hMain, show);
    UpdateWindow(hMain);
    list_cams();
    if (opt.mode >= 0 && opt.mode < nmodes) {
        mode = opt.mode;
        automode = 0;
        SendMessage(hCtl[1], CB_SETCURSEL, mode, 0);
    }
    if (cam >= 0 && mode >= 0) cam_start();
    enable_ctls();
    status();
    InvalidateRect(hMain, NULL, TRUE);
    SetTimer(hMain, 1, POLLMS, NULL);
    SetTimer(hMain, 2, LISTMS, NULL);
    while (GetMessage(&m, NULL, 0, 0)) {
        TranslateMessage(&m);
        DispatchMessage(&m);
    }
    free_strips();
    if (hFrame) GlobalFree(hFrame);
    if (hPal) DeleteObject(hPal);
    if (dos_sel) GlobalDosFree(dos_sel);
    return 0;
}
