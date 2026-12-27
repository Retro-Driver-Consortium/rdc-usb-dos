/* rdcuawav.c - the sound test program's WAV files and its test tone (roadmap task 8.7;
   questions 858 and 859): the RIFF WAV reader and the header of a PCM file the program
   writes, and WINUSB's test tone. No interface call is here: the program streams the file's
   bytes to the interface's stream, and the host test (tests/dostool/audtest.c) runs this
   file as it is.

   From WINUSB 1.4-pre's src/tools/audtest.c, its SHA-256
   25ff43a2e43934aec5d423cfa0d53e2c18e87728b9bd060dd27ddcd3932667b7 (the snapshot design
   record 0013 names): `wav_open`, `wav_header`, `sine` and the buffer filling of `tone`,
   with the changes questions 858 and 859 record. */
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include "rdcuawav.h"

/* the file's two- and four-byte fields, little-endian, read and written byte by byte so
   that neither the 16-bit program nor the host test depends on an alignment */
static unsigned le16(const unsigned char *p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8);
}

static unsigned long le32(const unsigned char *p)
{
    return (unsigned long)p[0] | ((unsigned long)p[1] << 8) |
           ((unsigned long)p[2] << 16) | ((unsigned long)p[3] << 24);
}

static void put16(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}

static void put32(unsigned char *p, unsigned long v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}

/* WAVE_FORMAT_EXTENSIBLE's PCM subformat GUID, 00000001-0000-0010-8000-00AA00389B71 */
static const unsigned char auw_pcm_guid[16] = {
    0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00,
    0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71
};

/* skip p bytes forward, refusing a distance a long seek cannot hold, so that a
   malformed length can never become a seek backward */
static int skip(FILE *f, unsigned long p)
{
    if (p > (unsigned long)LONG_MAX) return -1;
    return fseek(f, (long)p, SEEK_CUR);
}

/* the format the program can stream: PCM, 8 or 16 bits, one or two channels, with the
   block align and the byte rate the format implies (question 859) */
static int fmt_ok(const struct auw_fmt *fm)
{
    if (fm->tag != 1) return AUW_ETAG;
    if (fm->bits != 8 && fm->bits != 16) return AUW_EBITS;
    if (fm->ch != 1 && fm->ch != 2) return AUW_ECH;
    if (!fm->rate || fm->align != fm->bits / 8 * fm->ch) return AUW_EFMT;
    if (fm->bps != fm->rate * (unsigned long)fm->align) return AUW_EFMT;
    return AUW_OK;
}

int auw_open(FILE *f, struct auw_fmt *fm, unsigned long *len)
{
    unsigned char h[12], ck[8], b[40];
    unsigned long n, r, riffs, left, pad;
    int havefmt = 0;
    if (fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4))
        return AUW_ENOTWAV;
    riffs = le32(h + 4);
    if (riffs < 4) return AUW_EFMT;         /* the size cannot hold WAVE */
    left = riffs - 4;
    for (;;) {
        if (left < 8) return AUW_ENODATA;
        if (fread(ck, 1, 8, f) != 8) return AUW_ENODATA;
        left -= 8;
        n = le32(ck + 4);
        pad = n & 1;
        if (!memcmp(ck, "fmt ", 4)) {
            if (n < 16 || n > left || pad > left - n) return AUW_EFMT;
            r = n < sizeof(b) ? n : (unsigned long)sizeof(b);
            if (fread(b, 1, (size_t)r, f) != r) return AUW_EIO;
            if (skip(f, n - r + pad)) return AUW_EIO;
            left -= n + pad;
            fm->tag = le16(b);
            fm->ch = le16(b + 2);
            fm->rate = le32(b + 4);
            fm->bps = le32(b + 8);
            fm->align = le16(b + 12);
            fm->bits = le16(b + 14);
            /* WAVE_FORMAT_EXTENSIBLE is PCM only where the whole fmt and its PCM
               subformat GUID are present; else the tag stays 0xFFFE and fmt_ok
               refuses it */
            if (fm->tag == 0xFFFE && n >= 40 && le16(b + 16) >= 22 &&
                !memcmp(b + 24, auw_pcm_guid, sizeof(auw_pcm_guid)))
                fm->tag = 1;
            havefmt = 1;
        } else if (!memcmp(ck, "data", 4)) {
            if (!havefmt) return AUW_ENOFMT;
            /* Bytes beyond the RIFF extent belong to no chunk in this form. */
            if (n > left || pad > left - n) return AUW_EIO;
            *len = n;
            return fmt_ok(fm);
        } else {
            if (n > left || pad > left - n || skip(f, n + pad)) return AUW_EIO;
            left -= n + pad;
        }
    }
}

int auw_header(unsigned char h[AUW_HEADER], unsigned long rate, unsigned bits, unsigned ch,
               unsigned long len)
{
    unsigned long align, bps;
    if ((bits != 8 && bits != 16) || (ch != 1 && ch != 2) || !rate) return AUW_EFMT;
    align = (unsigned long)bits / 8 * ch;
    bps = rate * align;
    if (bps / align != rate) return AUW_EFMT;
    /* the RIFF size counts a data chunk's pad byte where len is odd; the data chunk's own
       length stays len, and the caller writes the pad byte after the data */
    if (len > 0xFFFFFFFFUL - 36 - (len & 1)) return AUW_EFMT;
    memcpy(h, "RIFF", 4);
    put32(h + 4, 36 + len + (len & 1));
    memcpy(h + 8, "WAVEfmt ", 8);
    put32(h + 16, 16);
    put16(h + 20, 1);
    put16(h + 22, ch);
    put32(h + 24, rate);
    put32(h + 28, bps);
    put16(h + 32, (unsigned)align);
    put16(h + 34, bits);
    memcpy(h + 36, "data", 4);
    put32(h + 40, len);
    return AUW_OK;
}

short auw_sine(unsigned ph)
{
    long x = (long)(ph & 0x7FFF) - 16384;
    long y = 32767L - (x * x) / 8192L;
    return (short)((ph & 0x8000) ? -y : y);
}

unsigned auw_step(unsigned long hz, unsigned long rate)
{
    if (!rate) rate = 1;
    if (hz > 0xFFFFUL) hz = 0xFFFFUL;
    return (unsigned)(((hz << 16) / rate) & 0xFFFFUL);
}

void auw_tone_init(struct auw_tone *t, unsigned long rate, unsigned hz, unsigned ch)
{
    t->rate = rate ? rate : 1;
    t->step = auw_step(hz, t->rate);
    t->ph = 0;
    t->done = 0;
    t->ch = ch == 2 ? 2 : 1;
}

unsigned auw_tone_fill(struct auw_tone *t, short *out, unsigned frames)
{
    unsigned i;
    for (i = 0; i < frames; i++) {
        short v = (short)(auw_sine(t->ph) / 4);
        if (t->ch == 2) {
            out[i * 2] = v;
            out[i * 2 + 1] = (t->done / t->rate) & 1 ? 0 : v;
        } else {
            out[i] = v;
        }
        t->ph = (unsigned)((t->ph + t->step) & 0xFFFFUL);
        t->done++;
    }
    return frames;
}
