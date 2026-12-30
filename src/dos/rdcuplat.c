/* rdcuplat.c - RDCUCORE.BIN: the log's port output, the clock and stall from the time
   stamp counter, the register window's mapping and the counter's calibration against
   the PIT.

   Adapted from WINUSB 1.2's src/dos/platdos.c (https://github.com/ages2001/WINUSB,
   commit 931b07fed072d1234be0c9c70c0760d43a746722), which carries no notice of its
   own; arrived on the author's grant as docs/legal-provenance.md records it (D3, D23).
   Kept: scr_putc and plat_screen (the log on the text screen, /S), plat_putc,
   bios_ticks, plat_ms, plat_udelay, plat_mmio, plat_rm, pit0 and calibrate, and the
   lines that open COM1 and the screen, as plat_log_open (design record 0002, section
   4.10), with the edits scripts/arrival/dos-ranges.json lists (no C library, the
   window not grown, the linkage of what rdcutest.c sets); the rest of platdos.c, which
   serves WINUSB's own core through its plat_ seam, is not carried (D28). The core runs
   in 32-bit ring 0 protected mode entered by RDCUDOS.SYS (raw or VCPI) with interrupts
   disabled for each call. Linear layout: 0-4 MB conventional memory as DOS sees it,
   80000000h the core window (page directory, page tables, image, pool), C0000000h the
   register window (design record 0002, sections 2 and 4.1). */
#include "rdcucpu.h"
#include "rdcutest.h"


#define CORE_WIN    0x80000000UL
#define PT_MMIO     ((u32 *)(CORE_WIN + 0x3000))
#define MMIO_BASE   0xC0000000UL


u32 tsc_per_ms, tsc_per_us;
u64 tsc_base;
u32 ms_base;
static int mmio_next;
u16 com_port;

static int scr_on;

/* /S: the log also goes to the text screen (BIOS data area cursor, scrolling), so a hang
   on a machine without a serial port shows its last step */
static void scr_putc(char c)
{
    volatile u8 *bda = (volatile u8 *)0x400;
    volatile u16 *vram;
    u8 mode = bda[0x49], page = bda[0x62];
    u32 cols = *(volatile u16 *)(bda + 0x4A), rows = (u32)bda[0x84] + 1, col, row, i, pos;
    u16 crtc;
    if (mode != 2 && mode != 3 && mode != 7) return;
    if (cols < 40 || cols > 132 || page > 7) return;
    if (rows < 25 || rows > 60) rows = 25;
    vram = (volatile u16 *)((mode == 7 ? 0xB0000UL : 0xB8000UL) + *(volatile u16 *)(bda + 0x4E));
    col = bda[0x50 + page * 2];
    row = bda[0x51 + page * 2];
    if (row >= rows) row = rows - 1;
    if (c == '\r') {
        col = 0;
    } else if (c == '\n') {
        row++;
    } else {
        vram[row * cols + col] = (u16)(0x0700 | (u8)c);
        if (++col >= cols) {
            col = 0;
            row++;
        }
    }
    if (row >= rows) {
        for (i = 0; i < (rows - 1) * cols; i++) vram[i] = vram[i + cols];
        for (i = 0; i < cols; i++) vram[(rows - 1) * cols + i] = 0x0720;
        row = rows - 1;
    }
    bda[0x50 + page * 2] = (u8)col;
    bda[0x51 + page * 2] = (u8)row;
    crtc = *(volatile u16 *)(bda + 0x63);
    if (crtc != 0x3D4 && crtc != 0x3B4) return;
    pos = row * cols + col + (*(volatile u16 *)(bda + 0x4E) >> 1);
    outb(crtc, 0x0E);
    outb((u16)(crtc + 1), (u8)(pos >> 8));
    outb(crtc, 0x0F);
    outb((u16)(crtc + 1), (u8)pos);
}

/* Design record 0002, section 4.11: writes dropped as done, said on the screen. In video
   memory, as the log of /S: no BIOS or DOS call, and nothing in the resident shell. A text
   screen alone, by the BIOS's mode, so nothing is drawn over Windows' or a program's graphics;
   a Hercules card's graphics leave that mode at 7 and are not told from text. */
int plat_lost_say(int letter)
{
    static const char a[] = "\r\nDrive ", b[] = ": was changed. Some data was not written.\r\n";
    u8 mode = *(volatile u8 *)0x449;
    const char *s;
    if (mode != 2 && mode != 3 && mode != 7) return 0;
    /* scr_putc draws nothing with these: still owed */
    if (*(volatile u16 *)0x44A < 40 || *(volatile u16 *)0x44A > 132 || *(volatile u8 *)0x462 > 7) return 0;
    for (s = a; *s; s++) scr_putc(*s);
    scr_putc((char)letter);
    for (s = b; *s; s++) scr_putc(*s);
    return 1;
}

void plat_screen(int on)
{
    scr_on = on;
}

void plat_putc(char c)
{
    if (c == '\n') plat_putc('\r');
    rdcu_log_keep(c);
    if (scr_on) scr_putc(c);
    if (com_port) {
        int i;
        for (i = 0; i < 20000 && !(inb((u16)(com_port + 5)) & 0x20); i++) ;
        outb(com_port, (u8)c);
    } else {
        outb(0xE9, (u8)c);
    }
}

u32 bios_ticks(void)
{
    return *(volatile u32 *)0x46C;
}

/* milliseconds from the TSC. The BIOS tick count is not usable: timer interrupts are
   lost while the core runs with interrupts disabled. */
u32 plat_ms(void)
{
    union { u64 v; u32 w[2]; } d;
    d.v = rdtsc64() - tsc_base;
    /* the quotient modulo 2^32, as WINUSB's cast of it: rdcu_div64 saturates, which
       would hold the clock at 2^32 - 1 ms (49.7 days) after the base (record 0002,
       section 4.43) */
    d.w[1] %= tsc_per_ms;
    return ms_base + rdcu_div64(d.v, tsc_per_ms);
}

void plat_udelay(u32 us)
{
    u32 t0 = rdtsc_lo(), want;
    /* at least us by the calibrated rate, the count rounded up and held below 2^32:
       us x tsc_per_us, its rate truncated to whole counts a microsecond, was short by
       that truncation, 1.5 per cent at 59.9 MHz in the model (record 0002, section
       4.43) */
    want = rdcu_muldiv(us, tsc_per_ms, 1000);
    if (want != 0xFFFFFFFFUL) want++;
    while (rdtsc_lo() - t0 < want) cpu_pause();
}

/* mappings already made are reused (the core probes the hardware again after Windows) */
static struct { u32 first, pages, lin; } mmio_map[64];
static int mmio_nmap;
static u32 *mmio_pt[4];
static int mmio_npt = 1;

void *plat_mmio(u32 phys, u32 len)
{
    u32 first = phys & ~4095UL, pages, i, lin;
    pages = ((phys + len + 4095) & ~4095UL) - first;
    pages >>= 12;
    for (i = 0; i < (u32)mmio_nmap; i++)
        if (first >= mmio_map[i].first &&
            (first - mmio_map[i].first) / 4096UL + pages <= mmio_map[i].pages)
            return (void *)(mmio_map[i].lin + (first - mmio_map[i].first) + (phys & 4095));
    /* the window grows by page tables from the pool (4 MB each, 16 MB in all) */
    if (!mmio_pt[0]) mmio_pt[0] = PT_MMIO;
    if ((u32)mmio_next + pages > (u32)mmio_npt * 1024UL) {
        rdcu_log("dos: MMIO window full\n");
        return NULL;
    }
    lin = MMIO_BASE + mmio_next * 4096UL;
    for (i = 0; i < pages; i++) {
        u32 k = (u32)mmio_next + i;
        mmio_pt[k >> 10][k & 1023] = (first + i * 4096UL) | 0x1B;    /* present, rw, PWT, PCD */
    }
    mmio_next += pages;
    reload_cr3();
    if (mmio_nmap < (int)ARRAY_SIZE(mmio_map)) {
        mmio_map[mmio_nmap].first = first;
        mmio_map[mmio_nmap].pages = pages;
        mmio_map[mmio_nmap++].lin = lin;
    }
    return (void *)(lin + (phys & 4095));
}

void *plat_rm(u32 segoff)
{
    return (void *)(((segoff >> 16) << 4) + (segoff & 0xFFFF));
}


/* PIT channel 0 count (latched) */
static u16 pit0(void)
{
    u8 lo, hi;
    outb(0x43, 0x00);
    lo = inb(0x40);
    hi = inb(0x40);
    return (u16)(lo | (hi << 8));
}

/* TSC calibration against PIT channel 2 (10 ms one-shot). Where its output never shows in
   port 61h, channel 0 (the timer tick, always running) is counted instead. */
static u32 cal_once(void)
{
    u32 t0, t1, n = 0;
    u8 v = inb(0x61);
    outb(0x61, (u8)((v & ~0x02) | 0x01));
    outb(0x43, 0xB0);                   /* ch2, lobyte/hibyte, mode 0 */
    outb(0x42, (u8)(11932 & 0xFF));
    /* the counter read before the count's second byte starts the count, and below
       before channel 0's first read: whatever stops this code between them then
       lengthens the reading, which the shorter kept passes over (record 0002,
       section 4.43) */
    t0 = rdtsc_lo();
    outb(0x42, (u8)(11932 >> 8));
    while (!(inb(0x61) & 0x20) && ++n < 500000UL) ;
    t1 = rdtsc_lo();
    outb(0x61, v);
    if (n >= 500000UL) {
        u32 clocks = 0, step, pv, cv;
        u16 prev, cur;
        int sq;
        outb(0x43, 0xE2);               /* read back the status of channel 0: its mode */
        sq = ((inb(0x40) >> 1) & 3) == 3;     /* square wave: two counts per clock */
        t0 = rdtsc_lo();
        prev = pit0();
        for (n = 0; clocks < 11932UL && n < 5000000UL; n++) {
            cur = pit0();
            step = (u16)(prev - cur);
            /* the count went up (a count of 0 is 65,536): a reload, across which the
               16-bit difference is right only at the divisor 65,536. Counted is the
               count down to the reload alone, never more than passed, whatever
               stopped this code: the part after it is lost, and the reading only
               lengthens (record 0002, section 4.43) */
            pv = prev ? prev : 65536UL;
            cv = cur ? cur : 65536UL;
            if (cv > pv) step = pv;
            clocks += step >> sq;
            prev = cur;
        }
        t1 = rdtsc_lo();
        if (clocks) t1 = t0 + rdcu_muldiv(t1 - t0, 11932UL, clocks);
    }
    return t1 - t0;
}

/* The calibration: the shorter of two readings that agree within 1/16, repeated
   while they do not, at most eight readings, the shortest kept if none agree. One
   reading counts the counter from the one-shot's start to the first read of its
   output that finds it high, so anything that stops this code in between (an SMI;
   under an emulator, its thread not run, while the emulated timer goes on with
   the host's clock) lengthens that reading by the whole stop, and nothing shortens
   one. A stop of about 90 ms in the 10 ms gives the tenfold figure read in QEMU
   (record 0002, section 4.5, "Changed while built"). The readings taken and the
   spread of the last two (per mille of the longer) are logged by the init entry. */
u32 cal_reads, cal_spread, cal_agreed;
void calibrate(void)
{
    u32 a = cal_once(), b, lo, hi;
    cal_reads = 1;
    for (;;) {
        b = cal_once();
        cal_reads++;
        lo = a < b ? a : b;
        hi = a < b ? b : a;
        cal_agreed = hi - lo <= hi / 16;
        if (cal_agreed || cal_reads >= 8) break;
        a = lo;
    }
    cal_spread = hi ? rdcu_muldiv(hi - lo, 1000, hi) : 0;
    tsc_per_ms = lo / 10;
    tsc_per_us = tsc_per_ms / 1000;
    if (!tsc_per_ms) tsc_per_ms = 1;
    if (!tsc_per_us) tsc_per_us = 1;
}

/* The log's port and the screen, from the switches (design record 0002, section 4.10):
   WINUSB's lines of its init entry (platdos.c 796-801), a function here; the options
   are the init entry's parameter. */
void plat_log_open(u32 opts)
{
    if (opts & OPT_COM1) {
        com_port = 0x3F8;
        outb(0x3FB, 0x80); outb(0x3F8, 1); outb(0x3F9, 0);   /* 115200 8N1 */
        outb(0x3FB, 0x03); outb(0x3FC, 0x03); outb(0x3FA, 0xC7);
    }
    scr_on = (opts & OPT_SCREEN) != 0;
}
