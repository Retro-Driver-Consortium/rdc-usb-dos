/* rdcutest.c - RDCUCORE.BIN: the image's four entries.

   Written new in rdc-usb-dos (design record 0002, sections 4.1 and 4.3); not from WINUSB.
   WINUSB's entries (its platdos.c, ent_init to ent_resume) call its own core's
   core_ functions and are not carried (D28); in their place this image has the
   smallest table the milestone needs, in the order of its header (rdcuent.asm):
   init, self-test, timer, shut down. Each is a __cdecl function of one 32-bit
   argument, entered by the shell's pm32 with interrupts off, on the image's own
   stack, flat, at ring 0, with paging (record 0002, section 4).

   No C library: the 64-bit arithmetic is done in 32-bit halves (roadmap
   question 15 is open). The log goes to port E9h directly, as WINUSB's
   plat_putc does; the bounded ring of record 0002, section 8, is step 3's. The
   timer entry gives each call to rdcuusb.c, which runs rdc-usb-core's UHCI and
   common code on the interim seam (record 0002, section 4.3), and its OHCI and
   EHCI cores (section 4.4); the first milestone's test sequence of section 4.2
   is not kept. Without a time stamp counter each entry is bracketed by the PIT
   clock's first and last readings of the call (rdcupit.c, section 4.4), and the
   timer entry's calls from the hooks give the real-time clock's cross-check its
   chance (rdcurtc.c, section 4.22). */
#include <stdarg.h>
#include "rdcucpu.h"
#include "rdcutest.h"
#include "rdcuini2.h"

static struct rdcu_params prm;
static struct rdcu_shell *shell;
u32 rdcu_have_tsc;
u32 rdcu_opts;
u32 rdcu_opts2;
u32 rdcu_own;
u32 rdcu_mode;                  /* RDCU_MODE_: who started the image (design record 0017, section 3) */
#define have_tsc rdcu_have_tsc
static u32 inited;
static u32 timer_calls;

/* initialized data and BSS, checked by the self-test */
static u32 data_word = 0x52444355UL;
static const char data_str[] = "RDCUCORE";
static u32 bss_area[256];
static u32 tests_run;
static int heap_head_owed;               /* the self-test wrote the pool: the heap's first header is put back at the timer entry */

#define STACK_FILL      0xC0C0C0C0UL

/* ---- the log ----

   Port E9h (or the COM port). Writing a long line can take longer than the PIT
   clock's bound between two readings inside a call where the port is slow
   (QEMU's debug console writes each byte to its file), so without a counter the
   clock is read every 64 characters (record 0002, section 4.4).

   From the first timer call to the shut down the characters go to a ring in BSS
   instead, and the timer entry drains a stated number of them at the end of
   each call, and the rest of the line under way, so that the shell's own lines
   on the same port fall between whole lines; outside the worker's stretches
   and the deferred run
   (record 0002, section 4.6; rdc-usb-core record 0010, answer 3). When the ring
   is full the rest of a line is dropped and its newline kept (one byte is held
   back for it), the line counted, and a line saying how many were cut is put
   before the next line that fits. */
#define LOG_RING        16384u      /* a power of two */
static char log_ring[LOG_RING];
static u32 log_head, log_tail;      /* free-running: written, drained */
static u32 log_on, log_cutting, log_mid, log_owed;
struct rdcu_log_stats rdcu_logst;

static void ring_put(char c)
{
    log_ring[log_head++ & (LOG_RING - 1)] = c;
    if (log_head - log_tail > rdcu_logst.peak) rdcu_logst.peak = log_head - log_tail;
}

static void ring_str(const char *s)
{
    while (*s) ring_put(*s++);
}

static void log_c(char c)
{
    u32 room;
    if (!log_on) {
        plat_putc(c);
        return;
    }
    if (log_cutting) {
        if (c == '\n' && log_head - log_tail < LOG_RING) {
            ring_put(c);
            log_cutting = 0;
            log_mid = 0;
        }
        return;
    }
    if (!log_mid && log_owed && LOG_RING - (log_head - log_tail) > 64) {
        char b[12];
        int n = 0;
        u32 v = log_owed;
        ring_str("dos: log: ");
        do {
            b[n++] = (char)('0' + v % 10);
            v /= 10;
        } while (v);
        while (n) ring_put(b[--n]);
        ring_str(" line(s) cut, the buffer was full\n");
        log_owed = 0;
    }
    room = LOG_RING - (log_head - log_tail);
    if (c != '\n' && room <= 1) {
        log_cutting = 1;
        log_owed++;
        rdcu_logst.cut++;
        return;
    }
    if (c == '\n' && room == 0) {
        log_owed++;
        rdcu_logst.cut++;
        log_mid = 0;
        return;
    }
    ring_put(c);
    log_mid = c != '\n';
}

void rdcu_log_drain(u32 max)
{
    u32 n = 0;
    char c = '\n';
    while (log_tail != log_head && (n < max || c != '\n')) {
        c = log_ring[log_tail++ & (LOG_RING - 1)];
        plat_putc(c);
        n++;
        if (!have_tsc && (n & 63) == 0) rdcu_pit_clk();
    }
    if (n > rdcu_logst.drained_max) rdcu_logst.drained_max = n;
}

/* off: the ring drained whole first, so that the order of the lines is kept */
void rdcu_log_buffered(int on)
{
    if (!on) rdcu_log_drain(0xFFFFFFFFUL);
    rdcu_logst.size = LOG_RING;
    log_on = (u32)on;
}

/* RdcuSvcLogLine of the units on rdc-usb-core's contract (rdcutpl.c; design
   record 0034, section 3.1): a whole line into the ring, or nothing and 0,
   never a sink inside the call: with the log unbuffered (before the first
   timer call and from the shut down on), while a line is being cut or written,
   or without room for the line and the note of lines cut that may go before
   it, the line is dropped and counted */
u32 rdcu_log_line(const char *s)
{
    u32 n = 0;
    int need_lf;
    while (s[n]) n++;
    /* The contract gives whole lines, so the next caller needs a fresh line. */
    need_lf = n == 0 || s[n - 1] != '\n';
    if (!log_on || log_mid || log_cutting || n + need_lf + 64 > LOG_RING - (log_head - log_tail)) {
        rdcu_logst.cut++;
        return 0;
    }
    rdcu_log(s);
    if (need_lf) log_c('\n');
    return 1;
}

void rdcu_log(const char *s)
{
    u32 n = 0;
    while (*s) {
        log_c(*s++);
        if (!log_on && !have_tsc && (++n & 63) == 0) rdcu_pit_clk();
    }
}

void rdcu_logu(u32 v)
{
    char b[12];
    int n = 0;
    do {
        b[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    while (n) log_c(b[--n]);
}

void rdcu_logx(u32 v)
{
    int i;
    for (i = 28; i >= 0; i -= 4) log_c("0123456789ABCDEF"[(v >> i) & 15]);
}

/* ---- 64-bit arithmetic in 32-bit halves: in a file of its own, which the host
   test of design record 0005, section 4, builds alone ---- */
#include "rdcuqdiv.c"

/* the BIOS tick count as the clock, counted from its changes so that it does not
   go back where the BIOS sets it to 0 at midnight: one tick counted where the count
   went back, at midnight or set by a program (record 0002, section 4.46); its first
   reading counts the ticks since midnight, as the count itself did */
static u32 bt_last, bt_n;

static u32 bios_ms(void)
{
    u32 t = bios_ticks();
    bt_n += t >= bt_last ? t - bt_last : 1;
    bt_last = t;
    return bt_n * 55UL;
}

/* the image's clock: the time stamp counter where there is one, calibrated
   against the PIT at init (record 0002, section 4.1); otherwise the PIT clock
   (section 4.4); the BIOS tick count, which advances only between calls, only
   where neither is set up */
u32 rdcu_ms(void)
{
    if (have_tsc) return plat_ms();
    if (rdcu_pit_ok()) return ms_base + rdcu_pit_ms();
    return bios_ms();
}

u32 rdcu_ticks(void)
{
    return have_tsc ? rdtsc_lo() : rdcu_pit_clk();
}

u32 rdcu_khz(void)
{
    return have_tsc ? tsc_per_ms : RDCU_PIT_KHZ;
}

void rdcu_udelay(u32 us)
{
    if (have_tsc) plat_udelay(us);
    else rdcu_pit_stall(us);
}

/* the lowest dword of a stack no longer holding the fill: the bytes used above it */
u32 rdcu_stack_used(u32 lo, u32 hi, u32 fill)
{
    volatile u32 *p = (volatile u32 *)lo;
    while ((u32)p < hi && *p == fill) p++;
    return hi - (u32)p;
}

/* ---- the entries ---- */
#include "rdcurpt.c"                    /* INIT's proof lines (record 0002, section 4.50) */

u32 __cdecl ent_init(struct rdcu_params *p)
{
    u32 here, lo;
    volatile u32 *q;
    if (p->params_magic == RDCU_INI_STREAM_MAGIC)
        return rdcu_ini_stream((struct rdcu_ini_io *)p->p_ini_lin);
    if (p->params_magic == RDCU_REPORT_MAGIC)
        return rp_report((const struct rdcu_report_io *)p->p_ini_lin, p);
    /* An older loader can enter without checking the image's parameter mark. */
    if (p->params_magic != RDCU_PARAMS_MAGIC) return 1;
    prm = *p;
    rdcu_mode = prm.mode == RDCU_MODE_BOOT ? RDCU_MODE_BOOT : RDCU_MODE_DOS;
    /* mode 2, RDCUBOOT.BIN with no DOS (design record 0017, section 3): no HID class
       registered and nothing written to the keyboard controller, whatever its
       configuration file gives; the storage core's disk for the loader alone (rdcustor.c) */
    if (rdcu_mode == RDCU_MODE_BOOT) prm.opts |= OPT_NOHID | OPT_NOKBC;
    rdcu_opts = prm.opts;
    rdcu_opts2 = prm.opts2;
    rdcu_own = prm.own;
    shell = (struct rdcu_shell *)prm.shell_lin;
    plat_log_open(prm.opts);            /* port E9h, or COM1 with /COM1; the screen as well with /S */
    have_tsc = (prm.flags & RDCU_PF_TSC) != 0;
    if (have_tsc) {
        calibrate();
        tsc_base = rdtsc64();
        shell->khz = tsc_per_ms;
    } else {
        rdcu_pit_init(&shell->irq0);    /* a refusal is reported by the timer entry */
        rdcu_rtc_start();               /* the cross-check's first reading a new base (record 0002, section 4.22) */
    }
    ms_base = bios_ticks() * 55UL;
    /* the core stack below this frame filled, for its high-water mark */
    here = (u32)&here;
    lo = RDCU_HDR[10];
    for (q = (volatile u32 *)lo; (u32)q < here - 256; q++) *q = STACK_FILL;
    inited = 1;
    rdcu_log("core: init: entered by ");
    rdcu_log(prm.flags & RDCU_PF_V86 ? "VCPI" : "the raw switch");
    rdcu_log(", ");
    if (have_tsc) {
        rdcu_log("time stamp counter ");
        rdcu_logu(tsc_per_ms);
        rdcu_log(" kHz");
        rdcu_log(" (calibration: ");
        rdcu_logu(cal_reads);
        rdcu_log(cal_agreed ? " readings, the last two " : " readings, none agreeing, the last two ");
        rdcu_logu(cal_spread);
        rdcu_log(" per mille apart)");
    } else if (rdcu_pit_ok()) {
        rdcu_log("no time stamp counter: the PIT clock");
    } else {
        rdcu_log("no time stamp counter and no PIT clock: the BIOS tick is the clock");
    }
    rdcu_log("; pool ");
    rdcu_logu(prm.pool_size);
    rdcu_log(" bytes at linear ");
    rdcu_logx(prm.pool_lin);
    rdcu_log(", physical ");
    rdcu_logx(prm.pool_phys);
    rdcu_log("\n");
    if (rdcu_mode == RDCU_MODE_BOOT)
        rdcu_log("core: init: mode 2, started by RDCUBOOT.BIN: no keyboard or mouse class, no units\n");
    /* the log's switches (record 0002, section 4.10) */
    if (prm.opts & OPT_DEBUG) rdcu_log("dos: log: /D: the cores' debug lines are logged\n");
    if (prm.opts & OPT_SCREEN) rdcu_log("dos: log: /S: the log is on the text screen as well\n");
    if (prm.opts & OPT_COM1) rdcu_log("dos: log: /COM1: the log is on COM1, 115200 bits a second, 8N1\n");
    /* /NORTCCHK (record 0002, section 4.22; roadmap question 172): before any
       call of the timer entry, so that the check never reads ports 70h and 71h */
    if (prm.own & RDCU_SW_NORTCCHK) {
        if (!have_tsc) rdcu_rtc_off();
        else rdcu_log("dos: rtc: /NORTCCHK: the counter path has no real-time clock cross-check to turn off\n");
    }
    rdcu_ini_init(rdcu_mode == RDCU_MODE_DOS ? (const struct rdcu_ini_result *)prm.p_ini_lin : NULL,
                  prm.p_ini_len, (void *)prm.pool_lin, prm.pool_size);
    if (rdcu_mode == RDCU_MODE_DOS) rdcu_ini_xhci_rules((const struct rdcu_hcsw *)prm.hcsw_lin);
    prm.p_ini_lin = prm.p_ini_len = 0;
    rdcu_svc_xhci_timeout_init(prm.mspeed >> 16);
    prm.mspeed &= 0xFFFFUL;
    rdcu_usb_init(&prm);               /* a refusal is reported by the timer entry */
    if (!have_tsc) rdcu_pit_leave();
    return 0;
}

u32 __cdecl ent_selftest(struct rdcu_test *t)
{
    u32 here, i, n, ok;
    volatile u32 *pool, *alias, *alias2;
    if (!have_tsc) rdcu_pit_enter();
    t->run = t->failed = 0;
    tests_run++;

    /* the stack: this frame inside the image's stack, the stack below it unused */
    here = (u32)&here;
    t->esp = here;
    t->stack_lo = RDCU_HDR[10];
    t->stack_hi = RDCU_HDR[8];
    t->stack_used = rdcu_stack_used(t->stack_lo, t->stack_hi, STACK_FILL);
    t->run |= RDCU_T_STACK;
    if (here < t->stack_lo || here >= t->stack_hi || t->stack_used >= t->stack_hi - t->stack_lo)
        t->failed |= RDCU_T_STACK;

    /* initialized data as linked */
    t->run |= RDCU_T_DATA;
    if (data_word != 0x52444355UL || data_str[0] != 'R' || data_str[7] != 'E' || data_str[8])
        t->failed |= RDCU_T_DATA;

    /* BSS zeroed by the shell's loader, at the first call */
    if (tests_run == 1) {
        t->run |= RDCU_T_BSS;
        for (i = 0; i < ARRAY_SIZE(bss_area); i++)
            if (bss_area[i]) t->failed |= RDCU_T_BSS;
    }

    /* the pool: the pattern written through the core window and read back */
    pool = (volatile u32 *)prm.pool_lin;
    n = prm.pool_size / 4;
    t->run |= RDCU_T_POOL;
    rdcu_heap_head_keep();
    for (i = 0; i < n; i++) pool[i] = (i * 4) ^ RDCU_PATTERN;
    for (ok = 1, i = 0; i < n; i++)
        if (pool[i] != ((i * 4) ^ RDCU_PATTERN)) ok = 0;
    t->pool_bytes = ok ? prm.pool_size : 0;
    if (!ok) t->failed |= RDCU_T_POOL;

    /* a second mapping of the pool's first and last pages in the register window
       (WINUSB's plat_mmio): the pattern seen there, and a write there seen through
       the core window. Those two pages, not the whole pool as WINUSB maps it: the
       register window has 1,024 pages, which a pool past 4 MB would not fit and
       which the controllers' registers need after this test; the last page lies
       past 80400000h, through the core window's second page table, once the image
       and its pool pass 4 MB (design record 0042, section 3.3). The pool is whole
       pages, 3 MB at least (rdcuinit.inc, /POOL:n). */
    t->run |= RDCU_T_MAP;
    alias = (volatile u32 *)plat_mmio(prm.pool_phys, 4096);
    alias2 = n >= 1024 ? (volatile u32 *)plat_mmio(prm.pool_phys + (n - 1024) * 4, 4096) : 0;
    t->map_lin = (u32)alias;
    if (!alias || !alias2) {
        t->failed |= RDCU_T_MAP;
    } else {
        for (ok = 1, i = 0; i < 1024; i++)
            if (alias[i] != ((i * 4) ^ RDCU_PATTERN)
                || alias2[i] != (((n - 1024 + i) * 4) ^ RDCU_PATTERN)) ok = 0;
        alias2[1023] = 0x12345678UL;
        if (pool[n - 1] != 0x12345678UL) ok = 0;
        alias2[1023] = ((n - 1) * 4) ^ RDCU_PATTERN;
        if (pool[n - 1] != (((n - 1) * 4) ^ RDCU_PATTERN)) ok = 0;
        if (!ok) t->failed |= RDCU_T_MAP;
    }
    /* the shell reads the pattern back through the XMS driver after this entry: the
       header goes back at the timer entry's first call */
    heap_head_owed = 1;

    /* the clock: the counter over a 1 ms stall within a factor of two of its
       calibration; without a counter, the PIT clock's 1 ms stall between 1 and
       2 ms by its own readings; without either, PIT channel 0 counting */
    t->run |= RDCU_T_CLOCK;
    t->khz = have_tsc ? tsc_per_ms : 0;
    if (have_tsc) {
        /* the best of three: under an emulator a pause of its thread inside the
           stall shows as a long one (read in the third milestone's record); a
           clock that is wrong fails all three */
        u32 a, b, k, best = 0xFFFFFFFFUL;
        for (k = 0; k < 3; k++) {
            a = rdtsc_lo();
            plat_udelay(1000);
            b = rdtsc_lo();
            if (b - a < best) best = b - a;
            if (best >= tsc_per_ms / 2 && best <= tsc_per_ms * 2) break;
        }
        t->clock_delta = best;
        if (t->clock_delta < tsc_per_ms / 2 || t->clock_delta > tsc_per_ms * 2)
            t->failed |= RDCU_T_CLOCK;
    } else if (rdcu_pit_ok()) {
        u32 a, b, k, best = 0xFFFFFFFFUL;
        for (k = 0; k < 3; k++) {       /* the best of three, as above */
            a = rdcu_pit_clk();
            rdcu_pit_stall(1000);
            b = rdcu_pit_clk();
            if (b - a < best) best = b - a;
            if (best >= RDCU_PIT_KHZ && best <= 2 * RDCU_PIT_KHZ) break;
        }
        t->clock_delta = best;
        if (t->clock_delta < RDCU_PIT_KHZ || t->clock_delta > 2 * RDCU_PIT_KHZ)
            t->failed |= RDCU_T_CLOCK;
    } else {
        u16 c0, c1;
        u32 k;
        outb(0x43, 0x00);
        c0 = (u16)(inb(0x40) | (inb(0x40) << 8));
        for (k = 0; k < 100000UL; k++) cpu_pause();
        outb(0x43, 0x00);
        c1 = (u16)(inb(0x40) | (inb(0x40) << 8));
        t->clock_delta = (u16)(c0 - c1);
        if (c0 == c1) t->failed |= RDCU_T_CLOCK;
    }
    t->ms = rdcu_ms();

    /* the shell's data, by the linear address it gave: its count of init calls */
    t->run |= RDCU_T_SHELL;
    t->calls_seen = shell->calls[0];
    if (t->calls_seen != 1) t->failed |= RDCU_T_SHELL;

    rdcu_log("core: self-test: checks run ");
    rdcu_logx(t->run);
    rdcu_log(", failed ");
    rdcu_logx(t->failed);
    rdcu_log("; ESP ");
    rdcu_logx(t->esp);
    rdcu_log(", stack used ");
    rdcu_logu(t->stack_used);
    rdcu_log(" of ");
    rdcu_logu(t->stack_hi - t->stack_lo);
    rdcu_log(" bytes; ");
    rdcu_logu(t->pool_bytes);
    rdcu_log(" bytes of the pool written and read back; second mapping at ");
    rdcu_logx(t->map_lin);
    rdcu_log("; clock delta ");
    rdcu_logu(t->clock_delta);
    rdcu_log(" over 1 ms; ");
    rdcu_logu(t->ms);
    rdcu_log(" ms\n");
    if (!have_tsc) rdcu_pit_leave();
    return t->failed;
}

/* ---- the timer entry: the USB part is rdcuusb.c's (record 0002, section 4.3) ---- */
u32 __cdecl ent_timer(u32 arg)
{
    u32 r, wait = 0;
    timer_calls++;
    if (!inited) return RDCU_TR_IDLE;
    if (heap_head_owed) {
        heap_head_owed = 0;
        rdcu_heap_head_back();
    }
    if ((arg & 0xFF) == RDCU_TA_BIOSUSB)
        return rdcu_mode != RDCU_MODE_DOS ? RDCU_TR_IDLE :
               rdcu_bios_usb() ? RDCU_TR_BIOSUSB_USED : RDCU_TR_BIOSUSB_NONE;
    if ((arg & 0xFF) == RDCU_TA_HO_MEDIA)
        return rdcu_mode == RDCU_MODE_DOS ? rdcu_ho_media(arg >> 8) : RDCU_TR_IDLE;
    if ((arg & 0xFF) == RDCU_TA_HO_SNAPSHOT)
        return rdcu_mode == RDCU_MODE_DOS ? rdcu_ho_snapshot(arg >> 8) : RDCU_TR_IDLE;
    if ((arg & 0xFF) == RDCU_TA_HO_DMA)
        return rdcu_mode == RDCU_MODE_DOS ? rdcu_ho_dma(arg >> 8) : RDCU_TR_IDLE;
    if ((arg & 0xFF) == RDCU_TA_HO_MEMORY)
        return rdcu_mode == RDCU_MODE_DOS ? rdcu_ho_memory(arg >> 8) : RDCU_TR_IDLE;
    if ((arg & 0xFF) == RDCU_TA_HO_CLASSIFY)
        return rdcu_mode == RDCU_MODE_DOS ? rdcu_ho_classify(arg >> 8) : RDCU_TR_IDLE;
    if ((arg & 0xFF) == RDCU_TA_HO_DECLINED)
        return rdcu_mode == RDCU_MODE_DOS ? rdcu_ho_declined(arg >> 8) : RDCU_TR_IDLE;
    if ((arg & 0xFF) == RDCU_TA_HO_NOTICE) {
        r = rdcu_mode == RDCU_MODE_DOS ? rdcu_ho_notice(arg >> 8) : RDCU_TR_IDLE;
        if (r != RDCU_TR_HO_WAIT) return r;
        wait = r;                       /* the worker makes the start in this call, as in a poll */
    }
    if (arg == RDCU_TA_BACK) {          /* a poll, then the answer (rdcuback.c) */
        if (!have_tsc) rdcu_pit_enter();
        (void)rdcu_usb_timer(arg);    /* a reason of its own: none of a hook's work */
        r = rdcu_usb_back();
        if (!have_tsc) rdcu_pit_leave();
        return r;
    }
    if (!have_tsc) {
        rdcu_pit_enter();
        /* the real-time clock's cross-check, on the PIT path only (record 0002,
           section 4.22): told of a start; tried only from the hooks, never from
           a device request, an INT 13h transfer, INIT's boot loop or a stop */
        if (rdcu_pit_ok() && arg == RDCU_TA_START) rdcu_rtc_start();
        if (rdcu_pit_ok() && arg == RDCU_TA_HOOK && shell->irqstk_lin) {
            const volatile u16 *stk = (const volatile u16 *)shell->irqstk_lin;
            rdcu_rtc_poll(shell->poll_from & 0xFF, stk[0], stk[1]);
        }
    }
    r = rdcu_usb_timer(arg);
    if (!have_tsc) rdcu_pit_leave();
    return wait ? wait : r;
}

/* UsbShutdown's result: 0, or USB_ERR_DMAKEPT (-10), on which the shell keeps
   the XMS block (record 0002, section 4.13), or 1 where a controller's hand-back to
   the BIOS was not made, which the shell's hold reads (record 0051, section 4.1) */
u32 __cdecl ent_shutdown(u32 arg)
{
    u32 r;
    (void)arg;
    if (!have_tsc) rdcu_pit_enter();
    rdcu_log("core: shut down after ");
    rdcu_logu(timer_calls);
    rdcu_log(" timer calls\n");
    r = (u32)rdcu_usb_shutdown();
    if (!have_tsc) rdcu_pit_leave();
    inited = 0;
    return r;
}
