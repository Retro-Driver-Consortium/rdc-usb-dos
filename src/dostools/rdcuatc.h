/* rdcuatc.h - the DOS sound test's command line and DOS-independent helpers
   (design record 0035, step S4b), shared with tests/dostool/atsttest.c. */
#ifndef RDCUATC_H
#define RDCUATC_H

#include "rdcuapi.h"

#define AT_RINGDATA 32768U
#define AT_DEFAULT_DEV 256U

enum at_cmd { AT_LIST, AT_HELP, AT_TONE, AT_PLAY, AT_REC, AT_MIDI, AT_MIDIIN, AT_MIX, AT_SET, AT_LOG };

struct at_args {
    enum at_cmd cmd;
    unsigned dev, hz, secs, control;
    int echo;
    unsigned long rate, value;
    const char *file;
};

extern const char *const at_mxname[RDCU_MX_COUNT];

int at_parse(int argc, char **argv, struct at_args *a);
int at_devcount(int status, unsigned long bytes, unsigned max, int *count);
const char *at_error(int status);
const char *at_wav_error(int status);
void at_srcnames(unsigned s, char *out);
unsigned long at_percent(unsigned v);
unsigned long at_midi(unsigned char a, unsigned char b, unsigned char c);
unsigned at_offset(unsigned long cursor);
unsigned at_used(unsigned long wr, unsigned long rd);
unsigned at_chunk(unsigned long left, unsigned avail, unsigned cap, unsigned align);
void at_directory(char *path);

#endif
