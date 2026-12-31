/* rdcuhcc.h - RDCUCORE.BIN on rdc-usb-core's host contract: the host's record
   of each controller, and what the work body, the timer entry and the
   interface call of the contract build ask of src/dos/rdcuhcc.c and
   rdcusvc.c (design record 0002, section 4.47; rdc-usb-core record 0056,
   step 10).

   Written new in rdc-usb-dos. Included only by the contract build
   (RDCU_ON_CONTRACT), after rdc-usb-core's src/include/rdcuhost.h.

   Every call runs inside a call into the image: 32-bit, ring 0, flat, one
   processor, interrupts off (record 0002, section 4). */
#ifndef RDCUHCC_H
#define RDCUHCC_H

#define RDCU_HCC_MAX        16u     /* controllers served: record 0008's table, RDCU_HIDE_MAX */
#define RDCU_HCC_DEVS       64u     /* devices presented at once, all controllers */
#define RDCU_HCC_MAGIC      0x48434344UL    /* 'DCCH' */

/* a controller's state in this host (question 816) */
#define HCC_FOUND       0u      /* found and taken, not created */
#define HCC_CREATED     1u      /* RdcuCtlCreate answered RDCU_OK */
#define HCC_STARTED     2u      /* RdcuCtlStart answered RDCU_OK */
#define HCC_STOPPED     3u      /* the stop order made, the state kept for a start afresh */
#define HCC_FAILED      4u      /* a start failed: its cleanup made, not started again */
#define HCC_REFUSED     5u      /* not created: no core, a window above 4 GB, no memory */
#define HCC_STUCK       6u      /* its work entry did not answer idle within the stop's bound: halted,
                                   fenced and kept for the run, never stopped, released or freed */
#define HCC_MASK_OWED   8u      /* stopped with the handle still connected */
#define HCC_FREED       7u      /* RdcuCtlDestroy made at the unload: its handle gone */

#define HCC_NCFG        7u      /* the Command register and the six base address registers kept at a
                                   stop, written back at a start afresh where they changed (question 899) */

/* the type, as record 0008's table and RDCU_FN_HCS number it: the
   programming interface's high nibble */
#define HCC_UHCI        0u
#define HCC_OHCI        1u
#define HCC_EHCI        2u
#define HCC_XHCI        3u

struct RdcuHost {
    u32 magic;                  /* RDCU_HCC_MAGIC */
    u32 bdf;                    /* (bus << 8) | (device << 3) | function */
    u32 type;                   /* HCC_UHCI to HCC_XHCI */
    RDCU_PCI_ID id;
    u32 bar;                    /* the register window's base as read: an I/O port or a physical address */
    u32 bar_len;                /* the memory window's length; 0 for UHCI's ports */
    volatile void *regs;        /* the memory window mapped by plat_mmio; NULL for UHCI */
    u32 pci_cmd;                /* the Command register as first read (RDCU_START.PciCommand) */
    RDCU_CTL *ctl;
    u32 state;                  /* HCC_* */
    RDCU_STATUS status;         /* the last create or start's answer */
    volatile RDCU_U32 cancel;   /* the cancel word, RDCU_CANCEL_* */
    u32 lock_depth;             /* the controller lock's depth, 0 or 1 */
    u32 poll_depth, stage_depth;
    u32 timer_depth;            /* the timer lock's (design record 0037, gap T) */
    volatile u32 kick;          /* a deferred run owed (RdcuSvcKick) */
    volatile u32 wake;          /* the work entry owed (RdcuSvcWakeWork) */
    u32 defer_set, defer_due;   /* RdcuSvcDeferAt's earliest asked deadline */
#if RDCU_API_V09
    u32 in_work;                /* a call of RdcuCtlWork has yet to return */
#endif
    u32 work_last;              /* RdcuCtlWork's last answer, RDCU_WORK_* */
    u32 not_before;             /* its *not_before, when PASS_DONE or PARKED */
    u32 work_at;                /* when it was called last, ms */
    RDCU_STARTED started;
    u32 cut;                    /* cut off from memory: Bus Master Enable read back clear since its start */
    u32 pulled;                 /* the hot plug said that its function went: its place may be another's */
    u32 cut_said;               /* ... read back set: said once, tried again */
    const char *cut_why;        /* still to be cut off, and why: tried at each poll */
    u32 dead_set, dead_at;      /* a failed controller whose registers read all ones, and since when (design record 0064) */
    u32 bme_off;                /* its core's last write of the Command register had Bus Master Enable clear */
    u32 dma_kept;               /* RdcuSvcDmaKeep: the controller's memory kept for the run */
    u32 windows;                /* Windows has had it (record 0051, section 6): no poll and no work until the take-back decides it */
    u32 failed, fail_reason;    /* RdcuSvcReportFailed */
    u32 kept_xfers, kept_done;  /* RdcuSvcXferKept's notices, RdcuSvcKeptDone's */
    u32 polled_told;            /* RdcuSvcDeliveryPolled */
    u32 bios_outcome;           /* RdcuCtlBiosReturn's, RDCU_BIOS_*; 0 not called */
    u32 steps[4];               /* RdcuSvcCtlStep by step */
    u32 works, defers, interrupts, claims;
    u32 line;                   /* 3Ch as found: the line record 0004's stage 4 reads */
    u32 irq_want;               /* stage 4 admitted it to its line: started RDCU_IRQ_LINE (question 893) */
    u32 irq_mode;               /* the last start's IrqMode */
    u32 live;                   /* delivery switched on by RdcuCtlDelivery, not yet moved back */
    u32 contained;              /* host containment substitutes for source proof at a stop */
    u32 contained_logged;       /* host containment has already been logged */
    u32 start_residual;         /* failed start returned without a mask proof */
    u32 residual_logged;        /* the failed start's mask residual was logged */
    u32 mask_retry_at;          /* first failure of the current mask proof */
    u32 mask_retry_last;        /* last retry made by the controller host */
    u32 restart_owed;          /* start skipped until the stop can release */
    u32 mask_owed;              /* NONE has not proven the source masks */
    u32 pci_mask_refused;       /* UHCI LEGSUP did not accept a PIRQ mask write */
    u32 polled_seen;            /* polled_told when live was last set or cleared (question 895) */
    u32 off;                    /* left off for the run: the hand-over's list named it (question 898) */
    u32 cfg_kept;               /* cfg holds the registers read at the last stop's ask */
    u32 cfg[HCC_NCFG];
    u32 isr_calls, isr_claims;  /* the interrupt entry as the handler's, stage 4's (question 894) */
    u32 hp;                     /* PCI Express hot plug gave it (record 0002, section 4.47.4; question 1012) */
    u32 hp_gen;                 /* ... told with that generation */
    u32 vacant;                 /* a slot the hot plug's removal freed: nothing in it, taken again by an addition */
    u32 retired;                /* taken out by the hot plug and kept in its slot, its memory kept, for the run */
};

/* a device the core presented (question 817) */
#ifndef RDCU_API_V09
#define RDCU_API_V09 0
#endif

/* Facts for generic admission, published after the class walk. */
#define HCC_XFER_PENDING  0x01u
#define HCC_XFER_CLAIMED  0x02u
#define HCC_XFER_UNPROVED 0x04u
#define HCC_XFER_HUB      0x08u
#define HCC_XFER_STORAGE  0x10u
#define HCC_XFER_READY    0x20u

struct rdcu_hcc_dev {
    RDCU_DEV *dev;              /* NULL: the entry is free */
    struct RdcuHost *host;
    u32 gen;                    /* the table's count of presents when it came, for the interface's id */
#if RDCU_API_V09
    u32 xfer_state, xfer_gen;
    unsigned char xfer_other_configs;
    u32 xfer_vid, xfer_pid, xfer_max, xfer_control, xfer_queue;
#endif
};

/* the class side's binding on the contract (question 817): filled by
   rdc-usb-function-drivers' host on the contract when it is linked; until
   then NULL, and a present device is recorded and logged, bound to
   nothing. Its entries are the upcalls that host's twin takes (that
   repository's record 0008, section 18: RdcuClChAttach from present after
   the match, RdcuClChAbsent and RdcuClChAbsentDone, RdcuClAcResetBegin,
   Restore and End, RdcuClAcXferKept first, RdcuClChService on the work
   sequence and RdcuClChTick at the tick); each may be NULL */
struct rdcu_hcc_bind {
    RDCU_STATUS (*present)(RDCU_HOST *host, RDCU_DEV *dev, unsigned *taken, unsigned *uncertain);
    RDCU_U32 (*absent)(RDCU_HOST *host, RDCU_DEV *dev);
    RDCU_BOOL (*absent_done)(RDCU_HOST *host, RDCU_U32 ticket);
    RDCU_STATUS (*refunction)(RDCU_HOST *host, RDCU_DEV *dev);
    void (*reset_begin)(RDCU_DEV *dev);
    RDCU_STATUS (*reset_restore)(RDCU_DEV *dev);
    void (*reset_end)(RDCU_DEV *dev, RDCU_STATUS status);
    RDCU_BOOL (*xfer_kept)(RDCU_XFER *xfer);    /* RDCU_TRUE: the class side's transfer, claimed */
    void (*service)(void);      /* work context: the worker's pass */
    void (*tick)(void);         /* deferred context: the timer entry, after the poll path */
};
extern const struct rdcu_hcc_bind *rdcu_hcc_bind;

extern struct RdcuHost rdcu_hcc[RDCU_HCC_MAX];
#ifdef RDCU_TEST_BUILD
void rdcu_frame_reset(const struct RdcuHost *h);
void rdcu_frame_poll(void);
#endif
extern u32 rdcu_hcc_n;
extern struct rdcu_hcc_dev rdcu_hcc_devs[RDCU_HCC_DEVS];
extern u32 rdcu_hcc_handover;           /* the last stop was Windows' start's, with an offer */
extern u32 rdcu_hcc_presents;           /* every present, the table's generation */

/* rdcuos.c: the log's level on the contract (record 0002, section 4.47.3) */
extern u32 rdcu_log_level;
extern u32 rdcu_log_set;                /* 1 once RDCU_FN_SETOPT has set it */

/* rdcusvc.c */
extern u32 rdcu_svc_lock_held;          /* controller, poll and staging locks held, all controllers */
void rdcu_svc_settings(RDCU_SETTING *t);    /* the table of settings (question 815) */
u32 rdcu_hcc_dev_add(struct RdcuHost *h, RDCU_DEV *dev);  /* 1 recorded, 0 the table full */
void rdcu_hcc_dev_drop(struct RdcuHost *h, RDCU_DEV *dev);

/* rdcuusbc.c and rdcuclb.c, the class side (record 0002, section 4.47.3) */
void rdcu_cls_ctl(RDCU_HOST *host, RDCU_CTL *ctl);
void rdcu_cls_bind(void);               /* rdcuclb.c: rdcu_hcc_bind given the class binding, before the first start */
void rdcu_usb_pass(void);               /* rdcuusbc.c: one pass of the worker, the class side's service after it */
void rdcu_usb_dev_said(const struct RdcuHost *h, RDCU_DEV *dev);   /* rdcuusbc.c: a device's line of the summary */

/* rdcuhcc.c, called by rdcuusb.c's contract form */
u32 rdcu_hcc_found(void);               /* the table made from record 0008's (rdcu_hide), its count */
u32 rdcu_hcc_start_all(void);           /* create where not created, then start: EHCI, UHCI and OHCI, xHCI; started count */
void rdcu_hcc_poll(u32 i, u32 now);      /* the poll path of one started controller (question 814) */
u32 rdcu_hcc_pass(void);                /* one pass of the work entries, in turn (question 813); 1 owed again at once */
void rdcu_hcc_cancel(u32 reason);       /* each started controller's cancel word set */
int rdcu_api_xfer_storage(u32 id, RDCU_DEV *dev);    /* rdcuapid.c: registered storage ownership */
void rdcu_hcc_xfer_stop(void);                     /* revoke on stop request or fence */
u32 rdcu_hcc_stop_all(u32 gone, u32 restart);        /* the stop order, xHCI, UHCI and OHCI, EHCI; count not proven halted */
void rdcu_hcc_unload(void);
u32 rdcu_hcc_bios_all(void);            /* RdcuCtlBiosReturn of each released controller; count refused or failed */
void rdcu_hcc_destroy_all(void);        /* RdcuCtlDestroy where nothing is kept */
u32 rdcu_hcc_started(void);             /* controllers started now */
#if RDCU_API_V09
extern u32 rdcu_xfer_emb_pinned;        /* unload must retain the generic DMA storage */
#endif
u32 rdcu_hcc_kept(void);                /* controllers whose memory is kept */
u32 rdcu_hcc_signalled(void);           /* a kick, a wake or a deferred deadline owed */
u32 rdcu_hcc_irq_live(void);
u32 rdcu_hcc_mask_pending(void);
#define MASK_RETRY_MS     55u   /* about one BIOS tick */
#define MASK_RETRY_LIMIT 2000u  /* the post-stop retry interval of record 0004 */
void rdcu_hcc_retry_masks(void);
void rdcu_hcc_retry_mask(u32 i, u32 final);
void rdcu_hcc_contain_mask(u32 i);
u32 rdcu_hcc_start_pending(void);
u32 rdcu_hcc_parked(void);              /* a started controller's work sequence parked between its calls */

/* the stop's bound and the start afresh (record 0002, section 4.15; questions 896,
   897 and 899) */
extern u32 rdcu_hcc_fenced;             /* the bound passed: every controller fenced; a start gives up */
u32 rdcu_hcc_there(const struct RdcuHost *h);   /* 1: its place in configuration space still answers as it */
void rdcu_hcc_cut_owed(u32 ms);
u32 rdcu_hcc_fence(void);               /* bus mastering off, the started ones' cancel word; count fenced */
void rdcu_hcc_cfg_save(void);           /* each started controller's registers, at a stop's ask */

/* stage 4 (record 0004, section 14) on RdcuCtlDelivery (questions 893 to 895), a
   controller by its index in rdcu_hcc */
void rdcu_hcc_irq_plan(const u32 *adm, u32 nadm);  /* the controllers stage 4 admitted */
u32 rdcu_hcc_irq_running(u32 i);
u32 rdcu_hcc_any_polled(void);
u32 rdcu_hcc_irq_isr(u32 i);            /* RdcuCtlInterrupt as the handler's: 1 claimed */
int rdcu_hcc_irq_on(u32 i);             /* RdcuCtlDelivery to the start's IrqMode: 0 switched on */
int rdcu_hcc_irq_off(u32 i);            /* RdcuCtlDelivery to RDCU_IRQ_NONE: 0 moved */
int rdcu_hcc_irq_watch(u32 i);          /* 1 where the core moved it to polling itself */

/* the loader's hand-over block (record 0017, section 10.5; question 898) */
void rdcu_hcc_leave_off(struct RdcuHost *h, const char *why);  /* not started again, bus mastering off */
/* the link to the Windows 9x boot VxD (record 0051, sections 5.1 and 6), in work context */
void rdcu_hcc_stop_but(const u32 *keep, u32 n);    /* the stop order of every controller but the n kept */
void rdcu_hcc_stop_index(u32 i);                   /* the stop of the one at i */
void rdcu_hcc_abandon(u32 i, const char *why);     /* left off as it runs: its devices gone, no register of it touched */
u32 rdcu_hcc_hand_take(const u16 *in, u32 n);       /* each one listed left off; count left now */
u32 rdcu_hcc_hand_list(struct rdcu_hand_hc *hcs, u32 max);  /* every controller this image made */

/* PCI Express hot plug's controllers (design record 0034, sections 5 and 11.4;
   record 0002, section 4.47.4; question 1012), in work context */
struct RdcuHost *rdcu_hcc_add(u32 bdf, u32 gen);    /* taken into the table and started; NULL the table full */
struct RdcuHost *rdcu_hcc_hp_find(u32 bdf, u32 gen);    /* the hot plug's at bdf told with gen; any for gen 0 */
u32 rdcu_hcc_take_out(struct RdcuHost *h, u32 gone);    /* stopped and freed; 1 kept in its slot, its memory kept */
void rdcu_hcc_cfg_save_one(struct RdcuHost *h);     /* its registers, as rdcu_hcc_cfg_save */

#endif
