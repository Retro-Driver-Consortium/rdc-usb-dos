/* rdcutest.h - RDCUCORE.BIN: the image's own declarations.

   Written new in rdc-usb-dos (design record 0002, sections 4.1 to 4.3); not
   from WINUSB. The structures below are shared with the shell, rdcudos.asm,
   which lays out the same fields: params (rdcudos.asm), st_block (rdcures.inc)
   and test_res (rdcuinit.inc). The declarations of rdcuos.c and rdcuusb.c, the
   second milestone's files, are at the end; rdcupit.c's, the third's, are in
   rdcupit.h. */
#ifndef RDCUTEST_H
#define RDCUTEST_H

/* The image's header, at its link base (rdcuent.asm): +32 the stack top, +36
   the number of entries, +40 the stack's lowest address, +48 the modes it serves
   (RDCU_HDR_MODES; design record 0017, section 3). */
#define RDCU_HDR        ((volatile u32 *)0x80004000UL)
/* rdcu_params' mode: 1 RDCUDOS.SYS, loaded by DOS; 2 RDCUBOOT.BIN, the loader that
   starts DOS from a USB disk, with no DOS (design record 0017, sections 2 and 3) */
#define RDCU_MODE_DOS   1u
#define RDCU_MODE_BOOT  2u
/* the header's +48: 'MD' in the high half, a bit for each mode served in the low */
#define RDCU_HDR_MODES  (0x4D440000UL | (1UL << RDCU_MODE_DOS) | (1UL << RDCU_MODE_BOOT))
/* The parameter layout's mark (record 0016, section 13.7): the shells check it
   at +52 in the image header. The image checks the shell's params_magic before
   copying the full block, including the two serial addresses. */
#define RDCU_PARAMS_MAGIC 0x32504452UL   /* 'RDP2' */

/* The init entry's parameters (rdcudos.asm, params) */
struct rdcu_params {
    u32 pool_lin;               /* the pool through the core window */
    u32 pool_phys;
    u32 pool_size;
    u32 shell_lin;              /* struct rdcu_shell, linear */
    u32 mode;                   /* RDCU_MODE_DOS, or RDCU_MODE_BOOT from RDCUBOOT.BIN */
    u32 flags;                  /* RDCU_PF_ */
    u32 text_lin;               /* the boot summary's buffer in the shell (rdcuinit.inc), linear */
    u32 text_size;              /* its size, the zero at its end included */
    u32 pci_last;               /* the last PCI bus by the PCI BIOS (INT 1Ah B101h); FFFFFFFFh without one */
    u32 pci_mech;               /* AL of that call: bit 0, configuration mechanism #1 */
    u32 cb_lin;                 /* the control block of the block layer (rdcures.inc, cb), linear */
    u32 req_dos_lin;            /* the device request block (rdcures.inc, req_dos), linear */
    u32 req_i13_lin;            /* the INT 13h request block (rdcures.inc, req_i13), linear */
    u32 i13map_lin;             /* the INT 13h service's map of BIOS disks (rdcui13.inc, i13disk), linear */
    u32 bios_lin;               /* the BIOS disks' sectors handed to the image at INIT (rdcuinit.inc, bios_in) */
    u32 kq_lin;                 /* the keyboard controller's queue in the shell (rdcures.inc, kq_head), linear */
    u32 mspeed;                 /* /SPEED:n in the low byte; /XHCITO:n in the high word (record 0002, section 4.47.8) */
    u32 opts;                   /* OPT_: the switches of the shell's table (record 0003, section 6.3) */
    u32 opts2;                  /* OPT2_: the switches of the shell's second table (record 0034, section 6) */
    u32 own;                    /* RDCU_SW_: this repository's own switches (record 0002, section 4.22) */
    u32 api_lin;                /* the interface's request block and kept answer (rdcuapi.inc, api_req), linear (record 0007) */
    u32 hcsw_lin;               /* struct rdcu_hcsw in the shell's init part (rdcuinit.inc, hcsw), linear; 0 none (record 0008) */
    u32 irq_lin;                /* stage 4's block (rdcuirqs.inc, irq_blk), linear; read only with RDCU_SW_IRQ (design record 0004, section 14) */
    /* Mode 2 boot settings (record 0017, section 10.3). Keep the layout common. */
    u32 boot_disk;              /* /DISK:n of RDCUBOOT.CFG: the n-th USB disk of 512-byte sectors; 0 the first with a boot signature */
    union {
        u32 boot_wait;          /* /WAIT:s in mode 2 */
        u32 ptr_lin;            /* mode 1 only: record 0049's resident block, or 0 */
    };
    /* read in both modes (design record 0017, section 10.5) */
    u32 hand_lin;               /* struct rdcu_hand, linear; 0, or a block without its mark: none */
    u32 params_magic;           /* RDCU_PARAMS_MAGIC */
    /* read in mode 1 only (record 0035, section 5): RDCUBOOT.BIN gives the three as 0 */
    u32 set_lin;                /* RDCUSND.VOL's text in the part of the shell INIT discards, linear; 0 none */
    u32 set_len;                /* its bytes read, at most 8192 */
    u32 set_path_lin;           /* the file's path, zero-terminated, linear; 0 none */
    u32 ser_area_lin;           /* INT 14h shared area, linear; 0 when DOS has no USB serial ports */
    u32 req_ser_lin;            /* INT 14h worker request slot, linear; 0 when there is no area */
    u32 p_ini_lin;              /* settings results in INIT's data, linear; 0 none */
    u32 p_ini_len;              /* bytes in that block */
};
/* The hand-over between RDCUBOOT.BIN and RDCUDOS.SYS (design record 0017, sections 8 and
   10.5; question 788): a block of the shell's, its mark written by the shell. in: the
   controllers (bus << 8 | dev << 3 | fn) the image leaves off at its start: in mode 1 at
   UsbInit, as left by record 0008's table (RDCU_HW_LOADER), in mode 2 at RDCU_TA_START; out:
   written by the image at its stop (mode 2: RDCU_TA_STOP said; mode 1: the shut down entry),
   every controller of in and every one it left off, its halt not proven. secs and key: the
   disk mode 2 chose (rdcustor.c). nbios and bios: written by mode 2 with secs and key, the
   hard disks of the BIOS the loader read and what becomes of each (rdcubm.c, boot_takeout;
   design record 0017, sections 6 and 10.4.1). */
#define RDCU_HAND_MAGIC 0x444E4852UL    /* 'RHND' */
#define RDCU_HAND_MAX   16u
#define RDCU_HAND_BIOS  8u
struct rdcu_hand {
    u32 magic;                  /* +0  RDCU_HAND_MAGIC */
    u32 n_in;                   /* +4 */
    u16 in[RDCU_HAND_MAX];      /* +8 */
    u32 n_out;                  /* +40 */
    u16 out[RDCU_HAND_MAX];     /* +44 */
    u32 secs_lo, secs_hi;       /* +76 the disk's sectors of 512 bytes (mode 2) */
    u32 key;                    /* +84 its identity, the storage core's (mode 2) */
    u32 nbios;                  /* +88 the BIOS's hard disks the loader read, at most 8 (mode 2) */
    u8 bios[RDCU_HAND_BIOS];    /* +92 each one's RDCU_TO_, by the BIOS's own number (mode 2) */
};
#define RDCU_HAND_SIZE  100u
/* struct rdcu_hand's bios: a hard disk of the BIOS kept under a number of its own, taken out
   of the numbers (its controller is this image's), or kept and answered "not ready" */
#define RDCU_TO_KEPT    0u
#define RDCU_TO_OUT     1u
#define RDCU_TO_NOTREADY 2u
/* This repository's own switches, which WINUSB has no bit for (all 32 of its OPT_ bits are taken) */
#define RDCU_SW_NORTCCHK 0x0001u /* /NORTCCHK: the real-time clock's cross-check off */
#define RDCU_SW_MULTITT 0x0002u  /* /MULTITT: RdcUsbHubMultiTt 1 (record 0002, section 4.33) */
#define RDCU_SW_IRQ     0x0004u  /* a controller's interrupt is wanted: unless /POLL or the file says 0 (design record 0004, stage 4) */
#define RDCU_SW_POLL    0x4000u  /* /POLL: controllers are polled; wins over /IRQ and the file */
#define RDCU_SW_NORTC   0x8000u  /* /NORTC, or RdcUsbDosRtc=0 written in the file */
#define RDCU_SW_NOSND   0x0040u /* /NOSND, /NOCAM, /NOXFER, /NOBT: parts left out (record 0055) */
#define RDCU_SW_NOCAM   0x0080u
#define RDCU_SW_NOXFER  0x0100u
#define RDCU_SW_NOBT    0x0200u
#define RDCU_SW_TBOUT   0x0400u /* the shell left the Thunderbolt and USB4 part out of memory (record 0055, 6) */
#define RDCU_SW_SNDOUT  0x0800u /* sound and MIDI, and */
#define RDCU_SW_CAMOUT  0x1000u /* the cameras, likewise */
#define RDCU_SW_SEROUT  0x2000u /* the shell left the serial part out of memory (record 0055, 6) */
#define RDCU_SW_NVOUT   0x10000ul /* and the NVMe part */
#define RDCU_SW_WIN     0x0008u  /* /WIN: DOS discovers and reserves slots, enhanced mode owns USB */
#define RDCU_SW_NOSER   0x0020u  /* /NOSER: leave USB serial functions alone (record 0016, section 13.7) */
#define RDCU_SW_NOSND   0x0040u /* /NOSND, /NOCAM, /NOXFER, /NOBT: parts left out (record 0055) */
#define RDCU_SW_NOCAM   0x0080u
#ifdef RDCU_TEST_HO19
#define RDCU_SW_TEST_HO19_HALT 0x0010u /* diagnostic shell's /NOXHCI leg */
#endif
/* The options, with the values WINUSB gives them (its inc/winapi.h 105 and 108), as the shell's equates */
#define OPT_NOHID       0x0080u /* /NOHID: USB keyboards and mice are not driven */
#define OPT_NOMSC       0x0100u /* /NOMSC: USB storage is not driven (its line 106) */
#define OPT_NOKBC       0x0400u /* /NOKBC: nothing is written to the keyboard controller */
/* The log's switches (record 0002, section 4.10; its lines 102, 103 and 107, and winstor.asm 75) */
#define OPT_VERBOSE     0x0010u /* /V: the shell's: the first milestone's proof on the screen at loading */
#define OPT_DEBUG       0x0020u /* /D: the cores' debug lines in the log */
#define OPT_COM1        0x0200u /* /COM1: the log to COM1 in place of port E9h */
#define OPT_SCREEN      0x00010000UL    /* /S: the log on the text screen as well */
/* The second options word's switches (record 0034, section 6; WINUSB's winstor.asm 91-94) */
#define OPT2_NOTB       0x0001u /* /NOTB: Thunderbolt and USB4 are not served */
#define OPT2_NOTBPCIE   0x0002u /* /NOTBPCIE: no PCI Express tunnel (its software half after lane D0b) */
#define OPT2_NOTBUSB    0x0004u /* /NOTBUSB: no USB3 tunnel */
#define OPT2_PCIHP      0x0008u /* /PCIHP: every hot plug capable port watched */
#define OPT2_NVME       0x0010u /* /NVME: NVMe drives served; without it none is (design record 0052, section 11) */
#define RDCU_PF_V86     1u      /* entered by the VCPI switch */
#define RDCU_PF_TSC     2u      /* the processor has a time stamp counter */

/* The shell's call statistics (rdcures.inc, st_block) */
#define RDCU_NENT       4
#define RDCU_MASK_TEXT 896u
struct rdcu_shell {
    u32 calls[RDCU_NENT];       /* +0  calls of each entry, as counted at the call's end */
    u32 last[RDCU_NENT];        /* +16 the last call's length, in counter ticks */
    u32 max[RDCU_NENT];         /* +32 the longest call's length, in counter ticks */
    u32 refused;                /* +48 calls the shell's callcore refused */
    u32 unsafe;                 /* +52 timer ticks at which DOS was not safe */
    u32 in13;                   /* +56 DOS idle calls during a BIOS disk call */
    u32 busy;                   /* +60 polls refused: busy, or the IRQ stack in use */
    u32 khz;                    /* +64 counter ticks per millisecond, from the init entry */
    u32 long1[RDCU_NENT];       /* +68 calls of 1 ms or longer */
    u32 long5[RDCU_NENT];       /* +84 calls of 5 ms or longer */
    u32 irq0;                   /* +100 IRQ0s, counted first in the INT 08h hook (record 0002, section 4.4) */
    u32 fp_calls;               /* +104 faster polls made (design record 0004, stage 2) */
    u32 fp_held;                /* +108 faster polls not made: the tick's allowance was spent */
    u32 total[2];               /* +112 counter ticks spent in calls into the image, low and high */
    u32 fp_total[2];            /* +120 of them, in faster polls */
    u32 fp_on;                  /* +128 the switch /RTC was given and the RTC's interrupt is on */
    u32 rtc_own;                /* +132 RTC interrupts answered by the shell, the BIOS's handler not chained */
    u32 rtc_chain;              /* +136 RTC interrupts for which the BIOS's handler was chained */
    u32 poll_from;              /* +140 the hook of a poll, RDCU_FROM_ in its low byte (record 0002, section 4.22) */
    u32 irqstk_lin;             /* +144 the shell's irq_ss and irq_sp, linear: the stack do_poll was entered on */
    u32 stacks_lin;             /* +148 the shell's request stack, linear, its IRQ stack after it, each RDCU_SHELL_STK bytes (design record 0004, section 5.12) */
    char mask_text[RDCU_MASK_TEXT];  /* +152 DOS shell only, stop diagnostics for the screen */
    u32 rtc_need;               /* +1048 the image's: a started controller is polled (design record 0004, section 18.4) */
};
#define RDCU_SHELL_STK  1024u   /* rdcudos.asm, rq_stack and irq_stack */
#define RDCU_STK_FILL   0x53535353UL    /* rdcuinit.inc, rdcu_stk_fill: their fill at INIT */

/* Record 0002, section 4.50: the facts of INIT's proof lines (rdcuinit.inc, rp_io), which
   the init entry words when its parameters carry RDCU_REPORT_MAGIC, p_ini_lin then this
   block's linear address. Its answer: 0 every check as expected, 1 not */
#define RDCU_REPORT_MAGIC 0x50524452UL  /* 'RDRP' */
struct rdcu_report_io {
    u32 init_ret;               /* +0  the init entry's result; not 0: the lines end with it */
    u32 test_ret;               /* +4  the self-test entry's */
    u32 test_lin;               /* +8  struct rdcu_test, linear */
    u16 xms_ver, xms_rev;       /* +12 XMS function 00h's AX and BX, BCD */
    u32 emb_kb;                 /* +16 the XMS block */
    u32 emb_phys;               /* +20 */
    u32 pd_phys;                /* +24 the page directory */
    u32 img;                    /* +28 the image's bytes with BSS and stack */
    u8 a20;                     /* +32 0 A20 was on; 1 XMS local enable; 2 port 92h */
    u8 vcpi;                    /* +33 1 the VCPI switch */
    u16 vcpi_ver;               /* +34 BCD */
    u32 xview;                  /* +36 the XMS driver's view of the block holds the pattern */
    u16 seg, res;               /* +40 the driver's segment, the bytes kept resident */
    u32 text_lin, text_size;    /* +44 the lines, zero-terminated; 01h starts an error line */
};

/* The self-test entry's result (rdcuinit.inc, test_res) */
struct rdcu_test {
    u32 failed;                 /* +0  RDCU_T_ bits of the checks that failed */
    u32 run;                    /* +4  RDCU_T_ bits of the checks that ran */
    u32 khz;                    /* +8  counter ticks per millisecond, 0 without a counter */
    u32 esp;                    /* +12 ESP inside the entry */
    u32 stack_lo;               /* +16 */
    u32 stack_hi;               /* +20 */
    u32 stack_used;             /* +24 the core stack's high-water mark, in bytes */
    u32 pool_bytes;             /* +28 bytes of the pool written and read back */
    u32 clock_delta;            /* +32 counter ticks over a 1 ms stall, or PIT counts */
    u32 map_lin;                /* +36 the pool's second mapping, in the register window */
    u32 calls_seen;             /* +40 the shell's count of init calls, as the image read it */
    u32 ms;                     /* +44 the image's clock, in ms */
};
#define RDCU_T_STACK    0x01u   /* ESP within the image's stack */
#define RDCU_T_DATA     0x02u   /* initialized data as linked */
#define RDCU_T_BSS      0x04u   /* BSS zeroed by the loader */
#define RDCU_T_POOL     0x08u   /* the pool written and read back */
#define RDCU_T_MAP      0x10u   /* the pool read and written through a second mapping */
#define RDCU_T_CLOCK    0x20u   /* the clock moves as calibrated */
#define RDCU_T_SHELL    0x40u   /* the shell's data reached by its linear address */

/* The pattern the self-test writes to the pool: the dword at byte offset o
   holds o ^ RDCU_PATTERN; the shell reads it back through XMS (rdcuinit.inc). */
#define RDCU_PATTERN    0xA55AC33CUL

/* The timer entry's argument and results, read by the shell (rdcuinit.inc) */
#define RDCU_TA_HOOK    0u      /* from INT 08h, INT 28h, the INT 16h hook or the RTC: struct rdcu_shell's poll_from says which */
#define RDCU_TA_BOOT    1u      /* from INIT's boot loop: the summary may be written */
#define RDCU_TA_DOS     2u      /* a device request in req_dos, run to its end by back-to-back calls (section 4.5) */
#define RDCU_TA_I13     3u      /* an INT 13h transfer in req_i13, the same */
#define RDCU_TA_BIOS    4u      /* INIT: a BIOS disk's sector in bios_in; the worker is not run */
#define RDCU_TA_STOP    5u      /* APM: the controllers stopped, by back-to-back calls (record 0002, section 4.15) */
#define RDCU_TA_START   6u      /* APM: their start asked, after the BIOS's suspend */
#define RDCU_TA_STOPNH  8u      /* APM: as RDCU_TA_STOP, with no BIOS hand-back: a resume event's stop, the start following at once (section 4.35) */
#define RDCU_TA_STOPRS  10u     /* a restart (design record 0019): as RDCU_TA_STOP, the BIOS hand-back owed over a resume event's stop and made after one already made without it (question 544) */
#define RDCU_TA_STOPAPM 11u     /* APM: as RDCU_TA_STOP, before a suspend or standby (5307h): the disks held across it (section 4.42) */
#define RDCU_TA_API     7u      /* the interface's call in the shell's api_req, run to its end by back-to-back calls (record 0007, section 3.3) */
#define RDCU_TA_IRQ     9u      /* an interrupt on a line of this driver's, the line in bits 8 to 11 (design record 0004, sections 5.8 and 14) */
#define RDCU_TA_SER     12u     /* one worker pass for an INT 14h serial request (record 0016) */
#define RDCU_TA_HO_SNAPSHOT 13u    /* DOS hand-over, offer linear address in bits 8 to 31 (record 0010) */
#define RDCU_TA_HO_CLASSIFY 14u    /* DOS hand-over after stop, same address encoding */
#define RDCU_TA_HO_MEDIA    15u    /* DOS hand-over before stop, zero-based drive in bits 8 to 31 */
#define RDCU_TA_RSTFENCE 16u    /* restart at the shell's stop bound: contain delivery and fence DMA */
#define RDCU_TA_API_BOUNDED 17u /* close, cancel or poll: a single serialized step */
#define RDCU_TA_API_STOP 18u    /* retire the native owners before the recovered DOS gate opens */
#define RDCU_TA_API_LARGE 19u   /* large POLL, admissible only with the worker idle */
#define RDCU_TA_SCRATCH 20u     /* INIT: conventional BIOS buffer in bios_in */
/* record 0051, section 6: the link to the Windows 9x boot VxD (rdcuwbsh.inc, rdcuwbc.c) */
#define RDCU_TA_WB_PLAN 21u     /* the boot group chosen and checked, nothing touched: RDCU_TR_WB_* */
#define RDCU_TA_WB_QUIESCE 22u  /* with RDCU_TA_NEWSTOP first: the quiesce; RDCU_TR_STOPPED once ended, made or not */
#define RDCU_TA_WB_FILL 23u     /* the link block's linear address in bits 8 to 31: RDCU_TR_WB_FILLED */
#define RDCU_TA_WB_BACK 24u     /* with RDCU_TA_NEWSTOP first: the take-back; RDCU_TR_STOPPED once made */
#define RDCU_TA_HO_DMA  25u     /* DOS hand-over, the offer's memory by its physical address, same encoding as the snapshot's */
#define RDCU_TA_HO_NOTICE 26u   /* DOS hand-over, after 1606h: bit 8 USB stays off, the character asked for in bits 16 to 31 */
#define RDCU_TA_HO_DECLINED 27u /* DOS hand-over after stop, no memory to offer: the notice's part of the classification */
#define RDCU_TA_BACK      30u   /* after Windows' end: 1 while a disk that was there is not found again (rdcuback.c) */
#define RDCU_TA_STOPWIN   31u   /* as RDCU_TA_STOP, at Windows' start: the units with a disk noted at its first call (rdcuback.c) */
#define RDCU_TA_BIOSUSB   29u   /* INIT under /WIN: does the BIOS use a USB controller (rdcubusb.c) */
#define RDCU_TA_HO_MEMORY 28u   /* DOS hand-over before anything is reserved, the free XMS in the offer's tables_phys: KB of the largest block, and of all in the high word */
#define RDCU_TA_NVSTOP  32u     /* INIT's rollback (rdcu_fail): the NVMe controllers' ordered stops, by back-to-back calls, before the shut down entry (design record 0052, section 13, point 3) */
#define RDCU_TR_API_HELD 256u
#define RDCU_TA_NEWSTOP  0x100u /* first call of a stop request; subsequent calls poll its answer */
#define RDCU_TA_SLOWOK   0x200u /* with it: the caller waits on while the answer is RDCU_TR_FLUSHING */
/* Hand-over results 64 through 80 are values, not bit flags. */
#define RDCU_TR_HO_SNAPSHOT 64u    /* the snapshots were captured */
#define RDCU_TR_HO_BIOS_COUNT 65u  /* consecutive, indexed by the DOS shell */
#define RDCU_TR_HO_BIOS_GEOM 66u
#define RDCU_TR_HO_BIOS_HEADS 67u
#define RDCU_TR_HO_BIOS_CAPACITY 68u
#define RDCU_TR_HO_CLASSIFIED 69u  /* PCI dispositions were written */
#define RDCU_TR_HO_MEDIA_CLEAR 70u /* no known DOS unit or served BIOS mapping for the drive */
#define RDCU_TR_HO_MEDIA_SERVED 71u /* the drive depends on DOS USB service */
#define RDCU_TR_WB_READY 72u     /* RDCU_TA_WB_PLAN: a boot group to offer */
#define RDCU_TR_WB_NONE 73u      /* no BIOS disk 80h served on a running controller */
#define RDCU_TR_WB_LIMIT 74u     /* past section 6.1's limits */
#define RDCU_TR_WB_LOADER 75u    /* a boot from RDCUBOOT.BIN: the refusal stands (record 0051, section 9) */
#define RDCU_TR_WB_FILLED 78u    /* RDCU_TA_WB_FILL: the block filled */
#define RDCU_TR_WB_FAILED 79u    /* RDCU_TA_WB_FILL: no quiesce made, or not the shell's block */
#define RDCU_TR_HO_DMA_PROVED 80u  /* each page has the shell's mark at its physical address */
#define RDCU_TR_HO_MEMORY_OK 81u    /* Windows and its driver have room beside the offer */
#define RDCU_TR_BIOSUSB_NONE 82u   /* RDCU_TA_BIOSUSB: no controller in the BIOS's use */
#define RDCU_TR_BIOSUSB_USED 83u
#define RDCU_TR_HO_WAIT 256u    /* RDCU_TA_HO_NOTICE, whose other answers are characters: ask again */
#define RDCU_TR_IDLE    0u
#define RDCU_TR_RAN     1u      /* the worker ran in this call */
#define RDCU_TR_BOOTED  4u      /* the boot wait is over and the summary written */
#define RDCU_TR_NOUSB   8u      /* USB refused, or no controller started */
#define RDCU_TR_IRQ_PLAN 128u    /* INIT must install the planned stubs before its next boot call */
#define RDCU_TR_STOPPED 16u     /* RDCU_TA_STOP: the controllers stopped, or fenced (section 4.15) */
#define RDCU_TR_FLUSHING 512u   /* RDCU_TA_STOP with RDCU_TA_SLOWOK: a disk still flushes its cache */
#define RDCU_TR_CLAIMED 32u     /* RDCU_TA_IRQ: a controller on the line claimed (design record 0004, section 14) */

/* rdcutest.c */
void rdcu_log(const char *s);
u32 rdcu_log_line(const char *s);       /* a whole line into the buffered log, or 0 and nothing */
void rdcu_logu(u32 v);
void rdcu_init_log_level(u32 opts);
void rdcu_logx(u32 v);
/* the log buffered (record 0002, section 4.6): on from the USB set-up to the
   shut down; drained at most max characters a call */
void rdcu_log_buffered(int on);
void rdcu_log_drain(u32 max);
struct rdcu_log_stats {
    u32 size, peak;             /* the ring's bytes, and the most held at once */
    u32 cut;                    /* lines cut or dropped while it was full */
    u32 drained_max;            /* the most characters a drain wrote */
};
extern struct rdcu_log_stats rdcu_logst;
u32 rdcu_div64(u64 n, u32 d);
u32 rdcu_muldiv(u32 a, u32 b, u32 c);
u32 rdcu_ms(void);

/* rdcuplat.c, adapted from WINUSB's platdos.c */
extern u32 tsc_per_ms, tsc_per_us;
extern u64 tsc_base;
extern u32 ms_base;
extern u16 com_port;
void plat_putc(char c);
void plat_log_open(u32 opts);   /* /COM1 and /S (record 0002, section 4.10) */
u32 bios_ticks(void);
u32 plat_ms(void);
void plat_udelay(u32 us);
void *plat_mmio(u32 phys, u32 len);
void *plat_rm(u32 segoff);
void calibrate(void);
extern u32 cal_reads, cal_spread, cal_agreed;   /* the calibration's readings (rdcuplat.c) */

/* rdcutest.c */
u32 rdcu_stack_used(u32 lo, u32 hi, u32 fill);
extern u32 rdcu_have_tsc;
extern u32 rdcu_opts;           /* OPT_, from the init entry's parameters */
extern u32 rdcu_opts2;          /* OPT2_, from the same (record 0034, section 6) */
extern u32 rdcu_own;            /* RDCU_SW_, from the same */
void rdcu_svc_xhci_timeout_init(u32 timeout);    /* the high word of mspeed */
u32 rdcu_ticks(void);           /* the time base: the counter's low half, or PIT input clocks */
u32 rdcu_khz(void);             /* its ticks a millisecond */
void rdcu_udelay(u32 us);       /* a stall by the time base */

/* rdcupit.c: the PIT clock (record 0002, section 4.4) */
#include "rdcupit.h"
/* rdcurtc.c: the real-time clock's cross-check of the PIT clock (record 0002, section 4.22) */
#include "rdcurtc.h"

/* rdcuusb.c: the work stack, the timer entry's USB part (record 0002, section 4.3) */
u32 rdcu_usb_init(const struct rdcu_params *p);    /* 0, or why USB is refused */
u32 rdcu_usb_timer(u32 arg);                        /* RDCU_TR_ bits */
/* USB_OK, or USB_ERR_DMAKEPT when UsbShutdown says a controller's halt was not
   proven: the shell then keeps the XMS block (rdc-usb-core record 0015; record
   0002, section 4.13) */
int rdcu_usb_shutdown(void);
int rdcu_on_work_stack(void);
int rdcu_budget_spent(void);
u32 rdcu_budget_left(void);                         /* the time base's ticks left of the call's budget */
void rdcu_budget_begin(void);                       /* the budget from now: the Thunderbolt handles' run */
void rdcu_park(u32 not_before, void *ev);           /* returns when resumed */
void rdcu_inline_poll(void);                        /* the deferred run inside a wait */
extern volatile u32 rdcu_work_wake;

/* rdcuos.c: the interim seam's services (rdc-usb-core record 0008) */
void rdcu_os_init(u32 pool_lin, u32 pool_phys, u32 pool_size, u32 pci_last);
void rdcu_heap_head_keep(void);                     /* the self-test, before it writes the pool: the heap's first free block's header kept */
void rdcu_heap_head_back(void);                     /* and put back after it */
int rdcu_os_signalled(void *ev);
struct rdcu_os_stats {
    u32 heap_size, heap_used, heap_peak, allocs, frees;
    u32 dma_pages, dma_used, dma_peak;
    u32 stalls;                 /* 50 us steps of the inline waits */
    u32 parks;                  /* waits that parked at least once */
    u32 late_max;               /* ms past a parked sleep's end, the most */
    u32 breaches;               /* waits off the work stack or with the lock held */
    u32 lock_max;               /* the lock's deepest nesting */
    u32 changes;                /* OsNotifyChange */
    u32 dma_frees, dma_freed;   /* OsDmaFree calls, and the pages they handed back */
    u32 dma_reused;             /* allocations served from pages given back before */
    u32 dma_skipped;            /* pages passed over for an alignment above a page, left free (the contract alone) */
    u32 big_pages;              /* page blocks of the memory service in use (record 0036, section 11.6) */
    u32 big_pages_peak;
};
extern struct rdcu_os_stats rdcu_os;
/* rdcutpl.c: rdcuplt.h for the units on rdc-usb-core's contract (record 0034) */
extern u32 rdcu_tpl_kept;                           /* a handle's block kept: the XMS block is kept */

/* rdcuos.c, built in both forms (record 0002, section 4.47) */
void *rdcu_heap_alloc(u32 size);                    /* zeroed; NULL when the heap is full */
void rdcu_heap_free(void *p);
/* The heap a large block leaves for the small ones, which have the heap
   alone, while the DMA pages have a run for it: 32 KB, and 48 bytes for the
   block's header, padding and unsplit tail. */
#define RDCU_BIG_KEEP   32816UL
/* The run of DMA pages it leaves in turn, for bounce buffers and
   controllers, while the heap has a run. */
#define RDCU_BIG_PAGES_KEEP 16UL
void *rdcu_big_alloc(u32 size);
void rdcu_big_free(void *p);
void *rdcu_dma_take(u32 size, u32 align, u32 *phys); /* whole pages, zeroed, aligned to align (a power of two) */
void *rdcu_dma_take_within(u32 size, u32 align, u32 boundary, u32 *phys); /* and not across a multiple of boundary (0: none) */
void rdcu_dma_give(void *p, u32 size);              /* every page kept for a later allocation that fits */
int rdcu_wait_until(u32 end, void *ev, volatile u32 *cancel); /* 1 signalled, 0 the time passed, 2 cancelled */
u32 rdcu_os_pci_last(void);                          /* the last PCI bus, the PCI BIOS's or a later one reached */
void rdcu_os_pci_raise(u32 bus);                     /* the hot plug found a function on a later bus */
u32 rdcu_os_pci_bios_last(void);                     /* the PCI BIOS's, whatever was raised */
u32 rdcu_os_phys(const void *p);                     /* the physical address of the image's own memory */
extern u32 rdcu_lock_depth;                         /* locks held now, every controller */
void rdcu_pci_put(u32 bdf, u32 off, u32 val, u32 size);   /* a write, the address register kept */
u32 rdcu_pci_read(u32 bdf, u32 off, u32 size);         /* size 1, 2 or 4; a function the table leaves as record 0014 asks */
void rdcu_pci_write(u32 bdf, u32 off, u32 val, u32 size);  /* never to a function the table leaves */

/* rdcuos.c: controller selection by switch and BIOS device path
   (design record 0008, sections 10 and 11).

   The shell's block: /HC's and /NOHC's lists as written, and BIOS EDD paths,
   filled by the shell at INIT before the init entry (rdcuinit.inc, hcsw, laid
   out field by field as below; record 0008, section 10.5) and handed to the
   image by rdcu_params' hcsw_lin. Every field is at an offset of its own size's
   multiple, so that the layout is the same at any packing. */
#define RDCU_HCSW_MAGIC 0x57534352UL    /* 'RCSW' */
#define RDCU_HCSW_TEXT  96              /* a list's characters, its zero included */
#define RDCU_HCSW_EDD   8               /* BIOS disks 80h to 87h asked for their EDD 3.0 device path */
#define RDCU_HCSW_HC    1u              /* given: /HC was written */
#define RDCU_HCSW_NOHC  2u              /* given: /NOHC was written */
#define RDCU_HCSW_NOMSC 4u              /* given: /NOMSC was written, and edd[] asked (record 0008, section 4.3) */
#define RDCU_HCSW_BOOT  8u              /* given: the disk DOS started from was not read through the BIOS, and
                                           boot[] holds its EDD 3.0 device path (record 0002, section 4.12's
                                           option (b), built with record 0008) */
struct rdcu_hcsw {
    u32 magic;                  /* +0   RDCU_HCSW_MAGIC: the shell filled the block */
    u32 given;                  /* +4   RDCU_HCSW_ bits */
    struct {                    /* +8   /XPALIGN:n, +20 /XDBREAD:n: the value and whether given, 12 bytes */
        u32 value;              /*      apart as the switches' INI rows (rdc-usb-core record 0121) */
        u8 given;
        u8 pad[7];
    } xhci[2];
    u8 reserved[8];             /* +32  keeps the following fields at their original offsets */
    char hc[RDCU_HCSW_TEXT];    /* +40  /HC:'s list after the colon, zero-ended; two given joined by a comma */
    char nohc[RDCU_HCSW_TEXT];  /* +136 /NOHC:'s */
    u8 edd[RDCU_HCSW_EDD][68];  /* +232 INT 13h 48h asked for 66 bytes for BIOS disk 80h + k, as the BIOS
                                   left the buffer; its size word 0 where the call failed or was not made */
    u8 boot[68];                /* +776 the disk DOS started from (80h): its EDD 3.0 device path, saved while
                                   the BIOS disks were read; its size word 0 where none was obtained */
};
#define RDCU_HCSW_SIZE  844     /* sizeof (struct rdcu_hcsw), as the shell lays it out */
/* why a controller is left (RDCU_HW_TAKEN: it is not) */
#define RDCU_HW_TAKEN   0u
#define RDCU_HW_NOHC    1u      /* /NOHC names it, or its group's EHCI */
#define RDCU_HW_NOTHC   2u      /* /HC is given and names nothing of its group */
/* Reason 3 is reserved in RDCU_FN_HCS. */
#define RDCU_HW_BADSW   4u      /* a list of /HC or /NOHC could not be read: every controller left */
#define RDCU_HW_NOMSC   5u      /* /NOMSC: the BIOS names it, or a controller of its group, for a USB disk by EDD 3.0 */
/* the planner's notes, for the log (rdcuusb.c, hide_note) */
#define RDCU_HN_COMPANION 1u    /* a: a companion /NOHC names alone, b: its EHCI: not obeyed, kept together */
#define RDCU_HN_BOTH      3u    /* a: a controller /HC and /NOHC both name, itself or by its group: left */
#define RDCU_HN_NOMATCH   4u    /* a: a location a list names, b: RDCU_HCSW_HC or _NOHC: no USB controller there */
#define RDCU_HN_BADSW     5u    /* b: RDCU_HCSW_HC or _NOHC, whose list could not be read */
#define RDCU_HN_HCGROUP   9u    /* a: a companion /HC names, b: its EHCI: the group taken */
#define RDCU_HN_EDD      10u    /* a: a controller the BIOS names for a USB disk, b: the BIOS disk (80h on) */
#define RDCU_HN_EDDNONE  11u    /* with /NOMSC: the BIOS names no USB disk's controller by EDD 3.0 */
#define RDCU_HN_EDDNOMATCH 12u  /* a: a location the BIOS names for a USB disk, b: the BIOS disk: no USB controller there */
#define RDCU_HN_HCNOMSC  13u    /* a: a controller /HC names that /NOMSC leaves, itself or by its group: left */
#define RDCU_HIDE_MAX   32u
#define RDCU_HIDE_LIST  16u     /* the locations one list may name */
struct rdcu_hide_hc {
    u16 bdf;                    /* bus << 8 | dev << 3 | fn */
    u16 group;                  /* the bdf of its group's EHCI, or its own */
    u8 type;                    /* the programming interface: 00h UHCI, 10h OHCI, 20h EHCI, 30h xHCI */
    u8 why;                     /* RDCU_HW_ */
    u16 pad;
};
struct rdcu_hide {
    u32 n;                      /* the USB controllers in hc */
    u32 more;                   /* given past the table's room (see rdcu_hide_refuse) */
    u32 hidden;                 /* of them, left */
    u32 edd;                    /* with /NOMSC, the locations the BIOS names for its USB disks by EDD 3.0 */
    u32 refused;                /* writes to a function left, not made */
    struct rdcu_hide_hc hc[RDCU_HIDE_MAX];
};
extern struct rdcu_hide rdcu_hide;
/* the count of locations, or -1 where the list cannot be read: bb:dd.f in
   hexadecimal, bus to FFh, device to 1Fh, function to 7, one or two digits for
   bus and device, separated by commas, at most max */
int rdcu_hc_parse(const char *s, u16 *out, u32 max);
/* found: each USB controller as bdf | type << 16, read before any is left.
   in may be NULL (no switch and no block); note may be NULL. */
void rdcu_hide_plan(struct rdcu_hide *t, const struct rdcu_hcsw *in, const u32 *found, u32 nfound,
                    void (*note)(u32 ev, u32 a, u32 b));
/* 1 where USB is not to be started: total controllers found, more than the
   table holds, while the block names any (a list given or a BIOS disk named by /NOMSC) */
int rdcu_hide_refuse(const struct rdcu_hide *t, const struct rdcu_hcsw *in, u32 total);
/* 1 where e, INT 13h 48h's buffer of 66 bytes, carries a valid EDD 3.0 device
   path whose host bus is PCI and interface USB, its location in *bdf */
int rdcu_edd_pci_usb(const u8 *e, u16 *bdf);
u32 rdcu_hide_why(u32 bdf);     /* RDCU_HW_, by rdcu_hide */
/* the identity a function left reads (rdc-usb-core's record 0014, its usbos.h's
   OS_PCI_ID_HIDDEN until the seam went: record 0002, section 4.47.5) */
#define RDCU_HIDE_ID    0x0001FFFFUL
/* the dword one of this host's reads at off of a function left answers: its
   identity RDCU_HIDE_ID, its header type as found (rd called for the
   dword at 0Ch only), all ones elsewhere; with lines set, also the dword at
   3Ch as found, so that the interrupt table sees the line of another
   driver's function (rdcuusb.c, for rdcuirq.c's scan) */
u32 rdcu_hide_dword(u32 bdf, u32 off, u32 (*rd)(u32 bdf, u32 off), int lines);
/* RDCU_FN_HCS (design record 0007, section 12; record 0008, section 10.9):
   why a USB controller found is not taken, RDCU_HW_ by the table above, then
   RDCU_HW_TYPESW where /NOUHCI to /NOXHCI leave its type (type: the
   programming interface, 00h to 30h); RDCU_HW_TAKEN where neither does */
#define RDCU_HW_TYPESW  6u      /* its type left by /NOUHCI, /NOOHCI, /NOEHCI or /NOXHCI (record 0002, section 4.27) */
#define RDCU_HW_LOADER  7u      /* left off: RDCUBOOT.BIN's stop or a stop before it did not prove its halt (record 0017, section 10.5) */
#define RDCU_HW_BOOTDISK 8u     /* the disk DOS started from, not read through the BIOS: its controller left by
                                   EDD 3.0 (record 0002, section 4.12's option (b)) */
/* the hand-over's lists (record 0017, section 10.5): bdf added to list of n entries where it
   is not on it and there is room; the new count */
u32 rdcu_hand_add(u16 *list, u32 n, u32 bdf);
/* the out list a stop writes (record 0017, section 10.5; question 788): every location of in,
   then each controller left off, whose halt was not proven, or fenced by a stop past its bound
   (fenced: every controller); its count */
struct rdcu_hand_hc {
    u16 bdf;
    u8 off;                     /* left off by this image (apm.off) */
    u8 kept;                    /* its halt not proven (the core's DmaKept) */
};
u32 rdcu_hand_out(u16 *out, const u16 *in, u32 n_in, const struct rdcu_hand_hc *hc, u32 n, u32 fenced);
/* a controller of the table left off as the hand-over's list asks (RDCU_HW_LOADER), unless
   it is left already; 1 where it is so marked now */
u32 rdcu_hide_inherit(struct rdcu_hide *t, u32 bdf);
/* record 0002, section 4.12's option (b): where the shell says the disk DOS
   started from was not read through the BIOS (in's RDCU_HCSW_BOOT), the
   controller its EDD 3.0 device path names is left (RDCU_HW_BOOTDISK), and its
   group with it; a controller already left keeps its reason. 1 where the BIOS
   names no such controller or the table overflowed: the driver cannot leave the
   whole group and must not take any controller. */
int rdcu_hide_boot(struct rdcu_hide *t, const struct rdcu_hcsw *in);
u32 rdcu_hc_why(u32 bdf, u32 type);
/* the bdf of its group's EHCI as the table has it, its own where it has none
   or is not in the table */
u32 rdcu_hide_group(u32 bdf);
/* a function's configuration dword as found, left or not: read, never written */
u32 rdcu_pci_found(u32 bdf, u32 off);

/* the shell's request blocks (rdcures.inc, req_dos and req_i13; section 4.5) */
struct rdcu_req {
    volatile u32 state;         /* RDCU_RQ_ */
    u32 lin;                    /* the DOS request packet, or WINUSB's INT 13h request block (rdcui13.inc, i13req), linear */
};
#define RDCU_RQ_FREE    0u
#define RDCU_RQ_NEW     1u      /* written by the shell */
#define RDCU_RQ_TAKEN   2u      /* the image has it; the worker serves it */
#define RDCU_RQ_DONE    3u      /* the result is written; the shell frees it */

/* RDCU_TA_SCRATCH operations (rdcuinit.inc) */
#define RDCU_BS_HIGH    1u
#define RDCU_BS_RECHECK 2u
#define RDCU_BS_MAPPING 3u
#define RDCU_BS_READ    4u

/* a BIOS disk's sector, handed to the image at INIT (rdcuinit.inc, bios_in) */
struct rdcu_biosin {
    u32 drive;                  /* +0  the BIOS disk, 0 for 80h */
    u32 lba;                    /* +4  the sector in the buffer */
    u32 buf;                    /* +8  its 512 bytes, linear */
    u32 ok;                     /* +12 1 read, 0 the BIOS failed */
    u32 next;                   /* +16 out: the next sector to read, FFFFFFFFh none */
    u32 secs_lo, secs_hi;       /* +20 the BIOS's sector count (INT 13h 48h), 0 unknown */
    u32 chs;                    /* +28 cylinders times heads times sectors (INT 13h 08h) */
    u8 edd[68];                 /* +32 INT 13h 48h asked for 66 bytes (EDD 3.0), as the BIOS left it;
                                   its size word 0 where the call failed or was not made (section 4.34) */
    u16 scratch_first, scratch_ss_slot, scratch_sp_slot, scratch_req_slot; /* +100 */
    u8 scratch_op;              /* +108, supplied by RDCUDOS.SYS at INIT */
    u8 n08;                     /* +109 INT 13h 08h's count of hard disks, before the clamp to 8 */
    u8 n08_ok;                  /* +110 1: that call made and not failed (design record 0052, section 4) */
};

/* rdcustor.c: the storage core's host side and the body's block layer on DOS (section 4.5) */
void rdcu_stor_init(const struct rdcu_params *p);  /* in the init entry */
void rdcu_stor_reserve(void);                      /* /WIN: reserve empty DOS units */
extern u32 rdcu_mode;                               /* rdcutest.c: the init entry's mode, RDCU_MODE_ */
void rdcu_stor_register(void);                      /* the worker, before UsbInit */
void rdcu_stor_watch(void);                         /* the worker, after each pass */
void rdcu_stor_losses(void);                        /* the storage core's losses into the marks (rdcubm.c) */
void rdcu_stor_flush(const char *why);              /* the worker: the disks' caches, before a stop (section 4.28) */
void rdcu_stor_hold(void);                          /* rdcuhold.c, the worker: the disks held, at a suspend's stop (section 4.42) */
void rdcu_stor_hold_end(const char *why);           /* rdcuhold.c, the worker: every hold ended, at another stop */
void rdcu_stor_hold_started(void);                  /* rdcuhold.c, the worker: the start made, the holds' bound runs */
u32 rdcu_stor_held(void);                           /* rdcuhold.c: disks held, or holds ended not yet acted on */
void rdcu_stor_boot(void);                          /* the worker, at the boot wait's end */
void rdcu_stor_serve(void);                         /* the worker: the requests taken */
u32 rdcu_stor_take(u32 arg);                        /* the timer entry: a request block's new request */
u32 rdcu_stor_present(void);                        /* bit n: unit n holds a disk */
u32 rdcu_usb_back(void);                            /* RDCU_TA_BACK's answer */
struct blkdev;
const struct blkdev *rdcu_stor_bios_disk(unsigned index, u32 *low, u32 *high);
u32 rdcu_stor_scratch(void);                        /* the timer entry: BIOS scratch at INIT */
void rdcu_stor_bios(void);                          /* the timer entry: a BIOS disk's sector at INIT */
int boot_pick(u32 want);                            /* rdcubm.c: mode 2's disk, 1 once taken (design record 0017, section 10.3) */
u32 boot_takeout(u8 *to);                           /* rdcubm.c: mode 2, the BIOS's hard disks taken out or kept (section 10.4.1) */
void boot_takeout_say(void (*say)(const char *fmt, ...));  /* rdcubm.c: its lines */
int rdcu_hc_runs(u32 bdf);                          /* rdcuusb.c: 1 where the image runs the controller at bus << 8 | dev << 3 | fn */
u32 rdcu_dev_bdf(u32 id);                           /* rdcuusb.c: the controller of device id (RDCU_FN_USBTREE's), its bdf plus 1; 0 not known */
void rdcu_stor_figures(const char *when);
/* rdcuwbs.c: the storage side of the link to the Windows 9x boot VxD (record 0051, sections 5.1 and 6) */
struct rdcu_wb_bdisk {
    u32 dev;                    /* the device it is on, RDCU_FN_USBTREE's id; 0 not known */
    u32 identity, lun;          /* the storage core's identity and the logical unit */
    u32 sectors_lo, sectors_hi, bps;    /* its blocks and their size */
    u32 nmatch;                 /* the sectors its match read */
    u32 cyl, heads, spt;        /* INT 13h 08h's and 48h's CHS */
};
int rdcu_wb_disk(u32 k, struct rdcu_wb_bdisk *o);       /* BIOS disk 80h + k served: 1 and *o */
int rdcu_wb_disk_crc(u32 k, u32 n, u32 *crc);           /* its sectors 0 to n - 1's CRC-32; 0 not read */
void rdcu_wb_units_off(void);                           /* the DOS units given no disk until rdcu_wb_units_on */
void rdcu_wb_units_on(void);
void rdcu_wb_refind(u32 k);                             /* the take-back: found again by identity */
int rdcu_wb_same_place(u32 k, u32 dev);                 /* rdcuwbc.c: device id dev where BIOS disk k's was at 1605h */
int rdcu_wb_i13_wait(u32 k);                            /* an INT 13h call of BIOS disk k to wait: 1 */
void rdcu_wb_win_forget(void);                          /* another stop: nothing of Windows' pending */
void rdcu_wb_win_note(void);                            /* before Windows 3.x's stop: the served BIOS disks noted */
void rdcu_wb_win_back(u32 kept);                        /* after it: those kept to be found again */
int rdcu_slot_place(int slot, u32 *port, u32 *route);   /* a storage slot's place (rdcuapid.c); 0 not known */
u32 rdcu_ho_kept(void);                                 /* the BIOS disks Windows kept, 0 with no offer (rdcuapid.c) */
void rdcu_ho_forget(void);                              /* the last offer's block not to be read again */
void rdcu_stor_summary(void (*say)(const char *fmt, ...));
int rdcu_stor_eject(u32 dev);                       /* rdcuej.c: a device stopped for its removal, USB_OK or USB_ERR_ */
int rdcu_stor_may_stop(u32 dev);                    /* rdcuej.c: its first pass alone, nothing stopped: an RDCU_HPW_ */
int rdcu_stor_eject_unlisted(u32 dev);              /* rdcuej.c: stopped with no row of the stopped list */
u32 rdcu_stor_slots(u32 dev, u32 *uas);             /* rdcuej.c: the device's logical units; *uas 1 where one is UAS */

/* rdcukq.c: the keyboard controller's queue (record 0003; adapted from WINUSB's platdos.c) */
struct rdcu_kq_stats {
    u32 bytes;                  /* bytes queued */
    u32 peak;                   /* the most held at once, in both queues */
    u32 full;                   /* key events dropped: no room */
    u32 mouse;                  /* relative pointer reports taken (record 0003, section 6) */
    u32 c2;                     /* packets queued for the handler of INT 15h C207h (section 6.6) */
};
extern struct rdcu_kq_stats rdcu_kqst;
void rdcu_kq_init(u32 lin);
void rdcu_ptr_init(u32 lin);
void rdcu_kq_poll(void);
u8 plat_kbd_leds(void);
void plat_mouse(int dx, int dy, int dz, int dw, int buttons);
void plat_mouse_abs(int x, int y, int dz, int dw, int buttons);   /* x, y 0..65535 */
u32 rdcu_kq_flags(void);                            /* the shell's CBF_ flags, for the figures */
u32 rdcu_kq_room(u32 *read);                        /* keys the BIOS's buffer can take, and where it is read (record 0003, change 8) */
u32 rdcu_kq_wheel(void);                            /* the mouse block's wheel word (record 0007, RDCU_FN_INPUT) */
u32 rdcu_kq_typematic(u32 *bx);                     /* INT 16h AX=0305h: the count of calls, the last BX (record 0003, section 3.2) */

/* rdcuusb.c: what RDCU_FN_INFO takes from it (record 0007, section 3.4) */
struct rdcu_usb_info {
    u32 opts, own;              /* the switches, as the init entry was given them */
    u32 found;                  /* the controllers the core found */
    u32 served;                 /* of them, running */
    u32 devices;                /* USB devices present */
};
void rdcu_usb_info(struct rdcu_usb_info *u);

/* rdcuapid.c: the interface's call on the DOS host (record 0007, section 3.3; record 0011, section 15) */
void rdcu_api_init(const struct rdcu_params *p);    /* in the init entry */
u32 rdcu_ho_media(u32 drive);                         /* the timer entry: RDCU_TA_HO_MEDIA */
u32 rdcu_ho_snapshot(u32 linear);                    /* the timer entry: RDCU_TA_HO_SNAPSHOT */
u32 rdcu_ho_dma(u32 linear);                         /* the timer entry: RDCU_TA_HO_DMA */
u32 rdcu_bios_usb(void);                             /* rdcubusb.c */
u32 rdcu_ho_memory(u32 linear);                      /* the timer entry: RDCU_TA_HO_MEMORY */
u32 rdcu_ho_declined(u32 linear);                    /* the timer entry: RDCU_TA_HO_DECLINED */
u32 rdcu_ho_notice(u32 arg);                         /* the timer entry: RDCU_TA_HO_NOTICE */
int rdcu_usb_restarting(void);                       /* rdcuusbc.c: a stop or the start after it is not finished */
u32 rdcu_ho_classify(u32 linear);                    /* the timer entry: RDCU_TA_HO_CLASSIFY */
/* The exclusive /IRQ line classify writes into a row (record 0010, section
   22.4): stage 4 sets it once it has planned; NULL leaves every row unowned. */
extern u32 (*rdcu_ho_irq_line)(u32 bdf, u32 segment);
int rdcu_api_large_refuse(void);                 /* the worker is held, refuse a new large POLL */
void rdcu_api_take(int no_worker);                  /* the timer entry: RDCU_TA_API */
#ifdef RDCU_CAM_GLUE
void rdcu_api_cam_register(void);
void rdcu_api_cam_gone(void);
void rdcu_api_cam_service(int stopping);
#endif
unsigned rdcu_pool_runs(int pages, void *runs, unsigned capacity,
                        void (*put)(void *, unsigned, u32, u32));
unsigned rdcu_pool_entries(void);
void rdcu_api_serve(void);                          /* the worker: a call taken */
void rdcu_api_xfer_tick(void);                      /* the worker advances leases and withdrawal */
void rdcu_api_keep(void);                           /* the worker, after each pass: the answer kept in the shell */
void rdcu_api_figures(const char *when);
void rdcu_log_keep(char c);                         /* plat_putc: every character it sends, kept for RDCU_FN_LOG */

/* rdcuhid.c: the HID core's host side (record 0003) */
void rdcu_hid_init(const struct rdcu_params *p);   /* in the init entry */
void rdcu_hid_register(void);                       /* the worker, before UsbInit */
int rdcu_hid_registered(void);
void rdcu_hid_timer(void);                          /* the timer entry, after the deferred run */
void rdcu_hid_figures(const char *when);

#endif
