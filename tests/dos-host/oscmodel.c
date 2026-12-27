/* oscmodel.c - src/dos/rdcuosc.c, the ASMedia ASM4242's platform USB4
   handover on DOS (design record 0034, sections 4.3 and 11.5, lane D7;
   questions 959 to 966), over rdc-usb-core's ACPI half (cm_osc.c,
   cm_oscc.c) and, where the core holds it, its SMBIOS half (cm_oscs.c,
   RDCU_OSCS defined), both built in the qemu flavour (XHCI_FLAVOUR_QEMU) so
   that the emulator's firmware build and board profile are known.

   Written new in rdc-usb-dos; test code, not a driver of this project. Built
   for the build host with rdc-usb-core's src/include and src/usb4 on the
   include path and not src/dos, and the folder of oscemu.h, which
   tests/dos-host/oscemu.py writes from the core's own host test of that half
   (usb4-emu's three SSDTs of its build 1 with --osi). The test stands for
   rdcuplt.h: a modelled physical memory (the BIOS's areas below 1 MB, the
   ACPI tables, the firmware's data region, a page inside ECAM's window),
   configuration space of a root port, the ASM4242's switch and its host
   interface, the upstream port's ECAM page with the firmware's mailbox,
   the pool, a clock in milliseconds that the work context's waits move,
   and the log. Its cases: a known build, a known board and neither, and
   each refusal on the way. A failed check prints FAILED and the run exits
   1. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <cm_osc.h>
#if defined(RDCU_OSCS)
#include <cm_oscs.h>
#endif
#include "../../src/dos/rdcuplt.h"
#include "oscemu.h"

static int fails, checks;
static const char *cas = "";
static void show(void);
#define CHECK(c, what) do { checks++; if (!(c)) { fails++; printf("FAILED %s: %s (line %d)\n", cas, what, __LINE__); show(); } } while (0)

/* ---- physical memory ---- */

#define LOW_SIZE    0x100000UL          /* 0 to 1 MB: the BIOS's areas */
#define TAB_BASE    0x7FFE0000UL        /* the ACPI tables */
#define TAB_SIZE    0x20000UL
#define CPNV_BASE   0x9FF00000UL        /* the emulator's CPNV region (its CPMCMN table) */
#define CPNV_SIZE   0x1000UL
#define P620        (CPNV_BASE + 0x200UL)   /* the firmware's USB4 table */
#define P251        (CPNV_BASE + 0x300UL)   /* its roots table */
#define ECAM_BASE   0xB0000000UL        /* MCFG: segment 0, buses 0 to 255 */
#define ECAM_HI     0xC0000000UL
#define INECAM      0xB0F00000UL        /* a page inside ECAM's window holding a table */
#define EBDA        0x9FC00UL
#define RSDP_AT     0xF0100UL
#define SMEP_AT     0xF8000UL           /* the SMBIOS entry point */
#define SMT_AT      0xF9000UL           /* its structures */
#define DATA_BYTE   0x5AUL

/* the work between two of the work context's waits: configuration reads
   and bytes of physical memory read, and the most of each between two */
static unsigned long cfg_since, bytes_since, cfg_most, bytes_most;

static unsigned char low[LOW_SIZE];
static unsigned char tab[TAB_SIZE];
static unsigned char cpnv[CPNV_SIZE];
static unsigned char inecam[0x10000];
static unsigned long peeks, peek_ecam, peek_outside;

static unsigned char *mem_at(unsigned long phys, unsigned long len)
{
    if (phys < LOW_SIZE && len <= LOW_SIZE - phys) return low + phys;
    if (phys >= TAB_BASE && phys - TAB_BASE < TAB_SIZE && len <= TAB_SIZE - (phys - TAB_BASE)) return tab + (phys - TAB_BASE);
    if (phys >= CPNV_BASE && phys - CPNV_BASE < CPNV_SIZE && len <= CPNV_SIZE - (phys - CPNV_BASE))
        return cpnv + (phys - CPNV_BASE);
    if (phys >= INECAM && phys - INECAM < sizeof(inecam) && len <= sizeof(inecam) - (phys - INECAM))
        return inecam + (phys - INECAM);
    return 0;
}

unsigned long rdcu_plt_peek(unsigned long phys, unsigned char *out, unsigned long len)
{
    unsigned char *p;
    peeks++;
    bytes_since += len;
    if (len == 0 || phys > 0xFFFFFFFFUL - len) return 0;
    if (phys < ECAM_HI && phys + len > ECAM_BASE) peek_ecam++;
    p = mem_at(phys, len);
    if (p == 0) {
        peek_outside++;
        memset(out, 0xFF, len);
        return len;
    }
    memcpy(out, p, len);
    return len;
}

/* ---- configuration space ---- */

#define L_HOST      RDCU_PLT_LOC(0, 0, 0)
#define L_ROOT      RDCU_PLT_LOC(0, 0x1C, 0)
#define L_USP0      RDCU_PLT_LOC(1, 0, 0)
#define L_USP1      RDCU_PLT_LOC(1, 0, 1)
#define L_DSP       RDCU_PLT_LOC(2, 0, 0)
#define L_NHI       RDCU_PLT_LOC(3, 0, 0)
#define NFN         6

static const unsigned long fn_loc[NFN] = { L_HOST, L_ROOT, L_USP0, L_USP1, L_DSP, L_NHI };
static unsigned char cfgs[NFN][256];
static int present[NFN];
static unsigned long usp_loc;           /* where the switch's upstream port is: L_USP0, or L_USP1 */
static unsigned long cfg_writes;

static int fidx(unsigned long loc)
{
    int i;
    for (i = 0; i < NFN; i++)
        if (fn_loc[i] == loc && present[i]) return i;
    return -1;
}

static void cput(unsigned long loc, unsigned off, unsigned long v)
{
    int i, k;
    for (i = 0; i < NFN; i++)
        if (fn_loc[i] == loc) break;
    for (k = 0; k < 4; k++) cfgs[i][off + k] = (unsigned char)(v >> (8 * k));
}

static unsigned long cget(int i, unsigned off)
{
    return (unsigned long)cfgs[i][off] | (unsigned long)cfgs[i][off + 1] << 8 | (unsigned long)cfgs[i][off + 2] << 16 |
           (unsigned long)cfgs[i][off + 3] << 24;
}

unsigned long rdcu_plt_cfg_read(unsigned long loc, unsigned long off, unsigned long len)
{
    int i = fidx(loc);
    unsigned long v;
    cfg_since++;
    if (i < 0) return len == 4 ? 0xFFFFFFFFUL : len == 2 ? 0xFFFFUL : 0xFFUL;
    v = cget(i, (unsigned)(off & ~3UL)) >> (8 * (off & 3));
    return len == 4 ? v : len == 2 ? (v & 0xFFFFUL) : (v & 0xFFUL);
}

void rdcu_plt_cfg_write(unsigned long loc, unsigned long off, unsigned long len, unsigned long val)
{
    (void)loc; (void)off; (void)len; (void)val;
    cfg_writes++;
}

unsigned long rdcu_plt_pci_last(void) { return 255; }
unsigned long rdcu_plt_pci_bios_last(void) { return 255; }

/* ---- the upstream port's ECAM page and its mailbox ---- */

static unsigned char ecam_page[16];     /* its address alone: the model answers */
static unsigned long maps, map_phys, map_len, ecam_skew, reg_bad;
static int map_fail;
static unsigned long mb_cmd, mb_reply, mb_reads, mb_writes, mb_written[8], reply_clears;
static unsigned long mb_accept_after = 3, mb_reply_after = 2, mb_answer = 0x100UL, mb_query_answer = 0x00010100UL;
static int mb_never_accept, mb_never_reply, mb_accepted;
static unsigned long mb_reply_reads;

volatile void *rdcu_plt_map(unsigned long phys, unsigned long len)
{
    maps++;
    map_phys = phys;
    map_len = len;
    return map_fail ? 0 : (volatile void *)ecam_page;
}

unsigned long rdcu_plt_rd32(volatile void *base, unsigned long off)
{
    unsigned long loc;
    if (base != (volatile void *)ecam_page) {
        reg_bad++;
        return 0xFFFFFFFFUL;
    }
    loc = (map_phys - ECAM_BASE) >> 12;
    if (off == CM_OSC_MB_CMD) {
        mb_reads++;
        if (mb_writes != 0 && !mb_never_accept && !mb_accepted && mb_reads > mb_accept_after) {
            mb_cmd &= ~0x0F00UL;
            mb_accepted = 1;
            mb_reply_reads = 0;
        }
        return mb_cmd;
    }
    if (off == CM_OSC_MB_REPLY) {
        if (mb_accepted && !mb_never_reply && ++mb_reply_reads > mb_reply_after && mb_reply == 0)
            mb_reply = (mb_written[(mb_writes - 1) & 7] & 0xFFFFUL) == CM_OSC_CMD_QUERY ? mb_query_answer : mb_answer;
        return mb_reply;
    }
    if (off < 256) return rdcu_plt_cfg_read(loc, off, 4) ^ (off == 0x18 ? ecam_skew : 0);
    reg_bad++;
    return 0xFFFFFFFFUL;
}

void rdcu_plt_wr32(volatile void *base, unsigned long off, unsigned long val)
{
    if (base != (volatile void *)ecam_page) {
        reg_bad++;
        return;
    }
    if (off == CM_OSC_MB_CMD) {
        mb_written[mb_writes++ & 7] = val;
        mb_cmd = val;                   /* its bits 11:8 read 1, busy, until accepted */
        mb_reads = 0;
        mb_accepted = 0;
        return;
    }
    if (off == CM_OSC_MB_REPLY) {
        mb_reply = val;
        mb_accepted = 0;                /* the exchange over: no reply until the next command */
        reply_clears++;
        return;
    }
    reg_bad++;
}

/* ---- the pool, the clock, the budget and the log ---- */

static long heap_live;
static unsigned long allocs, alloc_fail_at;

void *rdcu_plt_alloc(unsigned long size)
{
    allocs++;
    if (alloc_fail_at != 0 && allocs == alloc_fail_at) return 0;
    heap_live++;
    return calloc(1, size);
}

void rdcu_plt_free(void *p)
{
    if (p != 0) heap_live--;
    free(p);
}

static unsigned long now_ms = 50000UL, sleeps, sleep_ms, yields, yields_at_write;
static int budget_spent;

unsigned long rdcu_plt_ms(void) { return now_ms; }
int rdcu_plt_budget_spent(void) { return budget_spent; }

/* a second run for the same host interface, made from inside the first's
   wait once (nest_armed): the work context of another handle overtaking a
   run parked in its reads */
static int nest_armed;
static struct rdcu_osc o2;
static int said(const char *s);

static void sleep_fn(void *arg, unsigned long ms)
{
    (void)arg;
    sleeps++;
    sleep_ms += ms;
    now_ms += ms;
    if (ms == 1 && mb_writes == 0) yields++;
    if (cfg_since > cfg_most) cfg_most = cfg_since;
    if (bytes_since > bytes_most) bytes_most = bytes_since;
    cfg_since = bytes_since = 0;
    if (nest_armed && ms == 1 && said("ECAM for bus 0")) {
        nest_armed = 0;
        rdcu_osc_run(L_NHI, sleep_fn, 0, &o2);
    }
}

static char lines[512][160];
static unsigned nlines;

int rdcu_plt_log(const char *line)
{
    if (nlines < 512) {
        strncpy(lines[nlines], line, sizeof(lines[0]) - 1);
        lines[nlines][sizeof(lines[0]) - 1] = 0;
        nlines++;
    }
    return 1;
}

/* the case's log, after a failed check */
static void show(void)
{
    unsigned i;
    for (i = 0; i < nlines; i++) printf("  log: %s\n", lines[i]);
}

static int said(const char *s)
{
    unsigned i;
    for (i = 0; i < nlines; i++)
        if (strstr(lines[i], s) != NULL) return 1;
    return 0;
}

/* ---- the tables ---- */

static void put32(unsigned char *p, unsigned long v)
{
    int k;
    for (k = 0; k < 4; k++) p[k] = (unsigned char)(v >> (8 * k));
}

static void fixsum(unsigned char *p, unsigned long n, unsigned long at)
{
    unsigned char s = 0;
    unsigned long i;
    p[at] = 0;
    for (i = 0; i < n; i++) s = (unsigned char)(s + p[i]);
    p[at] = (unsigned char)(0x100 - s);
}

static void header(unsigned char *t, const char *sig, unsigned long len)
{
    memcpy(t, sig, 4);
    put32(t + 4, len);
    t[8] = 2;
    memcpy(t + 10, "RDCU  ", 6);
    memcpy(t + 16, "MODEL   ", 8);
    put32(t + 24, 1);
}

#define T_XSDT      0x0000UL
#define T_RSDT      0x0400UL
#define T_MCFG      0x0800UL
#define T_CMN       0x1000UL
#define T_DUS       0x2000UL
#define T_OSC       0x3000UL

/* the root tables' entries: MCFG, then the three SSDTs (each 0 to leave it out) */
static unsigned long ent[4];

static void roots(void)
{
    unsigned long n = 0, i;
    unsigned char *x = tab + T_XSDT, *r = tab + T_RSDT;
    for (i = 0; i < 4; i++)
        if (ent[i] != 0) {
            put32(x + 36 + 8 * n, ent[i]);
            put32(x + 40 + 8 * n, 0);
            put32(r + 36 + 4 * n, ent[i]);
            n++;
        }
    header(x, "XSDT", 36 + 8 * n);
    fixsum(x, 36 + 8 * n, 9);
    header(r, "RSDT", 36 + 4 * n);
    fixsum(r, 36 + 4 * n, 9);
}

static void rsdp_at(unsigned long at, int rev2)
{
    unsigned char *p = low + at;
    memset(p, 0, rev2 ? 36 : 20);
    memcpy(p, "RSD PTR ", 8);
    memcpy(p + 9, "RDCU  ", 6);
    p[15] = (unsigned char)(rev2 ? 2 : 0);
    put32(p + 16, TAB_BASE + T_RSDT);
    if (rev2) {
        put32(p + 20, 36);
        put32(p + 24, TAB_BASE + T_XSDT);
    }
    fixsum(p, 20, 8);
    if (rev2) fixsum(p, 36, 32);
}

static void mcfg(unsigned long base)
{
    unsigned char *m = tab + T_MCFG;
    memset(m, 0, 60);
    header(m, "MCFG", 60);
    put32(m + 44, base);
    m[54] = 0;
    m[55] = 255;
    fixsum(m, 60, 9);
}

/* the firmware's data: its USB4 table at P620 and the roots table at P251,
   the two pointers where the CPNV field places them */
static unsigned long o620, o251;

static void firmware(unsigned fitted, unsigned grant, unsigned long root_bus)
{
    unsigned char *d = cpnv + (P620 - CPNV_BASE), *e = cpnv + (P251 - CPNV_BASE);
    memset(cpnv, 0, sizeof(cpnv));
    put32(cpnv + o620, P620);
    put32(cpnv + o251, P251);
    d[CM_OSC_D_FITTED] = (unsigned char)fitted;
    d[CM_OSC_D_GRANT] = (unsigned char)grant;
    d[CM_OSC_D_DATA] = (unsigned char)DATA_BYTE;
    d[CM_OSC_D_ROOT_INDEX] = 1;
    d[CM_OSC_D_ROOT_DEV] = 0x1C;
    d[CM_OSC_D_ROOT_FN] = 0;
    e[CM_OSC_ROOT_ENTRY(1)] = 0;
    e[CM_OSC_ROOT_ENTRY(1) + 3] = (unsigned char)root_bus;
    e[CM_OSC_ROOT_ENTRY(1) + 4] = 0;
}

/* the board's SMBIOS: a 2.1 entry point, or a 3.0 one; type 0 and type 2 */
static void smbios(int v3, const char *product)
{
    unsigned char *t = low + SMT_AT, *p = low + SMEP_AT;
    unsigned long n = 0, len;
    memset(t, 0, 0x400);
    memset(p, 0, 0x20);
    t[n] = 0; t[n + 1] = 0x18; n += 0x18;
    t[4] = 1; t[5] = 2; t[8] = 3;
    memcpy(t + n, "SeaBIOS", 8); n += 8;
    memcpy(t + n, "rel-model", 10); n += 10;
    memcpy(t + n, "model", 6); n += 6;
    t[n++] = 0;
    t[n] = 2; t[n + 1] = 8; t[n + 4] = 1; t[n + 5] = 2; n += 8;
    memcpy(t + n, "usb4-emu", 9); n += 9;
    memcpy(t + n, product, strlen(product) + 1); n += strlen(product) + 1;
    t[n++] = 0;
    t[n] = 127; t[n + 1] = 4; n += 4;
    t[n++] = 0; t[n++] = 0;
    len = n;
    if (!v3) {
        memcpy(p, "_SM_", 4);
        p[5] = 0x1F;
        p[6] = 2; p[7] = 8;
        memcpy(p + 0x10, "_DMI_", 5);
        p[0x16] = (unsigned char)len;
        p[0x17] = (unsigned char)(len >> 8);
        put32(p + 0x18, SMT_AT);
        p[0x1C] = 3;
        fixsum(p + 0x10, 15, 5);
        fixsum(p, 0x1F, 4);
    } else {
        memcpy(p, "_SM3_", 5);
        p[6] = 0x18;
        p[7] = 3;
        put32(p + 0x0C, 0x400);
        put32(p + 0x10, SMT_AT);
        put32(p + 0x14, 0);
        fixsum(p, 0x18, 5);
    }
}

/* a copy of the emulator's _OSC table with one byte of a method's body
   changed: a letter of its debug string (the same handover code: its
   canonical form is the known build's), or its wait of 1,000 (WordConst
   03E8h) made 1,001 (a build that is not known) */
static void unknown_osc(int code)
{
    static const unsigned char word[3] = { 0x0B, 0xE8, 0x03 };
    unsigned char *o = tab + T_OSC;
    unsigned long i;
    for (i = 36; i + 4 < sizeof(osc_emu_osc); i++)
        if (code ? memcmp(o + i, word, 3) == 0 : memcmp(o + i, "caps", 4) == 0) break;
    CHECK(i + 4 < sizeof(osc_emu_osc), "the byte to change found in the emulator's _OSC table");
    if (code)
        o[i + 1] = 0xE9;
    else
        o[i] = 'C';
    fixsum(o, sizeof(osc_emu_osc), 9);
}

/* ---- the machine ---- */

static void setup(void)
{
    static CM_OSC_WALK w;
    ULONG b, l, a, c;
    unsigned i;
    memset(low, 0, sizeof(low));
    memset(tab, 0, sizeof(tab));
    memset(inecam, 0, sizeof(inecam));
    memset(cfgs, 0xFF, sizeof(cfgs));
    for (i = 0; i < NFN; i++) present[i] = 1;
    present[3] = 0;                     /* 01:00.1 */
    usp_loc = L_USP0;
    cput(L_HOST, 0x00, 0x14D81022UL);
    cput(L_HOST, 0x0C, 0x00000000UL);
    cput(L_ROOT, 0x00, 0x000C1B36UL);
    cput(L_ROOT, 0x0C, 0x00010000UL);
    cput(L_ROOT, 0x18, 0x00030100UL);
    cput(L_ROOT, 0x34, 0x40UL);
    cput(L_ROOT, 0x40, 0x00420010UL);   /* PCI Express, a root port (type 4) */
    cput(L_USP0, 0x00, 0x24211B21UL);
    cput(L_USP0, 0x0C, 0x00010000UL);
    cput(L_USP0, 0x18, 0x00030201UL);
    cput(L_USP0, 0x34, 0x50UL);
    cput(L_USP0, 0x50, 0x00000001UL);   /* power management */
    cput(L_USP0, 0x54, 0x00000000UL);   /* D0 */
    cput(L_DSP, 0x00, 0x24231B21UL);
    cput(L_DSP, 0x0C, 0x00010000UL);
    cput(L_DSP, 0x18, 0x00030302UL);
    cput(L_NHI, 0x00, 0x24251B21UL);
    cput(L_NHI, 0x0C, 0x00000000UL);
    cput(L_NHI, 0x2C, 0x24211B21UL);
    /* the BIOS data area's EBDA segment, the root pointer in E0000h to FFFFFh */
    low[0x40E] = (unsigned char)((EBDA >> 4) & 0xFF);
    low[0x40F] = (unsigned char)(EBDA >> 12);
    rsdp_at(RSDP_AT, 1);
    memcpy(tab + T_CMN, osc_emu_cmn, sizeof(osc_emu_cmn));
    memcpy(tab + T_DUS, osc_emu_dus, sizeof(osc_emu_dus));
    memcpy(tab + T_OSC, osc_emu_osc, sizeof(osc_emu_osc));
    mcfg(ECAM_BASE);
    ent[0] = TAB_BASE + T_MCFG;
    ent[1] = TAB_BASE + T_CMN;
    ent[2] = TAB_BASE + T_DUS;
    ent[3] = TAB_BASE + T_OSC;
    roots();
    /* where the CPNV field places its two pointers, by the core's own walk */
    memset(&w, 0, sizeof(w));
    w.Table = 0;
    (void)CmOscAmlWalk(osc_emu_cmn + 36, sizeof(osc_emu_cmn) - 36, &w);
    w.Table = 1;
    (void)CmOscAmlWalk(osc_emu_dus + 36, sizeof(osc_emu_dus) - 36, &w);
    w.Table = 2;
    (void)CmOscAmlWalk(osc_emu_osc + 36, sizeof(osc_emu_osc) - 36, &w);
    b = l = a = c = 0;
    CHECK(CmOscCpnvPlace(&w, &b, &l, &a, &c) == CM_OSC_OK && b == CPNV_BASE, "the emulator's CPNV placed");
    o620 = a;
    o251 = c;
    firmware(1, 1, 0);
    smbios(0, "asm4242-model");
    peeks = peek_ecam = peek_outside = 0;
    maps = map_phys = map_len = ecam_skew = reg_bad = 0;
    map_fail = 0;
    mb_cmd = mb_reply = mb_reads = mb_writes = reply_clears = 0;
    mb_accepted = mb_never_accept = mb_never_reply = 0;
    mb_answer = 0x100UL;
    allocs = alloc_fail_at = 0;
    sleeps = sleep_ms = yields = yields_at_write = 0;
    budget_spent = 0;
    nest_armed = 0;
    cfg_since = bytes_since = cfg_most = bytes_most = 0;
    cfg_writes = 0;
    nlines = 0;
}

#if defined(RDCU_OSCS)
#define SM_ON 1
#else
#define SM_ON 0
#endif

static struct rdcu_osc o;

/* rdcuosc.c's, built with RDCU_OSC_MODEL for this test alone: each run a
   boot of its own */
void rdcu_osc_forget(void);

static void run(void)
{
    rdcu_osc_forget();
    rdcu_osc_run(L_NHI, sleep_fn, 0, &o);
}

/* nothing written to the mailbox, nothing left of the pool */
static void none(const char *why)
{
    CHECK(o.route == RDCU_OSC_NONE && mb_writes == 0, why);
    CHECK(heap_live == 0 && cfg_writes == 0 && reg_bad == 0, "nothing of the pool left; no configuration write");
}

/* sent: the handover with the data byte, then the query; replies cleared */
static void sent(unsigned route, unsigned long data, const char *why)
{
    CHECK(o.route == route && o.data == data && mb_writes == 2 &&
          mb_written[0] == (CM_OSC_CMD_HANDOVER | (data << 16)) && mb_written[1] == CM_OSC_CMD_QUERY &&
          o.reply == 0x100UL && o.query == mb_query_answer && reply_clears == 2, why);
    CHECK(heap_live == 0 && cfg_writes == 0 && reg_bad == 0 && peek_ecam == 0, "nothing of the pool left; no write or read beside");
}

static void t_known_build(void)
{
    cas = "a known build";
    setup();
    run();
    CHECK(o.reason == CM_OSC_OK && o.tier == CM_OSC_TIER_KNOWN && o.sm_reason == 0x100UL, "the ACPI route, a known build");
    CHECK(o.usp == L_USP0, "its upstream port");
    CHECK(maps == 1 && map_phys == ECAM_BASE + (1UL << 20) && map_len == 4096, "the upstream port's ECAM page mapped");
    sent(RDCU_OSC_ACPI, DATA_BYTE, "the handover with the firmware's data byte, then the query");
    CHECK(peek_outside == 0, "no read outside the tables");
    CHECK(sleep_ms >= 200UL && said("ASM4242 handover: the handover's reply 00000100"), "the settle time after it, logged");
    CHECK(said("dos: tbt: 03:00.0: ASM4242 handover: the firmware's tier 00000002"), "the tier logged");
    cas = "the same upstream port again in the boot";
    nlines = 0;
    mb_writes = 0;
    rdcu_osc_run(L_NHI, sleep_fn, 0, &o);
    CHECK(o.reason == 0x108UL && said("written to this boot already"), "refused: written to already");
    none("nothing sent twice in a boot");
}

static void t_rsdt_ebda(void)
{
    cas = "a root pointer of revision 0 in the EBDA";
    setup();
    memset(low + RSDP_AT, 0, 36);
    rsdp_at(EBDA + 0x40, 0);
    run();
    sent(RDCU_OSC_ACPI, DATA_BYTE, "found by the RSDT, sent");
    cas = "a root pointer of revision 0 in the last 32 bytes of the EBDA's first KB";
    setup();
    memset(low + RSDP_AT, 0, 36);
    rsdp_at(EBDA + 0x3E0, 0);
    run();
    sent(RDCU_OSC_ACPI, DATA_BYTE, "its 20 bytes taken, sent");
    cas = "a root pointer of revision 0 in the last 32 bytes below 1 MB";
    setup();
    memset(low + RSDP_AT, 0, 36);
    rsdp_at(0xFFFE0UL, 0);
    run();
    sent(RDCU_OSC_ACPI, DATA_BYTE, "its 20 bytes taken, sent");
}

static void t_known_board(int v3)
{
    cas = v3 ? "a known board, an SMBIOS 3.0 entry point" : "a known board";
    setup();
    ent[1] = ent[2] = ent[3] = 0;       /* no SSDT of the firmware's */
    roots();
    smbios(v3, "asm4242-model");
    run();
    CHECK(o.reason == CM_OSC_NO_CPNV && o.tier == CM_OSC_TIER_UNKNOWN, "the ACPI route does not recognise it");
#if defined(RDCU_OSCS)
    CHECK(o.sm_reason == CM_OSCP_OK && o.profile == 2, "the SMBIOS route: the emulator's profile");
    sent(RDCU_OSC_SMBIOS, 0, "the handover with the profile's data byte, then the query");
    CHECK(said("the board product's hash a79c5f6c"), "the board's identity logged");
#else
    CHECK(said("the SMBIOS route is not in this build"), "the SMBIOS route not in this build, said");
    none("nothing sent");
#endif
}

static void t_neither(void)
{
    cas = "neither a known build nor a known board";
    setup();
    unknown_osc(1);
    smbios(0, "another-board");
    run();
    CHECK(o.reason == CM_OSC_UNKNOWN_CODE && o.tier == CM_OSC_TIER_UNKNOWN, "an unknown build");
#if defined(RDCU_OSCS)
    CHECK(o.sm_reason == 0x102UL && o.profile == 0, "no profile");
#endif
    CHECK(said("nothing sent"), "said");
    none("nothing sent");
    cas = "the same handover code in another build, and no known board";
    setup();
    unknown_osc(0);
    smbios(0, "another-board");
    run();
    CHECK(o.reason == CM_OSC_SAME_OFF && o.tier == CM_OSC_TIER_SAME && said("the firmware's tier 00000003"),
          "recognised by its canonical form, logged, not sent to (RdcUsbCmAsm4242Structural 0)");
#if defined(RDCU_OSCS)
    CHECK(o.sm_reason == 0x102UL, "the SMBIOS route asked, no profile");
#endif
    none("nothing sent");
#if defined(RDCU_OSCS)
    cas = "the same handover code in another build, on a known board";
    setup();
    unknown_osc(0);
    run();
    CHECK(o.reason == CM_OSC_SAME_OFF && o.sm_reason == CM_OSCP_OK, "the board's profile");
    sent(RDCU_OSC_SMBIOS, 0, "sent by the SMBIOS route");
#endif
}

static void t_says_no(void)
{
    cas = "a known build whose table says no host is fitted";
    setup();
    firmware(0, 1, 0);
    run();
    CHECK(o.reason == CM_OSC_NOT_FITTED && o.sm_reason == 0x100UL, "not fitted; the SMBIOS route not asked");
    none("nothing sent");
    cas = "a known build whose table grants nothing";
    setup();
    firmware(1, 0, 0);
    run();
    CHECK(o.reason == CM_OSC_NOT_GRANTED && o.sm_reason == 0x100UL, "not granted; the SMBIOS route not asked");
    none("nothing sent");
    cas = "a known build whose table names another root port";
    setup();
    firmware(1, 1, 5);
    run();
    CHECK(o.reason == CM_OSC_OTHER_ROOT && o.sm_reason == 0x100UL, "another root; the SMBIOS route not asked");
    none("nothing sent");
}

static void t_no_tables(void)
{
    cas = "no root pointer";
    setup();
    memset(low + RSDP_AT, 0, 36);
    run();
    CHECK(o.reason == CM_OSC_NO_RSDP && o.sm_reason == 0x100UL, "no root pointer: nothing more");
    none("nothing sent");
    cas = "a root pointer whose checksum fails";
    setup();
    low[RSDP_AT + 8] ^= 1;
    run();
    CHECK(o.reason == CM_OSC_NO_RSDP, "refused");
    none("nothing sent");
    cas = "no MCFG";
    setup();
    ent[0] = 0;
    roots();
    run();
    CHECK(o.reason == CM_OSC_NO_MCFG && o.sm_reason == 0x100UL && maps == 0 && !said("SMBIOS"),
          "no ECAM: the SMBIOS route not asked");
    none("nothing sent");
    cas = "MCFG whose checksum fails";
    setup();
    tab[T_MCFG + 9] ^= 1;
    run();
    CHECK(o.reason == CM_OSC_NO_MCFG && maps == 0, "refused: no ECAM");
    none("nothing sent");
    cas = "a firmware table below 1 MB";
    setup();
    memcpy(low + 0x80000UL, osc_emu_dus, sizeof(osc_emu_dus));
    ent[2] = 0x80000UL;
    roots();
    smbios(0, "another-board");
    run();
    CHECK(o.reason == CM_OSC_NO_CPNV, "not read: as if absent");
    none("nothing sent");
    cas = "a firmware table inside ECAM's window";
    setup();
    memcpy(inecam, osc_emu_dus, sizeof(osc_emu_dus));
    ent[2] = INECAM;
    roots();
    smbios(0, "another-board");
    run();
    /* its header is read in the pass that looks for MCFG, before ECAM's
       window is known, as on 98 SE; never after */
    CHECK(o.reason == CM_OSC_NO_CPNV && peek_ecam == 1 && !said("SSDT (which, OEM revision) 1"),
          "not read once ECAM's window is known: as if absent");
    none("nothing sent");
}

static void t_topology(void)
{
    cas = "a downstream port of another id";
    setup();
    cput(L_DSP, 0x00, 0x24241B21UL);
    run();
    CHECK(o.reason == 0x101UL && peeks == 0, "refused before any memory is read");
    none("nothing sent");
    cas = "the upstream port not function 0";
    setup();
    present[3] = 1;
    memcpy(cfgs[3], cfgs[2], 256);
    memset(cfgs[2], 0xFF, 256);
    cput(L_USP0, 0x00, 0x10D38086UL);
    cput(L_USP0, 0x0C, 0x00800000UL);   /* a multi-function device */
    run();
    CHECK(o.reason == 0x102UL, "refused");
    none("nothing sent");
    cas = "above the switch a bridge that is not a root port";
    setup();
    cput(L_ROOT, 0x40, 0x00620010UL);   /* a downstream port (type 6) */
    run();
    CHECK(o.reason == 0x103UL, "refused");
    none("nothing sent");
    cas = "two bridges with the switch's bus";
    setup();
    cput(L_HOST, 0x0C, 0x00010000UL);
    cput(L_HOST, 0x18, 0x00010100UL);
    run();
    CHECK(o.reason == 0x103UL, "refused");
    none("nothing sent");
}

static void t_send_refused(void)
{
    cas = "the upstream port not in D0";
    setup();
    cput(L_USP0, 0x54, 0x00000003UL);
    run();
    CHECK(o.reason == 0x104UL && maps == 0, "refused before ECAM");
    none("nothing sent");
    cas = "its ECAM page not mapped";
    setup();
    map_fail = 1;
    run();
    CHECK(o.reason == 0x105UL, "refused");
    none("nothing sent");
    cas = "ECAM that does not read as configuration space";
    setup();
    ecam_skew = 0x100UL;
    run();
    CHECK(o.reason == 0x106UL, "refused");
    none("nothing sent");
    cas = "the mailbox busy";
    setup();
    mb_cmd = 0x0102UL;
    run();
    CHECK(o.reason == 0x107UL && said("the mailbox not idle"), "refused, logged");
    none("nothing sent");
    cas = "a reply left in the mailbox";
    setup();
    mb_reply = 0x100UL;
    run();
    CHECK(o.reason == 0x107UL, "refused");
    none("nothing sent");
}

static void t_exchange(void)
{
    unsigned long t0;
    cas = "the command never accepted";
    setup();
    mb_never_accept = 1;
    t0 = now_ms;
    run();
    CHECK(o.route == RDCU_OSC_ACPI && mb_writes == 1 && o.reply == 0xFFFFFFFEUL && said("the command not accepted"),
          "given up, no query");
    CHECK(now_ms - t0 >= 1000UL && now_ms - t0 <= 1000UL + 200UL + 50UL, "within the bound of 1,000 ms and the settle time");
    CHECK(heap_live == 0, "nothing of the pool left");
    cas = "no reply";
    setup();
    mb_never_reply = 1;
    t0 = now_ms;
    run();
    CHECK(mb_writes == 1 && o.reply == 0xFFFFFFFDUL && said("no reply") && reply_clears == 0, "given up, no query");
    CHECK(now_ms - t0 >= 1000UL && now_ms - t0 <= 1000UL + 200UL + 50UL, "within the bound");
    cas = "the handover refused by the firmware";
    setup();
    mb_answer = 0x200UL;
    run();
    CHECK(mb_writes == 1 && o.reply == 0x200UL && o.query == 0 && reply_clears == 1, "its reply read and cleared, no query");
    CHECK(heap_live == 0, "nothing of the pool left");
}

static void t_steps(void)
{
    cas = "the budget spent: the reads in steps";
    setup();
    budget_spent = 1;
    run();
    CHECK(yields >= 5, "the work context given a wait between the reads");
    CHECK(cfg_most <= 40 && bytes_most <= 8192,
          "between two waits at most a device's configuration reads and a page and a header of memory");
    sent(RDCU_OSC_ACPI, DATA_BYTE, "and the handover sent all the same");
    cas = "another run for the same upstream port while the first is parked in its reads";
    setup();
    budget_spent = 1;
    nest_armed = 1;
    run();
    CHECK(o2.route == RDCU_OSC_ACPI && o2.reply == 0x100UL, "the second run sent the handover");
    CHECK(o.reason == 0x108UL && o.route == RDCU_OSC_NONE && mb_writes == 2,
          "the first, resumed, found the port written to before its first write: nothing written twice");
    CHECK(heap_live == 0, "nothing of the pool left");
    cas = "no memory";
    setup();
    alloc_fail_at = 1;
    run();
    CHECK(o.reason == 0x100UL, "refused");
    none("nothing sent");
    cas = "no memory for the BIOS's area";
    setup();
    alloc_fail_at = 2;
    run();
    CHECK(o.reason == 0x100UL && peeks == 0, "refused before any read of memory");
    none("nothing sent");
    cas = "no memory for the root table";
    setup();
    alloc_fail_at = 3;
    run();
    CHECK(o.reason == CM_OSC_NO_ROOT_TABLE, "refused");
    none("nothing sent");
}

int main(void)
{
    setvbuf(stdout, 0, _IONBF, 0);
    cas = "the identity";
    CHECK(rdcu_osc_wanted(0x24251B21UL) && !rdcu_osc_wanted(0x15BF8086UL) && !rdcu_osc_wanted(0x24211B21UL),
          "the ASM4242's host interface alone");
    t_known_build();
    t_rsdt_ebda();
    t_known_board(0);
    t_known_board(1);
    t_neither();
    t_says_no();
    t_no_tables();
    t_topology();
    t_send_refused();
    t_exchange();
    t_steps();
    printf("oscmodel: %s, %d checks, %d failed\n", SM_ON ? "with the SMBIOS route" : "without the SMBIOS route", checks,
           fails);
    return fails ? 1 : 0;
}
