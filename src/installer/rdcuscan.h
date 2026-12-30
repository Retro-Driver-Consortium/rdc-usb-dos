/*
 * rdcuscan.h - the search for Windows installations, one for RDCUINS.EXE, RDCUUNI.EXE and the
 * Windows program SETUP.EXE (design records 0009, section 4.7, and 0053, section 4)
 */
#ifndef RDCUSCAN_H
#define RDCUSCAN_H

#include "rdcuedit.h"
#include "rdcuwins.h"

/* a path's full name as DOS gives it: 0 with out filled in, else -1. Each program sets its own:
   DOS's TRUENAME cannot be asked from every mode of Windows */
extern int (*scan_full)(const char *in, char *out);
/* 1: an INI file that an interrupted run left under its staged or rollback name counts too */
extern int scan_rolled;

/* 1 where path is on a network or CD-ROM drive */
int scan_remote(const char *path);
/* add called with the running Windows' folder, unless it is on such a drive */
void scan_running(const char *dir, void (*add)(const char *dir));

/* parts_new_install for this computer: its memory from the CMOS (in Windows from the BIOS
   through DPMI), and a Thunderbolt or USB4
   host interface by its PCI class or, for Thunderbolt 3 ones, its identity */
unsigned scan_new_parts(void);
/* memory above 1 MB in KB, the same way */
unsigned scan_ext_kb(void);

int file_there(const char *path);
int scan_in_dir(const char *dir, const char *name);
/* the Windows in dir: its version (WV_) with *w filled in, or 0 */
int scan_probe(const char *dir, struct winst *w);
/* add called with each folder to look at: two levels below the root of each local hard disk,
   and the folders of PATH */
void scan_dirs(const char *path, void (*add)(const char *dir));

/* what is installed: the folder that the driver's line names, in the boot file the running DOS
   reads first, else RDCUSB on the boot drive; its version as text, "none", or "unknown" where the
   driver is there with no record of it. st takes the record. 0 read, 1 there is none, -1 it
   cannot be read or is damaged. SETUP.EXE shows it, and RDCUINS.EXE finds by it that nothing has
   changed since */
int scan_installed(char boot, int freedos, char *dir, char *have, STATE *st);

#endif
