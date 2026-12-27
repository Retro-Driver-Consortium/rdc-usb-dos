/* camftest.c - the host test of the DOS camera tool's frame files (src/dostools/rdcucamf.c;
   roadmap Phase 9, task 9.3): the BMP's size and header, one YUY2 and one NV12 row
   converted to B, G, R by WINUSB's camera's BT.601 tables, a whole frame written bottom-up
   with its rows padded, and a Motion-JPEG frame written as a .JPG and refused when it is
   not one.

   Written new in rdc-usb-dos; test code, not a driver of this project.

   Built for the build host and run by scripts/build.ps1 and scripts/build.sh; a failure
   stops the build. Usage: camftest. Exit 0 when every check passes, 1 otherwise. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdcucamf.h"

static int checks, fails;

static void check(int cond, const char *what, int line)
{
    checks++;
    if (!cond) {
        fails++;
        printf("FAIL camftest.c:%d: %s\n", line, what);
    }
}
#define CHECK(c, w) check((c) != 0, (w), __LINE__)

static unsigned long get32(const unsigned char *p)
{
    return (unsigned long)p[0] | ((unsigned long)p[1] << 8) |
           ((unsigned long)p[2] << 16) | ((unsigned long)p[3] << 24);
}

static unsigned get16(const unsigned char *p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8);
}

/* a file's bytes, read back from its start; the count read, or -1 */
static long read_back(FILE *f, unsigned char *out, long max)
{
    long n;
    rewind(f);
    n = (long)fread(out, 1, (size_t)max, f);
    return n;
}

int main(void)
{
    unsigned char hdr[CF_BMP_HDR], row[64], buf[256], frame[16] = { 0 };
    FILE *f;
    long n;

    /* the sizes */
    CHECK(cf_bmp_size(2, 2) == 70, "2 by 2: 54 bytes and two rows of 8");
    CHECK(cf_bmp_size(4, 2) == 78, "4 by 2: two rows of 12");
    CHECK(cf_bmp_size(0, 2) == 0 && cf_bmp_size(2, 0) == 0, "a dimension of 0: no BMP");
    CHECK(cf_bmp_size(65535, 65535) == 0, "a width past CF_MAX_W: no BMP");
    {
        /* past 32 bits within CF_MAX_W: a height only a 32-bit unsigned holds */
        unsigned tall = (unsigned)-1;
        if (tall > 0xFFFFu)
            CHECK(cf_bmp_size(CF_MAX_W, tall) == 0, "a size past 32 bits: no BMP");
    }
    CHECK(cf_frame_bytes(2, 2, CF_YUY2) == 8, "YUY2: two bytes a pixel");
    CHECK(cf_frame_bytes(2, 2, CF_NV12) == 6, "NV12: a Y plane and half as many U and V");
    CHECK(cf_frame_bytes(2, 2, CF_MJPEG) == 0, "MJPEG: the frame's own length");
    CHECK(cf_frame_bytes(3, 2, CF_YUY2) == 0 && cf_frame_bytes(2, 3, CF_NV12) == 0,
          "an odd width, or an odd height for NV12: no frame");

    /* the header: 2 by 2, two rows of 8 bytes with 2 of padding each */
    CHECK(cf_bmp_header(hdr, 2, 2) == CF_OK, "2 by 2: the header");
    CHECK(hdr[0] == 'B' && hdr[1] == 'M', "the file's mark");
    CHECK(get32(hdr + 2) == 70, "the file's bytes");
    CHECK(get32(hdr + 10) == 54, "the first pixel's place");
    CHECK(get32(hdr + 14) == 40 && get16(hdr + 26) == 1 && get16(hdr + 28) == 24,
          "the information header, one plane, 24 bits");
    CHECK(get32(hdr + 18) == 2 && get32(hdr + 22) == 2, "the size");
    CHECK(get32(hdr + 30) == 0 && get32(hdr + 34) == 16, "no compression, two rows of 8");
    CHECK(cf_bmp_header(hdr, 0, 2) == CF_E_SIZE, "a dimension of 0: no header");

    /* one row: neutral U and V give the luma range's black and white */
    frame[0] = 16; frame[1] = 128; frame[2] = 235; frame[3] = 128;
    CHECK(cf_row_bgr(row, frame, NULL, 2, CF_YUY2) == CF_OK, "YUY2: one row");
    CHECK(row[0] == 0 && row[1] == 0 && row[2] == 0, "Y 16: black");
    CHECK(row[3] == 255 && row[4] == 255 && row[5] == 255, "Y 235: white");

    /* one coloured row: Y 81 and 145, U 90, V 200 */
    frame[0] = 81; frame[1] = 90; frame[2] = 145; frame[3] = 200;
    CHECK(cf_row_bgr(row, frame, NULL, 2, CF_YUY2) == CF_OK, "YUY2: a colour row");
    CHECK(row[0] == 0 && row[1] == 32 && row[2] == 191, "Y 81, U 90, V 200");
    CHECK(row[3] == 73 && row[4] == 106 && row[5] == 255, "Y 145, U 90, V 200");

    /* one NV12 row, its U and V distinct so that exchanging them is caught */
    frame[0] = 16; frame[1] = 235; frame[2] = 90; frame[3] = 240;
    CHECK(cf_row_bgr(row, frame, frame + 2, 2, CF_NV12) == CF_OK, "NV12: one row");
    CHECK(row[0] == 0 && row[1] == 0 && row[2] == 179, "NV12: Y 16, U 90, V 240");
    CHECK(row[3] == 178 && row[4] == 179 && row[5] == 255, "NV12: Y 235, U 90, V 240");

    CHECK(cf_row_bgr(row, frame, NULL, 3, CF_YUY2) == CF_E_SIZE, "an odd width: no row");
    CHECK(cf_row_bgr(row, frame, NULL, 2, CF_MJPEG) == CF_E_FMT, "MJPEG: no row");

    /* the widest BMP: CF_MAX_W pixels, a row of 3 * CF_MAX_W bytes in an ordinary buffer;
       two more are refused by every call before anything is converted or written (the
       buffers are of the wider size, so a copy that converts anyway fails by its answer) */
    {
        unsigned wide = CF_MAX_W + 2, x;
        unsigned long fs = (unsigned long)wide * 2 * 2;
        unsigned char *wf = (unsigned char *)malloc((size_t)fs);
        unsigned char *wrow = (unsigned char *)malloc((size_t)wide * 3);
        CHECK(CF_MAX_W == 4096, "the widest BMP is 4,096 pixels");
        CHECK(cf_bmp_size(CF_MAX_W, 1) == CF_BMP_HDR + 3UL * CF_MAX_W, "4,096 by 1: one row");
        CHECK(cf_bmp_size(wide, 1) == 0 && cf_bmp_size(32768u, 1) == 0, "wider: no BMP");
        CHECK(cf_bmp_header(hdr, wide, 1) == CF_E_SIZE, "wider: no header");
        CHECK(wf != NULL && wrow != NULL, "a wide frame and its row");
        if (wf && wrow) {
            for (x = 0; x < fs; x += 2) {
                wf[x] = 16; wf[x + 1] = 128;
            }
            CHECK(cf_row_bgr(wrow, wf, NULL, CF_MAX_W, CF_YUY2) == CF_OK, "4,096: a row");
            CHECK(cf_row_bgr(wrow, wf, NULL, wide, CF_YUY2) == CF_E_SIZE, "wider: no row");
            f = tmpfile();
            CHECK(f != NULL, "a place for the wide BMPs");
            if (f) {
                CHECK(cf_bmp_save(f, wf, fs, wide, 2, CF_YUY2, wrow) == CF_E_SIZE, "wider: refused");
                CHECK(ftell(f) == 0, "wider: nothing written");
                CHECK(cf_bmp_save(f, wf, fs, CF_MAX_W, 2, CF_YUY2, wrow) == CF_OK, "4,096 by 2: written");
                CHECK((unsigned long)ftell(f) == cf_bmp_size(CF_MAX_W, 2), "4,096 by 2: its whole size");
                fclose(f);
            }
        }
        free(wrow);
        free(wf);
    }

    /* a whole frame: 2 by 2, the bottom row first, each row padded to four bytes; the
       YUY2 bottom row is the colour row above, the NV12 bottom row the same Y values
       with neutral U and V, so grey */
    {
        static const unsigned char yuy2[8] = { 16, 128, 235, 128, 81, 90, 145, 200 };
        static const unsigned char nv12[6] = { 16, 235, 81, 145, 128, 128 };
        static const struct {
            const unsigned char *src;
            unsigned long len;
            int fmt;
            int b0, b1, b2, c0, c1, c2;
        } fr[2] = {
            { yuy2, 8, CF_YUY2, 0, 32, 191, 73, 106, 255 },
            { nv12, 6, CF_NV12, 76, 76, 76, 150, 150, 150 }
        };
        int k;
        for (k = 0; k < 2; k++) {
            f = tmpfile();
            CHECK(f != NULL, "a place for the BMP");
            if (!f)
                continue;
            CHECK(cf_bmp_save(f, fr[k].src, fr[k].len, 2, 2, fr[k].fmt, row) == CF_OK,
                  "2 by 2: written");
            n = read_back(f, buf, sizeof(buf));
            CHECK(n == 70, "2 by 2: 70 bytes");
            CHECK(get32(buf + 2) == 70, "the file's own size");
            if (n == 70) {
                CHECK(buf[54] == fr[k].b0 && buf[55] == fr[k].b1 && buf[56] == fr[k].b2,
                      "bottom row, first pixel");
                CHECK(buf[57] == fr[k].c0 && buf[58] == fr[k].c1 && buf[59] == fr[k].c2,
                      "bottom row, second pixel");
                CHECK(buf[60] == 0 && buf[61] == 0, "the bottom row's padding");
                CHECK(buf[62] == 0 && buf[63] == 0 && buf[64] == 0, "top row, first pixel");
                CHECK(buf[65] == 255 && buf[66] == 255 && buf[67] == 255, "top row, second pixel");
                CHECK(buf[68] == 0 && buf[69] == 0, "the top row's padding");
            }
            fclose(f);
        }
    }

    /* a frame larger than 64 KB: 320 by 240 YUY2, 153,600 bytes, written whole; the
       bottom row's last pair and the top row's first pair are the colour row above, the
       rest black, so the two coloured ends land at the file's own ends */
    {
        unsigned long fs = 320UL * 240UL * 2, i;
        unsigned char *big = (unsigned char *)malloc((size_t)fs);
        unsigned char *bigrow = (unsigned char *)malloc(320UL * 3);
        unsigned char six[6];
        long expect = (long)cf_bmp_size(320, 240);
        CHECK(big != NULL && bigrow != NULL, "a 320 by 240 frame and its row");
        if (big && bigrow) {
            for (i = 0; i < fs; i += 4) {
                big[i] = 16; big[i + 1] = 128; big[i + 2] = 16; big[i + 3] = 128;
            }
            big[0] = 81; big[1] = 90; big[2] = 145; big[3] = 200;
            big[fs - 4] = 81; big[fs - 3] = 90; big[fs - 2] = 145; big[fs - 1] = 200;
            f = tmpfile();
            CHECK(f != NULL, "a place for the big BMP");
            if (f) {
                CHECK(cf_bmp_save(f, big, fs, 320, 240, CF_YUY2, bigrow) == CF_OK,
                      "320 by 240: written");
                CHECK((long)ftell(f) == expect, "320 by 240: its whole size");
                fseek(f, 1008, SEEK_SET);       /* the bottom row's last pair */
                CHECK(fread(six, 1, 6, f) == 6, "the bottom row's last pair read");
                CHECK(six[0] == 0 && six[1] == 32 && six[2] == 191 &&
                      six[3] == 73 && six[4] == 106 && six[5] == 255,
                      "the bottom row's last pair");
                fseek(f, 229494, SEEK_SET);     /* the top row's first pair */
                CHECK(fread(six, 1, 6, f) == 6, "the top row's first pair read");
                CHECK(six[0] == 0 && six[1] == 32 && six[2] == 191 &&
                      six[3] == 73 && six[4] == 106 && six[5] == 255,
                      "the top row's first pair");
                fseek(f, 54, SEEK_SET);
                CHECK(fread(six, 1, 3, f) == 3 && six[0] == 0 && six[1] == 0 && six[2] == 0,
                      "a black pixel where the frame is black");
                fclose(f);
            }
            free(bigrow);
            free(big);
        }
    }

    /* a refusal writes nothing */
    f = tmpfile();
    CHECK(f != NULL, "a place for a refused frame");
    if (f) {
        CHECK(cf_bmp_save(f, frame, 2, 2, 2, CF_YUY2, row) == CF_E_FRAME, "a short frame: refused");
        CHECK(ftell(f) == 0, "a short frame: nothing written");
        CHECK(cf_bmp_save(f, frame, 8, 2, 2, CF_MJPEG, row) == CF_E_FMT, "MJPEG as a BMP: refused");
        CHECK(ftell(f) == 0, "MJPEG as a BMP: nothing written");
        fclose(f);
    }

    /* a Motion-JPEG frame as a .JPG */
    frame[0] = 0xFF; frame[1] = 0xD8; frame[2] = 0x01; frame[3] = 0x02;
    frame[4] = 0xFF; frame[5] = 0xD9;
    f = tmpfile();
    CHECK(f != NULL, "a place for the JPG");
    if (f) {
        CHECK(cf_jpg_save(f, frame, 6) == CF_OK, "a JPEG: written");
        n = read_back(f, buf, sizeof(buf));
        CHECK(n == 6 && memcmp(buf, frame, 6) == 0, "a JPEG: its own bytes");
        fclose(f);
    }
    f = tmpfile();
    CHECK(f != NULL, "a place for a refused JPG");
    if (f) {
        frame[0] = 0x00;
        CHECK(cf_jpg_save(f, frame, 6) == CF_E_JPG, "no SOI: refused");
        CHECK(ftell(f) == 0, "no SOI: nothing written");
        frame[0] = 0xFF; frame[5] = 0x00;
        CHECK(cf_jpg_save(f, frame, 6) == CF_E_JPG, "no EOI: refused");
        CHECK(cf_jpg_save(f, frame, 3) == CF_E_JPG, "too short: refused");
        CHECK(ftell(f) == 0, "no EOI: nothing written");
        fclose(f);
    }

    printf("camftest: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
