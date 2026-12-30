/*
 * rdcuchs.h - the choices the Windows program SETUP.EXE hands to RDCUINS.EXE, as the text
 * file RDCUSET.INI at the root of the drive DOS started from (design record 0053, section
 * 3). No DOS or Windows call: shared by both programs and the host test
 * (tests/installer/chstest.c).
 */
#ifndef RDCUCHS_H
#define RDCUCHS_H

#include "rdcuwins.h"

#define CHS_FILE  "RDCUSET.INI"
#define CHS_BYTES 3072          /* the longest file read or written */
#define CHS_DIR   60            /* the longest installation folder, SETUP_DIRMAX */
#define CHS_NONE  "none"        /* inst: nothing installed */
#define CHS_OLD   "unknown"     /* inst: installed before versions were recorded */

struct choices {
    char ver[24];               /* the version of the SETUP.EXE that wrote the file */
    char source[PMAX];          /* the folder of the RDCUINS.EXE it is for */
    char dir[PMAX];             /* the installation folder */
    char inst[24];              /* the version installed there, CHS_NONE or CHS_OLD */
    char at[PMAX];              /* where the installation there is was found, or the default */
    int to_win;                 /* 1: Windows starts again when RDCUINS ends */
    int std, comm, wapi, dos;   /* /STD, /COMM, /WAPI and /DOS */
    char parts[28];             /* /PARTS: as given (record 0055), "" where the window asked nothing */
    int snd30;                  /* 1: a yes to replacing Windows 3.0's sound driver with the USB one */
    char ser[32];               /* a serial touch screen as /SERIAL: takes it, "none" to drop
                                   the line's, or "" */
    int n;
    struct winst win[MAXWIN];   /* ver, the kind's flag and dir */
};

/* a path DOS takes in every place: a drive, backslashes, 8.3 names, no blank, no slash at the
   end but for a root */
int chs_path_ok(const char *p);

/* the kind's flag as one letter: M (Multimedia Extensions), W (for Workgroups), S (Second
   Edition) or - */
char chs_kind(const struct winst *w);
/* the installation is of the kind the choice was made for */
int chs_same_kind(const struct winst *a, const struct winst *b);

/* the file's text into buf: its length, or 0 where a value does not fit the form */
unsigned chs_text(const struct choices *c, char *buf, unsigned max);
/* the text read strictly: 0, or -1 with c emptied. buf holds len bytes and room for one more */
int chs_parse(char *buf, unsigned len, struct choices *c);

/* the parts that some chosen Windows can take: real and standard mode drivers are for Windows
   3.0 and 3.1, not for Windows for Workgroups 3.11 */
int chs_std_for(const struct winst *w, int n);

/* what the line under the WIN /S and /R boxes says for the Windows selected: CHS_STD_NONE
   none is, the boxes grey and the line grey with them; CHS_STD_ONLY386 the selected run only
   in 386 enhanced mode, the boxes grey and the line saying so; CHS_STD_OPEN the boxes are
   available */
enum { CHS_STD_NONE, CHS_STD_ONLY386, CHS_STD_OPEN };
int chs_std_state(const struct winst *w, int n);

/* 1 where a file that begins with these n bytes may be written over with the choices: a file of
   choices, a damaged or cut one too, or an empty one */
int chs_ours(const char *head, unsigned n);
/* what SETUP.EXE says where it could not write the choices to p; other 1 where a file of that
   name is there that Setup did not write */
void chs_refusal(char *text, const char *p, int other);

#endif
