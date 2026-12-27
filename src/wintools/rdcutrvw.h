/*
 * rdcutrvw.h - the USB Tree's views over the driver, with no Windows and no DOS call in
 * them (design record 0043, section 4): the tree asked again and compared, the disks and
 * their partitions, the driver's entry, a device's details with its descriptors, the log,
 * safe removal's steps and the report's body. Shared by the three USB Trees, RDCUTR16.EXE
 * (Windows 3.x), RDCUTR12.EXE (Windows 1.0x and 2.x) and RDCUTRFS.EXE (DOS, full screen),
 * and by their host test; each program gives the port below: how the driver is called,
 * where its answers land and how a real-mode interrupt is made.
 */
#ifndef RDCUTRVW_H
#define RDCUTRVW_H

#include "rdcutrls.h"

/* a call of the driver's programming interface (record 0007, section 3.3): its status, the
   answer's length in *retlen where retlen is not NULL, the answer at tv.data */
typedef int (*tv_call_fn)(unsigned fn, unsigned long a0, unsigned long a1, unsigned long a2, unsigned long *retlen);

struct tv_port {
    tv_call_fn call;                    /* the driver's call, RDCU_E_BUSY already tried again */
    unsigned char TL_FAR *data;         /* the answer's bytes */
    unsigned datalen;                   /* how many the driver may write there */
    tl_intr_fn intr;                    /* a real-mode interrupt (safe removal's steps) */
    const unsigned char TL_FAR *pb;     /* the driver's public block (record 0007, section 3.2) */
    int have_usb;                       /* the driver answered with this program's major version */
    int away;                           /* Windows has the controllers, or the driver stands aside */
    int enhanced;                       /* set by tv_see: Windows' own driver serves the tree */
};
extern struct tv_port tv;

/* the disks and units of the last tv_load_disks */
extern struct rdcu_diskinfo tv_dk[TOOL_MAXDISKS];
extern int tv_ndk;

/* after the port is filled: where Windows has the controllers and its driver serves the
   tree (386 enhanced mode, record 0010, section 24), away is cleared and enhanced set */
void tv_see(void);
/* the tree asked again into nodes (record 0024, E3 and E5): 1 where anything changed */
int tv_fetch(void);
/* the tree's refusal or its bounded count, in words */
void tv_tree_said(struct sbuf *s);
/* the disks and the units, each count bounded and said where s is not NULL */
int tv_load_disks(struct sbuf *s);
/* the disks of USB device usbdev with their partitions, every disk where it is 0; how many */
int tv_disks_of(struct sbuf *s, unsigned usbdev);
void tv_show_disks(struct sbuf *s);
/* the driver, its controllers, the BIOS disks it serves, the input devices and the
   Thunderbolt and USB4 view (record 0024, E10) */
void tv_show_driver(struct sbuf *s);
/* a device's details, its disks where it can be stopped, and its descriptors */
void tv_detail_dev(struct sbuf *s, const struct rdcu_usbnode TL_FAR *n);
/* the details of list entry i (tl_fill's), or of nothing where i is out of the list */
void tv_details(struct sbuf *s, int i);
/* the mouse speed can be set: interface 0.4 or later (record 0007, section 13) */
int tv_has_setopt(void);

struct tv_speed {
    int opening, current;
};

int tv_speed_open(struct tv_speed *speed);
/* A scroll reports -1 on refusal, 0 for no change and 1 on a successful write. */
int tv_speed_scroll(struct tv_speed *speed, int pct);
int tv_speed_default(struct tv_speed *speed);
int tv_speed_close(struct tv_speed *speed, int accept);

int tv_auto_available(void);
/* Apply the checkbox state and return whether a timer is running. */
int tv_auto_set(int active, int checked, int (*start)(unsigned ms), void (*stop)(void));
/* Save the selection before fetching, since a fetch replaces the nodes. A tick
   requests a redraw only when the tree's answer changes. */
int tv_auto_tick(int active, int confirming, void (*before_fetch)(void));
/* the log's tail into out (size bytes): RDCU_E_OK and the text's length in *len, or the
   driver's refusal with its words in out */
int tv_log(char *out, unsigned size, unsigned *len);
/* safe removal of device dev, after the program's own question (record 0024, E6): the
   answer in words into msg; 1 where it can be removed, 0 where refused,
   -1 where the disk or unit list could not be read */
int tv_eject(unsigned dev, char *msg, unsigned size);
/* the report's body into f, text (size bytes) its working buffer: the heading, the driver's
   entry, the tree's lines, the disks, every controller's and device's details and the
   log; then tl_report_end's last word */
const char *tv_report(FILE *f, char *text, unsigned size);

#endif
