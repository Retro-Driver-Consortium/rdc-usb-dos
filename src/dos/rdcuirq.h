/* rdcuirq.h - RDCUCORE.BIN: which controller's interrupt line could be used
   (rdcuirq.c; design record 0004, sections 5.2 and 9, stage 1).

   Written new in rdc-usb-dos; not from WINUSB. Included by the image's files
   and by the build host's model of the PCI configuration ports, the PICs and
   the edge/level registers (tests/dos-host/irqmodel.c); u8, u16 and u32 come
   from the includer. */
#ifndef RDCUIRQ_H
#define RDCUIRQ_H

/* what the table asks of its host: ports, and the real-mode vectors as found */
struct rdcu_irq_ops {
    u32 (*in8)(u32 port);
    u32 (*in32)(u32 port);
    void (*out8)(u32 port, u32 v);
    void (*out16)(u32 port, u32 v);
    void (*out32)(u32 port, u32 v);
    u32 (*vector)(u32 n);               /* vector n, segment in the high word; 0 when it is null */
};

/* why a controller's line is not used; 0 when it could be */
#define RDCU_IRQ_USED       0u
#define RDCU_IRQ_SWITCH     1u          /* the switch for polling only */
#define RDCU_IRQ_NOPIN      2u          /* the function has no interrupt pin (3Dh is 0) */
#define RDCU_IRQ_NOLINE     3u          /* 3Ch names no usable line */
#define RDCU_IRQ_NOELCR     4u          /* the edge/level registers do not read as such registers */
#define RDCU_IRQ_EDGE       5u          /* the line is edge triggered */
#define RDCU_IRQ_MSI        6u          /* MSI or MSI-X is enabled in the function */
#define RDCU_IRQ_SHARED     7u          /* shared line and the controller does not keep INTx disable */
#define RDCU_IRQ_IDE        8u          /* line 14 or 15 */
#define RDCU_IRQ_INUSE      9u          /* the line was unmasked in the PIC as found: somebody uses it */
#define RDCU_IRQ_NOVECTOR   10u         /* the line's vector is null */
#define RDCU_IRQ_DISABLED   11u        /* INTx was already disabled on the shared line */
#define RDCU_IRQ_SHMASKED   12u        /* shared line masked as found: the other function has no handler */
#define RDCU_IRQ_NWHY       13u

#define RDCU_IRQ_MAXHC      8u

struct rdcu_irq_hc {
    u8 bus, dev, fn, type;              /* type: the programming interface, 00h UHCI to 30h xHCI */
    u8 pin, line;                       /* 3Dh and 3Ch */
    u8 why;                             /* RDCU_IRQ_ */
    u8 keeps_intx;                      /* command bit 10 read back set after it was written */
    u8 msi;                             /* bit 0: MSI enabled; bit 1: MSI-X enabled */
    u8 masked;                          /* the line's bit in the PIC's mask as found */
    u8 level;                           /* the line's bit in the edge/level registers */
    u8 ours;                            /* other controllers of this driver on the line */
    u16 command;                        /* the command register as found, and as left */
    u16 sharer;                         /* the first foreign function on the line: bus, device, function */
    u32 vector;                         /* the line's vector as found */
};

struct rdcu_irq_table {
    u32 nhc;                            /* controllers in hc[] */
    u32 more;                           /* controllers found beyond RDCU_IRQ_MAXHC, not listed */
    u32 elcr;                           /* ports 4D0h and 4D1h, as read */
    u32 elcr_ok;                        /* they read as the registers must: lines 0, 1, 2, 8 and 13 edge */
    u32 imr;                            /* ports 21h and A1h, as read */
    u32 all;                            /* every controller listed could use its line: the one mode for all */
    struct rdcu_irq_hc hc[RDCU_IRQ_MAXHC];
};

/* The table, from configuration space, the PICs and the edge/level
   registers. last_bus: the last PCI bus to read. poll_only: the switch.
   leave: RdcUsbDisableControllers' bits, the controller types left alone.
   The only writes are to each listed controller's command register, 16 bits
   wide, bit 10 set and then the register as found again; the configuration
   address register is put back after every access. Interrupts must be off. */
void rdcu_irq_scan(const struct rdcu_irq_ops *ops, struct rdcu_irq_table *t, u32 last_bus, u32 poll_only, u32 leave);

const char *rdcu_irq_why(u32 why);

/* The switches that leave a controller type to the BIOS, WINUSB's /NOXHCI,
   /NOEHCI, /NOOHCI and /NOUHCI with its bits of the options (its
   inc/winapi.h 116-119; the shell's equates in rdcudos.asm; design record
   0002, section 4.27). rdcu_hc_leave turns them into rdc-usb-core's
   RdcUsbDisableControllers: bit 0 UHCI, 1 OHCI, 2 EHCI, 3 xHCI, as its
   usbdisc.c reads them and as rdcu_irq_scan takes leave. rdcu_hc_left: 1
   when the type (the programming interface, 00h to 30h) is in leave.
   rdcu_hc_switch: the switch that leaves the type, for the log. */
#define OPT_NOXHCI      0x00040000UL
#define OPT_NOEHCI      0x00080000UL
#define OPT_NOOHCI      0x00100000UL
#define OPT_NOUHCI      0x00200000UL
#define OPT_NOROUTE     0x00400000UL
u32 rdcu_hc_leave(u32 opts);
u32 rdcu_hc_left(u32 leave, u32 type);
const char *rdcu_hc_switch(u32 type);

/* The interrupt stub's decisions (record 0004, section 5.4), in C for the
   model and for the stages that build the stub.

   rdcu_irq_owned: a function is asserting its line only when its interrupt
   status bit (status register bit 3) is set and INTx disable (command
   register bit 10) is clear: the status bit stays set while a function this
   driver has quieted still has its cause pending, and must not be taken for
   an assertion then.

   rdcu_irq_spurious: 0 a real interrupt; 1 a spurious one on line 7 (its
   in-service bit clear: no end of interrupt at all); 2 a spurious one on
   line 15 (the second PIC's in-service bit 7 clear: the end of interrupt to
   the first PIC only, for the cascade). isr1 and isr2 are the two PICs'
   in-service registers. */
u32 rdcu_irq_owned(u32 command, u32 status);
u32 rdcu_irq_spurious(u32 line, u32 isr1, u32 isr2);

/* ---- Stage 4: a controller's interrupt on an admitted line (record 0004,
   sections 5.3 to 5.10, as section 14 fits them to rdc-usb-core's switch of
   its record 0052) ----

   The block the shell's stub (rdcuirqs.inc) and the image share, in the
   shell's resident part, reached by the image at its linear address. Every
   field is written with interrupts off, by the stub inside an interrupt or by
   the image inside a call into it; on this host the two never run at once.
   The offsets are rdcuirqs.inc's equates. */
#define RDCU_IRQ_MAGIC      0x35524955UL    /* 'UIR5': includes the gate-failure marker */
#define RDCU_IRQ_NLINE      16u

/* a line's state: written by the image, but RDCU_IS_HOOKED, which the shell
   writes once it has hooked the vector */
#define RDCU_IS_OFF         0u      /* not used */
#define RDCU_IS_WANTED      1u      /* an admitted controller's line: the shell is asked to hook it */
#define RDCU_IS_HOOKED      2u      /* its vector hooked, the line masked as found: the image unmasks it */
#define RDCU_IS_LIVE        3u      /* unmasked by the image, its admitted controllers switched on */
#define RDCU_IS_GIVENUP     4u      /* masked again for good: the stub only chains */
#define RDCU_IS_HANDED      5u      /* let go (a stop, Windows, a restart): masked as found, the stub only chains */

#define RDCU_IS_OWED        7u      /* hooked, source mask still owed */
#define RDCU_IS_HELD        6u      /* shared delivery held at PCI Command, PIC left open */

/* why the stub held a line: the line masked, the end of interrupt sent */
#define RDCU_IH_REQ         1u      /* a request loop of this driver is between its calls */
#define RDCU_IH_DOS         2u      /* DOS is not safe (dos_safe) */
#define RDCU_IH_ALLOW       4u      /* the interrupt calls of this BIOS tick have spent the allowance */
#define RDCU_IH_OWED_MASKED 32u     /* OWED: an uncontained source reached its bound */
#define RDCU_IH_OWED_OPEN   64u     /* OWED: exclusive input open for service */
#define RDCU_IH_GATE_FAILED 16u     /* GIVENUP: the stub could not verify a closed gate */
#define RDCU_IH_REFUSED     8u      /* callcore refused the call, or the image or the IRQ stack was busy */

struct rdcu_irq_line {              /* 32 bytes */
    u8 state;                       /* +0  RDCU_IS_ */
    u8 held;                        /* +1  RDCU_IH_ bits: set by the stub when it holds, cleared by the image when it unmasks */
    u8 ctl;                         /* +2  admitted controllers of this driver on the line */
    u8 vec;                         /* +3  1 while the vector points at the stub (the shell writes it) */
    u32 old;                        /* +4  the vector as found, segment in the high word (the shell) */
    u32 taken;                      /* +8  interrupts the stub took on the line, spurious ones not counted */
    u32 spurious;                   /* +12 spurious interrupts (line 7 or 15 with its in-service bit clear) */
    u32 chained;                    /* +16 chained by the stub to the vector as found */
    u32 holds;                      /* +20 times the stub held the line */
    u32 refused;                    /* +24 calls into the image refused */
    u32 htick;                      /* +28 hold start: IRQ0 counter if shared, BIOS low word otherwise */
};

struct rdcu_irq_block {
    u32 magic;                      /* +0  RDCU_IRQ_MAGIC, written by the shell */
    u32 wanted;                     /* +4  bit n: line n wanted (the image) */
    u32 casc;                       /* +8  1: the image unmasked line 2, the cascade, which it found masked */
    u32 shared;                     /* +12  wanted lines with a foreign PCI function */
    struct rdcu_irq_line line[RDCU_IRQ_NLINE];  /* +16 */
    u8 active[RDCU_IRQ_NLINE];       /* +528 bitmap of BDF slots switched on for each line */
    u16 bdf[RDCU_IRQ_MAXHC];         /* +544 admitted PCI functions */
    u8 gated[RDCU_IRQ_NLINE];        /* +560 gate records by BDF slot */
    u32 keep_cascade;                /* +576 shared slave delivery opened, including after handoff */
    u8 admitted_slots[RDCU_IRQ_NLINE]; /* +580 admitted BDF slots per line, including switch-on refusals */
    u8 hold_gates[RDCU_IRQ_NLINE];  /* +596 subset of gated owned by HOLD, the others are HOST */
    u32 stopped;                   /* +612 source masks proven for shell disconnect */
};

/* the timer entry's argument for an interrupt call: RDCU_TA_IRQ in the low
   byte, the line in bits 8 to 11; the answer has RDCU_TR_CLAIMED when a
   controller on the line claimed (rdcutest.h has both values) */
#define RDCU_IRQ_ARG_LINE(a)    (((a) >> 8) & 15u)

/* What stage 4 asks of the image: rdc-usb-core's entries for a controller by
   its index in UsbHcs, the PIC's ports, the BIOS tick and the log. The
   image's rdcuusb.c fills it; the model test fakes it. */
struct rdcu_irq_core {
    u32 (*count)(void);                 /* UsbHcCount */
    u32 (*bdf)(u32 i);                  /* bus << 8 | device << 3 | function */
    u32 (*line)(u32 i);                 /* IrqLine, 3Ch as discovery read it */
    u32 (*running)(u32 i);              /* Running, and not removed, failed or sleeping */
    u32 (*live)(u32 i);                 /* Irq.Live */
    u32 (*isr)(u32 i);                  /* UsbInterruptController: 1 claimed */
    int (*on)(u32 i);                   /* UsbControllerInterrupts */
    int (*off)(u32 i);                  /* UsbControllerPolled */
    int (*watch)(u32 i, u32 claims);    /* UsbIrqWatch */
    void (*poll)(void);                 /* one deferred run, with what a timer call runs after it */
    u32 (*in8)(u32 port);
    void (*out8)(u32 port, u32 v);
    u32 (*tick)(void);                  /* the BIOS tick, 40:6Ch */
    void (*say)(u32 ev, u32 a, u32 b, u32 c);   /* RDCU_IE_: one log line */
    const struct rdcu_irq_ops *pci;
    u32 (*irq0)(void);                  /* shell IRQ0 count, independent of the BIOS day */
    u32 (*mask_owed)(u32 i);            /* source mask proof still owed */
    u32 (*drain)(u32 i);                /* one interrupt then deferred poll; 1 when the entry claimed */
    void (*mask_expired)(u32 i);        /* contain a live source after the last NONE fails */
};

/* the events stage 4 logs; the image makes each one line */
#define RDCU_IE_PLAN        1u      /* a: line, b: controllers admitted on it */
#define RDCU_IE_ON          2u      /* a: controller, b: line, c: UsbControllerInterrupts' answer */
#define RDCU_IE_LIVE        3u      /* a: line, b: controllers switched on */
#define RDCU_IE_GIVENUP     4u      /* a: line, b: RDCU_GU_, c: the count behind it */
#define RDCU_IE_OFF         5u      /* a: controller, b: line, c: UsbControllerPolled's answer */
#define RDCU_IE_MOVED       6u      /* a: controller, b: line, c: UsbIrqWatch's answer */
#define RDCU_IE_LETGO       7u      /* a: the lines let go, a bit each */
#define RDCU_IE_OWED        9u      /* a: line, b: PCI gate could not be confirmed */
#define RDCU_IE_RETAKE      8u      /* a: the lines taken again, a bit each */

/* why a line was given up */
#define RDCU_GU_UNCLAIMED   1u      /* RDCU_IRQ_UNCLAIMED unclaimed interrupt calls in a row */
#define RDCU_GU_REFUSED     2u      /* every admitted controller on it refused the switch on */
#define RDCU_GU_REQ         4u      /* a driver request loop was between calls */
#define RDCU_GU_DOS         5u      /* DOS was not safe */
#define RDCU_GU_ALLOW       6u      /* this tick's interrupt allowance was spent */
#define RDCU_GU_ENTRY       7u      /* the image entry was refused */
#define RDCU_GU_GATE        8u      /* Command did not confirm a closed INTx gate */
#define RDCU_GU_WATCH       3u      /* rdc-usb-core's watchdog moved every controller on it to polling */

#define RDCU_IRQ_UNCLAIMED  2000u   /* WINUSB's figure (record 0004, section 5.9; question 4) */
#define RDCU_IRQ_HOLD_TICKS 18u    /* question 1129 */
#define RDCU_IRQ_HOLD_LIMIT 8u     /* section 16.2, consecutive holds without a claim */
#define RDCU_IRQ_MAXCTL     16u     /* rdc-usb-core's USB_MAX_HC */

struct rdcu_irq_state {
    struct rdcu_irq_block *b;       /* NULL: stage 4 off */
    u32 on;                         /* /IRQ given, and a block */
    u32 adm[RDCU_IRQ_MAXHC];        /* the table's admitted controllers, bus << 8 | device << 3 | function */
    u32 nadm;
    u32 claims[RDCU_IRQ_MAXCTL];    /* per controller: claims in interrupt calls, for UsbIrqWatch */
    u32 unclaimed[RDCU_IRQ_NLINE];  /* unclaimed interrupt calls in a row, per line */
    u32 calls[RDCU_IRQ_NLINE];      /* interrupt calls, per line */
    u32 claimed[RDCU_IRQ_NLINE];    /* of them claimed */
    u8 owed[RDCU_IRQ_NLINE];        /* given up: polling owed, or quieting and polling owed at expiry */
    u8 handing[RDCU_IRQ_NLINE];     /* hand the line over once its sources are masked */
    u32 mask_since[RDCU_IRQ_NLINE];  /* IRQ0 count at the first failed proof */
    u32 mask_tick[RDCU_IRQ_NLINE];   /* IRQ0 count at the last retry */
    u8 why[RDCU_IRQ_NLINE];         /* RDCU_GU_ */
    u32 tried_hold[RDCU_IRQ_NLINE]; /* generation of the last rearm attempt */
    u32 tried_tick[RDCU_IRQ_NLINE]; /* IRQ0 count at that attempt */
    u32 hold_attempts[RDCU_IRQ_NLINE]; /* permitted drain and rearm attempts */
    u32 last_claim_hold[RDCU_IRQ_NLINE];
    u32 retaking;                  /* shared retakes awaiting LIVE, give-up or hand-over */
    u32 busy_hold[RDCU_IRQ_NLINE];  /* exclusive: the hold whose source a service left asserting, */
    u32 busy_since[RDCU_IRQ_NLINE]; /* and the IRQ0 count at the first such service */
    u32 unholds, reasserted, ons, on_refused, offs, moves;
    u32 casc_imr;                   /* the second PIC's mask when this driver opened the cascade */
};

/* The plan at INIT, before the cores start and the shell hooks the vectors.
   Replaces the previous unhooked plan. on: the switch /IRQ; b: the shared
   block, NULL where the shell gives none, and then nothing is wanted. */
void rdcu_irq_plan(struct rdcu_irq_state *s, struct rdcu_irq_block *b, const struct rdcu_irq_table *t, u32 on,
                   const struct rdcu_irq_core *c);
/* RdcUsbUseInterrupts: 1 when a line is wanted (every core then builds its
   descriptors for interrupts and starts masked, rdc-usb-core record 0052) */
u32 rdcu_irq_built(const struct rdcu_irq_state *s);
/* the interrupt call (RDCU_TA_IRQ): 1 when a controller on the line claimed */
u32 rdcu_irq_call(struct rdcu_irq_state *s, const struct rdcu_irq_core *c, u32 line);
/* after a deferred run made from a hook or the boot loop: the held lines
   unmasked; a line held for the allowance only once the BIOS tick has moved */
void rdcu_irq_unhold(struct rdcu_irq_state *s, const struct rdcu_irq_core *c);
/* the worker's pass, work context: hooked lines unmasked and their admitted
   controllers switched on; a given-up line's controllers moved to polling;
   rdc-usb-core's watchdog asked for each live controller */
#define RDCU_IRQ_REARM_SHARED    1u
#define RDCU_IRQ_REARM_EXCLUSIVE 2u
void rdcu_irq_pass(struct rdcu_irq_state *s, const struct rdcu_irq_core *c, u32 permit);
void rdcu_irq_expire(struct rdcu_irq_state *s, const struct rdcu_irq_core *c);
u32 rdcu_irq_due(const struct rdcu_irq_state *s, const struct rdcu_irq_core *c, u32 permit);
u32 rdcu_irq_held_slot(const struct rdcu_irq_state *s, u32 line, u32 bdf);
/* Quiet the lines before the stop and leave any owed source connected.
   After the stop, publish which vectors the shell can put back. */
void rdcu_irq_contain(struct rdcu_irq_state *s, const struct rdcu_irq_core *c, u32 line, u32 bdf);
void rdcu_irq_quiet(struct rdcu_irq_state *s, const struct rdcu_irq_core *c);
void rdcu_irq_letgo(struct rdcu_irq_state *s, const struct rdcu_irq_core *c);
void rdcu_irq_stopped(struct rdcu_irq_state *s, const struct rdcu_irq_core *c, u32 proven);
void rdcu_irq_before_start(struct rdcu_irq_state *s, const struct rdcu_irq_core *c);
u32 rdcu_irq_shared_slot(const struct rdcu_irq_state *s, u32 line, u32 bdf);
u32 rdcu_irq_start_line(const struct rdcu_irq_state *s, u32 line, u32 bdf);
u32 rdcu_irq_start_gate(const struct rdcu_irq_state *s, u32 line, u32 bdf);
void rdcu_irq_retake(struct rdcu_irq_state *s, const struct rdcu_irq_core *c);
/* Design record 0010, section 22.4: after the 1605h stop, the line a
   function's offer row names for the VxD's /IRQ plan, or 0. Only a line
   this stage let go masked, with no foreign PCI function and every
   controller of the table on it admitted, whose handler now, DOS's own stacks
   looked through, is still the shell's (segment) and which the PIC reads masked. */
u32 rdcu_irq_offer_line(const struct rdcu_irq_state *s, const struct rdcu_irq_table *t,
                        const struct rdcu_irq_core *c, u32 bdf, u32 segment, u32 now);
/* The handler MS-DOS's interrupt stacks (STACKS=, on by default) were put
   before, or vector itself where it is not theirs: its segment is the DOS
   data block's subsegment of type S, named by the paragraph before it, and it
   begins as a shared interrupt handler (EBh, the handler before it, 424Bh).
   low: linear address 0. */
u32 rdcu_irq_below_stacks(const volatile u8 *low, u32 vector);

/* The stub's steps in C (record 0004, section 5.6): what rdcuirqs.inc does
   for an interrupt on a line, as the model test runs it, the block's counts
   and held bits written as the stub writes them. The PIC's mask and end of
   interrupt go through c's ports. */
#define RDCU_IA_IRET        0u      /* spurious on line 7: nothing sent */
#define RDCU_IA_EOI1        1u      /* spurious on line 15: the end of interrupt to the first PIC only */
#define RDCU_IA_CHAIN       2u      /* chained to the vector as found, no end of interrupt */
#define RDCU_IA_END         3u      /* claimed: the end of interrupt, the second PIC first for lines 8 to 15 */
#define RDCU_IA_HOLD        4u      /* held: the line masked, the end of interrupt, the return */
#define RDCU_IC_NOTOURS     0u      /* the call's answers */
#define RDCU_IC_CLAIMED     1u
#define RDCU_IC_REFUSED     2u
struct rdcu_irq_stubin {
    u32 isr1, isr2;                 /* the in-service registers */
    u32 req;                        /* a request loop between its calls */
    u32 unsafe;                     /* dos_safe refused */
    u32 spent;                      /* the allowance spent */
    u32 (*call)(void *ctx, u32 line);   /* the call into the image: RDCU_IC_ */
    void *ctx;
};
u32 rdcu_irq_stub(struct rdcu_irq_block *b, const struct rdcu_irq_core *c, u32 line, const struct rdcu_irq_stubin *in);

/* the image's one state of stage 4 (rdcuirq.c): rdcuusb.c drives it, rdcuos.c
   answers RdcUsbUseInterrupts from it */
extern struct rdcu_irq_state rdcu_irq;

#endif
