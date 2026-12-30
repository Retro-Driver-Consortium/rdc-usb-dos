/*
 * rdcudox.h - RDCUDOX.SYS, the program that finishes at the next start what Setup prepared in the
 * Windows 3.x window (design record 0053, section 12). DOS runs it from CONFIG.SYS in the place
 * of RDCUDOS.SYS, before any driver of this package and before Windows. rdcudox.c holds the
 * order of its steps, with no DOS call; rdcudoxd.c the DOS calls (fd_*), which the host test
 * (tests/installer/doxtest.c) replaces by a model of a disk; rdcudoxp.c the plan as Setup
 * writes it into the program's file.
 */
#ifndef RDCUDOX_H
#define RDCUDOX_H

#define FP_FILE   "RDCUDOX.SYS"
#define FP_SIG    "RDCUPLAN"
#define FP_VER    2
#define FP_GRP    "RDC USB"     /* the program group's name */
#define FP_WINS   16            /* MAXWIN */
#define FP_DIR    64            /* a folder's buffer */
#define FP_ENTS   240
#define FP_BUF    16384         /* and the longest CONFIG.SYS */
#define FP_NONE   0xFFFFFFFFUL  /* the size of a file that is not there */
#define FP_PATH   96
#define FP_FLIPS  16            /* lines of CONFIG.SYS that the change switches on or off */
#define FP_PLANSZ 6516          /* sizeof(struct fp_plan), as rdcudoxa.asm keeps room for it */

/* what is done with a file */
#define FA_PUT    1             /* the staged file takes its place */
#define FA_DEL    2             /* it is deleted */
#define FA_GROUP  3             /* PROGMAN.INI: the line of the group file that is entry arg's name */
/* flags */
#define FF_GRP    2             /* a group file: Program Manager writes it as Windows ends, so its content is not looked at */
#define FF_TEXT   1             /* a text that the user or Windows may change once it is in */

/* where a name of the list lives */
enum { FK_DIR, FK_MAN, FK_WIN, FK_SYS, FK_ROOT };

#pragma pack(push, 1)
/* a line of the built-in part's, written with the request and switched once every new file is in
   (record 0053, section 12): off, its first character other than a blank is a ';' */
struct fp_flip {
    unsigned long crc;          /* of what follows that character, up to the line's end */
    unsigned char first;        /* the character where the line is on */
    unsigned char on;           /* 1 the change switches it on, 0 off */
    unsigned char lines;        /* how many lines of the file have that text, on or off */
};
struct fp_ent {
    unsigned char name;         /* its number in fp_names */
    unsigned char win;          /* which Windows, for FK_WIN and FK_SYS */
    unsigned char act;
    unsigned char flags;
    unsigned char attr;         /* the attributes the file gets */
    unsigned char arg;
    unsigned long nsize, ncrc;  /* the staged file */
    unsigned long osize, ocrc;  /* the file there when Setup ran, or FP_NONE */
};
struct fp_plan {
    char sig[8];
    unsigned short ver, n;
    unsigned long at;           /* where the plan begins in the program's file */
    unsigned long isize, icrc;  /* the program's file but for the plan and the state after it */
    char boot;                  /* the start drive's letter */
    unsigned char fdos;         /* FDCONFIG.SYS, not CONFIG.SYS */
    unsigned char off;          /* a removal: the driver's lines are turned off, else they load it again */
    unsigned char lastd;        /* and LASTDRIVE=Z, which Setup had added */
    unsigned char rmdir;        /* 1 the folder MANUALS, 2 the installation folder, where empty */
    unsigned char cattr;        /* CONFIG.SYS's attributes */
    unsigned char nflip;
    unsigned char spare;
    char dir[FP_DIR];           /* the installation folder */
    char win[FP_WINS][FP_DIR];
    struct fp_ent ent[FP_ENTS];
    struct fp_flip flip[FP_FLIPS];
    unsigned long crc;          /* of everything before it */
};
/* behind the plan, one byte written at a time */
struct fp_state {
    char begun;                 /* 'B' once the files are being put in; 'D' once every new one is in
                                   and the old ones may go; 'U' while every old one comes back */
    char again;                 /* 'R' once the program has been about to restart the PC */
};
#pragma pack(pop)

typedef char fp_plan_size[sizeof(struct fp_plan) == FP_PLANSZ ? 1 : -1];

struct fp_name { const char *name; unsigned char kind; };
extern const struct fp_name fp_names[];
extern const int fp_nnames;
int fp_find(const char *name, int kind);        /* a name's number, or -1 */

/* CRC-32 as pkg_crc's: c is 0 at the start */
unsigned long fp_crc(unsigned long c, const void *p, unsigned n);
/* the plan in p is whole and names nothing but files of the list in plain folders */
int fp_ok(const struct fp_plan *p);
/* the path of entry e: which 0 the file, 1 its staged name, 2 its rollback name, 3 and on the names
   U$0 to U$9 under which a file that is nobody's is kept */
#define FP_ASIDE 10
void fp_path(const struct fp_plan *p, const struct fp_ent *e, int which, char *out);
void fp_cfg_path(const struct fp_plan *p, int which, char *out);
void fp_self(const struct fp_plan *p, char *out);
/* what the program does with the PC when it returns */
#define FR_DOS     0            /* DOS goes on, without the USB driver */
#define FR_RESTART 1
int fp_run(struct fp_plan *p, struct fp_state *s, char *buf);
/* the way back alone, for a Setup that finds a plan with 'B' or 'U' and no line that runs it: every
   old file in its place and the staged ones gone: 0, or -1 with the file in fp_bad */
int fp_undo(struct fp_plan *p, struct fp_state *s, char *buf);
extern char fp_bad[FP_PATH];

/* rdcudoxp.c: the plan's own fields (sig, ver, crc) and the program's (at, isize, icrc) filled from
   the program's file, len bytes at img, and the plan put in: 0, or -1 */
int fp_put(char *img, unsigned long len, struct fp_plan *p);

/* in the n bytes at b of a startup file, from from on, the next line that loads FP_FILE from the
   plan's folder, as the program will find it: the place of its letter X, or 0 */
unsigned fp_line(struct fp_plan *p, char *b, unsigned n, unsigned from);

/* DOS, or the test's disk. A call that failed is never taken for "not there" */
#define FD_NO   0
#define FD_YES  1
#define FD_ERR  (-1)
int fd_stat(const char *path, unsigned long *size);
int fd_attr(const char *path, unsigned attr);           /* 0, or -1 */
int fd_open(const char *path, int write);               /* a handle, or -1 */
int fd_read(int h, void *buf, unsigned n);              /* the bytes read, or -1 */
int fd_write(int h, const void *buf, unsigned n);       /* 0, or -1 */
int fd_seek(int h, unsigned long at);
int fd_close(int h);
int fd_rename(const char *from, const char *to);
int fd_del(const char *path);
void fd_rmdir(const char *path);
int fd_flush(void);
#define FP_REST 3               /* before RDCUDOX.SYS gives the line its letter back */
/* secs seconds in which nothing is read or written: a drive empties its own cache */
void fd_rest(int secs);
void fd_say(const char *s);
/* waits for a key at most secs seconds: its code, or 0 when none came */
int fd_key(int secs);

#endif
