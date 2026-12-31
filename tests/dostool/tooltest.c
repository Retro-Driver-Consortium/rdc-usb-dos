/* tooltest.c - the host test of the DOS tool's formatting (src/dostools/rdcufmt.c,
   rdcufs.c and rdcudesc.c; design record 0012, section 11) and of its call (rdcucall.c),
   with rdc-usb-windows' decoder vectors (trvec.c).

   Written new in rdc-usb-dos; test code, not a driver of this project.

   Built for the build host by Open Watcom 2's wcl386 (-bt=nt on Windows, -bt=linux on
   Linux), and as a 16-bit DOS program (TOOLTEST.EXE, wcc -ml) for the QEMU guest, where
   int is 16 bits as in the tool. Each group of cases writes its text and compares it
   byte for byte with the file of the same name in EXPDIR (tests/dostool/expected), so
   that the two builds are held to one text; the cases' own checks are counted beside.

   The groups: STATUS (struct rdcu_info in each state, short and of interface 0.1; the
   controllers in each state; the BIOS disks with the masks known, not known and of an
   older minor; the input devices), TREE (a controller of each type, each port state,
   devices at each speed, a hub chain seven deep, letters, safe to remove), DESC (a
   keyboard, a stick, a UAS drive with streams, a SuperSpeedPlus BOS, an interface
   association, malformed descriptors, the trailing bytes of record 0012's D2), BIG (a
   configuration of 4 KB and one of 32 KB streamed through a sink and compared with the
   same text built whole, and the visible cut mark without one), UNITS (RDCU_FN_UNITS'
   first drive and counts, the bounds of an answer's count, more than 24 disks), GUARD
   (the guard of a safe removal for each case of record 0012, section 6), PART
   (partition tables and file systems from disks built in memory) and CALL (the call of
   src/dostools/rdcucall.c against a driver that answers busy in AX alone, as
   src/dos/rdcucall.inc does: tried again, the status from AX; counted checks, no text) and
   TICKS (rdcucall.c's count of a wait on the BIOS's ticks across midnight and a count set
   back or forward by a program; counted checks, no text), and TBT (the Thunderbolt and
   USB4 view of RDCU_FN_TBTREE's nodes, design record 0034, section 7.1: each node kind,
   with /B and as the status's summary, a field not known printed as ?, each state of a
   host's view), and LOGX (RDCU_FN_LOGX's image, design record 0007, section 16: the
   DOS driver's text and counts, a shortened image, a kind the tool does not show, an
   empty text, a last line with no LF, each image whose header or section does not
   hold, the header alone, and the counts at their largest).

   Usage: tooltest EXPDIR [OUTDIR] [-w]; with OUTDIR each group's text is also written
   there; -w writes EXPDIR's files from this run (a new expected text, to be read before
   it is kept). Exit 0 when every check passes, 1 otherwise. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdcufmt.h"
#include "rdcufs.h"
#include "rdcudesc.h"
#include "rdcucall.h"
#include "rdculxf.h"
#include "tthar.h"

void trvec_run(void);

static struct fswork fswork;

static int checks, fails;
static const char *expdir, *outdir;
static int writing;

void tt_check(int cond, const char *what, const char *file, int line)
{
    checks++;
    if (!cond) {
        fails++;
        printf("FAIL %s:%d: %s\n", file, line, what);
    }
}

/* the group's text, CR LF line ends */
static char txt[12288];
static struct sbuf sb;

static void begin(void)
{
    sb_init(&sb, txt, sizeof(txt));
}

static void file_name(char *p, const char *dir, const char *name)
{
    sprintf(p, "%s/%s.TXT", dir, name);
}

/* the group's text compared with EXPDIR/NAME.TXT */
static void finish(const char *name, const char *s, unsigned long n)
{
    char p[260];
    FILE *f;
    CHECK(sb.left > 1, "the group's text fits its buffer");
    if (outdir) {
        file_name(p, outdir, name);
        f = fopen(p, "wb");
        if (f) {
            fwrite(s, 1, (size_t)n, f);
            fclose(f);
        }
    }
    file_name(p, expdir, name);
    if (writing) {
        f = fopen(p, "wb");
        CHECK(f != NULL, "expected file written");
        if (f) {
            fwrite(s, 1, (size_t)n, f);
            fclose(f);
        }
        return;
    }
    f = fopen(p, "rb");
    if (!f) {
        printf("FAIL: no expected file %s\n", p);
        fails++;
        return;
    }
    {
        unsigned long i = 0;
        int c, same = 1;
        while ((c = getc(f)) != EOF) {
            if (i >= n || (unsigned char)s[(size_t)i] != (unsigned char)c) {
                if (same) printf("FAIL: %s differs from %s at byte %lu\n", name, p, i);
                same = 0;
                break;
            }
            i++;
        }
        if (same && i != n) {
            printf("FAIL: %s is %lu bytes, %s %lu\n", name, n, p, i);
            same = 0;
        }
        checks++;
        if (!same) fails++;
    }
    fclose(f);
}

static void finish_sb(const char *name)
{
    finish(name, txt, sb.len);
}

/* ---- TBT (design record 0034, section 7.1) ---- */

static void tn(struct rdcu_tbnode *t, unsigned char type, unsigned char depth, unsigned char port,
               unsigned char flags, const char *name)
{
    memset(t, 0, sizeof(*t));
    t->type = type;
    t->depth = depth;
    t->port = port;
    t->flags = flags;
    strcpy(t->name, name);
}

static void group_tbt(void)
{
    static struct rdcu_tbnode t[16];
    int n = 0;
    begin();
    /* a software connection manager: the host, its router with lanes up, idle and not
       known, a PCIe adapter in use and a USB3 one not, a dock, its tunnel */
    tn(&t[n], RDCU_TN_HOST, 0, 0, (RDCU_TM_SOFTWARE << RDCU_TNF_MODESHIFT) | RDCU_TNF_ACTIVE, "Tiger Lake");
    t[n].vendor = 0x8086;
    t[n].device = 0x9A1B;
    t[n].route_lo = 0x0AD2UL;
    t[n].bw_up = RDCU_TN_NONE32;
    t[n++].bw_down = RDCU_TN_NONE32;
    tn(&t[n], RDCU_TN_ROUTER, 0, 0, RDCU_TNF_USB4, "");
    t[n++].nhops = 12;
    tn(&t[n], RDCU_TN_ADAPTER, 0, 1, RDCU_TNF_USB4, "lane");
    t[n++].src = RDCU_LS_CL0;
    tn(&t[n], RDCU_TN_ADAPTER, 0, 2, RDCU_TNF_USB4, "lane");
    t[n].src = RDCU_LS_CLD;
    t[n++].dst = 3;
    tn(&t[n], RDCU_TN_ADAPTER, 0, 3, RDCU_TNF_USB4, "lane");
    t[n].src = RDCU_TN_NONE8;
    t[n++].dst = RDCU_TN_NONE8;
    tn(&t[n], RDCU_TN_ADAPTER, 0, 9, RDCU_TNF_ACTIVE, "PCIe down");
    t[n++].tunnel = RDCU_TT_PCIE;
    tn(&t[n], RDCU_TN_ADAPTER, 0, 12, 0, "USB3 down");
    t[n++].tunnel = RDCU_TT_USB3;
    tn(&t[n], RDCU_TN_ROUTER, 1, 1, RDCU_TNF_USB4 | RDCU_TNF_ACTIVE, "Acme Dock 4");
    t[n].route_lo = 1;
    t[n++].nhops = 10;
    tn(&t[n], RDCU_TN_ROUTER, RDCU_TN_NONE8, RDCU_TN_NONE8, RDCU_TNF_TBT, "");
    t[n].route_lo = RDCU_TN_NONE32;
    t[n].route_hi = RDCU_TN_NONE32;
    t[n++].nhops = RDCU_TN_NONE8;
    tn(&t[n], RDCU_TN_TUNNEL, 1, 0, RDCU_TNF_ACTIVE | RDCU_TNF_FIRMWARE, "PCIe tunnel");
    t[n].tunnel = RDCU_TT_PCIE;
    t[n].route_lo = 1;
    t[n].src = 9;
    t[n].dst = 9;
    t[n].nhops = RDCU_TN_NONE8;
    t[n].bw_up = RDCU_TN_NONE32;
    t[n++].bw_down = RDCU_TN_NONE32;
    tn(&t[n], RDCU_TN_TUNNEL, 2, RDCU_TN_NONE8, RDCU_TNF_ACTIVE, "USB3 tunnel");
    t[n].tunnel = RDCU_TT_USB3;
    t[n].route_lo = 0x0201UL;
    t[n].src = RDCU_TN_NONE8;
    t[n].dst = 4;
    t[n].bw_up = RDCU_TN_NONE32;
    t[n++].bw_down = 5000;
    sb_printf(&sb, "-- a software connection manager, /B\r\n");
    win_tbt(&sb, t, n, 1);
    sb_printf(&sb, "-- the same, the status's summary\r\n");
    win_tbt(&sb, t, n, 0);
    /* a firmware connection manager and its devices; a host whose connection manager is busy */
    n = 0;
    tn(&t[n], RDCU_TN_HOST, 0, 0, (RDCU_TM_FIRMWARE << RDCU_TNF_MODESHIFT) | RDCU_TNF_ACTIVE, "Alpine Ridge");
    t[n].vendor = 0x8086;
    t[n].device = 0x15EB;
    t[n].route_lo = 0x0500UL;
    t[n].bw_up = RDCU_TN_NONE32;
    t[n++].bw_down = 1;
    tn(&t[n], RDCU_TN_ICMDEV, 1, 1, RDCU_TNF_ACTIVE | RDCU_TNF_APPROVED | RDCU_TNF_FIRMWARE, "short id 1a2b");
    t[n].route_lo = 1;
    t[n].bw_up = RDCU_TN_NONE32;
    t[n++].bw_down = RDCU_TN_NONE32;
    tn(&t[n], RDCU_TN_ICMDEV, RDCU_TN_NONE8, RDCU_TN_NONE8, RDCU_TNF_ACTIVE, "?");
    t[n].route_lo = RDCU_TN_NONE32;
    t[n++].route_hi = RDCU_TN_NONE32;
    tn(&t[n], RDCU_TN_HOST, 0, 0, 0, "USB4 host interface");
    t[n].vendor = 0x1022;
    t[n].device = 0x162E;
    t[n].route_lo = 0xC300UL;
    t[n].tunnel = RDCU_TV_BUSY;
    t[n].bw_up = RDCU_TN_NONE32;
    t[n++].bw_down = RDCU_TN_NONE32;
    sb_printf(&sb, "-- a firmware connection manager; a second host interface, busy\r\n");
    win_tbt(&sb, t, n, 1);
    /* each view state, and a host with no connection manager */
    for (n = RDCU_TV_BUSY; n <= RDCU_TV_BADVIEW + 1; n++) {
        tn(&t[0], RDCU_TN_HOST, 0, 0, 0, "Barlow Ridge");
        t[0].vendor = 0x8086;
        t[0].device = 0x5781;
        t[0].tunnel = (unsigned char)n;
        t[0].bw_up = RDCU_TN_NONE32;
        t[0].bw_down = RDCU_TN_NONE32;
        win_tbt(&sb, t, 1, 0);
    }
    sb_printf(&sb, "-- no node\r\n");
    win_tbt(&sb, t, 0, 1);
    CHECK(strstr(txt, "255") == NULL && strstr(txt, "ffffffff") == NULL, "TBT: no value not known printed as a number");
    finish_sb("TBT");
}

/* ---- STATUS ---- */

static void info_vec(struct rdcu_info *in, unsigned char state)
{
    int i;
    memset(in, 0, sizeof(*in));
    in->version = 0x0003;
    in->state = state;
    in->first_drive = 3;
    in->contract = 0x00010004UL;
    in->opts = 0x00000080UL | 0x00040000UL | 0x00000020UL;
    in->own = 3;
    for (i = 0; i < 20; i++) {
        in->core_commit[i] = (unsigned char)(0x10 + i);
        in->class_commit[i] = (unsigned char)(0xA0 + i);
    }
    strcpy(in->build, "RDCUDOS 0.1.0.0");
    in->hc_served = 2;
    in->hc_left = 1;
    in->devices = 5;
    in->disks = 2;
    in->units = 4;
    in->keyboards = 1;
    in->pointers = 2;
    in->pool_free = 1234567UL;
    in->uptime_ms = 98765UL;
    in->cd_drives = 1;
}

static void group_status(void)
{
    static struct rdcu_info in;
    static struct rdcu_hc h[RDCU_HC_MAX];
    static struct rdcu_biosmap m;
    static struct rdcu_input inp;
    int i;
    begin();
    for (i = 0; i <= 4; i++) {
        info_vec(&in, (unsigned char)i);
        sb_printf(&sb, "-- info, state %d\r\n", i);
        win_info(&sb, &in, RDCU_INFO_BYTES);
    }
    info_vec(&in, 0);
    in.opts = 0;
    in.own = 0;
    in.build[0] = 0;
    sb_printf(&sb, "-- info of interface 0.1, no switches, no build string\r\n");
    win_info(&sb, &in, RDCU_INFO_BYTES01);
    sb_printf(&sb, "-- info answered short\r\n");
    win_info(&sb, &in, 60);
    CHECK(strcmp(win_state(RDCU_ST_WINDOWS), "the USB controllers are with Windows") == 0, "state 1 in words");
    CHECK(strcmp(win_state(9), "state not known") == 0, "a state not known");

    memset(h, 0, sizeof(h));
    for (i = 0; i <= 9; i++) {
        h[i].type = (unsigned char)(1 + i % 4);
        h[i].state = (unsigned char)i;
        h[i].irq = (unsigned char)(i == 3 ? 0xFF : i == 6 ? 0 : i == 7 ? 16 : i == 8 ? 15 : 9 + i % 3);
        h[i].ehci = (unsigned char)(i == 1 ? 2 : 0xFF);
        h[i].pciloc = (unsigned short)((i << 8) | (3 << 3) | (i & 7));
        h[i].vid = 0x8086;
        h[i].did = (unsigned short)(0x7020 + i);
        h[i].ports = (unsigned char)(i == 7 ? 0 : 2 + i);
        h[i].base = 0xFEBF0000UL + (unsigned long)i * 0x1000UL;
        h[i].base_hi = i == 4 ? 0x00000010UL : 0;
    }
    sb_printf(&sb, "-- controllers, each state and one not known\r\n");
    win_hcs(&sb, h, 10);
    sb_printf(&sb, "-- no controller\r\n");
    win_hcs(&sb, h, 0);
    /* interface 0.5: why a controller is left, said with the two states that
       carry it and only with them (record 0008, section 10.9) */
    memset(h, 0, sizeof(h));
    for (i = 0; i < RDCU_HC_MAX; i++) {
        h[i].type = (unsigned char)(1 + i % 4);
        h[i].state = (unsigned char)(i <= 7 || i >= 12 ? RDCU_HC_SWITCH : i <= 9 ? RDCU_HC_OTHER :
                                     i == 10 ? RDCU_HC_SERVED : RDCU_HC_BIOS);
        h[i].why = (unsigned char)(i <= 7 ? i : i == 8 ? RDCU_HCW_WINUSB : i == 9 ? RDCU_HCW_TAKEN :
                                   i == 10 ? RDCU_HCW_NOHC : i == 11 ? RDCU_HCW_NOMSC : RDCU_HCW_TYPESW);
        h[i].irq = 0xFF;
        h[i].ehci = (unsigned char)(i == 13 ? 14 : 0xFF);
        h[i].pciloc = (unsigned short)((0x1d << 3) | (i & 7));
        h[i].vid = 0x8086;
        h[i].did = (unsigned short)(0x2930 + i);
        h[i].base = 0xFEBF0000UL + (unsigned long)i * 0x100UL;
    }
    sb_printf(&sb, "-- controllers left, each why\r\n");
    win_hcs(&sb, h, RDCU_HC_MAX);
    CHECK(win_hcwhy(RDCU_HCT_XHCI, RDCU_HCW_TYPESW) != NULL && strcmp(win_hcwhy(RDCU_HCT_XHCI, RDCU_HCW_TYPESW), "/NOXHCI") == 0,
          "why: /NOXHCI by the type");
    CHECK(win_hcwhy(0, RDCU_HCW_TYPESW) == NULL && win_hcwhy(5, RDCU_HCW_TYPESW) == NULL, "why: a type not known names no switch");
    CHECK(win_hcwhy(RDCU_HCT_UHCI, RDCU_HCW_TAKEN) == NULL && win_hcwhy(RDCU_HCT_UHCI, 7) == NULL, "why: none, and one not known");
    CHECK(win_hcwhy(RDCU_HCT_UHCI, RDCU_HCW_WINUSB) == NULL, "why: reserved reason 3");

    memset(&m, 0, sizeof(m));
    m.disk[0] = 0;
    m.disk[1] = 1;
    m.sectors[1] = 64260UL;
    m.disk[2] = 3;
    m.sectors[2] = 0x00000000UL;
    m.sectorshi[2] = 1UL;
    m.drives[0] = 1UL << 2;
    m.drives[1] = (1UL << 3) | (1UL << 4);
    m.drives[2] = 0;
    m.flags = RDCU_BM_KNOWN;
    sb_printf(&sb, "-- BIOS disks, the masks known\r\n");
    win_biosmap(&sb, &m, RDCU_BM_BYTES, 3);
    sb_printf(&sb, "-- the flag clear (FreeDOS)\r\n");
    m.flags = 0;
    win_biosmap(&sb, &m, RDCU_BM_BYTES, 3);
    sb_printf(&sb, "-- interface 0.2's answer of 72 bytes\r\n");
    m.flags = RDCU_BM_KNOWN;
    win_biosmap(&sb, &m, RDCU_BM_BYTES02, 2);
    sb_printf(&sb, "-- no BIOS disk served\r\n");
    memset(&m, 0, sizeof(m));
    win_biosmap(&sb, &m, RDCU_BM_BYTES, 3);

    memset(&inp, 0, sizeof(inp));
    inp.keyboards = 1;
    inp.pointers = 2;
    inp.ndev = 3;
    inp.locks = 0x20;
    inp.speed = 150;
    inp.flags = RDCU_INF_WHEEL | RDCU_INF_MBOX | RDCU_INF_NOKBC;
    inp.dev[0].id = 1;
    inp.dev[0].kinds = RDCU_IN_KBD;
    inp.dev[1].id = 4;
    inp.dev[1].kinds = RDCU_IN_MOUSE;
    inp.dev[2].id = 7;
    inp.dev[2].kinds = RDCU_IN_TABLET | RDCU_IN_KBD;
    sb_printf(&sb, "-- input devices\r\n");
    win_input(&sb, &inp, RDCU_IN_BYTES);
    sb_printf(&sb, "-- input devices, answered up to the second device\r\n");
    win_input(&sb, &inp, RDCU_IN_DEV + 8);
    sb_printf(&sb, "-- input, none, answered short\r\n");
    memset(&inp, 0, sizeof(inp));
    win_input(&sb, &inp, RDCU_IN_BYTES);
    win_input(&sb, &inp, 4);
    finish_sb("STATUS");
}

/* ---- TREE ---- */

static void node(struct rdcu_usbnode *n, unsigned char type, unsigned char depth, unsigned char port)
{
    memset(n, 0, sizeof(*n));
    n->type = type;
    n->depth = depth;
    n->port = port;
}

static void group_tree(void)
{
    static struct rdcu_usbnode n;
    int i;
    begin();
    for (i = 1; i <= 5; i++) {
        node(&n, RDCU_UN_HC, 0, 0);
        n.hctype = (unsigned char)i;
        n.vid = 0x8086;
        n.pid = (unsigned short)(0x7020 + i);
        n.pciloc = (unsigned long)((1 << 8) | (2 << 3) | (i & 7));
        n.irq = (unsigned char)(i == 2 ? 0xFF : i == 3 ? 0 : i == 4 ? 16 : i == 5 ? 15 : 11);
        n.nports = (unsigned char)(i == 3 ? 0 : 2 * i);
        win_node_line(&sb, &n);
        sb_printf(&sb, "\r\n");
    }
    for (i = 0; i <= 6; i++) {
        node(&n, RDCU_UN_PORT, 1, (unsigned char)(i + 1));
        n.portstatus = ((unsigned long)i << RDCU_PS_STATE_SHIFT) | (i == 0 ? 0 : RDCU_PS_CONNECT);
        win_node_line(&sb, &n);
        sb_printf(&sb, "\r\n");
    }
    node(&n, RDCU_UN_PORT, 1, 9);
    n.portstatus = RDCU_PS_CONNECT;
    win_node_line(&sb, &n);
    sb_printf(&sb, "\r\n");
    for (i = 0; i <= 5; i++) {
        node(&n, RDCU_UN_DEV, 1, (unsigned char)(i + 1));
        n.speed = (unsigned char)i;
        n.driver = (unsigned char)(i == 5 ? 11 : i * 2);
        n.vid = 0x046D;
        n.pid = (unsigned short)(0xC000 + i);
        if (i != 2) strcpy(n.manuf, "Maker");
        if (i != 3) strcpy(n.product, "Product");
        win_node_line(&sb, &n);
        sb_printf(&sb, "\r\n");
    }
    for (i = 1; i <= 7; i++) {
        node(&n, RDCU_UN_DEV, (unsigned char)i, (unsigned char)(i == 7 ? 4 : 1));
        n.driver = (unsigned char)(i == 7 ? RDCU_UD_BOT : RDCU_UD_HUB);
        n.speed = 2;
        n.vid = 0x0409;
        n.pid = 0x55AA;
        strcpy(n.product, i == 7 ? "Stick" : "Hub");
        if (i == 7) {
            strcpy(n.letters, "EFGHIJKL");
            n.portstatus = RDCU_PS_SAFE | ((unsigned long)RDCU_PST_ACTIVE << RDCU_PS_STATE_SHIFT);
        }
        win_node_line(&sb, &n);
        sb_printf(&sb, "\r\n");
    }
    node(&n, RDCU_UN_DEV, 2, 3);
    n.driver = RDCU_UD_UAS;
    strcpy(n.letters, "D");
    win_node_line(&sb, &n);
    sb_printf(&sb, "\r\n");
    CHECK(strcmp(win_class(8, 6, 0x62), "Mass storage, UAS") == 0, "class: UAS");
    CHECK(strcmp(win_speed(9), "unknown") == 0, "speed: not known");
    finish_sb("TREE");
}

/* ---- DESC ---- */

static char dtext[16384];

static const unsigned char kbd_dev[18] = {
    0x12, 0x01, 0x10, 0x01, 0x00, 0x00, 0x00, 0x08, 0x27, 0x06, 0x01, 0x00,
    0x00, 0x00, 0x01, 0x02, 0x03, 0x01
};
static const unsigned char kbd_cfg[34] = {
    0x09, 0x02, 0x22, 0x00, 0x01, 0x01, 0x00, 0xA0, 0x32,
    0x09, 0x04, 0x00, 0x00, 0x01, 0x03, 0x01, 0x01, 0x00,
    0x09, 0x21, 0x11, 0x01, 0x00, 0x01, 0x22, 0x3F, 0x00,
    0x07, 0x05, 0x81, 0x03, 0x08, 0x00, 0x0A
};
static const unsigned char stick_cfg[32] = {
    0x09, 0x02, 0x20, 0x00, 0x01, 0x01, 0x00, 0x80, 0xFA,
    0x09, 0x04, 0x00, 0x00, 0x02, 0x08, 0x06, 0x50, 0x00,
    0x07, 0x05, 0x81, 0x02, 0x00, 0x02, 0x00,
    0x07, 0x05, 0x02, 0x02, 0x00, 0x02, 0x00
};
/* a UAS drive: the BOT alternate setting and the UAS one, bulk endpoints with SuperSpeed
   companions of 32 streams and their pipe usage descriptors */
static const unsigned char uas_cfg[121] = {
    0x09, 0x02, 0x79, 0x00, 0x01, 0x01, 0x00, 0x80, 0x70,
    0x09, 0x04, 0x00, 0x00, 0x02, 0x08, 0x06, 0x50, 0x00,
    0x07, 0x05, 0x81, 0x02, 0x00, 0x04, 0x00, 0x06, 0x30, 0x0F, 0x00, 0x00, 0x00,
    0x07, 0x05, 0x02, 0x02, 0x00, 0x04, 0x00, 0x06, 0x30, 0x0F, 0x00, 0x00, 0x00,
    0x09, 0x04, 0x00, 0x01, 0x04, 0x08, 0x06, 0x62, 0x00,
    0x07, 0x05, 0x01, 0x02, 0x00, 0x04, 0x00, 0x06, 0x30, 0x00, 0x00, 0x00, 0x00,
    0x04, 0x24, 0x01, 0x00,
    0x07, 0x05, 0x82, 0x02, 0x00, 0x04, 0x00, 0x06, 0x30, 0x0F, 0x05, 0x00, 0x00,
    0x04, 0x24, 0x02, 0x00,
    0x07, 0x05, 0x83, 0x02, 0x00, 0x04, 0x00, 0x06, 0x30, 0x0F, 0x05, 0x00, 0x00,
    0x04, 0x24, 0x03, 0x00,
    0x07, 0x05, 0x04, 0x02, 0x00, 0x04, 0x00, 0x06, 0x30, 0x0F, 0x05, 0x00, 0x00,
    0x04, 0x24, 0x04, 0x00
};
static const unsigned char ssp_bos[42] = {
    0x05, 0x0F, 0x2A, 0x00, 0x03,
    0x07, 0x10, 0x02, 0x02, 0x00, 0x00, 0x00,
    0x0A, 0x10, 0x03, 0x00, 0x0E, 0x00, 0x01, 0x0A, 0xFF, 0x07,
    0x14, 0x10, 0x0A, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00,
    0x30, 0x40, 0x0A, 0x00, 0xB0, 0x40, 0x0A, 0x00
};
static const unsigned char iad_cfg[25] = {
    0x09, 0x02, 0x19, 0x00, 0x02, 0x01, 0x00, 0x80, 0x32,
    0x08, 0x0B, 0x00, 0x02, 0x0E, 0x03, 0x00, 0x05,
    0x08, 0x0B, 0x02, 0x02, 0x01, 0x00, 0x20, 0x00
};

static int has(const char *hay, const char *needle)
{
    return strstr(hay, needle) != NULL;
}

/* text appended to the group's text, whole or not at all (sb_printf takes 255 bytes) */
static void append(const char *p, unsigned n)
{
    if (sb.left > n + 1) {
        memcpy(sb.p, p, n);
        sb.p += n;
        *sb.p = 0;
        sb.left -= n;
        sb.len += n;
    } else {
        sb.left = 1;
    }
}

/* one decoder's text into dtext, appended to the group's text */
static void dec(const char *title, int which, const unsigned char *d, size_t n)
{
    TR_TEXT t;
    tr_text_init(&t, dtext, sizeof(dtext));
    if (which == 0) tr_dec_device(&t, d, n);
    else if (which == 1) tr_dec_config(&t, d, n);
    else tr_dec_bos(&t, d, n);
    CHECK(!t.Overflow, "a decoder's text fits");
    sb_printf(&sb, "-- %s\r\n", title);
    append(dtext, (unsigned)t.Len);
}

static void group_desc(void)
{
    unsigned char d[64];
    begin();
    dec("keyboard, device", 0, kbd_dev, sizeof(kbd_dev));
    dec("keyboard, configuration", 1, kbd_cfg, sizeof(kbd_cfg));
    dec("stick, configuration", 1, stick_cfg, sizeof(stick_cfg));
    CHECK(has(dtext, "Mass Storage") && has(dtext, "0x50") && has(dtext, "Bulk"), "stick: BOT interface");
    finish_sb("DESC1");
    begin();
    dec("UAS drive with streams", 1, uas_cfg, sizeof(uas_cfg));
    CHECK(has(dtext, "MaxStreams 5: 32 streams"), "UAS: 32 streams");
    CHECK(has(dtext, "Pipe usage descriptor (UAS)") && has(dtext, "4 (data-out)"), "UAS: the pipes");
    CHECK(!has(dtext, "Malformed") && !has(dtext, "too short"), "UAS: nothing malformed");
    finish_sb("DESC2");
    begin();
    dec("SuperSpeedPlus BOS", 2, ssp_bos, sizeof(ssp_bos));
    dec("interface associations", 1, iad_cfg, sizeof(iad_cfg));
    CHECK(has(dtext, "bFunctionClass       0x01 (Audio)"), "IAD: the second's class");
    /* malformed: a length of 0, of 2, past the end, a companion after no endpoint */
    memcpy(d, stick_cfg, 9);
    d[2] = 12;
    d[9] = 0;
    d[10] = 4;
    d[11] = 0;
    dec("a length of 0", 1, d, 12);
    CHECK(has(dtext, "Malformed descriptor at offset 9 (length 0)") && has(dtext, "  0000: 00 04 00\r\n"),
          "length 0: said, then its bytes");
    d[9] = 2;
    d[10] = 0x44;
    dec("a length of 2", 1, d, 12);
    CHECK(has(dtext, "Descriptor of type 0x44\r\n") && has(dtext, "1 bytes at offset 11: too short for a descriptor"),
          "length 2: a descriptor of its own, then the byte left");
    d[9] = 9;
    dec("a length past the end", 1, d, 12);
    CHECK(has(dtext, "Malformed descriptor at offset 9 (length 9)") && has(dtext, "  0000: 09 44 00\r\n"),
          "past the end: said, then the bytes left");
    memcpy(d, stick_cfg, 9);
    d[2] = 15;
    memcpy(d + 9, "\x06\x30\x03\x05\x00\x04", 6);
    dec("a companion after no endpoint", 1, d, 15);
    CHECK(has(dtext, "(not after an endpoint)"), "companion: after no endpoint");
    finish_sb("DESC3");
    /* record 0012, D2: the bytes the loops never reached */
    begin();
    memcpy(d, stick_cfg, 9);
    d[2] = 10;
    d[9] = 0xAB;
    dec("a configuration, 1 byte after its last descriptor", 1, d, 10);
    CHECK(has(dtext, "1 bytes at offset 9: too short for a descriptor\r\n  0000: AB\r\n"), "D2: 1 byte after a configuration");
    d[9] = 1;
    d[10] = 0x05;
    d[2] = 12;
    d[11] = 0x81;
    dec("a configuration, a length of 1 after a good descriptor", 1, d, 12);
    CHECK(has(dtext, "Malformed descriptor at offset 9 (length 1)\r\n  0000: 01 05 81\r\n"), "D2: a length of 1");
    memcpy(d, ssp_bos, 12);
    d[2] = 13;
    d[12] = 0xCD;
    dec("a BOS, 1 byte after its last capability", 2, d, 13);
    CHECK(has(dtext, "1 bytes at offset 12: too short for a descriptor\r\n  0000: CD\r\n"), "D2: 1 byte after a BOS");
    d[2] = 14;
    d[13] = 0xEF;
    dec("a BOS, 2 bytes after its last capability", 2, d, 14);
    CHECK(has(dtext, "2 bytes at offset 12: too short for a descriptor\r\n  0000: CD EF\r\n"), "D2: 2 bytes after a BOS");
    d[2] = 16;
    d[12] = 1;
    d[13] = 0x10;
    d[14] = 0x02;
    d[15] = 0x00;
    dec("a BOS, a length of 1 after a good capability", 2, d, 16);
    CHECK(has(dtext, "Malformed capability at offset 12 (length 1)\r\n  0000: 01 10 02 00\r\n"), "D2: a BOS length of 1");
    d[12] = 9;
    dec("a BOS, a length past the end", 2, d, 16);
    CHECK(has(dtext, "Malformed capability at offset 12 (length 9)\r\n  0000: 09 10 02 00\r\n"), "D2: a BOS length past the end");
    finish_sb("DESC4");
}

/* ---- BIG: record 0012, D1 ---- */

static unsigned long crc_tab[256];

static unsigned long crc(unsigned long c, const char *p, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) c = crc_tab[(c ^ (unsigned char)p[i]) & 0xFF] ^ (c >> 8);
    return c;
}

struct snk {
    unsigned long crc, len, calls;
    int cut_line;                       /* a chunk not ended at a line break, but the last */
    int last_nl;
};

static void sink_fn(void *ctx, const char *s, size_t n)
{
    struct snk *k = (struct snk *)ctx;
    if (k->calls && !k->last_nl) k->cut_line = 1;
    k->crc = crc(k->crc, s, n);
    k->len += n;
    k->calls++;
    k->last_nl = n > 0 && s[n - 1] == '\n';
}

/* a configuration of total bytes, interfaces with two bulk endpoints each */
static unsigned char *big_config(unsigned total)
{
    unsigned char *c = (unsigned char *)malloc(total);
    unsigned o = 9, k = 0;
    if (!c) return NULL;
    memset(c, 0, total);
    c[0] = 9;
    c[1] = 2;
    c[2] = (unsigned char)(total & 0xFF);
    c[3] = (unsigned char)(total >> 8);
    c[5] = 1;
    c[7] = 0x80;
    c[8] = 50;
    while (o + 23 <= total) {
        unsigned char *x = c + o;
        x[0] = 9;
        x[1] = 4;
        x[2] = (unsigned char)k;
        x[4] = 2;
        x[5] = 8;
        x[6] = 6;
        x[7] = 0x50;
        memcpy(x + 9, "\x07\x05\x81\x02\x00\x02\x00\x07\x05\x02\x02\x00\x02\x00", 14);
        o += 23;
        k++;
    }
    while (o + 2 <= total) {            /* the rest in vendor descriptors of 2 bytes */
        c[o] = 2;
        c[o + 1] = 0xFF;
        o += 2;
    }
    c[4] = (unsigned char)k;
    return c;
}

static void group_big(void)
{
    static char small[512];
    static const unsigned sizes[2] = { 4096, 32768U };
    int i;
    unsigned j;
    begin();
    for (j = 0; j < 256; j++) {
        unsigned long c = j;
        int b;
        for (b = 0; b < 8; b++) c = (c & 1) ? 0xEDB88320UL ^ (c >> 1) : c >> 1;
        crc_tab[j] = c;
    }
    for (i = 0; i < 2; i++) {
        unsigned char *c = big_config(sizes[i]);
        struct snk k1, k2;
        TR_TEXT t;
        CHECK(c != NULL, "big configuration made");
        if (!c) continue;
        memset(&k1, 0, sizeof(k1));
        k1.crc = 0xFFFFFFFFUL;
        k2 = k1;
        /* through the tool's 16 KB buffer, and through one of 512 bytes */
        tr_text_init(&t, dtext, sizeof(dtext));
        t.Sink = sink_fn;
        t.SinkCtx = &k1;
        tr_dec_config(&t, c, sizes[i]);
        tr_text_flush(&t);
        CHECK(!t.Overflow && t.Len == 0, "D1: nothing cut, all handed on");
        tr_text_init(&t, small, sizeof(small));
        t.Sink = sink_fn;
        t.SinkCtx = &k2;
        tr_dec_config(&t, c, sizes[i]);
        tr_text_flush(&t);
        CHECK(!t.Overflow, "D1: a small buffer, nothing cut");
        CHECK(k1.len == k2.len && k1.crc == k2.crc, "D1: the same text through either buffer");
        CHECK(!k1.cut_line && !k2.cut_line, "D1: each chunk handed on at a line break");
#ifdef __386__
        {
            /* the same text built whole in one buffer, compared byte for byte */
            size_t cap = 4UL * 1024 * 1024;
            char *whole = (char *)malloc(cap);
            CHECK(whole != NULL, "the whole buffer");
            if (whole) {
                tr_text_init(&t, whole, cap);
                tr_dec_config(&t, c, sizes[i]);
                CHECK(!t.Overflow, "the whole text fits");
                CHECK(t.Len == k1.len && crc(0xFFFFFFFFUL, whole, t.Len) == k1.crc,
                      "D1: the streamed text is the whole text");
                free(whole);
            }
        }
#endif
        sb_printf(&sb, "configuration of %u bytes: %lu bytes of text, CRC-32 %08lX, %lu and %lu chunks\r\n",
                  sizes[i], k1.len, k1.crc ^ 0xFFFFFFFFUL, k1.calls, k2.calls);
        /* no sink: the visible cut mark */
        tr_text_init(&t, small, sizeof(small));
        tr_dec_config(&t, c, sizes[i]);
        tr_text_mark_cut(&t);
        CHECK(t.Overflow && t.Len >= sizeof(TR_CUT_MARK) - 1 &&
              strcmp(small + t.Len - (sizeof(TR_CUT_MARK) - 1), TR_CUT_MARK) == 0, "no sink: the cut mark at the end");
        sb_printf(&sb, "no sink, 512 bytes: %u bytes kept, ending:\r\n", (unsigned)t.Len);
        append(small + t.Len - (sizeof(TR_CUT_MARK) - 1), sizeof(TR_CUT_MARK) - 1);
        free(c);
    }
    /* the formatting's own buffer: a line cut at its end, never past it */
    {
        struct sbuf s;
        char b[16];
        memset(b, 'x', sizeof(b));
        sb_init(&s, b, 8);
        sb_printf(&s, "%s", "0123456789");
        CHECK(s.len == 7 && b[7] == 0 && b[8] == 'x', "sbuf: cut at its end");
        sb_printf(&s, "more");
        CHECK(s.len == 7, "sbuf: full, nothing more");
        sb_printf(&sb, "sbuf of 8 bytes: \"%s\"\r\n", b);
    }
    finish_sb("BIG");
}

/* ---- UNITS ---- */

static void group_units(void)
{
    static struct rdcu_unit u[TOOL_MAXUNITS];
    static struct rdcu_diskinfo d[30];
    unsigned long r;
    int n, note, i;
    begin();
    memset(u, 0, sizeof(u));
    u[0].type = RDCU_UT_FIXED;
    u[0].state = RDCU_US_PRESENT;
    u[0].disk = 0;
    u[0].part = 1;
    u[0].lba = 63;
    u[0].sectors = 64197UL;
    u[0].ptype = 6;
    memcpy(u[0].label, "STICK      ", 11);
    u[1].type = RDCU_UT_SLOT;
    u[2].type = RDCU_UT_SLOT;
    u[2].state = RDCU_US_PRESENT | RDCU_US_WPROT;
    u[2].disk = 1;
    u[2].lba = 2048;
    u[2].sectors = 409600UL;
    u[2].ptype = 0x0C;
    memcpy(u[2].label, "NO NAME    ", 11);
    /* the first drive in retlen's high word: D: and Z: */
    r = (3UL << 16) | (3UL * RDCU_UNIT_BYTES);
    n = win_count(UNITS_BYTES(r), 32768UL, RDCU_UNIT_BYTES, TOOL_MAXUNITS, &note);
    CHECK(n == 3 && note == 0 && UNITS_FIRST(r) == 3, "units: 3 from D:");
    win_units(&sb, u, n, UNITS_FIRST(r));
    r = (25UL << 16) | RDCU_UNIT_BYTES;
    n = win_count(UNITS_BYTES(r), 32768UL, RDCU_UNIT_BYTES, TOOL_MAXUNITS, &note);
    CHECK(n == 1 && UNITS_FIRST(r) == 25, "units: 1 from Z:");
    win_units(&sb, u, n, UNITS_FIRST(r));
    r = 4UL << 16;
    n = win_count(UNITS_BYTES(r), 32768UL, RDCU_UNIT_BYTES, TOOL_MAXUNITS, &note);
    CHECK(n == 0 && note == 0, "units: none");
    win_units(&sb, u, n, UNITS_FIRST(r));
    CHECK(win_count(r, 32768UL, RDCU_UNIT_BYTES, TOOL_MAXUNITS, &note) == TOOL_MAXUNITS && (note & CNT_PASTBUF),
          "units: the whole retlen taken as a count is bounded");
    n = win_count(TOOL_MAXUNITS * (unsigned long)RDCU_UNIT_BYTES, 32768UL, RDCU_UNIT_BYTES, TOOL_MAXUNITS, &note);
    CHECK(n == TOOL_MAXUNITS && note == 0, "units: the tool's maximum");
    /* a count's bounds */
    n = win_count(40000UL, 32768UL, RDCU_UNIT_BYTES, TOOL_MAXUNITS, &note);
    sb_printf(&sb, "retlen 40000 of 32768: %d, note %d\r\n", n, note);
    win_note(&sb, "units", note);
    n = win_count(30UL * RDCU_UNIT_BYTES, 32768UL, RDCU_UNIT_BYTES, TOOL_MAXUNITS, &note);
    sb_printf(&sb, "30 units: %d, note %d\r\n", n, note);
    win_note(&sb, "units", note);
    n = win_count(2UL * RDCU_DISK_BYTES + 50, 32768UL, RDCU_DISK_BYTES, TOOL_MAXDISKS, &note);
    sb_printf(&sb, "2 disks and 50 bytes: %d, note %d\r\n", n, note);
    win_note(&sb, "disks", note);
    n = win_count(30UL * RDCU_DISK_BYTES, 32768UL, RDCU_DISK_BYTES, TOOL_MAXDISKS, &note);
    CHECK(n == TOOL_MAXDISKS && note == CNT_PASTMAX, "disks: more than 24 held to 24");
    sb_printf(&sb, "30 disks: %d, note %d\r\n", n, note);
    win_note(&sb, "disks", note);
    CHECK(win_count(100, 32768UL, 0, 5, &note) == 0, "a size of 0 counts nothing");
    memset(d, 0, sizeof(d));
    for (i = 0; i < 30; i++) {
        d[i].index = (unsigned char)i;
        d[i].kind = (unsigned char)(i % 5);
        d[i].present = (unsigned char)(i != 2);
        d[i].shared = (unsigned char)(i == 1 ? 2 : 0);
        d[i].sectors_lo = 64260UL * (unsigned long)(i + 1);
        d[i].sectors_hi = i == 4 ? 1UL : 0;
        d[i].ssize = i == 3 ? 4096 : 512;
        sprintf(d[i].model, "QEMU QEMU HARDDISK %d", i);
        if (i == 0) strcpy(d[i].serial, "1-0000:00:01.2-1");
        if (i < 3) sprintf(d[i].letters, "%c", 'D' + i);
        if (i == 5) strcpy(d[i].letters, "GHIJKLMNOP");
        d[i].usbdev = (unsigned short)(i + 3);
        d[i].reads = 100UL * (unsigned long)i;
    }
    win_disks(&sb, d, 6, 3);
    CHECK(win_disk_of_letter(d, 30, 'E' - 'A') == 1, "the disk of E:");
    CHECK(win_disk_of_letter(d, 30, 'P' - 'A') == 5, "the disk of P:, the tenth letter");
    CHECK(win_disk_of_letter(d, 30, 'Z' - 'A') == -1, "Z: no disk's");
    finish_sb("UNITS");
}

/* ---- CALL: rdcucall.c's call (record 0012, section 5; record 0007, section 3.3) ---- */

/* a driver as src/dos/rdcucall.inc answers: busy (.busy) with RDCU_E_BUSY in AX alone and
   the block as it was; else the status and retlen in the block and the status in AX */
struct fake_drv {
    int busy;                   /* the calls answered busy before the next answer */
    unsigned st;                /* that answer's status */
    unsigned long retlen;       /* and its retlen */
    int calls, waits, filled;   /* the calls made, the waits between, those found filled */
};

static unsigned fake_intr(struct rdcu_apireq *q, void *ctx)
{
    struct fake_drv *f = ctx;
    f->calls++;
    if (q->fn == RDCU_FN_USBEJECT && q->status == RDCU_E_OK && q->arg0 == 7 && q->arg1 == 8
        && q->arg2 == 0x80000009UL && q->buflen == 512 && q->buf == 0x12340010UL && q->retlen == 0
        && q->rsv == 0)
        f->filled++;
    if (f->busy) {
        f->busy--;
        return RDCU_E_BUSY;
    }
    q->status = (unsigned short)f->st;
    q->retlen = f->retlen;
    return f->st;
}

static void fake_wait(void *ctx)
{
    ((struct fake_drv *)ctx)->waits++;
}

static int fake_call(struct fake_drv *f, struct rdcu_apireq *q, int busy, unsigned st)
{
    memset(f, 0, sizeof(*f));
    f->busy = busy;
    f->st = st;
    f->retlen = 40;
    /* the block as an earlier answer left it: each try fills it again */
    memset(q, 0xA5, sizeof(*q));
    return rc_call(q, RDCU_FN_USBEJECT, 7, 8, 0x80000009UL, 0x12340010UL, 512, fake_intr, fake_wait, f);
}

static void group_call(void)
{
    static struct fake_drv f;
    static struct rdcu_apireq q;
    CHECK(fake_call(&f, &q, 0, RDCU_E_OK) == RDCU_E_OK, "an answer at once: its status");
    CHECK(f.calls == 1 && f.waits == 0 && f.filled == 1, "an answer at once: one call, filled, no wait");
    CHECK(q.status == RDCU_E_OK && q.retlen == 40, "an answer at once: the block as the driver left it");
    CHECK(fake_call(&f, &q, 3, RDCU_E_OK) == RDCU_E_OK, "busy three times, then done: done");
    CHECK(f.calls == 4 && f.waits == 3 && f.filled == 4, "busy three times: four calls, each filled, a wait between");
    CHECK(fake_call(&f, &q, 2, RDCU_E_NODEV) == RDCU_E_NODEV, "busy twice, then no such device: no such device");
    CHECK(f.calls == 3 && f.waits == 2, "busy twice: three calls");
    CHECK(fake_call(&f, &q, RC_TRIES, RDCU_E_OK) == RDCU_E_OK, "busy until the last try, then done: done");
    CHECK(f.calls == RC_TRIES + 1 && f.waits == RC_TRIES, "busy until the last try: 19 calls, 18 waits");
    CHECK(fake_call(&f, &q, 1000, RDCU_E_OK) == RDCU_E_BUSY, "busy at every try: busy, not done");
    CHECK(f.calls == RC_TRIES + 1 && f.waits == RC_TRIES && f.filled == RC_TRIES + 1,
          "busy at every try: 19 calls, each filled, 18 waits");
    CHECK(q.status == RDCU_E_OK && q.retlen == 0, "busy at every try: the block's status reads 0, which is not taken");
    CHECK(fake_call(&f, &q, 0, RDCU_E_AWAY) == RDCU_E_AWAY && f.calls == 1, "away: said at once, not tried again");
}

/* ---- TICKS: rdcucall.c's count of a wait on the BIOS's ticks (record 0002, section 4.46),
   as RDCUTRDO.EXE's wait of 110 ticks for the driver's hook takes it ---- */

#define TT_DAY 0x1800B0UL               /* the BIOS's ticks in a day: 0:046Ch back to 0 there */

/* the polls of a wait of 110 ticks from the count t0, polled every tick, until the count of
   ticks passes 110 (at most 1,000); jump_at > 0: the count set to jump_to by a program
   before that poll's tick */
static unsigned tick_wait(unsigned long t0, unsigned jump_at, unsigned long jump_to)
{
    struct rc_ticks tk;
    unsigned long now = t0;
    unsigned n;
    rc_tick_start(&tk, now);
    for (n = 1; n <= 1000; n++) {
        if (n == jump_at) now = jump_to;
        if (++now >= TT_DAY) now = 0;
        if (rc_tick_past(&tk, now) > 110) return n;
    }
    return n;
}

static void group_ticks(void)
{
    struct rc_ticks tk;
    CHECK(tick_wait(0x1000, 0, 0) == 111, "from 1000h: ended at the 111th tick");
    CHECK(tick_wait(0, 0, 0) == 111, "from 0: the 111th tick");
    CHECK(tick_wait(0xFFF0, 0, 0) == 111, "across the low word's carry: the 111th tick");
    CHECK(tick_wait(TT_DAY - 20, 0, 0) == 111, "across midnight: the 111th tick");
    CHECK(tick_wait(TT_DAY - 1, 0, 0) == 111, "midnight at the first tick: the 111th tick");
    CHECK(tick_wait(TT_DAY - 111, 0, 0) == 111, "midnight at the last tick: the 111th tick");
    CHECK(tick_wait(TT_DAY - 110, 0, 0) == 111, "midnight one tick before the last: the 111th tick");
    CHECK(tick_wait(0x5000, 20, 0x10) == 111, "the count set back by a program: one tick there, the 111th tick");
    CHECK(tick_wait(0x5000, 20, 0x5000 + 69) == 61, "the count set forward 50 ticks by a program: the 61st tick");
    rc_tick_start(&tk, 0x2000);
    CHECK(rc_tick_past(&tk, 0x2000) == 0 && rc_tick_past(&tk, 0x2000) == 0, "no change: no tick");
    CHECK(rc_tick_past(&tk, 0x2005) == 5 && rc_tick_past(&tk, 0x2005) == 5, "five ticks between polls: five");
    CHECK(rc_tick_past(&tk, 3) == 6 && tk.last == 3, "the count back: one tick, the reading kept");
    CHECK(rc_tick_past(&tk, 4) == 7, "then counted from the reading kept");
    rc_tick_start(&tk, 0x2000);
    CHECK(tk.n == 0 && tk.last == 0x2000, "started again: from 0");
}

/* ---- GUARD: record 0012, section 6, question 190 ---- */

static void group_guard(void)
{
    static struct rdcu_diskinfo d[3];
    static struct rdcu_biosmap m;
    static const char *const nm[5] = { "pass", "boot", "noboot", "nomap", "maybe" };
    int g;
    begin();
    memset(d, 0, sizeof(d));
    /* disk 0: device 3, BIOS disk 81h, no letter of the driver's (DOS mounted D: from it
       through the BIOS); disk 1: device 5, letter E:; disk 2: device 6, BIOS disk 82h,
       a second LUN of device 5 as well */
    d[0].index = 0;
    d[0].usbdev = 3;
    d[0].shared = 2;
    d[1].index = 1;
    d[1].usbdev = 5;
    strcpy(d[1].letters, "E");
    d[2].index = 2;
    d[2].usbdev = 6;
    memset(&m, 0, sizeof(m));
    m.disk[1] = 1;                      /* 81h is the driver's disk 0 */
    m.disk[2] = 3;                      /* 82h is the driver's disk 2 */
    m.drives[0] = 1UL << 2;             /* C: from 80h */
    m.drives[1] = 1UL << 3;             /* D: from 81h */
    m.flags = RDCU_BM_KNOWN;
#define G(boot, bm, len, minor, dev, want, what) \
    g = win_guard(boot, d, 3, bm, len, minor, dev); \
    sb_printf(&sb, "%-58s %s\r\n", what, nm[g]); \
    CHECK(g == (want), what)
    G(4, NULL, 0, 3, 5, GUARD_BOOT, "boot E:, the driver's, its device, no BIOS map");
    G(4, NULL, 0, 3, 3, GUARD_PASS, "boot E:, the driver's, another device, no BIOS map");
    G(3, &m, RDCU_BM_BYTES, 3, 3, GUARD_BOOT, "boot D: through the BIOS, masks known, its device");
    G(3, &m, RDCU_BM_BYTES, 3, 6, GUARD_PASS, "boot D: through the BIOS, masks known, another BIOS disk");
    G(3, &m, RDCU_BM_BYTES, 3, 5, GUARD_PASS, "boot D: through the BIOS, masks known, a stick");
    G(2, &m, RDCU_BM_BYTES, 3, 3, GUARD_PASS, "boot C: from 80h, masks known");
    G(25, &m, RDCU_BM_BYTES, 3, 3, GUARD_PASS, "boot Z:, in no mask, masks known");
    m.flags = 0;
    G(3, &m, RDCU_BM_BYTES, 3, 3, GUARD_MAYBE, "FreeDOS's flag clear: a served BIOS disk");
    G(3, &m, RDCU_BM_BYTES, 3, 6, GUARD_MAYBE, "FreeDOS's flag clear: the other served BIOS disk");
    G(3, &m, RDCU_BM_BYTES, 3, 5, GUARD_PASS, "FreeDOS's flag clear: a stick that is not one");
    m.flags = RDCU_BM_KNOWN;
    G(3, &m, RDCU_BM_BYTES02, 2, 3, GUARD_MAYBE, "an older minor's 72 bytes: a served BIOS disk");
    G(3, &m, RDCU_BM_BYTES02, 2, 5, GUARD_PASS, "an older minor's 72 bytes: a stick");
    G(3, &m, RDCU_BM_BYTES, 2, 3, GUARD_MAYBE, "108 bytes under minor 2: a served BIOS disk");
    G(-1, &m, RDCU_BM_BYTES, 3, 5, GUARD_NOBOOT, "3305h failed: a stick with the driver's letter");
    G(-1, &m, RDCU_BM_BYTES, 3, 9, GUARD_NOBOOT, "3305h failed: any device");
    G(26, &m, RDCU_BM_BYTES, 3, 9, GUARD_NOBOOT, "3305h past Z:");
    G(3, NULL, 0, 3, 5, GUARD_NOMAP, "BIOS map failed, boot not the driver's: a stick");
    G(3, &m, 7, 3, 5, GUARD_NOMAP, "BIOS map of 7 bytes, short of disk[]: a stick");
    G(3, &m, 8, 3, 3, GUARD_MAYBE, "BIOS map of 8 bytes: disk[] only, a served BIOS disk");
#undef G
    for (g = 0; g <= 4; g++) sb_printf(&sb, "%s: %s\r\n", nm[g], win_guard_text(g));
    finish_sb("GUARD");
}

/* ---- PART: disks built in memory ---- */

#define MAXSEC 24
struct mdisk {
    unsigned long ssize, n;
    unsigned long lba[MAXSEC];
    unsigned char *sec[MAXSEC];
    int fail;
};

static unsigned char *msec(struct mdisk *k, unsigned long lba)
{
    unsigned long i;
    for (i = 0; i < k->n; i++)
        if (k->lba[(size_t)i] == lba) return k->sec[(size_t)i];
    if (k->n >= MAXSEC) {
        printf("FAIL: the disk in memory is full\n");
        exit(1);
    }
    k->lba[(size_t)k->n] = lba;
    k->sec[(size_t)k->n] = (unsigned char *)calloc(1, (size_t)k->ssize);
    if (!k->sec[(size_t)k->n]) {
        printf("FAIL: no memory for a sector\n");
        exit(1);
    }
    return k->sec[(size_t)k->n++];
}

static void mfree(struct mdisk *k)
{
    unsigned long i;
    for (i = 0; i < k->n; i++) free(k->sec[(size_t)i]);
    k->n = 0;
}

static int mread(void *ctx, unsigned long lba, unsigned cnt, unsigned char *buf, unsigned size)
{
    struct mdisk *k = (struct mdisk *)ctx;
    unsigned i, j;
    if (k->fail || (unsigned long)cnt * k->ssize > size) return -1;
    for (i = 0; i < cnt; i++) {
        unsigned char *p = buf + (size_t)i * (size_t)k->ssize;
        memset(p, 0, (size_t)k->ssize);
        for (j = 0; j < k->n; j++)
            if (k->lba[j] == lba + i) memcpy(p, k->sec[j], (size_t)k->ssize);
    }
    return 0;
}

static void p16(unsigned char *b, unsigned o, unsigned v)
{
    b[o] = (unsigned char)v;
    b[o + 1] = (unsigned char)(v >> 8);
}

static void p32(unsigned char *b, unsigned o, unsigned long v)
{
    b[o] = (unsigned char)v;
    b[o + 1] = (unsigned char)(v >> 8);
    b[o + 2] = (unsigned char)(v >> 16);
    b[o + 3] = (unsigned char)(v >> 24);
}

static void mbr_entry(unsigned char *m, int i, unsigned char type, unsigned long st, unsigned long n, int active)
{
    unsigned char *e = m + 446 + 16 * i;
    e[0] = (unsigned char)(active ? 0x80 : 0);
    e[4] = type;
    p32(e, 8, st);
    p32(e, 12, n);
    m[510] = 0x55;
    m[511] = 0xAA;
}

/* a FAT boot sector: bits 12, 16 or 32, with a label */
static void fat_boot(unsigned char *b, int bits, unsigned bps, const char *label)
{
    b[0] = 0xEB;
    p16(b, 11, bps);
    b[16] = 2;
    b[21] = 0xF8;
    if (bits == 12) {
        b[13] = 1;
        p16(b, 14, 1);
        p16(b, 17, 224);
        p16(b, 19, 4000);
        p16(b, 22, 12);
    } else if (bits == 16) {
        b[13] = 4;
        p16(b, 14, 1);
        p16(b, 17, 512);
        p32(b, 32, 100000UL);
        p16(b, 22, 100);
    } else {
        b[13] = 8;
        p16(b, 14, 32);
        p32(b, 32, 2000000UL);
        p32(b, 36, 2000);
    }
    if (bits == 32) {
        b[0x42] = 0x29;
        memcpy(b + 0x47, label, strlen(label));
    } else {
        b[0x26] = 0x29;
        memcpy(b + 0x2B, label, strlen(label));
    }
    b[510] = 0x55;
    b[511] = 0xAA;
}

/* the $Volume record's attributes: a filler, the volume's name, a filler, its version. The
   name's last character and the version's two bytes lie on the ends of the record's two
   512-byte sectors, where the update sequence number stands until the fixups put them
   back: unfixed the label reads "DATX" and the version 88.0, fixed "DATA" and 3.1 */
#define NA 0x1E0                        /* the name attribute, its value 0x1F8 to 0x1FF */
#define VA 0x3DE                        /* the version attribute, its value 0x3F6 to 0x3FF */

static void ntfs_rec(unsigned char *r)
{
    memset(r, 0, 1024);
    memcpy(r, "FILE", 4);
    p16(r, 4, 0x30);                    /* the update sequence: its number and two entries */
    p16(r, 6, 3);
    p16(r, 0x14, 0x38);
    p32(r, 0x38, 0x10);                 /* a filler up to the name */
    p32(r, 0x3C, NA - 0x38);
    p32(r, 0x38 + 16, 0x30);
    p16(r, 0x38 + 20, 0x18);
    p32(r, NA, 0x60);                   /* the volume's name */
    p32(r, NA + 4, 0x28);
    p32(r, NA + 16, 8);
    p16(r, NA + 20, 0x18);
    memcpy(r + NA + 0x18, "D\0A\0T\0A\0", 8);
    p32(r, NA + 0x28, 0x30);            /* a filler up to the version */
    p32(r, NA + 0x2C, VA - (NA + 0x28));
    p16(r, NA + 0x28 + 20, 0x18);
    p32(r, VA, 0x70);                   /* its version, 3.1, ending with the record */
    p32(r, VA + 4, 0x400 - VA);
    p32(r, VA + 16, 10);
    p16(r, VA + 20, 0x18);
    r[VA + 0x18 + 8] = 3;
    r[VA + 0x18 + 9] = 1;
    /* each sector's last two bytes to the update sequence, the number 'X' 0 in their place */
    memcpy(r + 0x32, r + 0x1FE, 2);
    memcpy(r + 0x34, r + 0x3FE, 2);
    r[0x30] = r[0x1FE] = r[0x3FE] = 'X';
    r[0x31] = r[0x1FF] = r[0x3FF] = 0;
}

/* $Volume, MFT record 3 of 1,024 bytes: 512-byte sectors 4 * 8 + 6 and 7 of the partition */
static void ntfs_put(struct mdisk *k, unsigned long start, const unsigned char *r)
{
    unsigned long per = k->ssize / 512, pos;
    unsigned j;
    for (j = 0; j < 2; j++) {
        pos = 4 * 8 + 6 + j;
        memcpy(msec(k, start + pos / per) + (size_t)((pos % per) * 512), r + 512 * j, 512);
    }
}

static unsigned char ntrec[1024];

static void ntfs_boot(struct mdisk *k, unsigned long start)
{
    unsigned char *b = msec(k, start);
    memcpy(b + 3, "NTFS    ", 8);
    p16(b, 11, 512);
    b[13] = 8;
    p32(b, 0x30, 4);
    b[0x40] = 0xF6;                     /* records of 1,024 bytes */
    ntfs_rec(ntrec);
    ntfs_put(k, start, ntrec);
}

/* a damaged $Volume record or boot sector: the file system and label as win_fsdetect reads
   them, and what they must be; the 16-bit build wraps a sum like ao + voff + vlen, so the
   offsets are near 0xFFFF as well as inside the record but outside the attribute */
static void ntfs_bad(const char *what, int mut, const char *want_out, const char *want_lbl)
{
    struct mdisk k;
    struct fsdisk fd;
    char out[64], lbl[32];
    unsigned char *r = ntrec, *b;
    memset(&k, 0, sizeof(k));
    k.ssize = 512;
    ntfs_boot(&k, 0);
    b = msec(&k, 0);
    switch (mut) {
    case 1: p16(r, 0x14, 0xFFF8); break;                    /* the first attribute's offset */
    case 2: p16(r, NA + 20, 0xFFF0); p32(r, NA + 16, 0x20); break;     /* a value offset near 0xFFFF */
    case 3: p16(r, NA + 20, 0x100); p32(r, NA + 16, 6);     /* a value in the record, outside its attribute */
            memcpy(r + NA + 0x100, "O\0U\0T\0", 6); break;
    case 4: p32(r, NA + 16, 0xFFFFFFF0UL); break;           /* a length of 32 bits */
    /* the update sequence's offset 0xFFFE: the old 16-bit sum usa + 2 * i + 1 wrapped to 1
       and 3, under 1,024, and fixed the sectors' ends from r[0] to r[3] ("DAT?", 76.69) */
    case 5: p16(r, 4, 0xFFFE); break;
    case 6: p32(r, NA + 4, 16); p32(r, NA + 16, 6); p16(r, NA + 20, 0x18);  /* a short attribute */
            memcpy(r + NA + 0x18, "S\0H\0T\0", 6); break;
    case 7: p16(r, 6, 1); break;                            /* no fixup: the sectors' ends unfixed */
    case 8: b[13] = 0xEF; break;                            /* clusters of 1 << 17 sectors */
    case 9: b[0x40] = 0xF0; break;                          /* records of 1 << 16 bytes */
    case 10: b[13] = 0xFD; break;                           /* clusters of 1 << 3 sectors, as 8 */
    case 11: b[13] = 2; b[0x40] = 65; break;                /* 65 clusters of 1,024: 66,560, 1,024 in 16 bits */
    case 12: b[0x40] = 0xF5; break;                         /* records of 1 << 11 bytes: the record not there */
    default: break;
    }
    ntfs_put(&k, 0, r);
    memset(&fd, 0, sizeof(fd));
    fd.work = &fswork;
    fd.read = mread;
    fd.ctx = &k;
    fd.ssize = 512;
    fd.sectors = 100000UL;
    fd.index = 1;
    out[0] = lbl[0] = 0;
    win_fsdetect(&fd, 0, 100000UL, out, (int)sizeof(out), lbl, (int)sizeof(lbl));
    CHECK(!strcmp(out, want_out), what);
    CHECK(!strcmp(lbl, want_lbl), what);
    mfree(&k);
}

static void show(const char *title, struct mdisk *k, unsigned long sectors, const struct rdcu_unit *u, int nu)
{
    static char ptxt[8192];
    struct fsdisk fd;
    struct sbuf s;
    fd.work = &fswork;
    fd.read = mread;
    fd.ctx = k;
    fd.ssize = k->ssize;
    fd.sectors = sectors;
    fd.index = 1;
    fd.units = u;
    fd.nunits = nu;
    fd.firstdrive = 3;
    sb_init(&s, ptxt, sizeof(ptxt));
    win_partitions(&s, &fd);
    CHECK(s.left > 1, "a disk's partitions fit");
    sb_printf(&sb, "-- %s\r\n", title);
    append(ptxt, s.len);
}

static void group_part(void)
{
    static struct mdisk k;
    static struct rdcu_unit u[3];
    unsigned char *b;
    unsigned long st;
    int i;
    /* an MBR with FAT12, FAT16 and FAT32, and an extended chain of three logical drives */
    begin();
    memset(&k, 0, sizeof(k));
    k.ssize = 512;
    b = msec(&k, 0);
    p32(b, 440, 0x12345678UL);
    mbr_entry(b, 0, 0x01, 63, 4000, 1);
    mbr_entry(b, 1, 0x06, 4096, 100000UL, 0);
    mbr_entry(b, 2, 0x0C, 110000UL, 2000000UL, 0);
    mbr_entry(b, 3, 0x0F, 2200000UL, 300000UL, 0);
    fat_boot(msec(&k, 63), 12, 512, "FLOPPY");
    fat_boot(msec(&k, 4096), 16, 512, "SIXTEEN");
    fat_boot(msec(&k, 110000UL), 32, 512, "THIRTYTWO");
    for (i = 0, st = 0; i < 3; i++, st += 100000UL) {
        b = msec(&k, 2200000UL + st);
        mbr_entry(b, 0, 0x06, 63, 90000UL, 0);
        if (i < 2) mbr_entry(b, 1, 0x05, st + 100000UL, 100000UL, 0);
        fat_boot(msec(&k, 2200000UL + st + 63), 16, 512, i == 1 ? "LOGICAL2" : "NO NAME");
    }
    memset(u, 0, sizeof(u));
    u[0].disk = 1;
    u[0].state = RDCU_US_PRESENT;
    u[0].lba = 4096;
    u[1].disk = 1;
    u[1].state = RDCU_US_PRESENT;
    u[1].lba = 2300063UL;
    u[2].disk = 0;
    u[2].state = RDCU_US_PRESENT;
    u[2].lba = 63;
    show("MBR: FAT12, FAT16, FAT32 and three logical drives; D: and E: the driver's", &k, 4000000UL, u, 3);
    mfree(&k);
    finish_sb("PART1");

    /* a GPT with a FAT32 and an NTFS partition, 512-byte sectors */
    begin();
    for (i = 0; i < 2; i++) {
        unsigned long ss = i ? 4096 : 512, per = ss / 512;
        static const unsigned char basic[16] = { 0xA2, 0xA0, 0xD0, 0xEB, 0xE5, 0xB9, 0x33, 0x44,
                                                 0x87, 0xC0, 0x68, 0xB6, 0xB7, 0x26, 0x99, 0xC7 };
        memset(&k, 0, sizeof(k));
        k.ssize = ss;
        b = msec(&k, 0);
        mbr_entry(b, 0, 0xEE, 1, 0xFFFFFFFFUL, 0);
        b = msec(&k, 1);
        memcpy(b, "EFI PART", 8);
        memcpy(b + 0x38, "\x01\x02\x03\x04\x05\x06\x07\x08\x09\x0A\x0B\x0C\x0D\x0E\x0F\x10", 16);
        p32(b, 0x48, 2);
        p32(b, 0x50, 128);
        p32(b, 0x54, 128);
        b = msec(&k, 2);
        memcpy(b, basic, 16);
        memcpy(b + 16, "\x11\x11\x11\x11\x11\x11\x11\x11\x11\x11\x11\x11\x11\x11\x11\x11", 16);
        p32(b, 32, 2048 / per);
        p32(b, 40, 2048 / per + 100000UL / per - 1);
        memcpy(b + 56, "F\0A\0T\0" "3\0" "2\0", 10);
        memcpy(b + 128, basic, 16);
        memcpy(b + 128 + 16, "\x22\x22\x22\x22\x22\x22\x22\x22\x22\x22\x22\x22\x22\x22\x22\x22", 16);
        p32(b, 128 + 32, 200000UL / per);
        p32(b, 128 + 40, 200000UL / per + 400000UL / per - 1);
        p32(b, 256 + 36, 1);            /* a third entry beyond 2 TB, its low half the first's start */
        p32(b, 256 + 32, 2048 / per);
        memset(u, 0, sizeof(u));        /* D: is the third, whose start agrees with the first's in 32 bits; E: the second */
        u[0].disk = u[1].disk = 1;
        u[0].state = u[1].state = RDCU_US_PRESENT;
        u[0].lba = 2048;
        u[0].lba_hi = (unsigned char)per;
        u[1].lba = 200000UL;
        memcpy(b + 256, basic, 16);
        fat_boot(msec(&k, 2048 / per), 32, (unsigned)ss, "GPTFAT");
        ntfs_boot(&k, 200000UL / per);
        show(i ? "GPT, 4K sectors: FAT32 and NTFS" : "GPT, 512-byte sectors: FAT32 and NTFS", &k,
             8000000UL / per, u, 2);
        mfree(&k);
    }
    finish_sb("PART2");

    /* damaged $Volume records: no read outside the record or the attribute */
    ntfs_bad("NTFS $Volume intact", 0, "NTFS 3.1", "DATA");
    ntfs_bad("NTFS attribute offset 0xFFF8", 1, "NTFS", "");
    ntfs_bad("NTFS value offset 0xFFF0", 2, "NTFS 3.1", "");
    ntfs_bad("NTFS value outside its attribute", 3, "NTFS 3.1", "");
    ntfs_bad("NTFS value length of 32 bits", 4, "NTFS 3.1", "");
    ntfs_bad("NTFS update sequence offset 0xFFFE", 5, "NTFS 88.0", "DATX");
    ntfs_bad("NTFS attribute too short for a value", 6, "NTFS 3.1", "");
    ntfs_bad("NTFS no fixup", 7, "NTFS 88.0", "DATX");
    ntfs_bad("NTFS clusters of 1 << 17 sectors", 8, "NTFS", "");
    ntfs_bad("NTFS records of 1 << 16 bytes", 9, "NTFS", "");
    ntfs_bad("NTFS clusters given as 1 << 3", 10, "NTFS 3.1", "DATA");
    ntfs_bad("NTFS record size 1,024 only in 16 bits", 11, "NTFS", "");
    ntfs_bad("NTFS records of 2,048 bytes", 12, "NTFS", "");

    /* exFAT on the whole medium; a loop in the extended chain; no medium; not formatted */
    begin();
    memset(&k, 0, sizeof(k));
    k.ssize = 512;
    b = msec(&k, 0);
    b[0] = 0xEB;
    memcpy(b + 3, "EXFAT   ", 8);
    p32(b, 0x58, 0x800);
    p32(b, 0x60, 4);
    b[0x68] = 0;
    b[0x69] = 1;
    b[0x6C] = 9;
    b[0x6D] = 3;
    b[510] = 0x55;
    b[511] = 0xAA;
    b = msec(&k, 0x800 + (2 << 3));
    b[0] = 0x83;
    b[1] = 4;
    memcpy(b + 2, "U\0S\0B\0X\0", 8);
    show("exFAT on the whole medium", &k, 1000000UL, NULL, 0);
    mfree(&k);
    memset(&k, 0, sizeof(k));
    k.ssize = 512;
    b = msec(&k, 0);
    mbr_entry(b, 0, 0x05, 1000, 5000, 0);
    b = msec(&k, 1000);
    mbr_entry(b, 0, 0x06, 63, 400, 0);
    mbr_entry(b, 1, 0x05, 500, 1000, 0);
    b = msec(&k, 1500);
    mbr_entry(b, 0, 0x06, 63, 400, 0);
    mbr_entry(b, 1, 0x05, 500, 1000, 0);    /* its next is itself: the walk stops at its guard */
    show("an extended chain that loops", &k, 100000UL, NULL, 0);
    mfree(&k);
    memset(&k, 0, sizeof(k));
    k.ssize = 512;
    k.fail = 1;
    show("no medium", &k, 100000UL, NULL, 0);
    k.fail = 0;
    msec(&k, 0);
    show("not formatted", &k, 100000UL, NULL, 0);
    mfree(&k);
    finish_sb("PART3");
}
/* ---- LOGX (design record 0007, section 16): RDCU_FN_LOGX's image as rdculxf.c
   shows it ---- */

static unsigned char lximg[512];

static void lx_sink(void *ctx, const char *s, unsigned n)
{
    (void)ctx;
    append(s, n);
}

/* the header of an image of total bytes with entries entries at 64 */
static void lx_head(unsigned long total, unsigned long entries, unsigned long flags)
{
    memset(lximg, 0, sizeof(lximg));
    p32(lximg, 0, RDCU_LOGX_MAGIC);
    p32(lximg, 4, 1);
    p32(lximg, 8, 64);
    p32(lximg, 4 * RDCU_LOGX_H_TOTAL, total);
    p32(lximg, 4 * RDCU_LOGX_H_FLAGS, flags);
    p32(lximg, 4 * RDCU_LOGX_H_ENTRY, 48);
    p32(lximg, 4 * RDCU_LOGX_H_ENTRIES, entries);
    p32(lximg, 4 * RDCU_LOGX_H_AT, 64);
}

/* entry e: kind, offset, bytes, first, next, lost */
static void lx_entry(unsigned e, unsigned long kind, unsigned long off, unsigned long bytes, unsigned long first,
                     unsigned long next, unsigned long lost)
{
    unsigned o = 64 + 48 * e;
    p32(lximg, o + 4 * RDCU_LOGX_E_KIND, kind);
    p32(lximg, o + 4 * RDCU_LOGX_E_OFFSET, off);
    p32(lximg, o + 4 * RDCU_LOGX_E_BYTES, bytes);
    p32(lximg, o + 4 * RDCU_LOGX_E_FIRST, first);
    p32(lximg, o + 4 * RDCU_LOGX_E_NEXT, next);
    p32(lximg, o + 4 * RDCU_LOGX_E_LOST, lost);
}

static void group_logx(void)
{
    static const char text[] = "core: one\ndos: two\n";
    static const char partial[] = "a line\r\nno end";
    unsigned at, i;
    begin();
    /* the DOS driver's answer: the text and the counts */
    at = 64 + 2 * 48;
    lx_head(at + 20 + 28, 2, 0);
    lx_entry(0, RDCU_LOGX_K_TEXT, at, 19, 5, 7, 2);
    memcpy(lximg + at, text, 19);
    lx_entry(1, RDCU_LOGX_K_COUNTS, at + 20, 28, 0, 0, 0);
    for (i = 0; i < 7; i++) p32(lximg, at + 20 + 4 * i, i == 0 ? 16384UL : (unsigned long)(10 * i));
    CHECK(lx_show(lximg, at + 48, lx_sink, 0) == 0, "LOGX: the text and the counts held");
    /* shortened, a section of a kind the tool does not show, an empty text, a last line with no LF */
    at = 64 + 3 * 48;
    lx_head(at + 16 + 16, 3, RDCU_LOGX_F_CUT);
    lx_entry(0, RDCU_LOGX_K_TEXT, at, 0, 0, 0, 0);
    lx_entry(1, 3, at, 16, 0, 0, 0);
    lx_entry(2, RDCU_LOGX_K_TEXT, at + 16, 14, 1, 3, 0);
    memcpy(lximg + at + 16, partial, 14);
    CHECK(lx_show(lximg, at + 32, lx_sink, 0) == 0, "LOGX: shortened, another kind, no lines, no LF");
    /* what does not hold */
    lx_head(200, 2, 0);
    lx_entry(0, RDCU_LOGX_K_TEXT, 160, 50, 0, 1, 0);
    CHECK(lx_show(lximg, 200, lx_sink, 0) == 1, "LOGX: a section past the image");
    lx_head(4000, 1, 0);
    CHECK(lx_show(lximg, 200, lx_sink, 0) == 1, "LOGX: a total past the bytes returned");
    lx_head(200, 3, 0);
    CHECK(lx_show(lximg, 200, lx_sink, 0) == 1, "LOGX: a directory past the image");
    lx_head(200, 1, 0);
    p32(lximg, 4 * RDCU_LOGX_H_ENTRY, 40);
    CHECK(lx_show(lximg, 200, lx_sink, 0) == 1, "LOGX: an entry too short");
    lx_head(200, 1, 0);
    p32(lximg, 0, 0x12345678UL);
    CHECK(lx_show(lximg, 200, lx_sink, 0) == 1, "LOGX: another magic");
    CHECK(lx_show(lximg, 63, lx_sink, 0) == 1, "LOGX: below the header");
    /* the header alone, as the core answers 64 bytes: its directory's count kept, no directory */
    lx_head(64, 2, 0x01UL);
    p32(lximg, 4 * RDCU_LOGX_H_NEEDED, 16588UL);
    CHECK(lx_show(lximg, 64, lx_sink, 0) == 0, "LOGX: the header alone held");
    /* the counts at their largest */
    at = 64 + 48;
    lx_head(at + 28, 1, 0);
    lx_entry(0, RDCU_LOGX_K_COUNTS, at, 28, 0, 0, 0);
    for (i = 0; i < 7; i++) p32(lximg, at + 4 * i, 0xFFFFFFFFUL);
    CHECK(lx_show(lximg, at + 28, lx_sink, 0) == 0, "LOGX: the counts at their largest");
    finish_sb("LOGX");
}

int main(int argc, char **argv)
{
    int i;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-w")) writing = 1;
        else if (!expdir) expdir = argv[i];
        else outdir = argv[i];
    }
    if (!expdir) {
        printf("usage: tooltest EXPDIR [OUTDIR] [-w]\n");
        return 1;
    }
    trvec_run();
    group_status();
    group_tree();
    group_desc();
    group_big();
    group_units();
    group_guard();
    group_part();
    group_tbt();
    group_logx();
    group_call();
    group_ticks();
    printf("tooltest: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
