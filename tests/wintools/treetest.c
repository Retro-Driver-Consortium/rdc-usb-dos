/*
 * treetest.c - the host test of the USB Tree's list and its texts (design record 0024,
 * section 8): src/wintools/rdcutrls.c with the DOS tool's shared formatting, fed fixed
 * nodes and answers, each text compared with what it must be. Built for the build host
 * and as a 16-bit DOS program (TREETEST.EXE) for the guest. Exit code 0 when every check
 * passes. Usage: treetest [scratch-folder]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdcutrls.h"

static int checks, fails;

static void ck(int ok, const char *what)
{
    checks++;
    if (!ok) {
        fails++;
        printf("FAIL %s\n", what);
    }
}

static void ck_str(const char *got, const char *want, const char *what)
{
    checks++;
    if (strcmp(got, want)) {
        fails++;
        printf("FAIL %s\n  got:  [%s]\n  want: [%s]\n", what, got, want);
    }
}

static int has(const char *text, const char *part)
{
    return strstr(text, part) != NULL;
}

/* rdcutrls.c's memory, from malloc here, each request counted: the change check's copy
   must come through it, not from the C library's heap inside rdcutrls.c, whose segments
   move in Windows' real mode (record 0024, E12) */
static int allocs;
static unsigned long alloc_bytes;

void TL_FAR *tl_alloc(unsigned long n)
{
    allocs++;
    alloc_bytes += n;
    return malloc((size_t)n);
}

static void hc(struct rdcu_usbnode *n, unsigned char type, unsigned short id, unsigned long pciloc)
{
    memset(n, 0, sizeof(*n));
    n->type = RDCU_UN_HC;
    n->hctype = type;
    n->id = id;
    n->pciloc = pciloc;
    n->vid = 0x8086;
    n->pid = 0x7020;
    n->nports = 2;
    n->mmio = 0xC041;
    n->irq = 11;
}

static void port(struct rdcu_usbnode *n, unsigned char depth, unsigned char p, unsigned long st)
{
    memset(n, 0, sizeof(*n));
    n->type = RDCU_UN_PORT;
    n->depth = depth;
    n->port = p;
    n->id = (unsigned short)(RDCU_ID_PORT | p);
    n->portstatus = st;
}

static void dev(struct rdcu_usbnode *n, unsigned char depth, unsigned char p, unsigned short id,
                unsigned char driver, const char *product)
{
    memset(n, 0, sizeof(*n));
    n->type = RDCU_UN_DEV;
    n->depth = depth;
    n->port = p;
    n->id = id;
    n->driver = driver;
    n->vid = 0x46F4;
    n->pid = 0x0001;
    n->bcd = 0x0000;
    n->bcdusb = 0x0200;
    n->speed = 2;
    n->cls = 0;
    n->addr = (unsigned char)id;
    n->config = 1;
    n->maxpower = 100;
    n->iface_count = 1;
    n->portstatus = RDCU_PS_CONNECT | RDCU_PS_ENABLE | ((unsigned long)RDCU_PST_ACTIVE << RDCU_PS_STATE_SHIFT);
    strcpy(n->manuf, "QEMU");
    if (product) strcpy(n->product, product);
}

static void test_labels(void)
{
    char out[160];
    struct rdcu_usbnode n;
    hc(&n, RDCU_HCT_UHCI, RDCU_ID_HC, (0 << 8) | (1 << 3) | 2);
    node_label(out, sizeof(out), &n);
    ck_str(out, "UHCI controller 00:01.2", "label: a controller");
    port(&n, 1, 2, 0);
    node_label(out, sizeof(out), &n);
    ck_str(out, "Port 2: empty", "label: an empty port");
    dev(&n, 1, 3, 4, RDCU_UD_BOT, "QEMU USB HARDDRIVE");
    strcpy(n.letters, "DE");
    node_label(out, sizeof(out), &n);
    ck_str(out, "3: QEMU USB HARDDRIVE (D: E:)", "label: a stick with two letters");
    n.portstatus |= RDCU_PS_SAFE;
    node_label(out, sizeof(out), &n);
    ck_str(out, "3: QEMU USB HARDDRIVE (D: E:) - safe to remove", "label: a stopped stick");
    dev(&n, 2, 1, 5, RDCU_UD_KBD, NULL);
    node_label(out, sizeof(out), &n);
    ck_str(out, "1: USB Keyboard", "label: no product string, a driver kind");
    dev(&n, 2, 1, 5, RDCU_UD_NONE, NULL);
    n.cls = 0xFF;
    node_label(out, sizeof(out), &n);
    ck(has(out, "1: ") && has(out, " device"), "label: no product string, no driver: the class");
    /* a product string of the array's whole 40 characters, not zero-ended */
    dev(&n, 1, 1, 6, RDCU_UD_HUB, NULL);
    memset(n.product, 'P', sizeof(n.product));
    strcpy(n.serial, "SER");            /* the array after it, not empty */
    n.letters[0] = 0;
    node_label(out, sizeof(out), &n);
    ck(strlen(out) == 3 + 40, "label: a product string of 40 characters stops at the array's end");
}

static void test_colors(void)
{
    struct rdcu_usbnode n;
    hc(&n, RDCU_HCT_XHCI, RDCU_ID_HC, 0);
    ck(node_color(&n) == RGB(0, 0, 128), "colour: a controller");
    port(&n, 1, 1, 0);
    ck(node_color(&n) == RGB(128, 0, 0), "colour: a port");
    dev(&n, 1, 1, 1, RDCU_UD_UAS, "x");
    ck(node_color(&n) == RGB(0, 128, 0), "colour: storage");
    dev(&n, 1, 1, 1, RDCU_UD_TABLET, "x");
    ck(node_color(&n) == RGB(128, 0, 128), "colour: a tablet");
    dev(&n, 1, 1, 1, RDCU_UD_HUB, "x");
    ck(node_color(&n) == RGB(128, 128, 128), "colour: a hub");
    dev(&n, 1, 1, 1, RDCU_UD_VIDEO, "x");
    ck(node_color(&n) == RGB(255, 255, 255), "colour: another kind");
}

/* a controller with two root ports: port 1 a hub with a keyboard on its port 2 and an
   empty port 1, port 2 empty; then a second controller with a stick */
static void tree_a(void)
{
    nnodes = 0;
    hc(&nodes[nnodes++], RDCU_HCT_UHCI, RDCU_ID_HC | 0, 0x0A);
    nodes[nnodes - 1].depth = 0;
    dev(&nodes[nnodes++], 1, 1, 1, RDCU_UD_HUB, "QEMU USB Hub");
    port(&nodes[nnodes++], 2, 1, 0);
    dev(&nodes[nnodes++], 2, 2, 2, RDCU_UD_KBD, "QEMU USB Keyboard");
    port(&nodes[nnodes++], 1, 2, 0);
    hc(&nodes[nnodes++], RDCU_HCT_XHCI, RDCU_ID_HC | 1, 0x20);
    dev(&nodes[nnodes++], 1, 1, 3, RDCU_UD_BOT, "QEMU USB HARDDRIVE");
}

static void test_list(void)
{
    struct rdcu_usbnode n;
    port(&n, 1, 1, 0);
    ck(!listed(&n), "listed: an empty port in a normal state is not");
    port(&n, 1, 1, RDCU_PS_CONNECT);
    ck(listed(&n), "listed: a port with a connection is");
    port(&n, 1, 1, (unsigned long)RDCU_PST_CONNECTING << RDCU_PS_STATE_SHIFT);
    ck(listed(&n), "listed: a port connecting is");
    port(&n, 1, 1, (unsigned long)RDCU_PST_COMPANION << RDCU_PS_STATE_SHIFT);
    ck(listed(&n), "listed: a port handed to a companion is");
    hc(&n, 1, RDCU_ID_HC, 0);
    ck(listed(&n), "listed: a controller is");

    tree_a();
    tl_fill(1, 0);
    ck(nvis == 2 + 5, "list: the driver's entry, the disks', five nodes (two empty ports left out)");
    ck(vis[0] == V_DRIVER && vis[1] == V_DISKS, "list: the driver's entry first, the disks' second");
    ck(vis[2] == 0 && vis[3] == 1 && vis[4] == 3 && vis[5] == 5 && vis[6] == 6, "list: the nodes in their order");
    ck(vlines[2] == 0, "lines: a controller has none");
    ck(vlines[3] == 0, "lines: the hub, the controller's last listed child: no line below it");
    ck(vlines[4] == 0, "lines: the keyboard, the hub's last child");
    ck(vlines[6] == 0, "lines: the stick");
    ck(vis_key(0) == 0xFFFE && vis_key(1) == 0xFFFF, "key: the two fixed entries");
    ck(vis_key(2) == (0x4000 | RDCU_ID_HC), "key: a controller's");
    ck(vis_key(3) == 1 && vis_key(-1) == 0 && vis_key(nvis) == 0, "key: a device's id; none outside the list");
    nnodes = 0;                         /* a connecting port: keyed by its parent and number */
    hc(&nodes[nnodes++], 1, RDCU_ID_HC, 0);
    port(&nodes[nnodes++], 1, 2, 1);
    nodes[1].parent = RDCU_ID_HC;
    tl_fill(0, 0);
    ck(nvis == 3 && vis_key(2) == (0x1000000UL | ((unsigned long)RDCU_ID_HC << 8) | 2),
       "key: a port's, by its parent and its number");
    nodes[1].id = (unsigned short)(RDCU_ID_PORT | 7);
    ck(vis_key(2) == (0x1000000UL | ((unsigned long)RDCU_ID_HC << 8) | 2), "key: a port's, its place in the answer moved");
    tree_a();
    tl_fill(0, 0);
    ck(nvis == 1 + 5 && vis[1] == 0, "list: no disks' entry where asked so");
    tl_fill(1, 1);
    ck(nvis == 1 && vis[0] == V_DRIVER, "list: away, the driver's entry alone");

    /* a hub with two children: the first child's line goes on below it */
    nnodes = 0;
    hc(&nodes[nnodes++], 1, RDCU_ID_HC, 0);
    dev(&nodes[nnodes++], 1, 1, 1, RDCU_UD_HUB, "Hub");
    dev(&nodes[nnodes++], 2, 1, 2, RDCU_UD_KBD, "Kbd");
    dev(&nodes[nnodes++], 2, 2, 3, RDCU_UD_MOUSE, "Mouse");
    dev(&nodes[nnodes++], 1, 2, 4, RDCU_UD_BOT, "Stick");
    tl_fill(1, 0);
    ck(vlines[3] == 1, "lines: the hub, with a sibling below: level 0's line");
    ck(vlines[4] == 3, "lines: the hub's first child: its own level and the hub's");
    ck(vlines[5] == 1, "lines: the hub's last child: the hub's level only");
    ck(vlines[6] == 0, "lines: the controller's last child");
    /* a hub chain seven deep */
    nnodes = 0;
    hc(&nodes[nnodes++], 1, RDCU_ID_HC, 0);
    {
        int d;
        for (d = 1; d <= 7; d++) dev(&nodes[nnodes++], (unsigned char)d, 1, (unsigned short)d, RDCU_UD_HUB, "Hub");
    }
    tl_fill(0, 0);
    ck(nvis == 9 && vis_depth(8) == 7, "list: a chain seven deep");
    ck(vlines[8] == 0, "lines: a chain of last children has none");
}

static void test_changed(void)
{
    tree_a();
    tl_forget();
    ck(tl_changed(), "change: the first answer");
    ck(!tl_changed(), "change: the same answer again");
    /* a stick taken out and another of the same kind at the same place, the fields
       WINUSB summed all the same (record 0024, U1) */
    strcpy(nodes[6].product, "Other Stick");
    nodes[6].vid = 0x1234;
    ck(tl_changed(), "change: another device of the same kind at the same place");
    ck(!tl_changed(), "change: and not again");
    nodes[6].serial[3] = 'X';
    ck(tl_changed(), "change: one byte of a serial number");
    nnodes--;
    ck(tl_changed(), "change: a node fewer");
    nnodes = 0;
    ck(tl_changed(), "change: no node");
    ck(!tl_changed(), "change: still none");
    tl_forget();
    ck(tl_changed(), "change: after forgetting");
    ck(allocs == 1, "change: its copy taken once, by tl_alloc");
    ck(alloc_bytes == (unsigned long)MAXNODES * sizeof(struct rdcu_usbnode),
       "change: tl_alloc asked for the whole copy, MAXNODES nodes");
}

static void test_details(void)
{
    char buf[2048];
    struct sbuf s;
    struct rdcu_usbnode n;
    hc(&n, RDCU_HCT_EHCI, RDCU_ID_HC, (0 << 8) | (4 << 3) | 7);
    sb_init(&s, buf, sizeof(buf));
    tl_detail_hc(&s, &n);
    ck(has(buf, "EHCI host controller\r\n\r\n"), "hc: the heading");
    ck(has(buf, "PCI ID:\t8086:7020\r\n"), "hc: the PCI ids");
    ck(has(buf, "PCI location:\tbus 0, device 4, function 7\r\n"), "hc: the place");
    ck(has(buf, "Registers:\t0000C040\r\n"), "hc: the registers, the low bits masked");
    ck(has(buf, "Interrupt line:\tIRQ 11\r\n"), "hc: the interrupt line");
    ck(!has(buf, "handled") && !has(buf, "Errors"), "hc: no count the driver does not keep");
    ck(has(buf, "Root ports:\t2\r\n"), "hc: the ports");
    n.irq = 0xFF;
    n.nports = 0;
    sb_init(&s, buf, sizeof(buf));
    tl_detail_hc(&s, &n);
    ck(has(buf, "Interrupt line:\tnone (polled)\r\n"), "hc: no line");
    ck(!has(buf, "Root ports:"), "hc: no count when the interface returns zero");
    n.irq = 0;
    sb_init(&s, buf, sizeof(buf));
    tl_detail_hc(&s, &n);
    ck(has(buf, "none (polled)"), "hc: line 0, the timer's");

    port(&n, 1, 2, RDCU_PS_CONNECT | RDCU_PS_POWER | RDCU_PS_OVERCURRENT);
    sb_init(&s, buf, sizeof(buf));
    tl_detail_port(&s, &n);
    ck(has(buf, "Port 2\r\n\r\nState:\t"), "port: the heading");
    ck(has(buf, "Status:\tconnected powered OVERCURRENT \r\n"), "port: the status bits");

    dev(&n, 2, 3, 7, RDCU_UD_BOT, "QEMU USB HARDDRIVE");
    strcpy(n.serial, "1-0000:00:01.2-3");
    strcpy(n.letters, "D");
    n.slot = 2;
    n.nports = 0;
    sb_init(&s, buf, sizeof(buf));
    tl_detail_dev(&s, &n);
    ck(has(buf, "QEMU QEMU USB HARDDRIVE\r\n\r\n"), "dev: the maker and the product");
    ck(has(buf, "Vendor ID:\t46F4\r\n") && has(buf, "Product ID:\t0001\r\n"), "dev: the ids");
    ck(has(buf, "Serial number:\t1-0000:00:01.2-3\r\n"), "dev: the serial number");
    ck(has(buf, "USB version:\t2.00\r\n"), "dev: the USB version");
    ck(has(buf, "Port:\t3, tier 2\r\n"), "dev: the place");
    ck(has(buf, "Address:\t7, xHCI slot 2\r\n"), "dev: the address and the slot");
    ck(has(buf, "Power:\t100 mA, configuration 1\r\n"), "dev: the power");
    ck(has(buf, "Drive letters:\tD: \r\n"), "dev: the letters");
    ck(!has(buf, "Hub ports") && !has(buf, "Transfers") && !has(buf, "safe to remove"), "dev: nothing not given");
    ck(tl_ejectable(&n), "dev: a stick can be stopped");
    n.portstatus |= RDCU_PS_SAFE;
    ck(!tl_ejectable(&n), "dev: not once stopped");
    sb_init(&s, buf, sizeof(buf));
    tl_detail_dev(&s, &n);
    ck(has(buf, "State:\tsafe to remove\r\n"), "dev: the stopped state");
    n.addr = 0;
    n.slot = 0;
    sb_init(&s, buf, sizeof(buf));
    tl_detail_dev(&s, &n);
    ck(!has(buf, "Address") && has(buf, "Port:\t3, tier 2\r\nPower:\t100 mA"), "dev: no line for an address not given");
    n.driver = RDCU_UD_KBD;
    n.portstatus &= ~RDCU_PS_SAFE;
    ck(!tl_ejectable(&n), "dev: a keyboard cannot be stopped");
    hc(&n, 1, RDCU_ID_HC, 0);
    n.driver = RDCU_UD_BOT;
    ck(!tl_ejectable(&n), "dev: a node that is not a device cannot be stopped");
}

/* a keyboard's descriptors as RDCU_FN_USBDESC gives them: each after its length */
static unsigned put_blob(unsigned char *b, const unsigned char *d, unsigned dn, const unsigned char *c,
                         unsigned cn, unsigned bos)
{
    unsigned o = 0;
    b[o++] = (unsigned char)dn;
    b[o++] = (unsigned char)(dn >> 8);
    memcpy(b + o, d, dn);
    o += dn;
    b[o++] = (unsigned char)cn;
    b[o++] = (unsigned char)(cn >> 8);
    memcpy(b + o, c, cn);
    o += cn;
    b[o++] = (unsigned char)bos;
    b[o++] = 0;
    return o;
}

static const unsigned char kbd_dev[18] = { 18, 1, 0x00, 0x02, 0, 0, 0, 8, 0x27, 0x06, 0x01, 0x00,
                                            0x00, 0x00, 1, 4, 11, 1 };
static const unsigned char kbd_cfg[34] = { 9, 2, 34, 0, 1, 1, 6, 0xA0, 50,
                                            9, 4, 0, 0, 1, 3, 1, 1, 0,
                                            9, 0x21, 0x11, 0x01, 0, 1, 0x22, 63, 0,
                                            7, 5, 0x81, 3, 8, 0, 7 };

static void test_descriptors(void)
{
    static char buf[4096];
    static unsigned char blob[512];
    struct sbuf s;
    unsigned n = put_blob(blob, kbd_dev, 18, kbd_cfg, 34, 0);
    sb_init(&s, buf, sizeof(buf));
    sb_printf(&s, "head\r\n");
    tl_descriptors(&s, blob, n);
    ck(!strncmp(buf, "head\r\n", 6), "desc: written after what the details held");
    ck(has(buf, "bcdUSB") && has(buf, "idVendor") && has(buf, "0627"), "desc: the device descriptor decoded");
    ck(has(buf, "bNumInterfaces") && has(buf, "bEndpointAddress"), "desc: the configuration decoded");
    ck(has(buf, "No BOS descriptor read by the driver."), "desc: no BOS");
    ck(s.len == strlen(buf) && s.p == buf + s.len, "desc: the text buffer's length kept");
    ck(!has(buf, "[cut:"), "desc: no cut mark where it fits");
    /* the answer said longer than it is */
    n = put_blob(blob, kbd_dev, 18, kbd_cfg, 34, 0);
    blob[20] = 200;
    sb_init(&s, buf, sizeof(buf));
    tl_descriptors(&s, blob, n - 2);
    ck(has(buf, "(200 bytes said, 34 in the answer)"), "desc: a length past the answer said");
    ck(has(buf, "(the answer ends at byte 56)"), "desc: the answer's end said");
    /* the pane full: the decoders' visible cut mark */
    n = put_blob(blob, kbd_dev, 18, kbd_cfg, 34, 0);
    sb_init(&s, buf, 300);
    tl_descriptors(&s, blob, n);
    ck(has(buf, TR_CUT_MARK), "desc: a pane too small ends with the cut mark");
    ck(strlen(buf) < 300 && s.len == strlen(buf), "desc: held to the pane");
    /* nothing left in the pane */
    sb_init(&s, buf, 1);
    tl_descriptors(&s, blob, n);
    ck(buf[0] == 0 && s.len == 0, "desc: a full pane left as it is");
}

static void test_log(void)
{
    static char out[200];
    static unsigned char big[1000];
    unsigned n, i;
    n = tl_log(out, sizeof(out), (const unsigned char *)"one\r\ntwo\nthree", 14);
    ck_str(out, "one\r\ntwo\r\nthree", "log: CR taken out, LF made CR LF");
    ck(n == strlen(out), "log: its length");
    for (i = 0; i < sizeof(big); i++) big[i] = (unsigned char)(i % 10 == 9 ? '\n' : 'a' + i % 10);
    n = tl_log(out, sizeof(out), big, sizeof(big));
    ck(n < sizeof(out) - 3 && n == strlen(out), "log: a long log held to the pane");
    ck(out[n - 1] == '\n' && out[n - 2] == '\r', "log: its tail kept, the last line end there");
    n = tl_log(out, 4, big, sizeof(big));
    ck(n == 0 && out[0] == 0, "log: a pane too small for any of it");
}

static void test_report(const char *dir)
{
    char path[260], got[200];
    FILE *f;
    size_t k;
    sprintf(path, "%s/treetest.tmp", dir ? dir : ".");
    f = fopen(path, "wb");
    ck(f != NULL, "report: the scratch file made");
    if (!f) return;
    tl_put_text(f, "Vendor ID:\t46F4\r\nA:\tB\r\n");
    fclose(f);
    f = fopen(path, "rb");
    k = fread(got, 1, sizeof(got) - 1, f);
    fclose(f);
    remove(path);
    got[k] = 0;
    ck_str(got, "Vendor ID:        46F4\r\nA:                B\r\n", "report: the values in one column");
}

static void test_eject(void)
{
    char out[200];
    ck(tl_eject_text(out, sizeof(out), RDCU_E_OK, 3, 1) == 1, "eject: made, removable");
    ck_str(out, "Device 3 can now be removed safely.", "eject: made, said");
    ck(tl_eject_text(out, sizeof(out), RDCU_E_NODEV, 3, 1) == 0, "eject: gone");
    ck_str(out, "Device 3 went before it was stopped; data not yet on it may be lost.", "eject: went before it was stopped");
    tl_eject_text(out, sizeof(out), RDCU_E_NODEV, 3, 0);
    ck_str(out, "No such device.", "eject: no such device");
    tl_eject_text(out, sizeof(out), RDCU_E_BADFN, 3, 1);
    ck_str(out, "Device 3 is not a storage device.", "eject: not storage");
    tl_eject_text(out, sizeof(out), RDCU_E_DENIED, 3, 1);
    ck_str(out, "Device 3 is not stopped: a BIOS disk the driver serves is on it.", "eject: a BIOS disk on it");
    ck(tl_eject_text(out, sizeof(out), RDCU_E_IO, 3, 1) == 0 && has(out, "Flush failed") && has(out, "Do not remove it"),
       "eject: a flush failed, part of it maybe stopped");
    tl_eject_text(out, sizeof(out), RDCU_E_AWAY, 3, 1);
    ck_str(out, "Windows has the USB controllers.", "eject: away");
    tl_eject_text(out, sizeof(out), RDCU_E_BUSY, 3, 1);
    ck_str(out, "The driver is busy; try again.", "eject: busy");
    tl_eject_text(out, sizeof(out), 42, 3, 1);
    ck_str(out, "The driver refused the call (error 42).", "eject: another answer");
    ck(tl_eject_text(out, sizeof(out), TL_EJ_GUARD | GUARD_BOOT, 3, 1) == 0, "eject: the guard, not removable");
    ck(has(out, "Device 3 is not stopped: ") && strlen(out) > 26, "eject: the guard's reason said");
    tl_eject_text(out, 20, RDCU_E_OK, 3, 1);
    ck(strlen(out) == 19, "eject: held to the buffer");
    ck(tl_flush_step(1, 1) == 0, "flush: both made, the device stopped");
    ck(tl_flush_step(0, 1) == (TL_EJ_NOFLUSH | 1), "flush: the disk reset not made, nothing sent");
    ck(tl_flush_step(1, 0) == (TL_EJ_NOFLUSH | 2), "flush: the commit not made, nothing sent");
    ck(tl_flush_step(0, 0) == (TL_EJ_NOFLUSH | 3), "flush: neither made, nothing sent");
    ck(tl_eject_text(out, sizeof(out), TL_EJ_NOFLUSH | 1, 3, 1) == 0, "flush: the reset not made, not removable");
    ck_str(out, "Device 3 is not stopped: DOS's disk reset could not be made, so what DOS holds for it may not be written.",
           "flush: the reset not made, said");
    tl_eject_text(out, sizeof(out), TL_EJ_NOFLUSH | 2, 3, 1);
    ck_str(out, "Device 3 is not stopped: the disk cache's commit could not be made, so what the cache holds for it may not be written.",
           "flush: the commit not made, said");
    tl_eject_text(out, sizeof(out), TL_EJ_NOFLUSH | 3, 3, 1);
    ck(has(out, "DOS's disk reset and the disk cache's commit") && has(out, "DOS or the cache"), "flush: neither made, said");
    ck_str(tl_report_said(0, 0), "Report saved.", "report: saved where nothing failed");
    ck(has(tl_report_said(1, 0), "incomplete"), "report: a write failed, incomplete");
    ck(has(tl_report_said(0, 1), "incomplete"), "report: the close failed, incomplete");
}

/* a fake real-mode interrupt and driver: which interrupts fail, what was asked, in order */
static int fail_mask, calls_n, ejects;
static unsigned asked[8];
static unsigned boot_dl = 3;
static int fake_intr(int n, unsigned ax, unsigned bx, unsigned dx, unsigned *dxout)
{
    (void)bx;
    (void)dx;
    if (calls_n < 8) asked[calls_n] = (unsigned)n << 8 | (ax >> 8);
    calls_n++;
    if ((fail_mask & 1) && ax == 0x0D00) return 0;
    if ((fail_mask & 2) && ax == 0x4A10) return 0;
    if ((fail_mask & 4) && ax == 0x3305) {     /* not made, a DX left behind all the same */
        if (dxout) *dxout = boot_dl;
        return 0;
    }
    if (dxout) *dxout = boot_dl;
    return 1;
}
static int fake_eject(unsigned dev)
{
    ejects++;
    return dev == 3 ? RDCU_E_OK : RDCU_E_NODEV;
}

static void test_paths(const char *dir)
{
    char path[260];
    FILE *f;
    int m;
    fail_mask = 0;
    ck(tl_boot_drive(fake_intr) == 2, "path: the boot drive C: from DL 3");
    fail_mask = 4;
    ck(tl_boot_drive(fake_intr) == -1, "path: the boot drive's interrupt not made: not known");
    for (m = 0; m < 4; m++) {
        fail_mask = m;
        calls_n = ejects = 0;
        if (m == 0) {
            ck(tl_eject_seq(fake_intr, fake_eject, 3) == RDCU_E_OK && ejects == 1, "path: both made, the device stopped");
            ck(calls_n == 2 && asked[0] == 0x2100 + 0x0D && asked[1] == 0x2F00 + 0x4A,
               "path: the disk reset first, the cache's commit after it");
        } else {
            ck(tl_eject_seq(fake_intr, fake_eject, 3) == (TL_EJ_NOFLUSH | m) && ejects == 0,
               m == 1 ? "path: the reset not made, no stop sent" : m == 2 ? "path: the commit not made, no stop sent"
                                                                : "path: neither made, no stop sent");
        }
    }
    sprintf(path, "%s/treetest.tmp", dir ? dir : ".");
    f = fopen(path, "wb");
    ck(f != NULL && strcmp(tl_report_end(f), "Report saved.") == 0, "path: a report written and closed, saved");
    f = fopen(path, "rb");              /* a write to a file open for reading fails */
    if (f) fputc('x', f);
    ck(f != NULL && has(tl_report_end(f), "incomplete"), "path: a report whose write failed, incomplete");
    remove(path);
}

int main(int argc, char **argv)
{
    test_labels();
    test_colors();
    test_list();
    test_changed();
    test_details();
    test_descriptors();
    test_log();
    test_report(argc > 1 ? argv[1] : NULL);
    test_eject();
    test_paths(argc > 1 ? argv[1] : NULL);
    printf("treetest: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
