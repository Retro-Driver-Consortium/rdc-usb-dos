/* hidemodel.c - src/dos/rdcuos.c's table of the controllers this driver
   leaves to another driver or to the BIOS (design record 0008, sections 2.1,
   3.1 and 4.1; section 10 as built).

   Written new in rdc-usb-dos; test code, not a driver of this project. Built
   for the build host with Open Watcom 2 and rdc-usb-core's src/include, with
   rdcuos.c and rdcuirq.c themselves, as poolmodel.c is, and run by
   scripts\build.ps1 -Target src; a failure stops the build. The services of
   rdcuos.c that are not the table's are linked against the stubs below and
   never called.

   What it checks:

   - rdcu_hc_parse: lists of one to sixteen locations read, in either case;
     a list with no digit, too many digits, a device past 1Fh, a function past
     7, a missing or wrong separator, a comma at an end, a blank, or more than
     the most it may hold, refused whole;
   - rdcu_hide_plan on a machine of ICH9's two EHCI with three UHCI
     companions each, a qemu-xhci, PIIX3's UHCI and a multi-function device
     of a UHCI and an OHCI with no EHCI: with no block, nothing left; /NOHC
     on an EHCI, its group left; on a companion alone, not obeyed, noted;
     /HC on one controller, the rest left; on a companion, its group taken;
     /HC and /NOHC on one group, left, noted; a list that cannot be read,
     every controller left; locations no
     controller answers, noted; more controllers than the table holds while
     the block names any (an EHCI past the table's end among them), refused,
     and not while it names none; the block without its magic, ignored;
   - the block's layout: each field at the offset the shell's hcsw gives it
     (rdcuinit.inc), and its size;
   - /NOMSC's check (record 0008, section 4.3): rdcu_edd_pci_usb reading an
     EDD 3.0 device path of host bus PCI and interface USB, and refusing a
     wrong size, key, length, checksum, host bus, interface, slot or
     function; the plan leaving each group the BIOS names for a USB disk, only
     with /NOMSC, after /NOHC's and before /HC's, a /HC naming
     one not obeyed and noted, the note where the BIOS names none, and the
     refusal of more controllers than the table holds while it names any;
   - rdcu_hide_dword: a function left reads RDCU_HIDE_ID at offset 0, its
     header type as found at 0Eh, all ones elsewhere, its interrupt line as
     found only for the interrupt table; the function's own space read only
     for those two dwords;
   - a walk of the bus as rdc-usb-core's discovery makes it (its usbdisc.c,
     UsbInit: identity, class, header type), through the same answer
     rdcu_pci_read gives: a controller left is never seen, and the other
     functions of a multi-function device whose function 0 is left still
     are;
   - why, for RDCU_FN_HCS (section 10.9): rdcu_hc_why with no block and
     with each of /NOUHCI to /NOXHCI, the table's reason before the type's,
     /HC and a list that cannot be read; and
     rdcu_hide_group, a companion's EHCI, an EHCI's and a lone controller's
     own, and a location with no controller;
   - the disk DOS started from not read (record 0002, section 4.12's option
     (b)): rdcu_hide_boot with no block, no flag and no magic; the boot
     disk's controller and its group left, a controller left already keeping
     its reason, /HC's sharpened or not obeyed; no device path, a path not
     USB and a location with no controller answered 1. */
#include <stdio.h>
#include <stddef.h>
#include <string.h>
#include <stdarg.h>
#include "rdcuhost.h"
#include "rdcucpu.h"
#include "rdcutest.h"
#include "rdcuirq.h"

/* rdc-usb-function-drivers' formatter, which rdcuos.c's rdcu_logf calls: never called here */
int RdcuClUtFormatV(char *buf, int size, const char *fmt, va_list ap)
{
    (void)fmt;
    (void)ap;
    if (size > 0) buf[0] = 0;
    return 0;
}

static u32 checks, failures;

static void check(int ok, const char *what, u32 v)
{
    checks++;
    if (!ok) {
        failures++;
        if (failures <= 60) printf("  FAIL %s (%lx)\n", what, v);
    }
}

/* ---- the services rdcuos.c calls that the table does not: never called here ---- */
u32 rdcu_opts;
u32 rdcu_own;
volatile u32 rdcu_work_wake;
void rdcu_log(const char *s) { (void)s; }
void rdcu_logu(u32 v) { (void)v; }
void rdcu_logx(u32 v) { (void)v; }
u32 rdcu_ms(void) { return 0; }
void rdcu_udelay(u32 us) { (void)us; }
int rdcu_on_work_stack(void) { return 1; }
int rdcu_budget_spent(void) { return 0; }
void rdcu_park(u32 not_before, void *ev) { (void)not_before; (void)ev; }
void rdcu_inline_poll(void) {}
void *plat_mmio(u32 phys, u32 len) { (void)len; return (void *)phys; }

#define BDF(b, d, f) (((u32)(b) << 8) | ((u32)(d) << 3) | (u32)(f))

/* ---- the notes ---- */
static struct { u32 ev, a, b; } notes[64];
static u32 nnotes;
static void note(u32 ev, u32 a, u32 b)
{
    if (nnotes < 64) {
        notes[nnotes].ev = ev;
        notes[nnotes].a = a;
        notes[nnotes].b = b;
    }
    nnotes++;
}
static int noted(u32 ev, u32 a, u32 b)
{
    u32 i;
    for (i = 0; i < nnotes && i < 64; i++)
        if (notes[i].ev == ev && notes[i].a == a && notes[i].b == b) return 1;
    return 0;
}

/* ---- the parse ---- */
static void parse_ok(const char *s, int n, u32 first, u32 last)
{
    u16 out[RDCU_HIDE_LIST];
    int r = rdcu_hc_parse(s, out, RDCU_HIDE_LIST);
    check(r == n, s, (u32)r);
    if (r == n && n > 0) {
        check(out[0] == first, s, out[0]);
        check(out[n - 1] == last, s, out[n - 1]);
    }
}

static void parse_tests(void)
{
    static const char *const bad[] = { "", ",", "00:1d.7,", ",00:1d.7", "00:1d", "00:1d.", "001:1d.7", "00:01d.7",
        "00:1d.77", "00:20.0", "00:1d.8", "00-1d.7", "00:1d:7", "00:1d.7 ", " 00:1d.7", "00:1d.7,,00:1a.7",
        "0g:1d.7", "00:1d.7;00:1a.7", ":1d.7", "00:.7" };
    char many[RDCU_HCSW_TEXT * 2];
    u16 out[RDCU_HIDE_LIST];
    u32 i;
    int k;
    parse_ok("00:1d.7", 1, BDF(0, 0x1d, 7), BDF(0, 0x1d, 7));
    parse_ok("0:5.0", 1, BDF(0, 5, 0), BDF(0, 5, 0));
    parse_ok("ff:1f.7", 1, BDF(0xff, 0x1f, 7), BDF(0xff, 0x1f, 7));
    parse_ok("FF:1F.7", 1, BDF(0xff, 0x1f, 7), BDF(0xff, 0x1f, 7));
    parse_ok("00:1d.7,00:1a.0,02:00.0", 3, BDF(0, 0x1d, 7), BDF(2, 0, 0));
    for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) check(rdcu_hc_parse(bad[i], out, RDCU_HIDE_LIST) == -1, bad[i], i);
    check(rdcu_hc_parse(NULL, out, RDCU_HIDE_LIST) == -1, "NULL", 0);
    /* sixteen locations read; seventeen refused */
    many[0] = 0;
    for (k = 0; k < 16; k++) sprintf(many + strlen(many), "%s00:%02x.0", k ? "," : "", k);
    parse_ok(many, 16, BDF(0, 0, 0), BDF(0, 15, 0));
    strcat(many, ",00:10.0");
    check(rdcu_hc_parse(many, out, RDCU_HIDE_LIST) == -1, "seventeen locations", 0);
    check(rdcu_hc_parse("00:01.0,00:02.0", out, 1) == -1, "more than max", 0);
}

/* ---- the machine ---- */
#define E1  BDF(0, 0x1d, 7)
#define U10 BDF(0, 0x1d, 0)
#define U11 BDF(0, 0x1d, 1)
#define U12 BDF(0, 0x1d, 2)
#define E2  BDF(0, 0x1a, 7)
#define U20 BDF(0, 0x1a, 0)
#define U21 BDF(0, 0x1a, 1)
#define U22 BDF(0, 0x1a, 2)
#define X1  BDF(0, 0x05, 0)
#define P1  BDF(0, 0x01, 2)
#define M0  BDF(0, 0x07, 0)     /* a multi-function device: UHCI at 0, OHCI at 1, no EHCI */
#define M1  BDF(0, 0x07, 1)
static const u32 machine[] = {
    P1 | 0x00UL << 16, X1 | 0x30UL << 16, M0 | 0x00UL << 16, M1 | 0x10UL << 16,
    U20 | 0x00UL << 16, U21 | 0x00UL << 16, U22 | 0x00UL << 16, E2 | 0x20UL << 16,
    U10 | 0x00UL << 16, U11 | 0x00UL << 16, U12 | 0x00UL << 16, E1 | 0x20UL << 16,
};
#define NM (sizeof(machine) / sizeof(machine[0]))

static struct rdcu_hcsw blk;
static struct rdcu_hide t;

static void block(u32 given, const char *hc, const char *nohc)
{
    memset(&blk, 0, sizeof(blk));
    blk.magic = RDCU_HCSW_MAGIC;
    blk.given = given;
    strcpy(blk.hc, hc);
    strcpy(blk.nohc, nohc);
}

static u32 why(u32 bdf)
{
    u32 i;
    for (i = 0; i < t.n; i++)
        if (t.hc[i].bdf == bdf) return t.hc[i].why;
    return 0xFF;
}

static void plan(const struct rdcu_hcsw *in)
{
    nnotes = 0;
    rdcu_hide_plan(&t, in, machine, NM, note);
}

/* the controllers of a set left with w, every other taken; the count */
static void expect(const char *what, const u32 *set, u32 nset, u32 w)
{
    u32 i, j, inset;
    char buf[160];
    for (i = 0; i < NM; i++) {
        u32 b = machine[i] & 0xFFFF;
        inset = 0;
        for (j = 0; j < nset; j++)
            if (set[j] == b) inset = 1;
        sprintf(buf, "%s: %02lx:%02lx.%lu", what, b >> 8, (b >> 3) & 31, b & 7);
        check(why(b) == (inset ? w : RDCU_HW_TAKEN), buf, why(b));
    }
    sprintf(buf, "%s: the count left", what);
    check(t.hidden == nset, buf, t.hidden);
    check(t.n == NM, "every controller in the table", t.n);
}

static void plan_tests(void)
{
    static const u32 g1[] = { E1, U10, U11, U12 }, g1x[] = { E1, U10, U11, U12, X1 };
    static const u32 all_but_x[] = { P1, M0, M1, U20, U21, U22, E2, U10, U11, U12, E1 };
    static const u32 all_but_g1[] = { P1, X1, M0, M1, U20, U21, U22, E2 };
    static const u32 p1[] = { P1 }, m0[] = { M0 }, all[] = { P1, X1, M0, M1, U20, U21, U22, E2, U10, U11, U12, E1 };
    u32 i, big[40];

    /* the groups */
    plan(NULL);
    for (i = 0; i < t.n; i++) {
        u32 b = t.hc[i].bdf, g = t.hc[i].group;
        if (b == U10 || b == U11 || b == U12) check(g == E1, "a companion of 1d.7 in its group", g);
        else if (b == U20 || b == U21 || b == U22) check(g == E2, "a companion of 1a.7 in its group", g);
        else check(g == b, "a controller with no EHCI on its device alone", g);
    }
    expect("no block", NULL, 0, 0);
    check(nnotes == 0, "no block: no note", nnotes);
    block(0, "", "");
    blk.magic = 0;
    plan(&blk);
    expect("a block without its magic", NULL, 0, 0);
    block(0, "", "");
    plan(&blk);
    expect("a block with no switch", NULL, 0, 0);
    memset(blk.reserved, 0xFF, sizeof(blk.reserved));
    plan(&blk);
    expect("reserved bytes do not select controllers", NULL, 0, 0);

    /* /NOHC */
    block(RDCU_HCSW_NOHC, "", "00:1d.7");
    plan(&blk);
    expect("/NOHC on an EHCI", g1, 4, RDCU_HW_NOHC);
    block(RDCU_HCSW_NOHC, "", "00:1D.0");
    plan(&blk);
    expect("/NOHC on a companion alone", NULL, 0, 0);
    check(noted(RDCU_HN_COMPANION, U10, E1), "the companion's note", nnotes);
    block(RDCU_HCSW_NOHC, "", "00:1d.0,00:1d.7");
    plan(&blk);
    expect("/NOHC on a companion and its EHCI", g1, 4, RDCU_HW_NOHC);
    check(!noted(RDCU_HN_COMPANION, U10, E1), "no companion note where the EHCI is named too", nnotes);
    block(RDCU_HCSW_NOHC, "", "00:01.2");
    plan(&blk);
    expect("/NOHC on a UHCI with no EHCI", p1, 1, RDCU_HW_NOHC);
    block(RDCU_HCSW_NOHC, "", "00:07.0");
    plan(&blk);
    expect("/NOHC on function 0 of a device with no EHCI", m0, 1, RDCU_HW_NOHC);
    block(RDCU_HCSW_NOHC, "", "00:09.0,00:1d.7");
    plan(&blk);
    expect("/NOHC naming a location with no controller", g1, 4, RDCU_HW_NOHC);
    check(noted(RDCU_HN_NOMATCH, BDF(0, 9, 0), RDCU_HCSW_NOHC), "the location's note", nnotes);

    /* /HC */
    block(RDCU_HCSW_HC, "00:05.0", "");
    plan(&blk);
    expect("/HC on the xHCI", all_but_x, 11, RDCU_HW_NOTHC);
    block(RDCU_HCSW_HC, "00:1d.1", "");
    plan(&blk);
    expect("/HC on a companion", all_but_g1, 8, RDCU_HW_NOTHC);
    check(noted(RDCU_HN_HCGROUP, U11, E1), "the group's note", nnotes);
    block(RDCU_HCSW_HC, "00:1d.7,00:1d.1", "");
    plan(&blk);
    expect("/HC on an EHCI and a companion", all_but_g1, 8, RDCU_HW_NOTHC);
    check(!noted(RDCU_HN_HCGROUP, U11, E1), "no group note where the EHCI is named too", nnotes);
    block(RDCU_HCSW_HC, "00:09.0", "");
    plan(&blk);
    expect("/HC naming only a location with no controller", all, 12, RDCU_HW_NOTHC);
    check(noted(RDCU_HN_NOMATCH, BDF(0, 9, 0), RDCU_HCSW_HC), "the location's note", nnotes);

    /* both */
    block(RDCU_HCSW_HC | RDCU_HCSW_NOHC, "00:1d.7,00:05.0", "00:1d.7");
    plan(&blk);
    check(why(E1) == RDCU_HW_NOHC && why(U12) == RDCU_HW_NOHC, "/HC and /NOHC on one EHCI: left", why(E1));
    check(why(X1) == RDCU_HW_TAKEN, "/HC and /NOHC: the other /HC controller taken", why(X1));
    check(why(P1) == RDCU_HW_NOTHC, "/HC and /NOHC: a controller neither names left", why(P1));
    check(noted(RDCU_HN_BOTH, E1, 0), "the note of both", nnotes);
    block(RDCU_HCSW_HC | RDCU_HCSW_NOHC, "00:1d.2", "00:1d.7");
    plan(&blk);
    check(why(U12) == RDCU_HW_NOHC, "/HC on a companion, /NOHC on its EHCI: left", why(U12));
    check(noted(RDCU_HN_BOTH, U12, 0), "the note of both, by the group", nnotes);
    block(RDCU_HCSW_HC | RDCU_HCSW_NOHC, "00:05.0", "00:1d.7");
    plan(&blk);
    check(why(E1) == RDCU_HW_NOHC, "/NOHC's reason before /HC's, for the log", why(E1));
    check(why(E2) == RDCU_HW_NOTHC, "/HC's reason for a group /NOHC does not name", why(E2));

    /* a list that cannot be read */
    block(RDCU_HCSW_NOHC, "", "00:1d.7,");
    plan(&blk);
    expect("/NOHC's list unreadable", all, 12, RDCU_HW_BADSW);
    check(noted(RDCU_HN_BADSW, 0, RDCU_HCSW_NOHC), "the unreadable list's note", nnotes);
    block(RDCU_HCSW_HC, "", "");
    plan(&blk);
    expect("/HC with no list", all, 12, RDCU_HW_BADSW);
    check(noted(RDCU_HN_BADSW, 0, RDCU_HCSW_HC), "the empty list's note", nnotes);
    block(RDCU_HCSW_HC | RDCU_HCSW_NOHC, "00:05.0", "00:1d.7 ");
    plan(&blk);
    expect("one list readable, the other not", all, 12, RDCU_HW_BADSW);
    /* a list given but not marked given is not read */
    block(0, "", "00:1d.7");
    plan(&blk);
    expect("a list not marked given", NULL, 0, 0);

    /* more controllers than the table holds */
    for (i = 0; i < 40; i++) big[i] = BDF(1, i & 31, i >> 5) | 0x30UL << 16;
    block(RDCU_HCSW_HC, "01:00.0", "");
    nnotes = 0;
    rdcu_hide_plan(&t, &blk, big, 40, note);
    check(t.n == RDCU_HIDE_MAX && t.more == 8, "the table's room, the rest counted", t.more);
    check(rdcu_hide_refuse(&t, &blk, 40), "more than the table with /HC: refused", 0);
    block(RDCU_HCSW_NOHC, "", "01:00.0");
    rdcu_hide_plan(&t, &blk, big, RDCU_HIDE_MAX, note);
    check(!rdcu_hide_refuse(&t, &blk, RDCU_HIDE_MAX), "the table full, none past it: not refused", 0);
    check(rdcu_hide_refuse(&t, &blk, RDCU_HIDE_MAX + 1), "one past the table with /NOHC: refused", 0);
    block(0, "", "");
    rdcu_hide_plan(&t, &blk, big, RDCU_HIDE_MAX, note);
    check(!rdcu_hide_refuse(&t, &blk, 40), "more than the table, the block naming none: not refused", 0);
    check(!rdcu_hide_refuse(&t, NULL, 40), "more than the table, no block: not refused", 0);
    /* an EHCI group across the table's end: its companions in, its EHCI past it */
    for (i = 0; i < RDCU_HIDE_MAX - 3; i++) big[i] = BDF(2, i, 0) | 0x30UL << 16;
    big[RDCU_HIDE_MAX - 3] = BDF(0, 0x1d, 0);
    big[RDCU_HIDE_MAX - 2] = BDF(0, 0x1d, 1);
    big[RDCU_HIDE_MAX - 1] = BDF(0, 0x1d, 2);
    big[RDCU_HIDE_MAX] = E1 | 0x20UL << 16;
    block(RDCU_HCSW_NOHC, "", "00:1d.7");
    rdcu_hide_plan(&t, &blk, big, RDCU_HIDE_MAX + 1, note);
    check(rdcu_hide_refuse(&t, &blk, RDCU_HIDE_MAX + 1), "an EHCI past the table, its companions in: refused", 0);
    /* the global table and its lookup */
    block(RDCU_HCSW_NOHC, "", "00:05.0");
    rdcu_hide_plan(&rdcu_hide, &blk, machine, NM, NULL);
    check(rdcu_hide_why(X1) == RDCU_HW_NOHC, "rdcu_hide_why: the one left", rdcu_hide_why(X1));
    check(rdcu_hide_why(E1) == RDCU_HW_TAKEN, "rdcu_hide_why: one taken", rdcu_hide_why(E1));
    check(rdcu_hide_why(BDF(9, 9, 1)) == RDCU_HW_TAKEN, "rdcu_hide_why: no controller", 0);
    (void)g1x;
}

/* ---- why, for RDCU_FN_HCS (record 0008, section 10.9) ---- */
static void why_tests(void)
{
    rdcu_opts = 0;
    rdcu_hide_plan(&rdcu_hide, NULL, machine, NM, NULL);
    check(rdcu_hc_why(X1, 0x30) == RDCU_HW_TAKEN, "why: no block, no switch: taken", rdcu_hc_why(X1, 0x30));
    rdcu_opts = OPT_NOUHCI;
    check(rdcu_hc_why(P1, 0x00) == RDCU_HW_TYPESW, "why: /NOUHCI, the table leaving none: a UHCI by its type",
          rdcu_hc_why(P1, 0x00));
    check(rdcu_hc_why(M1, 0x10) == RDCU_HW_TAKEN, "why: /NOUHCI: an OHCI taken", rdcu_hc_why(M1, 0x10));
    check(rdcu_hc_why(E1, 0x20) == RDCU_HW_TAKEN, "why: /NOUHCI: an EHCI taken", rdcu_hc_why(E1, 0x20));
    rdcu_opts = OPT_NOOHCI | OPT_NOEHCI | OPT_NOXHCI;
    check(rdcu_hc_why(M1, 0x10) == RDCU_HW_TYPESW, "why: /NOOHCI", rdcu_hc_why(M1, 0x10));
    check(rdcu_hc_why(E1, 0x20) == RDCU_HW_TYPESW, "why: /NOEHCI", rdcu_hc_why(E1, 0x20));
    check(rdcu_hc_why(X1, 0x30) == RDCU_HW_TYPESW, "why: /NOXHCI", rdcu_hc_why(X1, 0x30));
    check(rdcu_hc_why(P1, 0x00) == RDCU_HW_TAKEN, "why: /NOOHCI to /NOXHCI: a UHCI taken", rdcu_hc_why(P1, 0x00));
    check(rdcu_hc_why(X1, 0x31) == RDCU_HW_TAKEN, "why: an interface no switch names", rdcu_hc_why(X1, 0x31));
    /* the table's reason before the type's */
    block(RDCU_HCSW_NOHC, "", "00:05.0");
    rdcu_hide_plan(&rdcu_hide, &blk, machine, NM, NULL);
    check(rdcu_hc_why(X1, 0x30) == RDCU_HW_NOHC, "why: /NOHC and /NOXHCI on one: /NOHC", rdcu_hc_why(X1, 0x30));
    check(rdcu_hc_why(E1, 0x20) == RDCU_HW_TYPESW, "why: /NOHC elsewhere, /NOEHCI: the type", rdcu_hc_why(E1, 0x20));
    rdcu_opts = 0;
    block(RDCU_HCSW_HC, "00:05.0", "");
    rdcu_hide_plan(&rdcu_hide, &blk, machine, NM, NULL);
    check(rdcu_hc_why(X1, 0x30) == RDCU_HW_TAKEN, "why: /HC names it", rdcu_hc_why(X1, 0x30));
    check(rdcu_hc_why(U11, 0x00) == RDCU_HW_NOTHC, "why: /HC names none of its group", rdcu_hc_why(U11, 0x00));
    block(RDCU_HCSW_NOHC, "", "00:1d");
    rdcu_hide_plan(&rdcu_hide, &blk, machine, NM, NULL);
    check(rdcu_hc_why(X1, 0x30) == RDCU_HW_BADSW, "why: a list that cannot be read", rdcu_hc_why(X1, 0x30));
    /* the groups, for a companion's EHCI */
    check(rdcu_hide_group(U11) == E1, "group: a companion of 1d.7", rdcu_hide_group(U11));
    check(rdcu_hide_group(U22) == E2, "group: a companion of 1a.7", rdcu_hide_group(U22));
    check(rdcu_hide_group(E1) == E1, "group: an EHCI its own", rdcu_hide_group(E1));
    check(rdcu_hide_group(M1) == M1, "group: an OHCI with no EHCI its own", rdcu_hide_group(M1));
    check(rdcu_hide_group(BDF(9, 9, 1)) == BDF(9, 9, 1), "group: no controller there", rdcu_hide_group(BDF(9, 9, 1)));
    memset(&rdcu_hide, 0, sizeof(rdcu_hide));
    rdcu_opts = 0;
}

/* ---- design record 0017, section 10.5 (question 788): the hand-over's lists and the
   controllers they leave off ---- */
static void hand_tests(void)
{
    u16 l[RDCU_HAND_MAX + 2];
    u32 n = 0, i;
    struct rdcu_hand h;
    check(sizeof(h) == RDCU_HAND_SIZE && (u32)((char *)&h.n_out - (char *)&h) == 40 &&
          (u32)((char *)&h.out[0] - (char *)&h) == 44 && (u32)((char *)&h.secs_lo - (char *)&h) == 76 &&
          (u32)((char *)&h.key - (char *)&h) == 84 && (u32)((char *)&h.nbios - (char *)&h) == 88 &&
          (u32)((char *)&h.bios[0] - (char *)&h) == 92, "hand: the block's layout, as both shells lay it out", sizeof(h));
    memset(l, 0, sizeof(l));
    n = rdcu_hand_add(l, n, X1);
    n = rdcu_hand_add(l, n, E1);
    n = rdcu_hand_add(l, n, X1);
    check(n == 2 && l[0] == X1 && l[1] == E1, "hand: a location added once, in order", n);
    for (i = 0; i < 20; i++) n = rdcu_hand_add(l, n, BDF(1, i, 0));
    check(n == RDCU_HAND_MAX && l[RDCU_HAND_MAX] == 0 && l[RDCU_HAND_MAX - 1] == BDF(1, 13, 0),
          "hand: the list full at its 16, nothing past it", n);
    check(rdcu_hand_add(l, 40, E2) == RDCU_HAND_MAX, "hand: a count past the list read as full", 0);
    /* the out list of a stop: in carried, then the controllers left off, not proven, or fenced */
    {
        u16 in2[2], out[RDCU_HAND_MAX];
        struct rdcu_hand_hc hc[4];
        u32 k;
        memset(hc, 0, sizeof(hc));
        hc[0].bdf = (u16)X1;
        hc[1].bdf = (u16)E1;
        hc[1].off = 1;
        hc[2].bdf = (u16)U10;
        hc[2].kept = 1;
        hc[3].bdf = (u16)M0;
        in2[0] = (u16)P1;
        in2[1] = (u16)E1;
        memset(out, 0, sizeof(out));
        k = rdcu_hand_out(out, in2, 2, hc, 4, 0);
        check(k == 3 && out[0] == P1 && out[1] == E1 && out[2] == U10,
              "hand: out holds in, then the one left off and the one not proven, once each", k);
        memset(out, 0, sizeof(out));
        k = rdcu_hand_out(out, in2, 2, hc, 4, 1);
        check(k == 5 && out[0] == P1 && out[1] == E1 && out[2] == X1 && out[3] == U10 && out[4] == M0,
              "hand: a stop past its bound fenced them all: every controller in out", k);
        memset(out, 0, sizeof(out));
        k = rdcu_hand_out(out, in2, 0, hc, 1, 0);
        check(k == 0, "hand: nothing left off: out empty", k);
    }
    /* the table's controllers left off by the list: read and never written, a reason of their own */
    rdcu_opts = 0;
    rdcu_hide_plan(&rdcu_hide, NULL, machine, NM, NULL);
    check(rdcu_hide_inherit(&rdcu_hide, X1) == 1 && rdcu_hide.hidden == 1 && rdcu_hc_why(X1, 0x30) == RDCU_HW_LOADER,
          "hand: a controller of the list left off", rdcu_hide.hidden);
    check(rdcu_hide_inherit(&rdcu_hide, X1) == 0 && rdcu_hide.hidden == 1, "hand: listed twice, counted once",
          rdcu_hide.hidden);
    check(rdcu_hide_inherit(&rdcu_hide, BDF(9, 9, 1)) == 0 && rdcu_hide.hidden == 1,
          "hand: a location with no controller: nothing", rdcu_hide.hidden);
    check(rdcu_hc_why(E1, 0x20) == RDCU_HW_TAKEN && rdcu_hc_why(U10, 0x00) == RDCU_HW_TAKEN,
          "hand: the others taken, a companion's group not left with it", rdcu_hc_why(E1, 0x20));
    block(RDCU_HCSW_NOHC, "", "00:05.0");
    rdcu_hide_plan(&rdcu_hide, &blk, machine, NM, NULL);
    check(rdcu_hide_inherit(&rdcu_hide, X1) == 0 && rdcu_hc_why(X1, 0x30) == RDCU_HW_NOHC && rdcu_hide.hidden == 1,
          "hand: one left already keeps its reason", rdcu_hide.hidden);
    check(rdcu_hide_inherit(&rdcu_hide, M1) == 1 && rdcu_hide.hidden == 2 && rdcu_hc_why(M1, 0x10) == RDCU_HW_LOADER,
          "hand: and another of the list left beside it", rdcu_hide.hidden);
    memset(&rdcu_hide, 0, sizeof(rdcu_hide));
    block(0, "", "");
}

/* ---- the block's layout, as the shell lays it out (rdcuinit.inc, hcsw) ---- */
static void layout_tests(void)
{
    check(offsetof(struct rdcu_hcsw, given) == 4, "hcsw: given at +4", (u32)offsetof(struct rdcu_hcsw, given));
    check(offsetof(struct rdcu_hcsw, xhci) == 8 && sizeof(((struct rdcu_hcsw *)0)->xhci[0]) == 12 &&
          offsetof(struct rdcu_hcsw, xhci[1].given) == 24, "hcsw: the xHCI rule switches at +8 and +20",
          (u32)offsetof(struct rdcu_hcsw, xhci));
    check(offsetof(struct rdcu_hcsw, reserved) == 32, "hcsw: reserved at +32",
          (u32)offsetof(struct rdcu_hcsw, reserved));
    check(offsetof(struct rdcu_hcsw, hc) == 40, "hcsw: hc at +40", (u32)offsetof(struct rdcu_hcsw, hc));
    check(offsetof(struct rdcu_hcsw, nohc) == 136, "hcsw: nohc at +136", (u32)offsetof(struct rdcu_hcsw, nohc));
    check(offsetof(struct rdcu_hcsw, edd) == 232, "hcsw: edd at +232", (u32)offsetof(struct rdcu_hcsw, edd));
    check(offsetof(struct rdcu_hcsw, boot) == 776, "hcsw: boot at +776", (u32)offsetof(struct rdcu_hcsw, boot));
    check(sizeof(struct rdcu_hcsw) == RDCU_HCSW_SIZE, "hcsw: its size", (u32)sizeof(struct rdcu_hcsw));
    check(offsetof(struct rdcu_params, hcsw_lin) == 84, "params: hcsw_lin at +84, after api_lin",
          (u32)offsetof(struct rdcu_params, hcsw_lin));
}

/* ---- /NOMSC's check: an EDD 3.0 device path ---- */
static void edd_put(u8 *e, u32 bus, u32 slot, u32 fn)
{
    u32 i;
    u8 sum = 0;
    memset(e, 0, 68);
    e[0] = 0x42;                /* the size the BIOS returns */
    e[0x1E] = 0xDD;
    e[0x1F] = 0xBE;
    e[0x20] = 0x24;
    memcpy(e + 0x24, "PCI ", 4);
    memcpy(e + 0x28, "USB     ", 8);
    e[0x30] = (u8)bus;
    e[0x31] = (u8)slot;
    e[0x32] = (u8)fn;
    for (i = 0x1E; i < 0x41; i++) sum = (u8)(sum + e[i]);
    e[0x41] = (u8)(0 - sum);
}

static void edd_fix(u8 *e)
{
    u32 i;
    u8 sum = 0;
    for (i = 0x1E; i < 0x41; i++) sum = (u8)(sum + e[i]);
    e[0x41] = (u8)(0 - sum);
}

static void edd_tests(void)
{
    u8 e[68];
    u16 b = 0;
    static const u32 g1[] = { E1, U10, U11, U12 };
    u32 i, big[40];

    edd_put(e, 0, 0x1d, 7);
    check(rdcu_edd_pci_usb(e, &b) && b == E1, "EDD: PCI 00:1d.7, USB", b);
    edd_put(e, 2, 0x1f, 7);
    check(rdcu_edd_pci_usb(e, &b) && b == BDF(2, 0x1f, 7), "EDD: PCI 02:1f.7", b);
    edd_put(e, 0, 5, 0);
    e[0x27] = 0;
    edd_fix(e);
    check(rdcu_edd_pci_usb(e, &b) && b == X1, "EDD: PCI padded with a zero", b);
    edd_put(e, 0, 5, 0);
    e[0] = 0x1E;
    check(rdcu_edd_pci_usb(e, &b), "EDD: the size 1Eh the specification returns", 0);
    edd_put(e, 0, 5, 0);
    e[0] = 0x1A;
    check(!rdcu_edd_pci_usb(e, &b), "EDD: a size below 1Eh", 0);
    edd_put(e, 0, 5, 0);
    e[0x1E] = 0xDE;
    check(!rdcu_edd_pci_usb(e, &b), "EDD: no key", 0);
    edd_put(e, 0, 5, 0);
    e[0x20] = 0x2C;
    edd_fix(e);
    check(!rdcu_edd_pci_usb(e, &b), "EDD: a length not 24h", 0);
    edd_put(e, 0, 5, 0);
    e[0x41] ^= 1;
    check(!rdcu_edd_pci_usb(e, &b), "EDD: a wrong checksum", 0);
    edd_put(e, 0, 5, 0);
    memcpy(e + 0x24, "ISA ", 4);
    edd_fix(e);
    check(!rdcu_edd_pci_usb(e, &b), "EDD: host bus ISA", 0);
    edd_put(e, 0, 5, 0);
    e[0x27] = 'X';
    edd_fix(e);
    check(!rdcu_edd_pci_usb(e, &b), "EDD: host bus PCIX", 0);
    edd_put(e, 0, 5, 0);
    memcpy(e + 0x28, "ATA     ", 8);
    edd_fix(e);
    check(!rdcu_edd_pci_usb(e, &b), "EDD: interface ATA", 0);
    edd_put(e, 0, 5, 0);
    e[0x2B] = 'X';
    edd_fix(e);
    check(!rdcu_edd_pci_usb(e, &b), "EDD: interface USBX", 0);
    edd_put(e, 0, 0x20, 0);
    check(!rdcu_edd_pci_usb(e, &b), "EDD: a slot past 1Fh", 0);
    edd_put(e, 0, 5, 8);
    check(!rdcu_edd_pci_usb(e, &b), "EDD: a function past 7", 0);
    memset(e, 0, sizeof(e));
    check(!rdcu_edd_pci_usb(e, &b), "EDD: no answer (size 0)", 0);

    /* the plan */
    block(RDCU_HCSW_NOMSC, "", "");
    edd_put(blk.edd[1], 0, 0x1d, 1);    /* BIOS disk 81h on a companion */
    plan(&blk);
    expect("/NOMSC, the BIOS's USB disk on a companion: its group left", g1, 4, RDCU_HW_NOMSC);
    check(noted(RDCU_HN_EDD, U11, 0x81), "the EDD note", nnotes);
    check(t.edd == 1, "the EDD count", t.edd);
    block(0, "", "");
    edd_put(blk.edd[1], 0, 0x1d, 1);
    plan(&blk);
    expect("no /NOMSC: the EDD buffers not read", NULL, 0, 0);
    block(RDCU_HCSW_NOMSC, "", "");
    edd_put(blk.edd[0], 0, 0x1d, 7);
    edd_put(blk.edd[2], 0, 0x1d, 7);    /* two disks on one controller: one location */
    edd_put(blk.edd[3], 0, 9, 0);       /* no controller there */
    plan(&blk);
    expect("/NOMSC, two disks on the EHCI", g1, 4, RDCU_HW_NOMSC);
    check(t.edd == 2, "the EDD count, each location once", t.edd);
    check(noted(RDCU_HN_EDDNOMATCH, BDF(0, 9, 0), 0), "the EDD location's note", nnotes);
    block(RDCU_HCSW_NOMSC, "", "");
    plan(&blk);
    expect("/NOMSC, the BIOS names none", NULL, 0, 0);
    check(noted(RDCU_HN_EDDNONE, 0, 0), "the note where the BIOS names none", nnotes);
    block(RDCU_HCSW_NOMSC | RDCU_HCSW_HC, "00:1d.7,00:05.0", "");
    edd_put(blk.edd[0], 0, 0x1d, 7);
    plan(&blk);
    check(why(E1) == RDCU_HW_NOMSC && why(U10) == RDCU_HW_NOMSC, "/HC on the BIOS's USB disk's EHCI: left", why(E1));
    check(noted(RDCU_HN_HCNOMSC, E1, 0), "the /HC not obeyed note for /NOMSC", nnotes);
    check(why(X1) == RDCU_HW_TAKEN && why(P1) == RDCU_HW_NOTHC, "/HC with /NOMSC: the rest as /HC says", why(P1));
    block(RDCU_HCSW_NOMSC | RDCU_HCSW_HC, "00:05.0", "");
    edd_put(blk.edd[0], 0, 0x1d, 7);
    plan(&blk);
    check(why(E1) == RDCU_HW_NOMSC, "/NOMSC's reason before /HC's, for the log", why(E1));
    block(RDCU_HCSW_NOMSC | RDCU_HCSW_NOHC, "", "00:1d.7");
    edd_put(blk.edd[0], 0, 0x1d, 7);
    plan(&blk);
    check(why(E1) == RDCU_HW_NOHC, "/NOHC's reason before /NOMSC's", why(E1));
    block(RDCU_HCSW_NOMSC | RDCU_HCSW_NOHC, "", "00:1d.7,");
    edd_put(blk.edd[0], 0, 5, 0);
    plan(&blk);
    check(why(X1) == RDCU_HW_BADSW && t.hidden == NM, "/NOMSC with a list that cannot be read: every one left", why(X1));
    /* more controllers than the table: refused while the EDD check names one, not with /NOMSC alone */
    for (i = 0; i < 40; i++) big[i] = BDF(1, i & 31, i >> 5) | 0x30UL << 16;
    block(RDCU_HCSW_NOMSC, "", "");
    edd_put(blk.edd[0], 1, 0, 0);
    rdcu_hide_plan(&t, &blk, big, RDCU_HIDE_MAX, note);
    check(rdcu_hide_refuse(&t, &blk, 40), "more than the table, the EDD check naming one: refused", 0);
    block(RDCU_HCSW_NOMSC, "", "");
    rdcu_hide_plan(&t, &blk, big, RDCU_HIDE_MAX, note);
    check(!rdcu_hide_refuse(&t, &blk, 40), "more than the table, /NOMSC naming none: not refused", 0);
}

/* ---- the disk DOS started from not read (record 0002, section 4.12's option (b)) ---- */
static void boot_tests(void)
{
    static const u32 g1[] = { E1, U10, U11, U12 };
    const u32 boot_ehci = BDF(1, 0, 0);
    u32 big[RDCU_HIDE_MAX], i;

    /* no block, no flag, or no magic: nothing */
    block(RDCU_HCSW_BOOT, "", "");
    edd_put(blk.boot, 0, 0x1d, 7);
    rdcu_hide_plan(&t, &blk, machine, NM, NULL);
    blk.magic = 0;
    check(rdcu_hide_boot(&t, &blk) == 0 && t.hidden == 0, "boot: no magic", t.hidden);
    block(0, "", "");
    rdcu_hide_plan(&t, &blk, machine, NM, NULL);
    check(rdcu_hide_boot(&t, &blk) == 0 && t.hidden == 0, "boot: no flag", t.hidden);
    rdcu_hide_plan(&t, NULL, machine, NM, NULL);
    check(rdcu_hide_boot(&t, NULL) == 0 && t.hidden == 0, "boot: no block", t.hidden);

    /* the boot disk's controller, and its group, left */
    block(RDCU_HCSW_BOOT, "", "");
    edd_put(blk.boot, 0, 0x1d, 7);
    rdcu_hide_plan(&t, &blk, machine, NM, NULL);
    check(rdcu_hide_boot(&t, &blk) == 0, "boot: on the EHCI", 0);
    expect("boot: the EHCI's group left", g1, 4, RDCU_HW_BOOTDISK);
    rdcu_hide = t;
    check(rdcu_hc_why(E1, 0x20) == RDCU_HW_BOOTDISK, "boot: why names the boot disk", rdcu_hc_why(E1, 0x20));
    memset(&rdcu_hide, 0, sizeof(rdcu_hide));
    block(RDCU_HCSW_BOOT, "", "");
    edd_put(blk.boot, 0, 0x1d, 1);
    rdcu_hide_plan(&t, &blk, machine, NM, NULL);
    check(rdcu_hide_boot(&t, &blk) == 0 && why(E1) == RDCU_HW_BOOTDISK && why(U12) == RDCU_HW_BOOTDISK &&
          why(E2) == RDCU_HW_TAKEN, "boot: a companion, its group left", why(E1));
    check(t.hidden == 4, "boot: four left, a companion's", t.hidden);

    /* the scan kept the EHCI but ran out of room before its companion */
    for (i = 0; i < RDCU_HIDE_MAX - 1; i++) big[i] = BDF(0, i, 0) | 0x30UL << 16;
    big[RDCU_HIDE_MAX - 1] = boot_ehci | 0x20UL << 16;
    block(RDCU_HCSW_BOOT, "", "");
    edd_put(blk.boot, 1, 0, 0);
    rdcu_hide_plan(&t, &blk, big, RDCU_HIDE_MAX, NULL);
    check(rdcu_hide_boot(&t, &blk) == 0 && why(boot_ehci) == RDCU_HW_BOOTDISK,
          "boot: full table with none past it", why(boot_ehci));
    rdcu_hide_plan(&t, &blk, big, RDCU_HIDE_MAX, NULL);
    t.more = 1;                         /* the scan counted the companion at 01:00.1 */
    check(rdcu_hide_boot(&t, &blk) == 1 && t.hidden == 0, "boot: companion past the table", t.hidden);
    blk.given = 0;
    check(rdcu_hide_boot(&t, &blk) == 0 && t.hidden == 0, "boot: table overflow without the flag", t.hidden);

    /* no path, a path not USB, or a location with no controller: 1, nothing hidden */
    block(RDCU_HCSW_BOOT, "", "");
    rdcu_hide_plan(&t, &blk, machine, NM, NULL);
    check(rdcu_hide_boot(&t, &blk) == 1 && t.hidden == 0, "boot: no device path", t.hidden);
    block(RDCU_HCSW_BOOT, "", "");
    edd_put(blk.boot, 0, 0x1d, 7);
    memcpy(blk.boot + 0x28, "ATA     ", 8);
    edd_fix(blk.boot);
    rdcu_hide_plan(&t, &blk, machine, NM, NULL);
    check(rdcu_hide_boot(&t, &blk) == 1 && t.hidden == 0, "boot: a path that is not USB", t.hidden);
    block(RDCU_HCSW_BOOT, "", "");
    edd_put(blk.boot, 0, 9, 0);
    rdcu_hide_plan(&t, &blk, machine, NM, NULL);
    check(rdcu_hide_boot(&t, &blk) == 1 && t.hidden == 0, "boot: no controller there", t.hidden);

    /* The boot disk's controller is left even when /HC names it. */
    block(RDCU_HCSW_BOOT | RDCU_HCSW_HC, "00:05.0", "");
    edd_put(blk.boot, 0, 0x1d, 7);
    rdcu_hide_plan(&t, &blk, machine, NM, NULL);
    check(why(E1) == RDCU_HW_NOTHC, "boot: /HC named elsewhere: left before", why(E1));
    rdcu_hide_boot(&t, &blk);
    check(why(E1) == RDCU_HW_BOOTDISK, "boot: /HC's reason sharpened", why(E1));
    block(RDCU_HCSW_BOOT | RDCU_HCSW_HC, "00:1d.7", "");
    edd_put(blk.boot, 0, 0x1d, 7);
    rdcu_hide_plan(&t, &blk, machine, NM, NULL);
    check(why(E1) == RDCU_HW_TAKEN, "boot: /HC names it: taken before", why(E1));
    rdcu_hide_boot(&t, &blk);
    check(why(E1) == RDCU_HW_BOOTDISK && why(U12) == RDCU_HW_BOOTDISK && why(E2) == RDCU_HW_NOTHC &&
          t.hidden == NM, "boot: /HC not obeyed for it, the rest still /HC's", why(E1));

    /* a group already left by /NOHC keeps its reason */
    block(RDCU_HCSW_BOOT | RDCU_HCSW_NOHC, "", "00:1d.7");
    edd_put(blk.boot, 0, 0x1d, 7);
    rdcu_hide_plan(&t, &blk, machine, NM, NULL);
    rdcu_hide_boot(&t, &blk);
    check(why(E1) == RDCU_HW_NOHC && t.hidden == 4, "boot: /NOHC's reason kept", why(E1));

    memset(&t, 0, sizeof(t));
    block(0, "", "");
}

/* ---- the answer to reads, and a walk as discovery makes it ---- */
static u8 space[256][256];      /* functions of bus 0 by dev << 3 | fn: 256 bytes each */
static u32 rd_calls, rd_offs;

static u32 rd_space(u32 bdf, u32 off)
{
    const u8 *s = space[bdf & 0xFF];
    rd_calls++;
    rd_offs |= 1UL << (off >> 2 & 31);
    return s[off] | (u32)s[off + 1] << 8 | (u32)s[off + 2] << 16 | (u32)s[off + 3] << 24;
}

/* rdcu_pci_read's own lines, on the model (rdcuos.c) */
static u32 os_read(u32 bus, u32 dev, u32 fn, u32 off, int size)
{
    u32 bdf = (bus << 8) | (dev << 3) | fn, v;
    if (bus != 0) return 0xFFFFFFFFUL;
    v = rdcu_hide.hidden && rdcu_hide_why(bdf) ? rdcu_hide_dword(bdf, off, rd_space, 0) : rd_space(bdf, off & 0xFC);
    v >>= (off & 3) * 8;
    if (size == 1) v &= 0xFF;
    else if (size == 2) v &= 0xFFFF;
    return v;
}

static void fn_put(u32 dev, u32 fn, u32 id, u32 cls, u32 hdr, u32 line)
{
    u8 *s = space[(dev << 3) | fn];
    memset(s, 0x11, 256);
    s[0] = (u8)id;
    s[1] = (u8)(id >> 8);
    s[2] = (u8)(id >> 16);
    s[3] = (u8)(id >> 24);
    s[8] = 0x02;
    s[9] = (u8)cls;
    s[10] = (u8)(cls >> 8);
    s[11] = (u8)(cls >> 16);
    s[0x0E] = (u8)hdr;
    s[0x3C] = (u8)line;
    s[0x3D] = 1;
}

static void walk_tests(void)
{
    u32 dev, fn, seen[64], nseen = 0, i, v;
    int saw_m0 = 0, saw_m1 = 0, saw_x = 0;
    memset(space, 0xFF, sizeof(space));
    fn_put(0x05, 0, 0x000D1B36UL, 0x0C0330UL, 0x00, 11);           /* the xHCI, left below */
    fn_put(0x07, 0, 0x70208086UL, 0x0C0300UL, 0x80, 10);           /* a multi-function device: its 0 left */
    fn_put(0x07, 1, 0x70218086UL, 0x0C0310UL, 0x00, 10);
    fn_put(0x01, 0, 0x70008086UL, 0x060100UL, 0x80, 0);            /* PIIX3: the ISA bridge, then its UHCI */
    fn_put(0x01, 2, 0x70208086UL, 0x0C0300UL, 0x00, 11);
    block(RDCU_HCSW_NOHC, "", "00:05.0,00:07.0");
    rdcu_hide_plan(&rdcu_hide, &blk, machine, NM, NULL);

    /* the answer */
    rd_calls = rd_offs = 0;
    check(rdcu_hide_dword(X1, 0, rd_space, 0) == RDCU_HIDE_ID, "offset 0: RDCU_HIDE_ID", 0);
    check(rdcu_hide_dword(X1, 2, rd_space, 0) == RDCU_HIDE_ID, "offset 2: the same dword", 0);
    v = rdcu_hide_dword(M0, 0x0C, rd_space, 0);
    check(((v >> 16) & 0xFF) == 0x80 && (v | 0x00FF0000UL) == 0xFFFFFFFFUL, "the header type as found, the rest ones", v);
    check(rdcu_hide_dword(X1, 0x08, rd_space, 0) == 0xFFFFFFFFUL, "the class: all ones", 0);
    check(rdcu_hide_dword(X1, 0x10, rd_space, 0) == 0xFFFFFFFFUL, "a BAR: all ones", 0);
    check(rdcu_hide_dword(X1, 0x3C, rd_space, 0) == 0xFFFFFFFFUL, "the line, for the core: all ones", 0);
    check((rdcu_hide_dword(X1, 0x3C, rd_space, 1) & 0xFF) == 11, "the line, for the interrupt table: as found", 0);
    check(rdcu_hide_dword(X1, 0xC0, rd_space, 1) == 0xFFFFFFFFUL, "the legacy register: all ones", 0);
    check(rd_calls == 2 && rd_offs == ((1UL << 3) | (1UL << 15)), "the space read at 0Ch and 3Ch only", rd_offs);
    check(os_read(0, 5, 0, 0, 2) == 0xFFFF && os_read(0, 5, 0, 2, 2) == 0x0001, "rdcu_pci_read's words of the identity", 0);
    check(os_read(0, 7, 0, 0x0E, 1) == 0x80, "rdcu_pci_read's header type byte", 0);
    check(os_read(0, 7, 1, 0, 4) == 0x70218086UL, "a function taken reads as it is", 0);

    /* a walk as discovery makes it */
    for (dev = 0; dev < 32; dev++)
        for (fn = 0; fn < 8; fn++) {
            u32 id = os_read(0, dev, fn, 0, 4), cls;
            if (id == 0xFFFFFFFFUL || id == 0) {
                if (fn == 0) break;
                continue;
            }
            if (id != RDCU_HIDE_ID) {
                cls = os_read(0, dev, fn, 8, 4) >> 8;
                if ((cls >> 8) == 0x0C03 && nseen < 64) seen[nseen++] = BDF(0, dev, fn);
            }
            if (fn == 0 && !(os_read(0, dev, 0, 0x0E, 1) & 0x80)) break;
        }
    for (i = 0; i < nseen; i++) {
        if (seen[i] == M0) saw_m0 = 1;
        if (seen[i] == M1) saw_m1 = 1;
        if (seen[i] == X1) saw_x = 1;
    }
    check(!saw_x, "the walk: the xHCI left is not seen", 0);
    check(!saw_m0, "the walk: function 0 left is not seen", 0);
    check(saw_m1, "the walk: function 1 of the device whose 0 is left is seen", 0);
    check(nseen == 2, "the walk: the two controllers taken, 01.2 and 07.1", nseen);
}

int main(void)
{
    printf("hidemodel: rdcuos.c's table of the controllers left (design record 0008)\n");
    parse_tests();
    plan_tests();
    layout_tests();
    edd_tests();
    boot_tests();
    walk_tests();
    why_tests();
    hand_tests();
    printf("hidemodel: %lu checks, %lu failures\n", checks, failures);
    return failures ? 1 : 0;
}
