/* wbmodel.c - the host test of src/dos/rdcuwbl.c: the rules of the DOS side of the
   link to the Windows 9x boot VxD (design record 0051, section 6, with the quiesce
   of its section 5.1).

   Test code, not a driver of this project; written new in rdc-usb-dos. rdcuwbl.c is
   included as it stands (or an altered copy of it, tests/dos-host/wbalter.py), with
   src/include/rdcubhl.h, and given controllers, disks and steps of its own. The
   cases: the boot group chosen (an EHCI with its companions, a second device,
   every limit and refusal); the link block filled (the header kept, each field,
   the flags); the quiesce's steps in their order and each way it fails; the
   take-back's rule for each function, a PCI device's functions together, and the block
   not trusted where it is not DOS's own; the registers that prove a controller free.
   Each failure prints a FAIL line; the exit code is the count of failures. */
#include <stdio.h>
#include <string.h>

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned long u32;

#include "rdcubhl.h"
#include "rdcuwbl.c"

static int fails, checks;

static void chk(int ok, const char *what)
{
    checks++;
    if (!ok) {
        fails++;
        printf("FAIL %s\n", what);
    }
}

/* ---- the machine: ICH-like EHCI 0:1d.7 with UHCI 0:1d.0 and 0:1d.1, an xHCI 0:14.0,
   and a second EHCI 2:00.0 with an OHCI 2:00.1 ---- */
static struct wbl_hc hc[6];
static u32 nhc;

static void machine(void)
{
    static const u32 bdf[6] = { 0x00A0, 0x00EF, 0x00E8, 0x00E9, 0x0200, 0x0201 };
    static const u32 kind[6] = { RDCU_MSBV_KIND_XHCI, RDCU_MSBV_KIND_EHCI, RDCU_MSBV_KIND_UHCI,
                                 RDCU_MSBV_KIND_UHCI, RDCU_MSBV_KIND_EHCI, RDCU_MSBV_KIND_OHCI };
    u32 i;
    nhc = 6;
    for (i = 0; i < nhc; i++) {
        hc[i].bdf = bdf[i];
        hc[i].kind = kind[i];
        hc[i].running = 1;
        hc[i].vendor = 0x8086;
        hc[i].product = 0x2930 + i;
    }
}

static struct wbl_disk disk(u32 bios, u32 h, u32 depth)
{
    struct wbl_disk d;
    u32 i;
    memset(&d, 0, sizeof(d));
    d.bios = bios;
    d.hc = h;
    d.lun = 1;
    d.depth = depth;
    for (i = 0; i < 8 && i < depth; i++) d.path[i] = (u8)(i + 2);
    d.sectors_lo = 0x00EE0000UL;
    d.sectors_hi = 1;
    d.bps = 512;
    d.cyl = 1024;
    d.heads = 255;
    d.spt = 63;
    d.identity = 0x5A5A0000UL + bios;
    d.nmatch = 4;
    return d;
}

static void plan_cases(void)
{
    struct wbl_disk d[10];
    struct wbl_plan p;
    u32 r, i;
    machine();
    d[0] = disk(0x80, 2, 1);           /* on UHCI 0:1d.0 */
    r = wbl_plan(hc, nhc, d, 1, &p);
    chk(r == WBL_READY, "plan: a disk 80h on a companion is a group");
    chk(p.nf == 3 && p.f[0] == 1 && p.f[1] == 2 && p.f[2] == 3, "plan: the EHCI and both companions, nothing else");
    chk(p.nd == 1 && p.dfunc[0] == 1, "plan: the disk's function is its UHCI");
    d[1] = disk(0x81, 5, 2);           /* on OHCI 2:00.1 */
    r = wbl_plan(hc, nhc, d, 2, &p);
    chk(r == WBL_READY && p.nf == 5 && p.f[3] == 4 && p.f[4] == 5, "plan: a second device's group added whole");
    chk(p.dfunc[1] == 4, "plan: the second disk's function");
    r = wbl_plan(hc, nhc, d, 0, &p);
    chk(r == WBL_NONE && p.nf == 0, "plan: no disk, no group");
    d[0] = disk(0x81, 2, 1);
    chk(wbl_plan(hc, nhc, d, 1, &p) == WBL_NONE, "plan: no disk 80h, no group");
    d[0] = disk(0x80, 2, 1);
    d[1] = disk(0x80, 1, 1);
    chk(wbl_plan(hc, nhc, d, 2, &p) == WBL_NONE, "plan: two disks 80h refused");
    d[1] = disk(0x81, 9, 1);
    chk(wbl_plan(hc, nhc, d, 2, &p) == WBL_NONE, "plan: a disk on a controller not known refused");
    hc[2].running = 0;
    chk(wbl_plan(hc, nhc, d, 1, &p) == WBL_NONE, "plan: a disk on a controller not running refused");
    hc[2].running = 1;
    for (i = 0; i < 9; i++) d[i] = disk(0x80 + i, 2, 1);
    chk(wbl_plan(hc, nhc, d, 9, &p) == WBL_LIMIT, "plan: nine disks past the limit");
    chk(wbl_plan(hc, nhc, d, 8, &p) == WBL_READY && p.nd == 8, "plan: eight disks within it");
    d[0] = disk(0x80, 2, 9);
    chk(wbl_plan(hc, nhc, d, 1, &p) == WBL_LIMIT, "plan: a path of nine ports past the limit");
    d[0] = disk(0x80, 2, 8);
    chk(wbl_plan(hc, nhc, d, 1, &p) == WBL_READY, "plan: a path of eight ports within it");
    d[0] = disk(0x80, 2, 0);
    chk(wbl_plan(hc, nhc, d, 1, &p) == WBL_LIMIT, "plan: no path refused");
    d[0] = disk(0x80, 2, 1);
    d[0].nmatch = 0;
    chk(wbl_plan(hc, nhc, d, 1, &p) == WBL_NONE, "plan: no sector matched refused");
    d[0].nmatch = 5;
    chk(wbl_plan(hc, nhc, d, 1, &p) == WBL_NONE, "plan: five sectors matched refused");
    /* nine functions in the group, five of one device and four of another: the limit of eight */
    {
        struct wbl_hc many[9];
        for (i = 0; i < 9; i++) {
            many[i] = hc[2];
            many[i].bdf = i < 5 ? 0x0300 + i : 0x0308 + (i - 5);
        }
        d[0] = disk(0x80, 0, 1);
        d[1] = disk(0x81, 5, 1);
        chk(wbl_plan(many, 9, d, 2, &p) == WBL_LIMIT, "plan: nine functions in the group past the limit");
        chk(wbl_plan(many, 8, d, 2, &p) == WBL_READY && p.nf == 8, "plan: eight within it");
    }
}

static RDCU_MSBV_DOSCLAIM blk;

static void fresh_block(void)
{
    memset(&blk, 0xCC, sizeof(blk));
    blk.Signature = RDCU_MSBV_DOSCLAIM_SIGNATURE;
    blk.Version = RDCU_MSBV_VERSION3;
    blk.Size = sizeof(blk);
    blk.State = RDCU_MSBV_DOS_NONE;
    blk.Session = 0x1234;
}

static int all_zero(const void *v, u32 n)
{
    const u8 *b = (const u8 *)v;
    while (n--)
        if (*b++) return 0;
    return 1;
}

static void fill_cases(void)
{
    struct wbl_disk d[2];
    struct wbl_plan p;
    struct wbl_got g;
    u32 i;
    machine();
    hc[3].running = 0;                 /* the second companion not started */
    d[0] = disk(0x80, 2, 3);
    d[1] = disk(0x81, 1, 1);
    (void)wbl_plan(hc, nhc, d, 2, &p);
    memset(&g, 0, sizeof(g));
    g.fw_ok[0] = 1;
    g.fw_ok[1] = 1;
    for (i = 0; i < WBL_FW; i++) {
        g.fw[0][i] = (u8)(i + 1);
        g.fw[1][i] = (u8)(0x80 + i);
        g.fw[2][i] = 0x77;
    }
    g.crc[0] = 0xDEADBEEFUL;
    g.ncrc[0] = 4;
    g.crc[1] = 0x01020304UL;
    g.ncrc[1] = 2;
    fresh_block();
    chk(wbl_fill(&blk, &p, hc, &g, 0x2E) == 1, "fill: the shell's block filled");
    chk(blk.Signature == RDCU_MSBV_DOSCLAIM_SIGNATURE && blk.Version == 3 && blk.Size == 1264 &&
        blk.State == RDCU_MSBV_DOS_NONE && blk.Session == 0x1234, "fill: the header's shell fields kept");
    chk(blk.Generation == 0 && blk.Contract == 0x2E && blk.FuncCount == 3 && blk.DiskCount == 2 &&
        all_zero(blk.Reserved, sizeof(blk.Reserved)), "fill: the header's image fields");
    chk(blk.Funcs[0].Id.Bus == 0 && blk.Funcs[0].Id.Device == 0x1D && blk.Funcs[0].Id.Function == 7 &&
        blk.Funcs[0].Id.Reserved == 0 && blk.Funcs[0].Id.Vendor == 0x8086 && blk.Funcs[0].Id.Product == 0x2931,
        "fill: the EHCI's identity");
    chk(blk.Funcs[0].Kind == RDCU_MSBV_KIND_EHCI && blk.Funcs[0].Group == (0x00EFUL >> 3) + 1 &&
        blk.Funcs[1].Group == blk.Funcs[0].Group && blk.Funcs[2].Group == blk.Funcs[0].Group,
        "fill: one group for the EHCI and its companions");
    chk(blk.Funcs[0].State == RDCU_MSBV_DOSCTL_RUNNING && blk.Funcs[2].State == RDCU_MSBV_DOSCTL_HALTED,
        "fill: running, and halted for the companion not started");
    chk(blk.Funcs[0].Flags == (RDCU_MSBV_DOSF_FIRMWARE | RDCU_MSBV_DOSF_BOOTPATH), "fill: the EHCI's flags");
    chk(blk.Funcs[1].Flags == (RDCU_MSBV_DOSF_FIRMWARE | RDCU_MSBV_DOSF_BOOTPATH | RDCU_MSBV_DOSF_COMPANION),
        "fill: the first companion's flags");
    chk(blk.Funcs[2].Flags == RDCU_MSBV_DOSF_COMPANION, "fill: the second companion's flags, no record");
    chk(blk.Funcs[0].Firmware[0] == 1 && blk.Funcs[0].Firmware[55] == 56 && blk.Funcs[1].Firmware[1] == 0x81,
        "fill: the firmware records copied");
    chk(all_zero(blk.Funcs[2].Firmware, WBL_FW), "fill: no record where the core gave none");
    chk(blk.Funcs[0].Outcome == 0 && blk.Funcs[0].Reserved == 0, "fill: the outcome and the reserved word clear");
    chk(all_zero(&blk.Funcs[3], sizeof(blk.Funcs[3]) * 5), "fill: the unused functions clear");
    chk(blk.Disks[0].Bios == 0x80 && blk.Disks[0].Func == 1 && blk.Disks[0].Flags == RDCU_MSBV_DOSD_BOOT &&
        blk.Disks[0].Lun == 1, "fill: the boot disk");
    chk(blk.Disks[0].Path[0] == 2 && blk.Disks[0].Path[2] == 4 && blk.Disks[0].Path[3] == 0 &&
        blk.Disks[0].Path[7] == 0, "fill: the port path, 0 ending it");
    chk(blk.Disks[0].SectorsLow == 0x00EE0000UL && blk.Disks[0].SectorsHigh == 1 &&
        blk.Disks[0].BytesPerSector == 512 && blk.Disks[0].Cylinders == 1024 && blk.Disks[0].Heads == 255 &&
        blk.Disks[0].SectorsPerTrack == 63, "fill: the size and the CHS");
    chk(blk.Disks[0].Identity == 0x5A5A0080UL && blk.Disks[0].MatchCrc == 0xDEADBEEFUL &&
        blk.Disks[0].MatchSectors == 4 && blk.Disks[0].Reserved == 0, "fill: the identity and the CRC");
    chk(blk.Disks[1].Bios == 0x81 && blk.Disks[1].Func == 0 && blk.Disks[1].Flags == 0 &&
        blk.Disks[1].MatchCrc == 0x01020304UL && blk.Disks[1].MatchSectors == 2, "fill: the second disk, not the boot one");
    chk(all_zero(&blk.Disks[2], sizeof(blk.Disks[2]) * 6), "fill: the unused disks clear");
    fresh_block();
    blk.Signature ^= 1;
    chk(wbl_fill(&blk, &p, hc, &g, 0x2E) == 0 && blk.FuncCount == 0xCCCCCCCCUL, "fill: not the shell's block: nothing written");
    fresh_block();
    blk.Size = 1260;
    chk(wbl_fill(&blk, &p, hc, &g, 0x2E) == 0, "fill: another size refused");
    fresh_block();
    blk.Version = 2;
    chk(wbl_fill(&blk, &p, hc, &g, 0x2E) == 0, "fill: another version refused");
}

/* ---- the quiesce's steps, recorded ---- */
static char trace[512];
static u32 late_after, steps, poll_bad, crc_bad, rec_bad, idle_hc = 99;

static void step(const char *s)
{
    strcat(trace, s);
    strcat(trace, " ");
    steps++;
}
static void q_drain(void) { step("drain"); }
static void q_flush(void) { step("flush"); }
static void q_units(void) { step("units"); }
static void q_quiet(void) { step("quiet"); }
static void q_others(const struct wbl_plan *p) { (void)p; step("others"); }
static void q_poll(void) { step("poll"); }
static int q_polled(u32 h) { step("polled"); return h != poll_bad; }
static int q_record(u32 h, u8 *out) { step("record"); memset(out, (int)h, WBL_FW); return h != rec_bad; }
static int q_crc(const struct wbl_disk *d, u32 *crc) { step("crc"); *crc = d->bios * 3; return d->bios != crc_bad; }
static int q_late(void) { return steps >= late_after; }

static const struct wbl_qops qops = { q_drain, q_flush, q_units, q_quiet, q_others, q_poll, q_polled, q_record,
                                      q_crc, q_late };

static u32 quiesce(u32 late, u32 pbad, u32 cbad, u32 rbad, struct wbl_got *g)
{
    struct wbl_disk d[2];
    struct wbl_plan p;
    machine();
    if (idle_hc < nhc) hc[idle_hc].running = 0;
    d[0] = disk(0x80, 2, 1);
    d[1] = disk(0x81, 2, 1);
    (void)wbl_plan(hc, nhc, d, 2, &p);
    trace[0] = 0;
    steps = 0;
    late_after = late;
    poll_bad = pbad;
    crc_bad = cbad;
    rec_bad = rbad;
    memset(g, 0, sizeof(*g));
    return wbl_quiesce(&qops, &p, hc, g);
}

static void quiesce_cases(void)
{
    struct wbl_got g;
    u32 r = quiesce(99, 99, 0, 99, &g);
    chk(r == WBL_Q_OK, "quiesce: made");
    chk(strcmp(trace, "drain flush units quiet others poll polled polled polled record record record crc crc ") == 0,
        "quiesce: its steps in their order");
    chk(g.fw_ok[0] && g.fw_ok[2] && g.fw[1][0] == 2, "quiesce: the records read");
    chk(g.crc[0] == 0x180 && g.ncrc[0] == 4 && g.crc[1] == 0x183 && g.ncrc[1] == 4, "quiesce: the CRCs read");
    r = quiesce(99, 99, 0, 2, &g);
    chk(r == WBL_Q_RECORD && !g.fw_ok[1] && g.fw_ok[0] && strstr(trace, "crc") == NULL,
        "quiesce: a running function's record not given: no offer");
    idle_hc = 3;
    r = quiesce(99, 99, 0, 3, &g);
    chk(r == WBL_Q_OK && !g.fw_ok[2] && g.fw_ok[0], "quiesce: a function not running has no record: the flag clear, no failure");
    idle_hc = 99;
    r = quiesce(1, 99, 0, 99, &g);
    chk(r == WBL_Q_BOUND && strcmp(trace, "drain ") == 0, "quiesce: late after the drain: nothing more");
    r = quiesce(2, 99, 0, 99, &g);
    chk(r == WBL_Q_BOUND && strcmp(trace, "drain flush ") == 0, "quiesce: late after the flush: the units kept");
    r = quiesce(6, 99, 0, 99, &g);
    chk(r == WBL_Q_BOUND && strstr(trace, "polled") == NULL, "quiesce: late after the stop: no offer");
    r = quiesce(99, 3, 0, 99, &g);
    chk(r == WBL_Q_LIVE && strstr(trace, "record") == NULL, "quiesce: a function still delivered: no offer");
    r = quiesce(99, 99, 0x81, 99, &g);
    chk(r == WBL_Q_DISK, "quiesce: a disk's sectors not read: no offer");
    r = quiesce(12, 99, 0, 99, &g);
    chk(r == WBL_Q_BOUND, "quiesce: late after a disk's read: no offer");
}

/* ---- the take-back ---- */
static u32 free_hc;
static u32 n_off, n_stop, n_units, n_start;

static u32 b_read(u32 h) { step("read"); return (free_hc >> h) & 1; }
static void b_off(u32 h) { char s[16]; sprintf(s, "off%lu", h); step(s); n_off++; }
static void b_stop(u32 h) { char s[16]; sprintf(s, "stop%lu", h); step(s); n_stop++; }
static void b_refind(const struct wbl_disk *d) { char s[24]; sprintf(s, "find%lX", d->bios); step(s); }
static void b_units(void) { step("units"); n_units++; }
static void b_start(void) { step("start"); n_start++; }

static const struct wbl_bops bops = { b_read, b_off, b_stop, b_refind, b_units, b_start };

static void back(u32 state, u32 gen, u32 is_free, u32 *rule, u32 session)
{
    struct wbl_disk d[2];
    struct wbl_plan p;
    struct wbl_got g;
    machine();
    d[0] = disk(0x80, 2, 1);
    d[1] = disk(0x81, 5, 1);
    (void)wbl_plan(hc, nhc, d, 2, &p);
    memset(&g, 0, sizeof(g));
    g.crc[0] = 0x180;
    g.crc[1] = 0x183;
    g.ncrc[0] = g.ncrc[1] = 4;
    fresh_block();
    (void)wbl_fill(&blk, &p, hc, &g, 0x2E);
    blk.State = state;
    blk.Generation = gen;
    trace[0] = 0;
    steps = 0;
    free_hc = is_free;
    n_off = n_stop = n_units = n_start = 0;
    wbl_back(&bops, &blk, session, &p, hc, rule);
}

static int rules(const u32 *rule, u32 a, u32 b, u32 c, u32 d, u32 e)
{
    return rule[0] == a && rule[1] == b && rule[2] == c && rule[3] == d && rule[4] == e;
}

static void back_cases(void)
{
    u32 rule[WBL_FUNCS];
    /* the plan's functions: 0 the EHCI (hc 1), 1 the first UHCI (hc 2, disk 80h), 2 the second
       (hc 3); of another PCI device 3 the EHCI (hc 4) and 4 its OHCI (hc 5, disk 81h) */
    back(RDCU_MSBV_DOS_OFFERED, 0, 0, rule, 0x1234);
    chk(rules(rule, WBL_KEEP, WBL_KEEP, WBL_KEEP, WBL_KEEP, WBL_KEEP), "back: never taken: kept");
    chk(strcmp(trace, "units start ") == 0, "back: never taken: nothing read, stopped or started twice");
    back(RDCU_MSBV_DOS_TAKEN, 7, 0x3E, rule, 0x1234);
    chk(rules(rule, WBL_START, WBL_START, WBL_START, WBL_START, WBL_START), "back: every function free: started");
    chk(strcmp(trace, "read read read read read stop1 find80 stop2 stop3 stop4 find81 stop5 units start ") == 0,
        "back: each read, its disks to be found again before its stop, then the units and the start");
    back(RDCU_MSBV_DOS_TAKEN, 7, 0x3E & ~(1u << 3), rule, 0x1234);
    chk(rules(rule, WBL_OFF, WBL_OFF, WBL_OFF, WBL_START, WBL_START), "back: one function not free: its PCI device left off, the other started");
    chk(strstr(trace, "off1 off2 off3 stop4 find81 stop5 units start ") != NULL && strstr(trace, "find80") == NULL,
        "back: left off: no stop, and its disk not looked for");
    back(RDCU_MSBV_DOS_TAKEN, 7, 0, rule, 0x1234);
    chk(rules(rule, WBL_OFF, WBL_OFF, WBL_OFF, WBL_OFF, WBL_OFF) && n_units == 1 && n_start == 1,
        "back: none free: all left off, the units and the others' start made");
    back(RDCU_MSBV_DOS_DONE, 7, 0, rule, 0x1234);
    chk(rule[0] == WBL_OFF && strncmp(trace, "read", 4) == 0, "back: the reserved state done is no answer: read");
    back(RDCU_MSBV_DOS_OFFERED, 5, 0, rule, 0x1234);
    chk(rule[0] == WBL_OFF, "back: offered with a generation is no offer");
    back(9, 7, 0x3E, rule, 0x1234);
    chk(rule[0] == WBL_START && strncmp(trace, "read", 4) == 0, "back: a state not known: read");
    back(RDCU_MSBV_DOS_OFFERED, 0, 0, rule, 0x4321);
    chk(rule[0] == WBL_OFF && strncmp(trace, "read", 4) == 0, "back: another session: not trusted, the registers read");
}

static void state_cases(void)
{
    struct wbl_disk d[1];
    struct wbl_plan p;
    struct wbl_got g;
    machine();
    d[0] = disk(0x80, 2, 1);
    (void)wbl_plan(hc, nhc, d, 1, &p);
    memset(&g, 0, sizeof(g));
    fresh_block();
    (void)wbl_fill(&blk, &p, hc, &g, 0x2E);
    blk.State = RDCU_MSBV_DOS_OFFERED;
    chk(wbl_state_of(&blk, 0x1234, 1, &hc[2]) == RDCU_MSBV_DOS_OFFERED, "state: offered");
    chk(wbl_state_of(&blk, 0x1235, 1, &hc[2]) == RDCU_MSBV_DOS_TAKEN, "state: another session");
    chk(wbl_state_of(&blk, 0x1234, 1, &hc[3]) == RDCU_MSBV_DOS_TAKEN, "state: another function's identity");
    chk(wbl_state_of(&blk, 0x1234, 3, &hc[2]) == RDCU_MSBV_DOS_TAKEN, "state: past the count");
    blk.Generation = 1;
    chk(wbl_state_of(&blk, 0x1234, 1, &hc[2]) == RDCU_MSBV_DOS_TAKEN, "state: a generation");
    blk.Generation = 0;
    blk.Signature = 0;
    chk(wbl_state_of(&blk, 0x1234, 1, &hc[2]) == RDCU_MSBV_DOS_TAKEN, "state: another signature");
    blk.Signature = RDCU_MSBV_DOSCLAIM_SIGNATURE;
    blk.Version = 2;
    chk(wbl_state_of(&blk, 0x1234, 1, &hc[2]) == RDCU_MSBV_DOS_TAKEN, "state: another version");
    blk.Version = RDCU_MSBV_VERSION3;
    blk.Size = 1;
    chk(wbl_state_of(&blk, 0x1234, 1, &hc[2]) == RDCU_MSBV_DOS_TAKEN, "state: another size");
    blk.Size = sizeof(blk);
    blk.FuncCount = 9;
    chk(wbl_state_of(&blk, 0x1234, 1, &hc[2]) == RDCU_MSBV_DOS_TAKEN, "state: a count past 8");
}

static void rule_cases(void)
{
    chk(wbl_rule(RDCU_MSBV_DOS_OFFERED, 0) == WBL_KEEP, "rule: offered kept");
    chk(wbl_rule(RDCU_MSBV_DOS_TAKEN, 0) == WBL_OFF, "rule: taken, not free: off");
    chk(wbl_rule(RDCU_MSBV_DOS_TAKEN, 1) == WBL_START, "rule: taken, free: started");
    /* the registers */
    chk(!wbl_free(RDCU_MSBV_KIND_XHCI, 0, 0x01000001UL), "free: xHCI running, OS-owned: no");
    chk(wbl_free(RDCU_MSBV_KIND_XHCI, 1, 0x01000001UL), "free: xHCI halted");
    chk(wbl_free(RDCU_MSBV_KIND_XHCI, 1, 0), "free: xHCI halted, no semaphore");
    chk(wbl_free(RDCU_MSBV_KIND_XHCI, 0, 0x00010001UL), "free: xHCI running, the firmware's");
    chk(!wbl_free(RDCU_MSBV_KIND_XHCI, 0, 0x01010001UL), "free: xHCI running, both semaphores: no");
    chk(!wbl_free(RDCU_MSBV_KIND_XHCI, 0, 0), "free: xHCI running, no semaphore: no");
    chk(!wbl_free(RDCU_MSBV_KIND_XHCI, 0, 0xFFFFFFFFUL), "free: xHCI running, the semaphore all ones: no");
    chk(!wbl_free(RDCU_MSBV_KIND_XHCI, 0xFFFFFFFFUL, 0x00010001UL), "free: xHCI reading all ones: no");
    chk(!wbl_free(RDCU_MSBV_KIND_EHCI, 0x0000, 0x01000001UL), "free: EHCI running, OS-owned: no");
    chk(wbl_free(RDCU_MSBV_KIND_EHCI, 0x1000, 0x01000001UL), "free: EHCI halted");
    chk(!wbl_free(RDCU_MSBV_KIND_EHCI, 0x0001, 0x01000001UL), "free: EHCI's other status bits: no");
    chk(wbl_free(RDCU_MSBV_KIND_EHCI, 0, 0x00010001UL), "free: EHCI running, the firmware's");
    chk(!wbl_free(RDCU_MSBV_KIND_EHCI, 0, 0), "free: EHCI running, no semaphore: no");
    chk(!wbl_free(RDCU_MSBV_KIND_EHCI, 0xFFFFFFFFUL, 0x01000001UL), "free: EHCI reading all ones: no");
    chk(!wbl_free(RDCU_MSBV_KIND_UHCI, 0x000000C1UL, 0x2000), "free: UHCI running: no");
    chk(wbl_free(RDCU_MSBV_KIND_UHCI, 0x002000C0UL, 0x2000), "free: UHCI stopped and halted");
    chk(!wbl_free(RDCU_MSBV_KIND_UHCI, 0x000000C0UL, 0x2000), "free: UHCI stopped, its halt not read: no");
    chk(!wbl_free(RDCU_MSBV_KIND_UHCI, 0x002000C1UL, 0x2000), "free: UHCI halted with Run set: no");
    chk(wbl_free(RDCU_MSBV_KIND_UHCI, 0x000000C1UL, 0x2010), "free: UHCI running, its interrupts the firmware's SMI");
    chk(!wbl_free(RDCU_MSBV_KIND_UHCI, 0x000000C1UL, 0xFFFF), "free: UHCI running, LEGSUP all ones: no");
    chk(!wbl_free(RDCU_MSBV_KIND_OHCI, 0x0080, 0), "free: OHCI operational: no");
    chk(wbl_free(RDCU_MSBV_KIND_OHCI, 0x00C0, 0), "free: OHCI suspended");
    chk(wbl_free(RDCU_MSBV_KIND_OHCI, 0x0040, 0), "free: OHCI resume");
    chk(wbl_free(RDCU_MSBV_KIND_OHCI, 0x0000, 0), "free: OHCI reset");
    chk(wbl_free(RDCU_MSBV_KIND_OHCI, 0x0180, 0), "free: OHCI routed to SMM, the firmware's");
    chk(!wbl_free(7, 1, 0x00010001UL), "free: a kind not known: no");
}

int main(void)
{
    plan_cases();
    fill_cases();
    quiesce_cases();
    rule_cases();
    state_cases();
    back_cases();
    printf("wbmodel: %d checks, %d failures\n", checks, fails);
    return fails;
}
