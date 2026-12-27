/* rdcucamf.h - the camera frame files of the DOS camera tool (roadmap Phase 9, task 9.3):
   a YUY2 or NV12 frame written as a 24-bit BMP, and a Motion-JPEG frame written as a .JPG
   file. Kept apart from DOS and from the tool's command line in rdcucamf.c so that the host
   test (tests/dostool/camftest.c) runs the same code as the tool.

   The frames are the cameras' own: YUY2 is Y0 U Y1 V a pixel pair, NV12 a Y plane of w*h
   bytes and then the U and V bytes interleaved a pair a pixel pair, both of an even width
   and, for NV12, an even height. The colour conversion is WINUSB's camera path (BT.601,
   Y 16 to 235), and the BMP is WINUSB's camera's: bottom-up rows in B, G, R, each row padded
   to four bytes, with a 40-byte information header (roadmap question 850). A Motion-JPEG
   frame is written as the camera sent it, byte for byte, and a frame without SOI or EOI is
   refused (question 851).

   Written new in rdc-usb-dos; the conversion follows WINUSB 1.4-pre's src/win/wincam.c
   (its yuv_row and make_tables) as read, no line of it copied. */
#ifndef RDCUCAMF_H
#define RDCUCAMF_H

#include <stdio.h>

/* A frame of more than 64 KB is addressed across its segments: a huge pointer in the
   16-bit large model (normalized on every step), a plain pointer elsewhere. The frame
   must be one huge block, its segments consecutive, for the whole-frame writers. */
#ifndef CAMF_HUGE
#if defined(__WATCOMC__) && (defined(__LARGE__) || defined(__HUGE__))
#define CAMF_HUGE __huge
#else
#define CAMF_HUGE
#endif
#endif

/* the camera formats */
#define CF_YUY2     0
#define CF_NV12     1
#define CF_MJPEG    2

/* what a call gives */
#define CF_OK       0
#define CF_E_FMT    1           /* not YUY2, NV12 or MJPEG where one of them is wanted */
#define CF_E_SIZE   2           /* a width, a height or a byte count out of range */
#define CF_E_FRAME  3           /* fewer bytes than the format's frame */
#define CF_E_JPG    4           /* not a JPEG: no SOI, or no EOI */
#define CF_E_IO     5           /* the file could not be written whole */

#define CF_BMP_HDR  54          /* the file header and the information header */

/* The widest frame written as a BMP: its converted row, CF_MAX_W * 3 bytes, is an
   ordinary buffer, and in the 16-bit large model an ordinary far pointer must not run
   past the end of its 64 KB segment; 4,096 pixels, 12,288 bytes, holds every camera
   width this tool is meant for */
#define CF_MAX_W    4096

/* The bytes a BMP of w by h takes: CF_BMP_HDR and the rows, each padded to four bytes;
   0 where a dimension is 0, the width is above CF_MAX_W or the count passes 32 bits */
unsigned long cf_bmp_size(unsigned w, unsigned h);

/* The bytes a frame of w by h takes: 2*w*h for YUY2, 3*w*h/2 for NV12; 0 for a format
   whose size is not fixed by its dimensions (MJPEG), an odd width, or an odd height for
   NV12 */
unsigned long cf_frame_bytes(unsigned w, unsigned h, int fmt);

/* The BMP's 54 bytes for w by h, bottom-up 24-bit; CF_OK or CF_E_SIZE */
int cf_bmp_header(unsigned char *hdr, unsigned w, unsigned h);

/* One frame row converted into out, w pixels of three bytes in B, G, R: for YUY2 yrow is
   the row's start and uvrow is not read; for NV12 yrow is the Y row and uvrow the U and V
   pair of the rows y/2. CF_OK or CF_E_FMT/CF_E_SIZE (a width of 0, odd or above
   CF_MAX_W) */
int cf_row_bgr(unsigned char *out, const unsigned char CAMF_HUGE *yrow,
               const unsigned char CAMF_HUGE *uvrow, unsigned w, int fmt);

/* Return zero after writing all bytes of one segment-bounded piece. */
struct cf_sink {
    int (*write)(void *, const unsigned char *, unsigned);
    void *ctx;
};

int cf_bmp_write(const struct cf_sink *sink, const unsigned char CAMF_HUGE *frame,
                 unsigned long len, unsigned w, unsigned h, int fmt, unsigned char *row);
int cf_jpg_write(const struct cf_sink *sink, const unsigned char CAMF_HUGE *frame,
                 unsigned long len);
int cf_jpg_valid(const unsigned char CAMF_HUGE *frame, unsigned long len);

#ifndef CF_NO_STDIO
/* The frame written as a BMP file, rows bottom-up: f is written from its current place,
   frame holds len bytes, and row is a buffer of at least w*3 bytes. CF_OK, or CF_E_*; a
   write that fails is CF_E_IO and nothing after it is written */
int cf_bmp_save(FILE *f, const unsigned char CAMF_HUGE *frame, unsigned long len,
                unsigned w, unsigned h, int fmt, unsigned char *row);

/* The Motion-JPEG frame written as a .JPG file, its bytes as the camera sent them: f is
   written from its current place. A frame that is not SOI ... EOI is refused unwritten
   (CF_E_JPG); a write that fails is CF_E_IO */
int cf_jpg_save(FILE *f, const unsigned char CAMF_HUGE *frame, unsigned long len);

#endif

#endif
