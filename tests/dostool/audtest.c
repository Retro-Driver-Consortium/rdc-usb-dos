/* audtest.c - the host test of the sound test program's parts that do not depend on the
   interface (roadmap task 8.7; questions 858 to 860): src/dostools/rdcuawav.c's WAV reader
   and writer and its test tone, and src/dostools/rdcuacfg.c's mixer settings file.

   Written new in rdc-usb-dos; test code, not a driver of this project.

   The reader is fed WAV files made byte by byte here, well formed and each one fault away;
   the writer's 44 bytes, the settings file's bytes and its reading are compared with what
   is written out here. Built for the build host by wcl386 and as the 16-bit AUDTEST.EXE by
   wcc for the guest, by both builds; a failure stops the build.

   Usage: audtest DIR. Exit 0 when every check passes, 1 otherwise. */
#include <stdio.h>
#include <string.h>
#include "rdcuawav.h"
#include "rdcuacfg.h"

static int checks, fails;

static void check(int cond, const char *what, int line)
{
    checks++;
    if (!cond) {
        fails++;
        printf("FAIL audtest.c:%d: %s\n", line, what);
    }
}
#define CHECK(c, w) check((c) != 0, (w), __LINE__)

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

/* ---- WAV files ---- */

static unsigned char wav[512];

/* a canonical WAV file, its fmt 16 bytes and its data dlen bytes at the end, in wav, its
   bytes answered; bits of 24 or channels of 3 are written as asked, so that a field can be
   faulted while the others still agree with it */
static unsigned wav_file(unsigned ch, unsigned long rate, unsigned bits, const unsigned char *data,
                         unsigned long dlen)
{
    unsigned align = bits / 8 * ch;
    unsigned long bps = rate * (unsigned long)align;
    unsigned long i;
    memcpy(wav, "RIFF", 4);
    put32(wav + 4, 36 + dlen);
    memcpy(wav + 8, "WAVEfmt ", 8);
    put32(wav + 16, 16);
    put16(wav + 20, 1);
    put16(wav + 22, ch);
    put32(wav + 24, rate);
    put32(wav + 28, bps);
    put16(wav + 32, align);
    put16(wav + 34, bits);
    memcpy(wav + 36, "data", 4);
    put32(wav + 40, dlen);
    for (i = 0; i < dlen && 44 + i < sizeof(wav); i++)
        wav[44 + i] = data ? data[i] : (unsigned char)i;
    return (unsigned)(44 + dlen);
}

/* WAVE_FORMAT_EXTENSIBLE's fmt, 40 bytes, its subformat the word asked; the data after */
static unsigned wav_ext(unsigned sub, const unsigned char *data, unsigned long dlen)
{
    unsigned long i;
    memcpy(wav, "RIFF", 4);
    put32(wav + 4, 60 + dlen);
    memcpy(wav + 8, "WAVEfmt ", 8);
    put32(wav + 16, 40);
    put16(wav + 20, 0xFFFE);
    put16(wav + 22, 2);
    put32(wav + 24, 44100);
    put32(wav + 28, 176400);
    put16(wav + 32, 4);
    put16(wav + 34, 16);
    put16(wav + 36, 22);
    put16(wav + 38, 16);
    put32(wav + 40, 3);
    /* the subformat's GUID, 0000000x-0000-0010-8000-00AA00389B71, little-endian */
    put16(wav + 44, sub);
    memset(wav + 46, 0, 4);
    put16(wav + 50, 0x10);
    wav[52] = 0x80;
    wav[53] = 0x00;
    wav[54] = 0x00;
    wav[55] = 0xAA;
    wav[56] = 0x00;
    wav[57] = 0x38;
    wav[58] = 0x9B;
    wav[59] = 0x71;
    memcpy(wav + 60, "data", 4);
    put32(wav + 64, dlen);
    for (i = 0; i < dlen && 68 + i < sizeof(wav); i++)
        wav[68 + i] = data ? data[i] : (unsigned char)i;
    return (unsigned)(68 + dlen);
}

/* a PCM WAV whose fmt chunk is n bytes, odd and padded, the data after it; the file's
   bytes answered */
static unsigned wav_oddfmt(unsigned n, const unsigned char *data, unsigned long dlen)
{
    unsigned long i;
    unsigned extra = n - 16;
    memcpy(wav, "RIFF", 4);
    put32(wav + 4, 21 + n + dlen);
    memcpy(wav + 8, "WAVEfmt ", 8);
    put32(wav + 16, n);
    put16(wav + 20, 1);
    put16(wav + 22, 1);
    put32(wav + 24, 8000);
    put32(wav + 28, 8000);
    put16(wav + 32, 1);
    put16(wav + 34, 8);
    for (i = 0; i < extra; i++)
        wav[36 + i] = (unsigned char)(0xAA + i);
    wav[20 + n] = 0;                     /* the pad byte */
    memcpy(wav + 21 + n, "data", 4);
    put32(wav + 25 + n, dlen);
    for (i = 0; i < dlen; i++)
        wav[29 + n + i] = data ? data[i] : (unsigned char)i;
    return (unsigned)(29 + n + dlen);
}

/* the file's bytes given to auw_open; its status, with fm and dlen where it opens */
static int read_wav(const unsigned char *buf, unsigned len, struct auw_fmt *fm, unsigned long *dlen)
{
    FILE *f;
    int st;
    f = tmpfile();
    if (!f) return 999;
    if (fwrite(buf, 1, len, f) != len) {
        fclose(f);
        return 999;
    }
    rewind(f);
    st = auw_open(f, fm, dlen);
    fclose(f);
    return st;
}

static void test_wav_read(void)
{
    struct auw_fmt fm;
    unsigned long dlen;
    static const unsigned char data[6] = { 1, 2, 3, 4, 5, 6 };
    unsigned n;

    n = wav_file(1, 8000, 8, data, 4);
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_OK && fm.tag == 1 && fm.ch == 1 && fm.rate == 8000 &&
          fm.bps == 8000 && fm.align == 1 && fm.bits == 8 && dlen == 4,
          "8-bit mono 8000 Hz");
    put32(wav + 4, 38);
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_EIO,
          "data exceeds RIFF extent even when physically present");

    n = wav_file(1, 8000, 8, data, 3);
    wav[n++] = 0;
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_EIO,
          "data pad exceeds RIFF extent even when physically present");
    put32(wav + 4, 40);
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_OK && dlen == 3,
          "odd data and its pad fit the RIFF extent");
    n = wav_file(2, 44100, 16, data, 6);
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_OK && fm.ch == 2 && fm.rate == 44100 &&
          fm.bps == 176400 && fm.align == 4 && fm.bits == 16 && dlen == 6,
          "16-bit stereo 44100 Hz");
    n = wav_file(2, 48000, 8, data, 2);
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_OK && fm.bps == 96000 && fm.align == 2 && dlen == 2,
          "8-bit stereo 48000 Hz");
    n = wav_file(1, 11025, 16, data, 2);
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_OK && fm.bps == 22050 && fm.align == 2 && dlen == 2,
          "16-bit mono 11025 Hz");

    /* a data chunk of no bytes opens, and its length is zero */
    n = wav_file(1, 8000, 8, data, 0);
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_OK && dlen == 0, "a data chunk of no bytes");

    /* WAVE_FORMAT_EXTENSIBLE with PCM's subformat is PCM; with another it is not */
    n = wav_ext(1, data, 4);
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_OK && fm.tag == 1 && dlen == 4,
          "WAVE_FORMAT_EXTENSIBLE, PCM's subformat");
    n = wav_ext(3, data, 4);
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_ETAG, "WAVE_FORMAT_EXTENSIBLE, float's subformat");
    n = wav_ext(0xFFFE, data, 4);
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_ETAG, "WAVE_FORMAT_EXTENSIBLE naming itself");

    /* an extensible fmt cut short of the full 40 bytes, whose extension length is short,
       or whose subformat GUID shares PCM's first word but differs after it, is refused */
    memcpy(wav, "RIFF", 4);
    put32(wav + 4, 4 + 8 + 26 + 8 + 4);
    memcpy(wav + 8, "WAVEfmt ", 8);
    put32(wav + 16, 26);
    put16(wav + 20, 0xFFFE);
    put16(wav + 22, 1);
    put32(wav + 24, 8000);
    put32(wav + 28, 8000);
    put16(wav + 32, 1);
    put16(wav + 34, 8);
    put16(wav + 36, 22);                 /* cbSize, though the fmt stops short */
    put16(wav + 38, 8);                  /* the valid bits */
    put32(wav + 40, 3);                  /* the channel mask */
    put16(wav + 44, 1);                  /* the subformat GUID's first word, PCM's */
    memcpy(wav + 46, "data", 4);
    put32(wav + 50, 4);
    wav[54] = data[0]; wav[55] = data[1]; wav[56] = data[2]; wav[57] = data[3];
    CHECK(read_wav(wav, 58, &fm, &dlen) == AUW_ETAG, "a WAVE_FORMAT_EXTENSIBLE fmt cut short");
    n = wav_ext(1, data, 4);
    wav[46] = 0xEE;                      /* the subformat GUID differs past its first word */
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_ETAG, "an extensible GUID differing past its first word");
    n = wav_ext(1, data, 4);
    put16(wav + 36, 20);                 /* the extension length short of the GUID's 22 */
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_ETAG, "an extensible fmt with a short extension length");

    /* the file cut short: not RIFF, not WAVE, or no header whole */
    n = wav_file(1, 8000, 8, data, 4);
    wav[0] = 'X';
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_ENOTWAV, "RIFX, not RIFF");
    n = wav_file(1, 8000, 8, data, 4);
    wav[8] = 'X';
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_ENOTWAV, "WAVX, not WAVE");
    CHECK(read_wav(wav, 8, &fm, &dlen) == AUW_ENOTWAV, "eight bytes only");

    /* no fmt before the data; no data after the fmt; a fmt short of 16 bytes */
    n = wav_file(1, 8000, 8, data, 4);
    memcpy(wav + 12, "data", 4);
    put32(wav + 16, 4);
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_ENOFMT, "a data chunk before any fmt chunk");
    n = wav_file(1, 8000, 8, data, 4);
    CHECK(read_wav(wav, 36, &fm, &dlen) == AUW_ENODATA, "a fmt chunk and no data chunk");
    n = wav_file(1, 8000, 8, data, 4);
    put32(wav + 16, 14);
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_EFMT, "a fmt chunk of 14 bytes");

    /* the format's fields, each faulted on its own */
    n = wav_file(1, 8000, 8, data, 4);
    put16(wav + 20, 3);
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_ETAG, "IEEE float's tag");
    n = wav_file(1, 8000, 8, data, 4);
    put16(wav + 34, 24);
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_EBITS, "24 bits a sample");
    n = wav_file(1, 8000, 8, data, 4);
    put16(wav + 34, 4);
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_EBITS, "4 bits a sample");
    n = wav_file(1, 8000, 8, data, 4);
    put16(wav + 22, 3);
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_ECH, "three channels");
    n = wav_file(1, 8000, 8, data, 4);
    put16(wav + 22, 0);
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_ECH, "no channel");
    n = wav_file(1, 8000, 8, data, 4);
    put32(wav + 24, 0);
    put32(wav + 28, 0);              /* the byte rate agrees with a rate of 0 */
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_EFMT, "a rate of 0");
    n = wav_file(1, 8000, 8, data, 4);
    put16(wav + 32, 2);
    put32(wav + 28, 16000);          /* the byte rate agrees with the block align */
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_EFMT, "a block align that disagrees");
    n = wav_file(1, 8000, 8, data, 4);
    put32(wav + 28, 8001);
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_EFMT, "a byte rate that disagrees");

    /* a chunk not known is skipped with its pad byte, before the fmt and after it */
    n = wav_file(1, 8000, 8, data, 4);
    memmove(wav + 12 + 8 + 6, wav + 12, n - 12);
    memcpy(wav + 12, "LIST", 4);
    put32(wav + 16, 5);
    wav[20] = 'a'; wav[21] = 'b'; wav[22] = 'c'; wav[23] = 'd'; wav[24] = 'e'; wav[25] = 0;
    n += 14;
    put32(wav + 4, 54);              /* the RIFF size, grown by the chunk inserted */
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_OK && dlen == 4, "an odd chunk before the fmt, skipped");
    n = wav_file(1, 8000, 8, data, 4);
    memmove(wav + 36 + 8 + 4, wav + 36, n - 36);
    memcpy(wav + 36, "junk", 4);
    put32(wav + 40, 3);
    wav[44] = 'x'; wav[45] = 'y'; wav[46] = 'z'; wav[47] = 0;
    n += 12;
    put32(wav + 4, 52);              /* the RIFF size, grown by the chunk inserted */
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_OK && dlen == 4, "an odd chunk before the data, skipped");

    /* a chunk whose length runs past the RIFF's end, or is huge, is refused, not sought */
    n = wav_file(1, 8000, 8, data, 4);
    memcpy(wav + 12, "JUNK", 4);
    put32(wav + 16, 0xFFFFFFF8UL);
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_EIO, "an unknown chunk of 0xFFFFFFF8 bytes");
    n = wav_file(1, 8000, 8, data, 4);
    memcpy(wav + 12, "JUNK", 4);
    put32(wav + 16, 1000);
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_EIO, "an unknown chunk past the RIFF's end");

    /* a padded odd fmt chunk is read past its pad, below and above the 40-byte buffer */
    n = wav_oddfmt(19, data, 4);
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_OK && fm.tag == 1 && fm.ch == 1 &&
          fm.rate == 8000 && fm.bits == 8 && dlen == 4, "a padded 19-byte fmt chunk");
    n = wav_oddfmt(41, data, 4);
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_OK && fm.tag == 1 && fm.ch == 1 &&
          fm.rate == 8000 && fm.bits == 8 && dlen == 4, "a padded 41-byte fmt chunk");

    /* The reader leaves a short sample read to the caller if RIFF declares the full chunk. */
    n = wav_file(1, 8000, 8, data, 4);
    put32(wav + 4, 1036);
    put32(wav + 40, 1000);
    CHECK(read_wav(wav, n, &fm, &dlen) == AUW_OK && dlen == 1000, "a data length past the file");
}

static void test_wav_write(void)
{
    static const unsigned char want16[AUW_HEADER] = {
        'R', 'I', 'F', 'F', 0x58, 0x12, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ',
        16, 0, 0, 0, 1, 0, 2, 0, 0x44, 0xAC, 0, 0, 0x10, 0xB1, 0x02, 0,
        4, 0, 16, 0, 'd', 'a', 't', 'a', 0x34, 0x12, 0, 0
    };
    static const unsigned char want8[AUW_HEADER] = {
        'R', 'I', 'F', 'F', 36, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ',
        16, 0, 0, 0, 1, 0, 1, 0, 0x40, 0x1F, 0, 0, 0x40, 0x1F, 0, 0,
        1, 0, 8, 0, 'd', 'a', 't', 'a', 0, 0, 0, 0
    };
    static const unsigned char want8odd[AUW_HEADER] = {
        'R', 'I', 'F', 'F', 38, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ',
        16, 0, 0, 0, 1, 0, 1, 0, 0x40, 0x1F, 0, 0, 0x40, 0x1F, 0, 0,
        1, 0, 8, 0, 'd', 'a', 't', 'a', 1, 0, 0, 0
    };
    unsigned char h[AUW_HEADER];
    static const unsigned char data[4] = { 'a', 'b', 'c', 'd' };
    struct auw_fmt fm;
    unsigned long dlen;
    unsigned char got[4];
    FILE *f;

    CHECK(auw_header(h, 44100, 16, 2, 0x1234UL) == AUW_OK && !memcmp(h, want16, AUW_HEADER),
          "the header of 16-bit stereo 44100 Hz, 4,660 bytes");
    CHECK(auw_header(h, 8000, 8, 1, 0) == AUW_OK && !memcmp(h, want8, AUW_HEADER),
          "the header of 8-bit mono 8000 Hz, no bytes");
    CHECK(auw_header(h, 8000, 8, 1, 1) == AUW_OK && !memcmp(h, want8odd, AUW_HEADER),
          "the header of 8-bit mono 8000 Hz, one byte: the RIFF size counts the pad");
    CHECK(auw_header(h, 8000, 24, 1, 0) == AUW_EFMT, "24 bits refused");
    CHECK(auw_header(h, 8000, 8, 3, 0) == AUW_EFMT, "three channels refused");
    CHECK(auw_header(h, 0, 8, 1, 0) == AUW_EFMT, "a rate of 0 refused");
    CHECK(auw_header(h, 44100, 16, 2, 0xFFFFFFFFUL) == AUW_EFMT, "a length past the RIFF field refused");
    CHECK(auw_header(h, 44100, 16, 2, 0xFFFFFFDAUL) == AUW_OK, "the longest even length the RIFF field counts");
    CHECK(auw_header(h, 44100, 16, 2, 0xFFFFFFD9UL) == AUW_OK, "the longest odd length the RIFF field counts");
    CHECK(auw_header(h, 44100, 16, 2, 0xFFFFFFDBUL) == AUW_EFMT, "an odd length whose pad byte passes the RIFF field refused");
    CHECK(auw_header(h, 0xFFFFFFFFUL, 16, 2, 0) == AUW_EFMT, "a byte rate past 32 bits refused");

    /* what is written reads back as it is */
    f = tmpfile();
    CHECK(f != NULL, "a temporary file");
    if (f) {
        CHECK(auw_header(h, 8000, 16, 1, 4) == AUW_OK, "the header of a round trip");
        CHECK(fwrite(h, 1, AUW_HEADER, f) == AUW_HEADER && fwrite(data, 1, 4, f) == 4,
              "the file written");
        rewind(f);
        CHECK(auw_open(f, &fm, &dlen) == AUW_OK && fm.ch == 1 && fm.rate == 8000 && fm.bits == 16 &&
              dlen == 4, "the file read back");
        CHECK(fread(got, 1, 4, f) == 4 && !memcmp(got, data, 4), "the data read back");
        fclose(f);
    }
}

/* ---- the test tone ---- */

static void test_tone(void)
{
    struct auw_tone t, t2;
    short a[64], b[64];
    static const short wantl[8] = { 0, 8191, 0, -8191, 0, 8191, 0, -8191 };
    static const short wantr[8] = { 0, 8191, 0, -8191, 0, 0, 0, 0 };
    unsigned i;

    CHECK(auw_sine(0) == -1, "sine at 0");
    CHECK(auw_sine(1) == 3, "sine at 1");
    CHECK(auw_sine(0x4000) == 32767, "sine at a quarter");
    CHECK(auw_sine(0x7FFF) == 3, "sine at the last phase of the rise");
    CHECK(auw_sine(0x8000) == 1, "sine at half");
    CHECK(auw_sine(0xC000) == -32767, "sine at three quarters");
    CHECK(auw_sine(0xFFFF) == -3, "sine at the last phase");
    CHECK(auw_sine(0x1000) == 14335, "sine at an eighth");
    CHECK(auw_sine(0x2000) == 24575, "sine at a quarter of the rise");

    CHECK(auw_step(440, 44100) == 653, "440 Hz at 44100");
    CHECK(auw_step(440, 8000) == 3604, "440 Hz at 8000");
    CHECK(auw_step(1000, 44100) == 1486, "1000 Hz at 44100");
    CHECK(auw_step(0, 44100) == 0, "0 Hz");
    CHECK(auw_step(44100, 44100) == 0, "a tone at the rate: the 16-bit step wraps");
    CHECK(auw_step(440, 0) == 0, "a rate of 0 taken as 1");
    CHECK(auw_step(65536UL, 44100) == auw_step(65535UL, 44100), "a tone past 65535 capped there");

    /* 16-bit mono 440 at 8000: the quarter sine, the phase carried */
    auw_tone_init(&t, 8000, 440, 1);
    CHECK(t.rate == 8000 && t.step == 3604 && t.ph == 0 && t.done == 0 && t.ch == 1,
          "the tone's state");
    CHECK(auw_tone_fill(&t, a, 5) == 5, "five frames");
    CHECK(a[0] == 0 && a[1] == 3207 && a[2] == 5622 && a[3] == 7244 && a[4] == 8073,
          "the first five samples");
    CHECK(t.ph == (unsigned)((3604UL * 5) & 0xFFFFUL) && t.done == 5, "the phase and the count carried");

    /* the right channel silent every other second */
    auw_tone_init(&t, 4, 1, 2);
    CHECK(t.step == 16384, "a step of 16384");
    CHECK(auw_tone_fill(&t, a, 8) == 8, "eight stereo frames");
    for (i = 0; i < 8; i++) {
        CHECK(a[i * 2] == wantl[i], "the left channel of a stereo frame");
        CHECK(a[i * 2 + 1] == wantr[i], "the right channel of a stereo frame");
    }
    CHECK(t.ph == 0 && t.done == 8, "the phase and the count after a second");

    /* blocks of different sizes make the same stream */
    auw_tone_init(&t, 8000, 440, 1);
    auw_tone_fill(&t, a, 12);
    auw_tone_init(&t2, 8000, 440, 1);
    auw_tone_fill(&t2, b, 7);
    auw_tone_fill(&t2, b + 7, 5);
    CHECK(!memcmp(a, b, 12 * sizeof(short)), "twelve frames in one block and in two");
    CHECK(t.ph == t2.ph && t.done == t2.done, "the same state after them");

    /* no frames, no change */
    CHECK(auw_tone_fill(&t2, b, 0) == 0 && t2.done == 12, "no frames");
}

/* ---- the mixer settings file ---- */

static const char *work;            /* the folder the settings file is made in */
static char path[160];
static unsigned char raw[1024];

/* the host's separator: auc_path's is DOS's, and the file's reading and writing are tested
   in the folder given, so that the Linux build does not make a file with a '\' in its name */
#if defined(__LINUX__)
#define SEP '/'
#else
#define SEP '\\'
#endif

static int mkfile(const char *name, const unsigned char *b, unsigned n)
{
    FILE *f = fopen(name, "wb");
    if (!f) return -1;
    if (fwrite(b, 1, n, f) != n) {
        fclose(f);
        return -1;
    }
    return fclose(f);
}

/* a file's header, its fields as asked */
static void make_hdr(unsigned char *h, unsigned ver, unsigned rec, unsigned cnt, unsigned rsv)
{
    memset(h, 0, AUC_HDR);
    memcpy(h, AUC_MAGIC, 8);
    put16(h + 8, ver);
    put16(h + 10, rec);
    put16(h + 12, cnt);
    put16(h + 14, rsv);
}

static void test_cfg_path(void)
{
    char p[80];

    CHECK(auc_path(p, sizeof(p), NULL) == AUC_OK && !strcmp(p, AUC_NAME), "no folder: the name");
    CHECK(auc_path(p, sizeof(p), "") == AUC_OK && !strcmp(p, AUC_NAME), "an empty folder: the name");
    CHECK(auc_path(p, sizeof(p), "C:") == AUC_OK && !strcmp(p, "C:" AUC_NAME), "a drive: after its colon");
    CHECK(auc_path(p, sizeof(p), "C:\\") == AUC_OK && !strcmp(p, "C:\\" AUC_NAME), "a root");
    CHECK(auc_path(p, sizeof(p), "C:\\RDCU") == AUC_OK && !strcmp(p, "C:\\RDCU\\" AUC_NAME),
          "a folder: one separator");
    CHECK(auc_path(p, sizeof(p), "C:\\RDCU\\") == AUC_OK && !strcmp(p, "C:\\RDCU\\" AUC_NAME),
          "a folder's own separator");
    CHECK(auc_path(p, 17, "C:\\A") == AUC_OK && !strcmp(p, "C:\\A\\" AUC_NAME), "exactly the room");
    CHECK(auc_path(p, 16, "C:\\A") == AUC_EPATH && !p[0], "one byte short: refused, the buffer zeroed");
    CHECK(auc_path(p, 1, "") == AUC_EPATH && !p[0], "a buffer of one byte: refused");
    CHECK(auc_path(p, 0, "") == AUC_EPATH, "no buffer: refused");
}

static void test_cfg_file(void)
{
    static struct auc_vol recs[AUC_MAX], back[AUC_MAX];
    static const unsigned char want[16 + 2 * 32] = {
        'R', 'D', 'C', 'U', 'A', 'V', 'O', 'L', 1, 0, 32, 0, 2, 0, 0, 0,
        0x44, 0x33, 0x22, 0x11, 0x02, 0, 0x01, 0, 0, 0, 0xFF, 0xFF, 0, 0, 0, 0,
        0x78, 0x56, 0x34, 0x12, 0xF0, 0xDE, 0xBC, 0x9A, 0xFF, 0xFF, 0, 0, 0x10, 0x01, 0, 0,
        0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
    };
    unsigned char got[16 + 2 * 32];
    FILE *f;
    int n, i, st;
    unsigned len;

    /* the file in the folder given, its separator the host's */
    if (strlen(work) + sizeof(AUC_NAME) >= sizeof(path)) {
        CHECK(0, "the work folder's name fits");
        return;
    }
    strcpy(path, work);
    len = (unsigned)strlen(path);
    if (len && path[len - 1] != SEP && path[len - 1] != '/' && path[len - 1] != '\\') {
        path[len++] = SEP;
        path[len] = 0;
    }
    CHECK(len + strlen(AUC_NAME) < sizeof(path), "the work folder's file name");
    strcpy(path + len, AUC_NAME);

    /* no file there: no settings */
    remove(path);
    n = 99;
    CHECK(auc_read(path, back, AUC_MAX, &n) == AUC_ENOENT && n == 0, "no file: no settings");

#if defined(__NT__) || defined(_WIN32)
    n = 99;
    CHECK(auc_read(work, back, AUC_MAX, &n) == AUC_EIO && n == 0,
          "opening a directory as a file reports an I/O error");
#elif defined(__LINUX__) || defined(__linux__)
    {
        /* A component past NAME_MAX makes open fail even with elevated privileges. */
        char too_long[257];
        memset(too_long, 'x', sizeof(too_long) - 1);
        too_long[sizeof(too_long) - 1] = 0;
        n = 99;
        CHECK(auc_read(too_long, back, AUC_MAX, &n) == AUC_EIO && n == 0,
              "opening a name past the component limit reports an I/O error");
    }
#endif

    /* none kept, then two records kept and read back */
    CHECK(auc_write(path, recs, 0) == AUC_OK, "a file of no records written");
    n = 99;
    CHECK(auc_read(path, back, AUC_MAX, &n) == AUC_OK && n == 0, "a file of no records read");

    memset(recs, 0, sizeof(recs));
    recs[0].key = 0x11223344UL;
    recs[0].vol[0] = 0x00010002UL;
    recs[0].vol[1] = 0xFFFF0000UL;
    recs[0].vol[3] = 0x12345678UL;
    recs[0].vol[4] = 0x9ABCDEF0UL;
    recs[0].vol[5] = 0x0000FFFFUL;
    recs[0].src = 0x10;
    recs[0].mute = 1;
    recs[1].key = 0xFFFFFFFFUL;
    CHECK(auc_write(path, recs, 2) == AUC_OK, "two records written");
    n = 99;
    CHECK(auc_read(path, back, AUC_MAX, &n) == AUC_OK && n == 2, "two records read");
    CHECK(back[0].key == 0x11223344UL && back[0].vol[0] == 0x00010002UL &&
          back[0].vol[1] == 0xFFFF0000UL && back[0].vol[2] == 0 && back[0].vol[3] == 0x12345678UL &&
          back[0].vol[4] == 0x9ABCDEF0UL && back[0].vol[5] == 0x0000FFFFUL && back[0].src == 0x10 &&
          back[0].mute == 1, "the first record as it was written");
    CHECK(back[1].key == 0xFFFFFFFFUL && !back[1].vol[0] && !back[1].src && !back[1].mute,
          "the second record as it was written");
    CHECK(auc_find(back, 2, 0x11223344UL) == 0 && auc_find(back, 2, 0xFFFFFFFFUL) == 1 &&
          auc_find(back, 2, 0x11223345UL) == -1 && auc_find(back, 0, 0x11223344UL) == -1,
          "a record found by its key");

    /* the file's own bytes, as the driver's start must read them */
    f = fopen(path, "rb");
    CHECK(f != NULL, "the file opened for its bytes");
    if (f) {
        CHECK(fread(got, 1, sizeof(got), f) == sizeof(got) && !memcmp(got, want, sizeof(want)),
              "the 16 header bytes and the two 32-byte records");
        CHECK(fgetc(f) == EOF, "nothing past them");
        fclose(f);
    }

    /* every record kept, and one past them refused */
    for (i = 0; i < AUC_MAX; i++) {
        memset(&recs[i], 0, sizeof(recs[i]));
        recs[i].key = (unsigned long)i + 1;
        recs[i].vol[0] = (unsigned long)i;
    }
    CHECK(auc_write(path, recs, AUC_MAX) == AUC_OK, "sixteen records written");
    n = 99;
    CHECK(auc_read(path, back, AUC_MAX, &n) == AUC_OK && n == AUC_MAX && back[15].key == 16 &&
          back[15].vol[0] == 15, "sixteen records read");
    CHECK(auc_write(path, recs, AUC_MAX + 1) == AUC_EFULL, "seventeen records refused");
    CHECK(auc_write(path, recs, -1) == AUC_EFULL, "a negative count refused");
    n = 99;
    CHECK(auc_read(path, back, 4, &n) == AUC_EFULL && n == 0, "sixteen records into four: refused");

    /* a file that does not check is refused whole */
    CHECK(mkfile(path, raw, 0) == 0, "an empty file made");
    n = 99;
    CHECK(auc_read(path, back, AUC_MAX, &n) == AUC_ENOTOURS && n == 0, "an empty file refused");
    memcpy(raw, AUC_MAGIC, 8);
    (void)mkfile(path, raw, 8);
    n = 99;
    CHECK(auc_read(path, back, AUC_MAX, &n) == AUC_ENOTOURS && n == 0, "eight bytes refused");
    memcpy(raw, "RDCUAVOX", 8);
    (void)mkfile(path, raw, 16);
    CHECK(auc_read(path, back, AUC_MAX, &n) == AUC_ENOTOURS, "another magic refused");
    make_hdr(raw, 2, AUC_REC, 0, 0);
    (void)mkfile(path, raw, 16);
    CHECK(auc_read(path, back, AUC_MAX, &n) == AUC_EFORM, "another version refused");
    make_hdr(raw, AUC_VERSION, 16, 0, 0);
    (void)mkfile(path, raw, 16);
    CHECK(auc_read(path, back, AUC_MAX, &n) == AUC_EFORM, "another record size refused");
    make_hdr(raw, AUC_VERSION, AUC_REC, 0, 1);
    (void)mkfile(path, raw, 16);
    CHECK(auc_read(path, back, AUC_MAX, &n) == AUC_EFORM, "a header byte of its own refused");
    make_hdr(raw, AUC_VERSION, AUC_REC, 1, 0);
    (void)mkfile(path, raw, 16);
    CHECK(auc_read(path, back, AUC_MAX, &n) == AUC_EFORM, "a record counted and missing refused");
    make_hdr(raw, AUC_VERSION, AUC_REC, 0, 0);
    (void)mkfile(path, raw, 17);
    CHECK(auc_read(path, back, AUC_MAX, &n) == AUC_EFORM, "a byte past the records refused");
    make_hdr(raw, AUC_VERSION, AUC_REC, 1, 0);
    memset(raw + AUC_HDR, 0, AUC_REC);
    put16(raw + AUC_HDR + 30, 1);
    (void)mkfile(path, raw, AUC_HDR + AUC_REC);
    CHECK(auc_read(path, back, AUC_MAX, &n) == AUC_EFORM, "a record's own byte refused");
    make_hdr(raw, AUC_VERSION, AUC_REC, 17, 0);
    memset(raw + AUC_HDR, 0, 17 * AUC_REC);
    (void)mkfile(path, raw, AUC_HDR + 17 * AUC_REC);
    CHECK(auc_read(path, back, AUC_MAX, &n) == AUC_EFULL, "seventeen records into sixteen refused");
    CHECK(n == 0, "nothing kept");

    st = remove(path);
    CHECK(st == 0, "the settings file removed");
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        printf("audtest: usage: audtest DIR\n");
        return 2;
    }
    work = argv[1];
    test_wav_read();
    test_wav_write();
    test_tone();
    test_cfg_path();
    test_cfg_file();
    printf("audtest: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
