/*
 * camtest.c - the host test of the camera program's pure parts (design record 0036,
 * section 6; step C5): src/wintools/rdcucamc.c's command line, file names, the
 * little-endian words, the DIB and AVI headers, the colour conversion and the
 * preview's geometry, and the interface's structures as src/wintools/rdcucam.c
 * reads them. Built for the build host and run; each altered copy (tests/wintools/
 * camalter.py) must fail. Exit code 0 when every check passes.
 */
/* close and fileno, which a save's final flush is made to fail through; C89's headers
   hide them without this */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stddef.h>
#include <string.h>
#include <unistd.h>
#include "rdcuapi.h"
#include "rdcucamc.h"

static int checks, fails;

static void ck(int ok, const char *what)
{
    checks++;
    if (!ok) {
        fails++;
        printf("FAIL %s\n", what);
    }
}

static void ck_int(long got, long want, const char *what)
{
    checks++;
    if (got != want) {
        fails++;
        printf("FAIL %s\n  got:  %ld\n  want: %ld\n", what, got, want);
    }
}

static void ck_u(unsigned long got, unsigned long want, const char *what)
{
    checks++;
    if (got != want) {
        fails++;
        printf("FAIL %s\n  got:  %lu\n  want: %lu\n", what, got, want);
    }
}

static void ck_str(const char *got, const char *want, const char *what)
{
    checks++;
    if (strcmp(got, want)) {
        fails++;
        printf("FAIL %s\n  got:  [%s]\n  want: [%s]\n", what, got, want);
    }
}

/* a little-endian double word at p */
static unsigned long rd32(const unsigned char *p)
{
    return (unsigned long)p[0] | ((unsigned long)p[1] << 8) |
           ((unsigned long)p[2] << 16) | ((unsigned long)p[3] << 24);
}

/* a four-character code at p */
static void ck_cc(const unsigned char *p, const char *want, const char *what)
{
    checks++;
    if (memcmp(p, want, 4)) {
        fails++;
        printf("FAIL %s\n  got:  [%c%c%c%c]\n  want: [%s]\n", what, p[0], p[1], p[2], p[3], want);
    }
}

/* ---- the interface's structures as the program reads them ---- */

static void test_interface(void)
{
    ck_int((long)sizeof(struct rdcu_apireq), RDCU_REQ_BYTES, "struct rdcu_apireq's size");
    ck_int((long)offsetof(struct rdcu_apireq, fn), RDCU_REQ_FN, "the request's fn offset");
    ck_int((long)offsetof(struct rdcu_apireq, status), RDCU_REQ_STATUS, "the request's status offset");
    ck_int((long)offsetof(struct rdcu_apireq, arg0), RDCU_REQ_ARG0, "the request's arg0 offset");
    ck_int((long)offsetof(struct rdcu_apireq, arg1), RDCU_REQ_ARG1, "the request's arg1 offset");
    ck_int((long)offsetof(struct rdcu_apireq, buflen), RDCU_REQ_BUFLEN, "the request's buflen offset");
    ck_int((long)offsetof(struct rdcu_apireq, retlen), RDCU_REQ_RETLEN, "the request's retlen offset");
    ck_int((long)offsetof(struct rdcu_apireq, buf), RDCU_REQ_BUF, "the request's buf offset");
    ck_int((long)sizeof(struct rdcu_camdev), RDCU_CAMDEV_BYTES, "struct rdcu_camdev's size");
    ck_int((long)offsetof(struct rdcu_camdev, id), RDCU_CAMDEV_ID, "the camera's id offset");
    ck_int((long)offsetof(struct rdcu_camdev, nmodes), RDCU_CAMDEV_NMODES, "the camera's nmodes offset");
    ck_int((long)offsetof(struct rdcu_camdev, gone), RDCU_CAMDEV_GONE, "the camera's gone offset");
    ck_int((long)offsetof(struct rdcu_camdev, usbdev), RDCU_CAMDEV_USBDEV, "the camera's usbdev offset");
    ck_int((long)offsetof(struct rdcu_camdev, name), RDCU_CAMDEV_NAME, "the camera's name offset");
    ck_int((long)sizeof(struct rdcu_cammode), RDCU_CAMMODE_BYTES, "struct rdcu_cammode's size");
    ck_int((long)offsetof(struct rdcu_cammode, type), RDCU_CAMMODE_TYPE, "the mode's type offset");
    ck_int((long)offsetof(struct rdcu_cammode, w), RDCU_CAMMODE_W, "the mode's w offset");
    ck_int((long)offsetof(struct rdcu_cammode, h), RDCU_CAMMODE_H, "the mode's h offset");
    ck_int((long)offsetof(struct rdcu_cammode, interval), RDCU_CAMMODE_INTERVAL, "the mode's interval offset");
    ck_int((long)offsetof(struct rdcu_cammode, maxsize), RDCU_CAMMODE_MAXSIZE, "the mode's maxsize offset");
    ck_int((long)sizeof(struct rdcu_frame), RDCU_FRAME_BYTES, "struct rdcu_frame's size");
    ck_int((long)offsetof(struct rdcu_frame, size), RDCU_FRAME_SIZE, "the frame's size offset");
    ck_int((long)offsetof(struct rdcu_frame, w), RDCU_FRAME_W, "the frame's w offset");
    ck_int((long)offsetof(struct rdcu_frame, type), RDCU_FRAME_TYPE, "the frame's type offset");
    ck_int(RDCU_FN_CAM_DEVS, 0x0060, "RDCU_FN_CAM_DEVS's code");
    ck_int(RDCU_FN_CAM_MODES, 0x0061, "RDCU_FN_CAM_MODES's code");
    ck_int(RDCU_FN_CAM_START, 0x0062, "RDCU_FN_CAM_START's code");
    ck_int(RDCU_FN_CAM_STOP, 0x0063, "RDCU_FN_CAM_STOP's code");
    ck_int(RDCU_FN_CAM_FRAME, 0x0064, "RDCU_FN_CAM_FRAME's code");
    ck_int(RDCU_CAM_YUY2, 1, "RDCU_CAM_YUY2's value");
    ck_int(RDCU_CAM_MJPEG, 2, "RDCU_CAM_MJPEG's value");
    ck_int(RDCU_CAM_NV12, 3, "RDCU_CAM_NV12's value");
}

/* ---- the command line ---- */

static void parse(const char *cmd, struct cam_opts *o)
{
    memset(o, 0, sizeof(*o));
    o->mode = -1;
    cam_parse(cmd, o);
}

static void test_parse(void)
{
    struct cam_opts o;
    parse("", &o);
    ck(o.mode == -1 && !o.snap && !o.rec && !o.quit, "an empty command line keeps the defaults");
    parse(" /MODE 3 /SNAP /QUIT ", &o);
    ck(o.mode == 3 && o.snap && !o.rec && o.quit, "/MODE 3, /SNAP and /QUIT");
    parse("/REC 5", &o);
    ck(o.mode == -1 && o.rec == 5, "/REC 5 records five seconds");
    parse("/REC 0", &o);
    ck(o.rec == 10, "/REC 0 records ten seconds, as WINUSB does");
    parse("/REC", &o);
    ck(o.rec == 10, "/REC with no number records ten seconds");
    parse("/MODE", &o);
    ck(o.mode == 0, "/MODE with no number takes the first mode");
    parse("/mode 7", &o);
    ck(o.mode == 7, "a lower-case /mode is taken");
    parse("/REC 99999 /MODE 32768", &o);
    ck(o.rec == 32767 && o.mode == 32767, "a number past 16 bits stops at the largest");
    parse("/REC 65537", &o);
    ck(o.rec == 32767, "a number that would wrap a 16-bit int stops at the largest");
    parse("/MODE 32767", &o);
    ck(o.mode == 32767, "the largest number is taken");
    parse("/snap /quit", &o);
    ck(o.snap && o.quit, "lower-case /snap and /quit are taken");
    parse("\t/SNAP\t", &o);
    ck(o.snap, "/SNAP between tabs is taken");
    parse("/MODE 3oops /SNAP", &o);
    ck(o.mode == -1 && o.snap, "a /MODE number with other characters joined to it is passed over");
    parse("/REC 5s", &o);
    ck(!o.rec, "a /REC number with other characters joined to it is passed over");
    parse("/MODE abc", &o);
    ck(o.mode == -1, "/MODE followed by no number but other characters is passed over");
    parse("/MODE 3/SNAP", &o);
    ck(o.mode == 3 && o.snap, "a switch joined to the number ends it");
    parse("/MODE\t3 /SNAP", &o);
    ck(o.mode == 3 && o.snap, "a tab stands before a number");
    parse("/REC\t5s", &o);
    ck(!o.rec, "a joined /REC number after a tab is passed over");
    parse("/MODE\t3oops", &o);
    ck(o.mode == -1, "a joined /MODE number after a tab is passed over");
    parse("/MODEX 2", &o);
    ck(o.mode == -1, "a longer word than /MODE is not it");
    parse("/FOO /SNAP", &o);
    ck(o.snap && o.mode == -1, "an unknown switch is passed over");
}

/* ---- a file's name ---- */

static void test_name(void)
{
    char b[160];
    cam_name(b, sizeof(b), "C:\\PICS", "PHOTO", "BMP", 7);
    ck_str(b, "C:\\PICS\\PHOTO007.BMP", "a folder, a base and three digits");
    cam_name(b, sizeof(b), "C:", "PHOTO", "BMP", 1);
    ck_str(b, "C:PHOTO001.BMP", "a drive root takes no second backslash");
    cam_name(b, sizeof(b), "PICS\\", "VIDEO", "AVI", 12);
    ck_str(b, "PICS\\VIDEO012.AVI", "a folder ending in a backslash takes no second one");
    cam_name(b, sizeof(b), "", "PHOTO", "BMP", 1);
    ck_str(b, "PHOTO001.BMP", "an empty folder leaves the base first");
    cam_name(b, sizeof(b), "C:\\PICS", "PHOTO", "BMP", 1000);
    ck_str(b, "C:\\PICS\\PHOTO999.BMP", "a number past 999 is 999");
    cam_name(b, sizeof(b), "C:\\PICS", "PHOTO", "BMP", -5);
    ck_str(b, "C:\\PICS\\PHOTO999.BMP", "a negative number is 999");
    memset(b, 'X', sizeof(b));
    cam_name(b, 6, "AB", "C", "D", 1);
    ck_str(b, "AB\\C0", "a small buffer is cut and zero-ended");
    memset(b, 'X', sizeof(b));
    cam_name(b, 1, "AB", "C", "D", 1);
    ck_str(b, "", "a buffer of one byte holds the zero alone");
    memset(b, 'X', sizeof(b));
    cam_name(b, 0, "AB", "C", "D", 1);
    ck(b[0] == 'X', "a buffer of no bytes is not written");
}

/* ---- the bounded text ---- */

static void test_format(void)
{
    char b[64], t[16];
    int i;

    cam_format(b, sizeof(b), "%s %u %d %lu %c%%", "ab", 7u, -3, 123456UL, 'z');
    ck_str(b, "ab 7 -3 123456 z%", "the bounded text's specifiers");
    cam_format(b, sizeof(b), "%02lu:%02lu", 5UL, 42UL);
    ck_str(b, "05:42", "a zero-padded number");
    cam_format(b, sizeof(b), "%03d", -4);
    ck_str(b, "-04", "a zero-padded negative number");
    cam_format(b, sizeof(b), "%lu", 0UL);
    ck_str(b, "0", "a zero");
    cam_format(b, sizeof(b), "%c%c", 'A', 'B');
    ck_str(b, "AB", "characters");
    cam_format(b, sizeof(b), "%s", "");
    ck_str(b, "", "an empty text");

    memset(t, 'X', sizeof(t));
    cam_format(t, 8, "%s", "abcdefghij");
    ck_str(t, "abcdefg", "text past the buffer is cut");
    for (i = 8; i < (int)sizeof(t); i++) ck(t[i] == 'X', "no byte is written past the buffer");
    memset(t, 'X', sizeof(t));
    cam_format(t, 1, "%s", "abc");
    ck_int(t[0], 0, "a buffer of one byte holds the zero alone");
    ck_int(t[1], 'X', "no byte is written past a buffer of one byte");
    memset(t, 'X', sizeof(t));
    cam_format(t, 0, "%s", "abc");
    ck_int(t[0], 'X', "a buffer of no bytes is not written");

    {
        char folder[128], name[160], msg[128];
        for (i = 0; i < (int)sizeof(folder) - 1; i++) folder[i] = 'F';
        folder[sizeof(folder) - 1] = 0;
        memset(msg, 'X', sizeof(msg));
        cam_format(msg, sizeof(msg), "Photos and videos go to %s", folder);
        ck_u((unsigned long)strlen(msg), 127, "the folder message fills the message buffer");
        ck_int(msg[127], 0, "the folder message is zero-ended at its last byte");
        cam_name(name, sizeof(name), folder, "PHOTO", "BMP", 1);
        ck_u((unsigned long)strlen(name), 140, "a file name from a full folder");
        memset(msg, 'X', sizeof(msg));
        cam_format(msg, sizeof(msg), "Cannot create %s", name);
        ck_u((unsigned long)strlen(msg), 127, "the photo message fills the message buffer");
        ck_int(msg[127], 0, "the photo message is zero-ended at its last byte");
        memset(msg, 'X', sizeof(msg));
        cam_format(msg, sizeof(msg), "%s: %s", name, "write error (disk full?)");
        ck_u((unsigned long)strlen(msg), 127, "the error message fills the message buffer");
        ck_int(msg[127], 0, "the error message is zero-ended at its last byte");
        memset(msg, 'X', sizeof(msg));
        cam_format(msg, sizeof(msg), "Saved %s, %lu frames", name, 1234567890UL);
        ck_u((unsigned long)strlen(msg), 127, "the recording message fills the message buffer");
        ck_int(msg[127], 0, "the recording message is zero-ended at its last byte");
    }
}

/* ---- the end of a saved file ---- */

static void test_save_close(void)
{
    FILE *f;

    f = tmpfile();
    ck(f != NULL, "a stream for a save");
    if (f) {
        fwrite("hello", 1, 5, f);
        ck_int(cam_save_close(f, 0), 0, "a save whose writes and close succeed");
    }

    f = tmpfile();
    ck(f != NULL, "a second stream for a save");
    if (f) {
        fwrite("hello", 1, 5, f);
        ck(cam_save_close(f, 1) != 0, "a save with an earlier step's error is not a save");
    }

    /* the last bytes go out only as the stream is flushed at its close: a close that
       fails is a failed save though the stream has no error before it */
    f = tmpfile();
    ck(f != NULL, "a third stream for a save");
    if (f) {
        fwrite("hello", 1, 5, f);
        close(fileno(f));
        ck_int(ferror(f), 0, "the stream has no error as its close is reached");
        ck(cam_save_close(f, 0) != 0, "a save whose final flush fails is not a save");
    }

    /* a write that failed before the close is kept, though the close itself succeeds */
    fwrite("x", 1, 1, stdin);
    ck(ferror(stdin) != 0, "a write to a stream opened for reading sets its error");
    ck(cam_save_close(stdin, 0) != 0, "a save with an error before its close is not a save");
}

/* ---- the words and the DIB header ---- */

static void test_words(void)
{
    unsigned char b[40];
    memset(b, 0, sizeof(b));
    cam_put16(b, 0x1234);
    ck_int(b[0], 0x34, "a word's low byte first");
    ck_int(b[1], 0x12, "a word's high byte second");
    cam_put32(b, 0x12345678UL);
    ck_int(b[0], 0x78, "a double word's byte 0");
    ck_int(b[1], 0x56, "a double word's byte 1");
    ck_int(b[2], 0x34, "a double word's byte 2");
    ck_int(b[3], 0x12, "a double word's byte 3");
    ck_u(cam_stride(1), 4, "a one-pixel row's bytes");
    ck_u(cam_stride(2), 8, "a two-pixel row's bytes");
    ck_u(cam_stride(3), 12, "a three-pixel row's bytes");
    ck_u(cam_stride(4), 12, "a four-pixel row's bytes");
    ck_u(cam_stride(5), 16, "a five-pixel row's bytes");
    ck_u(cam_stride(13), 40, "a thirteen-pixel row's bytes");
    ck_u(cam_stride(640), 1920, "a 640-pixel row's bytes");

    memset(b, 0xAA, sizeof(b));
    cam_dib_header(b, 3, 2, 0);
    ck_u(rd32(b), 40, "a DIB header's size");
    ck_u(rd32(b + 4), 3, "a DIB header's width");
    ck_u(rd32(b + 8), 2, "a DIB header's height");
    ck_int(b[12], 1, "a DIB header's planes");
    ck_int(b[14], 24, "a DIB header's bits a pixel");
    ck_u(rd32(b + 16), 0, "an uncompressed DIB's compression");
    ck_u(rd32(b + 20), 24, "an uncompressed DIB's image bytes");
    ck_int(b[24], 0, "a DIB header's spare field 0 is zero");
    ck_int(b[39], 0, "a DIB header is 40 bytes and the rest of it zero");
    cam_dib_header(b, 3, 2, 0x47504A4DUL);
    ck_u(rd32(b + 16), 0x47504A4DUL, "a Motion-JPEG DIB's compression");
    ck_u(rd32(b + 20), 18, "a Motion-JPEG DIB's image bytes");
}

/* ---- the AVI header ---- */

static void test_avi(void)
{
    unsigned char b[CAM_AVI_HDR];
    struct cam_avi a;
    memset(b, 0xAA, sizeof(b));
    a.us = 66666UL;
    a.maxchunk = 20000UL;
    a.frames = 3UL;
    a.bytes = 1000UL;
    a.w = 640;
    a.h = 480;
    a.mjpg = 1;
    cam_avi_header(b, &a);
    ck_cc(b, "RIFF", "an AVI's RIFF");
    ck_u(rd32(b + 4), 1272UL, "an AVI's RIFF size");
    ck_cc(b + 8, "AVI ", "an AVI's form type");
    ck_cc(b + 12, "LIST", "an AVI's first chunk");
    ck_u(rd32(b + 16), 192UL, "an AVI's hdrl size");
    ck_cc(b + 20, "hdrl", "an AVI's hdrl list");
    ck_cc(b + 24, "avih", "an AVI's main header");
    ck_u(rd32(b + 28), 56UL, "an AVI's main header's size");
    ck_u(rd32(b + 32), 66666UL, "an AVI's frame interval");
    ck_u(rd32(b + 36), 298000UL, "an AVI's bytes a second");
    ck_u(rd32(b + 44), 0x10UL, "an AVI's AVIF_HASINDEX");
    ck_u(rd32(b + 48), 3UL, "an AVI's frame count");
    ck_u(rd32(b + 56), 1UL, "an AVI's stream count");
    ck_u(rd32(b + 60), 20000UL, "an AVI's suggested buffer");
    ck_u(rd32(b + 64), 640UL, "an AVI's width");
    ck_u(rd32(b + 68), 480UL, "an AVI's height");
    ck_cc(b + 88, "LIST", "an AVI's stream list");
    ck_u(rd32(b + 92), 116UL, "an AVI's stream list's size");
    ck_cc(b + 96, "strl", "an AVI's strl");
    ck_cc(b + 100, "strh", "an AVI's stream header");
    ck_u(rd32(b + 104), 56UL, "an AVI's stream header's size");
    ck_cc(b + 108, "vids", "an AVI's stream type");
    ck_cc(b + 112, "MJPG", "a Motion-JPEG stream's handler");
    ck_u(rd32(b + 128), 66666UL, "an AVI's scale");
    ck_u(rd32(b + 132), 1000000UL, "an AVI's rate");
    ck_u(rd32(b + 140), 3UL, "an AVI's stream length");
    ck_u(rd32(b + 144), 20000UL, "an AVI's stream buffer");
    ck_u(rd32(b + 148), 0xFFFFFFFFUL, "an AVI's quality");
    ck_u((unsigned long)(b[160] | (b[161] << 8)), 640UL, "an AVI's frame width");
    ck_u((unsigned long)(b[162] | (b[163] << 8)), 480UL, "an AVI's frame height");
    ck_cc(b + 164, "strf", "an AVI's stream format");
    ck_u(rd32(b + 168), 40UL, "an AVI's stream format's size");
    ck_u(rd32(b + 172), 40UL, "an AVI's DIB header size");
    ck_u(rd32(b + 188), 0x47504A4DUL, "a Motion-JPEG AVI's DIB compression");
    ck_u(rd32(b + 192), 921600UL, "a Motion-JPEG AVI's image bytes");
    ck_cc(b + 212, "LIST", "an AVI's movi list");
    ck_u(rd32(b + 216), 1004UL, "an AVI's movi size");
    ck_cc(b + 220, "movi", "an AVI's movi");

    a.us = 100000UL;
    a.maxchunk = 18UL;
    a.frames = 1UL;
    a.bytes = 26UL;
    a.w = 3;
    a.h = 2;
    a.mjpg = 0;
    cam_avi_header(b, &a);
    ck_cc(b + 112, "DIB ", "an uncompressed stream's handler");
    ck_u(rd32(b + 36), 0UL, "an uncompressed AVI's bytes a second");
    ck_u((unsigned long)(b[160] | (b[161] << 8)), 3UL, "an uncompressed AVI's frame width");
    ck_u((unsigned long)(b[162] | (b[163] << 8)), 2UL, "an uncompressed AVI's frame height");
    ck_u(rd32(b + 188), 0UL, "an uncompressed AVI's DIB compression");
    ck_u(rd32(b + 192), 24UL, "an uncompressed AVI's image bytes, the rows padded");
    ck_u(rd32(b + 4), 266UL, "an uncompressed AVI's RIFF size");
}

/* ---- the tables, the clamp and the colour conversion ---- */

static unsigned char lut[4096];

static void test_colour(void)
{
    int i;
    cam_tables(lut);
    ck_int(cam_vga[0][0] + cam_vga[0][1] + cam_vga[0][2], 0, "the first VGA colour is black");
    ck_int(cam_vga[7][0], 192, "the eighth VGA colour's red");
    ck_int(cam_vga[8][1], 128, "the ninth VGA colour's green");
    ck_int(cam_vga[15][2], 255, "the sixteenth VGA colour's blue");
    ck_int(lut[0x000], 0, "black maps to black");
    ck_int(lut[0x700], 1, "a dark red maps to the first red");
    ck_int(lut[0xF00], 9, "a bright red maps to the second red");
    ck_int(lut[0x888], 8, "a mid grey maps to the grey");
    ck_int(lut[0xFFF], 15, "white maps to white");
    ck_int(cam_bayer4[0], -24, "the dither's first offset");
    ck_int(cam_bayer4[1], 0, "the dither's second offset");
    ck_int(cam_bayer4[2], -18, "the dither's third offset");
    ck_int(cam_bayer4[13], -3, "the dither's fourteenth offset");
    ck_int(cam_bayer4[12], 21, "the dither's thirteenth offset");
    ck_int(cam_dith[0][0], 0, "the dither's lowest level");
    ck_int(cam_dith[15][255], 5, "the dither's highest level");
    ck_int(cam_dith[0][255], 5, "the dither's highest level without an offset");
    ck_int(cam_dith[12][255], 5, "the dither's cap holds the highest level");
    ck_int(cam_dith[0][51], 1, "the dither's second level");
    ck_int(cam_dith[12][60], 2, "an offset lifts a level");
    ck_int(cam_dith[0][60], 1, "the same value without the offset");
    ck_int(cam_clamp(-384), 0, "the clamp's low end");
    ck_int(cam_clamp(-1), 0, "the clamp just below zero");
    ck_int(cam_clamp(0), 0, "the clamp at zero");
    ck_int(cam_clamp(100), 100, "the clamp inside its range");
    ck_int(cam_clamp(255), 255, "the clamp at 255");
    ck_int(cam_clamp(256), 255, "the clamp just above 255");
    for (i = 0; i < 256; i++)
        if (cam_clamp(i - 384) != 0) break;
    ck(i == 256, "the clamp's whole low end is zero");

    {
        unsigned char o[8], y[8];
        y[0] = 16; y[1] = 128; y[2] = 235; y[3] = 128;
        memset(o, 0xAA, sizeof(o));
        cam_yuv_row(o, y, NULL, 2, 1);
        ck_int(o[0], 0, "a YUY2 black's blue");
        ck_int(o[1], 0, "a YUY2 black's green");
        ck_int(o[2], 0, "a YUY2 black's red");
        ck_int(o[3], 255, "a YUY2 white's blue");
        ck_int(o[4], 255, "a YUY2 white's green");
        ck_int(o[5], 255, "a YUY2 white's red");
        ck_int(o[6], 0xAA, "a YUY2 row writes no third pixel");
        y[0] = 81; y[1] = 90; y[2] = 145; y[3] = 240;
        cam_yuv_row(o, y, NULL, 2, 1);
        ck_int(o[0], 0, "a YUY2 red pixel's blue");
        ck_int(o[1], 0, "a YUY2 red pixel's green");
        ck_int(o[2], 255, "a YUY2 red pixel's red");
        ck_int(o[3], 73, "a YUY2 red pixel's partner's blue");
        ck_int(o[4], 74, "a YUY2 red pixel's partner's green");
        ck_int(o[5], 255, "a YUY2 red pixel's partner's red");
    }
    {
        unsigned char o[8], y[4];
        y[0] = 16; y[1] = 235; y[2] = 90; y[3] = 240;
        cam_yuv_row(o, y, y + 2, 2, 0);
        ck_int(o[0], 0, "an NV12 black's blue");
        ck_int(o[1], 0, "an NV12 black's green");
        ck_int(o[2], 179, "an NV12 black's red");
        ck_int(o[3], 178, "an NV12 white's blue");
        ck_int(o[4], 179, "an NV12 white's green");
        ck_int(o[5], 255, "an NV12 white's red");
    }
}

/* ---- the preview's geometry ---- */

static void test_layout(void)
{
    struct cam_layout l;
    cam_layout(640, 480, 640, 480, 24, &l);
    ck_int(l.pk, 1, "640x480 in 640x480 is not scaled down");
    ck_int(l.pf, 1, "640x480 in 640x480 is not scaled up");
    ck_int(l.pw, 640, "640x480's preview width");
    ck_int(l.ph, 480, "640x480's preview height");
    ck_u(l.stride, 1920, "640x480's preview row");
    ck_u(l.spr, 16, "640x480's strip rows");
    cam_layout(640, 480, 320, 240, 24, &l);
    ck_int(l.pk, 2, "640x480 in 320x240 is halved");
    ck_int(l.pw, 320, "640x480 halved's width");
    ck_int(l.ph, 240, "640x480 halved's height");
    ck_u(l.stride, 960, "640x480 halved's row");
    ck_u(l.spr, 33, "640x480 halved's strip rows");
    cam_layout(160, 120, 640, 480, 24, &l);
    ck_int(l.pk, 1, "a small frame is not scaled down");
    ck_int(l.pf, 4, "a small frame is scaled up four times");
    cam_layout(640, 480, 1280, 960, 24, &l);
    ck_int(l.pf, 2, "640x480 is scaled up twice");
    cam_layout(13, 2, 13, 2, 24, &l);
    ck_u(l.stride, 40, "an odd width's row is padded to four bytes");
    ck_u(l.spr, 800, "an odd width's strip rows");
    cam_layout(9, 2, 9, 2, 4, &l);
    ck_u(l.stride, 8, "an odd 16-colour width's row holds five bytes and its padding");
    ck_u(l.spr, 4000, "an odd 16-colour width's strip rows");
    cam_layout(1, 1, 1, 1, 4, &l);
    ck_u(l.stride, 4, "a one-pixel 16-colour row is four bytes");
    ck_u(l.spr, 8000, "a one-pixel 16-colour frame's strip rows");
    cam_layout(200000, 100, 2, 2, 24, &l);
    ck_int(l.pk, 16, "a huge frame is scaled down sixteen times at most");
    ck_int(l.pw, 12500, "a huge frame's preview width");
    ck_u(l.stride, 37500, "a huge frame's preview row");
    ck_u(l.spr, 1, "a row past the strip's bound still gives a strip of one");
    cam_layout(0, 480, 640, 480, 24, &l);
    ck(l.pk == 1 && l.pf == 1 && l.pw == 0 && l.ph == 0 && l.stride == 0 && l.spr == 0,
       "a frame of no width gives no preview and a scale of one");
    cam_layout(640, 480, 0, 0, 24, &l);
    ck(l.pk == 1 && l.pf == 1 && l.pw == 0 && l.ph == 0,
       "a window with no area (minimized) gives no preview and a scale of one");
    cam_layout(640, 480, -8, -300, 24, &l);
    ck(l.pk == 1 && l.pf == 1 && l.pw == 0 && l.ph == 0,
       "a window of negative area gives no preview and a scale of one");
    cam_layout(-1, -1, -1, -1, 24, &l);
    ck(l.pk == 1 && l.pf == 1 && l.pw == 0 && l.ph == 0 && l.stride == 0 && l.spr == 0,
       "no frame and no area leave both scales at one");
}

/* ---- a movie's frame interval ---- */

static void test_interval(void)
{
    ck_u(cam_frame_us(1000, 16), 66666UL, "fifteen frames in a second");
    ck_u(cam_frame_us(7200000UL, 108001UL), 66666UL, "two hours of fifteen frames a second keeps its rate");
    ck_u(cam_frame_us(2000, 3), 1000000UL, "two intervals of a second");
    ck_u(cam_frame_us(100, 1), 0, "one frame has no interval");
    ck_u(cam_frame_us(0, 10), 0, "no time has no interval");
}

/* ---- the raw frames the row buffers take ---- */

static void test_raw(void)
{
    ck(cam_raw_ok(1, 4096, 2, 4096UL * 2 * 2), "a YUY2 frame of 4096 pixels is taken");
    ck(!cam_raw_ok(1, 4098, 2, 4098UL * 2 * 2), "a YUY2 frame of 4098 pixels is refused");
    ck(!cam_raw_ok(1, 4097, 2, 4097UL * 2 * 2), "a YUY2 frame of 4097 pixels is refused");
    ck(cam_raw_ok(0, 4096, 2, 4096UL * 3), "an NV12 frame of 4096 pixels is taken");
    ck(!cam_raw_ok(0, 4098, 2, 4098UL * 3), "an NV12 frame of 4098 pixels is refused");
    ck(!cam_raw_ok(0, 4097, 2, 4097UL * 3), "an NV12 frame of 4097 pixels is refused");
    ck(!cam_raw_ok(1, 0, 2, 100), "a frame of no width is refused");
    ck(!cam_raw_ok(1, -4, 2, 100), "a frame of negative width is refused");
    ck(!cam_raw_ok(0, 64, 0, 100), "a frame of no height is refused");
    ck(cam_raw_ok(1, 64, CAM_RAWH, 64UL * CAM_RAWH * 2), "a YUY2 frame of the tallest height is taken");
    ck(!cam_raw_ok(1, 64, CAM_RAWH + 1, 64UL * (CAM_RAWH + 1) * 2), "a YUY2 frame past the tallest height is refused");
    ck(cam_raw_ok(0, 64, CAM_RAWH, 64UL * CAM_RAWH * 3 / 2), "an NV12 frame of the tallest height is taken");
    ck(!cam_raw_ok(0, 64, 32766, 64UL * 32766 * 3 / 2), "an NV12 frame of 32766 rows is refused");
    ck(!cam_raw_ok(0, 4000, 15, 90000UL), "an NV12 frame of an odd height is refused");
    ck(!cam_raw_ok(0, 63, 16, 63UL * 16 * 3 / 2), "an NV12 frame of an odd width is refused");
    ck(!cam_raw_ok(1, 63, 2, 63UL * 2 * 2), "a YUY2 frame of an odd width is refused");
    ck(cam_raw_ok(1, 64, 3, 64UL * 3 * 2), "a YUY2 frame of an odd height is taken");
    ck(!cam_raw_ok(1, 32768L, 2, 0xFFFFFFFFUL), "a width a 16-bit row size would wrap is refused");
    ck(cam_raw_ok(1, 64, 2, 256), "a YUY2 frame that holds every row is taken");
    ck(!cam_raw_ok(1, 64, 2, 255), "a YUY2 frame a byte short is refused");
    ck(cam_raw_ok(0, 64, 2, 192), "an NV12 frame that holds every row is taken");
    ck(!cam_raw_ok(0, 64, 2, 191), "an NV12 frame a byte short is refused");
}

static void test_next(void)
{
    static const struct rdcu_cammode m[] = {
        /* fmt, frame, type, rsv, w, h, interval, maxsize */
        { 1, 1, RDCU_CAM_YUY2, 0, 160, 120, 333333UL, 38400UL },
        { 1, 2, RDCU_CAM_YUY2, 0, 640, 480, 333333UL, 614400UL },
        { 2, 1, RDCU_CAM_MJPEG, 0, 640, 480, 333333UL, 614400UL },
        { 2, 2, RDCU_CAM_MJPEG, 0, 320, 240, 333333UL, 0UL },
        { 1, 3, RDCU_CAM_YUY2, 0, 320, 240, 333333UL, 153600UL },
        { 2, 3, RDCU_CAM_MJPEG, 0, 160, 120, 333333UL, 38400UL },
    };
    ck(cam_next_mode(m, 6, 2, 640) == 1, "after MJPEG, the same size uncompressed");
    ck(cam_next_mode(m, 6, 1, 640) == 4, "then the next smaller size, a refused one left out");
    ck(cam_next_mode(m, 6, 4, 640) == 5, "at one size MJPEG first");
    ck(cam_next_mode(m, 6, 5, 640) == 0, "and the other after it");
    ck(cam_next_mode(m, 6, 0, 640) == -1, "none after the smallest");
    ck(cam_next_mode(m, 1, 0, 640) == -1, "none in a list of one");
    ck(cam_next_mode(m, 6, 2, 320) == 4, "no wider one is gone down to");
    ck(cam_first_mode(m, 6, 640) == 2, "the choice: the largest, MJPEG first");
    ck(cam_first_mode(m, 6, 320) == 4, "none wider than asked, a refused one left out");
    ck(cam_first_mode(m, 6, 100) == -1, "none narrow enough");
    {
        static const struct rdcu_cammode two[] = {
            { 2, 1, RDCU_CAM_MJPEG, 0, 640, 480, 333333UL, 614400UL },
            { 3, 1, RDCU_CAM_MJPEG, 0, 640, 480, 333333UL, 614400UL },
        };
        ck(cam_first_mode(two, 2, 640) == 0 && cam_next_mode(two, 2, 0, 640) == 1,
           "two alike: the first, then the second");
    }
}

int main(void)
{
    test_next();
    test_interface();
    test_parse();
    test_name();
    test_format();
    test_save_close();
    test_words();
    test_avi();
    test_colour();
    test_layout();
    test_raw();
    test_interval();
    printf("camtest: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
