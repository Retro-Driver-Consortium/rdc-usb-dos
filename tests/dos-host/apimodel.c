/* apimodel.c - src/common/rdcuapi.c, the body's dispatch of the programming
   interface's call, against record 0007's rules (design record 0007, sections 3.3
   to 3.5, 11 and 12; design record 0011, section 15, steps 2 and 4; design
   record 0012, sections 5 to 7).

   Written new in rdc-usb-dos; test code, not a driver of this project. Built for
   the build host with Open Watcom 2 and run by scripts\build.ps1 -Target src and
   scripts/build.sh; a failure stops the build.

   The host's functions of rdcuapic.h, and the body's cd_dos_request, are this
   file's: each gives known values,
   so that what each function writes can be compared byte for byte, and records
   what it was asked. The cases:
   - RDCU_FN_INFO with no buffer, a buffer of 0 bytes, of 1, 3, 104 (interface
     0.1's structure) and 108 bytes and of 200 (nothing written past 108); the
     version for the selected build flag and the offsets of rdcuapi.h;
   - RDCU_FN_CDREQ with no buffer, a buffer shorter than a request header, a
     header whose own length is too short, and headers of 26 and 27 bytes:
     handed to the body's cd_dos_request, this file's (as the MSCDEX half
     answers a unit with no drive: the status word 8102h), no other byte of
     the header changed, retlen 0, and a refused header never handed over;
   - the arrays, RDCU_FN_USBTREE, RDCU_FN_HCS, RDCU_FN_DISKS and RDCU_FN_UNITS
     (question 221): no buffer, one byte short of the whole, the whole, more than
     the whole, and an empty answer; RDCU_E_SMALL with nothing written, or the
     whole and nothing past it; RDCU_FN_HCS held to RDCU_HC_MAX entries;
     RDCU_FN_UNITS's retlen with the first drive in its high word; a count whose
     product with the node's size would pass 2^32;
   - the single structures, RDCU_FN_INPUT and RDCU_FN_BIOSMAP: no buffer, 0, a
     part, RDCU_BM_BYTES02 (a caller before 0.3), the whole and more; the device
     list held to RDCU_IN_MAXDEV;
   - RDCU_FN_USBDESC: no such device, no buffer, one byte short, exact, a
     configuration past 255 bytes, a device with no configuration;
   - RDCU_FN_USBEJECT: the host's answer passed on, the device's whole id given
     to it, no buffer needed and none written;
   - RDCU_FN_RAWREAD: no such disk, a disk with no medium, no buffer, a buffer
     shorter than a sector, a first sector past the end, the count held to the
     disk's end, to whole sectors of buflen and to the host's one call, count
     only (nothing copied), a count of 0, a disk of 2,048-byte sectors past
     32-bit sector counts, the host's failure passed on;
   - RDCU_FN_LOG, rdcu_api_logput and rdcu_api_logcopy: no buffer, an empty
     ring, whole lines that fit, a line longer than buflen, a ring that wrapped
     with its oldest byte inside a line (that line's rest given up) and with its
     oldest byte beginning a line (every line kept), a ring of one unended line,
     a ring not a power of two, and a million characters through an 8-byte ring
     (its fill held at its size, no count that could wrap);
   - RDCU_FN_LOGX (record 0007, section 16): no buffer, a buffer below the
     image's header and a mode not listed, each refused before the host is
     asked; each mode given to the host with the cursor's two words and buflen;
     retlen the host's bytes, held to buflen; the host's refusals passed on;
   - RDCU_FN_SETOPT (record 0007, section 13; questions 595 and 596): each option
     asked (RDCU_OPT_ASK: nothing set), set within its bounds, below and above
     them (held: the speed to 25 and 400 percent, 0 and 2^32 - 2 included, the
     level to 1 and 4), retlen the host's value after the call; another option
     (0, 3, 6, 4 with a bit above, FFFFFFFFh) RDCU_E_BADFN with nothing set; the
     buffer neither read nor written;
   - RDCU_FN_FLUSH (question 597): no disk, every disk flushed, some not
     (RDCU_E_IO), counts past FFFFh held, the buffer untouched;
   - the sound and camera calls but RDCU_FN_AUD_VOLS (records 0035 and 0036,
     steps S1 and C1): each code RDCU_E_NODEV with the buffer untouched and
     retlen 0, whatever the buffer and its arguments;
   - RDCU_FN_AUD_VOLS (record 0035, section 5): the records got, whole or
     RDCU_E_SMALL with nothing written, a host count past RDCU_VOLS_MAX held;
     the records set, whole records only, held to RDCU_VOLS_MAX; the path held
     to buflen with its zero and retlen; another arg0 RDCU_E_BADFN;
   - RDCU_FN_TBTREE (interface 0.7; design record 0034, section 7.1): an array as
     the others, the host's nodes as it gave them; no host interface served
     RDCU_E_NODEV with nothing written; a count whose product passes 2^32;
   - codes not built and unknown codes: RDCU_E_BADFN, the buffer untouched;
   and retlen set to 0 on every answer that writes nothing, whatever the caller
   left in it. */
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "rdcuapic.h"
#include "rdcuxfer.h"

static unsigned checks, failures;
static unsigned info_calls;

static void check(const char *what, int ok)
{
    checks++;
    if (!ok) {
        failures++;
        printf("apimodel: FAIL %s\n", what);
    }
}

/* ---- the host ---- */

/* the host's fields: each a value of its own */
void rdcu_api_info(struct rdcu_info *in)
{
    unsigned i;
    info_calls++;
    in->version = 0xEEEE;               /* rdcuapi.c sets the version after this call */
    in->state = RDCU_ST_NOHC;
    in->first_drive = 3;
    in->contract = 0x00000003UL;
    in->opts = 0x00010080UL;
    in->own = 1;
    for (i = 0; i < 20; i++) {
        in->core_commit[i] = (unsigned char)(0x10 + i);
        in->class_commit[i] = (unsigned char)(0x40 + i);
    }
    strcpy(in->build, "RDCUDOS 0.1.0.0");
    in->hc_served = 2;
    in->hc_left = 1;
    in->devices = 5;
    in->disks = 1;
    in->units = 2;
    in->keyboards = 1;
    in->pointers = 1;
    in->pool_free = 0x12345678UL;
    in->uptime_ms = 0x9ABCDEF0UL;
    in->cd_drives = 0;
}

static unsigned h_nodes = 5;            /* the tree's nodes */
unsigned rdcu_api_tree(struct rdcu_usbnode *out, unsigned max)
{
    unsigned i;
    for (i = 0; out != NULL && i < h_nodes && i < max; i++) {
        out[i].type = (unsigned char)(i == 0 ? RDCU_UN_HC : RDCU_UN_DEV);
        out[i].depth = (unsigned char)(i == 0 ? 0 : 1);
        out[i].id = (unsigned short)(i == 0 ? RDCU_ID_HC : i);
        out[i].portstatus = 0x02000003UL;
        strcpy(out[i].product, "node");
        out[i].serial[23] = (char)('a' + i);
    }
    return h_nodes;
}

static unsigned h_tbt = 3;               /* the Thunderbolt and USB4 nodes */
unsigned rdcu_api_tbt(struct rdcu_tbnode *out, unsigned max)
{
    unsigned i;
    for (i = 0; out != NULL && i < h_tbt && i < max; i++) {
        out[i].type = (unsigned char)(i == 0 ? RDCU_TN_HOST : RDCU_TN_ROUTER);
        out[i].route_lo = 0x100UL + i;
        out[i].bw_down = RDCU_TN_NONE32;
        strcpy(out[i].name, "tb");
        out[i].name[35] = (char)('a' + i);
    }
    return h_tbt;
}

static unsigned h_hcs = 3;
unsigned rdcu_api_hcs(struct rdcu_hc *out, unsigned max)
{
    unsigned i;
    for (i = 0; out != NULL && i < h_hcs && i < max; i++) {
        out[i].type = RDCU_HCT_UHCI;
        out[i].state = (unsigned char)(i == 0 ? RDCU_HC_SERVED : RDCU_HC_ABOVE4G);
        out[i].pciloc = (unsigned short)(0x0008 + i);
        out[i].base = 0xC000UL + i;
        if (i == 1) {
            out[i].state = RDCU_HC_BIOS;
            out[i].why = RDCU_HCW_BOOTDISK;
        }
    }
    return h_hcs;
}

static const unsigned char h_ddesc[18] = { 18, 1, 0x00, 0x02, 0, 0, 0, 64, 0x34, 0x12, 0x78, 0x56, 0, 1, 1, 2, 3, 1 };
static unsigned char h_cfg[300];
static unsigned h_cfglen = 32;
int rdcu_api_desc(unsigned long id, const unsigned char **dev, const unsigned char **cfg, unsigned *cfglen)
{
    if (id == 2) {
        *dev = h_ddesc;
        *cfg = h_cfg;
        *cfglen = h_cfglen;
        return 1;
    }
    if (id == 3) {                      /* a device whose configuration was not read */
        *dev = h_ddesc;
        *cfg = NULL;
        *cfglen = 77;
        return 1;
    }
    return 0;
}

static unsigned long h_eject_id;
unsigned short rdcu_api_eject(unsigned long id)
{
    h_eject_id = id;
    switch (id) {
    case 2: return RDCU_E_OK;
    case 3: return RDCU_E_BADFN;
    case 4: return RDCU_E_DENIED;
    case 5: return RDCU_E_IO;
    case 6: return RDCU_E_EJECT_FULL;
    }
    return RDCU_E_NODEV;
}

static unsigned h_indev = 3;
void rdcu_api_input(struct rdcu_input *in)
{
    unsigned i;
    in->keyboards = 1;
    in->pointers = 2;
    in->ndev = (unsigned char)h_indev;
    in->locks = 0x20;
    in->speed = 150;
    in->flags = RDCU_INF_WHEEL | RDCU_INF_MBOX;
    in->mflags = 0x1000;
    in->wheel = 1;
    for (i = 0; i < h_indev && i < RDCU_IN_MAXDEV; i++) {
        in->dev[i].id = (unsigned short)(i + 1);
        in->dev[i].kinds = (unsigned char)(i == 0 ? RDCU_IN_KBD : RDCU_IN_MOUSE);
    }
}

void rdcu_api_biosmap(struct rdcu_biosmap *m)
{
    unsigned k;
    m->disk[0] = 1;
    m->sectors[0] = 65536UL;
    for (k = 1; k < 8; k++) m->drives[k] = 0x10000000UL >> k;
    m->drives[0] = 1UL << 2;
    m->flags = RDCU_BM_KNOWN;
}

/* disk 0: 512-byte sectors, 1,000 of them; disk 1: no medium; disk 2: 2,048-byte
   sectors past 32-bit counts */
static unsigned h_disks = 3;
int rdcu_api_disk(unsigned i, struct rdcu_diskinfo *d)
{
    if (i >= h_disks) return 0;
    d->index = 0xEE;                    /* rdcuapi.c sets the index */
    d->kind = 3;
    d->present = (unsigned char)(i != 1);
    d->ssize = i == 2 ? 2048 : 512;
    d->sectors_lo = i == 2 ? 5 : 1000;
    d->sectors_hi = i == 2 ? 1 : 0;
    d->usbdev = (unsigned short)(i + 2);
    memset(d->model, 'M', sizeof(d->model));     /* unended: rdcuapi.c ends it */
    strcpy(d->letters, i == 0 ? "DE" : "");
    return 1;
}

static unsigned long h_rd_max = 64;     /* the host's one call */
static unsigned h_rd_calls;
static unsigned long h_rd_lba, h_rd_cnt;
static int h_rd_buf;
static unsigned short h_rd_st = RDCU_E_OK;
unsigned short rdcu_api_read(unsigned disk, unsigned long lba, unsigned long cnt, void *buf, unsigned long *bytes)
{
    unsigned long ss = disk == 2 ? 2048 : 512, n, i;
    h_rd_calls++;
    h_rd_lba = lba;
    h_rd_cnt = cnt;
    h_rd_buf = buf != NULL;
    if (h_rd_st != RDCU_E_OK) return h_rd_st;
    n = cnt < h_rd_max ? cnt : h_rd_max;
    if (buf != NULL)
        for (i = 0; i < n * ss; i++) ((unsigned char *)buf)[i] = (unsigned char)(lba + i / ss);
    *bytes = n * ss;
    return RDCU_E_OK;
}

static struct rdcu_unit h_units[3];
static unsigned h_nunits = 3, h_first = 4;
const struct rdcu_unit *rdcu_api_units(unsigned *n, unsigned *first)
{
    *n = h_nunits;
    *first = h_first;
    return h_units;
}

/* RDCU_FN_SETOPT's host: the values set, and how often each was set */
static unsigned long h_opt_debug = 2, h_opt_speed = 100;
static unsigned h_opt_sets;
static unsigned h_opt_last;
unsigned long rdcu_api_getopt(unsigned opt)
{
    return opt == RDCU_OPT_DEBUG ? h_opt_debug : h_opt_speed;
}

void rdcu_api_setopt(unsigned opt, unsigned long v)
{
    h_opt_sets++;
    h_opt_last = opt;
    if (opt == RDCU_OPT_DEBUG) h_opt_debug = v;
    else h_opt_speed = v / 2 * 2;       /* as the DOS host keeps it: half the percentage in a byte */
}

/* RDCU_FN_FLUSH's host: its counts given */
static unsigned long h_fl_done, h_fl_failed;
static unsigned h_fl_calls;
void rdcu_api_flush(unsigned long *done, unsigned long *failed)
{
    h_fl_calls++;
    *done += h_fl_done;
    *failed += h_fl_failed;
}

static char h_ring[64];
static struct rdcu_logring h_log = { h_ring, 64, 0, 0, 0 };
unsigned long rdcu_api_log(char *out, unsigned long max)
{
    return rdcu_api_logcopy(&h_log, out, max);
}

/* RDCU_FN_LOGX's host (record 0007, section 16): what it was asked, and what it
   answers: h_lx_n bytes of h_lx_fill, status h_lx_st */
static unsigned long h_lx_calls, h_lx_mode, h_lx_epoch, h_lx_next, h_lx_max, h_lx_n;
static unsigned short h_lx_st;
unsigned short rdcu_api_logx(unsigned long mode, unsigned long epoch, unsigned long next, unsigned char *out,
                             unsigned long max, unsigned long *got)
{
    unsigned long i;
    h_lx_calls++;
    h_lx_mode = mode;
    h_lx_epoch = epoch;
    h_lx_next = next;
    h_lx_max = max;
    *got = 0;
    if (h_lx_st != RDCU_E_OK) return h_lx_st;
    for (i = 0; i < h_lx_n && i < max; i++) out[i] = 0xC3;
    *got = h_lx_n;
    return RDCU_E_OK;
}

/* RDCU_FN_AUD_VOLS's host: the records, the path and the sets given */
static struct rdcu_volrec h_vols[RDCU_VOLS_MAX + 1];
static unsigned h_nvols;
static unsigned h_volsets, h_volget;
static char h_volpath[40] = "C:\\RDCU\\RDCUSND.VOL";
unsigned rdcu_api_vols(struct rdcu_volrec *out, unsigned max)
{
    unsigned i;
    h_volget++;
    if (out == NULL) return h_nvols;
    for (i = 0; i < h_nvols && i < max; i++) out[i] = h_vols[i];
    return h_nvols < max ? h_nvols : max;
}

unsigned short rdcu_api_volset(const struct rdcu_volrec *in, unsigned n)
{
    unsigned i;
    h_volsets++;
    h_nvols = n < RDCU_VOLS_MAX ? n : RDCU_VOLS_MAX;
    for (i = 0; i < h_nvols; i++) h_vols[i] = in[i];
    return RDCU_E_OK;
}

unsigned long rdcu_api_volpath(char *out, unsigned long max)
{
    unsigned long i;
    for (i = 0; i + 1 < max && h_volpath[i]; i++) out[i] = h_volpath[i];
    out[i] = 0;
    return i + 1;
}

/* ---- the calls ---- */

/* the body's MSCDEX half: a unit with no drive, "error, done, drive not ready" */
static unsigned cd_calls;
static unsigned char *cd_last;
int cd_dos_request(unsigned char *pkt)
{
    cd_calls++;
    cd_last = pkt;
    pkt[3] = 0x02;
    pkt[4] = 0x81;
    return 0;
}

#if RDCU_API_V09 && !defined(RDCU_SER_MODEL)
unsigned short rdcu_ser_list(struct rdcu_apireq *r, void *buf)
{
    (void)r;
    (void)buf;
    return RDCU_E_OK;
}

unsigned short rdcu_ser_rate(struct rdcu_apireq *r)
{
    (void)r;
    return RDCU_E_NODEV;
}
#endif

#ifdef RDCU_SER_MODEL
#define main rdcu_apimodel_main
#endif

static struct rdcu_info expected(void)
{
    struct rdcu_info e;
    memset(&e, 0, sizeof(e));
    rdcu_api_info(&e);
    info_calls--;
    e.version = RDCU_API_VERSION;
    return e;
}

static unsigned short callx(unsigned short fn, unsigned long a0, unsigned long a1, unsigned long a2,
                            unsigned long buflen, void *buf, unsigned long *retlen)
{
    struct rdcu_apireq r;
    unsigned short st;
    memset(&r, 0, sizeof(r));
    r.fn = fn;
    r.arg0 = a0;
    r.arg1 = a1;
    r.arg2 = a2;
    r.buflen = buflen;
    r.buf = buf ? 0x12340000UL : 0;     /* a segment:offset; the host gives the linear pointer */
    r.retlen = 0xDEADBEEFUL;            /* whatever the caller left */
    st = rdcu_api_call(&r, buf);
    *retlen = r.retlen;
    return st;
}

static unsigned short call(unsigned short fn, unsigned long buflen, void *buf, unsigned long *retlen)
{
    return callx(fn, 0, 0, 0, buflen, buf, retlen);
}

/* the bytes of buf from from to size still the fill f */
static int untouched(const unsigned char *buf, unsigned long from, unsigned long size, unsigned char f)
{
    unsigned long i;
    for (i = from; i < size; i++)
        if (buf[i] != f) return 0;
    return 1;
}

static void info_cases(void)
{
    static const unsigned long lens[] = { 1, 3, RDCU_INFO_BYTES01, RDCU_INFO_BYTES, 200 };
    unsigned char buf[256];
    struct rdcu_info e = expected();
    unsigned long ret;
    unsigned i, k, n;
    char what[96];
    unsigned short st;

    check("the structure's size", sizeof(struct rdcu_info) == RDCU_INFO_BYTES);
    check("the request block's size", sizeof(struct rdcu_apireq) == RDCU_REQ_BYTES);
    check("offset of first_drive", offsetof(struct rdcu_info, first_drive) == RDCU_INFO_FIRSTDRIVE);
    check("offset of contract", offsetof(struct rdcu_info, contract) == RDCU_INFO_CONTRACT);
    check("offset of opts", offsetof(struct rdcu_info, opts) == RDCU_INFO_OPTS);
    check("offset of own", offsetof(struct rdcu_info, own) == RDCU_INFO_OWN);
    check("offset of core_commit", offsetof(struct rdcu_info, core_commit) == RDCU_INFO_CORECOMMIT);
    check("offset of class_commit", offsetof(struct rdcu_info, class_commit) == RDCU_INFO_CLASSCOMMIT);
    check("offset of build", offsetof(struct rdcu_info, build) == RDCU_INFO_BUILD);
    check("offset of hc_left", offsetof(struct rdcu_info, hc_left) == RDCU_INFO_HCLEFT);
    check("offset of devices", offsetof(struct rdcu_info, devices) == RDCU_INFO_DEVICES);
    check("offset of disks", offsetof(struct rdcu_info, disks) == RDCU_INFO_DISKS);
    check("offset of units", offsetof(struct rdcu_info, units) == RDCU_INFO_UNITS);
    check("offset of keyboards", offsetof(struct rdcu_info, keyboards) == RDCU_INFO_KEYBOARDS);
    check("offset of pointers", offsetof(struct rdcu_info, pointers) == RDCU_INFO_POINTERS);
    check("offset of uptime_ms", offsetof(struct rdcu_info, uptime_ms) == RDCU_INFO_UPTIME);
    check("offset of cd_drives", offsetof(struct rdcu_info, cd_drives) == RDCU_INFO_CDDRIVES);
    check("the request block's buf", offsetof(struct rdcu_apireq, buf) == RDCU_REQ_BUF);
    check("the request block's retlen", offsetof(struct rdcu_apireq, retlen) == RDCU_REQ_RETLEN);
    check("header version for this flag", RDCU_API_VERSION == ((RDCU_API_MAJOR << 8) | RDCU_API_MINOR) &&
          RDCU_API_VERSION == e.version && RDCU_API_VERSION_09 == 9);

    st = call(RDCU_FN_INFO, sizeof(buf), NULL, &ret);
    check("INFO with no buffer: RDCU_E_SMALL, retlen the bytes needed", st == RDCU_E_SMALL && ret == RDCU_INFO_BYTES);
    memset(buf, 0xA5, sizeof(buf));
    st = call(RDCU_FN_INFO, 0, buf, &ret);
    check("INFO with buflen 0: RDCU_E_SMALL, nothing written", st == RDCU_E_SMALL && ret == RDCU_INFO_BYTES && buf[0] == 0xA5);
    for (k = 0; k < sizeof(lens) / sizeof(lens[0]); k++) {
        memset(buf, 0xA5, sizeof(buf));
        st = call(RDCU_FN_INFO, lens[k], buf, &ret);
        n = lens[k] < RDCU_INFO_BYTES ? (unsigned)lens[k] : RDCU_INFO_BYTES;
        sprintf(what, "INFO with buflen %lu: OK, retlen %u", lens[k], n);
        check(what, st == RDCU_E_OK && ret == n);
        sprintf(what, "INFO with buflen %lu: the structure's first %u bytes", lens[k], n);
        check(what, memcmp(buf, &e, n) == 0);
        for (i = n; i < sizeof(buf) && buf[i] == 0xA5; i++)
            ;
        sprintf(what, "INFO with buflen %lu: nothing written past byte %u", lens[k], n);
        check(what, i == sizeof(buf));
    }
    memset(buf, 0, sizeof(buf));
    call(RDCU_FN_INFO, RDCU_INFO_BYTES, buf, &ret);
    check("INFO: the version word at +0 matches the flag", buf[0] == e.version && buf[1] == 0);
    check("INFO: the host's state at +2", buf[RDCU_INFO_STATE] == RDCU_ST_NOHC);
    check("INFO: the CD drive count at +104", buf[RDCU_INFO_CDDRIVES] == 0);
    check("INFO: the reserved bytes 0", buf[95] == 0 && buf[105] == 0 && buf[106] == 0 && buf[107] == 0);
    check("INFO: the build string ended", memchr(buf + RDCU_INFO_BUILD, 0, 32) != NULL);
}

static void cdreq_cases(void)
{
    unsigned char h[64], keep[64];
    unsigned long ret;
    unsigned short st;
    unsigned i, len;
    char what[96];

    st = call(RDCU_FN_CDREQ, 30, NULL, &ret);
    check("CDREQ with no buffer: RDCU_E_SMALL", st == RDCU_E_SMALL && ret == RDCU_CDREQ_MIN);
    memset(h, 0, sizeof(h));
    h[0] = 26;
    st = call(RDCU_FN_CDREQ, RDCU_CDREQ_MIN - 1, h, &ret);
    check("CDREQ with buflen 12: RDCU_E_SMALL, the header untouched", st == RDCU_E_SMALL && h[3] == 0 && h[4] == 0);
    h[0] = 5;
    st = call(RDCU_FN_CDREQ, 30, h, &ret);
    check("CDREQ with a header's length of 5: RDCU_E_SMALL, untouched", st == RDCU_E_SMALL && h[3] == 0 && h[4] == 0);
    check("CDREQ refused: the body not asked", cd_calls == 0);
    {
        /* the commands with fields past the request header (rdcucdx.c reads them) */
        static const struct { unsigned char command, bytes; } f[] =
            { { 3, 20 }, { 12, 20 }, { 128, 25 }, { 131, 24 }, { 132, 22 } };
        unsigned k;
        for (k = 0; k < sizeof(f) / sizeof(f[0]); k++) {
            memset(h, 0, sizeof(h));
            h[0] = 26;
            h[2] = f[k].command;
            st = call(RDCU_FN_CDREQ, f[k].bytes - 1, h, &ret);
            sprintf(what, "CDREQ command %u in a buffer of %u: SMALL, %u needed, untouched", f[k].command, f[k].bytes - 1, f[k].bytes);
            check(what, st == RDCU_E_SMALL && ret == f[k].bytes && h[3] == 0 && h[4] == 0);
            h[0] = (unsigned char)(f[k].bytes - 1);
            st = call(RDCU_FN_CDREQ, 30, h, &ret);
            sprintf(what, "CDREQ command %u, a header of %u bytes: status 810Ch, not handed over", f[k].command, f[k].bytes - 1);
            check(what, st == RDCU_E_OK && ret == 0 && h[3] == 0x0C && h[4] == 0x81);
        }
        sprintf(what, "CDREQ short packets: the body not asked");
        check(what, cd_calls == 0);
        for (k = 0; k < sizeof(f) / sizeof(f[0]); k++) {
            memset(h, 0, sizeof(h));
            h[0] = f[k].bytes;
            h[2] = f[k].command;
            i = cd_calls;
            st = call(RDCU_FN_CDREQ, f[k].bytes, h, &ret);
            sprintf(what, "CDREQ command %u of %u bytes exactly: handed over", f[k].command, f[k].bytes);
            check(what, st == RDCU_E_OK && cd_calls == i + 1);
        }
        cd_calls = 0;
    }
    for (len = 26; len <= 27; len++) {
        for (i = 0; i < sizeof(h); i++) h[i] = (unsigned char)(i * 7 + 1);
        h[0] = (unsigned char)len;
        h[1] = 0;                       /* unit 0 */
        h[2] = len == 26 ? 3 : 128;     /* IOCTL input, READ LONG */
        memcpy(keep, h, sizeof(h));
        cd_last = NULL;
        st = call(RDCU_FN_CDREQ, 30, h, &ret);
        sprintf(what, "CDREQ, a header of %u bytes: OK, retlen 0", len);
        check(what, st == RDCU_E_OK && ret == 0);
        sprintf(what, "CDREQ, a header of %u bytes: handed to the body as it is", len);
        check(what, cd_last == h);
        sprintf(what, "CDREQ, a header of %u bytes: status 8102h (error, done, drive not ready)", len);
        check(what, h[3] == 0x02 && h[4] == 0x81);
        keep[3] = 0x02;
        keep[4] = 0x81;
        sprintf(what, "CDREQ, a header of %u bytes: no other byte changed", len);
        check(what, memcmp(h, keep, sizeof(h)) == 0);
    }
    check("CDREQ: RDCU_FN_INFO's host not asked", info_calls == 0);
}

/* Legacy calls use the staged block regardless of its original DOS address. */
static enum rdcu_api_address_class excluded_request(void *ctx, unsigned long first, unsigned long end)
{
    unsigned *classified = ctx;
    (void)first;
    (void)end;
    ++*classified;
    return RDCU_API_ADDRESS_EXCLUDED;
}

static void legacy_upper_cases(void)
{
    static const unsigned long requests[] = { 0xC8010000UL, 0xE0000000UL, 0xFFFF0010UL };
    unsigned classified = 0;
    struct rdcu_api_memory mem = { 0, excluded_request, NULL, 0 };
    struct rdcu_apireq r;
    unsigned char buf[RDCU_INFO_BYTES];
    unsigned i;

    mem.ctx = &classified;
    for (i = 0; i < sizeof(requests) / sizeof(requests[0]); i++) {
        mem.request = requests[i];
        memset(&r, 0, sizeof(r));
        r.fn = RDCU_FN_INFO;
        r.buflen = sizeof(buf);
        check("legacy INFO in upper memory",
              rdcu_api_call_at(&r, buf, &mem) == RDCU_E_OK &&
              r.retlen == sizeof(buf) && buf[0] == RDCU_API_MINOR);
        memset(buf, 0, sizeof(buf));
        buf[0] = 26;
        buf[2] = 3;
        r.fn = RDCU_FN_CDREQ;
        r.buflen = 30;
        check("legacy CDREQ in upper memory",
              rdcu_api_call_at(&r, buf, &mem) == RDCU_E_OK &&
              r.retlen == 0 && buf[3] == 2 && buf[4] == 0x81);
    }
    check("legacy requests bypass generic range classification", classified == 0);
}

static void offsets(void)
{
    check("usbnode: 156 bytes", sizeof(struct rdcu_usbnode) == RDCU_NODE_BYTES && RDCU_NODE_BYTES == 156);
    check("usbnode: id at +4", offsetof(struct rdcu_usbnode, id) == RDCU_NODE_ID);
    check("usbnode: cls at +16", offsetof(struct rdcu_usbnode, cls) == RDCU_NODE_CLS);
    check("usbnode: driver at +21", offsetof(struct rdcu_usbnode, driver) == RDCU_NODE_DRIVER);
    check("usbnode: maxpower at +24", offsetof(struct rdcu_usbnode, maxpower) == RDCU_NODE_MAXPOWER);
    check("usbnode: portstatus at +28", offsetof(struct rdcu_usbnode, portstatus) == RDCU_NODE_PORTSTATUS);
    check("usbnode: pciloc at +40", offsetof(struct rdcu_usbnode, pciloc) == RDCU_NODE_PCILOC);
    check("usbnode: irq at +48", offsetof(struct rdcu_usbnode, irq) == RDCU_NODE_IRQ);
    check("usbnode: letters at +52", offsetof(struct rdcu_usbnode, letters) == RDCU_NODE_LETTERS);
    check("usbnode: manuf at +60", offsetof(struct rdcu_usbnode, manuf) == RDCU_NODE_MANUF);
    check("usbnode: product at +92", offsetof(struct rdcu_usbnode, product) == RDCU_NODE_PRODUCT);
    check("usbnode: serial at +132", offsetof(struct rdcu_usbnode, serial) == RDCU_NODE_SERIAL);
    check("hc: 32 bytes", sizeof(struct rdcu_hc) == RDCU_HC_BYTES);
    check("hc: pciloc at +4", offsetof(struct rdcu_hc, pciloc) == RDCU_HC_PCILOC);
    check("hc: node at +11", offsetof(struct rdcu_hc, node) == RDCU_HC_NODE);
    check("hc: base_hi at +16", offsetof(struct rdcu_hc, base_hi) == RDCU_HC_BASEHI);
    check("hc: why at +20", offsetof(struct rdcu_hc, why) == RDCU_HC_WHY);
    check("input: 48 bytes", sizeof(struct rdcu_input) == RDCU_IN_BYTES);
    check("input: speed at +4", offsetof(struct rdcu_input, speed) == RDCU_IN_SPEED);
    check("input: wheel at +10", offsetof(struct rdcu_input, wheel) == RDCU_IN_WHEELW);
    check("input: dev at +12", offsetof(struct rdcu_input, dev) == RDCU_IN_DEV);
    check("diskinfo: 106 bytes", sizeof(struct rdcu_diskinfo) == RDCU_DISK_BYTES && RDCU_DISK_BYTES == 106);
    check("diskinfo: ssize at +12", offsetof(struct rdcu_diskinfo, ssize) == RDCU_DISK_SSIZE);
    check("diskinfo: model at +32", offsetof(struct rdcu_diskinfo, model) == RDCU_DISK_MODEL);
    check("diskinfo: serial at +73", offsetof(struct rdcu_diskinfo, serial) == RDCU_DISK_SERIAL);
    check("diskinfo: letters at +94", offsetof(struct rdcu_diskinfo, letters) == RDCU_DISK_LETTERS);
    check("diskinfo: usbdev at +104", offsetof(struct rdcu_diskinfo, usbdev) == RDCU_DISK_USBDEV);
    check("unit: 64 bytes", sizeof(struct rdcu_unit) == RDCU_UNIT_BYTES);
    check("unit: lba at +12", offsetof(struct rdcu_unit, lba) == RDCU_UNIT_LBA);
    check("unit: bpb at +28", offsetof(struct rdcu_unit, bpb) == RDCU_UNIT_BPB);
    check("unit: label at +53", offsetof(struct rdcu_unit, label) == RDCU_UNIT_LABEL);
    check("biosmap: 108 bytes", sizeof(struct rdcu_biosmap) == RDCU_BM_BYTES);
    check("biosmap: sectorshi at +40", offsetof(struct rdcu_biosmap, sectorshi) == RDCU_BM_SECTORSHI);
    check("biosmap: drives at +72, after WINUSB's 72 bytes", offsetof(struct rdcu_biosmap, drives) == RDCU_BM_DRIVES && RDCU_BM_DRIVES == RDCU_BM_BYTES02);
    check("biosmap: flags at +104", offsetof(struct rdcu_biosmap, flags) == RDCU_BM_FLAGS);
    check("ring: 32 bytes", sizeof(struct rdcu_ring) == RDCU_RING_BYTES && RDCU_RING_BYTES == 32);
    check("ring: flags at +20", offsetof(struct rdcu_ring, flags) == RDCU_RING_FLAGS);
    check("the ring's magic 'RDRG'", RDCU_RING_MAGIC == 0x47524452UL);
    check("auddev: 64 bytes", sizeof(struct rdcu_auddev) == RDCU_AUDDEV_BYTES && RDCU_AUDDEV_BYTES == 64);
    check("auddev: id at +0", offsetof(struct rdcu_auddev, id) == RDCU_AUDDEV_ID);
    check("auddev: type at +1", offsetof(struct rdcu_auddev, type) == RDCU_AUDDEV_TYPE);
    check("auddev: caps at +2", offsetof(struct rdcu_auddev, caps) == RDCU_AUDDEV_CAPS);
    check("auddev: insrcs at +3", offsetof(struct rdcu_auddev, insrcs) == RDCU_AUDDEV_INSRCS);
    check("auddev: rate at +4", offsetof(struct rdcu_auddev, rate) == RDCU_AUDDEV_RATE);
    check("auddev: vid at +8", offsetof(struct rdcu_auddev, vid) == RDCU_AUDDEV_VID);
    check("auddev: pid at +10", offsetof(struct rdcu_auddev, pid) == RDCU_AUDDEV_PID);
    check("auddev: insrc at +12", offsetof(struct rdcu_auddev, insrc) == RDCU_AUDDEV_INSRC);
    check("auddev: hwvol at +13", offsetof(struct rdcu_auddev, hwvol) == RDCU_AUDDEV_HWVOL);
    check("auddev: gone at +14", offsetof(struct rdcu_auddev, gone) == RDCU_AUDDEV_GONE);
    check("auddev: name at +16", offsetof(struct rdcu_auddev, name) == RDCU_AUDDEV_NAME);
    check("volrec: 32 bytes", sizeof(struct rdcu_volrec) == RDCU_VOLREC_BYTES);
    check("volrec: vol at +4", offsetof(struct rdcu_volrec, vol) == RDCU_VOLREC_VOL);
    check("volrec: mute at +29", offsetof(struct rdcu_volrec, mute) == RDCU_VOLREC_MUTE);
    check("volrec: insrc at +28", offsetof(struct rdcu_volrec, insrc) == RDCU_VOLREC_INSRC);
    check("volrec: rsv at +30", offsetof(struct rdcu_volrec, rsv) == 30);
    check("camdev: 70 bytes", sizeof(struct rdcu_camdev) == RDCU_CAMDEV_BYTES && RDCU_CAMDEV_BYTES == 70);
    check("camdev: usbdev at +4", offsetof(struct rdcu_camdev, usbdev) == RDCU_CAMDEV_USBDEV);
    check("camdev: name at +6", offsetof(struct rdcu_camdev, name) == RDCU_CAMDEV_NAME);
    check("cammode: 16 bytes", sizeof(struct rdcu_cammode) == RDCU_CAMMODE_BYTES);
    check("cammode: interval at +8", offsetof(struct rdcu_cammode, interval) == RDCU_CAMMODE_INTERVAL);
    check("cammode: maxsize at +12", offsetof(struct rdcu_cammode, maxsize) == RDCU_CAMMODE_MAXSIZE);
    check("frame: 16 bytes", sizeof(struct rdcu_frame) == RDCU_FRAME_BYTES);
    check("frame: size at +4", offsetof(struct rdcu_frame, size) == RDCU_FRAME_SIZE);
    check("frame: type at +12", offsetof(struct rdcu_frame, type) == RDCU_FRAME_TYPE);
    check("the sound's codes", RDCU_FN_AUD_DEVS == 0x0050 && RDCU_FN_AUD_OPEN == 0x0051 && RDCU_FN_AUD_CTL == 0x0052 &&
        RDCU_FN_AUD_MIX == 0x0053 && RDCU_FN_AUD_MIDI == 0x0054 && RDCU_FN_AUD_VOLS == 0x0056 && RDCU_FN_AUD_MIDIIN == 0x0058);
    check("the cameras' codes", RDCU_FN_CAM_DEVS == 0x0060 && RDCU_FN_CAM_MODES == 0x0061 && RDCU_FN_CAM_START == 0x0062 &&
        RDCU_FN_CAM_STOP == 0x0063 && RDCU_FN_CAM_FRAME == 0x0064);
}

/* an array function asked with no buffer, one byte short of the whole, the
   whole, and more */
static void array_cases(const char *name, unsigned short fn, unsigned long whole, unsigned char *buf, unsigned long size)
{
    unsigned long ret;
    unsigned short st;
    char what[128];
    st = call(fn, size, NULL, &ret);
    sprintf(what, "%s with no buffer: RDCU_E_SMALL, retlen the bytes needed", name);
    check(what, st == RDCU_E_SMALL && (ret & 0xFFFFUL) == whole);
    memset(buf, 0xA5, size);
    st = call(fn, whole - 1, buf, &ret);
    sprintf(what, "%s one byte short of %lu: RDCU_E_SMALL, retlen the bytes needed, nothing written", name, whole);
    check(what, st == RDCU_E_SMALL && (ret & 0xFFFFUL) == whole && untouched(buf, 0, size, 0xA5));
    memset(buf, 0xA5, size);
    st = call(fn, whole, buf, &ret);
    sprintf(what, "%s with exactly %lu: OK, retlen %lu, nothing written past it", name, whole, whole);
    check(what, st == RDCU_E_OK && (ret & 0xFFFFUL) == whole && untouched(buf, whole, size, 0xA5));
    memset(buf, 0xA5, size);
    st = call(fn, whole + 100, buf, &ret);
    sprintf(what, "%s with 100 bytes more: OK, retlen %lu, nothing written past it", name, whole);
    check(what, st == RDCU_E_OK && (ret & 0xFFFFUL) == whole && untouched(buf, whole, size, 0xA5));
}

static unsigned char big[8192];

static void tree_cases(void)
{
    const struct rdcu_usbnode *n = (const struct rdcu_usbnode *)big;
    unsigned long ret;
    unsigned short st;
    array_cases("USBTREE", RDCU_FN_USBTREE, 5UL * RDCU_NODE_BYTES, big, sizeof(big));
    call(RDCU_FN_USBTREE, sizeof(big), big, &ret);
    check("USBTREE: the controller first, its id RDCU_ID_HC", n[0].type == RDCU_UN_HC && n[0].id == RDCU_ID_HC);
    check("USBTREE: the fifth node's id and its serial's last byte", n[4].id == 4 && n[4].serial[23] == 'e');
    check("USBTREE: the fields the host left are zero", n[1].vid == 0 && n[1].letters[0] == 0 && n[4].rsv == 0);
    h_nodes = 0;
    st = call(RDCU_FN_USBTREE, 10, big, &ret);
    check("USBTREE with no node: OK, retlen 0", st == RDCU_E_OK && ret == 0);
    st = call(RDCU_FN_USBTREE, 0, big, &ret);
    check("USBTREE with no node and buflen 0: OK, retlen 0", st == RDCU_E_OK && ret == 0);
    /* 28,000,000 nodes of 156 bytes pass 2^32 (4,368,000,000): refused by the
       division, never multiplied into a small product */
    h_nodes = (unsigned)28000000UL;
    memset(big, 0xA5, sizeof(big));
    st = call(RDCU_FN_USBTREE, 0xFFFFFFFFUL, big, &ret);
    check("USBTREE: a count whose product passes 2^32: RDCU_E_SMALL, nothing written", st == RDCU_E_SMALL && ret == 0xFFFFFFFFUL && untouched(big, 0, sizeof(big), 0xA5));
    h_nodes = 30000U;
    st = call(RDCU_FN_USBTREE, sizeof(big), big, &ret);
    check("USBTREE: 30,000 nodes into 8 KB: RDCU_E_SMALL", st == RDCU_E_SMALL && ret == 30000UL * RDCU_NODE_BYTES);
    h_nodes = 5;
}

static void hcs_cases(void)
{
    const struct rdcu_hc *h = (const struct rdcu_hc *)big;
    unsigned long ret;
    unsigned short st;
    array_cases("HCS", RDCU_FN_HCS, 3UL * RDCU_HC_BYTES, big, sizeof(big));
    st = call(RDCU_FN_HCS, sizeof(big), big, &ret);
    check("HCS: the entries as the host gave them", h[0].state == RDCU_HC_SERVED && h[2].state == RDCU_HC_ABOVE4G && h[2].base == 0xC002UL);
    check("HCS: the boot disk's controller left to the BIOS",
          st == RDCU_E_OK && ret == 3UL * RDCU_HC_BYTES &&
          h[1].state == RDCU_HC_BIOS && h[1].why == RDCU_HCW_BOOTDISK);
    h_hcs = 40;
    st = call(RDCU_FN_HCS, sizeof(big), big, &ret);
    check("HCS: 40 found, held to RDCU_HC_MAX (16)", st == RDCU_E_OK && ret == RDCU_HC_MAX * RDCU_HC_BYTES);
    h_hcs = 0;
    st = call(RDCU_FN_HCS, 32, big, &ret);
    check("HCS with no controller: OK, retlen 0", st == RDCU_E_OK && ret == 0);
    h_hcs = 3;
}

static void tbt_cases(void)
{
    const struct rdcu_tbnode *n = (const struct rdcu_tbnode *)big;
    unsigned long ret;
    unsigned short st;
    array_cases("TBTREE", RDCU_FN_TBTREE, 3UL * RDCU_TNO_BYTES, big, sizeof(big));
    call(RDCU_FN_TBTREE, sizeof(big), big, &ret);
    check("TBTREE: the host first, the nodes as the host gave them",
          n[0].type == RDCU_TN_HOST && n[2].type == RDCU_TN_ROUTER && n[2].route_lo == 0x102UL && n[1].name[35] == 'b');
    check("TBTREE: a field the host left is zero, one it marked not known all ones",
          n[1].bw_up == 0 && n[1].depth == 0 && n[1].bw_down == RDCU_TN_NONE32);
    h_tbt = 0;
    memset(big, 0xA5, sizeof(big));
    st = call(RDCU_FN_TBTREE, sizeof(big), big, &ret);
    check("TBTREE with no host interface: RDCU_E_NODEV, nothing written", st == RDCU_E_NODEV && ret == 0 && untouched(big, 0, sizeof(big), 0xA5));
    h_tbt = (unsigned)70000000UL;       /* 70,000,000 nodes of 64 bytes pass 2^32 */
    st = call(RDCU_FN_TBTREE, 0xFFFFFFFFUL, big, &ret);
    check("TBTREE: a count whose product passes 2^32: RDCU_E_SMALL, nothing written", st == RDCU_E_SMALL && ret == 0xFFFFFFFFUL && untouched(big, 0, sizeof(big), 0xA5));
    h_tbt = 3;
}

static void disks_cases(void)
{
    const struct rdcu_diskinfo *d = (const struct rdcu_diskinfo *)big;
    unsigned long ret;
    unsigned short st;
    array_cases("DISKS", RDCU_FN_DISKS, 3UL * RDCU_DISK_BYTES, big, sizeof(big));
    call(RDCU_FN_DISKS, sizeof(big), big, &ret);
    check("DISKS: each index set by its place", d[0].index == 0 && d[1].index == 1 && d[2].index == 2);
    check("DISKS: the model ended at its last byte", d[0].model[40] == 0 && d[0].model[39] == 'M');
    check("DISKS: disk 0's letters and its USB device", strcmp(d[0].letters, "DE") == 0 && d[0].usbdev == 2);
    check("DISKS: disk 1 has no medium", d[1].present == 0);
    h_disks = 0;
    st = call(RDCU_FN_DISKS, 10, big, &ret);
    check("DISKS with no disk: OK, retlen 0", st == RDCU_E_OK && ret == 0);
    h_disks = 3;
}

static void units_cases(void)
{
    unsigned long ret;
    unsigned short st;
    unsigned i;
    for (i = 0; i < 3; i++) memset(&h_units[i], 0x30 + i, sizeof(h_units[i]));
    array_cases("UNITS", RDCU_FN_UNITS, 3UL * RDCU_UNIT_BYTES, big, sizeof(big));
    st = call(RDCU_FN_UNITS, sizeof(big), big, &ret);
    check("UNITS: retlen's low word the bytes, its high word the first drive (E:)", st == RDCU_E_OK && ret == ((4UL << 16) | 192));
    check("UNITS: the units' bytes", memcmp(big, h_units, sizeof(h_units)) == 0);
    h_nunits = 0;
    h_first = 25;
    st = call(RDCU_FN_UNITS, 10, big, &ret);
    check("UNITS with no unit: OK, 0 bytes and the first drive Z:", st == RDCU_E_OK && ret == (25UL << 16));
    st = call(RDCU_FN_UNITS, 10, NULL, &ret);
    check("UNITS with no unit and no buffer: RDCU_E_SMALL, no bytes needed", st == RDCU_E_SMALL && (ret & 0xFFFFUL) == 0);
    h_nunits = 3;
    h_first = 4;
}

static void single_cases(void)
{
    static const unsigned long lens[] = { 1, 4, RDCU_BM_BYTES02, RDCU_BM_BYTES, 300 };
    unsigned char buf[400];
    const struct rdcu_input *in = (const struct rdcu_input *)buf;
    const struct rdcu_biosmap *m = (const struct rdcu_biosmap *)buf;
    unsigned long ret, n;
    unsigned short st;
    unsigned k;
    char what[128];

    st = call(RDCU_FN_INPUT, 48, NULL, &ret);
    check("INPUT with no buffer: RDCU_E_SMALL", st == RDCU_E_SMALL && ret == RDCU_IN_BYTES);
    st = call(RDCU_FN_INPUT, 0, buf, &ret);
    check("INPUT with buflen 0: RDCU_E_SMALL", st == RDCU_E_SMALL && ret == RDCU_IN_BYTES);
    memset(buf, 0xA5, sizeof(buf));
    st = call(RDCU_FN_INPUT, 5, buf, &ret);
    check("INPUT with buflen 5: OK, retlen 5, nothing past it", st == RDCU_E_OK && ret == 5 && untouched(buf, 5, sizeof(buf), 0xA5));
    check("INPUT with buflen 5: the counts and the speed's low byte", buf[0] == 1 && buf[1] == 2 && buf[2] == 3 && buf[4] == 150);
    memset(buf, 0xA5, sizeof(buf));
    st = call(RDCU_FN_INPUT, sizeof(buf), buf, &ret);
    check("INPUT whole: OK, retlen 48, nothing past it", st == RDCU_E_OK && ret == RDCU_IN_BYTES && untouched(buf, RDCU_IN_BYTES, sizeof(buf), 0xA5));
    check("INPUT whole: the devices, the rest 0", in->dev[0].kinds == RDCU_IN_KBD && in->dev[2].id == 3 && in->dev[3].id == 0 && in->rsv == 0);
    h_indev = 12;
    call(RDCU_FN_INPUT, sizeof(buf), buf, &ret);
    check("INPUT: a device count past 8 held to RDCU_IN_MAXDEV", in->ndev == RDCU_IN_MAXDEV);
    h_indev = 3;

    st = call(RDCU_FN_BIOSMAP, 108, NULL, &ret);
    check("BIOSMAP with no buffer: RDCU_E_SMALL", st == RDCU_E_SMALL && ret == RDCU_BM_BYTES);
    st = call(RDCU_FN_BIOSMAP, 0, buf, &ret);
    check("BIOSMAP with buflen 0: RDCU_E_SMALL", st == RDCU_E_SMALL && ret == RDCU_BM_BYTES);
    for (k = 0; k < sizeof(lens) / sizeof(lens[0]); k++) {
        memset(buf, 0xA5, sizeof(buf));
        st = call(RDCU_FN_BIOSMAP, lens[k], buf, &ret);
        n = lens[k] < RDCU_BM_BYTES ? lens[k] : RDCU_BM_BYTES;
        sprintf(what, "BIOSMAP with buflen %lu: OK, retlen %lu, nothing past it", lens[k], n);
        check(what, st == RDCU_E_OK && ret == n && untouched(buf, n, sizeof(buf), 0xA5));
    }
    check("BIOSMAP: disk[0], its sectors, drive C: from 80h, the flag known", m->disk[0] == 1 && m->sectors[0] == 65536UL && m->drives[0] == 4 && m->flags == RDCU_BM_KNOWN && m->rsv == 0);
}

static void desc_cases(void)
{
    unsigned char buf[400];
    unsigned long ret, need;
    unsigned short st;
    unsigned i;
    for (i = 0; i < sizeof(h_cfg); i++) h_cfg[i] = (unsigned char)(i + 1);
    need = 2 + 18 + 2 + h_cfglen + 2;
    st = callx(RDCU_FN_USBDESC, 9, 0, 0, sizeof(buf), buf, &ret);
    check("USBDESC of no such device: RDCU_E_NODEV, retlen 0", st == RDCU_E_NODEV && ret == 0);
    st = callx(RDCU_FN_USBDESC, 0x10002UL, 0, 0, sizeof(buf), buf, &ret);
    check("USBDESC of an id past 16 bits: RDCU_E_NODEV", st == RDCU_E_NODEV && ret == 0);
    st = callx(RDCU_FN_USBDESC, 2, 0, 0, sizeof(buf), NULL, &ret);
    check("USBDESC with no buffer: RDCU_E_SMALL", st == RDCU_E_SMALL && ret == need);
    memset(buf, 0xA5, sizeof(buf));
    st = callx(RDCU_FN_USBDESC, 2, 0, 0, need - 1, buf, &ret);
    check("USBDESC one byte short: RDCU_E_SMALL, nothing written", st == RDCU_E_SMALL && ret == need && untouched(buf, 0, sizeof(buf), 0xA5));
    memset(buf, 0xA5, sizeof(buf));
    st = callx(RDCU_FN_USBDESC, 2, 0, 0, need, buf, &ret);
    check("USBDESC exact: OK, retlen 18 + 32 + 6, nothing past it", st == RDCU_E_OK && ret == need && untouched(buf, need, sizeof(buf), 0xA5));
    check("USBDESC: the device descriptor after its length 18", buf[0] == 18 && buf[1] == 0 && memcmp(buf + 2, h_ddesc, 18) == 0);
    check("USBDESC: the configuration after its length", buf[20] == 32 && buf[21] == 0 && memcmp(buf + 22, h_cfg, 32) == 0);
    check("USBDESC: the BOS's length 0", buf[54] == 0 && buf[55] == 0);
    h_cfglen = 258;
    st = callx(RDCU_FN_USBDESC, 2, 0, 0, sizeof(buf), buf, &ret);
    check("USBDESC: a configuration of 258 bytes, its length's high byte", st == RDCU_E_OK && buf[20] == 2 && buf[21] == 1 && ret == 2 + 18 + 2 + 258 + 2);
    h_cfglen = 32;
    st = callx(RDCU_FN_USBDESC, 3, 0, 0, sizeof(buf), buf, &ret);
    check("USBDESC of a device with no configuration: its length 0", st == RDCU_E_OK && ret == 24 && buf[20] == 0 && buf[21] == 0);
}

static void eject_cases(void)
{
    unsigned char buf[16];
    unsigned long ret;
    unsigned short st;
    memset(buf, 0xA5, sizeof(buf));
    st = callx(RDCU_FN_USBEJECT, 2, 0, 0, 0, NULL, &ret);
    check("USBEJECT: the host's RDCU_E_OK, no buffer needed, retlen 0", st == RDCU_E_OK && ret == 0 && h_eject_id == 2);
    st = callx(RDCU_FN_USBEJECT, 3, 0, 0, sizeof(buf), buf, &ret);
    check("USBEJECT: not storage, RDCU_E_BADFN; the buffer untouched", st == RDCU_E_BADFN && ret == 0 && untouched(buf, 0, sizeof(buf), 0xA5));
    st = callx(RDCU_FN_USBEJECT, 4, 0, 0, 0, NULL, &ret);
    check("USBEJECT: a BIOS disk's device, RDCU_E_DENIED", st == RDCU_E_DENIED && ret == 0);
    st = callx(RDCU_FN_USBEJECT, 6, 0, 0, 0, NULL, &ret);
    check("USBEJECT: the stopped list full, RDCU_E_DENIED with its reason", st == RDCU_E_DENIED && ret == RDCU_EJECT_FULL);
    st = callx(RDCU_FN_USBEJECT, 5, 0, 0, 0, NULL, &ret);
    check("USBEJECT: a flush failed, RDCU_E_IO", st == RDCU_E_IO && ret == 0);
    st = callx(RDCU_FN_USBEJECT, 0x12345678UL, 0, 0, 0, NULL, &ret);
    check("USBEJECT: no such device, RDCU_E_NODEV, the whole id given", st == RDCU_E_NODEV && h_eject_id == 0x12345678UL);
}

static void rawread_cases(void)
{
    unsigned long ret;
    unsigned short st;
    unsigned calls;
    st = callx(RDCU_FN_RAWREAD, 7, 0, 1, 512, big, &ret);
    check("RAWREAD of no such disk: RDCU_E_NODEV", st == RDCU_E_NODEV && ret == 0);
    st = callx(RDCU_FN_RAWREAD, 0x100, 0, 1, 512, big, &ret);
    check("RAWREAD of disk 256: RDCU_E_NODEV", st == RDCU_E_NODEV && ret == 0);
    st = callx(RDCU_FN_RAWREAD, 1, 0, 1, 512, big, &ret);
    check("RAWREAD of a disk with no medium: RDCU_E_NODEV", st == RDCU_E_NODEV && ret == 0);
    st = callx(RDCU_FN_RAWREAD, 0, 0, 1, 512, NULL, &ret);
    check("RAWREAD with no buffer: RDCU_E_SMALL", st == RDCU_E_SMALL && ret == 512);
    calls = h_rd_calls;
    st = callx(RDCU_FN_RAWREAD, 0, 0, 1, 511, big, &ret);
    check("RAWREAD with a buffer shorter than a sector: RDCU_E_SMALL, nothing read", st == RDCU_E_SMALL && ret == 512 && h_rd_calls == calls);
    st = callx(RDCU_FN_RAWREAD, 0, 1000, 1, 512, big, &ret);
    check("RAWREAD from sector 1000 of 1000: RDCU_E_IO, nothing read", st == RDCU_E_IO && ret == 0 && h_rd_calls == calls);
    memset(big, 0xA5, sizeof(big));
    st = callx(RDCU_FN_RAWREAD, 0, 998, 10, sizeof(big), big, &ret);
    check("RAWREAD of 10 from 998: held to the disk's end, 2 read", st == RDCU_E_OK && ret == 1024 && h_rd_cnt == 2 && h_rd_lba == 998);
    check("RAWREAD of 10 from 998: the two sectors, nothing past them", big[0] == (unsigned char)998 && big[1023] == (unsigned char)999 && untouched(big, 1024, sizeof(big), 0xA5));
    memset(big, 0xA5, sizeof(big));
    st = callx(RDCU_FN_RAWREAD, 0, 5, 10, 1500, big, &ret);
    check("RAWREAD of 10 into 1,500 bytes: 2 whole sectors asked, 1,024 written", st == RDCU_E_OK && ret == 1024 && h_rd_cnt == 2 && untouched(big, 1024, sizeof(big), 0xA5));
    st = callx(RDCU_FN_RAWREAD, 0, 0, 0xC0012345UL, 0x2345UL * 512, NULL, &ret);
    check("RAWREAD count only, the count from arg2's low word (2345h) held to the disk (1,000)", st == RDCU_E_OK && h_rd_cnt == 1000 && ret == 64UL * 512);
    calls = h_rd_calls;
    st = callx(RDCU_FN_RAWREAD, 0, 0, 0, sizeof(big), big, &ret);
    check("RAWREAD of 0 sectors: OK, retlen 0, nothing read", st == RDCU_E_OK && ret == 0 && h_rd_calls == calls);
    st = callx(RDCU_FN_RAWREAD, 0, 10, 0x80000000UL | 4, 0, NULL, &ret);
    check("RAWREAD count only: OK, retlen the bytes read, no buffer given to the host", st == RDCU_E_OK && ret == 2048 && h_rd_buf == 0 && h_rd_cnt == 4);
    memset(big, 0xA5, sizeof(big));
    st = callx(RDCU_FN_RAWREAD, 0, 10, 0x80000000UL | 4, sizeof(big), big, &ret);
    check("RAWREAD count only with a buffer: nothing copied", st == RDCU_E_OK && h_rd_buf == 0 && untouched(big, 0, sizeof(big), 0xA5));
    st = callx(RDCU_FN_RAWREAD, 0, 0, 100, sizeof(big), big, &ret);
    check("RAWREAD of 100 into 8 KB: 16 asked, 16 read (the host's one call is 64)", st == RDCU_E_OK && h_rd_cnt == 16 && ret == 8192);
    st = callx(RDCU_FN_RAWREAD, 2, 0xFFFFFFFEUL, 3, sizeof(big), big, &ret);
    check("RAWREAD of a disk past 2^32 sectors, from FFFFFFFEh: 2 sectors to the 32-bit end", st == RDCU_E_OK && h_rd_cnt == 2 && ret == 4096);
    st = callx(RDCU_FN_RAWREAD, 2, 0, 3, 2047, big, &ret);
    check("RAWREAD of 2,048-byte sectors into 2,047 bytes: RDCU_E_SMALL", st == RDCU_E_SMALL && ret == 2048);
    h_rd_st = RDCU_E_IO;
    st = callx(RDCU_FN_RAWREAD, 0, 0, 1, 512, big, &ret);
    check("RAWREAD: the host's RDCU_E_IO passed on, retlen 0", st == RDCU_E_IO && ret == 0);
    h_rd_st = RDCU_E_OK;
}

static void ring_put(const char *s)
{
    while (*s) rdcu_api_logput(&h_log, *s++);
}

/* a ring of its own: size bytes at b, the text written into it */
static unsigned long ring_of(char *b, unsigned long size, const char *text, char *out, unsigned long max)
{
    struct rdcu_logring g;
    g.buf = b;
    g.size = size;
    g.pos = g.used = 0;
    g.whole = 0;
    while (*text) rdcu_api_logput(&g, *text++);
    return rdcu_api_logcopy(&g, out, max);
}

static void log_cases(void)
{
    char buf[128];
    unsigned long ret;
    unsigned short st;
    st = call(RDCU_FN_LOG, 100, NULL, &ret);
    check("LOG with no buffer: RDCU_E_SMALL", st == RDCU_E_SMALL && ret == 0);
    st = call(RDCU_FN_LOG, 0, buf, &ret);
    check("LOG with buflen 0: RDCU_E_SMALL", st == RDCU_E_SMALL && ret == 0);
    st = call(RDCU_FN_LOG, sizeof(buf), buf, &ret);
    check("LOG of an empty ring: OK, retlen 0", st == RDCU_E_OK && ret == 0);
    ring_put("one\r\ntwo\r\nthr");
    memset(buf, 0x5A, sizeof(buf));
    st = call(RDCU_FN_LOG, sizeof(buf), buf, &ret);
    check("LOG: the whole lines, not the line being written", st == RDCU_E_OK && ret == 10 && memcmp(buf, "one\r\ntwo\r\n", 10) == 0 && buf[10] == 0x5A);
    memset(buf, 0x5A, sizeof(buf));
    st = call(RDCU_FN_LOG, 9, buf, &ret);
    check("LOG into 9 bytes: the first line only, nothing past it", st == RDCU_E_OK && ret == 5 && buf[5] == 0x5A);
    st = call(RDCU_FN_LOG, 4, buf, &ret);
    check("LOG into 4 bytes, the first line 5: OK, retlen 0", st == RDCU_E_OK && ret == 0);
    ring_put("ee\r\n");
    ring_put("0123456789012345678901234567890123456789\r\n");
    ring_put("last\r\n");
    /* 65 bytes written into 64: the oldest one given up, inside "one": from the
       first line end held on */
    memset(buf, 0x5A, sizeof(buf));
    st = call(RDCU_FN_LOG, sizeof(buf), buf, &ret);
    check("LOG of a ring that wrapped: from the first whole line held", st == RDCU_E_OK && ret == 60 && memcmp(buf, "two\r\nthree\r\n0123", 16) == 0 && memcmp(buf + 54, "last\r\n", 6) == 0);
    {
        char r8[8], r3[3], big8[8];
        unsigned long i, n;
        struct rdcu_logring g;
        check("logcopy: one unended line after a wrap gives nothing", ring_of(r8, 8, "abcdefghijklmnopqrst", buf, 100) == 0);
        check("logcopy: a ring not a power of two gives nothing", ring_of(r3, 3, "a\nb\n", buf, 100) == 0);
        check("logcopy: a ring filled exactly to its end, its first byte kept", ring_of(r8, 8, "ab\ncd\n\n\n", buf, 100) == 8);
        n = ring_of(r8, 8, "aaa\nbbb\nccc\n", buf, 100);
        check("logcopy: the oldest byte held begins a line after a wrap: both lines kept", n == 8 && memcmp(buf, "bbb\nccc\n", 8) == 0);
        n = ring_of(r8, 8, "aaa\nbbbbb\ncc\n", buf, 100);
        check("logcopy: the oldest byte held inside a line: from its end on", n == 3 && memcmp(buf, "cc\n", 3) == 0);
        /* a ring written past 2^32 characters would wrap a free-running count: the
           state has none, so its answer after many laps is that of one lap */
        g.buf = big8;
        g.size = 8;
        g.pos = g.used = 0;
        g.whole = 0;
        for (i = 0; i < 1000000UL; i++) rdcu_api_logput(&g, (char)(i % 4 == 3 ? '\n' : 'x'));
        n = rdcu_api_logcopy(&g, buf, 100);
        check("logcopy: a million characters later, the fill held at the ring's size and two whole lines", g.used == 8 && n == 8 && memcmp(buf, "xxx\nxxx\n", 8) == 0);
    }
}

/* one RDCU_FN_SETOPT: its status, retlen, and the buffer given (filled with
   5Ah) left untouched */
static unsigned short setopt(unsigned long opt, unsigned long v, unsigned long *ret, int *clean)
{
    unsigned char buf[16];
    unsigned short st;
    memset(buf, 0x5A, sizeof(buf));
    st = callx(RDCU_FN_SETOPT, opt, v, 0, sizeof(buf), buf, ret);
    *clean = untouched(buf, 0, sizeof(buf), 0x5A);
    return st;
}

static void setopt_cases(void)
{
    static const struct { unsigned long v, want; } speed[] = {
        { 200, 200 }, { 25, 24 }, { 24, 24 }, { 0, 24 }, { 400, 400 }, { 401, 400 },
        { 0xFFFFFFFEUL, 400 }, { 101, 100 }, { 100, 100 }
    };
    static const struct { unsigned long v, want; } level[] = {
        { 3, 3 }, { 1, 1 }, { 0, 1 }, { 4, 4 }, { 5, 4 }, { 0xFFFFFFFEUL, 4 }, { 2, 2 }
    };
    static const unsigned long other[] = { 0, 3, 6, 0x10004UL, 0xFFFFFFFFUL };
    unsigned long ret;
    unsigned short st;
    unsigned k, sets;
    int clean;
    char what[112];
    sets = h_opt_sets;
    st = setopt(RDCU_OPT_SPEED, RDCU_OPT_ASK, &ret, &clean);
    check("SETOPT 5 asked: OK, retlen the speed in force (100), nothing set", st == RDCU_E_OK && ret == 100 && h_opt_sets == sets && clean);
    st = setopt(RDCU_OPT_DEBUG, RDCU_OPT_ASK, &ret, &clean);
    check("SETOPT 4 asked: OK, retlen the level in force (2), nothing set", st == RDCU_E_OK && ret == 2 && h_opt_sets == sets && clean);
    for (k = 0; k < sizeof(speed) / sizeof(speed[0]); k++) {
        sets = h_opt_sets;
        st = setopt(RDCU_OPT_SPEED, speed[k].v, &ret, &clean);
        sprintf(what, "SETOPT 5 to %lu: OK, set once, retlen %lu, the buffer untouched", speed[k].v, speed[k].want);
        check(what, st == RDCU_E_OK && ret == speed[k].want && h_opt_sets == sets + 1 && h_opt_last == RDCU_OPT_SPEED &&
              clean && h_opt_debug == 2);
    }
    st = setopt(RDCU_OPT_SPEED, RDCU_OPT_ASK, &ret, &clean);
    check("SETOPT 5 asked after the sets: the last value (100)", st == RDCU_E_OK && ret == 100);
    for (k = 0; k < sizeof(level) / sizeof(level[0]); k++) {
        sets = h_opt_sets;
        st = setopt(RDCU_OPT_DEBUG, level[k].v, &ret, &clean);
        sprintf(what, "SETOPT 4 to %lu: OK, set once, retlen %lu, the buffer untouched", level[k].v, level[k].want);
        check(what, st == RDCU_E_OK && ret == level[k].want && h_opt_sets == sets + 1 && h_opt_last == RDCU_OPT_DEBUG &&
              clean && h_opt_speed == 100);
    }
    for (k = 0; k < sizeof(other) / sizeof(other[0]); k++) {
        sets = h_opt_sets;
        st = setopt(other[k], 50, &ret, &clean);
        sprintf(what, "SETOPT option %lXh: RDCU_E_BADARG, retlen 0, nothing set", other[k]);
        check(what, st == RDCU_E_BADARG && ret == 0 && h_opt_sets == sets && clean && h_opt_speed == 100 && h_opt_debug == 2);
    }
    st = callx(RDCU_FN_SETOPT, RDCU_OPT_SPEED, 300, 0, 0, NULL, &ret);
    check("SETOPT 5 to 300 with no buffer: OK, retlen 300", st == RDCU_E_OK && ret == 300 && h_opt_speed == 300);
    setopt(RDCU_OPT_SPEED, 100, &ret, &clean);
}

static void flush_cases(void)
{
    static const struct { unsigned long done, failed, ret; unsigned short st; } c[] = {
        { 0, 0, 0, RDCU_E_OK },
        { 3, 0, 3, RDCU_E_OK },
        { 2, 1, 0x00010002UL, RDCU_E_IO },
        { 0, 2, 0x00020000UL, RDCU_E_IO },
        { 0x12345UL, 0x10000UL, 0xFFFFFFFFUL, RDCU_E_IO },
        { 0x10000UL, 0, 0x0000FFFFUL, RDCU_E_OK }
    };
    unsigned char buf[16];
    unsigned long ret;
    unsigned short st;
    unsigned k, calls;
    char what[128];
    for (k = 0; k < sizeof(c) / sizeof(c[0]); k++) {
        h_fl_done = c[k].done;
        h_fl_failed = c[k].failed;
        calls = h_fl_calls;
        memset(buf, 0x5A, sizeof(buf));
        st = call(RDCU_FN_FLUSH, sizeof(buf), buf, &ret);
        sprintf(what, "FLUSH, %lu flushed and %lu not: status %u, retlen %08lXh, asked once, the buffer untouched",
                c[k].done, c[k].failed, c[k].st, c[k].ret);
        check(what, st == c[k].st && ret == c[k].ret && h_fl_calls == calls + 1 && untouched(buf, 0, sizeof(buf), 0x5A));
    }
    h_fl_done = 1;
    h_fl_failed = 0;
    st = call(RDCU_FN_FLUSH, 0, NULL, &ret);
    check("FLUSH with no buffer: OK, retlen 1", st == RDCU_E_OK && ret == 1);
}

/* RDCU_FN_AUD_VOLS (record 0035, section 5): the records, the records set, the
   path */
static void vols_cases(void)
{
    unsigned char buf[640];
    struct rdcu_volrec recs[3], many[RDCU_VOLS_MAX];
    unsigned long ret;
    unsigned short st;
    unsigned k;
    char what[128];
    memset(recs, 0, sizeof(recs));
    for (k = 0; k < 3; k++) {
        recs[k].key = 0x1000 + k;
        recs[k].vol[RDCU_MX_MASTER] = 0x0102 + k;
        recs[k].mute = (unsigned char)k;
    }
    /* nothing kept: an empty array, and its retlen 0 */
    h_nvols = 0;
    memset(buf, 0x5A, sizeof(buf));
    st = callx(RDCU_FN_AUD_VOLS, RDCU_VOLS_GET, 0, 0, sizeof(buf), buf, &ret);
    check("VOLS get, none kept: OK, retlen 0, nothing written", st == RDCU_E_OK && ret == 0 && untouched(buf, 0, sizeof(buf), 0x5A));
    h_nvols = 2;
    h_vols[0] = recs[0];
    h_vols[1] = recs[1];
    st = callx(RDCU_FN_AUD_VOLS, RDCU_VOLS_GET, 0, 0, sizeof(buf), NULL, &ret);
    check("VOLS get, no buffer: RDCU_E_SMALL, retlen the bytes needed", st == RDCU_E_SMALL && ret == 2 * RDCU_VOLREC_BYTES);
    memset(buf, 0x5A, sizeof(buf));
    st = callx(RDCU_FN_AUD_VOLS, RDCU_VOLS_GET, 0, 0, 2 * RDCU_VOLREC_BYTES - 1, buf, &ret);
    check("VOLS get, one byte short of the whole: RDCU_E_SMALL, nothing written",
          st == RDCU_E_SMALL && ret == 2 * RDCU_VOLREC_BYTES && untouched(buf, 0, sizeof(buf), 0x5A));
    memset(buf, 0x5A, sizeof(buf));
    st = callx(RDCU_FN_AUD_VOLS, RDCU_VOLS_GET, 0, 0, 2 * RDCU_VOLREC_BYTES, buf, &ret);
    check("VOLS get, exactly the whole: OK, retlen 64, the two records, nothing past",
          st == RDCU_E_OK && ret == 2 * RDCU_VOLREC_BYTES && memcmp(buf, &recs[0], RDCU_VOLREC_BYTES) == 0 &&
          memcmp(buf + RDCU_VOLREC_BYTES, &recs[1], RDCU_VOLREC_BYTES) == 0 && untouched(buf, 2 * RDCU_VOLREC_BYTES, sizeof(buf), 0x5A));
    memset(buf, 0x5A, sizeof(buf));
    st = callx(RDCU_FN_AUD_VOLS, RDCU_VOLS_GET, 0, 0, sizeof(buf), buf, &ret);
    check("VOLS get, more than the whole: OK, retlen 64, nothing past",
          st == RDCU_E_OK && ret == 2 * RDCU_VOLREC_BYTES && untouched(buf, 2 * RDCU_VOLREC_BYTES, sizeof(buf), 0x5A));
    /* a host that answers more than the interface holds: held to RDCU_VOLS_MAX */
    h_nvols = RDCU_VOLS_MAX + 1;
    for (k = 0; k <= RDCU_VOLS_MAX; k++) h_vols[k] = recs[k % 3];
    memset(buf, 0x5A, sizeof(buf));
    st = callx(RDCU_FN_AUD_VOLS, RDCU_VOLS_GET, 0, 0, sizeof(buf), buf, &ret);
    check("VOLS get, a host count past the maximum: OK, retlen 16 records",
          st == RDCU_E_OK && ret == RDCU_VOLS_MAX * RDCU_VOLREC_BYTES);
    /* set: whole records, buflen held, at most RDCU_VOLS_MAX */
    h_nvols = 0;
    h_volsets = 0;
    st = callx(RDCU_FN_AUD_VOLS, RDCU_VOLS_SET, 0, 0, sizeof(recs), NULL, &ret);
    check("VOLS set, no buffer: RDCU_E_SMALL, nothing kept", st == RDCU_E_SMALL && ret == RDCU_VOLREC_BYTES && h_volsets == 0);
    st = callx(RDCU_FN_AUD_VOLS, RDCU_VOLS_SET, 0, 0, RDCU_VOLREC_BYTES - 1, recs, &ret);
    check("VOLS set, short of one record: RDCU_E_SMALL, nothing kept", st == RDCU_E_SMALL && h_volsets == 0);
    st = callx(RDCU_FN_AUD_VOLS, RDCU_VOLS_SET, 0, 0, RDCU_VOLREC_BYTES, recs, &ret);
    check("VOLS set, one record: OK, kept, retlen 0", st == RDCU_E_OK && ret == 0 && h_volsets == 1 &&
          h_nvols == 1 && memcmp(&h_vols[0], &recs[0], RDCU_VOLREC_BYTES) == 0);
    st = callx(RDCU_FN_AUD_VOLS, RDCU_VOLS_SET, 0, 0, sizeof(recs) + 8, recs, &ret);
    check("VOLS set, three records and part of a fourth: OK, three kept",
          st == RDCU_E_OK && h_nvols == 3 && memcmp(h_vols, recs, sizeof(recs)) == 0);
    h_nvols = 0;
    for (k = 0; k < RDCU_VOLS_MAX; k++) {
        many[k] = recs[k % 3];
        many[k].key += k;
    }
    st = callx(RDCU_FN_AUD_VOLS, RDCU_VOLS_SET, 0, 0, (RDCU_VOLS_MAX + 4) * RDCU_VOLREC_BYTES, many, &ret);
    check("VOLS set, more records than the interface holds: OK, 16 kept", st == RDCU_E_OK && h_nvols == RDCU_VOLS_MAX &&
          memcmp(h_vols, many, sizeof(many)) == 0);
    /* the path: zero-terminated, held to buflen, retlen the bytes with the zero */
    st = callx(RDCU_FN_AUD_VOLS, RDCU_VOLS_PATH, 0, 0, 0, NULL, &ret);
    check("VOLS path, no buffer: RDCU_E_SMALL", st == RDCU_E_SMALL && ret == RDCU_VOLS_PATHMAX);
    memset(buf, 0x5A, sizeof(buf));
    st = callx(RDCU_FN_AUD_VOLS, RDCU_VOLS_PATH, 0, 0, 5, buf, &ret);
    check("VOLS path, 5 bytes: OK, \"C:\\R\", the zero at 4, retlen 5, nothing past",
          st == RDCU_E_OK && ret == 5 && memcmp(buf, "C:\\R", 4) == 0 && buf[4] == 0 && untouched(buf, 5, sizeof(buf), 0x5A));
    memset(buf, 0x5A, sizeof(buf));
    st = callx(RDCU_FN_AUD_VOLS, RDCU_VOLS_PATH, 0, 0, sizeof(buf), buf, &ret);
    check("VOLS path, room for the whole: OK, the whole path, retlen its bytes with the zero",
          st == RDCU_E_OK && ret == strlen(h_volpath) + 1 && strcmp((char *)buf, h_volpath) == 0 &&
          untouched(buf, strlen(h_volpath) + 1, sizeof(buf), 0x5A));
    /* another arg0: RDCU_E_BADFN, nothing written */
    for (k = 0; k < 2; k++) {
        unsigned long a0 = k ? 0xFFFFFFFFUL : 3;
        memset(buf, 0x5A, sizeof(buf));
        st = callx(RDCU_FN_AUD_VOLS, a0, 0, 0, sizeof(buf), buf, &ret);
        sprintf(what, "VOLS arg0 %lXh: RDCU_E_BADARG, retlen 0, nothing written", a0);
        check(what, st == RDCU_E_BADARG && ret == 0 && untouched(buf, 0, sizeof(buf), 0x5A));
    }
}

/* RDCU_FN_LOGX (record 0007, section 16): the bounds rdcuapi.c holds before the
   host is asked, and the host's answer passed on */
static void logx_cases(void)
{
    unsigned char buf[200];
    unsigned long ret;
    unsigned short st;
    h_lx_calls = 0;
    h_lx_st = RDCU_E_OK;
    h_lx_n = 100;
    st = callx(RDCU_FN_LOGX, 0, 0, 0, sizeof(buf), NULL, &ret);
    check("LOGX with no buffer: RDCU_E_SMALL, the host not asked", st == RDCU_E_SMALL && ret == RDCU_LOGX_MIN && h_lx_calls == 0);
    memset(buf, 0x5A, sizeof(buf));
    st = callx(RDCU_FN_LOGX, 0, 0, 0, RDCU_LOGX_MIN - 1, buf, &ret);
    check("LOGX into 63 bytes: RDCU_E_SMALL, nothing written, the host not asked",
          st == RDCU_E_SMALL && ret == RDCU_LOGX_MIN && h_lx_calls == 0 && untouched(buf, 0, sizeof(buf), 0x5A));
    st = callx(RDCU_FN_LOGX, 3, 0, 0, sizeof(buf), buf, &ret);
    check("LOGX in mode 3: RDCU_E_BADARG, the host not asked", st == RDCU_E_BADARG && ret == 0 && h_lx_calls == 0);
    st = callx(RDCU_FN_LOGX, 0xFFFFFFFFUL, 0, 0, sizeof(buf), buf, &ret);
    check("LOGX in mode FFFFFFFFh: RDCU_E_BADARG", st == RDCU_E_BADARG && ret == 0 && h_lx_calls == 0);
    st = callx(RDCU_FN_LOGX, RDCU_LOGX_CURSOR, 0x11223344UL, 0x55667788UL, sizeof(buf), buf, &ret);
    check("LOGX from a cursor: the host asked once with the mode, the cursor and buflen",
          st == RDCU_E_OK && h_lx_calls == 1 && h_lx_mode == RDCU_LOGX_CURSOR && h_lx_epoch == 0x11223344UL &&
          h_lx_next == 0x55667788UL && h_lx_max == sizeof(buf));
    check("LOGX: retlen the host's bytes", ret == 100 && buf[99] == 0xC3 && buf[100] == 0x5A);
    st = callx(RDCU_FN_LOGX, RDCU_LOGX_NEWEST, 0, 0, RDCU_LOGX_MIN, buf, &ret);
    check("LOGX into 64 bytes, mode 0: asked, retlen held to buflen", st == RDCU_E_OK && h_lx_calls == 2 &&
          h_lx_mode == RDCU_LOGX_NEWEST && ret == RDCU_LOGX_MIN);
    st = callx(RDCU_FN_LOGX, RDCU_LOGX_OLDEST, 1, 0, sizeof(buf), buf, &ret);
    check("LOGX: a cursor outside the cursor mode", st == RDCU_E_BADARG);
    st = callx(RDCU_FN_LOGX, RDCU_LOGX_OLDEST, 0, 0, sizeof(buf), buf, &ret);
    check("LOGX in mode 2: asked", st == RDCU_E_OK && h_lx_mode == RDCU_LOGX_OLDEST && ret == 100);
    h_lx_st = RDCU_E_NODEV;
    st = callx(RDCU_FN_LOGX, RDCU_LOGX_CURSOR, 0, 0, sizeof(buf), buf, &ret);
    check("LOGX: the host's RDCU_E_NODEV passed on, retlen 0", st == RDCU_E_NODEV && ret == 0);
    h_lx_st = RDCU_E_IO;
    st = callx(RDCU_FN_LOGX, RDCU_LOGX_NEWEST, 0, 0, sizeof(buf), buf, &ret);
    check("LOGX: the host's RDCU_E_IO passed on, retlen 0", st == RDCU_E_IO && ret == 0);
    h_lx_st = RDCU_E_OK;
}

/* The pointer calls belong to the shell (record 0049, section 7.1). */
static enum rdcu_api_address_class pointer_class(void *ctx, unsigned long first, unsigned long end)
{
    unsigned *classified = ctx;
    ++*classified;
    return first >= 0x500 && end <= 0x9FC00 ? RDCU_API_ADDRESS_CONVENTIONAL :
                                            RDCU_API_ADDRESS_EXCLUDED;
}

static void pointer_badfn_cases(void)
{
    static const unsigned short functions[] = { 0x0090, 0x0091, 0x0092 };
    static const unsigned char name[16] = "RDCHID";
    static const unsigned char report[16] = { 3, 0, 0xFE, 0xFF, 0, 0, 0, 0, 0, 1, 2, 0, 1 };
    struct rdcu_apireq r;
    unsigned classified = 0;
    struct rdcu_api_memory mem = { 0x20000000UL, pointer_class, NULL, 1 };
    unsigned char payload[16], mailbox[16];
    unsigned i;
    char what[80];

    mem.ctx = &classified;
    for (i = 0; i < sizeof(functions) / sizeof(functions[0]); ++i) {
        void *buf = NULL;
        memset(&r, 0, sizeof(r));
        memcpy(payload, name, sizeof(payload));
        memcpy(mailbox, report, sizeof(mailbox));
        r.fn = functions[i];
        r.arg0 = 2;
        r.arg1 = 1;
        r.retlen = 0xDEADBEEFUL;
        if (r.fn != 0x0091) {
            r.buf = 0x30000000UL;
            r.buflen = sizeof(payload);
            buf = r.fn == 0x0090 ? payload : mailbox;
        }
        sprintf(what, "unmarked %04Xh: BADFN without payload or mailbox access", r.fn);
        check(what, rdcu_api_call_at(&r, buf, &mem) == RDCU_E_BADFN &&
              r.retlen == 0 && classified == 0 &&
              memcmp(payload, name, sizeof(payload)) == 0 &&
              memcmp(mailbox, report, sizeof(mailbox)) == 0);
    }
}

static void badfn_cases(void)
{
    static const unsigned short codes[] = { 0x0000, 0x0002, 0x0016, 0x001F, 0x0024, 0x0026, 0x002F,
        0x0031, 0x0043, 0x0055, 0x0057, 0x0059, 0x0065, 0x0123, 0xFFFF };
    unsigned char buf[64];
    unsigned long ret;
    unsigned short st;
    unsigned k;
    char what[96];
    for (k = 0; k < sizeof(codes) / sizeof(codes[0]); k++) {
        memset(buf, 0x5A, sizeof(buf));
        st = call(codes[k], sizeof(buf), buf, &ret);
        sprintf(what, "code %04Xh: RDCU_E_BADFN, retlen 0, the buffer untouched", codes[k]);
        check(what, st == RDCU_E_BADFN && ret == 0 && untouched(buf, 0, sizeof(buf), 0x5A));
    }
}

#ifdef RDCU_DOS_AUDIO
#include "rdcuauen.h"

static int audio_input_open;

static int audio_read(struct adev *a, u8 *buf, int max, int cmd)
{
    (void)a;
    if (cmd) {
        audio_input_open = cmd == 1;
        return 0;
    }
    if (!audio_input_open || max != 8) return -1;
    buf[0] = 0xF8;
    return 1;
}

static int audio_list_two, audio_midi_gone;

struct adev *adev_get(int i)
{
    static struct adevops ops;
    static struct adev dev;
    static struct adev removed;
    if (audio_list_two && i == 6) {
        removed.type = AT_USB;
        removed.caps = WINAC_IN;
        removed.insrcs = RDCU_AS_MIC | RDCU_AS_LINE;
        removed.in.rate = 44100;
        removed.vid = 0x1234;
        removed.pid = 0x5678;
        removed.insrc = RDCU_AS_LINE;
        removed.hwvol = 1;
        removed.gone = 1;
        removed.name[0] = 'B';
        return &removed;
    }
    if (i != 2) return NULL;
    ops.midiin = audio_read;
    dev.ops = &ops;
    dev.type = 3;
    dev.caps = WINAC_MIDI | WINAC_MIDIIN;
    dev.gone = (u8)audio_midi_gone;
    dev.name[0] = 'A';
    return &dev;
}

int aeng_open(int dev, u32 dir, u32 ring, u32 rate, u32 bits, u32 ch, u32 flt, u32 *id)
{
    if (dev != 2 || dir != 1 || ring != 0x12340000UL || rate != 48000 ||
        bits != 32 || ch != 2 || flt != 0) return WINE_BADFN;
    *id = 7;
    return WINE_OK;
}

int aeng_ctl(u32 n, u32 op, u32 value)
{
    return n == 7 && op == RDCU_AC_VOLUME && value == 0x12345678UL ? WINE_OK : WINE_BADFN;
}

int aeng_mix(int dev, u32 ctl, int set, u32 value, u32 *ret)
{
    if (dev != 2 || (ctl != 1 && ctl != RDCU_MX_MUTE) || (!set && ctl != RDCU_MX_MUTE)) return WINE_BADFN;
    *ret = set ? value : 0;
    return WINE_OK;
}

int aeng_dev_midi(int dev, const u8 *p, int len)
{
    if (dev == 0xFF)
        return len == 2 && p[0] == 0xC0 && p[1] == 1 ? WINE_OK : WINE_BADFN;
    if (dev != 2 || audio_midi_gone) return WINE_NODEV;
    if (len == 3 && p[0] == 0x90 && p[1] == 60 && p[2] == 100) return WINE_OK;
    if (len > 1024) return WINE_BADFN;
    if (len == 5 && p[0] == 0xF0 && p[4] == 0xF7)
        return p[1] == 1 ? WINE_OK : WINE_BUSY;
    return WINE_BADFN;
}

static unsigned long saved_audio;
void rdcu_api_audsave(unsigned long dev) { saved_audio = dev + 1; }
static int muted_dev = -1, muted_value = -1;
void rdcu_audio_mute(int dev, int mute) { muted_dev = dev; muted_value = mute; }

static void audio_cases(void)
{
    unsigned long ret;
    unsigned char out[2 * RDCU_AUDDEV_BYTES];
    unsigned short st;

    st = call(RDCU_FN_AUD_DEVS, 0, NULL, &ret);
    check("audio device size query", st == RDCU_E_OK && ret == RDCU_AUDDEV_BYTES);
    memset(out, 0xA5, sizeof(out));
    st = call(RDCU_FN_AUD_DEVS, RDCU_AUDDEV_BYTES - 1, out, &ret);
    check("audio short list is atomic", st == RDCU_E_SMALL &&
          ret == RDCU_AUDDEV_BYTES && untouched(out, 0, sizeof(out), 0xA5));
    st = call(RDCU_FN_AUD_DEVS, sizeof(out), out, &ret);
    check("audio whole device list", st == RDCU_E_OK && ret == RDCU_AUDDEV_BYTES &&
          out[0] == 2 && out[1] == 3 && out[2] == (WINAC_MIDI | WINAC_MIDIIN) &&
          out[4] == 0 && out[16] == 'A' && out[63] == 0 &&
          untouched(out, RDCU_AUDDEV_BYTES, sizeof(out), 0xA5));
    {
        static const unsigned char gone[RDCU_AUDDEV_BYTES] = {
            6, AT_USB, WINAC_IN, RDCU_AS_MIC | RDCU_AS_LINE,
            0x44, 0xAC, 0, 0, 0x34, 0x12, 0x78, 0x56, RDCU_AS_LINE, 1, 1, 0, 'B'
        };
        audio_list_two = 1;
        st = call(RDCU_FN_AUD_DEVS, sizeof(out), out, &ret);
        check("audio list retains the removed device and reports every field",
              st == RDCU_E_OK && ret == sizeof(out) &&
              memcmp(out + RDCU_AUDDEV_BYTES, gone, sizeof(gone)) == 0);
        audio_list_two = 0;
    }
    st = callx(RDCU_FN_AUD_OPEN, 0x102, 48000, 0x220, 0, out, &ret);
    check("audio open returns stream number", st == RDCU_E_OK && ret == 7);
    st = callx(RDCU_FN_AUD_OPEN, 0x202, 48000, 0x220, 0, out, &ret);
    check("audio open: a bit beyond the direction", st == RDCU_E_BADARG);
    st = callx(RDCU_FN_AUD_OPEN, 0x102, 48000, 0x20220UL, 0, out, &ret);
    check("audio open: a bit beyond the float flag", st == RDCU_E_BADARG);
    st = callx(RDCU_FN_AUD_CTL, 7, RDCU_AC_VOLUME, 0x12345678UL, 0, NULL, &ret);
    check("audio control forwards stream and value", st == RDCU_E_OK && ret == 0);
    st = callx(RDCU_FN_AUD_MIX, 2, RDCU_AUD_SET | 1, 0x12345678UL, 0, NULL, &ret);
    check("audio mixer returns value", st == RDCU_E_OK && ret == 0x12345678UL && saved_audio == 3);
    check("a volume leaves the device's own mute", muted_dev == -1);
    st = callx(RDCU_FN_AUD_MIX, 2, RDCU_AUD_SET | RDCU_MX_MUTE, 0, 0, NULL, &ret);
    check("an unmute reaches the device's own mute", st == RDCU_E_OK && muted_dev == 2 && muted_value == 0);
    st = callx(RDCU_FN_AUD_MIX, 2, RDCU_AUD_SET | RDCU_MX_MUTE, 5, 0, NULL, &ret);
    check("a mute reaches the device's own mute", st == RDCU_E_OK && muted_dev == 2 && muted_value == 1);
    muted_dev = -1;
    st = callx(RDCU_FN_AUD_MIX, 2, RDCU_MX_MUTE, 0, 0, NULL, &ret);
    check("reading the mute leaves the device's own", muted_dev == -1);
    saved_audio = 0;
    st = callx(RDCU_FN_AUD_MIX, 2, RDCU_AUD_SET | 0x10001UL, 0x12345678UL, 0, NULL, &ret);
    check("audio mixer rejects reserved selector bits without saving",
          st == RDCU_E_BADARG && ret == 0 && saved_audio == 0);
    st = callx(RDCU_FN_AUD_MIDI, 0xFF, 0x01C0, 0, 0, NULL, &ret);
    check("audio short MIDI to synthesizer", st == RDCU_E_OK && ret == 0);
    st = callx(RDCU_FN_AUD_MIDI, 2, 0x643C90, 0, 0, NULL, &ret);
    check("audio USB short message", st == RDCU_E_OK && ret == 0);
    st = callx(RDCU_FN_AUD_MIDI, 3, 0x643C90, 0, 0, NULL, &ret);
    check("audio missing MIDI output", st == RDCU_E_NODEV && ret == 0);
    {
        static unsigned char sysex[1025] = { 0xF0, 1, 2, 3, 0xF7 };
        sysex[1024] = 0xF7;
        st = callx(RDCU_FN_AUD_MIDI, 2, 0, 0, 5, sysex, &ret);
        check("audio SysEx buffer", st == RDCU_E_OK && ret == 0);
        sysex[1] = 0;
        st = callx(RDCU_FN_AUD_MIDI, 2, 0, 0, 5, sysex, &ret);
        check("audio full MIDI queue returns busy", st == RDCU_E_BUSY && ret == 0);
        st = callx(RDCU_FN_AUD_MIDI, 2, 0, 0, sizeof(sysex), sysex, &ret);
        check("audio SysEx exceeds queue limit", st == RDCU_E_BADARG && ret == 0);
        st = callx(RDCU_FN_AUD_MIDI, 2, 0, 0, 65536UL, sysex, &ret);
        check("audio MIDI buffer length exceeds public bound", st == RDCU_E_BADARG && ret == 0);
    }
    st = callx(RDCU_FN_AUD_MIDI, 2, 0x643C90, 0, 3, NULL, &ret);
    check("audio MIDI length requires a buffer", st == RDCU_E_BADARG && ret == 0);
    st = callx(RDCU_FN_AUD_MIDIIN, 2, 1, 0, 0, NULL, &ret);
    check("audio MIDI input opens", st == RDCU_E_OK && ret == 0);
    st = callx(RDCU_FN_AUD_MIDIIN, 2, 0, 0, 8, out, &ret);
    check("audio MIDI input returns bytes", st == RDCU_E_OK && ret == 1 && out[0] == 0xF8);
    st = callx(RDCU_FN_AUD_MIDIIN, 2, 2, 0, 0, NULL, &ret);
    check("audio MIDI input closes", st == RDCU_E_OK && ret == 0);
    st = callx(RDCU_FN_AUD_MIDIIN, 2, 0, 0, 8, out, &ret);
    check("audio closed MIDI input returns no bytes", st == RDCU_E_OK && ret == 0);
    audio_midi_gone = 1;
    st = callx(RDCU_FN_AUD_MIDIIN, 2, 0, 0, 8, out, &ret);
    check("audio removed MIDI input reports gone", st == RDCU_E_NODEV && ret == 0);
    st = callx(RDCU_FN_AUD_MIDI, 2, 0x643C90, 0, 0, NULL, &ret);
    check("audio removed MIDI output reports gone", st == RDCU_E_NODEV && ret == 0);
    audio_midi_gone = 0;
}
#endif

/* the sound and camera calls but RDCU_FN_AUD_VOLS (records 0035 and 0036, steps S1 and C1): each code
   answers RDCU_E_NODEV without a bound core, with nothing written and retlen 0,
   whatever the buffer and its arguments; 0055h, 0057h and 0059h are never given
   and answer RDCU_E_BADFN (badfn_cases) */
#ifdef RDCU_CAM_GLUE
int rdcu_cam_model(void);  /* camera dispatch, admission and worker service */
#endif

static void audcam_cases(void)
{
    static const unsigned short fns[] = {
#ifndef RDCU_DOS_AUDIO
        RDCU_FN_AUD_DEVS, RDCU_FN_AUD_OPEN, RDCU_FN_AUD_CTL, RDCU_FN_AUD_MIX,
        RDCU_FN_AUD_MIDI, RDCU_FN_AUD_MIDIIN,
#endif
        RDCU_FN_CAM_DEVS, RDCU_FN_CAM_MODES, RDCU_FN_CAM_START, RDCU_FN_CAM_STOP,
        RDCU_FN_CAM_FRAME
    };
    unsigned char buf[80];
    unsigned long ret;
    unsigned short st;
    unsigned k;
    char what[96];
    for (k = 0; k < sizeof(fns) / sizeof(fns[0]); k++) {
        memset(buf, 0xA5, sizeof(buf));
        st = callx(fns[k], 0, 0, 0, sizeof(buf), buf, &ret);
        sprintf(what, "code %04Xh: RDCU_E_NODEV, retlen 0, the buffer untouched", fns[k]);
        check(what, st == RDCU_E_NODEV && ret == 0 && untouched(buf, 0, sizeof(buf), 0xA5));
    }
#ifdef RDCU_DOS_AUDIO
    audio_cases();
#else
    st = call(RDCU_FN_AUD_DEVS, 0, NULL, &ret);
    check("AUD_DEVS with no buffer: RDCU_E_NODEV, retlen 0", st == RDCU_E_NODEV && ret == 0);
#endif
    st = call(RDCU_FN_CAM_FRAME, 0, NULL, &ret);
    check("CAM_FRAME with no buffer: RDCU_E_NODEV, retlen 0", st == RDCU_E_NODEV && ret == 0);
}


#if RDCU_API_V09
/* The model's linked upper arena has allocated and free blocks followed by a
   malformed header. The classifier also knows the platform's excluded windows. */
static enum rdcu_api_address_class usb_class(void *ctx, unsigned long first, unsigned long end)
{
    static const struct {
        unsigned long header, end;
        unsigned owner;
        char signature;
    } mcbs[] = {
        { 0xC8000, 0xC9000, 0x1234, 'M' },
        { 0xC9000, 0xCA000, 0,      'M' },
        { 0xCA000, 0xCB000, 0x1234, '?' }
    };
    unsigned i;
    (void)ctx;
    if (first < 0x23000 && end > 0x22000) return RDCU_API_ADDRESS_EXCLUDED;
    if (end <= 0x9FC00) return RDCU_API_ADDRESS_CONVENTIONAL;
    /* An overbroad host classification cannot override the ABI's 1 MB bound. */
    if (end > 0x100000UL) return RDCU_API_ADDRESS_UMB;
    /* Video at A0000-BFFFF, option ROM through C7FFF, EMS at D0000-DFFFF,
       and system ROM at F0000-FFFFF are outside the proven chain. */
    for (i = 0; i < sizeof(mcbs) / sizeof(mcbs[0]); i++) {
        if (mcbs[i].signature != 'M') break;
        if (first >= mcbs[i].header + 16 && end <= mcbs[i].end && mcbs[i].owner)
            return RDCU_API_ADDRESS_UMB;
    }
    return RDCU_API_ADDRESS_EXCLUDED;
}

static unsigned long usb_ms;
static unsigned long usb_now(void) { return usb_ms; }

static void usb_dev(unsigned long id, struct rdcu_xfer_dev *info)
{
    static const struct rdcu_xfer_dev sample = { 7, 65536UL, 4096, 0x1234, 0x5678, 1, 1, 1 };
    if (id == 1) *info = sample;
}

static const struct rdcu_xfer_ops usb_ops = { usb_now, usb_dev, NULL };

#define USB_HAND RDCU_USB_HANDLE_BIT
#define USB_BUF 0x30000000UL
#define USB_OK RDCU_E_UNSUPPORTED
#define USB_BAD RDCU_E_BADARG

static void usb_cases(void)
{
    static const struct {
        const char *name;
        unsigned fn, status;
        unsigned long a0, a1, a2, ptr, len;
    } cases[] = {
        { "OPEN default", 0xA0, RDCU_E_OK, 1, 7, 0, 0, 0 },
        { "OPEN shortest lease", 0xA0, RDCU_E_OK, 1, 7, 60UL << 16, 0, 0 },
        { "OPEN longest lease", 0xA0, RDCU_E_OK, 1, 7, 600UL << 16, 0, 0 },
        { "OPEN short lease", 0xA0, USB_BAD, 1, 7, 59UL << 16, 0, 0 },
        { "OPEN long lease", 0xA0, USB_BAD, 1, 7, 601UL << 16, 0, 0 },
        { "OPEN reserved flags", 0xA0, USB_BAD, 1, 7, 1, 0, 0 },
        { "OPEN buffer unused", 0xA0, USB_BAD, 1, 7, 0, USB_BUF, 1 },
        { "OPEN zero ID", 0xA0, USB_BAD, 0, 7, 0, 0, 0 },
        { "OPEN controller ID", 0xA0, USB_BAD, RDCU_ID_HC, 7, 0, 0, 0 },
        { "IDENT port ID", 0xA3, USB_BAD, RDCU_ID_PORT, 0, 0, 0, 0 },
        { "IDENT high-word ID", 0xA3, USB_BAD, 0x10001UL, 0, 0, 0, 0 },
        { "CLOSE unknown handle", 0xA1, RDCU_E_NODEV, USB_HAND, 0, 0, 0, 0 },
        { "CLOSE unmarked handle", 0xA1, USB_BAD, 0x7FFFFFFFUL, 0, 0, 0, 0 },
        { "CLOSE arg1 unused", 0xA1, USB_BAD, USB_HAND, 1, 0, 0, 0 },
        { "CLOSE arg2 unused", 0xA1, USB_BAD, USB_HAND, 0, 1, 0, 0 },
        { "CLOSE buffer unused", 0xA1, USB_BAD, USB_HAND, 0, 0, USB_BUF, 1 },
        { "CONTROL OUT", 0xA2, USB_OK, USB_HAND, 0x12345540UL, 0xEA60FFFFUL, USB_BUF, 4096 },
        { "CONTROL IN", 0xA2, USB_OK, USB_HAND, 0xC0, 0, 0, 4096 },
        { "CONTROL no data", 0xA2, USB_OK, USB_HAND, 0x40, 0, 0, 0 },
        { "CONTROL reserved type", 0xA2, USB_BAD, USB_HAND, 0x60, 0, 0, 0 },
        { "CONTROL reserved recipient", 0xA2, USB_BAD, USB_HAND, 0x44, 0, 0, 0 },
        { "CONTROL timeout", 0xA2, USB_BAD, USB_HAND, 0x40, 60001UL << 16, 0, 0 },
        { "CONTROL oversized", 0xA2, USB_BAD, USB_HAND, 0xC0, 0, 0, 4097 },
        { "CONTROL IN pointer", 0xA2, USB_BAD, USB_HAND, 0xC0, 0, USB_BUF, 1 },
        { "CONTROL OUT missing pointer", 0xA2, USB_BAD, USB_HAND, 0x40, 0, 0, 1 },
        { "CONTROL OUT empty pointer", 0xA2, USB_BAD, USB_HAND, 0x40, 0, USB_BUF, 0 },
        { "IDENT query", 0xA3, RDCU_E_SMALL, 1, 0, 0, 0, 0 },
        { "IDENT short capacity", 0xA3, RDCU_E_SMALL, 1, 0, 0, USB_BUF, 15 },
        { "IDENT exact capacity", 0xA3, RDCU_E_OK, 1, 0, 0, USB_BUF, 16 },
        { "IDENT arg1 unused", 0xA3, USB_BAD, 1, 1, 0, 0, 0 },
        { "IDENT arg2 unused", 0xA3, USB_BAD, 1, 0, 1, 0, 0 },
        { "IDENT missing pointer", 0xA3, USB_BAD, 1, 0, 0, 0, 16 },
        { "IDENT empty pointer", 0xA3, USB_BAD, 1, 0, 0, USB_BUF, 0 },
        { "XFER OUT", 0xA4, USB_OK, USB_HAND, 1, 60000, USB_BUF, 65536UL },
        { "XFER OUT zero packet", 0xA4, USB_OK, USB_HAND, 1, 0, 0, 0 },
        { "XFER OUT missing pointer", 0xA4, USB_BAD, USB_HAND, 1, 0, 0, 1 },
        { "XFER OUT empty pointer", 0xA4, USB_BAD, USB_HAND, 1, 0, USB_BUF, 0 },
        { "XFER IN", 0xA4, USB_OK, USB_HAND, 0x8F, 0, 0, 65536UL },
        { "XFER IN empty", 0xA4, USB_BAD, USB_HAND, 0x81, 0, 0, 0 },
        { "XFER IN pointer", 0xA4, USB_BAD, USB_HAND, 0x81, 0, USB_BUF, 1 },
        { "XFER oversized", 0xA4, USB_BAD, USB_HAND, 0x81, 0, 0, 65537UL },
        { "XFER EP0", 0xA4, USB_BAD, USB_HAND, 0x80, 0, 0, 1 },
        { "XFER endpoint reserved bit", 0xA4, USB_BAD, USB_HAND, 0x11, 0, 0, 0 },
        { "XFER endpoint high word", 0xA4, USB_BAD, USB_HAND, 0x10001UL, 0, 0, 0 },
        { "XFER timeout", 0xA4, USB_BAD, USB_HAND, 1, 60001, 0, 0 },
        { "RESETEP", 0xA5, USB_OK, USB_HAND, 0x81, 0, 0, 0 },
        { "RESETEP EP0", 0xA5, USB_BAD, USB_HAND, 0, 0, 0, 0 },
        { "RESETEP arg2 unused", 0xA5, USB_BAD, USB_HAND, 1, 1, 0, 0 },
        { "RESETEP buffer unused", 0xA5, USB_BAD, USB_HAND, 1, 0, USB_BUF, 1 },
        { "BENCH", 0xA6, USB_OK, USB_HAND, 1, 0, USB_BUF, 16 },
        { "BENCH EP0", 0xA6, USB_BAD, USB_HAND, 0, 0, USB_BUF, 16 },
        { "BENCH size short", 0xA6, USB_BAD, USB_HAND, 1, 0, USB_BUF, 15 },
        { "BENCH size long", 0xA6, USB_BAD, USB_HAND, 1, 0, USB_BUF, 17 },
        { "BENCH arg2 unused", 0xA6, USB_BAD, USB_HAND, 1, 1, USB_BUF, 16 },
        { "BENCH missing pointer", 0xA6, USB_BAD, USB_HAND, 1, 0, 0, 16 },
        { "READQ", 0xA7, USB_OK, USB_HAND, 0x81, 60000, 0, 65536UL },
        { "READQ EP0", 0xA7, USB_BAD, USB_HAND, 0x80, 0, 0, 1 },
        { "READQ OUT", 0xA7, USB_BAD, USB_HAND, 1, 0, 0, 1 },
        { "READQ timeout", 0xA7, USB_BAD, USB_HAND, 0x81, 60001, 0, 1 },
        { "READQ pointer", 0xA7, USB_BAD, USB_HAND, 0x81, 0, USB_BUF, 1 },
        { "READQ empty", 0xA7, USB_BAD, USB_HAND, 0x81, 0, 0, 0 },
        { "READQ oversized", 0xA7, USB_BAD, USB_HAND, 0x81, 0, 0, 65537UL },
        { "POLL ticket", 0xA8, USB_BAD, USB_HAND, 1, 0, 0, 0 },
        { "POLL large", 0xA8, USB_BAD, USB_HAND, 1, 1, USB_BUF, 513 },
        { "POLL reserved bit", 0xA8, USB_BAD, USB_HAND, 1, 2, 0, 0 },
        { "POLL renewal", 0xA8, RDCU_E_OK, USB_HAND, 0, 0, 0, 0 },
        { "POLL renewal with capacity", 0xA8, USB_BAD, USB_HAND, 0, 0, USB_BUF, 1 },
        { "POLL renewal with flag", 0xA8, USB_BAD, USB_HAND, 0, 1, 0, 0 },
        { "POLL missing pointer", 0xA8, USB_BAD, USB_HAND, 1, 0, 0, 1 },
        { "POLL empty pointer", 0xA8, USB_BAD, USB_HAND, 1, 0, USB_BUF, 0 },
        { "CANCEL ticket", 0xA9, USB_BAD, USB_HAND, 1, 0, 0, 0 },
        { "CANCEL zero ticket", 0xA9, USB_BAD, USB_HAND, 0, 0, 0, 0 },
        { "CANCEL arg2 unused", 0xA9, USB_BAD, USB_HAND, 1, 1, 0, 0 },
        { "CANCEL buffer unused", 0xA9, USB_BAD, USB_HAND, 1, 0, USB_BUF, 1 },

        { "range last byte of segment", 0xA3, RDCU_E_SMALL, 1, 0, 0, 0x3000FFFFUL, 1 },
        { "range wraps segment", 0xA3, USB_BAD, 1, 0, 0, 0x3000FFFFUL, 2 },
        { "range length overflows arithmetic", 0xA3, USB_BAD, 1, 0, 0, 0x30000001UL, 0xFFFFFFFFUL },
        { "range HMA", 0xA3, USB_BAD, 1, 0, 0, 0xFFFF0010UL, 1 },
        { "range crosses 1 MB", 0xA3, USB_BAD, 1, 0, 0, 0xFFFF000FUL, 2 },
        { "range IVT", 0xA3, USB_BAD, 1, 0, 0, 0x000003FFUL, 1 },
        { "range BDA", 0xA3, USB_BAD, 1, 0, 0, 0x004000FFUL, 1 },
        { "range above BDA", 0xA3, RDCU_E_SMALL, 1, 0, 0, 0x00500000UL, 1 },
        { "range last conventional byte", 0xA3, RDCU_E_SMALL, 1, 0, 0, 0x9FBF000FUL, 1 },
        { "range above conventional ceiling", 0xA3, USB_BAD, 1, 0, 0, 0x9FBF000FUL, 2 },
        { "range allocated UMB", 0xA3, RDCU_E_OK, 1, 0, 0, 0xC8010000UL, 16 },
        { "range UMB header", 0xA3, USB_BAD, 1, 0, 0, 0xC8000000UL, 16 },
        { "range crosses UMB end", 0xA3, USB_BAD, 1, 0, 0, 0xC8FF000FUL, 2 },
        { "range free UMB", 0xA3, USB_BAD, 1, 0, 0, 0xC9010000UL, 16 },
        { "range malformed MCB", 0xA3, USB_BAD, 1, 0, 0, 0xCA010000UL, 16 },
        { "range unknown upper RAM", 0xA3, USB_BAD, 1, 0, 0, 0xE0000000UL, 16 },
        { "range EMS", 0xA3, USB_BAD, 1, 0, 0, 0xD0000000UL, 16 },
        { "range video", 0xA3, USB_BAD, 1, 0, 0, 0xB8000000UL, 16 },
        { "range option ROM", 0xA3, USB_BAD, 1, 0, 0, 0xC0000000UL, 16 },
        { "range system ROM", 0xA3, USB_BAD, 1, 0, 0, 0xF0000000UL, 16 },
        { "range driver storage", 0xA3, USB_BAD, 1, 0, 0, 0x22000000UL, 16 },
        { "range aliased request overlap", 0xA3, USB_BAD, 1, 0, 0, 0x1FFF0010UL, 16 },
        { "range crosses request start", 0xA3, USB_BAD, 1, 0, 0, 0x1FFF000FUL, 2 },
        { "range meets request end", 0xA3, RDCU_E_OK, 1, 0, 0, 0x20000020UL, 16 }
    };
    static const struct {
        const char *name;
        struct rdcu_usbbench bench;
        unsigned status;
    } bench_cases[] = {
        { "BENCH maximum values", { 65536UL, 65535UL, 60000, 8, 0 }, USB_OK },
        { "BENCH empty transfers", { 0, 1, 0, 1, 0 }, USB_BAD },
        { "BENCH oversized transfers", { 65537UL, 1, 0, 1, 0 }, USB_BAD },
        { "BENCH zero count", { 1, 0, 0, 1, 0 }, USB_BAD },
        { "BENCH count above word", { 1, 65536UL, 0, 1, 0 }, USB_BAD },
        { "BENCH timeout", { 1, 1, 60001, 1, 0 }, USB_BAD },
        { "BENCH zero depth", { 1, 1, 0, 0, 0 }, USB_BAD },
        { "BENCH depth above eight", { 1, 1, 0, 9, 0 }, USB_BAD },
        { "BENCH reserved word", { 1, 1, 0, 1, 1 }, USB_BAD }
    };
    struct rdcu_api_memory mem = { 0x20000000UL, usb_class, NULL, 0 };
    struct rdcu_usbbench bench = { 1, 1, 0, 1, 0 };
    struct rdcu_apireq r;
    unsigned char payload[32];
    unsigned i, status;
    unsigned long handle = 0, expected_length;
    struct rdcu_usbident ident;
    void *buf;
    int needs_handle;

    rdcu_api_xfer_ops(&usb_ops);

    memset(payload, 0xA5, sizeof(payload));
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        needs_handle = cases[i].a0 == USB_HAND && cases[i].status != RDCU_E_NODEV;
        if (needs_handle && !handle) {
            memset(&r, 0, sizeof(r));
            r.fn = RDCU_FN_USB_OPEN;
            r.arg0 = 1;
            r.arg1 = 7;
            check("fixture opens", rdcu_api_call_at(&r, NULL, &mem) == RDCU_E_OK);
            handle = r.retlen;
        }
        memset(&r, 0, sizeof(r));
        r.fn = cases[i].fn;
        r.arg0 = needs_handle ? handle : cases[i].a0;
        r.arg1 = cases[i].a1;
        r.arg2 = cases[i].a2;
        r.buf = cases[i].ptr;
        r.buflen = cases[i].len;
        r.retlen = 0xCCCCCCCCUL;
        buf = r.fn == RDCU_FN_USB_BENCH ? (void *)&bench : (void *)payload;
        status = rdcu_api_call_at(&r, buf, &mem);
        expected_length = 0;
        if (cases[i].status == RDCU_E_OK && r.fn == RDCU_FN_USB_OPEN) {
            check(cases[i].name, status == RDCU_E_OK && (r.retlen & USB_HAND));
            check("fixture closes", rdcu_xfer_close(r.retlen) == RDCU_E_OK);
            rdcu_xfer_tick();
            continue;
        }
        if (cases[i].status == RDCU_E_SMALL || (cases[i].status == RDCU_E_OK && r.fn == RDCU_FN_USB_IDENT))
            expected_length = RDCU_USBIDENT_BYTES;
        check(cases[i].name, status == cases[i].status && r.retlen == expected_length);
        if (status == RDCU_E_OK && r.fn == RDCU_FN_USB_IDENT) {
            memcpy(&ident, payload, sizeof(ident));
            check("IDENT fields", ident.generation == 7 && ident.vid == 0x1234 &&
                  ident.pid == 0x5678 && ident.max_transfer == 65536UL && ident.max_control == 4096 &&
                  ident.flags == (RDCU_USB_IDENT_QUEUEOK | RDCU_USB_IDENT_OWNED));
            memset(payload, 0xA5, RDCU_USBIDENT_BYTES);
        }
        check("generic payload beyond reply", untouched(payload, 0, sizeof(payload), 0xA5));
    }
    memset(&r, 0, sizeof(r));
    r.fn = RDCU_FN_USB_BENCH;
    r.arg0 = handle;
    r.arg1 = 1;
    r.buf = USB_BUF;
    r.buflen = RDCU_USBBENCH_BYTES;
    for (i = 0; i < sizeof(bench_cases) / sizeof(bench_cases[0]); i++) {
        bench = bench_cases[i].bench;
        status = rdcu_api_call_at(&r, &bench, &mem);
        check(bench_cases[i].name, status == bench_cases[i].status &&
              memcmp(&bench, &bench_cases[i].bench, sizeof(bench)) == 0);
    }
    check("BENCH inaccessible mapping", rdcu_api_call_at(&r, NULL, &mem) == USB_BAD);
    r.buf = 0xB8000000UL;
    bench = bench_cases[0].bench;
    check("BENCH excluded with valid metadata", rdcu_api_call_at(&r, &bench, &mem) == USB_BAD);

    memset(&r, 0, sizeof(r));
    r.fn = RDCU_FN_USB_XFER;
    r.arg0 = handle;
    r.arg1 = 2;
    mem.bounded = 1;
    check("a bounded start needs the worker", rdcu_api_call_at(&r, NULL, &mem) == RDCU_E_BUSY && r.retlen == 5);
    mem.bounded = 0;

    memset(&r, 0, sizeof(r));
    r.fn = RDCU_FN_USB_CLOSE;
    r.arg0 = handle;
    r.rsv = 1;
    check("request reserved word", rdcu_api_call_at(&r, NULL, &mem) == USB_BAD);
    r.rsv = 0;
    mem.request = 0x3000FFE0UL;
    check("request ends at segment boundary", rdcu_api_call_at(&r, NULL, &mem) == RDCU_E_OK);
    check("CLOSE revokes", rdcu_api_call_at(&r, NULL, &mem) == RDCU_E_NODEV);
    r.fn = RDCU_FN_USB_POLL;
    mem.request++;
    check("request crosses segment boundary", rdcu_api_call_at(&r, NULL, &mem) == USB_BAD);
    mem.request = 0xC8010000UL;
    check("request in allocated UMB", rdcu_api_call_at(&r, NULL, &mem) == RDCU_E_NODEV);
    mem.request = 0xD0000000UL;
    check("request in EMS", rdcu_api_call_at(&r, NULL, &mem) == USB_BAD);
    mem.request = 0x20000000UL;
    mem.classify = NULL;
    check("request lacks address classifier", rdcu_api_call_at(&r, NULL, &mem) == USB_BAD);
    check("request lacks address context", rdcu_api_call(&r, NULL) == USB_BAD);
    mem.classify = usb_class;
    r.fn = RDCU_FN_USB_POLL;
    r.arg1 = 1;
    r.arg2 = 2;
    check("invalid POLL flag precedes revoked handle", rdcu_api_call_at(&r, NULL, &mem) == USB_BAD);
    r.fn = RDCU_FN_USB_CANCEL;
    r.arg1 = r.arg2 = 0;
    check("zero CANCEL ticket precedes revoked handle", rdcu_api_call_at(&r, NULL, &mem) == USB_BAD);
    r.fn = RDCU_FN_USB_XFER;
    r.arg1 = 1;
    check("valid deferred operation with revoked handle", rdcu_api_call_at(&r, NULL, &mem) == RDCU_E_NODEV);
    r.arg1 = 0;
    check("invalid deferred operation with revoked handle", rdcu_api_call_at(&r, NULL, &mem) == USB_BAD);
    rdcu_xfer_tick();
    memset(&r, 0, sizeof(r));
    r.fn = RDCU_FN_USB_OPEN;
    r.arg0 = 1;
    r.arg1 = 7;
    check("renewal fixture opens", rdcu_api_call_at(&r, NULL, &mem) == RDCU_E_OK);
    r.arg0 = r.retlen;
    r.fn = RDCU_FN_USB_POLL;
    usb_ms = 59999;
    check("unknown POLL ticket", rdcu_api_call_at(&r, NULL, &mem) == USB_BAD && r.retlen == 0);
    r.fn = RDCU_FN_USB_CANCEL;
    check("unknown CANCEL ticket", rdcu_api_call_at(&r, NULL, &mem) == USB_BAD && r.retlen == 0);
    r.fn = RDCU_FN_USB_POLL;
    r.arg1 = 0;
    usb_ms = 60000;
    check("unknown ticket did not renew", rdcu_api_call_at(&r, NULL, &mem) == RDCU_E_NODEV);
    rdcu_xfer_tick();
    r.fn = RDCU_FN_USB_OPEN;
    r.arg0 = 1;
    r.arg1 = 7;
    check("ticket-zero fixture opens", rdcu_api_call_at(&r, NULL, &mem) == RDCU_E_OK);
    r.arg0 = r.retlen;
    r.fn = RDCU_FN_USB_POLL;
    r.arg1 = 0;
    usb_ms = 119999;
    check("ticket-zero POLL renews", rdcu_api_call_at(&r, NULL, &mem) == RDCU_E_OK);
    usb_ms = 120000;
    check("ticket-zero POLL survived the original deadline", rdcu_api_call_at(&r, NULL, &mem) == RDCU_E_OK);
    usb_ms = 179999;
    r.arg2 = 1;
    check("malformed POLL", rdcu_api_call_at(&r, NULL, &mem) == USB_BAD);
    usb_ms++;
    r.arg2 = 0;
    check("malformed POLL did not renew", rdcu_api_call_at(&r, NULL, &mem) == RDCU_E_NODEV);
    for (i = RDCU_USB_RESERVED_FIRST; i <= RDCU_USB_RESERVED_LAST; i++) {
        r.fn = i;
        r.buf = USB_BUF;
        r.buflen = sizeof(payload);
        r.retlen = 0xCCCCCCCCUL;
        check("reserved generic function", rdcu_api_call_at(&r, payload, &mem) == RDCU_E_BADFN &&
              r.retlen == 0 && untouched(payload, 0, sizeof(payload), 0xA5));
    }
}
#else
static void usb_cases(void)
{
    struct rdcu_apireq r;
    unsigned fn;

    for (fn = RDCU_FN_SER_PORTS; fn <= 0x8F; fn++) {
        check("serial range answers BADFN in the comparison image",
              callx((unsigned short)fn, 0, 0, 0, 0, NULL, &r.retlen) == RDCU_E_BADFN && !r.retlen);
    }
    for (fn = RDCU_FN_USB_OPEN; fn <= RDCU_USB_RESERVED_LAST; fn++) {
        memset(&r, 0, sizeof(r));
        r.fn = fn;
        r.retlen = 0xCCCCCCCCUL;
        check("0.8 refuses generic function",
              rdcu_api_call(&r, NULL) == RDCU_E_BADFN && r.retlen == 0);
    }
}
#endif

/* Every argument a function does not read, and the reserved word, are 0, so
   that a later interface can give them a meaning; the bits are arg0, arg1,
   arg2 read */
static void later_cases(void);

static void unused_cases(void)
{
    static const struct { unsigned short fn; unsigned char used; } t[] = {
        { RDCU_FN_INFO, 0 }, { RDCU_FN_USBTREE, 0 }, { RDCU_FN_USBDESC, 1 }, { RDCU_FN_USBEJECT, 1 },
        { RDCU_FN_TBTREE, 0 }, { RDCU_FN_HCS, 0 }, { RDCU_FN_INPUT, 0 }, { RDCU_FN_DISKS, 0 },
        { RDCU_FN_RAWREAD, 7 }, { RDCU_FN_UNITS, 0 }, { RDCU_FN_CDREQ, 0 }, { RDCU_FN_BIOSMAP, 0 },
        { RDCU_FN_LOG, 0 }, { RDCU_FN_LOGX, 7 }, { RDCU_FN_SETOPT, 3 }, { RDCU_FN_FLUSH, 0 },
        { RDCU_FN_AUD_VOLS, 1 }, { RDCU_FN_AUD_DEVS, 0 }, { RDCU_FN_AUD_OPEN, 7 }, { RDCU_FN_AUD_CTL, 7 },
        { RDCU_FN_AUD_MIX, 7 }, { RDCU_FN_AUD_MIDI, 3 }, { RDCU_FN_AUD_MIDIIN, 3 },
        { RDCU_FN_CAM_DEVS, 0 }, { RDCU_FN_CAM_MODES, 1 }, { RDCU_FN_CAM_START, 3 },
        { RDCU_FN_CAM_STOP, 1 }, { RDCU_FN_CAM_FRAME, 3 },
    };
    unsigned char buf[64];
    struct rdcu_apireq r;
    char what[112];
    unsigned i, k;

    for (i = 0; i < sizeof(t) / sizeof(t[0]); i++) {
        for (k = 0; k < 4; k++) {
            if (k < 3 && (t[i].used & (1u << k))) continue;
            memset(&r, 0, sizeof(r));
            memset(buf, 0xA5, sizeof(buf));
            r.fn = t[i].fn;
            r.buf = 0x12340000UL;
            r.buflen = sizeof(buf);
            r.retlen = 0xCCCCCCCCUL;
            if (k == 0) r.arg0 = 1;
            else if (k == 1) r.arg1 = 0x10000UL;
            else if (k == 2) r.arg2 = 0x80000000UL;
            else r.rsv = 1;
            sprintf(what, "function %04Xh with %s not 0: RDCU_E_BADARG, nothing done", t[i].fn,
                    k == 0 ? "arg0" : k == 1 ? "arg1" : k == 2 ? "arg2" : "rsv");
            check(what, rdcu_api_call(&r, buf) == RDCU_E_BADARG && r.retlen == 0 &&
                  untouched(buf, 0, sizeof(buf), 0xA5));
        }
    }
}

#if RDCU_API_V09
static enum rdcu_api_address_class conventional(void *ctx, unsigned long first, unsigned long end)
{
    (void)ctx;
    (void)first;
    (void)end;
    return RDCU_API_ADDRESS_CONVENTIONAL;
}
#endif

/* What a later claim of one interface would use is
   refused today, so that giving it a meaning breaks nobody: IDENT's arg1,
   OPEN's low word of arg2 and its buffer, the isochronous codes */
static void later_cases(void)
{
#if RDCU_API_V09
    static const struct { unsigned short fn; unsigned long a1, a2, len; const char *what; } t[] = {
        { RDCU_FN_USB_IDENT, 1, 0, 0, "IDENT of an interface" },
        { RDCU_FN_USB_OPEN, 1, 1, 0, "OPEN of one interface" },
        { RDCU_FN_USB_OPEN, 1, 2, 0, "OPEN taking an interface" },
        { RDCU_FN_USB_OPEN, 1, 0x3CUL, 0, "OPEN naming classes" },
        { RDCU_FN_USB_OPEN, 1, 0x0100UL, 0, "OPEN naming an interface number" },
        { RDCU_FN_USB_OPEN, 1, 0, 4, "OPEN with a buffer" },
    };
    struct rdcu_api_memory mem;
    struct rdcu_apireq r;
    unsigned char payload[16];
    char what[96];
    unsigned i;

    memset(&mem, 0, sizeof(mem));
    mem.request = 0x20000000UL;
    mem.classify = conventional;
    for (i = 0; i < sizeof(t) / sizeof(t[0]); i++) {
        memset(&r, 0, sizeof(r));
        r.fn = t[i].fn;
        r.arg0 = 1;
        r.arg1 = t[i].a1;
        r.arg2 = t[i].a2;
        r.buflen = t[i].len;
        r.buf = t[i].len ? 0x40000000UL : 0;
        memset(payload, 0, sizeof(payload));
        sprintf(what, "%s: RDCU_E_BADARG", t[i].what);
        check(what, rdcu_api_call_at(&r, payload, &mem) == RDCU_E_BADARG);
    }
#endif
}

int main(void)
{
    info_cases();
    info_calls = 0;
    cdreq_cases();
    legacy_upper_cases();
    offsets();
    tree_cases();
    hcs_cases();
    tbt_cases();
    disks_cases();
    units_cases();
    single_cases();
    desc_cases();
    eject_cases();
    rawread_cases();
    log_cases();
    logx_cases();
    setopt_cases();
    flush_cases();
    audcam_cases();
    vols_cases();
    badfn_cases();
    unused_cases();
    later_cases();
    pointer_badfn_cases();
    usb_cases();
    printf("apimodel: %u checks, %u failures\n", checks, failures);
#ifdef RDCU_CAM_GLUE
    failures += rdcu_cam_model();
#endif
    return failures ? 1 : 0;
}
