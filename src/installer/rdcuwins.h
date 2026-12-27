/*
 * rdcuwins.h - the Windows installations the installer finds and the kind of each, and
 * the user's choice among them, with no DOS call (design record 0009, sections 4.7 and
 * 4.8): shared by rdcusetu.c, which reads the files, and the host test
 * (tests/installer/winstest.c). From WINUSB 1.2's src/tools/winsetup.c (commit 931b07f),
 * its lines placed by scripts/arrival/dos-ranges.json.
 */
#ifndef RDCUWINS_H
#define RDCUWINS_H

#include "rdcuedit.h"      /* PMAX, the buffer of a directory's name */

#define WV_1X   0x0100      /* Windows 1.0x */
#define WV_2X   0x0200      /* Windows 2.x */
#define WV_386  0x0201      /* Windows/386 2.x */
#define WV_30   0x0300
#define WV_31   0x030A
#define WV_95   0x0400      /* Windows 95, 98, ME: Plug and Play, drivers come from the INF files */
#define WV_98   0x040A
#define WV_ME   0x045A
#define MAXWIN  16
#define IS9X(w) ((w)->ver >= WV_95)

struct winst {
    char dir[PMAX];
    unsigned ver;
    char mme;               /* 3.0 with Multimedia Extensions */
    char wfw;               /* Windows for Workgroups 3.11 */
    char se;                /* Windows 98 Second Edition */
};

/* the files of one directory, each 1 where it is there: what the decision below reads,
   filled in by the caller, which alone touches the disk. user_version is SYSTEM\USER.EXE's
   version resource's (major << 8 | minor), else its NE header's, 0 where it has neither;
   user_build is the version resource's build number. */
struct winfiles {
    int win_ini;
    int system_ini;
    int win_com;
    int mmsystem;           /* SYSTEM\MMSYSTEM.DLL */
    int ifsmgr;             /* SYSTEM\IFSMGR.386 */
    int win100_bin;
    int win200_bin;
    int win386_exe;
    unsigned user_version;
    unsigned user_build;
};

/* the kind of Windows of these files, its dir left to the caller: 1 with *w filled in,
   0 where they are no installation this installer knows. w->ver is one of WV_ above or 0 */
int win_kind(const struct winfiles *f, struct winst *w);

/* the kind's name, as the installer prints it */
const char *win_name(const struct winst *w);

/* w added to l's first *n entries unless one of them is the same directory in any case:
   1 added, 0 a directory already listed, WIN_FULL a directory not listed with the list
   full (MAXWIN), which makes the list incomplete. A directory found twice counts once, so
   the duplicate test comes before the capacity test (design record 0048, section 10.2). */
#define WIN_FULL (-1)
int win_put(struct winst *l, int *n, const struct winst *w);

/* the entries of a list of n the user's answer picks: take[i] 1 for each entry, take of
   MAXWIN bytes; 1 where the answer can be read, 0 where it cannot (the caller asks again).
   "A" or "a" all, "0" none, numbers 1 to n, parted by blanks, commas or semicolons;
   anything else, or a number past n, is no answer */
int win_pick(const char *line, int n, unsigned char *take);

/* the entries take[] picks kept in place, the others taken out; their count, n's */
int win_take(struct winst *l, int *n, const unsigned char *take);

#endif
