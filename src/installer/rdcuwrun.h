/*
 * rdcuwrun.h - SETUP.EXE running the DOS Setup's engine in its own window (design record
 * 0053, section 11): rdcusetu.c built with RDCU_WINSETUP takes what differs under Windows
 * from here, and rdcuwset.c gets the run's output and steps.
 */
#ifndef RDCUWRUN_H
#define RDCUWRUN_H

#include <stdarg.h>
#include <stdio.h>

/* rdcusetu.c: RDCUINS /CHOICES in this process, exe being the download's RDCUINS.EXE, whose
   folder is the source. Its exit code. Once in a process: the engine keeps its state */
int rdcu_setup_run(char *exe);
/* after a run that succeeded: 1 where a startup file loads the driver, so that a restart does */
extern int rdcu_setup_line;
/* set before the run: the files are put in at the next start, by RDCUDOX.SYS (record 0053,
   section 12). The run then answers RDCU_IN_DOS where this update is the DOS Setup's to make */
extern int rdcu_setup_hold;
/* RDCUUNI, as exe, in this process with args, its switches, for the next start always; kit is the
   download's DOS folder. Not after rdcu_setup_run, nor twice */
int rdcu_uninst_run(char *exe, char *args, const char *kit);
#define RDCU_IN_DOS 7

/* the engine's printf, fprintf and vprintf: kept as lines, the newest where they do not fit */
int w_printf(const char *fmt, ...);
int w_fprintf(FILE *f, const char *fmt, ...);
int w_vprintf(const char *fmt, va_list ap);
/* w_printf with its format in a far segment of its own, for rdcusetu.c: the texts of both programs
   do not fit the one data segment. Data, not code, so that it stays where it is in real mode too */
#define W_PRINTF(fmt, ...) do { static const char __far f_[] = fmt; w_printf(f_, ##__VA_ARGS__); } while (0)
void w_forget(void);            /* none of what was kept */
/* a routine line of the engine's, not shown; and, for a run that failed, those lines after
   what was kept: what had been done */
void w_done(const char *fmt, va_list ap);
void w_done_show(void);
/* the changes start: what was said before is no change */
void w_done_begin(void);
/* a file's edit: the lines from a mark on are dropped where the file was not written */
unsigned w_done_mark(void);
void w_done_drop(unsigned mark);
/* secs seconds in which no other program of Windows runs */
void w_rest(int secs);
/* what was kept, lines ending in CR LF */
const char __far *w_output(void);

/* one more step of the changes, of total; the window's own, in rdcuwset.c */
void w_progress(int step, int total);

/* DOS's TRUENAME from any mode of Windows: 0 with out, a PMAX buffer, else -1 */
int w_truename(const char *in, char *out);
/* the drive after DOS's last block device (List of Lists, byte 20h), or -1 */
int w_block_units(void);
/* the driver loaded now, found by its interface (record 0007, sections 3.1 and 3.3): 1 with its
   first unit's drive and its units, -1 where it is there and does not answer, else 0. fixed: its units
   of disks that are not removable, left as it is where that is not known */
int w_drv_info(unsigned char *first, unsigned char *units, int *fixed);
/* the running DOS is one whose start RDCUDOX.SYS is tested with: MS-DOS 6.20 or 6.22, or
   FreeDOS 1.4 (kernel 2043) */
int w_dos_known(void);
/* DoubleSpace or DriveSpace is loaded */
int w_packed(void);
/* the running Windows has its own disk cache (32-bit file access, VFAT.386), which a call to DOS is
   not known to empty */
int w_cached(void);
/* 1 where the BIOS data area names a serial port */
int w_bios_com(void);
/* DOS's buffers and SMARTDRV's cache written out: for what was written after the engine's
   own flush, the program group's files among it */
void w_flush_disks(void);
/* memory above 1 MB in KB; 0, a small PC, where nothing tells */
unsigned w_ext_kb(void);
/* len bytes of physical memory at at into to, read only: 1 where it was read */
int w_phys_read(unsigned long at, void *to, unsigned len);
/* the segment of the BIOS's extended data area, 0 where it cannot be read */
unsigned w_ebda_segment(void);

#endif
