/*
 * rdcufmt.h - the DOS tool's text of the interface's answers: the status, the
 * controllers, the input devices, a tree node's line, the disks and the drive
 * letters, with the reading of an answer's count and the guard of a safe removal
 * (design record 0012, sections 4 to 6). From WINUSB 1.2's src/tools/winfmt.h
 * (commit 931b07f), its lines placed by scripts/arrival/dos-ranges.json.
 */
#ifndef RDCUFMT_H
#define RDCUFMT_H

#include <stddef.h>
#include "rdcuapi.h"

struct sbuf {
    char *p;
    unsigned left;
    unsigned len;
    void (*sink)(void *ctx, const char *p, size_t n);
};

void sb_init(struct sbuf *s, char *buf, unsigned size);
void sb_printf(struct sbuf *s, const char *fmt, ...);

const char *win_speed(unsigned char s);
const char *win_hctype(unsigned char t);
const char *win_driver(unsigned char d);
const char *win_class(unsigned char cls, unsigned char sub, unsigned char proto);
const char *win_portstate(unsigned long st);

void win_node_line(struct sbuf *s, const struct rdcu_usbnode *n);
void win_disks(struct sbuf *s, const struct rdcu_diskinfo *d, int n, int firstdrive);

/* the tool's arrays, as WINUSB caps them at 24 (its wininfo.c 147-148) */
#define TOOL_MAXDISKS   24
#define TOOL_MAXUNITS   24

/* what win_count found in an answer, bits of *note */
#define CNT_PASTBUF     1       /* retlen past the bytes the call may have written */
#define CNT_PASTMAX     2       /* more elements than the tool's array */
#define CNT_PART        4       /* not a whole number of elements */

/* The elements of size sz an answer of retlen bytes holds, in a buffer of buflen,
   at most max; how it was bounded in *note (record 0012, section 5) */
int win_count(unsigned long retlen, unsigned long buflen, unsigned sz, int max, int *note);
/* the count's note in words, appended to s; nothing for 0 */
void win_note(struct sbuf *s, const char *what, int note);

/* RDCU_FN_UNITS' retlen: the byte count in its low word, the first drive in its
   high word (record 0007, section 3.4) */
#define UNITS_BYTES(r)  ((r) & 0xFFFFUL)
#define UNITS_FIRST(r)  ((int)(((r) >> 16) & 0xFFU))

/* the drive letters, from the first drive (WINUSB's show_units) */
void win_units(struct sbuf *s, const struct rdcu_unit *u, int n, int firstdrive);

/* the driver's state in words (the public block's and rdcu_info's) */
const char *win_state(unsigned char st);
/* the status: the driver, the interface, the commits, the state, the switches,
   the counts, from an answer of len bytes (struct rdcu_info's known part) */
void win_info(struct sbuf *s, const struct rdcu_info *in, unsigned len);
/* a controller's state in words (RDCU_HC_) */
const char *win_hcstate(unsigned char st);
/* which switch or driver leaves it (RDCU_HCW_), NULL where none is named */
const char *win_hcwhy(unsigned char type, unsigned char why);
/* the controllers, one line each */
void win_hcs(struct sbuf *s, const struct rdcu_hc *h, int n);
/* the BIOS disks this driver serves, and the DOS drives mounted from each where
   known; len the answer's bytes */
void win_biosmap(struct sbuf *s, const struct rdcu_biosmap *m, unsigned len, unsigned version);
/* the input devices; len the answer's bytes */
void win_input(struct sbuf *s, const struct rdcu_input *in, unsigned len);
/* RDCU_FN_TBTREE's n nodes (design record 0034, section 7.1): each host
   interface, its routers, adapters, tunnels and devices; a lane that is not up
   only where verbose is set (WINUSB's show_tbt) */
void win_tbt(struct sbuf *s, const struct rdcu_tbnode *nd, int n, int verbose);

/* The guard of a safe removal (record 0012, section 6, question 190): may the
   USB device dev be stopped, given the drive DOS started from (boot, 0 for A:, -1
   where INT 21h 3305h failed), this driver's disks, and RDCU_FN_BIOSMAP's answer
   (bm NULL where the call failed; bmlen its bytes; version the interface's version word)? */
#define GUARD_PASS      0       /* nothing ties the device to the boot drive */
#define GUARD_BOOT      1       /* the device holds the drive DOS started from */
#define GUARD_NOBOOT    2       /* the boot drive is not known (3305h failed) */
#define GUARD_NOMAP     3       /* the served BIOS disks are not known (RDCU_FN_BIOSMAP failed) */
#define GUARD_MAYBE     4       /* a served BIOS disk, and the drives mounted from them not known */
int win_guard(int boot, const struct rdcu_diskinfo *dk, int ndk, const struct rdcu_biosmap *bm,
              unsigned bmlen, unsigned version, unsigned dev);
/* the guard's refusal in words */
const char *win_guard_text(int g);
const char *win_eject_why(unsigned why);

/* the disk of this driver that has drive letter (0 for A:), or -1 */
int win_disk_of_letter(const struct rdcu_diskinfo *dk, int ndk, int letter);

#endif
