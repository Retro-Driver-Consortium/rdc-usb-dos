/* rdcuosc.c - RDCUCORE.BIN: the ASMedia ASM4242's platform USB4 handover on
   DOS (design record 0034, sections 4.3 and 11.5; roadmap task 10.3;
   questions 827 and 959 to 966). An ASM4242 host whose firmware hands USB4
   over only through ACPI _OSC, which DOS never runs, is sent the command
   that _OSC sends, from the handle's work context before its connection
   manager's start is asked, once a boot for each upstream port:

   - the host's three PCI functions found by bus, from the host interface up
     (its downstream port, the switch's upstream port, the root port);
   - the ACPI route, rdc-usb-core's cm_osc.c and cm_oscc.c: the root pointer
     in the EBDA or in E0000h to FFFFFh, the root table, MCFG for ECAM, the
     firmware's three SSDTs walked, its code known (or its canonical form
     logged), its USB4 table's bytes and the roots table read, and the match
     of CmOscDecide;
   - where that route reached ECAM and did not recognise the firmware, the
     SMBIOS route, rdc-usb-core's cm_oscs.c (built where the pinned core
     holds it, RDCU_OSCS defined): the SMBIOS entry point in F0000h to FFFFFh,
     its structures, the board's identity and the match against the
     profiles;
   - on a match the command written to the upstream port's mailbox through
     ECAM and its reply waited for, as rdc-usb-windows's cm_oscos.c sends it
     on 98 SE and ME (its cmOscRun and cmOscExchange), and the query after a
     handover accepted.

   Written new in rdc-usb-dos; not from WINUSB. Its steps follow
   rdc-usb-windows's src/wdm/cm/rdcu_cm_oscos.c (cmOscDiscover, cmOscRun) and
   rdcu_cm_oscnt.c (cmOsnHostByBus, cmOsnMatch), written again for this host:
   physical memory through rdcu_plt_peek, configuration space by mechanism
   #1, ECAM through rdcu_plt_map, the waits on the handle's work context.
   Compiled with rdc-usb-core's src/include and src/usb4 and not src/dos, as
   rdcutb.c is (question 873); it reaches the DOS host through rdcuplt.h
   alone. Built also for the build host against tests/dos-host/oscmodel.c,
   whose models stand for rdcuplt.h. */
#include <cm_osc.h>
#include <cm_vals.h>
#if defined(RDCU_OSCS)
#include <cm_oscs.h>
#endif
#include "rdcuplt.h"

#define OSC_NHI         0x24251B21UL    /* vendor 15:0, device 31:16 */
#define OSC_USP         0x24211B21UL
#define OSC_DSP         0x24231B21UL
#define OSC_HOSTS       4u              /* upstream ports written to, a boot */
#define OSC_BRIDGES     64u             /* type 1 functions the inventory keeps */
#define OSC_MAX_TABLES  64UL
#define OSC_MAX_BYTES   0x100000UL      /* table bytes read, at most */
#define OSC_SSDT_CAP    0x10000UL
#define OSC_MCFG_CAP    0x1000UL
#define OSC_SM_CAP      0x10000UL       /* SMBIOS structures read, at most */
#define OSC_BIOS_AREA   0x20000UL       /* E0000h to FFFFFh */
#define OSC_FSEG        0x10000UL       /* F0000h to FFFFFh */
#define OSC_WAIT_MS     1000UL
#define OSC_SETTLE_MS   200UL
#define OSC_REPLY_OK    0x00000100UL
#define OSC_NONE_LOC    0xFFFFFFFFUL

/* This host's reasons (after the ACPI half's CM_OSC_*), as rdc-usb-windows
   numbers its own from 100h */
#define OSC_R_HOST      0x100UL         /* no memory, or the inventory past its bound or unread */
#define OSC_R_DSP       0x101UL         /* the downstream port above the host interface not found */
#define OSC_R_USP       0x102UL         /* the switch's upstream port not found, or not function 0 */
#define OSC_R_ROOT      0x103UL         /* the root port above it not found, or not a root port */
#define OSC_R_D0        0x104UL         /* the upstream port not in D0 */
#define OSC_R_MAP       0x105UL         /* its ECAM page not mapped */
#define OSC_R_ECAM      0x106UL         /* ECAM does not read as configuration space */
#define OSC_R_MAILBOX   0x107UL         /* the mailbox busy, or a reply left in it */
#define OSC_R_ALREADY   0x108UL         /* written to this boot already, or no entry free */

/* The upstream ports written to this boot (location + 1; 0 free). Kept for
   the image's life, which is the boot's: Windows' start and end keep it. */
static unsigned long served[OSC_HOSTS];

struct osc_rd {
    unsigned long ecam_lo, ecam_hi;     /* ECAM's window, never read as memory */
    unsigned long bytes;                /* table bytes read so far */
};

struct osc_run {
    unsigned long nhi, dsp, usp, root;
    unsigned long ecam, ecam_end;       /* MCFG's base for bus 0 and its last bus */
    struct osc_rd rd;
    rdcu_osc_sleep_fn sleep;
    void *arg;
    struct rdcu_osc *o;
};

/* ---- the log ---- */

struct osc_ln {
    char b[150];
    unsigned n;
};

static void ls(struct osc_ln *l, const char *s)
{
    while (*s && l->n < sizeof(l->b) - 1) l->b[l->n++] = *s++;
    l->b[l->n] = 0;
}

static void lx(struct osc_ln *l, unsigned long v, unsigned digits)
{
    static const char hex[] = "0123456789abcdef";
    while (digits--) {
        if (l->n < sizeof(l->b) - 1) l->b[l->n++] = hex[(v >> (4 * digits)) & 15];
    }
    l->b[l->n] = 0;
}

static void lloc(struct osc_ln *l, unsigned long loc)
{
    lx(l, loc >> 8, 2);
    ls(l, ":");
    lx(l, (loc >> 3) & 31, 2);
    ls(l, ".");
    lx(l, loc & 7, 1);
}

/* "dos: tbt: bb:dd.f: ASM4242 handover: what v" */
static void say(const struct osc_run *r, const char *what, unsigned long v)
{
    struct osc_ln l;
    l.n = 0;
    ls(&l, "dos: tbt: ");
    lloc(&l, r->nhi);
    ls(&l, ": ASM4242 handover: ");
    ls(&l, what);
    if (v != OSC_NONE_LOC) {
        ls(&l, " ");
        lx(&l, v, 8);
    }
    (void)rdcu_plt_log(l.b);
}

/* ---- small helpers: no C runtime in the image ---- */

static void zero(void *p, unsigned long n)
{
    unsigned char *q = (unsigned char *)p;
    while (n--) *q++ = 0;
}

static void copy(unsigned char *d, const unsigned char *s, unsigned long n)
{
    while (n--) *d++ = *s++;
}

static unsigned long le32(const unsigned char *p)
{
    return (unsigned long)p[0] | ((unsigned long)p[1] << 8) | ((unsigned long)p[2] << 16) |
           ((unsigned long)p[3] << 24);
}

/* A step of D34: past this call's budget the work context parks for a
   millisecond, so that a long read of the tables does not hold interrupts
   off longer than any other call (question 959). */
static void yield(const struct osc_run *r)
{
    if (rdcu_plt_budget_spent()) r->sleep(r->arg, 1);
}

/* ---- physical memory (question 960) ---- */

/* The bounds of rdc-usb-windows's cmOscBounds: a table from 1 MB to
   FEC00000h, never in ECAM's window; the BIOS's areas below 1 MB only
   where bios is set (the root pointer, the SMBIOS entry point and a table
   the entry point places there). */
static int rd_bounds(const struct osc_rd *rd, unsigned long phys, unsigned long n, int bios)
{
    unsigned long end;
    if (n == 0 || phys > 0xFFFFFFFFUL - n) return 0;
    end = phys + n;
    if (bios) {
        if (end > 0x100000UL) return 0;
    } else {
        if (phys < 0x100000UL || end > 0xFEC00000UL) return 0;
        if (rd->ecam_hi != 0 && phys < rd->ecam_hi && end > rd->ecam_lo) return 0;
    }
    return 1;
}

static int rd_phys(struct osc_rd *rd, unsigned long phys, unsigned char *out, unsigned long n, int bios)
{
    return rd_bounds(rd, phys, n, bios) && rdcu_plt_peek(phys, out, n) == n;
}

/* A long read: its bounds checked whole, then read a page at most at a
   time, a step (yield) between two pieces, each piece's page put back
   before it (question 959) */
static int rd_big(const struct osc_run *r, unsigned long phys, unsigned char *out, unsigned long n, int bios)
{
    unsigned long k;
    if (!rd_bounds(&r->rd, phys, n, bios)) return 0;
    while (n != 0) {
        k = 4096UL - (phys & 4095UL);
        if (k > n) k = n;
        if (rdcu_plt_peek(phys, out, k) != k) return 0;
        phys += k;
        out += k;
        n -= k;
        if (n != 0) yield(r);
    }
    return 1;
}

static int rd_byte(struct osc_rd *rd, unsigned long base, unsigned long off, unsigned char *out)
{
    if (base > 0xFFFFFFFFUL - off) return 0;
    return rd_phys(rd, base + off, out, 1, 0);
}

static int rd_dword(struct osc_rd *rd, unsigned long base, unsigned long off, unsigned long *out)
{
    unsigned char b[4];
    if (base > 0xFFFFFFFFUL - off || !rd_phys(rd, base + off, b, 4, 0)) return 0;
    *out = le32(b);
    return 1;
}

/* A whole table at phys, from the pool: its header first, its length from
   36 to cap, its checksum zero; 0 on any failure, *over set where it was
   the bytes' bound or the pool that refused it. */
static unsigned char *rd_table(struct osc_run *r, unsigned long phys, unsigned long cap, CM_OSC_HDR *h, int *over)
{
    unsigned char hdr[36];
    unsigned char *t;
    if (!rd_phys(&r->rd, phys, hdr, 36, 0)) return 0;
    CmOscHeader(hdr, h);
    if (h->Length < 36UL || h->Length > cap) return 0;
    if (r->rd.bytes > OSC_MAX_BYTES - h->Length) {
        *over = 1;
        return 0;
    }
    t = (unsigned char *)rdcu_plt_alloc(h->Length);
    if (t == 0) {
        *over = 1;
        return 0;
    }
    r->rd.bytes += h->Length;
    if (!rd_big(r, phys, t, h->Length, 0) || !CmOscSumZero(t, h->Length)) {
        rdcu_plt_free(t);
        return 0;
    }
    yield(r);
    return t;
}

/* ---- configuration space: the host's functions by bus ---- */

static unsigned long cfg(unsigned long loc, unsigned long off)
{
    return rdcu_plt_cfg_read(loc, off, 4);
}

struct osc_br {
    unsigned long loc, id, buses;       /* dword 18h: secondary 15:8, subordinate 23:16 */
};

/* Every type 1 function on buses 0 to the PCI BIOS's last, at most
   OSC_BRIDGES; -1 past that bound. A step after each device, at most 24
   reads of configuration space (question 959). */
static int inventory(const struct osc_run *r, struct osc_br *br)
{
    unsigned long b, d, f, last = rdcu_plt_pci_bios_last(), id, hdr;
    int n = 0;
    if (last > 255UL) last = 255UL;
    for (b = 0; b <= last; b++) {
        for (d = 0; d < 32UL; d++) {
            for (f = 0; f < 8UL; f++) {
                unsigned long loc = RDCU_PLT_LOC(b, d, f);
                id = cfg(loc, 0);
                if (id == 0xFFFFFFFFUL || (id & 0xFFFFUL) == 0xFFFFUL) {
                    if (f == 0) break;  /* no function 0: no device */
                    continue;
                }
                hdr = cfg(loc, 0x0C);
                if (((hdr >> 16) & 0x7FUL) == 1UL) {
                    if (n >= (int)OSC_BRIDGES) return -1;
                    br[n].loc = loc;
                    br[n].id = id;
                    br[n].buses = cfg(loc, 0x18);
                    n++;
                }
                if (f == 0 && ((hdr >> 16) & 0x80UL) == 0) break;     /* not multi-function */
            }
            yield(r);
        }
    }
    return n;
}

/* The one type 1 function whose secondary bus is bus, its id in *id; all
   ones for none, two, or one whose subordinate bus lies below it
   (rdc-usb-windows's cmOscVisitParent) */
static unsigned long parent_of(const struct osc_br *br, int n, unsigned long bus, unsigned long *id)
{
    unsigned long at = OSC_NONE_LOC;
    int i, found = 0;
    for (i = 0; i < n; i++) {
        if (((br[i].buses >> 8) & 0xFFUL) != bus) continue;
        if (((br[i].buses >> 16) & 0xFFUL) < bus) return OSC_NONE_LOC;
        found++;
        at = br[i].loc;
        *id = br[i].id;
    }
    return found == 1 ? at : OSC_NONE_LOC;
}

/* A capability by id: its offset, or 0 */
static unsigned long cap_of(unsigned long loc, unsigned long want)
{
    unsigned long v = cfg(loc, 0x34), at = v & 0xFFUL, i;
    for (i = 0; i < 48UL && at >= 0x40UL && (at & 3UL) == 0; i++) {
        v = cfg(loc, at);
        if ((v & 0xFFUL) == want) return at;
        at = (v >> 8) & 0xFFUL;
    }
    return 0;
}

/* The downstream port, the upstream port and the root port above the host
   interface (rdc-usb-windows's cmOscRun, 12.8.3 step 1): 0, or this host's
   reason */
static unsigned long host_by_bus(struct osc_run *r)
{
    struct osc_br *br;
    unsigned long id = 0, c, reason = 0;
    int n;
    br = (struct osc_br *)rdcu_plt_alloc(sizeof(struct osc_br) * OSC_BRIDGES);
    if (br == 0) return OSC_R_HOST;
    n = inventory(r, br);
    if (n < 0) {
        reason = OSC_R_HOST;
    } else {
        r->dsp = parent_of(br, n, r->nhi >> 8, &id);
        if (r->dsp == OSC_NONE_LOC || id != OSC_DSP) {
            reason = OSC_R_DSP;
        } else {
            r->usp = parent_of(br, n, r->dsp >> 8, &id);
            if (r->usp == OSC_NONE_LOC || id != OSC_USP || (r->usp & 0xFFUL) != 0) {
                reason = OSC_R_USP;
            } else {
                r->root = parent_of(br, n, r->usp >> 8, &id);
                c = r->root == OSC_NONE_LOC ? 0 : cap_of(r->root, 0x10);
                if (c == 0 || ((cfg(r->root, c) >> 20) & 0xFUL) != 4UL) reason = OSC_R_ROOT;
            }
        }
    }
    rdcu_plt_free(br);
    return reason;
}

/* ---- the ACPI route (rdc-usb-windows's cmOscDiscover) ---- */

/* The bytes of the root pointer CmOscFindRsdp found at `at` that this host
   keeps: 20 below revision 2 (which has no more), 36 from it; 0 for none or
   where they do not lie inside the area */
static unsigned long rsdp_len(const unsigned char *area, unsigned long at, unsigned long size)
{
    unsigned long len;
    if (at == 0xFFFFFFFFUL || at > size - 20UL) return 0;
    len = area[at + 15] >= 2 ? 36UL : 20UL;
    return at + len <= size ? len : 0;
}

/* The root pointer: in the EBDA's first KB, else in E0000h to FFFFFh, read
   into a buffer of the pool given back before the tables are read, so that
   the pool holds no more at once than the tables need. 1 found, 0 not
   found, -1 no memory. */
static int find_rsdp(struct osc_run *r, unsigned char *rsdp)
{
    unsigned char seg[2], *area;
    unsigned long ebda, at = 0xFFFFFFFFUL, len = 0;
    area = (unsigned char *)rdcu_plt_alloc(OSC_BIOS_AREA);
    if (area == 0) return -1;
    if (rd_phys(&r->rd, 0x40EUL, seg, 2, 1)) {
        ebda = ((unsigned long)seg[0] | ((unsigned long)seg[1] << 8)) << 4;
        if (ebda >= 0x80000UL && ebda < 0xA0000UL && rd_phys(&r->rd, ebda, area, 1024, 1)) {
            at = CmOscFindRsdp(area, 1024);
            len = rsdp_len(area, at, 1024);
            if (len == 0) at = 0xFFFFFFFFUL;
        }
    }
    if (at == 0xFFFFFFFFUL && rd_big(r, 0xE0000UL, area, OSC_BIOS_AREA, 1)) {
        at = CmOscFindRsdp(area, OSC_BIOS_AREA);
        len = rsdp_len(area, at, OSC_BIOS_AREA);
        if (len == 0) at = 0xFFFFFFFFUL;
    }
    zero(rsdp, 36);
    if (at != 0xFFFFFFFFUL) copy(rsdp, area + at, len);
    rdcu_plt_free(area);
    return at != 0xFFFFFFFFUL;
}

/* OEM ID AMD, and OEM table id t padded with NUL or space */
static int oem(const CM_OSC_HDR *h, const char *t)
{
    unsigned i;
    if (h->OemId[0] != 'A' || h->OemId[1] != 'M' || h->OemId[2] != 'D') return 0;
    for (i = 3; i < 6; i++)
        if (h->OemId[i] != 0 && h->OemId[i] != ' ') return 0;
    for (i = 0; i < 8 && t[i] != 0; i++)
        if (h->OemTableId[i] != (unsigned char)t[i]) return 0;
    for (; i < 8; i++)
        if (h->OemTableId[i] != 0 && h->OemTableId[i] != ' ') return 0;
    return 1;
}

static const char *const ssdt_id[3] = { "CPMCMN", "DISCUSB4", "CPMMSOSC" };

/* The second tier: the five methods' canonical forms against the forms
   read (rdc-usb-windows's cmOscForms). CM_OSC_OK or CM_OSC_UNKNOWN_CODE. */
static unsigned long forms(struct osc_run *r, const CM_OSC_TBL *tbl, const CM_OSC_WALK *w)
{
    CM_OSCC *c = (CM_OSCC *)rdcu_plt_alloc(sizeof(CM_OSCC));
    ULONG fnv[CM_OSC_METHODS], crc[CM_OSC_METHODS], why, m;
    unsigned long reason = CM_OSC_OK;
    if (c == 0) {
        say(r, "no memory for the canonical form", (unsigned long)sizeof(CM_OSCC));
        return CM_OSC_UNKNOWN_CODE;
    }
    for (m = 0; m < CM_OSC_METHODS; m++) {
        why = CmOscCanon(c, tbl, 3, w, m, &fnv[m], &crc[m]);
        yield(r);
        if (why != 0) {
            say(r, "a method's form refused (method, why, at)", (m << 24) | ((why & 0xFFUL) << 16) | (c->WhyAt & 0xFFFFUL));
            reason = CM_OSC_UNKNOWN_CODE;
            break;
        }
    }
    rdcu_plt_free(c);
    if (reason == CM_OSC_OK) reason = CmOscFormKnown(fnv, crc);
    return reason;
}

/* The root table, MCFG, the three SSDTs and the firmware's bytes (12.8.3
   steps 2 to 6): CM_OSC_OK with r->o->data, else the reason. r->ecam is
   set once MCFG gave the window, whatever follows. */
static unsigned long discover(struct osc_run *r)
{
    CM_OSC_HDR h, th;
    CM_OSC_WALK *w;
    CM_OSC_TBL tbl[3];
    unsigned char *keep[3], *root = 0, *t;
    unsigned char rsdp[36], hdr[36], dusb4[CM_OSC_DUSB4_BYTES], entry[8];
    ULONG rsdt = 0, xsdt = 0, phys, base = 0, end = 0, cbase, clen, o620, o251, n;
    unsigned long reason, mcfg = 0, seen[3], k, p620, p251, idx, data = 0;
    int xs = 0, over = 0, found;

    found = find_rsdp(r, rsdp);
    if (found < 0) return OSC_R_HOST;
    if (found == 0) return CM_OSC_NO_RSDP;
    CmOscRsdpTables(rsdp, &rsdt, &xsdt);
    /* the XSDT when the pointer gives one, else (or when it fails) the RSDT */
    if (xsdt != 0) {
        root = rd_table(r, xsdt, 36UL + 8UL * OSC_MAX_TABLES, &h, &over);
        if (root != 0 && (h.Signature != CM_OSC_SIG('X', 'S', 'D', 'T') || ((h.Length - 36UL) % 8UL) != 0)) {
            rdcu_plt_free(root);
            root = 0;
        }
        xs = root != 0;
    }
    if (root == 0 && !over && rsdt != 0) {
        root = rd_table(r, rsdt, 36UL + 4UL * OSC_MAX_TABLES, &h, &over);
        if (root != 0 && (h.Signature != CM_OSC_SIG('R', 'S', 'D', 'T') || ((h.Length - 36UL) % 4UL) != 0)) {
            rdcu_plt_free(root);
            root = 0;
        }
    }
    if (root == 0 || over) {
        if (root != 0) rdcu_plt_free(root);
        return CM_OSC_NO_ROOT_TABLE;
    }
    /* MCFG first: its window bounds every later read */
    for (n = 0; CmOscRootEntry(root, h.Length, (BOOLEAN)xs, n, &phys); n++) {
        if (phys == 0 || !rd_phys(&r->rd, phys, hdr, 36, 0)) continue;
        CmOscHeader(hdr, &th);
        if (th.Signature != CM_OSC_SIG('M', 'C', 'F', 'G')) continue;
        mcfg++;
        t = rd_table(r, phys, OSC_MCFG_CAP, &th, &over);
        if (t == 0 || !CmOscMcfg(t, th.Length, r->root >> 8, r->dsp >> 8, &base, &end)) mcfg = 2;
        if (t != 0) rdcu_plt_free(t);
    }
    if (mcfg != 1 || over) {
        rdcu_plt_free(root);
        return CM_OSC_NO_MCFG;
    }
    r->ecam = base;
    r->ecam_end = end;
    r->rd.ecam_lo = base;
    r->rd.ecam_hi = base + ((end + 1UL) << 20);
    if (r->rd.ecam_hi < r->rd.ecam_lo || r->rd.ecam_hi == 0) r->rd.ecam_hi = 0xFFFFFFFFUL;
    say(r, "ECAM for bus 0 at", base);
    /* past MCFG the code is looked for: tier 1 until it is known */
    r->o->tier = CM_OSC_TIER_UNKNOWN;
    w = (CM_OSC_WALK *)rdcu_plt_alloc(sizeof(CM_OSC_WALK));
    if (w == 0) {
        rdcu_plt_free(root);
        return CM_OSC_NO_CPNV;
    }
    zero(w, sizeof(*w));
    for (k = 0; k < 3; k++) {
        seen[k] = 0;
        keep[k] = 0;
    }
    reason = CM_OSC_OK;
    for (n = 0; reason == CM_OSC_OK && CmOscRootEntry(root, h.Length, (BOOLEAN)xs, n, &phys); n++) {
        if (phys == 0 || !rd_phys(&r->rd, phys, hdr, 36, 0)) continue;
        CmOscHeader(hdr, &th);
        if (th.Signature != CM_OSC_SIG('S', 'S', 'D', 'T')) continue;
        for (k = 0; k < 3 && !oem(&th, ssdt_id[k]); k++) {
        }
        if (k == 3) continue;
        seen[k]++;
        say(r, "SSDT (which, OEM revision)", (k << 28) | (th.OemRevision & 0x0FFFFFFFUL));
        t = rd_table(r, phys, OSC_SSDT_CAP, &th, &over);
        w->Table = k;
        if (t == 0 || !CmOscAmlWalk(t + 36, th.Length - 36UL, w)) {
            say(r, "SSDT not walked whole", k);
            reason = CM_OSC_NO_CPNV;
        }
        yield(r);
        if (t != 0 && keep[k] == 0 && reason == CM_OSC_OK) {
            keep[k] = t;
            tbl[k].Aml = t + 36;
            tbl[k].Length = th.Length - 36UL;
        } else if (t != 0) {
            rdcu_plt_free(t);
        }
    }
    rdcu_plt_free(root);
    if (reason == CM_OSC_OK && (seen[0] != 1 || seen[1] != 1 || seen[2] != 1 || over)) reason = CM_OSC_NO_CPNV;
    if (reason == CM_OSC_OK) reason = CmOscCpnvPlace(w, &cbase, &clen, &o620, &o251);
    if (reason == CM_OSC_OK) {
        /* a known build, else the same handover code: logged and, with
           RdcUsbCmAsm4242Structural at its default 0, not sent to
           (question 962) */
        reason = CmOscCodeKnown(w);
        if (reason == CM_OSC_OK) {
            r->o->tier = CM_OSC_TIER_KNOWN;
        } else if (forms(r, tbl, w) == CM_OSC_OK) {
            r->o->tier = CM_OSC_TIER_SAME;
#if CM_HO_STRUCTURAL_DEFAULT
            reason = CM_OSC_OK;
#else
            reason = CM_OSC_SAME_OFF;
#endif
        }
        say(r, "the firmware's tier", r->o->tier);
    }
    for (k = 0; k < 3; k++)
        if (keep[k] != 0) rdcu_plt_free(keep[k]);
    rdcu_plt_free(w);
    if (reason != CM_OSC_OK) return reason;
    /* 12.8.3 step 6, in the firmware's order, each byte alone */
    zero(dusb4, sizeof(dusb4));
    zero(entry, sizeof(entry));
    if (!rd_dword(&r->rd, cbase, o620, &p620) || p620 == 0) return CM_OSC_NO_POINTER;
    if (!rd_byte(&r->rd, p620, CM_OSC_D_FITTED, &dusb4[CM_OSC_D_FITTED])) return CM_OSC_NO_POINTER;
    if (dusb4[CM_OSC_D_FITTED] == 0) return CM_OSC_NOT_FITTED;
    if (!rd_byte(&r->rd, p620, CM_OSC_D_GRANT, &dusb4[CM_OSC_D_GRANT])) return CM_OSC_NO_POINTER;
    if (dusb4[CM_OSC_D_GRANT] == 0) return CM_OSC_NOT_GRANTED;
    if (!rd_byte(&r->rd, p620, CM_OSC_D_DATA, &dusb4[CM_OSC_D_DATA]) ||
        !rd_byte(&r->rd, p620, CM_OSC_D_ROOT_INDEX, &dusb4[CM_OSC_D_ROOT_INDEX]) ||
        !rd_byte(&r->rd, p620, CM_OSC_D_ROOT_DEV, &dusb4[CM_OSC_D_ROOT_DEV]) ||
        !rd_byte(&r->rd, p620, CM_OSC_D_ROOT_FN, &dusb4[CM_OSC_D_ROOT_FN]) || !rd_dword(&r->rd, cbase, o251, &p251) ||
        p251 == 0)
        return CM_OSC_NO_POINTER;
    idx = CM_OSC_ROOT_ENTRY(dusb4[CM_OSC_D_ROOT_INDEX]);
    if (!rd_byte(&r->rd, p251, idx, &entry[0])) return CM_OSC_NO_POINTER;
    if (entry[0] != 0xFF && (!rd_byte(&r->rd, p251, idx + 3UL, &entry[3]) || !rd_byte(&r->rd, p251, idx + 4UL, &entry[4])))
        return CM_OSC_NO_POINTER;
    reason = CmOscDecide(dusb4, entry, r->root, &data);
    r->o->data = data;
    return reason;
}

/* Whether the ACPI half's reason is a firmware it did not recognise, which
   the SMBIOS route may yet know (question 961); a firmware it recognised
   and that says no, or no ECAM, ends the handover */
static int unrecognised(unsigned long reason)
{
    return reason == CM_OSC_NO_DISCUSB4 || reason == CM_OSC_NO_CPNV || reason == CM_OSC_CPNV_TWICE ||
           reason == CM_OSC_UNKNOWN_CODE || reason == CM_OSC_SAME_OFF;
}

/* ---- the SMBIOS route (rdc-usb-windows's cmOsnMatch; question 965) ---- */

#if defined(RDCU_OSCS)
static int sum0(const unsigned char *p, unsigned long n)
{
    unsigned char s = 0;
    while (n--) s = (unsigned char)(s + *p++);
    return s == 0;
}

/* The structures' address and length from the entry point in F0000h to
   FFFFFh (fseg: those OSC_FSEG bytes): the 32-bit entry point "_SM_" with its
   "_DMI_" part (SMBIOS 2.1 and later) first, else the 64-bit "_SM3_" (3.0
   and later) whose structures lie below 4 GB, their length its most,
   capped. 0 where neither checks. */
static int find_smbios(const unsigned char *fseg, unsigned long *phys, unsigned long *len)
{
    unsigned long at;
    const unsigned char *p;
    for (at = 0; at + 0x20UL <= OSC_FSEG; at += 16) {
        p = fseg + at;
        if (p[0] != '_' || p[1] != 'S' || p[2] != 'M' || p[3] != '_') continue;
        if (p[5] < 0x1F || at + p[5] > OSC_FSEG || !sum0(p, p[5])) continue;
        if (p[0x10] != '_' || p[0x11] != 'D' || p[0x12] != 'M' || p[0x13] != 'I' || p[0x14] != '_' ||
            !sum0(p + 0x10, 15))
            continue;
        *len = (unsigned long)p[0x16] | ((unsigned long)p[0x17] << 8);
        *phys = le32(p + 0x18);
        return *len != 0;
    }
    for (at = 0; at + 0x18UL <= OSC_FSEG; at += 16) {
        p = fseg + at;
        if (p[0] != '_' || p[1] != 'S' || p[2] != 'M' || p[3] != '3' || p[4] != '_') continue;
        if (p[6] < 0x18 || at + p[6] > OSC_FSEG || !sum0(p, p[6])) continue;
        if (le32(p + 0x14) != 0) continue;
        *len = le32(p + 0x0C);
        if (*len > OSC_SM_CAP) *len = OSC_SM_CAP;
        *phys = le32(p + 0x10);
        return *len != 0;
    }
    return 0;
}

/* The board's identity against the profiles: CM_OSCP_OK with the data byte,
   else a reason (100h no entry point, 101h the structures unread, 102h no
   profile, 103h no memory) */
static unsigned long smbios(struct osc_run *r)
{
    CM_OSCP_PCI pci;
    CM_OSCP_SMBIOS sm;
    unsigned char *t, *fseg;
    unsigned long phys = 0, len = 0, reason;
    int found;
    ULONG data = 0;
    fseg = (unsigned char *)rdcu_plt_alloc(OSC_FSEG);
    if (fseg == 0) return 0x103UL;
    found = rd_big(r, 0xF0000UL, fseg, OSC_FSEG, 1) && find_smbios(fseg, &phys, &len);
    rdcu_plt_free(fseg);
    if (!found) return 0x100UL;
    say(r, "SMBIOS structures at", phys);
    t = (unsigned char *)rdcu_plt_alloc(len);
    if (t == 0) return 0x103UL;
    if (!rd_big(r, phys, t, len, phys < 0x100000UL)) {
        rdcu_plt_free(t);
        return 0x101UL;
    }
    yield(r);
    reason = CmOscpSmbios(t, len, &sm);
    rdcu_plt_free(t);
    if (reason != CM_OSCP_OK) return reason;
    pci.RootId = cfg(r->root, 0);
    pci.UspId = cfg(r->usp, 0);
    pci.DspId = cfg(r->dsp, 0);
    pci.NhiId = cfg(r->nhi, 0);
    pci.NhiSubsystem = cfg(r->nhi, 0x2C);
    say(r, "the root port's id", pci.RootId);
    say(r, "the host interface's subsystem", pci.NhiSubsystem);
    say(r, "the BIOS vendor's hash", sm.BiosVendor);
    say(r, "the BIOS version's hash", sm.BiosVersion);
    say(r, "the board maker's hash", sm.BoardMaker);
    say(r, "the board product's hash", sm.BoardProduct);
    r->o->profile = CmOscpMatch(&pci, &sm, &data);
    say(r, "the board's profile", r->o->profile);
    if (r->o->profile == 0) return 0x102UL;
    r->o->data = data;
    return CM_OSCP_OK;
}
#endif

/* ---- the command (rdc-usb-windows's cmOscRun and cmOscExchange) ---- */

/* One exchange: the command written, its acceptance and the reply each
   waited for within OSC_WAIT_MS by the clock, a step of 1 ms on the work
   context between looks. The reply, or FFFFFFFFh (gone), FFFFFFFEh (not
   accepted), FFFFFFFDh (no reply). */
static unsigned long exchange(struct osc_run *r, volatile void *pg, unsigned long cmd)
{
    unsigned long t0, spent, v, i;
    rdcu_plt_wr32(pg, CM_OSC_MB_CMD, cmd);
    t0 = rdcu_plt_ms();
    for (i = 0;; i++) {
        v = rdcu_plt_rd32(pg, CM_OSC_MB_CMD);
        spent = rdcu_plt_ms() - t0;
        if (v == 0xFFFFFFFFUL) return 0xFFFFFFFFUL;
        if (!CM_OSC_MB_BUSY(v)) break;
        if (i >= OSC_WAIT_MS || spent >= OSC_WAIT_MS) {
            say(r, "the command not accepted", v);
            return 0xFFFFFFFEUL;
        }
        r->sleep(r->arg, 1);
    }
    t0 = rdcu_plt_ms();
    for (i = 0;; i++) {
        v = rdcu_plt_rd32(pg, CM_OSC_MB_REPLY);
        spent = rdcu_plt_ms() - t0;
        if (v == 0xFFFFFFFFUL) return 0xFFFFFFFFUL;
        if (CM_OSC_MB_READY(v)) break;
        if (i >= OSC_WAIT_MS || spent >= OSC_WAIT_MS) {
            say(r, "no reply", v);
            return 0xFFFFFFFDUL;
        }
        r->sleep(r->arg, 1);
    }
    rdcu_plt_wr32(pg, CM_OSC_MB_REPLY, 0);
    return v;
}

/* The upstream port in D0, its ECAM page read back against configuration
   space, the mailbox idle; then the handover and, accepted, the query */
static unsigned long send(struct osc_run *r)
{
    volatile void *pg;
    unsigned long pm, v, phys, i, slot = OSC_HOSTS;
    /* looked at again, with no step from here to the first write: a run
       that parked since its first look may have been overtaken by another
       handle's for the same port */
    for (i = 0; i < OSC_HOSTS; i++) {
        if (served[i] == r->usp + 1UL) return OSC_R_ALREADY;
        if (served[i] == 0 && slot == OSC_HOSTS) slot = i;
    }
    if (slot == OSC_HOSTS) return OSC_R_ALREADY;
    pm = cap_of(r->usp, 0x01);
    if (pm == 0 || (cfg(r->usp, pm + 4UL) & 3UL) != 0) return OSC_R_D0;
    if (!CmOscEcam(r->ecam, r->ecam_end, r->usp, 0, &phys)) return OSC_R_MAP;
    pg = rdcu_plt_map(phys, 4096);
    if (pg == 0) return OSC_R_MAP;
    if (rdcu_plt_rd32(pg, 0) != cfg(r->usp, 0) || rdcu_plt_rd32(pg, 0x18) != (v = cfg(r->usp, 0x18)) ||
        ((v >> 8) & 0xFFUL) != (r->dsp >> 8))
        return OSC_R_ECAM;
    v = rdcu_plt_rd32(pg, CM_OSC_MB_CMD);
    if (v == 0xFFFFFFFFUL || CM_OSC_MB_BUSY(v) || rdcu_plt_rd32(pg, CM_OSC_MB_REPLY) != 0) {
        say(r, "the mailbox not idle", v);
        return OSC_R_MAILBOX;
    }
    /* marked before the first write: never written twice in a boot */
    served[slot] = r->usp + 1UL;
    r->o->reply = exchange(r, pg, CM_OSC_CMD_HANDOVER | ((r->o->data & 0xFFUL) << 16));
    say(r, "the handover's reply", r->o->reply);
    if (r->o->reply == OSC_REPLY_OK) {
        r->o->query = exchange(r, pg, CM_OSC_CMD_QUERY);
        say(r, "the query's reply", r->o->query);
    }
    r->sleep(r->arg, OSC_SETTLE_MS);
    return 0;
}

int rdcu_osc_wanted(unsigned long id)
{
    return id == OSC_NHI;
}

#if defined(RDCU_OSC_MODEL)
/* The host test's own (tests/dos-host/oscmodel.c), whose every case is a
   boot of its own: the ports written to forgotten. Not in the image. */
void rdcu_osc_forget(void)
{
    zero(served, sizeof(served));
}
#endif

void rdcu_osc_run(unsigned long nhi, rdcu_osc_sleep_fn sleep, void *arg, struct rdcu_osc *o)
{
    struct osc_run r;
    unsigned long reason, i;
    zero(o, sizeof(*o));
    o->usp = OSC_NONE_LOC;
    o->sm_reason = 0x100UL;
    zero(&r, sizeof(r));
    r.nhi = nhi;
    r.sleep = sleep;
    r.arg = arg;
    r.o = o;
    reason = host_by_bus(&r);
    if (reason != 0) {
        o->reason = reason;
        say(&r, "refused: the host's functions by bus", reason);
        return;
    }
    o->usp = r.usp;
    say(&r, "the upstream port", r.usp);
    for (i = 0; i < OSC_HOSTS; i++)
        if (served[i] == r.usp + 1UL) {
            o->reason = OSC_R_ALREADY;
            say(&r, "written to this boot already: nothing sent", OSC_NONE_LOC);
            return;
        }
    reason = discover(&r);
    o->reason = reason;
    say(&r, "the ACPI route's reason", reason);
    if (reason == CM_OSC_OK) {
        o->route = RDCU_OSC_ACPI;
    } else if (r.ecam != 0 && unrecognised(reason)) {
#if defined(RDCU_OSCS)
        o->sm_reason = smbios(&r);
        say(&r, "the SMBIOS route's reason", o->sm_reason);
        if (o->sm_reason == CM_OSCP_OK) o->route = RDCU_OSC_SMBIOS;
#else
        say(&r, "the SMBIOS route is not in this build", OSC_NONE_LOC);
#endif
    }
    if (o->route == RDCU_OSC_NONE) {
        say(&r, "nothing sent", OSC_NONE_LOC);
        return;
    }
    say(&r, "the data byte", o->data);
    reason = send(&r);
    if (reason != 0) {
        o->reason = reason;
        o->route = RDCU_OSC_NONE;
        say(&r, "refused: nothing sent", reason);
    }
}
