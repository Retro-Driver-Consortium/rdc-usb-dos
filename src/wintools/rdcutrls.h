/*
 * rdcutrls.h - the USB Tree's list and its texts, with no Windows call in them (design
 * record 0024, section 2): which nodes are listed, each entry's label and colour, the
 * tree's lines, the change check of the automatic refresh, the details of a controller,
 * a port and a device, the descriptors, the answers of safe removal in words, the
 * report's columns and the log's tail. Shared by RDCUTR16.EXE and its host test; 16-bit
 * large model in the program, 32-bit on the build host.
 */
#ifndef RDCUTRLS_H
#define RDCUTRLS_H

#include <stdio.h>
#include "rdcufmt.h"
#include "rdcufs.h"
#include "rdcudesc.h"

/* the node arrays live in far segments of their own in the 16-bit program, as WINUSB
   keeps them; flat on the build host */
#if defined(M_I86) || defined(_M_I86)
#define TL_FAR __far
#else
#define TL_FAR
#endif

#define MAXNODES    128
#define MAXVIS      (MAXNODES + 2)
#define IND         14          /* tree indent per level, pixels */
#define V_DISKS     (-1)        /* list entry "Disks and partitions" */
#define V_DRIVER    (-2)        /* list entry "The driver and its controllers" (record 0024, E10) */

/* RGB as windows.h gives it, for the host test */
#ifndef RGB
#define RGB(r, g, b) ((unsigned long)(((unsigned char)(r) | ((unsigned)((unsigned char)(g)) << 8)) | \
                     (((unsigned long)(unsigned char)(b)) << 16)))
#endif

extern struct rdcu_usbnode TL_FAR nodes[MAXNODES];
extern int nnodes;
extern int vis[MAXVIS];             /* list item -> node index (V_DISKS, V_DRIVER) */
extern unsigned vlines[MAXVIS];     /* tree line bits per list item */
extern int nvis;

void node_label(char *out, unsigned size, const struct rdcu_usbnode TL_FAR *n);
unsigned long node_color(const struct rdcu_usbnode TL_FAR *n);
int vis_depth(int i);
unsigned long vis_key(int i);
int listed(const struct rdcu_usbnode TL_FAR *n);
void build_lines(void);

/* the list's entries from the nodes: the driver's entry, the disks' (where disks is
   set), then every node listed; away: the driver's entry alone */
void tl_fill(int disks, int away);

/* 1 where the nodes differ from those of the last call, and the last call's copy made
   the nodes' (record 0024, E5) */
int tl_changed(void);
/* the copy forgotten, so that the next tl_changed() answers 1 */
void tl_forget(void);
/* n bytes that stay where they are for the program's life, or NULL; each program gives
   it: RDCUTR16.EXE from fixed global memory, not from the C library's heap, whose
   segments move in real mode (record 0024, E12); the host test from malloc */
void TL_FAR *tl_alloc(unsigned long n);

void tl_detail_hc(struct sbuf *s, const struct rdcu_usbnode TL_FAR *n);
void tl_detail_port(struct sbuf *s, const struct rdcu_usbnode TL_FAR *n);
void tl_detail_dev(struct sbuf *s, const struct rdcu_usbnode TL_FAR *n);
/* a storage device that can be stopped: storage, not yet stopped */
int tl_ejectable(const struct rdcu_usbnode TL_FAR *n);

/* RDCU_FN_USBDESC's answer of total bytes, decoded into s from its end on, the text
   ended with the decoders' cut mark where s is full (record 0024, E4) */
void tl_descriptors(struct sbuf *s, const unsigned char TL_FAR *blob, unsigned long total);

/* the log's text (len bytes) into out (size bytes): the tail that fits, CR taken out,
   LF made CR LF; the text's length */
unsigned tl_log(char *out, unsigned size, const unsigned char TL_FAR *d, unsigned long len);

/* a text into the report, "label:<tab>value" with the values in one column
   (WINUSB 1.4-pre's put_text) */
void tl_put_text(FILE *f, const char *t);

/* safe removal's outcome in words (record 0024, E6): what the eject answered, rc;
   dev the device; gone 1 where the device asked for is still one of the driver's disks'
   (an RDCU_E_NODEV then means it went before it was stopped); into out (size bytes).
   1 where the device can be removed */
#define TL_EJ_GUARD     0x100   /* | a GUARD_ value: refused by the guard, nothing sent */
#define TL_EJ_NOFLUSH   0x200   /* | 1 the disk reset, | 2 the cache's commit not made: nothing sent */
#define TL_EJ_WHY       0x1000  /* times an RDCU_EJECT_ value, over RDCU_E_DENIED */
int tl_eject_text(char *out, unsigned size, int rc, unsigned dev, int gone);

/* before RDCU_FN_USBEJECT: 0 where DOS's disk reset and the cache's commit were both made
   (each a real-mode interrupt that DPMI may fail to make), else TL_EJ_NOFLUSH with the one
   or both that were not, and the device is not stopped (record 0024, E6) */
int tl_flush_step(int reset_made, int commit_made);

/* the report's last word: saved only where no write failed and the file was closed */
const char *tl_report_said(int write_failed, int close_failed);

/* the program's paths, with the real-mode interrupt and the driver's call passed in so that
   the host test makes them fail: intr makes interrupt n with AX, BX and DX and answers 1
   where it was made (DPMI may fail to), DX after it in *dxout; eject is RDCU_FN_USBEJECT */
typedef int (*tl_intr_fn)(int n, unsigned ax, unsigned bx, unsigned dx, unsigned *dxout);
typedef int (*tl_eject_fn)(unsigned dev);
/* the drive DOS started from (0 for A:) by INT 21h 3305h; -1 where it gives none or the
   interrupt is not made, so that the guard refuses */
int tl_boot_drive(tl_intr_fn intr);
/* DOS's disk reset (INT 21h 0Dh), then the cache's commit (INT 2Fh 4A10h, BX 1), then the
   driver's stop, only where both were made: the stop's answer, or TL_EJ_NOFLUSH | which */
int tl_eject_seq(tl_intr_fn intr, tl_eject_fn eject, unsigned dev);
/* the report's file checked for a failed write, closed, and the last word */
const char *tl_report_end(FILE *f);

#endif
