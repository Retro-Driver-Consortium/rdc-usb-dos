/* rdcucamc.h - the camera program's parts that call nothing of Windows (roadmap
   Phase 9, task 9.2; design record 0036, section 6): the command line's options, a
   file's name, the end of a saved file, the little-endian words and the DIB and AVI
   headers, the colour conversion and the preview's geometry. Shared by RDCUCAM.EXE
   and its host test (tests/wintools/camtest.c); written new in rdc-usb-dos, the
   program itself adapted from WINUSB 1.4-pre's src/win/wincam.c. */
#ifndef RDCUCAMC_H
#define RDCUCAMC_H

#include <stdio.h>
#include "rdcuapi.h"

#define CAM_AUTO_WIDEST 640     /* the list's own choices are no wider */

#define CAM_STRIPMAX    32000U  /* a preview strip's bytes */
#define CAM_RAWW        4096    /* the widest raw frame, pixels: a row buffer's size */
#define CAM_RAWH        16384   /* the tallest, rows: a signed row counter steps past it safely */
#define CAM_AVI_HDR     224UL   /* RIFF, hdrl list, movi list header: first chunk */

/* the command line's options: /MODE n, /SNAP, /REC s, /QUIT */
struct cam_opts {
    int mode;                   /* -1: the list's default, else a mode's number */
    int snap, rec, quit;
};

/* the command line's words, each a switch */
void cam_parse(const char *p, struct cam_opts *o);

/* The list's own choice: the first of the modes the driver takes that are no wider
   than widest, in the order cam_next_mode goes down; -1 where there is none. */
int cam_first_mode(const struct rdcu_cammode *m, int n, unsigned widest);

/* The mode to try after at, which the driver refused for memory: of the modes it
   takes (maxsize not 0) and are no wider than widest, in the order of a smaller picture and at one size
   Motion-JPEG first, the first after at; -1 where there is none. */
int cam_next_mode(const struct rdcu_cammode *m, int n, int at, unsigned widest);

/* a file name <folder>\<base>NNN.<ext>, zero-ended, cut where size is too small */
void cam_name(char *out, unsigned size, const char *folder, const char *base,
              const char *ext, int n);

/* the end of a saved file: 0 when every write and the close succeeded, else -1;
   an error before the close is kept, as is the close's own (a buffered last write
   can fail only as the stream is flushed there) */
int cam_save_close(FILE *f, int err);

/* a bounded text of at most size - 1 bytes, always zero-ended: the specifiers %s, %c,
   %d, %u, %ld, %lu and %%, a zero padding width as %02lu; text past the buffer is cut */
unsigned cam_format(char *out, unsigned size, const char *fmt, ...);

/* the little-endian words and a DIB's information header (40 bytes) */
void cam_put16(unsigned char *p, unsigned v);
void cam_put32(unsigned char *p, unsigned long v);
void cam_dib_header(unsigned char *b, int w, int h, unsigned long comp);

/* a 24-bit row's bytes, padded to a multiple of 4 */
unsigned cam_stride(int w);

/* an AVI file's header: its first 224 bytes, from the frame's interval and the totals */
struct cam_avi {
    unsigned long us;           /* the frame's interval, microseconds */
    unsigned long maxchunk;     /* the largest frame's bytes */
    unsigned long frames;
    unsigned long bytes;        /* the movi list's chunks so far */
    int w, h;
    int mjpg;                   /* 1: Motion-JPEG as the camera sent it */
};
void cam_avi_header(unsigned char *b, const struct cam_avi *a);

/* the colour conversion's tables, built once; the palette's block (4096 bytes) if given */
extern const unsigned char cam_vga[16][3];
extern unsigned char cam_dith[16][256];
extern signed char cam_bayer4[16];
void cam_tables(unsigned char *vga_lut);
unsigned char cam_clamp(int v);
#define CLP(v) cam_clamp(v)

/* a YUY2 or NV12 row's 3 bytes a pixel in B, G, R */
void cam_yuv_row(unsigned char *o, const unsigned char *py, const unsigned char *puv,
                 int w, int yuy2);

/* a raw frame the program's row buffers can take: 1 when the width is 1 to CAM_RAWW
   pixels, the height is 1 to CAM_RAWH, the frame holds every row of its format (YUY2 two
   bytes a pixel, NV12 a plane and a half) and its width is even, as is its height for
   NV12: a pair of pixels shares its chroma, else 0 */
int cam_raw_ok(int yuy2, long w, long h, unsigned long framelen);

/* a movie's frame interval in microseconds from the milliseconds the first frame to the
   last took and the frames' count; 0 when it cannot be told. Divides before it
   multiplies, so a recording of hours does not wrap 32 bits */
unsigned long cam_frame_us(unsigned long ms, unsigned long frames);

/* the preview's geometry for a w x h frame in an aw x ah area; with no picture or no
   area, pw and ph are 0 and the scales stay at least 1 */
struct cam_layout {
    int pk, pf;                 /* the scale down and up */
    int pw, ph;                 /* the preview's size */
    unsigned stride, spr;       /* a row's bytes and a strip's rows */
};
void cam_layout(int w, int h, int aw, int ah, int bpp, struct cam_layout *l);

#endif
