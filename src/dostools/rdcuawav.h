/* rdcuawav.h - the sound test program's WAV files and its test tone (roadmap task 8.7;
   questions 858 and 859): the RIFF WAV reader and the header of a PCM file the program
   writes, 8 or 16 bits to a sample and one or two channels, and WINUSB's test tone, kept
   apart from the programming interface so that the host test (tests/dostool/audtest.c)
   runs the same code as the program.

   From WINUSB 1.4-pre's src/tools/audtest.c, its SHA-256
   25ff43a2e43934aec5d423cfa0d53e2c18e87728b9bd060dd27ddcd3932667b7 (the snapshot design
   record 0013 names): `wav_open`, `wav_header`, `sine` and the buffer filling of `tone`,
   with the changes questions 858 and 859 record; none of the interface's calls or words
   is here. */
#ifndef RDCUAWAV_H
#define RDCUAWAV_H

#include <stdio.h>

/* a WAV file's format, from its fmt chunk; tag is PCM (1), also where the file is
   WAVE_FORMAT_EXTENSIBLE and its subformat is PCM */
struct auw_fmt {
    unsigned tag;
    unsigned ch;                /* 1 or 2 */
    unsigned long rate;         /* frames a second */
    unsigned long bps;          /* bytes a second */
    unsigned align;             /* bytes a frame */
    unsigned bits;              /* 8 or 16 */
};

/* what auw_open answers */
#define AUW_OK       0
#define AUW_ENOTWAV  (-1)       /* not a RIFF file of WAVE */
#define AUW_ENOFMT   (-2)       /* a data chunk before any fmt chunk */
#define AUW_ENODATA  (-3)       /* no data chunk */
#define AUW_EFMT     (-4)       /* a fmt chunk short of 16 bytes or past the RIFF's end, or
                                   its fields disagree */
#define AUW_ETAG     (-5)       /* a format tag other than PCM */
#define AUW_EBITS    (-6)       /* bits a sample other than 8 or 16 */
#define AUW_ECH      (-7)       /* channels other than one or two */
#define AUW_EIO      (-8)       /* a read or a seek failed, or a chunk not known whose length
                                   runs past the RIFF's end */

/* the format and the data chunk's bytes of the WAV file f, from its start; a chunk not
   known is skipped with its pad byte, and a chunk whose length runs past the RIFF's end is
   refused; the data chunk's length is taken as the file states it, and a file cut short
   shows in the caller's short reads */
int auw_open(FILE *f, struct auw_fmt *fm, unsigned long *len);

/* a PCM file's 44 header bytes: rate, bits and channels checked, and len held to what the
   RIFF size field can count with a data chunk's pad byte where len is odd; the data chunk's
   length stays len, and the caller writes a pad byte after the data where len is odd */
#define AUW_HEADER  44
int auw_header(unsigned char h[AUW_HEADER], unsigned long rate, unsigned bits, unsigned ch,
               unsigned long len);

/* WINUSB's parabolic sine: ph 0..65535 to -32767..32767 */
short auw_sine(unsigned ph);

/* the phase's step a frame for hz at rate; a rate of 0 taken as 1, and hz past 65535 (a
   phase of 16.16 bits) taken as 65535, as WINUSB's 16-bit `unsigned` does */
unsigned auw_step(unsigned long hz, unsigned long rate);

/* the generator: its state carried from one block to the next */
struct auw_tone {
    unsigned long rate;         /* frames a second, at least 1 */
    unsigned step;              /* the phase's step a frame */
    unsigned ph;                /* the phase of the next frame */
    unsigned long done;         /* frames made */
    unsigned ch;                /* 1 or 2 */
};

void auw_tone_init(struct auw_tone *t, unsigned long rate, unsigned hz, unsigned ch);

/* frames frames of 16-bit samples into out, interleaved where ch is 2, at a quarter of the
   sine's amplitude; the right channel is silent every other second counted from the
   stream's start, so that left alone and both are heard in turn; frames answered */
unsigned auw_tone_fill(struct auw_tone *t, short *out, unsigned frames);

#endif
