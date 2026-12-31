/*
 * rdcufmt.c - the DOS tool's text of the interface's answers (design record 0012,
 * sections 4 to 6), shared with the host test; 16-bit in RDCUTRDO.EXE, 32-bit on the
 * build host. From WINUSB 1.2's src/tools/winfmt.c and the drive letters of its
 * src/tools/wininfo.c (commit 931b07f), their lines placed by
 * scripts/arrival/dos-ranges.json; the views of the controllers, the input devices
 * and the BIOS disks, the reading of an answer's count and the guard of a safe
 * removal written new. The Thunderbolt and USB4 view from WINUSB's
 * src/tools/wininfo.c, its lines placed by the map (design record 0034, section 7.1).
 */
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "rdcufmt.h"

void sb_init(struct sbuf *s, char *buf, unsigned size)
{
    s->p = buf;
    s->left = size;
    s->len = 0;
    s->sink = NULL;
    if (size) buf[0] = 0;
}

void sb_printf(struct sbuf *s, const char *fmt, ...)
{
    char tmp[256];
    va_list ap;
    unsigned n;
    va_start(ap, fmt);
    vsprintf(tmp, fmt, ap);
    va_end(ap);
    n = (unsigned)strlen(tmp);
    if (s->sink) {
        s->sink(NULL, tmp, n);
        return;
    }
    if (s->left <= 1) return;
    if (n >= s->left) n = s->left - 1;
    memcpy(s->p, tmp, n);
    s->p += n;
    *s->p = 0;
    s->left -= n;
    s->len += n;
}

const char *win_speed(unsigned char s)
{
    static const char *n[] = { "Low (1.5 Mbit/s)", "Full (12 Mbit/s)", "High (480 Mbit/s)",
                               "Super (5 Gbit/s)", "Super+ (10 Gbit/s)" };
    return s <= 4 ? n[s] : "unknown";
}

const char *win_hctype(unsigned char t)
{
    switch (t) {
    case 1: return "UHCI";
    case 2: return "OHCI";
    case 3: return "EHCI";
    case 4: return "xHCI";
    }
    return "?";
}

const char *win_driver(unsigned char d)
{
    switch (d) {
    case RDCU_UD_HUB: return "Hub";
    case RDCU_UD_KBD: return "Keyboard";
    case RDCU_UD_MOUSE: return "Mouse";
    case RDCU_UD_BOT: return "Mass storage (BOT)";
    case RDCU_UD_UAS: return "Mass storage (UAS)";
    case RDCU_UD_HIDOTHER: return "HID";
    case RDCU_UD_AUDIO: return "Audio";
    case RDCU_UD_MIDI: return "MIDI";
    case RDCU_UD_TABLET: return "Tablet / touch";
    case RDCU_UD_VIDEO: return "Camera";
    }
    return "no driver";
}

const char *win_class(unsigned char cls, unsigned char sub, unsigned char proto)
{
    switch (cls) {
    case 0x00: return "(per interface)";
    case 0x01: return "Audio";
    case 0x02: return "Communications";
    case 0x03:
        if (sub == 1 && proto == 1) return "HID boot keyboard";
        if (sub == 1 && proto == 2) return "HID boot mouse";
        return "HID";
    case 0x05: return "Physical";
    case 0x06: return "Image";
    case 0x07: return "Printer";
    case 0x08:
        if (proto == 0x62) return "Mass storage, UAS";
        if (proto == 0x50) return "Mass storage, Bulk-Only";
        if (proto == 0x00 || proto == 0x01) return "Mass storage, CBI";
        return "Mass storage";
    case 0x09: return proto == 3 ? "Hub (SuperSpeed)" : proto == 2 ? "Hub (multi TT)" : proto == 1 ? "Hub (single TT)" : "Hub";
    case 0x0A: return "CDC data";
    case 0x0B: return "Smart card";
    case 0x0D: return "Content security";
    case 0x0E: return "Video";
    case 0x0F: return "Personal healthcare";
    case 0x10: return "Audio/Video";
    case 0x11: return "Billboard";
    case 0xDC: return "Diagnostic";
    case 0xE0: return "Wireless controller";
    case 0xEF: return "Miscellaneous";
    case 0xFE: return "Application specific";
    case 0xFF: return "Vendor specific";
    }
    return "unknown class";
}

const char *win_portstate(unsigned long st)
{
    switch ((unsigned)((st >> 24) & 0x7F)) {
    case 0: return (st & 1) ? "connected" : "empty";
    case 1: return "connecting";
    case 2: return "active";
    case 3: return "enumeration failed";
    case 4: return "routed to companion controller";
    case 5: return "safe to remove";
    }
    return "?";
}

static const char *short_speed(unsigned char s)
{
    static const char *n[] = { "LS", "FS", "HS", "SS", "SS+" };
    return s <= 4 ? n[s] : "?";
}

/* Not WINUSB's: a controller's interrupt line, or that it has none (0 is the timer's) */
static void irq_word(struct sbuf *s, unsigned irq)
{
    if (irq == 0 || irq > 15) sb_printf(s, "polled");
    else sb_printf(s, "IRQ %u", irq);
}

void win_node_line(struct sbuf *s, const struct rdcu_usbnode *n)
{
    int i;
    for (i = 0; i < n->depth; i++) sb_printf(s, "   ");
    if (n->type == RDCU_UN_HC) {
        sb_printf(s, "%s controller %04X:%04X at %02X:%02X.%u, ",
                  win_hctype(n->hctype), n->vid, n->pid, (unsigned)(n->pciloc >> 8),
                  (unsigned)((n->pciloc >> 3) & 0x1F), (unsigned)(n->pciloc & 7));
        irq_word(s, n->irq);
        if (n->nports) sb_printf(s, ", %u ports", n->nports);
        return;
    }
    if (n->type == RDCU_UN_PORT) {
        sb_printf(s, "Port %u: %s", n->port, win_portstate(n->portstatus));
        return;
    }
    sb_printf(s, "Port %u: [%s] %04X:%04X %s %s (%s)", n->port, win_driver(n->driver), n->vid, n->pid,
              n->manuf[0] ? n->manuf : "", n->product[0] ? n->product : "USB device", short_speed(n->speed));
    if (n->letters[0]) {
        sb_printf(s, " ->");
        for (i = 0; i < 8 && n->letters[i]; i++) sb_printf(s, " %c:", n->letters[i]);
    }
    if (n->portstatus & 0x00800000UL) sb_printf(s, " [safe to remove]");
}

void win_disks(struct sbuf *s, const struct rdcu_diskinfo *d, int n, int firstdrive)
{
    int i;
    /* a disk of this driver is a USB disk or an NVMe one behind a tunnel (DK_USB, DK_NVME,
       src/common/rdcublk.h): WINUSB's other kinds of WINDISK are not carried (D4) */
    static const char *kind[] = { "?", "?", "NVMe", "USB" };
    (void)firstdrive;
    sb_printf(s, "Disks managed by the driver\r\n");
    for (i = 0; i < n; i++, d++) {
        unsigned long mb;
        if (d->ssize >= 512) mb = (d->sectors_lo >> 11) * (d->ssize / 512) + (d->sectors_hi << 21) * (d->ssize / 512);
        else mb = 0;
        sb_printf(s, "  disk%u  %-4s  %-28s %7lu MB  %4lu-byte sectors%s%s\r\n", d->index,
                  kind[d->kind <= 3 ? d->kind : 0], d->model, mb, d->ssize,
                  d->shared ? "  (also BIOS disk)" : "", d->present ? "" : "  (no medium)");
        if (d->serial[0]) sb_printf(s, "         serial %s\r\n", d->serial);
        sb_printf(s, "         read %lu / written %lu sectors, %lu errors", d->reads, d->writes, d->errors);
        if (d->letters[0]) {
            int k;
            sb_printf(s, ", drives");
            for (k = 0; k < 10 && d->letters[k]; k++) sb_printf(s, " %c:", d->letters[k]);
        }
        sb_printf(s, "\r\n");
    }
}

/* ---- the status (record 0012, section 4, T6): struct rdcu_info read by its known part ---- */

const char *win_state(unsigned char st)
{
    switch (st) {
    case RDCU_ST_SERVING: return "serving";
    case RDCU_ST_WINDOWS: return "the USB controllers are with Windows";
    case RDCU_ST_ASIDE: return "standing aside under a memory manager started after it";
    case RDCU_ST_NOHC: return "no USB controller served";
    }
    return "state not known";
}

/* the switches rdcu_info gives (opts: WINUSB's OPT_ bits, own: this repository's),
   named as the driver reads them (src/dos/rdcudos.asm, optab; src/dos/rdcutest.h) */
static const struct { unsigned long bit; const char *name; } opt_names[] = {
    { 0x00000080UL, "/NOHID" }, { 0x00000100UL, "/NOMSC" }, { 0x00000400UL, "/NOKBC" },
    { 0x00040000UL, "/NOXHCI" }, { 0x00080000UL, "/NOEHCI" }, { 0x00100000UL, "/NOOHCI" },
    { 0x00200000UL, "/NOUHCI" }, { 0x00000200UL, "/COM1" }, { 0x00000010UL, "/V" },
    { 0x00000020UL, "/D" }, { 0x00010000UL, "/S" }
};

static void commit(struct sbuf *s, const char *what, const unsigned char *c)
{
    int i;
    sb_printf(s, "  %-22s", what);
    for (i = 0; i < 20; i++) sb_printf(s, "%02x", c[i]);
    sb_printf(s, "\r\n");
}

void win_info(struct sbuf *s, const struct rdcu_info *in, unsigned len)
{
    char build[33];
    unsigned i, any = 0;
    if (len < RDCU_INFO_BYTES01) {
        sb_printf(s, "The driver's status was answered short (%u bytes).\r\n", len);
        return;
    }
    memcpy(build, in->build, 32);
    build[32] = 0;
    sb_printf(s, "%s\r\n", build[0] ? build : "(no build string)");
    sb_printf(s, "  %-22s%u.%u\r\n", "Interface version", in->version >> 8, in->version & 0xFF);
    sb_printf(s, "  %-22s%lu.%lu\r\n", "Core contract", in->contract >> 16, in->contract & 0xFFFFUL);
    commit(s, "rdc-usb-core", in->core_commit);
    commit(s, "rdc-usb-class-drivers", in->class_commit);
    sb_printf(s, "  %-22s%s\r\n", "State", win_state(in->state));
    sb_printf(s, "  %-22s", "Switches");
    for (i = 0; i < sizeof(opt_names) / sizeof(opt_names[0]); i++)
        if (in->opts & opt_names[i].bit) {
            sb_printf(s, "%s%s", any ? " " : "", opt_names[i].name);
            any = 1;
        }
    if (in->own & 0x0001UL) {
        sb_printf(s, "%s/NORTCCHK", any ? " " : "");
        any = 1;
    }
    if (in->own & 0x0002UL) {
        sb_printf(s, "%s/MULTITT", any ? " " : "");
        any = 1;
    }
    sb_printf(s, "%s\r\n", any ? "" : "none");
    sb_printf(s, "  %-22s%u served, %u not running\r\n", "Controllers", in->hc_served, in->hc_left);
    sb_printf(s, "  %-22s%u, of them %u keyboard(s) and %u pointing device(s)\r\n", "USB devices",
              in->devices, in->keyboards, in->pointers);
    sb_printf(s, "  %-22s%u, drive letters %u from %c:", "Disks", in->disks, in->units, 'A' + in->first_drive);
    if (len >= RDCU_INFO_BYTES) sb_printf(s, ", CD drives %u", in->cd_drives);
    sb_printf(s, "\r\n");
    sb_printf(s, "  %-22s%lu KB free, up %lu s\r\n", "Memory pool", in->pool_free >> 10, in->uptime_ms / 1000);
}

/* ---- the controllers (record 0012, section 4, /H; record 0007, section 12) ---- */

const char *win_hcstate(unsigned char st)
{
    switch (st) {
    case RDCU_HC_SERVED: return "served";
    case RDCU_HC_SWITCH: return "left by a switch";
    case RDCU_HC_OTHER: return "left to another driver";
    case RDCU_HC_BIOS: return "left to the BIOS";
    case RDCU_HC_ABOVE4G: return "registers above 4 GB, not served";
    case RDCU_HC_FAILED: return "failed";
    case RDCU_HC_KEPTOFF: return "kept off";
    case RDCU_HC_NOTTAKEN: return "not taken";
    case RDCU_HC_STOPPED: return "stopped";
    }
    return "state not known";
}

/* which switch, or which driver, a controller is left by (interface 0.5;
   record 0008, section 10.9); NULL where the byte names none */
const char *win_hcwhy(unsigned char type, unsigned char why)
{
    static const char *const sw[4] = { "/NOUHCI", "/NOOHCI", "/NOEHCI", "/NOXHCI" };
    switch (why) {
    case RDCU_HCW_NOHC: return "/NOHC";
    case RDCU_HCW_NOTHC: return "not named by /HC";
    case RDCU_HCW_BADSW: return "/HC or /NOHC cannot be read";
    case RDCU_HCW_NOMSC: return "/NOMSC, the BIOS's USB disk";
    case RDCU_HCW_TYPESW: return type >= RDCU_HCT_UHCI && type <= RDCU_HCT_XHCI ? sw[type - 1] : NULL;
    }
    return NULL;
}

void win_hcs(struct sbuf *s, const struct rdcu_hc *h, int n)
{
    int i;
    sb_printf(s, "USB controllers on PCI\r\n");
    if (!n) sb_printf(s, "  none\r\n");
    for (i = 0; i < n; i++, h++) {
        sb_printf(s, "  %-4s %04X:%04X at %02X:%02X.%u, ", win_hctype(h->type), h->vid, h->did,
                  h->pciloc >> 8, (h->pciloc >> 3) & 0x1F, h->pciloc & 7);
        irq_word(s, h->irq);
        sb_printf(s, ", ");
        if (h->ports) sb_printf(s, "%u ports, ", h->ports);
        sb_printf(s, "%s", win_hcstate(h->state));
        if ((h->state == RDCU_HC_SWITCH || h->state == RDCU_HC_OTHER) && win_hcwhy(h->type, h->why))
            sb_printf(s, " (%s)", win_hcwhy(h->type, h->why));
        sb_printf(s, "\r\n");
        if (h->base_hi) sb_printf(s, "       registers %08lX%08lX", h->base_hi, h->base);
        else sb_printf(s, "       registers %08lX", h->base);
        if (h->ehci != 0xFF) sb_printf(s, ", companion of controller %u", h->ehci + 1);
        sb_printf(s, "\r\n");
    }
}

void win_biosmap(struct sbuf *s, const struct rdcu_biosmap *m, unsigned len, unsigned version)
{
    int k, any = 0, known;
    known = len >= RDCU_BM_BYTES && version >= 3 && (m->flags & RDCU_BM_KNOWN);
    sb_printf(s, "BIOS disks this driver serves\r\n");
    for (k = 0; k < 8; k++) {
        char sz[24];
        unsigned long mb;
        if (!m->disk[k]) continue;
        mb = (m->sectors[k] >> 11) + (m->sectorshi[k] << 21);
        sprintf(sz, "%lu MB", mb);
        sb_printf(s, "  %02Xh  disk%u, %s", 0x80 + k, m->disk[k] - 1, sz);
        if (known) {
            int d;
            sb_printf(s, ", DOS drives");
            if (!m->drives[k]) sb_printf(s, " none");
            for (d = 0; d < 26; d++)
                if (m->drives[k] & (1UL << d)) sb_printf(s, " %c:", 'A' + d);
        }
        sb_printf(s, "\r\n");
        any = 1;
    }
    if (!any) sb_printf(s, "  none\r\n");
    else if (!known) sb_printf(s, "  (the DOS drives mounted from them are not known)\r\n");
}

void win_input(struct sbuf *s, const struct rdcu_input *in, unsigned len)
{
    int i, n;
    if (len < RDCU_IN_DEV) {
        sb_printf(s, "The input devices were answered short (%u bytes).\r\n", len);
        return;
    }
    sb_printf(s, "USB input devices: %u keyboard(s), %u pointing device(s)\r\n", in->keyboards, in->pointers);
    n = in->ndev;
    if (n > RDCU_IN_MAXDEV) n = RDCU_IN_MAXDEV;
    if ((unsigned)(RDCU_IN_DEV + 4 * n) > len) n = (int)((len - RDCU_IN_DEV) / 4);
    for (i = 0; i < n; i++)
        sb_printf(s, "  [%3u] %s%s%s\r\n", in->dev[i].id, (in->dev[i].kinds & RDCU_IN_KBD) ? "keyboard " : "",
                  (in->dev[i].kinds & RDCU_IN_MOUSE) ? "mouse " : "", (in->dev[i].kinds & RDCU_IN_TABLET) ? "tablet " : "");
    sb_printf(s, "  Pointer speed:  %u percent\r\n", in->speed);
    sb_printf(s, "  Lock keys:      Scroll Lock %s, Num Lock %s, Caps Lock %s\r\n", (in->locks & 0x10) ? "on" : "off",
              (in->locks & 0x20) ? "on" : "off", (in->locks & 0x40) ? "on" : "off");
    sb_printf(s, "  Wheel:          %s\r\n", (in->flags & RDCU_INF_WHEEL) ? "taken by a program (INT 33h or the wheel helper)" :
              "sent as cursor keys");
    sb_printf(s, "  Pointer read by:%s%s%s%s\r\n", (in->flags & RDCU_INF_MBOX) ? " the INT 33h provider" : "",
              (in->flags & RDCU_INF_WINMBOX) ? " the Windows mouse driver" : "",
              (in->flags & RDCU_INF_AUXBIOS) ? " a DOS mouse driver (PS/2 packets)" : "",
              (in->flags & (RDCU_INF_MBOX | RDCU_INF_WINMBOX | RDCU_INF_AUXBIOS)) ? "" : " nothing yet");
    if (in->flags & RDCU_INF_NOHID) sb_printf(s, "  /NOHID given: USB keyboards and mice are not driven\r\n");
    if (in->flags & RDCU_INF_NOKBC) sb_printf(s, "  /NOKBC given: nothing is sent through the keyboard controller\r\n");
}

/* ---- an answer's count (record 0012, section 5): bounded by the bytes the call may
   have written, by the tool's array, and to whole elements ---- */

int win_count(unsigned long retlen, unsigned long buflen, unsigned sz, int max, int *note)
{
    unsigned long n;
    *note = 0;
    if (retlen > buflen) {
        *note |= CNT_PASTBUF;
        retlen = buflen;
    }
    if (!sz) return 0;
    if (retlen % sz) *note |= CNT_PART;
    n = retlen / sz;
    if (n > (unsigned long)max) {
        *note |= CNT_PASTMAX;
        n = (unsigned long)max;
    }
    return (int)n;
}

void win_note(struct sbuf *s, const char *what, int note)
{
    if (note & CNT_PASTBUF) sb_printf(s, "(%s: the answer's length is past the buffer; read up to it)\r\n", what);
    if (note & CNT_PASTMAX) sb_printf(s, "(%s: more than this tool shows; the first %d shown)\r\n", what,
                                      what[0] == 'd' ? TOOL_MAXDISKS : TOOL_MAXUNITS);
    if (note & CNT_PART) sb_printf(s, "(%s: the answer ends inside an entry; read up to the last whole one)\r\n", what);
}

/* ---- the guard of a safe removal (record 0012, section 6, question 190) ---- */

int win_disk_of_letter(const struct rdcu_diskinfo *dk, int ndk, int letter)
{
    int i, k;
    for (i = 0; i < ndk; i++)
        for (k = 0; k < 10 && dk[i].letters[k]; k++)
            if ((dk[i].letters[k] & 0xDF) == 'A' + letter) return i;
    return -1;
}

/* 1 where one of this driver's disks of index idx (RDCU_FN_DISKS' index) belongs to dev */
static int disk_is_dev(const struct rdcu_diskinfo *dk, int ndk, unsigned idx, unsigned dev)
{
    int i;
    for (i = 0; i < ndk; i++)
        if (dk[i].index == idx && dk[i].usbdev == dev) return 1;
    return 0;
}

int win_guard(int boot, const struct rdcu_diskinfo *dk, int ndk, const struct rdcu_biosmap *bm,
              unsigned bmlen, unsigned version, unsigned dev)
{
    int i, k;
    if (boot < 0 || boot > 25) return GUARD_NOBOOT;
    /* the boot drive one of this driver's letters: only its device is refused */
    i = win_disk_of_letter(dk, ndk, boot);
    if (i >= 0) return dk[i].usbdev == dev ? GUARD_BOOT : GUARD_PASS;
    if (!bm || bmlen < 8) return GUARD_NOMAP;
    if (bmlen >= RDCU_BM_BYTES && version >= 3 && (bm->flags & RDCU_BM_KNOWN)) {
        /* the masks known: the BIOS disk DOS mounted the boot drive from */
        for (k = 0; k < 8; k++)
            if (bm->drives[k] & (1UL << boot))
                return bm->disk[k] && disk_is_dev(dk, ndk, bm->disk[k] - 1U, dev) ? GUARD_BOOT : GUARD_PASS;
        return GUARD_PASS;
    }
    /* the masks not known: any served BIOS disk may hold the boot drive */
    for (k = 0; k < 8; k++)
        if (bm->disk[k] && disk_is_dev(dk, ndk, bm->disk[k] - 1U, dev)) return GUARD_MAYBE;
    return GUARD_PASS;
}

const char *win_guard_text(int g)
{
    switch (g) {
    case GUARD_BOOT: return "it holds the drive DOS started from";
    case GUARD_NOBOOT: return "the drive DOS started from is not known (INT 21h 3305h failed)";
    case GUARD_NOMAP: return "the boot disk could not be told apart (RDCU_FN_BIOSMAP failed)";
    case GUARD_MAYBE: return "it is a BIOS disk, and DOS's drives on the BIOS disks are not known";
    }
    return "";
}

/* why the enhanced mode driver did not stop a device (record 0010, section 24.4) */
const char *win_eject_why(unsigned why)
{
    switch (why) {
    case RDCU_EJECT_FILES: return "a file is open on it. Close it, or the program that has it, and try again";
    case RDCU_EJECT_WINDOWS: return "it holds Windows or the swap file";
    case RDCU_EJECT_BUSY: return "DOS is busy, so it may still be written to. Try again";
    case RDCU_EJECT_UNKNOWN: return "whether a file is open on it cannot be told";
    case RDCU_EJECT_FULL: return "eight devices stopped earlier are still listed. Restart the computer and try again";
    }
    return "a BIOS disk the driver serves is on it";
}

/* ---- the drive letters: WINUSB's show_units, from RDCU_FN_UNITS' answer in place of
   its control block (record 0012, T3) ---- */

void win_units(struct sbuf *s, const struct rdcu_unit *units, int n, int firstdrive)
{
    int i;
    sb_printf(s, "Drive letters (first %c:)\r\n", 'A' + firstdrive);
    for (i = 0; i < n; i++) {
        const struct rdcu_unit *u = &units[i];
        char lbl[12];
        memcpy(lbl, u->label, 11);
        lbl[11] = 0;
        sb_printf(s, "  %c:  %-6s ", 'A' + firstdrive + i, u->type == RDCU_UT_FIXED ? "fixed" : "slot");
        if (u->state & RDCU_US_PRESENT) {
            /* in three parts: the program is held to 64 KB */
            sb_printf(s, "disk%u part %u  ", u->disk, u->part);
            sb_printf(s, u->lba_hi ? "beyond 2 TB" : "start %lu", u->lba);     /* design record 0063 */
            sb_printf(s, "  %lu MB  type %02X  \"%s\"%s\r\n",
                   u->sectors >> 11, u->ptype, lbl, (u->state & RDCU_US_WPROT) ? " read-only" : "");
        } else
            sb_printf(s, "empty\r\n");
    }
}

static const char *lane_name(unsigned st)
{
    switch (st) {
    case 0: return "disabled";
    case 1: return "training";
    case 2: return "up";
    case 3: return "up, CL0s transmitting";
    case 4: return "up, CL0s receiving";
    case 5: return "CL1";
    case 6: return "CL2";
    case 7: return "unplugged";
    default: return "?";
    }
}

static const char *slevel_name(unsigned long sl)
{
    switch (sl) {
    case 0: return "none";
    case 1: return "user authorization";
    case 2: return "secure connect";
    case 3: return "DisplayPort only";
    case 4: return "USB only";
    case 5: return "no PCIe";
    default: return "?";
    }
}

/* a field of a node in words: "?" where it is all ones, the interface's mark of a
   value not known (design record 0034, section 7.1) */
static const char *tn_u(char *b, unsigned long v, unsigned long none)
{
    if (v == none) return "?";
    sprintf(b, "%lu", v);
    return b;
}

static const char *tn_x(char *b, unsigned long v, unsigned long none)
{
    if (v == none) return "?";
    sprintf(b, "%lx", v);
    return b;
}

static const char *tn_route(char *b, const struct rdcu_tbnode *d)
{
    if (d->route_lo == RDCU_TN_NONE32 && d->route_hi == RDCU_TN_NONE32) return "?";
    sprintf(b, "%08lx%08lx", d->route_hi, d->route_lo);
    return b;
}

/* a depth's indent, none where the depth is not known */
static int tn_ind(unsigned char depth)
{
    return depth == RDCU_TN_NONE8 ? 0 : (depth > 15 ? 15 : depth) * 2;
}

static const char *tn_view(unsigned char v)
{
    switch (v) {
    case RDCU_TV_BUSY: return "its connection manager is busy; ask again";
    case RDCU_TV_NOTBUILT: return "not in this driver";
    case RDCU_TV_NOHANDLE: return "no connection manager runs";
    case RDCU_TV_SHORT: return "cut short";
    case RDCU_TV_NOROOM: return "no memory for it";
    case RDCU_TV_BADVIEW: return "not readable";
    }
    return "?";
}

/* Thunderbolt / USB4 host, routers, adapters and tunnels (WINUSB) */
void win_tbt(struct sbuf *s, const struct rdcu_tbnode *nd, int n, int verbose)
{
    int i;
    char a[12], b[12], c[20];
    sb_printf(s, "Thunderbolt / USB4\r\n");
    for (i = 0; i < n; i++) {
        struct rdcu_tbnode d;
        memcpy(&d, &nd[i], sizeof(d));
        d.name[sizeof(d.name) - 1] = 0;
        switch (d.type) {
        case RDCU_TN_HOST:
            sb_printf(s, "  %s, %04x:%04x at %02lx:%02lx.%lu, host interface version %s%s\r\n", d.name, d.vendor, d.device,
                      (d.route_lo >> 8) & 0xFF, (d.route_lo >> 3) & 0x1F, d.route_lo & 7, tn_x(a, d.bw_up, RDCU_TN_NONE32),
                      (d.flags & RDCU_TNF_ACTIVE) ? "" : " (not active)");
            if (((d.flags & RDCU_TNF_MODEMASK) >> RDCU_TNF_MODESHIFT) == RDCU_TM_SOFTWARE) sb_printf(s, "  the driver's connection manager\r\n");
            if (((d.flags & RDCU_TNF_MODEMASK) >> RDCU_TNF_MODESHIFT) == RDCU_TM_FIRMWARE)
                sb_printf(s, "  the firmware's connection manager, security level %s (%s)\r\n", tn_u(a, d.bw_down, RDCU_TN_NONE32),
                          slevel_name(d.bw_down));
            if (d.tunnel != RDCU_TV_WHOLE) sb_printf(s, "  (its view: %s)\r\n", tn_view(d.tunnel));
            break;
        case RDCU_TN_ROUTER:
            sb_printf(s, "  %*s%s route %s: %s, %s adapters%s\r\n", tn_ind(d.depth), "", d.name[0] ? d.name : "router",
                      tn_route(c, &d), (d.flags & RDCU_TNF_USB4) ? "USB4" : (d.flags & RDCU_TNF_TBT) ? "Thunderbolt" : "?",
                      tn_u(a, d.nhops, RDCU_TN_NONE8), (d.flags & RDCU_TNF_ACTIVE) || d.depth == 0 ? "" : ", not configured");
            break;
        case RDCU_TN_ADAPTER:
            if (!verbose && d.tunnel == RDCU_TT_LANE && d.src != RDCU_LS_CL0) break;     /* idle lanes only with /B */
            sb_printf(s, "  %*s  adapter %2s: %-9s", tn_ind(d.depth), "", tn_u(a, d.port, RDCU_TN_NONE8), d.name);
            if (d.tunnel == RDCU_TT_LANE) {
                sb_printf(s, " %s", lane_name(d.src));
                if (d.dst && d.dst != RDCU_TN_NONE8) sb_printf(s, ", router #%u", d.dst);
            } else if (d.flags & RDCU_TNF_ACTIVE) {
                sb_printf(s, " in use");
            }
            if (d.flags & RDCU_TNF_USB4) sb_printf(s, " (USB4)");
            sb_printf(s, "\r\n");
            break;
        case RDCU_TN_TUNNEL:
            sb_printf(s, "  %s to route %s: adapter %s of the %s -> adapter %s%s", d.name, tn_route(c, &d),
                      tn_u(a, d.src, RDCU_TN_NONE8), d.port == RDCU_TN_NONE8 ? "?" : d.port ? "parent router" : "host",
                      tn_u(b, d.dst, RDCU_TN_NONE8), (d.flags & RDCU_TNF_FIRMWARE) ? " (set up by the firmware)" : "");
            if (d.tunnel == RDCU_TT_USB3 && d.bw_down && d.bw_down != RDCU_TN_NONE32)
                sb_printf(s, ", %s/%lu Mb/s", tn_u(a, d.bw_up, RDCU_TN_NONE32), d.bw_down);
            sb_printf(s, "\r\n");
            break;
        case RDCU_TN_ICMDEV:
            sb_printf(s, "  device %s: link %s depth %s route %s%s%s\r\n", d.name, tn_u(a, d.port, RDCU_TN_NONE8),
                      tn_u(b, d.depth, RDCU_TN_NONE8), tn_route(c, &d), (d.flags & RDCU_TNF_APPROVED) ? ", approved" : ", NOT approved",
                      (d.flags & RDCU_TNF_FIRMWARE) ? ", boot" : "");
            break;
        }
    }
}
