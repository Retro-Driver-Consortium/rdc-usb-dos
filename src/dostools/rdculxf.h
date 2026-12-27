/* rdculxf.h - the DOS tool's text of RDCU_FN_LOGX's answer, the log's combined
   export (design record 0007, section 16; design record 0012, section 7):
   the image walked by the sizes it gives, each text section's lines, the
   export's counts, any other section named by its kind and size. Kept apart
   from DOS so that the host test (tests/dostool/tooltest.c) runs the same
   code as RDCUTRDO.EXE.

   Written new in rdc-usb-dos. */
#ifndef RDCULXF_H
#define RDCULXF_H

/* the text's sink: n bytes at s, CR LF line ends */
typedef void (*lx_out)(void *ctx, const char *s, unsigned n);

/* The text of an image of n bytes (retlen, at most the buffer's) at img; 0
   when the image held, 1 when its header or a section did not (said in the
   text, nothing read past n) */
int lx_show(const unsigned char *img, unsigned long n, lx_out out, void *ctx);

#endif
