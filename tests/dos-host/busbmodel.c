/* busbmodel.c - the host test of src/dos/rdcubusb.c: whether the BIOS uses a USB controller
 * (design record 0010, section 19.8). The model gives the configuration space, the register
 * windows and the I/O ports; each case sets up to two functions and asks.
 *
 * Test code, not a driver of this project; written new in rdc-usb-dos. Exit code 1 and a
 * line with FAILED for each case that does not answer as it must.
 */
#include <stdio.h>
#include <string.h>

typedef unsigned short u16;
typedef unsigned long u32;

unsigned long rdcu_bios_usb(void);

#define BAR 0xFEB00000UL
#define IO 0xC100U

struct fn {
    u32 bdf, cls, cmd, bar, barhi, multi;
    u32 legat, legsup;          /* a capability in configuration space (EHCI) */
    u32 reg[0x4000];            /* the window, 64 KB */
    u16 usbcmd, usbsts;         /* UHCI */
};

static struct fn f[2];
static unsigned nf;
static u32 last;
static int nomap, checks, fails;

unsigned long rdcu_plt_pci_last(void) { return last; }

unsigned long rdcu_plt_cfg_read(unsigned long bdf, unsigned long off, unsigned long len)
{
    unsigned i;
    u32 v = 0;

    for (i = 0; i < nf && f[i].bdf != bdf; i++) ;
    if (i == nf) return len == 4 ? 0xFFFFFFFFUL : len == 2 ? 0xFFFFUL : 0xFFUL;
    if (off == 0) v = 0x12348086UL;
    else if (off == 4) v = f[i].cmd;
    else if (off == 8) v = f[i].cls << 8;
    else if (off == 0x0E) v = f[i].multi ? 0x80 : 0;
    else if (off == 0x10 || off == 0x20) v = f[i].bar;
    else if (off == 0x14) v = f[i].barhi;
    else if (f[i].legat && off == f[i].legat) v = f[i].legsup;
    return len == 4 ? v : len == 2 ? v & 0xFFFF : v & 0xFF;
}

volatile void *rdcu_plt_map(unsigned long phys, unsigned long len)
{
    unsigned i;

    if (nomap) return 0;
    for (i = 0; i < nf; i++)
        if ((f[i].bar & ~0xFUL) == phys && len <= sizeof(f[i].reg)) return f[i].reg;
    return 0;
}

unsigned long rdcu_plt_rd32(volatile void *base, unsigned long off)
{
    return ((volatile u32 *)base)[off / 4];
}

u16 busb_inw(u16 port)
{
    unsigned i;

    for (i = 0; i < nf; i++) {
        if (port == (f[i].bar & 0xFFE0)) return f[i].usbcmd;
        if (port == (f[i].bar & 0xFFE0) + 2) return f[i].usbsts;
    }
    return 0xFFFF;
}

static void reset(void)
{
    memset(f, 0, sizeof(f));
    nf = 1;
    last = 0;
    nomap = 0;
}

/* a controller halted and in nobody's use; kind 0 UHCI, 1 OHCI, 2 EHCI, 3 xHCI */
static void idle(struct fn *p, int kind)
{
    p->bdf = 0x20;
    p->cls = 0x0C0300UL + (u32)kind * 0x10;
    p->cmd = kind ? 2 : 1;
    p->bar = kind ? BAR : IO | 1;
    if (kind == 0) p->usbsts = 0x20;
    if (kind == 2) {
        p->reg[0] = 0x20;                       /* CAPLENGTH */
        p->reg[2] = 0x6800;                     /* EECP 68h */
        p->reg[0x24 / 4] = 0x1000;              /* HCHalted */
        p->legat = 0x68;
        p->legsup = 1;
    }
    if (kind == 3) {
        p->reg[0] = 0x40;
        p->reg[4] = 0x2000UL << 16;             /* xECP: 8000h */
        p->reg[0x44 / 4] = 1;                   /* HCHalted */
        p->reg[0x8000 / 4] = 2 | (4 << 8);      /* a protocol capability, then USB Legacy Support */
        p->reg[0x8010 / 4] = 1;
    }
}

static void ask(const char *what, unsigned long want)
{
    unsigned long got = rdcu_bios_usb() != 0;

    checks++;
    if (got != want) {
        fails++;
        printf("busbmodel: FAILED: %s: %lu\n", what, got);
    }
}

int main(void)
{
    int k;
    char t[80];

    reset();
    nf = 0;
    ask("no controller", 0);
    last = 0xFFFFFFFFUL;
    reset();
    idle(&f[0], 0);
    f[0].usbcmd = 1;
    last = 0xFFFFFFFFUL;
    ask("no PCI BIOS", 0);
    for (k = 0; k < 4; k++) {
        reset();
        idle(&f[0], k);
        sprintf(t, "kind %d idle", k);
        ask(t, 0);
        reset();
        idle(&f[0], k);
        if (k == 0) f[0].usbcmd = 1;
        else if (k == 1) f[0].reg[1] = 0x80;                    /* operational */
        else f[0].reg[(k == 2 ? 0x20 : 0x40) / 4] = 1;          /* Run/Stop */
        sprintf(t, "kind %d running", k);
        ask(t, 1);
        f[0].cmd = k ? 1 : 2;                                   /* the other decoding alone */
        sprintf(t, "kind %d, decoding off", k);
        ask(t, 0);
        f[0].cmd = 3;
        f[0].bar = k ? 0 : 1;
        sprintf(t, "kind %d, no window", k);
        ask(t, 0);
        reset();
        idle(&f[0], k);
        if (k == 0) f[0].usbsts = 0;
        else if (k == 1) f[0].reg[1] = 0x40;                    /* resume */
        else f[0].reg[(k == 2 ? 0x24 : 0x44) / 4] = 0;          /* not halted */
        sprintf(t, "kind %d not halted", k);
        ask(t, 1);
    }
    reset();
    idle(&f[0], 1);
    f[0].reg[1] = 0xC0;
    ask("OHCI suspended", 1);
    f[0].reg[1] = 0x100;
    ask("OHCI's interrupts routed to the BIOS", 1);
    f[0].reg[1] = 0x3F;
    ask("OHCI's list enables alone, in reset", 0);
    for (k = 2; k < 4; k++) {
        reset();
        idle(&f[0], k);
        if (k == 2) f[0].legsup = 0x00010001UL;
        else f[0].reg[0x8010 / 4] = 0x00010001UL;
        sprintf(t, "kind %d owned by the BIOS", k);
        ask(t, 1);
        if (k == 2) f[0].legsup = 0x00010002UL;
        else f[0].reg[0x8010 / 4] = 0x00010003UL;
        sprintf(t, "kind %d, another capability's bit 16", k);
        ask(t, 0);
    }
    for (k = 1; k < 4; k++) {
        reset();
        idle(&f[0], k);
        f[0].reg[0] = 0xFFFFFFFFUL;
        sprintf(t, "kind %d answers all ones", k);
        ask(t, 1);
        reset();
        idle(&f[0], k);
        nomap = 1;
        sprintf(t, "kind %d not mapped", k);
        ask(t, 1);
        reset();
        idle(&f[0], k);
        f[0].bar |= 4;                                          /* 64-bit, above 4 GB */
        f[0].barhi = 1;
        if (k == 1) f[0].reg[1] = 0x80;
        else f[0].reg[(k == 2 ? 0x20 : 0x40) / 4] = 1;
        sprintf(t, "kind %d above 4 GB", k);
        ask(t, 0);
        f[0].barhi = 0;
        sprintf(t, "kind %d, 64-bit below 4 GB", k);
        ask(t, 1);
    }
    reset();
    idle(&f[0], 3);
    f[0].reg[4] = 0x4000UL << 16;                               /* a capability past the window */
    ask("xHCI's capabilities past the window", 1);
    reset();                                                    /* 80 capabilities in a row */
    idle(&f[0], 3);
    for (k = 0; k < 80; k++) f[0].reg[0x8000 / 4 + k] = 2 | (1 << 8);
    ask("xHCI's capability list not ended", 1);
    reset();                                                    /* a second function of a device */
    idle(&f[0], 0);
    idle(&f[1], 2);
    f[0].multi = 1;
    f[1].bdf = 0x27;
    f[1].reg[0x20 / 4] = 1;
    nf = 2;
    ask("a later function runs", 1);
    reset();                                                    /* a later bus */
    idle(&f[0], 0);
    f[0].bdf = 0x0120;
    f[0].usbcmd = 1;
    ask("past the last bus", 0);
    last = 1;
    ask("on the last bus", 1);
    f[0].cls = 0x010601UL;
    ask("not a USB controller", 0);
    printf("busbmodel: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
