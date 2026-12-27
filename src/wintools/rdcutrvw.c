/*
 * rdcutrvw.c - the USB Tree's views over the driver, with no Windows and no DOS call in
 * them (design record 0043, section 4), shared by RDCUTR16.EXE, RDCUTR12.EXE,
 * RDCUTRFS.EXE and their host test. Moved out of rdcutree.c, whose lines came from
 * WINUSB 1.2's src/win/usbtree.c at https://github.com/ages2001/WINUSB, commit
 * 931b07fed072d1234be0c9c70c0760d43a746722 (which carries no notice of its own), with
 * design record 0024's edits; placed by scripts/arrival/dos-ranges.json. Each program
 * gives the port tv: the driver's call, where its answers land and a real-mode interrupt.
 */
#include <stdio.h>
#include <string.h>
#include "rdcutrvw.h"

#define MIN(a, b) ((a) < (b) ? (a) : (b))

struct tv_port tv;

/* ---- disks, partitions, file systems ---- */

static struct fswork fswork;

static unsigned long rd_ssize;

static int rd_sect(void *ctx, unsigned long lba, unsigned cnt, unsigned char *buf, unsigned size)
{
    unsigned long len, n = (unsigned long)cnt * rd_ssize;
    if (n > size || n > tv.datalen) return -1;
    if (tv.call(RDCU_FN_RAWREAD, *(unsigned char *)ctx, lba, cnt, &len) != RDCU_E_OK || len < n) return -1;
    memcpy(buf, tv.data, (unsigned)n);
    return 0;
}

struct rdcu_diskinfo tv_dk[TOOL_MAXDISKS];
int tv_ndk;
static struct rdcu_unit units[TOOL_MAXUNITS];
static int nunits, firstdrive;

/* the disks and the units, each count bounded and said (record 0024, E3) */
int tv_load_disks(struct sbuf *s)
{
    unsigned long len;
    int r, note;
    tv_ndk = nunits = 0;
    if ((r = tv.call(RDCU_FN_UNITS, 0, 0, 0, &len)) != RDCU_E_OK) return r;
    firstdrive = UNITS_FIRST(len);
    nunits = win_count(UNITS_BYTES(len), tv.datalen, sizeof(struct rdcu_unit), TOOL_MAXUNITS, &note);
    memcpy(units, tv.data, nunits * sizeof(struct rdcu_unit));
    if (s) win_note(s, "units", note);
    if ((r = tv.call(RDCU_FN_DISKS, 0, 0, 0, &len)) != RDCU_E_OK) return r;
    tv_ndk = win_count(len, tv.datalen, sizeof(struct rdcu_diskinfo), TOOL_MAXDISKS, &note);
    memcpy(tv_dk, tv.data, tv_ndk * sizeof(struct rdcu_diskinfo));
    if (s) win_note(s, "disks", note);
    return RDCU_E_OK;
}

/* disks of the driver; only the disks of USB device usbdev when it is not 0 */
int tv_disks_of(struct sbuf *s, unsigned usbdev)
{
    int i, r, shown = 0;
    if ((r = tv_load_disks(s)) != RDCU_E_OK) {
        sb_printf(s, "\r\nThe driver refused its disks (error %d).\r\n", r);
        return 0;
    }
    for (i = 0; i < tv_ndk; i++) {
        struct fsdisk fd;
        char sz[24];
        if (usbdev && tv_dk[i].usbdev != usbdev) continue;
        shown++;
        win_size(sz, tv_dk[i].sectors_lo, tv_dk[i].sectors_hi, tv_dk[i].ssize);
        sb_printf(s, "\r\nDisk %u: %.40s\r\n", tv_dk[i].index, tv_dk[i].model);
        if (!tv_dk[i].present) {
            sb_printf(s, "No medium\r\n");
            continue;
        }
        sb_printf(s, "Capacity:\t%s, %lu-byte sectors\r\n", sz, tv_dk[i].ssize);
        if (tv_dk[i].serial[0]) sb_printf(s, "Serial number:\t%.24s\r\n", tv_dk[i].serial);
        sb_printf(s, "Activity:\t%lu read, %lu written, %lu errors\r\n", tv_dk[i].reads, tv_dk[i].writes, tv_dk[i].errors);
        if (tv_dk[i].shared) sb_printf(s, "Also a BIOS disk\r\n");
        rd_ssize = tv_dk[i].ssize;
        fd.work = &fswork;
        fd.read = rd_sect;
        fd.ctx = &tv_dk[i].index;
        fd.ssize = tv_dk[i].ssize;
        fd.sectors = tv_dk[i].sectors_hi ? 0xFFFFFFFFUL : tv_dk[i].sectors_lo;
        fd.index = tv_dk[i].index;
        fd.units = units;
        fd.nunits = nunits;
        fd.firstdrive = firstdrive;
        win_partitions(s, &fd);
    }
    return shown;
}

/* ---- the tree ---- */

/* the tree's last answer: the driver's refusal, and what bounded its count (record 0024,
   E3), said in the driver's entry and the report */
static int tree_err, tree_note;

void tv_see(void)
{
    unsigned long len;
    tv.enhanced = 0;
    if (!tv.have_usb || !tv.away || tv.pb[RDCU_PB_STATE] != RDCU_ST_WINDOWS) return;
    if (tv.call(RDCU_FN_USBTREE, 0, 0, 0, &len) == RDCU_E_AWAY) return;
    tv.away = 0;
    tv.enhanced = 1;
}

/* fetches the tree; returns 1 when anything changed (record 0024, E5) */
int tv_fetch(void)
{
    unsigned long len;
    int r = RDCU_E_OK, note = 0, was_err = tree_err, was_note = tree_note, changed;
    nnodes = 0;
    if (tv.have_usb && !tv.away) {
        r = tv.call(RDCU_FN_USBTREE, 0, 0, 0, &len);
        if (r == RDCU_E_OK) {
            nnodes = win_count(len, tv.datalen, sizeof(struct rdcu_usbnode), MAXNODES, &note);
            memcpy(nodes, tv.data, nnodes * sizeof(struct rdcu_usbnode));
        }
    }
    tree_err = r;
    tree_note = note;
    changed = tl_changed();
    return changed || tree_err != was_err || tree_note != was_note;
}

/* the tree's refusal or its bounded count, in words */
void tv_tree_said(struct sbuf *s)
{
    if (tree_err == RDCU_E_SMALL)
        sb_printf(s, "\r\nThe tree does not fit in the %u bytes of conventional memory this program has; no device is listed.\r\n",
                  tv.datalen);
    else if (tree_err != RDCU_E_OK)
        sb_printf(s, "\r\nThe driver refused the tree (error %d); no device is listed.\r\n", tree_err);
    if (tree_note & CNT_PASTBUF) sb_printf(s, "\r\n(The tree's answer is longer than the buffer; read up to it.)\r\n");
    if (tree_note & CNT_PASTMAX) sb_printf(s, "\r\n(More entries in the tree than this program shows; the first %d shown.)\r\n", MAXNODES);
    if (tree_note & CNT_PART) sb_printf(s, "\r\n(The tree's answer ends inside an entry; read up to the last whole one.)\r\n");
}

/* ---- details ---- */

void tv_detail_dev(struct sbuf *s, const struct rdcu_usbnode TL_FAR *n)
{
    unsigned long len;
    int r;
    tl_detail_dev(s, n);
    if (tl_ejectable(n)) tv_disks_of(s, n->id);
    r = tv.call(RDCU_FN_USBDESC, n->id, 0, 0, &len);
    if (r == RDCU_E_OK)
        tl_descriptors(s, tv.data, MIN(len, (unsigned long)tv.datalen));
    else if (r == RDCU_E_SMALL)
        sb_printf(s, "\r\nThe descriptors do not fit in the %u bytes of conventional memory this program has.\r\n",
                  tv.datalen);
    else
        sb_printf(s, "\r\nThe driver refused the descriptors (error %d).\r\n", r);
}

void tv_show_disks(struct sbuf *s)
{
    sb_printf(s, "Disks and partitions\r\n");
    if (!tv_disks_of(s, 0)) sb_printf(s, "\r\nNo disks.\r\n");
}

/* the driver, its controllers, the BIOS disks it serves, the input devices and the
   Thunderbolt and USB4 view, as RDCUTRDO gives them with no switch, /H, /I and /B
   (record 0024, E10; record 0034, section 7.1) */
void tv_show_driver(struct sbuf *s)
{
    static struct rdcu_info in;
    static struct rdcu_hc h[RDCU_HC_MAX];
    static struct rdcu_biosmap m;
    static struct rdcu_input ip;
    unsigned long len;
    int r, n, note;
    sb_printf(s, "The driver and its controllers\r\n\r\n");
    r = tv.pb ? tv.call(RDCU_FN_INFO, 0, 0, 0, &len) : RDCU_E_NOCORE;
    if (r != RDCU_E_OK) {
        sb_printf(s, "The driver refused its status (error %d).\r\n", r);
        return;
    }
    len = MIN(MIN(len, (unsigned long)tv.datalen), (unsigned long)sizeof(in));
    memset(&in, 0, sizeof(in));
    memcpy(&in, tv.data, (unsigned)len);
    win_info(s, &in, (unsigned)len);
    if (!tv.away) tv_tree_said(s);
    if (tv.away) {
        if (tv.pb[RDCU_PB_STATE] == RDCU_ST_ASIDE)
            sb_printf(s, "\r\nThe driver stands aside under a memory manager started after it.\r\n");
        else
            sb_printf(s, "\r\nWindows has the USB controllers in 386 enhanced mode; the tree is shown in real and standard mode.\r\n");
    }
    /* each view's refusal said; in 386 enhanced mode the controllers' is the one expected */
    if ((r = tv.call(RDCU_FN_HCS, 0, 0, 0, &len)) == RDCU_E_OK) {
        n = win_count(len, tv.datalen, sizeof(struct rdcu_hc), RDCU_HC_MAX, &note);
        memcpy(h, tv.data, n * sizeof(struct rdcu_hc));
        sb_printf(s, "\r\n");
        win_hcs(s, h, n);
        if (note & CNT_PASTBUF) sb_printf(s, "(controllers: the answer's length is past the buffer; read up to it)\r\n");
        if (note & CNT_PASTMAX) sb_printf(s, "(controllers: more than this program shows; the first %d shown)\r\n", RDCU_HC_MAX);
        if (note & CNT_PART) sb_printf(s, "(controllers: the answer ends inside an entry; read up to the last whole one)\r\n");
    } else if (!tv.away) {
        sb_printf(s, "\r\nThe driver refused its controllers (error %d).\r\n", r);
    }
    if (tv.away) return;
    if ((r = tv.call(RDCU_FN_BIOSMAP, 0, 0, 0, &len)) == RDCU_E_OK) {
        len = MIN(MIN(len, (unsigned long)tv.datalen), (unsigned long)sizeof(m));
        memset(&m, 0, sizeof(m));
        memcpy(&m, tv.data, (unsigned)len);
        sb_printf(s, "\r\n");
        win_biosmap(s, &m, (unsigned)len,
                    tv.pb[RDCU_PB_VERSION] | (unsigned)tv.pb[RDCU_PB_VERSION + 1] << 8);
    } else {
        sb_printf(s, "\r\nThe driver refused its BIOS disks (error %d).\r\n", r);
    }
    if ((r = tv.call(RDCU_FN_INPUT, 0, 0, 0, &len)) == RDCU_E_OK) {
        len = MIN(MIN(len, (unsigned long)tv.datalen), (unsigned long)sizeof(ip));
        memset(&ip, 0, sizeof(ip));
        memcpy(&ip, tv.data, (unsigned)len);
        sb_printf(s, "\r\n");
        win_input(s, &ip, (unsigned)len);
    } else {
        sb_printf(s, "\r\nThe driver refused its input devices (error %d).\r\n", r);
    }
    /* the Thunderbolt and USB4 view (design record 0034, section 7.1; question 957), as
       RDCUTRDO /B gives it; nothing where no host interface is served or the driver has
       no view (RDCU_E_BADFN before interface 0.7) */
    if ((r = tv.call(RDCU_FN_TBTREE, 0, 0, 0, &len)) == RDCU_E_OK) {
        n = win_count(len, tv.datalen, sizeof(struct rdcu_tbnode), (int)(tv.datalen / sizeof(struct rdcu_tbnode)), &note);
        sb_printf(s, "\r\n");
        win_tbt(s, (const struct rdcu_tbnode *)tv.data, n, 1);
        if (note & (CNT_PASTBUF | CNT_PART)) sb_printf(s, "(Thunderbolt and USB4: the answer's length is not whole entries; read up to the last whole one)\r\n");
    } else if (r != RDCU_E_NODEV && r != RDCU_E_BADFN) {
        sb_printf(s, "\r\nThe driver refused its Thunderbolt and USB4 view (error %d).\r\n", r);
    }
}

int tv_has_setopt(void)
{
    /* the enhanced mode driver takes no option (record 0010, section 24.1) */
    return !tv.enhanced && tv.pb && (((unsigned)tv.pb[RDCU_PB_VERSION + 1] << 8) | tv.pb[RDCU_PB_VERSION]) >= 0x0004;
}

void tv_details(struct sbuf *s, int i)
{
    const struct rdcu_usbnode TL_FAR *n;
    if (i < 0 || i >= nvis) return;
    if (vis[i] == V_DRIVER) {
        tv_show_driver(s);
    } else if (vis[i] == V_DISKS) {
        tv_show_disks(s);
    } else if (vis[i] >= 0 && vis[i] < nnodes) {
        n = &nodes[vis[i]];
        if (n->type == RDCU_UN_HC) tl_detail_hc(s, n);
        else if (n->type == RDCU_UN_PORT) tl_detail_port(s, n);
        else tv_detail_dev(s, n);
    }
}

int tv_log(char *out, unsigned size, unsigned *len)
{
    unsigned long l;
    int r = tv.call(RDCU_FN_LOG, 0, 0, 0, &l);
    if (r != RDCU_E_OK) {
        struct sbuf s;
        sb_init(&s, out, size);
        sb_printf(&s, "The driver refused its log (error %d).", r);
        *len = (unsigned)strlen(out);
        return r;
    }
    *len = tl_log(out, size, tv.data, MIN(l, (unsigned long)tv.datalen));
    return RDCU_E_OK;
}

/* ---- safe removal ---- */

static int eject_call(unsigned dev)
{
    unsigned long why = 0;
    int rc = tv.call(RDCU_FN_USBEJECT, dev, 0, 0, &why);
    if (rc == RDCU_E_DENIED && why <= RDCU_EJECT_FULL) rc |= (int)why * TL_EJ_WHY;
    return rc;
}

/* safe removal as RDCUTRDO /E makes it (record 0024, E6; record 0012, section 6) */
int tv_eject(unsigned dev, char *msg, unsigned size)
{
    static struct rdcu_biosmap m;
    int rc, g, i, was = 0;
    unsigned long len;
    unsigned bmlen = 0;
    rc = tv.pb ? tv_load_disks(NULL) : RDCU_E_NOCORE;
    if (rc != RDCU_E_OK) {
        struct sbuf s;
        sb_init(&s, msg, size);
        sb_printf(&s, "The device cannot be found: the driver refused its disks or its units (error %d).", rc);
        return -1;
    }
    rc = tv.call(RDCU_FN_BIOSMAP, 0, 0, 0, &len);
    if (rc == RDCU_E_OK) {
        bmlen = (unsigned)MIN(MIN(len, (unsigned long)tv.datalen), (unsigned long)sizeof(m));
        memset(&m, 0, sizeof(m));
        memcpy(&m, tv.data, bmlen);
    }
    g = win_guard(tl_boot_drive(tv.intr), tv_dk, tv_ndk, rc == RDCU_E_OK ? &m : NULL, bmlen,
                  tv.pb[RDCU_PB_VERSION] | (unsigned)tv.pb[RDCU_PB_VERSION + 1] << 8, dev);
    if (g != GUARD_PASS) {
        rc = TL_EJ_GUARD | g;
    } else {
        /* DOS's disk reset, then SMARTDRV's commit, then the stop only where both were made */
        rc = tl_eject_seq(tv.intr, eject_call, dev);
        if (!(rc & TL_EJ_NOFLUSH))
            for (i = 0; i < tv_ndk; i++) if (tv_dk[i].usbdev == dev) was = 1;
    }
    return tl_eject_text(msg, size, rc, dev, was);
}

/* ---- report ---- */

const char *tv_report(FILE *f, char *text, unsigned size)
{
    int i;
    unsigned len;
    struct sbuf s;
    fprintf(f, "RDC USB report\r\n==============\r\n\r\n");
    sb_init(&s, text, size);
    tv_show_driver(&s);
    tl_put_text(f, text);
    fputs("\r\n", f);
    for (i = 0; i < nnodes; i++) {
        char line[200];
        sb_init(&s, line, sizeof(line));
        win_node_line(&s, &nodes[i]);
        fprintf(f, "%s\r\n", line);
    }
    if (!tv.away) {
        sb_init(&s, text, size);
        tv_show_disks(&s);
        fputs("\r\n", f);
        tl_put_text(f, text);
    }
    for (i = 0; i < nnodes; i++) {
        if (nodes[i].type == RDCU_UN_PORT) continue;
        sb_init(&s, text, size);
        sb_printf(&s, "\r\n----------------------------------------\r\n");
        if (nodes[i].type == RDCU_UN_HC) tl_detail_hc(&s, &nodes[i]);
        else tv_detail_dev(&s, &nodes[i]);
        tl_put_text(f, text);
    }
    fprintf(f, "\r\n\r\nEvent log\r\n---------\r\n");
    tv_log(text, size, &len);
    tl_put_text(f, text);
    return tl_report_end(f);            /* a write that failed, then the close */
}

/* ---- the Windows 1 and 2 controls (record 0043, sections 3 and 7) ---- */

#define SPEED_DEFAULT 100

int tv_speed_open(struct tv_speed *speed)
{
    unsigned long value = SPEED_DEFAULT;
    if (!tv_has_setopt() ||
        tv.call(RDCU_FN_SETOPT, RDCU_OPT_SPEED, RDCU_OPT_ASK, 0, &value) != RDCU_E_OK)
        return 0;
    speed->opening = speed->current =
        value >= RDCU_OPT_SPEEDMIN && value <= RDCU_OPT_SPEEDMAX ? (int)value : SPEED_DEFAULT;
    return 1;
}

static int speed_write(struct tv_speed *speed, int pct)
{
    unsigned long value = 0;
    if (tv.call(RDCU_FN_SETOPT, RDCU_OPT_SPEED, (unsigned long)pct, 0, &value) != RDCU_E_OK)
        return 0;
    speed->current = value >= RDCU_OPT_SPEEDMIN && value <= RDCU_OPT_SPEEDMAX ? (int)value : pct;
    return 1;
}

int tv_speed_scroll(struct tv_speed *speed, int pct)
{
    if (pct < RDCU_OPT_SPEEDMIN) pct = RDCU_OPT_SPEEDMIN;
    if (pct > RDCU_OPT_SPEEDMAX) pct = RDCU_OPT_SPEEDMAX;
    if (pct == speed->current) return 0;
    return speed_write(speed, pct) ? 1 : -1;
}

int tv_speed_default(struct tv_speed *speed)
{
    return speed_write(speed, SPEED_DEFAULT);
}

int tv_speed_close(struct tv_speed *speed, int accept)
{
    /* No helper reapplies a saved speed at Windows 1 or 2 startup. */
    return speed_write(speed, accept ? speed->current : speed->opening);
}

int tv_auto_available(void)
{
    return tv.have_usb && !tv.away;
}

int tv_auto_set(int active, int checked, int (*start)(unsigned ms), void (*stop)(void))
{
    if (checked && tv_auto_available())
        return active || start(2000);
    if (active) stop();
    return 0;
}

int tv_auto_tick(int active, int confirming, void (*before_fetch)(void))
{
    /* The confirmation names a device from the current list. */
    if (!active || confirming) return 0;
    before_fetch();
    return tv_fetch();
}
