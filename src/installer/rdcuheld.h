/*
 * rdcuheld.h - a run of Setup that replaces nothing (design record 0053, section 12.8): each file it
 * would replace is kept beside its place, and RDCUDOX.SYS (rdcudox.h) puts all of them in at the
 * next start. While it is on, whoever reads a file in the run sees the new one. rdcuheld.c calls
 * no DOS: fd_* of rdcudox.h and the two below, from rdcuhdos.c, or from the host test's model.
 */
#ifndef RDCUHELD_H
#define RDCUHELD_H

#include "rdcudox.h"
#include "rdcuedit.h"

int fd_make(const char *path);                          /* created new for writing: a handle, or -1 */
int fd_getattr(const char *path, unsigned *attr);       /* 0, or -1 */
extern volatile unsigned char fd_crit;                  /* rdcuhdos.c */

/* what a failure was about: a path, or "" */
extern char held_what[FP_PATH];

/* begins: dir the installation folder, win its Windows folders, all whole upper-case names.
   0, or -1 with nothing left behind */
int held_start(char boot, int fdos, const char *dir, const char *const *win, int nwin);
int held_on(void);
/* the name path's content has in this run: path itself, or that of the new file */
const char *held_seen(const char *path);
/* the staged files of these n paths taken: 0, or -1 (the run must end in held_abort) */
int held_take(int n, const char *const *path);
/* path deleted at the next start: 1, or 0 where path is none of this run's names, -1 failed */
int held_drop(const char *path);
/* in a removal: the driver's lines are turned off at the end, LASTDRIVE=Z too with lastd, and the
   folders, where they are empty then, go */
void held_off(int lastd, int folders);
/* the line of win's PROGMAN.INI that names the group file grp made blank, and grp deleted: 0, or -1
   where that is not a file RDCUDOX.SYS knows */
int held_group(const char *win, const char *grp);
int held_own(const char *path);         /* 1 where path is a file this run may only hold */
/* everything on the disk and read back, the plan in RDCUDOX.SYS (kit is the download's copy), then
   the driver's lines, of which the startup file has nlines, changed to it: in place, or, where the
   run made a new text, by publish, which swaps the startup file's staged text in. 0 asked for the
   next start; 1 nothing was different, so nothing is asked; -1, held_abort has run */
int held_commit(const char *kit, int nlines, int (*publish)(const char *path));
/* before the letters change, everything else being on the disk: a drive may keep writes in a cache of
   its own, which DOS cannot tell it to empty, and a drive that is left alone does it by itself */
#define HL_REST 5
/* the built-in part's lines that the request switches, n of them, FP_FLIPS at most */
void held_flips(const struct fp_flip *f, int n);
/* config, the startup file as Setup would write it, made the one that waits for the change: the
   built-in part's lines that come switched off beside those that go, and the switches put in the
   plan.  *want is then the file as it is to be.  Where nothing waits, config comes back. */
TEXT *held_lap(const TEXT *was, TEXT *config, TEXT **want, const char *dir);
/* after it: 1 where a text that the running Windows may write is among the files */
int held_texts(void);
/* every file this run made is deleted */
void held_abort(void);

/* what an earlier run left in dir (12.9). HL_NONE: no program there. HL_READY: a whole plan of
   which nothing is begun, or that is done. HL_CUT: files of both versions, and the plan to take them
   back. HL_BROKEN: a program with no plan that is whole */
enum { HL_NONE, HL_READY, HL_CUT, HL_BROKEN };
int held_state(const char *dir);
/* from DOS alone. held_finish: RDCUDOX.SYS's own steps, for a plan that a line of the startup file
   asks for; whether that line is gone says how it went. held_back: the way back, for HL_CUT with no
   such line: 0, or -1 */
void held_finish(const char *dir);
int held_back(const char *dir);
/* the files of a plan that nothing asks for, and of the note, each only where it is byte for byte
   theirs; then the program. 0, or -1: the program stays while an old copy is there */
int held_clear(const char *dir);
/* where neither helps: 1 where a name of the list has its old copy or its staged file in dir, its
   folder of pages, the root or one of the Windows */
int held_loose(char boot, const char *dir, const char *const *win, int nwin);
/* such names set free: an old copy whose file is gone takes its place, anything else gets a free
   name (.U$0), and each is said. For a Setup that then writes every file anew. 0, or -1 */
int held_order(char boot, const char *dir, const char *const *win, int nwin);
int held_drop_program(const char *dir);         /* RDCUDOX.SYS and the note: 0, or -1 */
/* the lines that run RDCUDOX.SYS in dir load the driver again: 0, or -1 where there is none, or it
   cannot be written */
int held_unask(const char *dir, char boot, int fdos);

#endif
