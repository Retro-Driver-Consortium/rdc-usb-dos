/* rdcunvg.h - RDCUCORE.BIN: the NVMe glue's state, shared by the block glue
   (src/nvme/rdcunvb.c) and the DOS host (src/dos/rdcunvd.c) (design record
   0052, sections 3, 4 and 8 to 11; questions 1318 to 1325).

   Written new in rdc-usb-dos from the record; not from rdc-nvmewin or WINUSB.
   A controller served is one struct rdcu_nvc, its namespaces one struct
   rdcu_nvd each, a struct blkdev of kind DK_NVME. The host owns the
   controller's work stack, its pool pages and its stops; the glue owns the
   disks' blkops. Included after rdcublk.h: rdcunvh.h defines Windows names
   (VOID, IN, OUT, TRUE, FALSE, ULONG and the rest) that nothing before it
   may define.

   Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
#ifndef RDCUNVG_H
#define RDCUNVG_H

#include "rdcublk.h"
#include "rdcunvh.h"

#define RDCU_NV_MAXCTL      2u          /* controllers served (question 1321 (a)) */
#define RDCU_NV_PAGES       6u          /* ASQ, ACQ, I/O SQ, I/O CQ, PRP list, Identify: 4 KB each */
#define RDCU_NV_PAGE_BYTES  0x1000UL
#define RDCU_NV_BOUNCE_BYTES 0x10000UL  /* section 8: every transfer goes through it */
#define RDCU_NV_STACK_BYTES 8192UL      /* the work stack (section 9); its use is measured by its fill */

/* who holds the controller's queues and bounce buffer (section 9) */
#define RDCU_NV_OWN_NONE    0u
#define RDCU_NV_OWN_STACK   1u          /* its work stack: a start, a reset, a stop */
#define RDCU_NV_OWN_REQ     2u          /* a request from DOS, in the request slot */

/* the controller's state */
#define RDCU_NV_FREE        0u          /* no controller in this slot */
#define RDCU_NV_PLACED      1u          /* given by the hot plug; its start owed */
#define RDCU_NV_STARTING    2u          /* its start on its stack */
#define RDCU_NV_LIVE        3u          /* started: its disks served */
#define RDCU_NV_STOPPED     4u          /* its stop has an outcome; restarted at the start after a suspend */
#define RDCU_NV_DEAD        5u          /* left: not started, removed or gone; its slot given back once its
                                           disks are out */

/* the jobs its stack makes, in this order of priority */
#define RDCU_NV_J_STOP      1u          /* section 11 */
#define RDCU_NV_J_RETIRE    2u          /* section 10: the disks taken away as removed, the controller disabled */
#define RDCU_NV_J_RESET     4u          /* section 10: one reset */
#define RDCU_NV_J_START     8u

struct rdcu_nvc;

struct rdcu_nvd {                       /* a namespace served: one disk of the block layer */
    struct blkdev d;
    struct rdcu_nvc *c;
    u32 nsid;
    u8 used;                            /* made from the namespace: registered or to be */
    u8 reg;                             /* blk_register made (by the worker) */
    u8 out;                             /* to be taken out of the block layer (by the worker) */
    u8 dirty;                           /* written since its last good flush: the drive may still hold it */
};

struct rdcu_nvc {
    u32 state;                          /* RDCU_NV_* */
    u32 loc, gen, port, id;             /* the hot plug's placement: RDCU_PLT_LOC's form, its generation */
    struct rdcunv_ctl *core;            /* rdcunv_ctl_size() bytes from the heap */
    volatile void *bar;                 /* BAR0 mapped */
    u32 bar_pa, barlen;                 /* BAR0's address, what is mapped of it */
    u32 fid, fcls;                      /* the function's identity and class as its first start read them */
    struct rdcunv_mem mem;              /* the pool pages given to the core */
    void *pages, *bnc;                  /* the blocks taken from the pool, 0 none */
    u32 kept;                           /* pages and the XMS block kept for the run: no proof (section 8) */
    struct rdcu_ctx *ctx;               /* its work stack */
    u32 abandoned;                      /* the stack parked past a stop's bound: never resumed */
    u32 jobs;                           /* RDCU_NV_J_* asked */
    u32 owner;                          /* RDCU_NV_OWN_* */
    u32 closed;                         /* admission closed: no new request */
    u32 reset_rc;                       /* the last reset's result, RDCUNV_* */
    u32 how;                            /* the stop asked: RDCU_TB_SUSPEND or RDCU_TB_STOP; 0 a safe removal */
    u32 stop_t0, stop_bound;            /* the stop's bound, ms (section 11) */
    u32 outcome;                        /* RDCUNV_OUT_*, valid where has_outcome */
    u32 has_outcome;
    u32 hp_stop;                        /* the hot plug's stop asked: an answer owed for gen */
    u32 gone;                           /* the hot plug's GONE, or all ones: nothing more written */
    u32 other;                          /* another function seen at its place, or none readable: read as all
                                           ones from then */
    u32 unread;                         /* taken as gone only because its configuration space did not read: a
                                           direct fence still made where it reads again as the one placed */
    u32 bar_at;                         /* BAR0 whole, its type bits too, as its placement found it */
    u32 writing;                        /* a write in flight on the request slot */
    u32 ident;                          /* the drive's identity, from a disk of it registered; 0 none yet */
    u32 nd;                             /* disks made */
    struct rdcu_nvd disk[RDCUNV_MAXNS];
    u32 up_wait;                        /* the start after a suspend owed once the connection managers' resume has ended */
    u32 starts, resets, stops, parks;   /* the figures, for the log */
};

extern struct rdcu_nvc rdcu_nvc[RDCU_NV_MAXCTL];
/* the survey's function probes in its one call (rdcunvd.c); a host test may lower it */
extern unsigned long rdcu_nv_survey_reads;

/* ---- the block glue (rdcunvb.c), called by the host ---- */

/* The disks of a controller just started, from the core's namespaces: each
   served one a struct blkdev (kind DK_NVME, removable, its key, maxxfer and
   write protection), none registered yet. The count made; 0 where none is
   served or the transfer limit leaves the controller not served. */
u32 rdcu_nvb_make(struct rdcu_nvc *c);
/* After a reset: each disk's write protection as the core reads it now. */
/* After a reset the core reports as the same: a disk for each namespace
   served anew, the disks of those no longer served taken away. */
void rdcu_nvb_resync(struct rdcu_nvc *c);
/* Each disk of c taken away: not present at once, its block layer exit owed
   to the worker (rdcu_nvd.out). */
void rdcu_nvb_away(struct rdcu_nvc *c, const char *why);

/* ---- a drive whose data are not safe (record 0052, section 10) ----

   One mark for each drive: a write that failed, a command past its time-out,
   a reset, a flush that failed or was not confirmed, a stop that did not end
   clean, a departure with no stop. While it is set no write goes to the drive,
   a flush answers an error and no stop of it is clean. It is cleared only by
   a start of the drive after it was taken away, or by the PC's restart.

   Where data may have been lost with it (something written since the last good
   flush, or Windows' driver said so) and no safe removal was refused for it
   meanwhile, that start leaves one refusal owed: the next safe removal is
   answered "data not written", nothing stopped, and the one after it goes on. */
void rdcu_nvb_served(struct rdcu_nvc *c);       /* a disk of c registered: its identity taken */
void rdcu_nvb_unsafe(struct rdcu_nvc *c);
int rdcu_nvb_is_unsafe(const struct rdcu_nvc *c);
unsigned long rdcu_nvb_unsafe_gone(void);       /* marked drives with no disk here: a flush of all counts them */
void rdcu_nvb_taken(u32 loc, u32 gen);          /* told taken away */
void rdcu_nvb_lost(struct rdcu_nvc *c);         /* a marked drive's data may be lost, whatever is known here */
int rdcu_nvb_owed(const struct rdcu_nvc *c);    /* 1: its next safe removal is refused once */
void rdcu_nvb_told(struct rdcu_nvc *c);         /* a safe removal of it has been refused */
void rdcu_nvb_forget(void);                     /* INIT: none marked */

/* ---- the host (rdcunvd.c), called by the block glue from the request slot ---- */

/* 1 where the caller was already told that the request failed: no further
   command of it is made (the forwarder's request given up) */
int rdcu_nv_given_up(void);

/* The controller's queues and bounce buffer taken for a request: 1 taken,
   0 refused (admission closed, the controller not live, not on the request
   slot). A request finding its stack at work waits, parked, for its
   outcome first. */
int rdcu_nv_own(struct rdcu_nvc *c);
void rdcu_nv_release(struct rdcu_nvc *c);
/* A command of the request timed out or the controller is fatal: ownership
   given up, the stack's reset (or, within 60 s of the last hang, the
   disks' removal) asked and its outcome waited for, parked. 1 where the
   controller was reset and is the same; 0 where its disks went. */
int rdcu_nv_hung(struct rdcu_nvc *c);
/* A register read all ones on the request slot: the controller gone. */
void rdcu_nv_lost(struct rdcu_nvc *c);

/* The BIOS data area's count of hard disks (40:75h), read by the survey;
   a host test sets its own. */
extern u32 (*rdcu_nv_bda)(void);

#endif /* RDCUNVG_H */
