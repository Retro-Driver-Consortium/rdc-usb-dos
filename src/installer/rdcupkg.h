/*
 * rdcupkg.h - the download's release set and the other rdc packages, as Setup reads them
 * (design record 0048, sections 10.4 and 10.5). No DOS call: the files are read through
 * stdio, so the host test (tests/installer/pkgtest.c) runs the same code.
 */
#ifndef RDCUPKG_H
#define RDCUPKG_H

#include <stdio.h>

#define DIST_FILE   "RDCUDIST.TXT"  /* the download's list of its release set, in dos/ */
#define DIST_MAX    64              /* files the list may name */
#define DIST_BYTES  4096UL          /* the longest list read: 64 lines of at most 40 bytes, and more */
#define DIST_DOS    'D'             /* the folder DOS (the download's dos/) */
#define DIST_WIN13  'W'             /* the folder WIN1-3 */
#define DIST_MAN    'M'             /* the folder MANUALS */

struct dist_entry {
    char folder;                    /* DIST_DOS, DIST_MAN or DIST_WIN13 */
    char name[13];                  /* 8.3, upper case */
    unsigned long size;
    unsigned long crc;
};

struct dist {
    char version[24];
    int n;
    struct dist_entry e[DIST_MAX];
};

/* the CRC-32 (IEEE, reflected) of n bytes added to c; start with 0xFFFFFFFF and XOR the
   end with 0xFFFFFFFF */
unsigned long pkg_crc(unsigned long c, const void *p, unsigned n);

/* RDCUDIST.TXT's bytes read strictly (scripts/rdcu-dist.py writes them): 0, or -1 where any
   line, count or CRC-32 is not in its form; d is then empty */
int dist_parse(const char *buf, unsigned long len, struct dist *d);

/* the entry of a folder's file, or NULL */
const struct dist_entry *dist_find(const struct dist *d, char folder, const char *name);

/* a file's size and CRC-32 compared with its entry: 0 equal, 1 different, -1 unreadable */
int dist_file_matches(FILE *f, const struct dist_entry *e);

#define PKG_ID_LEN 76               /* contract (4), core and class pins (40), package ID (32) */

/* the identity RDCUDOS.SYS carries after its "RDCU DOS identity" stamp: 0, or -1 where the
   stamp is not there exactly once or the identity is cut short */
int pkg_shell_identity(FILE *f, unsigned char id[PKG_ID_LEN]);

/* whether an enhanced mode image carries the shell's identity, as scripts/rdcu-package.py
   and build-win386.py write it: its package ID once, and its pins followed by its contract
   once. 0 yes, 1 no, -1 unreadable */
int pkg_image_matches(FILE *f, const unsigned char id[PKG_ID_LEN]);

/* the module name of a Windows 386 LE image (its resident name table's first entry), which
   tells RDCUENH.386 from RDCUW30.386: 0, or -1 where it cannot be read */
int pkg_image_module(FILE *f, char *out, int max);

/* the version rdc-winhid's RDCHOWN.INI (at the boot drive's root) gives for a file it owns
   (its section's Owner=rdchid, its Path naming that file): 1 with version (or "" where the
   section has none), 0 where the file is not claimed or the text is not in its form */
int pkg_rdchown_claims(const char *text, const char *file, char *version, int max);

/* whether rdc-platform-drivers' PLATOWN.LST lists a hand-over of the given kind (1 WIN100,
   2 WIN200, 3 SYSTEM.INI) for the Windows directory windir, by any owner: 1 or 0 */
int pkg_platown_lists(const char *text, int kind, const char *windir);

/* ---- the /WINVXD: selector of a driver line (section 10.4), which each configuration's own
   line carries: the words /WINVXD:... (or -WINVXD:...) of the switches, up to a ';' that
   begins a comment, a word ending at a blank or the next '/'. pkg_vxd_words copies them,
   each after a space, into sel (max bytes; NULL only counts them): their number, or -1
   where they do not fit; *on, where given, 1 where one selects an image (a value other
   than 0). pkg_vxd_strip takes them out of the switches, in place */
int pkg_vxd_words(const char *opts, char *sel, int max, int *on);
void pkg_vxd_strip(char *opts);

/* ---- the release set's sources (section 10.4), checked before any change. need: */
#define PKG_NEED_WIN3 1             /* a Windows 3.x installation is selected */
#define PKG_NEED_SEL  2             /* a configuration keeps an effective selector after the run */
/* a build given a closed row holds no name of that image (record 0010, section 20.9); a
   host test gives no gate and holds both */
#if !defined(RDCU_GATE_GIVEN) || RDCU_GATE_ENH
#define PKG_HAS_ENH   1
#define PKG_IMG_ENH   "RDCUENH.386"
#else
#define PKG_HAS_ENH   0
#define PKG_IMG_ENH   ""
#endif
#if !defined(RDCU_GATE_GIVEN) || RDCU_GATE_W30
#define PKG_HAS_W30   1
#define PKG_IMG_W30   "RDCUW30.386"
#else
#define PKG_HAS_W30   0
#define PKG_IMG_W30   ""
#endif
/* the images with the bridge for a separately installed Bluetooth stack (record 0054) and the
   small VxD that goes with them: copied from where the two images come from, where they are
   there. The DOS driver names a bridge image in place of the plain one unless /NOBT is given */
#define PKG_IMG_ENHB  (PKG_HAS_ENH ? "RDCUENHB.386" : "")
#define PKG_IMG_W30B  (PKG_HAS_W30 ? "RDCUW30B.386" : "")
#define PKG_BT_VXD    "RDCUBTB.386"
#define PKG_HAS_BT    (PKG_HAS_ENH || PKG_HAS_W30)
#define PKG_PATH      128
/* the download's layout, where Setup's folder src holds RDCUDIST.TXT: its dos/ files
   always, and the two images of the sibling WIN1-3 where they are needed (need given, or
   either image in the installation folder dir), held to the list. Any other layout: the
   images beside Setup where both are there; where not, a refusal where a selector would be
   effective, else a warning. Then RDCUDOS.SYS and every image copied, or left in dir,
   carry one package identity and their own module names. img: the folder the images are
   copied from, "" none. 0 go on, 1 refused (said), PKG_WARNED go on with a warning (said) */
#define PKG_WARNED 2
int pkg_release(const char *src, const char *dir, int need, char *img, FILE *out);
/* the text manual's pages: the download's folder MANUALS, installed as <folder>\MANUALS */
#define PKG_MANUALS     11
#define PKG_MANDIR      "MANUALS"
#define PKG_MAN_INDEX   "MANUALS\\INDEX.TXT"
const char *pkg_manual(int i);
/* the folder the pages are in: MANUALS beside Setup's folder src, else inside it (Setup run
   from an installation). out is "" where there is none, which is no fault */
void pkg_manuals_dir(char *out, const char *src);
/* 1 for the two images' names */
int pkg_image(const char *name);

/* the admission gate (scripts/enhgate.txt, record 0010, section 20.9), given to the build as
   RDCU_GATE_ENH and RDCU_GATE_W30: 1 where that image's row is open. Setup installs nothing
   for a closed row: no image, no selector, no enhanced mode step */
extern int pkg_gate_31, pkg_gate_30;
int pkg_admitted(const char *name);
/* 1 where the switches opts hold /name or -name, up to a ';' that begins a comment */
int pkg_has_switch(const char *opts, const char *name);
/* whether a run copies the package file name from src, or an image from img (pkg_release's, ""
   for none), to dir: not a file that is there already because Setup runs from dir */
int pkg_copied(const char *name, const char *src, const char *img, const char *dir);

/* ---- the other rdc packages (section 10.5): which PKG_PLAT (rdc-platform-drivers, by its
   PLATDRV.SYS line) or PKG_HID (rdc-winhid, by RDCHDRV.SYS); owner its owner file's path,
   "" where there is none. Its name and the version the owner file gives, else "version
   unknown", as one line into out. PLATOWN.LST in its known form gives no version */
#define PKG_PLAT 0
#define PKG_HID  1
void pkg_other(FILE *out, int which, const char *owner);

/* ---- the memory figure (section 10.6). pkg_core_xms: the XMS RDCUCORE.BIN takes, its
   header's end (+12) less its base 0x80004000 with the 16 KB of paging tables, rounded up
   to 4 KB, as scripts/build.sh computes it: bytes, or -1. pkg_resident: the bytes INIT keeps
   resident (src/dos/rdcuinit.inc) for a line's switches, each flag a switch or else the
   settings file's value (f_noser RdcUsbDosNoSerial, f_irq RdcUsbUseInterrupts, f_win
   RdcUsbDosWin; the caller passes f_irq 1 unless the file says 0): /WIN gives res_noser,
   else, without /POLL, /IRQ or f_irq res_irq, else /NOSER res_noser, else res_def. pkg_pool: the pool in KB, /POOL:n, else the file's (have), else def, held to
   1536..6720. pkg_pool_default: def as INIT chooses it (record 0055, section 5): 3840, but
   with sound and cameras both left out 1536 with no xHCI controller and 2560 with one,
   Thunderbolt and USB4 counted as one more where served */
long pkg_core_xms(FILE *f);
unsigned pkg_resident(const char *opts, int f_noser, int f_irq, int f_win,
                      unsigned res_def, unsigned res_noser, unsigned res_irq);
#define PKG_POOL_DEF 3840UL
#define PKG_POOL_MIN 1536UL
#define PKG_POOL_MAX 6720UL
unsigned long pkg_pool(const char *opts, int have, unsigned long file, unsigned long def);
unsigned long pkg_pool_default(int nosnd, int nocam, int notb, unsigned nxhci);

#endif
