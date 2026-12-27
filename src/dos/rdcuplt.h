/* rdcuplt.h - RDCUCORE.BIN: what the units on rdc-usb-core's host contract
   reach of the DOS host (design record 0034, sections 3.1 and 3.2; question
   819, and questions 873 to 880 as built): the pool, the time base, the
   stall, the log, configuration space, the register window, the seam's
   deferred run inside a wait, the call's budget, and the work contexts, a
   stack each, on which the handles of rdc-usb-core's rdcutbt.h run.

   Written new in rdc-usb-dos; not from WINUSB. Plain C prototypes only: it
   includes neither rdcuhost.h, so that a unit of the interim seam, compiled
   with src/dos first and its own rdcucpu.h, and a unit on the contract,
   compiled with rdc-usb-core's src/include and not src/dos, include the same
   file. Every function runs inside a call into the image (32-bit, flat,
   interrupts off) and never waits unless it says so. Defined by rdcutpl.c
   (the DOS side) and rdcuctx.c (the contexts), and by a host test's own
   models of them (tests/dos-host/svcmodel.c, svcfab.c). */
#ifndef RDCUPLT_H
#define RDCUPLT_H

/* ---- the pool (record 0002, section 2) ---- */

/* The heap: zeroed, aligned to 16; 0 when the heap is full. */
void *rdcu_plt_alloc(unsigned long size);
void rdcu_plt_free(void *p);

/* Whole pages of the locked XMS block, zeroed, their physical address in
   *phys (below 4 GB), aligned to align, a power of two of at least 4096. 0
   when none is left. */
void *rdcu_plt_dma_alloc(unsigned long size, unsigned long align, unsigned long *phys);
void rdcu_plt_dma_free(void *p, unsigned long size);

/* A block a handle's controller may still master: the XMS block is kept at
   the unload, as for a controller whose halt was not proven (record 0002,
   section 4.13). */
void rdcu_plt_dma_keep(void);

/* ---- time (record 0002, sections 4.3 and 4.4) ---- */

unsigned long rdcu_plt_ms(void);        /* milliseconds, wrapping; a step of 1 ms */
unsigned long rdcu_plt_ticks(void);     /* the time base: the counter's low half, or PIT input clocks */
unsigned long rdcu_plt_khz(void);       /* its ticks a millisecond */
void rdcu_plt_stall(unsigned long us);  /* a busy wait of at least us */

/* ---- the log (record 0002, section 4.6) ---- */

/* One whole line into the buffered log, or nothing and 0; never a sink
   inside the call. */
int rdcu_plt_log(const char *line);

/* ---- configuration space: mechanism #1, offsets 00h to FFh ---- */

#define RDCU_PLT_LOC(bus, dev, fn)  ((((unsigned long)(bus) & 0xFFUL) << 8) | \
                                     (((unsigned long)(dev) & 0x1FUL) << 3) | \
                                     ((unsigned long)(fn) & 0x7UL))

/* len 1, 2 or 4 at an offset aligned to it. A read of no function is all
   ones. */
unsigned long rdcu_plt_cfg_read(unsigned long loc, unsigned long off, unsigned long len);
void rdcu_plt_cfg_write(unsigned long loc, unsigned long off, unsigned long len, unsigned long val);
unsigned long rdcu_plt_pci_last(void);  /* the last bus: the PCI BIOS's, raised by the hot plug's reach */
void rdcu_plt_pci_raise(unsigned long bus);     /* a function answered on a later bus */
unsigned long rdcu_plt_pci_bios_last(void);     /* the PCI BIOS's, whatever was raised */

/* ---- the register window (record 0002, section 4.14) ---- */

/* phys..phys+len mapped uncached in the register window, kept for the run; 0
   where it cannot be (above 4 GB, or no room left). */
volatile void *rdcu_plt_map(unsigned long phys, unsigned long len);
unsigned long rdcu_plt_rd32(volatile void *base, unsigned long off);
void rdcu_plt_wr32(volatile void *base, unsigned long off, unsigned long val);

/* len bytes of physical memory at phys into out, a byte at a time, through
   one page of the register window mapped for each page read and put back
   before the return, so that the window does not grow (design record 0034,
   section 11.5; question 960): len, or 0 where nothing was read (the range
   wraps past 4 GB, or no page of the window was had). Never waits. */
unsigned long rdcu_plt_peek(unsigned long phys, unsigned char *out, unsigned long len);

/* ---- the seam's side ---- */

/* The seam's deferred run, as an inline wait of the seam worker runs it
   (rdcuusb.c, rdcu_inline_poll): never while a deferred run is in progress,
   the timer entry's own or one a wait began, never the seam worker and never
   a handle's entry. */
void rdcu_plt_deferred(void);

/* Whether the time budget of this call into the image is spent (record
   0002, section 4.3): a wait on a work context then parks. */
int rdcu_plt_budget_spent(void);

/* A budget of its own from now, for the handles' calls after the seam
   worker's part of a timer call (record 0034, section 11.2; question 921). */
void rdcu_plt_budget_start(void);

/* ---- the connection managers' side (rdcutb.c; record 0034, sections 2,
   3.2, 4 and 11.2; questions 919 to 928), called by the seam's side ---- */

/* INIT, in the scan of PCI: the n functions found, each its location
   (RDCU_PLT_LOC's form). The host interfaces among them logged and kept. */
void rdcu_tb_scan(const unsigned long *locs, unsigned n);
/* The starts asked, from the seam worker after the controllers' start: the
   handles are made and their starts asked by the next rdcu_tb_run. */
void rdcu_tb_boot(void);
/* A start asked whose end is not yet read: the boot wait goes on for it. */
int rdcu_tb_starting(void);
/* The timer entry, after the seam worker's part and never inside it or a
   deferred run: each handle called once, in the order found. */
void rdcu_tb_run(void);

/* A stop of the controllers (record 0034, section 4.4): RDCU_TB_SUSPEND for
   an APM suspend or standby and a resume event's stop, RDCU_TB_STOP for
   Windows' start, a restart and the loader's hand-over. Asked again, it
   changes nothing that is asked already; a stop after a suspend is made. */
#define RDCU_TB_SUSPEND     1
#define RDCU_TB_STOP        2
void rdcu_tb_down(int how);
/* Every handle's suspend or stop ended (its teardown made for a stop). */
int rdcu_tb_down_done(void);
/* The start after it: a suspended handle resumed, a stopped one made anew
   with what it handed on. */
void rdcu_tb_up(void);
/* The unload: 1 where a handle is not torn down, its function's bus
   mastering then cleared and the XMS block to be kept. */
int rdcu_tb_shutdown(void);

/* A handle's state and figures, for the log and the host test: 0 where
   there is no handle i. */
struct rdcu_tb_fig {
    unsigned state;                     /* 0 none, 1 live, 2 suspended, 3 torn down */
    unsigned long owed;                 /* the asks whose end is not read, bit (kind) */
    unsigned long want;                 /* the ask to make next */
    unsigned gate, parked, down, carry; /* the power gate held, its call parked, a stop or suspend
                                           not ended, a block handed on kept */
    unsigned osc;                       /* the ASM4242's handover owed before its start (rdcuosc.c) */
    unsigned long calls, parks, passes, actions, starts;
    unsigned long bar, len;             /* BAR0 and the length mapped */
};
int rdcu_tb_figures(unsigned i, struct rdcu_tb_fig *f);

/* RDCU_FN_TBTREE's nodes (record 0034, section 7.1; questions 951 to 955):
   for each host interface served, in the order found, its host node and,
   where its connection manager answers, its view converted by
   src/common/rdcutbn.c; at most max nodes of 64 bytes written to out (out 0
   with max 0 counts them). The nodes the whole answer has; 0 where no host
   interface is served. In work context, between the handles' calls (the
   worker's answer of the interface, or the timer entry's where no worker
   runs); a handle whose call is parked is answered by its host node alone.
   Each call asks each view afresh, its block from the pool and given back. */
unsigned rdcu_tb_view(void *out, unsigned max);

/* Each action a connection manager queued (rdcutbt.h, RDCU_TBT_ACTION), for
   the hot plug: its host interface by its index in the order found. Set to
   rdcuhp.c's rdcu_hp_act (lane D4); a host test may set its own. Unset, the
   actions are logged alone. */
typedef void (*rdcu_tb_act_fn)(unsigned host, unsigned long kind, unsigned long flags, unsigned long port,
                               int map_valid, unsigned long map_rid);
extern rdcu_tb_act_fn rdcu_tb_act;
/* The location of host interface i in the order found (RDCU_PLT_LOC's
   form), or all ones where there is none. */
unsigned long rdcu_tb_host_loc(unsigned i);

/* /NOTB and /PCIHP for the scan and hot plug grant (record 0034, sections
   5 and 6). rdcu_tbo_apply sets them before the worker's first pass. */
extern int rdcu_tb_notb, rdcu_tb_pcihp;
/* /NOTBPCIE and /NOTBUSB for the software connection manager. Each
   overrides its tunnel's setting with 0 (record 0034, section 6). */
extern int rdcu_tb_notbpcie, rdcu_tb_notbusb;

/* ---- the hot plug's side (rdcuhp.c; record 0034, sections 4.4, 5 and
   11.4; questions 937 to 944), called by rdcutb.c ---- */

/* The ports granted, as rdcutbd.c's grant gives them; none, no handle. */
void rdcu_hp_ports(const unsigned long *ports, unsigned n);
/* The handle made, from rdcu_tb_run when the starts are asked. */
void rdcu_hp_boot(void);
/* Its call, once a timer call after the connection managers'. */
void rdcu_hp_turn(void);
/* A connection manager's action given as a kick (rdcu_tb_act's form). */
void rdcu_hp_act(unsigned host, unsigned long kind, unsigned long flags, unsigned long port, int map_valid,
                 unsigned long map_rid);
/* rdcu_tb_down's, rdcu_tb_down_done's and rdcu_tb_up's part. */
void rdcu_hp_down(int how);
int rdcu_hp_down_done(void);
void rdcu_hp_up(void);
/* The boot wait goes on: a kick or an event lately, or a call parked. */
int rdcu_hp_settling(void);
/* A port is granted: the worker is kept with no controller started at INIT. */
int rdcu_hp_wanted(void);
/* The unload: 1 where the handle is not destroyed (logged). */
int rdcu_hp_shutdown(void);

struct rdcu_hp_fig {
    unsigned state;                     /* 0 no port granted, 1 live, 2 suspended, 3 stopping, 4 destroyed or not made */
    unsigned down, parked, ports, told;
    unsigned long calls, parks, events, placed, started, stops, answers, gones, refused, kicks, lost, makes;
    unsigned long full;                 /* requests a full queue of the seam's refused, given again */
};
int rdcu_hp_figures(struct rdcu_hp_fig *f);

/* ---- the seam's side of the hot plug (rdcuusb.c; record 0034, section 5;
   question 939) ----

   Called by rdcuhp.c from the timer entry after the hot plug's call has
   returned, never from its stack. Each is queued for the seam worker, which
   makes rdc-usb-core's calls between its passes (UsbAddController,
   UsbStartController, UsbStopController, UsbRemoveController); 0 where the
   queue is full, nothing queued, and rdcuhp.c gives it again at its next
   turn. Each names the function's location and the generation the hot plug
   told it with; a stop or removal applies to that generation alone. */
int rdcu_hp_add(unsigned long loc, unsigned long gen, unsigned long id, unsigned long cls);
int rdcu_hp_stop(unsigned long loc, unsigned long gen);
int rdcu_hp_gone(unsigned long loc, unsigned long gen);
/* The next stop the worker has made, its disks flushed first: 1 with its
   location and generation, for RdcuPciHpStopped. */
int rdcu_hp_answer(unsigned long *loc, unsigned long *gen);
/* Every controller the hot plug gave the seam stopped and removed, its
   function left not decoding, the queue emptied (a stop of the handle);
   rdcu_hp_dropped answers 1 once the worker has made it. */
void rdcu_hp_drop(void);
int rdcu_hp_dropped(void);

/* ---- the ASM4242's handover (rdcuosc.c; record 0034, sections 4.3 and
   11.5; questions 827 and 959 to 966), called by rdcutb.c ----

   An ASMedia ASM4242 host is sent the platform's USB4 handover before its
   connection manager starts: rdc-usb-core's ACPI half (cm_osc.c, cm_oscc.c)
   over the tables found in physical memory, then, where that half does not
   recognise the firmware, its SMBIOS half (cm_oscs.c) over the board's
   SMBIOS tables, the command written through ECAM only on a match, once a
   boot for each upstream port. */

/* Whether a function's identity (vendor in bits 15:0, device in 31:16) is
   the ASM4242's host interface. */
int rdcu_osc_wanted(unsigned long id);

/* A wait of ms milliseconds on the caller's work context, which may park
   it (rdcutb.c gives RdcuSvcSleep on the handle's). */
typedef void (*rdcu_osc_sleep_fn)(void *arg, unsigned long ms);

#define RDCU_OSC_NONE       0u          /* nothing sent */
#define RDCU_OSC_ACPI       1u          /* sent by the ACPI route */
#define RDCU_OSC_SMBIOS     2u          /* sent by the SMBIOS route */

struct rdcu_osc {
    unsigned route;                     /* RDCU_OSC_* */
    unsigned long reason;               /* the ACPI half's reason (CM_OSC_*), or this host's (100h to 108h) */
    unsigned long sm_reason;            /* the SMBIOS half's (CM_OSCP_*), 100h where it did not run */
    unsigned long tier;                 /* CM_OSC_TIER_* of the firmware's recognition */
    unsigned long usp;                  /* the upstream port found, RDCU_PLT_LOC's form; all ones none */
    unsigned long data;                 /* the command's data byte */
    unsigned long reply, query;         /* the two exchanges' answers; 0 where not made */
    unsigned long profile;              /* the SMBIOS half's profile matched, its index + 1; 0 none */
};

/* The handover for the host interface at nhi (RDCU_PLT_LOC's form), run on
   the handle's work context before its start is asked; every outcome in
   *o and in the log. A second run for an upstream port written to this
   boot sends nothing. */
void rdcu_osc_run(unsigned long nhi, rdcu_osc_sleep_fn sleep, void *arg, struct rdcu_osc *o);

/* ---- the work contexts (record 0034, section 3.2; question 821) ----

   A stack of its own for each handle, from the heap, with its saved stack
   pointer and its state. rdcu_ctx_run runs fn(arg) on it, or resumes the call
   parked on it; a wait inside that call parks it (rdcu_ctx_park), and the run
   then returns RDCU_CTX_PARKED. One context runs at a time: a run asked while
   another context's call runs is refused, so that no handle's entry is made
   from inside another's. The switch is rdcuswt.asm's rdcu_switch; a fresh
   stack starts at its rdcu_ctx_start. */

struct rdcu_ctx;
typedef unsigned long (*rdcu_ctx_fn)(void *arg);

#define RDCU_CTX_DONE       0           /* fn returned; its value in *ret */
#define RDCU_CTX_PARKED     1           /* fn waits: run again at or after rdcu_ctx_not_before */
#define RDCU_CTX_REFUSED    2           /* another context runs, or no such context: nothing done */

#define RDCU_CTX_STACK_MIN  4096UL

/* A context of stack_bytes (at least RDCU_CTX_STACK_MIN, rounded up to 16),
   its stack filled for the measure of its use; 0 when the heap is full. */
struct rdcu_ctx *rdcu_ctx_new(unsigned long stack_bytes);
/* Given back; refused (0) while its call runs or is parked. */
int rdcu_ctx_free(struct rdcu_ctx *c);
/* fn(arg) on c's stack when c is idle; the parked call resumed when it is
   parked, fn and arg then not read. */
int rdcu_ctx_run(struct rdcu_ctx *c, rdcu_ctx_fn fn, void *arg, unsigned long *ret);
/* The context whose call runs now, or 0. */
struct rdcu_ctx *rdcu_ctx_current(void);
/* Parks the call that runs now, back to its run's caller; returns when a
   later run resumes it. Refused (0) off every context. */
int rdcu_ctx_park(unsigned long not_before);
int rdcu_ctx_parked(const struct rdcu_ctx *c);
unsigned long rdcu_ctx_not_before(const struct rdcu_ctx *c);

struct rdcu_ctx_stats {
    unsigned long bytes;                /* the stack's size */
    unsigned long lo;                   /* its lowest address */
    unsigned long used;                 /* the most of it written, by its fill */
    unsigned long runs, resumes, parks;
    unsigned long canary_bad;           /* times its bottom 64 bytes were found written */
};
void rdcu_ctx_stats(const struct rdcu_ctx *c, struct rdcu_ctx_stats *s);

/* rdcutsv.h's fine count: the struct here, for rdcuctx.c, which holds its function. */
struct rdcu_tsv_fine {
    unsigned long last, hi;
};
unsigned long rdcu_tsv_xchg(volatile unsigned long *p, unsigned long v);
void rdcu_tsv_fine(struct rdcu_tsv_fine *f, unsigned long ticks, unsigned long *lo, unsigned long *hi);

#endif /* RDCUPLT_H */
