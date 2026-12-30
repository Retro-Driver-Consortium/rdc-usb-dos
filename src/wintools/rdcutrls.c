/*
 * rdcutrls.c - the USB Tree's list and its texts, with no Windows call in them (design
 * record 0024, section 2), shared by RDCUTR16.EXE and its host test. From WINUSB 1.2's
 * src/win/usbtree.c (commit 931b07f), its lines placed by scripts/arrival/dos-ranges.json,
 * with record 0024's edits; the report's columns as WINUSB 1.4-pre's put_text has them
 * (E8); the list's filling, the change check, the descriptors and safe removal's words
 * written new.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdcutrls.h"

struct rdcu_usbnode TL_FAR nodes[MAXNODES];
int nnodes;
int vis[MAXVIS];
unsigned vlines[MAXVIS];
int nvis;
/* the change check's copy, taken by tl_alloc on its first use, so that the program's
   file does not carry it as a segment of zeros (record 0024, section 2 and E12) */
static struct rdcu_usbnode TL_FAR *last;
static int nlast = -1;

/* ---- tree list ---- */

void node_label(char *out, unsigned size, const struct rdcu_usbnode TL_FAR *n)
{
    struct sbuf s;
    int i;
    sb_init(&s, out, size);
    if (n->type == RDCU_UN_HC) {
        sb_printf(&s, "%s controller %02X:%02X.%u", win_hctype(n->hctype), (unsigned)(n->pciloc >> 8),
                  (unsigned)((n->pciloc >> 3) & 0x1F), (unsigned)(n->pciloc & 7));
        return;
    }
    if (n->type == RDCU_UN_PORT) {
        sb_printf(&s, "Port %u: %s", n->port, win_portstate(n->portstatus));
        return;
    }
    if (n->product[0]) sb_printf(&s, "%u: %.40s", n->port, n->product);
    else if (n->driver) sb_printf(&s, "%u: USB %s", n->port, win_driver(n->driver));
    else sb_printf(&s, "%u: %s device", n->port, win_class(n->cls, n->sub, n->proto));
    if (n->letters[0]) {
        sb_printf(&s, " (");
        for (i = 0; i < 8 && n->letters[i]; i++) sb_printf(&s, "%s%c:", i ? " " : "", n->letters[i]);
        sb_printf(&s, ")");
    }
    if (n->portstatus & RDCU_PS_SAFE) sb_printf(&s, " - safe to remove");
}

unsigned long node_color(const struct rdcu_usbnode TL_FAR *n)
{
    if (n->type == RDCU_UN_HC) return RGB(0, 0, 128);
    if (n->type == RDCU_UN_PORT) return RGB(128, 0, 0);
    switch (n->driver) {
    case RDCU_UD_HUB: return RGB(128, 128, 128);
    case RDCU_UD_BOT: case RDCU_UD_UAS: return RGB(0, 128, 0);
    case RDCU_UD_KBD: case RDCU_UD_MOUSE: case RDCU_UD_TABLET: case RDCU_UD_HIDOTHER: return RGB(128, 0, 128);
    case RDCU_UD_AUDIO: case RDCU_UD_MIDI: return RGB(0, 128, 128);
    }
    return RGB(255, 255, 255);
}

int vis_depth(int i)
{
    return vis[i] < 0 ? 0 : nodes[vis[i]].depth;
}

/* an entry's key, which a refresh finds it by again: a port by its parent and its number,
   since the driver numbers ports by their place in the answer (record 0024, E5) */
unsigned long vis_key(int i)
{
    const struct rdcu_usbnode TL_FAR *n;
    if (i < 0 || i >= nvis) return 0;
    if (vis[i] == V_DRIVER) return 0xFFFE;
    if (vis[i] == V_DISKS) return 0xFFFF;
    n = &nodes[vis[i]];
    if (n->type == RDCU_UN_PORT) return 0x1000000UL | ((unsigned long)n->parent << 8) | n->port;
    return n->type == RDCU_UN_HC ? 0x4000 | n->id : n->id;
}

/* empty ports in a normal state are not listed */
int listed(const struct rdcu_usbnode TL_FAR *n)
{
    if (n->type != RDCU_UN_PORT) return 1;
    return (n->portstatus & 1) || ((n->portstatus >> 24) & 0x7F) != 0;
}

void build_lines(void)
{
    int i, j, l;
    for (i = 0; i < nvis; i++) {
        int d = vis_depth(i);
        vlines[i] = 0;
        for (l = 0; l < d && l < 16; l++) {
            for (j = i + 1; j < nvis; j++) {
                int dj = vis_depth(j);
                if (dj <= l) break;
                if (dj == l + 1) {
                    vlines[i] |= 1U << l;
                    break;
                }
            }
        }
    }
}

void tl_fill(int disks, int away)
{
    int i;
    nvis = 0;
    vis[nvis++] = V_DRIVER;
    if (!away) {
        if (disks) vis[nvis++] = V_DISKS;
        for (i = 0; i < nnodes && nvis < MAXVIS; i++)
            if (listed(&nodes[i])) vis[nvis++] = i;
    }
    build_lines();
}

/* the whole answer compared, where WINUSB summed some of its fields (record 0024, U1) */
int tl_changed(void)
{
    int i, same = nlast == nnodes;
    if (!last) last = (struct rdcu_usbnode TL_FAR *)tl_alloc(MAXNODES * sizeof(struct rdcu_usbnode));
    if (!last) return 1;        /* no copy: every refresh redraws */
    for (i = 0; same && i < nnodes; i++)
        if (memcmp(&last[i], &nodes[i], sizeof(nodes[i]))) same = 0;
    for (i = 0; i < nnodes; i++) last[i] = nodes[i];
    nlast = nnodes;
    return !same;
}

void tl_forget(void)
{
    nlast = -1;
}

/* ---- details ---- */

void tl_detail_hc(struct sbuf *s, const struct rdcu_usbnode TL_FAR *n)
{
    sb_printf(s, "%s host controller\r\n\r\n", win_hctype(n->hctype));
    if (n->product[0]) sb_printf(s, "Name:\t%.40s\r\n", n->product);
    sb_printf(s, "PCI ID:\t%04X:%04X\r\n", n->vid, n->pid);
    sb_printf(s, "PCI location:\tbus %u, device %u, function %u\r\n", (unsigned)(n->pciloc >> 8),
              (unsigned)((n->pciloc >> 3) & 0x1F), (unsigned)(n->pciloc & 7));
    sb_printf(s, "Registers:\t%08lX\r\n", n->mmio & ~0xFUL);
    /* the line as configuration space gives it; the driver keeps no count of interrupts
       (record 0007, section 12), so none is shown; a line of 0, above 15 or FFh is none
       (record 0012, T10) */
    if (n->irq == 0 || n->irq > 15) sb_printf(s, "Interrupt line:\tnone (polled)\r\n");
    else sb_printf(s, "Interrupt line:\tIRQ %u\r\n", n->irq);
    if (n->nports) sb_printf(s, "Root ports:\t%u\r\n", n->nports);
}

void tl_detail_port(struct sbuf *s, const struct rdcu_usbnode TL_FAR *n)
{
    sb_printf(s, "Port %u\r\n\r\nState:\t%s\r\n", n->port, win_portstate(n->portstatus));
    sb_printf(s, "Status:\t%s%s%s%s%s\r\n", (n->portstatus & 1) ? "connected " : "",
              (n->portstatus & 2) ? "enabled " : "", (n->portstatus & 8) ? "powered " : "",
              (n->portstatus & 0x10) ? "OVERCURRENT " : "", (n->portstatus & 0x80) ? "companion " : "");
}

void tl_detail_dev(struct sbuf *s, const struct rdcu_usbnode TL_FAR *n)
{
    int i;
    sb_printf(s, "%.32s%s%.40s\r\n\r\n", n->manuf, n->manuf[0] ? " " : "", n->product[0] ? n->product : "USB device");
    sb_printf(s, "Vendor ID:\t%04X\r\n", n->vid);
    sb_printf(s, "Product ID:\t%04X\r\n", n->pid);
    sb_printf(s, "Revision:\t%X.%02X\r\n", n->bcd >> 8, n->bcd & 0xFF);
    if (n->serial[0]) sb_printf(s, "Serial number:\t%.24s\r\n", n->serial);
    sb_printf(s, "USB version:\t%X.%02X\r\n", n->bcdusb >> 8, n->bcdusb & 0xFF);
    sb_printf(s, "Speed:\t%s\r\n", win_speed(n->speed));
    sb_printf(s, "Class:\t%02X/%02X/%02X %s\r\n", n->cls, n->sub, n->proto, win_class(n->cls, n->sub, n->proto));
    sb_printf(s, "Driver:\t%s\r\n", win_driver(n->driver));
    sb_printf(s, "Port:\t%u, tier %u\r\n", n->port, n->depth);
    if (n->addr) {                      /* 0: not given */
        sb_printf(s, "Address:\t%u", n->addr);
        if (n->slot) sb_printf(s, ", xHCI slot %u", n->slot);
        sb_printf(s, "\r\n");
    }
    sb_printf(s, "Power:\t%u mA, configuration %u\r\n", n->maxpower, n->config);
    sb_printf(s, "Interfaces:\t%u\r\n", n->iface_count);
    if (n->nports) sb_printf(s, "Hub ports:\t%u\r\n", n->nports);
    if (n->letters[0]) {
        sb_printf(s, "Drive letters:\t");
        for (i = 0; i < 8 && n->letters[i]; i++) sb_printf(s, "%c: ", n->letters[i]);
        sb_printf(s, "\r\n");
    }
    if (n->portstatus & RDCU_PS_SAFE) sb_printf(s, "State:\tsafe to remove\r\n");
}

int tl_ejectable(const struct rdcu_usbnode TL_FAR *n)
{
    return n->type == RDCU_UN_DEV && (n->driver == RDCU_UD_BOT || n->driver == RDCU_UD_UAS) &&
           !(n->portstatus & RDCU_PS_SAFE);
}

static unsigned w16(const unsigned char TL_FAR *p)
{
    return p[0] | ((unsigned)p[1] << 8);
}

/* the device descriptor, the configuration and the BOS, each after its 16-bit length,
   as RDCUTRDO /D reads them (record 0012, T10), into what is left of s */
void tl_descriptors(struct sbuf *s, const unsigned char TL_FAR *blob, unsigned long total)
{
    TR_TEXT t;
    unsigned long o, n;
    int k;
    if (s->left <= 1) return;
    tr_text_init(&t, s->p, s->left);
    for (o = 0, k = 0; k < 3; k++) {
        if (o + 2 > total) {
            tr_printf(&t, "(the answer ends at byte %lu)\n", o);
            break;
        }
        n = w16(blob + (unsigned)o);
        o += 2;
        if (n > total - o) {
            tr_printf(&t, "(%lu bytes said, %lu in the answer)\n", n, total - o);
            n = total - o;
        }
        tr_put(&t, "\n");
        if (k == 0) tr_dec_device(&t, blob + (unsigned)o, (size_t)n);
        else if (k == 1) tr_dec_config(&t, blob + (unsigned)o, (size_t)n);
        else if (n) tr_dec_bos(&t, blob + (unsigned)o, (size_t)n);
        else tr_put(&t, "No BOS descriptor read by the driver.\n");
        o += n;
    }
    tr_text_mark_cut(&t);
    if (t.Len >= s->left) t.Len = s->left - 1;
    s->p[t.Len] = 0;
    s->p += t.Len;
    s->left -= (unsigned)t.Len;
    s->len += (unsigned)t.Len;
}

unsigned tl_log(char *out, unsigned size, const unsigned char TL_FAR *d, unsigned long len)
{
    unsigned long i;
    unsigned o = 0;
    if (size < 8) {
        if (size) out[0] = 0;
        return 0;
    }
    /* the tail that fits, LF -> CRLF */
    i = len > size / 2 - 8 ? len - (size / 2 - 8) : 0;
    for (; i < len && o < size - 4; i++) {
        if (d[(unsigned)i] == '\r') continue;
        if (d[(unsigned)i] == '\n') out[o++] = '\r';
        out[o++] = d[(unsigned)i];
    }
    out[o] = 0;
    return o;
}

/* the text of the window into the report: "label:<tab>value" with the values in one column
   (a text file has tab stops every 8 characters, the window has its own) */
void tl_put_text(FILE *f, const char *t)
{
    int col = 0;
    for (; *t; t++) {
        if (*t == '\t') {
            do fputc(' ', f); while (++col < 18);
            continue;
        }
        fputc(*t, f);
        col = (*t == '\n' || *t == '\r') ? 0 : col + 1;
    }
}

int tl_flush_step(int reset_made, int commit_made)
{
    if (reset_made && commit_made) return 0;
    return TL_EJ_NOFLUSH | (reset_made ? 0 : 1) | (commit_made ? 0 : 2);
}

const char *tl_report_said(int write_failed, int close_failed)
{
    if (write_failed || close_failed)
        return "The report is incomplete: writing the file failed (the disk may be full).";
    return "Report saved.";
}

int tl_boot_drive(tl_intr_fn intr)
{
    unsigned dl = 0;
    if (!intr(0x21, 0x3305, 0, 0, &dl)) return -1;      /* not made: not known */
    dl &= 0xFF;
    return dl >= 1 && dl <= 26 ? (int)dl - 1 : -1;
}

int tl_eject_seq(tl_intr_fn intr, tl_eject_fn eject, unsigned dev)
{
    int reset = intr(0x21, 0x0D00, 0, 0, NULL);         /* DOS: disk reset, writes its buffers */
    int commit = intr(0x2F, 0x4A10, 0x0001, 0, NULL);   /* SMARTDRV: commit, after it (question 194) */
    int rc = tl_flush_step(reset, commit);
    return rc ? rc : eject(dev);
}

const char *tl_report_end(FILE *f)
{
    int w = ferror(f) != 0;
    return tl_report_said(w, fclose(f) != 0);
}

int tl_eject_text(char *out, unsigned size, int rc, unsigned dev, int was_disk)
{
    struct sbuf s;
    sb_init(&s, out, size);
    if (rc & TL_EJ_GUARD) {
        sb_printf(&s, "Device %u is not stopped: %s.", dev, win_guard_text(rc & 0xFF));
        return 0;
    }
    if (rc & TL_EJ_NOFLUSH) {
        sb_printf(&s, "Device %u is not stopped: %s could not be made, so what %s holds for it may not be written.",
                  dev, (rc & 1) ? ((rc & 2) ? "DOS's disk reset and the disk cache's commit" : "DOS's disk reset")
                                : "the disk cache's commit",
                  (rc & 1) ? ((rc & 2) ? "DOS or the cache" : "DOS") : "the cache");
        return 0;
    }
    if (rc >= TL_EJ_WHY) {
        sb_printf(&s, "Device %u is not stopped: %s.", dev, win_eject_why((unsigned)(rc / TL_EJ_WHY)));
        return 0;
    }
    switch (rc) {
    case RDCU_E_OK:
        sb_printf(&s, "Device %u can now be removed safely.", dev);
        return 1;
    case RDCU_E_NODEV:
        if (was_disk) sb_printf(&s, "Device %u went before it was stopped; data not yet on it may be lost.", dev);
        else sb_printf(&s, "No such device.");
        return 0;
    case RDCU_E_BADFN:
        sb_printf(&s, "Device %u is not a storage device.", dev);
        return 0;
    case RDCU_E_DENIED:
        sb_printf(&s, "Device %u is not stopped: a BIOS disk the driver serves is on it.", dev);
        return 0;
    case RDCU_E_IO:
        sb_printf(&s, "Flush failed; the device may still have unwritten data.\r\n\r\n"
                      "Do not remove it. Try Safe removal again.");
        return 0;
    case RDCU_E_AWAY:
        sb_printf(&s, "Windows has the USB controllers.");
        return 0;
    case RDCU_E_BUSY:
        sb_printf(&s, "The driver is busy; try again.");
        return 0;
    }
    sb_printf(&s, "The driver refused the call (error %d).", rc);
    return 0;
}
