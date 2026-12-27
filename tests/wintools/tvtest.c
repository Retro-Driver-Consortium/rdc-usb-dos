/* Host test of the shared Tree views on a model driver (design record 0043, section 7). */
#include "rdcutrvw.h"
#include <stdlib.h>
#include <string.h>

static int checks, fails;
static int errors[256], boot = 1, step_count, reset_ok = 1, commit_ok = 1, raw_reads;
static unsigned steps[8];
static unsigned long tree_len, pointer_speed = 125, speed_reply, speed_arg;
static unsigned speed_calls, tree_calls;
static int use_speed_reply;
static unsigned char data[32768], pb[64], mbr[512];
static struct rdcu_usbnode tree[4];
static struct rdcu_diskinfo disk;
static struct rdcu_unit unit;
static struct rdcu_info info;
static struct rdcu_hc hc;
static struct rdcu_input input;
static struct rdcu_biosmap biosmap;
static char text[14000], report[22000];

static void ck(int ok, const char *what)
{
    checks++;
    if (!ok) {
        fails++;
        printf("FAIL %s\n", what);
    }
}

static void has(const char *s, const char *part)
{
    ck(strstr(s, part) != NULL, part);
}

void TL_FAR *tl_alloc(unsigned long n)
{
    return malloc((size_t)n);
}

static void record(unsigned op)
{
    if (step_count < (int)(sizeof(steps) / sizeof(steps[0]))) steps[step_count] = op;
    step_count++;
}

static int intr(int n, unsigned ax, unsigned bx, unsigned dx, unsigned *out)
{
    (void)dx;
    if (n == 0x21 && ax == 0x3305 && out) {
        record(ax);
        *out = (unsigned)boot;
        return 1;
    }
    if (n == 0x21 && ax == 0x0D00) {
        record(ax);
        return reset_ok;
    }
    if (n == 0x2F && ax == 0x4A10 && bx == 1) {
        record(ax);
        return commit_ok;
    }
    return 0;
}

static int call(unsigned fn, unsigned long a0, unsigned long a1, unsigned long a2, unsigned long *len)
{
    static const unsigned char desc[] = {
        18, 0, 18, 1, 0, 2, 0, 0, 0, 64, 0x34, 0x12, 0x78, 0x56, 0, 1, 0, 0, 0, 1,
        9, 0, 9, 2, 9, 0, 0, 1, 0, 0x80, 50, 0, 0
    };
    static const char log[] = "old line\r\nlast line\n";
    const void *p;
    unsigned size;
    unsigned long reported;
    struct reply { unsigned fn; const void *p; unsigned size; };
    static const struct reply replies[] = {
        {RDCU_FN_INFO, &info, sizeof(info)}, {RDCU_FN_HCS, &hc, sizeof(hc)},
        {RDCU_FN_INPUT, &input, sizeof(input)}, {RDCU_FN_BIOSMAP, &biosmap, sizeof(biosmap)},
        {RDCU_FN_USBTREE, tree, sizeof(tree)}, {RDCU_FN_DISKS, &disk, sizeof(disk)},
        {RDCU_FN_UNITS, &unit, sizeof(unit)}, {RDCU_FN_USBDESC, desc, sizeof(desc)},
        {RDCU_FN_LOG, log, sizeof(log) - 1}
    };
    unsigned i;
    if (fn == RDCU_FN_USBEJECT) record(a0 == 7 ? fn : 0);
    if (fn == RDCU_FN_USBTREE) tree_calls++;
    if (fn == RDCU_FN_SETOPT) {
        speed_calls++;
        speed_arg = a1;
        if (a0 != RDCU_OPT_SPEED || a2 || !len) return RDCU_E_BADFN;
        if (errors[fn]) return errors[fn];
        if (a1 != RDCU_OPT_ASK) {
            if (a1 < RDCU_OPT_SPEEDMIN || a1 > RDCU_OPT_SPEEDMAX) return RDCU_E_IO;
            pointer_speed = a1;
        }
        *len = use_speed_reply ? speed_reply : pointer_speed;
        return RDCU_E_OK;
    }
    if (fn < sizeof(errors) / sizeof(errors[0]) && errors[fn]) return errors[fn];
    if (fn == RDCU_FN_USBEJECT) return RDCU_E_OK;
    if (fn == RDCU_FN_RAWREAD) {
        raw_reads++;
        if (a0 != disk.index || a1 || a2 != 1 || tv.datalen < sizeof(mbr)) return RDCU_E_IO;
        memcpy(data, mbr, sizeof(mbr));
        *len = sizeof(mbr);
        return RDCU_E_OK;
    }
    for (i = 0; i < sizeof(replies) / sizeof(replies[0]); i++)
        if (replies[i].fn == fn) break;
    if (i == sizeof(replies) / sizeof(replies[0])) return RDCU_E_BADFN;
    p = replies[i].p;
    size = replies[i].size;
    memset(data, 0, tv.datalen);
    memcpy(data, p, size > tv.datalen ? tv.datalen : size);
    reported = size;
    if (fn == RDCU_FN_USBTREE) reported = tree_len;
    if (fn == RDCU_FN_UNITS) reported |= 3UL << 16;
    *len = reported;
    return RDCU_E_OK;
}

static void model(void)
{
    const unsigned part = 446;
    tv.call = call;
    tv.intr = intr;
    tv.data = data;
    tv.datalen = sizeof(data);
    tv.pb = pb;
    tv.have_usb = 1;
    pb[RDCU_PB_VERSION] = 7;
    tree[0].type = RDCU_UN_HC;
    tree[0].hctype = RDCU_HCT_UHCI;
    tree[0].nports = 2;
    tree[0].vid = 0x8086;
    tree[0].pid = 0x7020;
    tree[1].type = RDCU_UN_PORT;
    tree[1].port = 1;
    tree[1].depth = 1;
    tree[1].portstatus = RDCU_PS_CONNECT;
    tree[2].type = RDCU_UN_DEV;
    tree[2].depth = 2;
    tree[2].port = 1;
    tree[2].id = 7;
    tree[2].driver = RDCU_UD_BOT;
    strcpy(tree[2].product, "Model stick");
    strcpy(tree[2].letters, "D");
    tree_len = 3 * sizeof(tree[0]);
    hc.type = RDCU_HCT_UHCI;
    hc.state = RDCU_HC_SERVED;
    hc.vid = 0x8086;
    hc.did = 0x7020;
    hc.ehci = 0xFF;
    input.pointers = 1;
    input.speed = 125;
    disk.kind = 3;
    disk.present = 1;
    disk.ssize = sizeof(mbr);
    disk.sectors_lo = 2048;
    disk.usbdev = 7;
    strcpy(disk.model, "Model disk");
    strcpy(disk.letters, "D");
    unit.type = RDCU_UT_FIXED;
    unit.state = RDCU_US_PRESENT;
    unit.part = 1;
    unit.lba = 1;
    unit.sectors = 100;
    mbr[part + 4] = 0x06;
    mbr[part + 8] = 1;
    mbr[part + 12] = 100;
    mbr[510] = 0x55;
    mbr[511] = 0xAA;
}

static void views(void)
{
    struct sbuf s;
    unsigned len;
    char short_label[8];
    memset(short_label, '!', sizeof(short_label));
    node_label(short_label, sizeof(short_label) - 1, &tree[2]);
    ck(!strcmp(short_label, "1: Mod") && short_label[7] == '!', "node label fits the space after a prefix");
    ck(tv_fetch() && nnodes == 3 && !tv_fetch(), "first tree then same tree");
    tree[2].pid++;
    ck(tv_fetch() && !tv_fetch(), "replacement at same place");

    tv.datalen = (unsigned)(tree_len + 1);
    tree_len += 1000;
    ck(tv_fetch() && nnodes == 3 && !tv_fetch(), "over-long answer bounded");
    sb_init(&s, text, sizeof(text));
    tv_tree_said(&s);
    has(text, "longer than the buffer");
    tv.datalen = sizeof(data);
    tree_len = 3 * sizeof(tree[0]) + 1;
    ck(tv_fetch() && nnodes == 3, "partial entry skipped");
    sb_init(&s, text, sizeof(text));
    tv_tree_said(&s);
    has(text, "ends inside an entry");
    errors[RDCU_FN_USBTREE] = RDCU_E_SMALL;
    ck(tv_fetch() && nnodes == 0 && !tv_fetch(), "small buffer refusal changes once");
    sb_init(&s, text, sizeof(text));
    tv_tree_said(&s);
    has(text, "tree does not fit");
    errors[RDCU_FN_USBTREE] = RDCU_E_BUSY;
    ck(tv_fetch() && nnodes == 0, "busy refusal changes error even without nodes");
    sb_init(&s, text, sizeof(text));
    tv_tree_said(&s);
    has(text, "refused the tree (error 5)");
    errors[RDCU_FN_USBTREE] = 0;
    tree_len--;
    ck(tv_fetch(), "tree recovered");

    tl_fill(1, 0);
    ck(nvis == 5, "driver, disks, controller, port and device");
    sb_init(&s, text, sizeof(text)); tv_details(&s, -1);
    ck(!text[0], "out-of-range selection");
    vis[4] = -3;
    tv_details(&s, 4);
    vis[4] = nnodes;
    tv_details(&s, 4);
    ck(!text[0], "invalid node indexes are ignored");
    vis[4] = 2;
    tv_details(&s, 0);
    has(text, "The driver and its controllers");
    has(text, "UHCI 8086:7020");
    has(text, "BIOS disks this driver serves");
    has(text, "1 pointing device(s)");
    has(text, "125 percent");
    sb_init(&s, text, sizeof(text)); tv_details(&s, 1);
    has(text, "Disk 0: Model disk");
    has(text, "Partition table: MBR");
    has(text, "FAT16");
    ck(raw_reads > 0, "partition read reaches driver");
    sb_init(&s, text, sizeof(text)); tv_details(&s, 2);
    has(text, "8086");
    sb_init(&s, text, sizeof(text)); tv_details(&s, 3);
    has(text, "Port 1");
    sb_init(&s, text, sizeof(text)); tv_details(&s, 4);
    has(text, "Model stick");
    has(text, "Model disk");
    has(text, "No BOS descriptor");

    errors[RDCU_FN_USBDESC] = RDCU_E_SMALL;
    sb_init(&s, text, sizeof(text)); tv_details(&s, 4);
    has(text, "descriptors do not fit");
    errors[RDCU_FN_USBDESC] = RDCU_E_IO;
    sb_init(&s, text, sizeof(text)); tv_details(&s, 4);
    has(text, "refused the descriptors (error 3)");
    errors[RDCU_FN_USBDESC] = 0;

    errors[RDCU_FN_DISKS] = RDCU_E_BUSY;
    sb_init(&s, text, sizeof(text)); tv_show_disks(&s);
    has(text, "refused its disks (error 5)");
    has(text, "No disks.");
    errors[RDCU_FN_DISKS] = 0;
    errors[RDCU_FN_INFO] = RDCU_E_IO;
    sb_init(&s, text, sizeof(text)); tv_show_driver(&s);
    has(text, "refused its status (error 3)");
    errors[RDCU_FN_INFO] = 0;
    tv.pb = NULL;
    tv.away = 1;
    sb_init(&s, text, sizeof(text)); tv_show_driver(&s);
    has(text, "refused its status");
    ck(!strstr(text, "386 enhanced mode"), "missing public block does not imply a driver state");
    tv.pb = pb;
    tv.away = 0;
    errors[RDCU_FN_HCS] = errors[RDCU_FN_BIOSMAP] = errors[RDCU_FN_INPUT] = errors[RDCU_FN_TBTREE] = RDCU_E_IO;
    sb_init(&s, text, sizeof(text)); tv_show_driver(&s);
    has(text, "refused its controllers");
    has(text, "refused its BIOS disks");
    has(text, "refused its input devices");
    has(text, "refused its Thunderbolt and USB4 view");
    tv.away = 1;
    sb_init(&s, text, sizeof(text)); tv_show_driver(&s);
    has(text, "386 enhanced mode");
    ck(strstr(text, "refused its controllers") == NULL, "away suppresses controller refusal");
    pb[RDCU_PB_STATE] = RDCU_ST_ASIDE;
    sb_init(&s, text, sizeof(text)); tv_show_driver(&s);
    has(text, "stands aside");
    pb[RDCU_PB_STATE] = 0;
    tv.away = 0;
    memset(errors, 0, sizeof(errors));

    ck(tv_log(text, sizeof(text), &len) == RDCU_E_OK && len == strlen(text) &&
       !strcmp(text, "old line\r\nlast line\r\n"), "log and line endings");
    ck(tv_log(text, 36, &len) == RDCU_E_OK && len == strlen(text) &&
       strstr(text, "last line\r\n") && !strstr(text, "old line"), "log tail");
    errors[RDCU_FN_LOG] = RDCU_E_BUSY;
    ck(tv_log(text, sizeof(text), &len) == RDCU_E_BUSY && len == strlen(text), "refused log return and length");
    has(text, "refused its log (error 5)");
    errors[RDCU_FN_LOG] = 0;
}

static void eject(void)
{
    tv.pb = NULL;
    step_count = 0;
    ck(tv_eject(7, text, sizeof(text)) == -1 && step_count == 0, "missing public block prevents eject");
    tv.pb = pb;
    boot = 4;
    step_count = 0;
    ck(tv_eject(7, text, sizeof(text)) == 0 && step_count == 1 && steps[0] == 0x3305, "guard refuses boot disk");
    has(text, "holds the drive DOS started from");
    boot = 0;
    step_count = 0;
    ck(tv_eject(7, text, sizeof(text)) == 0 && step_count == 1, "guard refuses unknown boot drive");
    has(text, "drive DOS started from is not known");
    boot = 1;
    step_count = 0;
    ck(tv_eject(7, text, sizeof(text)) == 1, "safe removal");
    ck(step_count == 4 && steps[0] == 0x3305 && steps[1] == 0x0D00 &&
       steps[2] == 0x4A10 && steps[3] == RDCU_FN_USBEJECT, "boot drive, reset, commit, then eject");
    has(text, "can now be removed safely");
    commit_ok = 0;
    step_count = 0;
    ck(tv_eject(7, text, sizeof(text)) == 0 && step_count == 3, "commit failure prevents eject");
    has(text, "disk cache's commit could not be made");
    commit_ok = 1;
    reset_ok = 0;
    step_count = 0;
    ck(tv_eject(7, text, sizeof(text)) == 0 && step_count == 3, "reset failure prevents eject");
    has(text, "disk reset could not be made");
    reset_ok = 1;
    errors[RDCU_FN_USBEJECT] = RDCU_E_IO;
    ck(tv_eject(7, text, sizeof(text)) == 0, "driver refused eject");
    has(text, "Flush failed");
    errors[RDCU_FN_USBEJECT] = 0;
    errors[RDCU_FN_UNITS] = RDCU_E_IO;
    step_count = 0;
    ck(tv_eject(7, text, sizeof(text)) == -1 && step_count == 0, "refused units abort guard and eject");
    has(text, "refused its disks or its units");
    errors[RDCU_FN_UNITS] = 0;
}

static void mouse_speed(void)
{
    struct tv_speed speed;
    tv.pb = NULL;
    ck(!tv_speed_open(&speed) && speed_calls == 0, "no speed query without a driver");
    tv.pb = pb;
    pb[RDCU_PB_VERSION] = 3;
    ck(!tv_speed_open(&speed) && speed_calls == 0, "interface 0.3 blocks the dialog");
    pb[RDCU_PB_VERSION] = 4;
    ck(tv_speed_open(&speed) && speed_calls == 1 && speed_arg == RDCU_OPT_ASK &&
       speed.opening == 125 && speed.current == 125 && pointer_speed == 125,
       "interface 0.4 opens with a query of the driver's speed");
    ck(tv_speed_scroll(&speed, 125) == 0 && speed_calls == 1, "unchanged slider skips the write");
    ck(tv_speed_scroll(&speed, 150) == 1 && speed_calls == 2 && speed_arg == 150 &&
       speed.current == 150 && pointer_speed == 150, "slider applies while dialog is open");
    ck(tv_speed_close(&speed, 0) && speed_calls == 3 && speed_arg == 125 &&
       speed.current == 125 && pointer_speed == 125, "Cancel restores the opening speed");

    ck(tv_speed_open(&speed) && speed.opening == 125, "reopen after Cancel reads the restored speed");
    ck(tv_speed_scroll(&speed, 500) == 1 && speed.current == RDCU_OPT_SPEEDMAX &&
       pointer_speed == RDCU_OPT_SPEEDMAX, "slider clamps to upper bound");
    ck(tv_speed_scroll(&speed, 0) == 1 && speed.current == RDCU_OPT_SPEEDMIN &&
       pointer_speed == RDCU_OPT_SPEEDMIN, "slider clamps to lower bound");
    ck(tv_speed_default(&speed) && speed.current == 100 && pointer_speed == 100, "Default applies 100 percent");
    ck(tv_speed_scroll(&speed, 175) == 1 && pointer_speed == 175, "choose a speed before OK");
    speed_calls = 0;
    ck(tv_speed_close(&speed, 1) && speed_calls == 1 && speed_arg == 175 &&
       pointer_speed == 175, "OK only sends the chosen speed to the DOS driver");
    ck(tv_speed_open(&speed) && speed.opening == 175, "reopen after OK reads the session speed");

    errors[RDCU_FN_SETOPT] = RDCU_E_IO;
    ck(tv_speed_scroll(&speed, 200) == -1 && speed.current == 175 && pointer_speed == 175,
       "refused write leaves the speed in force");
    ck(!tv_speed_close(&speed, 1), "dialog can report a refused OK write");
    ck(!tv_speed_open(&speed), "refused query leaves the dialog closed");
    errors[RDCU_FN_SETOPT] = 0;
    use_speed_reply = 1;
    speed_reply = 0;
    ck(tv_speed_open(&speed) && speed.opening == 100 && speed.current == 100, "out-of-range query uses default");
    ck(tv_speed_scroll(&speed, 150) == 1 && speed.current == 150, "out-of-range write reply uses requested speed");
    speed_reply = 155;
    ck(tv_speed_scroll(&speed, 160) == 1 && speed.current == 155, "valid write reply supplies the displayed speed");
    use_speed_reply = 0;
    pb[RDCU_PB_VERSION] = 7;
}

static unsigned starts, stops, interval, selections, calls_at_selection;
static int timer_ok = 1;

static int start_timer(unsigned ms)
{
    starts++;
    interval = ms;
    return timer_ok;
}

static void stop_timer(void)
{
    stops++;
}

static void save_selection(void)
{
    selections++;
    calls_at_selection = tree_calls;
}

static void auto_refresh(void)
{
    int active;
    tv.have_usb = 0;
    ck(!tv_auto_available() && !tv_auto_set(0, 1, start_timer, stop_timer) && starts == 0,
       "auto refresh disabled without the driver");
    tv.have_usb = 1;
    tv.away = 1;
    ck(!tv_auto_available() && !tv_auto_set(0, 1, start_timer, stop_timer) && starts == 0,
       "auto refresh disabled with the driver standing aside");
    tv.away = 0;
    active = tv_auto_set(0, 1, start_timer, stop_timer);
    ck(tv_auto_available() && active && starts == 1 && interval == 2000, "available driver starts a two-second timer");
    ck(tv_auto_set(active, 1, start_timer, stop_timer) && starts == 1, "checked box keeps the running timer");
    tree_calls = 0;
    ck(!tv_auto_tick(active, 0, save_selection) && tree_calls == 1, "unchanged tick polls without redrawing");
    ck(selections == 1 && calls_at_selection == 0, "remember the selection before polling replaces the nodes");
    tree_len -= sizeof(tree[0]);
    ck(!tv_auto_tick(active, 1, save_selection) && tree_calls == 1 && selections == 1 && nnodes == 3,
       "confirmation suppresses polling and keeps the existing tree");
    ck(tv_auto_tick(active, 0, save_selection) && tree_calls == 2 && nnodes == 2, "removal redraws on the first tick after confirmation");

    active = tv_auto_set(active, 0, start_timer, stop_timer);
    ck(!active && stops == 1, "unchecking stops the timer");
    tree_len += sizeof(tree[0]);
    ck(!tv_auto_tick(active, 0, save_selection) && tree_calls == 2 && selections == 2, "tick while unchecked does not poll");
    timer_ok = 0;
    active = tv_auto_set(active, 1, start_timer, stop_timer);
    ck(!active && starts == 2, "failed timer start leaves the checkbox off");
    timer_ok = 1;
    active = tv_auto_set(active, 1, start_timer, stop_timer);
    ck(active && starts == 3 && interval == 2000, "checking again restarts the two-second timer");
    ck(tv_auto_tick(active, 0, save_selection) && tree_calls == 3 && nnodes == 3, "restarted timer redraws a changed tree");
    ck(!tv_auto_set(active, 0, start_timer, stop_timer) && stops == 2, "closing stops the timer");
}

static void saved(const char *folder)
{
    char path[512];
    FILE *f;
    size_t n;
    if (strlen(folder) + sizeof("/tvtest.txt") > sizeof(path)) {
        ck(0, "scratch path fits");
        return;
    }
    sprintf(path, "%s/tvtest.txt", folder);
    f = fopen(path, "wb");
    ck(f != NULL, "create report");
    if (!f) return;
    has(tv_report(f, text, sizeof(text)), "Report saved");
    f = fopen(path, "rb");
    ck(f != NULL, "read report");
    if (!f) return;
    n = fread(report, 1, sizeof(report) - 1, f);
    ck(!ferror(f) && feof(f), "read complete report");
    fclose(f);
    remove(path);
    report[n] = 0;
    has(report, "RDC USB report\r\n");
    has(report, "The driver and its controllers");
    has(report, "Model stick (");
    has(report, "Disks and partitions");
    has(report, "Partition table: MBR");
    has(report, "No BOS descriptor");
    has(report, "Event log\r\n---------\r\nold line\r\nlast line\r\n");
}

int main(int argc, char **argv)
{
    model();
    views();
    eject();
    mouse_speed();
    auto_refresh();
    saved(argc > 1 ? argv[1] : ".");
    printf("tvtest: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
