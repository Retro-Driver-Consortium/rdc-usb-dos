/* The class binding of the Windows 3.1x image (src/vxd/rdcuvcls.c): which rows
   /NOHID and /NOMSC leave unregistered, and the pointer speed set from the
   hand-over. */
#include <stdio.h>
#include <string.h>

#include "rdcuvcls.c"

RDHO_TABLES rdcu_offered;
u8 rdcu_mspeed;
const RDCUCL_CB_ROW HidRow;
const RDCUCL_CLASS RdcuMsClass;

static const RDCUCL_CB_ROW *rows[4];
static unsigned registered, parts;
static int refuse_register;

RDCUCL_STATUS RdcuClCbRegister(const RDCUCL_CB_ROW *row)
{
    if (refuse_register)
        return RDCUCL_E_NOMEM;
    rows[registered++] = row;
    return RDCUCL_OK;
}

static RDCUCL_CH_CONFIG asked;

void RdcuClChConfig(RDCUCL_CH_CONFIG get) { asked = get; }

RDCUCL_STATUS RdcuClAcSetCtl(RDCU_HOST *host, RDCU_CTL *ctl)
{
    (void)host;
    (void)ctl;
    return RDCUCL_OK;
}

void rdcu_vpart_load(void) { ++parts; }
void rdcu_vapi_hc(RDCU_HOST *host) { (void)host; }

/* rdcuvmsc.c's row of the storage glue */
static unsigned storage_binds;
static int refuse_storage;

int rdcu_vmsc_bind(RDCU_HOST *host, RDCU_CTL *ctl)
{
    (void)host;
    (void)ctl;
    if (refuse_storage)
        return 0;
    ++storage_binds;
    return 1;
}

static int failures;

static void check(int ok, const char *what)
{
    if (!ok) {
        printf("FAIL %s\n", what);
        ++failures;
    }
}

static int has(const RDCUCL_CB_ROW *row)
{
    unsigned i;

    for (i = 0; i < registered; ++i)
        if (rows[i] == row)
            return 1;
    return 0;
}

static int bind(u32 opts, u16 speed)
{
    static RDCU_HOST host;

    registered = parts = storage_binds = 0;
    memset(&rdcu_offered, 0, sizeof(rdcu_offered));
    rdcu_offered.settings.opts = opts;
    rdcu_offered.settings.pointer_speed = speed;
    return rdcu_poll_bind_classes(&host, (RDCU_CTL *)&host);
}

/* Each setting of the hand-over's list, under the name the class asks for,
   gives DOS's value; what DOS did not hand over gives the class's own. */
static void settings(void)
{
    static const struct { u32 id; const char *name; u32 value; } rows[] = {
        { 1, "RdcUsbHidReportWheel", 0 }, { 2, "RdcUsbHidMouseInterval", 2 },
        { 3, "RdcUsbHidTouchHoldTime", 450 }, { 4, "RdcUsbStorageMaxDisks", 7 },
        { 5, "RdcUsbStorageMaxTransferKB", 32 }, { 6, "RdcUsbUasNoAtaPassThrough", 1 },
        { 7, "RdcUsbUasFastReset", 1 }, { 8, "RdcUsbUasMaxCommands", 1 },
        { 9, "RdcUsbUasFixedTag", 1 }
    };
    char what[80];
    unsigned i;

    memset(&rdcu_offered, 0, sizeof(rdcu_offered));
    asked = 0;
    (void)bind(0, 100);
    check(asked != 0, "the binding installs the classes' settings");
    if (!asked)
        return;
    for (i = 0; i < 9; ++i) {
        rdcu_offered.named[0].id = 99;          /* an id this reader does not know */
        rdcu_offered.named[0].value = 1234;
        rdcu_offered.named[1].id = rows[i].id;
        rdcu_offered.named[1].value = rows[i].value;
        sprintf(what, "%s as handed over", rows[i].name);
        check(asked(rows[i].name, 1111) == rows[i].value, what);
        sprintf(what, "%s not handed over keeps the class's own", rows[i].name);
        rdcu_offered.named[1].id = 0;
        check(asked(rows[i].name, 1111) == 1111, what);
    }
    rdcu_offered.named[1].id = 1;
    check(asked("RdcUsbHidReportWheelX", 1111) == 1111 && asked("RdcUsb", 1111) == 1111,
          "another name is not taken for a listed one");
    /* record 0046, section 9.8: what decides a disk's transport */
    memset(&rdcu_offered, 0, sizeof(rdcu_offered));
    check(asked("RdcUsbDosNoUas", 7) == 0 && asked("RdcUsbDosBotDrive", 7) == 0,
          "no /NOUAS and no /BOTID as DOS handed them over");
    rdcu_offered.settings.uas_flags = RDHO_UAS_OFF;
    rdcu_offered.settings.uas_bot_drive = 0x174C55AAUL;
    check(asked("RdcUsbDosNoUas", 0) == 1, "/NOUAS as handed over");
    check(asked("RdcUsbDosBotDrive", 0) == 0x174C55AAUL, "/BOTID as handed over");
    check(asked("RdcUsbDosUasBiosDisks", 0) == 1, "no BIOS disk rule in Windows");
}

int main(void)
{
    check(bind(0, 100) && has(&HidRow) && storage_binds == 1, "both classes without a switch");
    check(rdcu_mspeed == 50 && parts == 1, "100 percent and the optional parts");
    check(bind(RDHO_OPT_NOHID, 200) && !has(&HidRow) && storage_binds == 1 && !registered,
          "/NOHID leaves the HID class out");
    check(rdcu_mspeed == 100, "/SPEED:200 is half the percentage");
    check(bind(RDHO_OPT_NOMSC, 25) && has(&HidRow) && !storage_binds && registered == 1,
          "/NOMSC leaves the storage class out");
    check(rdcu_mspeed == 12, "/SPEED:25, as DOS keeps it");
    check(bind(RDHO_OPT_NOHID | RDHO_OPT_NOMSC, 400) && !registered && !storage_binds && parts == 1,
          "both switches bind no class, and USB still starts");
    refuse_register = 1;
    check(!bind(0, 100), "a refused row stops the start");
    refuse_register = 0;
    refuse_storage = 1;
    check(!bind(0, 100), "a refused storage row stops the start");
    refuse_storage = 0;
    settings();
    printf("clsmod: %d failures\n", failures);
    return failures != 0;
}
