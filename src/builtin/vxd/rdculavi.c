/* SPDX-License-Identifier: GPL-2.0-or-later */
/* rdculavi.c - RDCULAP.386: HID over I2C devices, by the bus interface of rdc-platform-drivers'
   PLAT.386 (design record 0060, section 15). Adapted from rdc-winhid's src/vxd/i2c386.c
   (docs/legal-provenance.md): the owners' notices, their fence and the order of an end are
   its own; the refusal reasons, the diagnostic store and the log are left out.

   The device code is i2c.c as RDCULAPI.MOD builds it: a keyboard is served with /I2CKBD alone,
   and a device is asked what it is before its power is set or it is reset, since firmware may be typing a
   keyboard there. What that build wants of its module is answered at the end of this file.

   PLAT.386's calls may be made in the System VM alone, from an event or a control message; and
   from the timeout where that event is held back while a key is waited for (section 16):
   transfers and the state of an interrupt line, which touch nothing but the controller. */
#include "vxd.h"
#include "ps2vxd.h"
#include "vxdhost.h"
#include "usb.h"
#include "hidid.h"
#include "platid.h"
#include "hidi2c.h"
#include "touchhost.h"
#include "rdchi2c.h"
#include "vxddiag.h"
#include "rdculav.h"

extern void pool_init(u32 lin, u32 phys, u32 size);
extern volatile unsigned lap_hwint_depth;

/* The version 1 table on the 32-bit target: size, version and nine entries. Longer
   tables only add entries the client does not use. */
#define I2C_BUS_MIN 44UL
#define I2C_RETRIES 100

extern const struct i2c_bus_if * __cdecl plat_get_bus_interface(void);

static u32 system_vm, platform_version;
static unsigned retries;
static int serving, bus_context, pool_ready, accepting, stop_pending;
static const struct i2c_bus_if *platform_bus;
static const struct i2c_client *input_client;
enum notice_kind { ATTACH, DETACH, SUSPEND, RESUME, SHUTDOWN };
struct owner_notice {
    plat_u32 owner;
    enum notice_kind kind;
};
static struct owner_notice notices[32];
static unsigned notice_head, notice_tail;
static int notice_busy, software_only, tearing_down, again;
static volatile int notices_lost, fenced;
static volatile unsigned fence_epoch;
static u32 arena[16384 / sizeof(u32)];

static int valid_bus(const struct i2c_bus_if *bus)
{
    return bus && bus->size >= I2C_BUS_MIN &&
           bus->version == I2C_IF_VERSION &&
           bus->addref && bus->release && bus->inventory && bus->open_bus &&
           bus->xfer && bus->gpio_get && bus->register_client;
}

static int system_context(void)
{
    return system_vm && !lap_hwint_depth && vmm_cur_vm() == system_vm;
}

static int reading_held;                /* lap_i2c_read, whichever machine runs */

static int forward_bus(void)
{
    return bus_context && (reading_held || system_context()) && valid_bus(platform_bus);
}

static int bus_io(void)
{
    return forward_bus() && (serving || tearing_down) &&
           !fenced && !notices_lost && !software_only;
}

static int revokes(enum notice_kind kind)
{
    return kind == DETACH || kind == SUSPEND || kind == SHUTDOWN;
}

static void owner_notice(enum notice_kind kind, plat_u32 owner, int hw)
{
    unsigned next;
    u32 flags = irq_save();

    if (accepting && !notices_lost && hw && system_context() &&
        !bus_context && !notice_busy && notice_head == notice_tail &&
        !hid_i2c_teardown_busy() && input_client) {
        const struct i2c_client *client = input_client;
        /* PLAT.386 calls from its system-VM poll event with the owner
           still STOPPING. The hardware window closes on return. */
        bus_context = notice_busy = 1;
        irq_restore(flags);
        if (kind == DETACH) client->detach(owner, 1);
        else client->suspend(owner);
        if (stop_pending) lap_i2c_stop();
        flags = irq_save();
        bus_context = notice_busy = 0;
    } else if (accepting && !notices_lost) {
        next = (notice_head + 1) % ARRAY_SIZE(notices);
        if (next == notice_tail) {
            notices_lost = 1;
            ++fence_epoch;
        } else {
            if (revokes(kind)) {
                /* GPIO and transfer calls have no owner argument. Fence the
                   whole scan until the revocation can be applied in order. */
                ++fenced;
                ++fence_epoch;
            }
            notices[notice_head].owner = owner;
            notices[notice_head].kind = kind;
            notice_head = next;
            if (kind == SHUTDOWN) accepting = 0;
        }
    }
    irq_restore(flags);
}

static void PLAT_CALL owner_attach(plat_u32 owner) { owner_notice(ATTACH, owner, 0); }
static void PLAT_CALL owner_detach(plat_u32 owner, int hw)
{
    owner_notice(DETACH, owner, hw);
}
static void PLAT_CALL owner_suspend(plat_u32 owner) { owner_notice(SUSPEND, owner, 1); }
static void PLAT_CALL owner_resume(plat_u32 owner) { owner_notice(RESUME, owner, 0); }
static void PLAT_CALL owner_shutdown(void) { owner_notice(SHUTDOWN, 0, 0); }

static const struct i2c_client platform_client = {
    owner_attach, owner_detach, owner_suspend, owner_resume, owner_shutdown
};

static void drain_notices(void)
{
    u32 flags = irq_save();
    if (notice_busy) {
        irq_restore(flags);
        return;
    }
    notice_busy = 1;
    while (serving && notice_tail != notice_head && !notices_lost) {
        struct owner_notice notice = notices[notice_tail];
        const struct i2c_client *client = input_client;
        notice_tail = (notice_tail + 1) % ARRAY_SIZE(notices);
        if (revokes(notice.kind)) --fenced;
        /* Deferred suspend can retire software state, but its sleep window
           has closed. Suppress hardware until the callback unwinds. */
        software_only = notice.kind == SUSPEND || notice.kind == DETACH;
        if (notice.kind == SHUTDOWN) serving = 0;
        irq_restore(flags);
        if (client) {
            switch (notice.kind) {
            case ATTACH: client->attach(notice.owner); break;
            case DETACH: client->detach(notice.owner, 0); break;
            case SUSPEND: client->suspend(notice.owner); break;
            case RESUME: client->resume(notice.owner); break;
            case SHUTDOWN:
                tearing_down = 1;
                client->shutdown();
                tearing_down = 0;
                platform_bus = NULL;
                break;
            }
        }
        flags = irq_save();
        software_only = 0;
    }
    notice_busy = 0;
    irq_restore(flags);
    if (notices_lost) {
        lap_i2c_stop();
    }
}

static int PLAT_CALL bus_addref(plat_u32 owner, const struct i2c_client *client)
{
    int result;
    if (!serving || notices_lost || !forward_bus()) return I2C_IF_NOT_READY;
    result = platform_bus->addref(owner, &platform_client);
    if (!result && owner == I2C_IF_IMAGE) input_client = client;
    return result;
}

static void PLAT_CALL bus_release(plat_u32 owner, const struct i2c_client *client)
{
    (void)client;
    if (!forward_bus()) return;
    if (owner == I2C_IF_IMAGE) input_client = NULL;
    platform_bus->release(owner, &platform_client);
}

static void PLAT_CALL bus_inventory(struct i2c_inventory_entry *entries, int max,
                                     plat_u32 owner, int *total, int *complete)
{
    *total = *complete = 0;
    if (bus_io()) platform_bus->inventory(entries, max, owner, total, complete);
}

static i2c_handle PLAT_CALL bus_open(const char *path, plat_u32 owner)
{
    return bus_io() ? platform_bus->open_bus(path, owner) : 0;
}

static int PLAT_CALL bus_xfer(i2c_handle handle, int addr, const plat_u8 *w,
                              int wn, plat_u8 *r, int rn)
{
    unsigned epoch = fence_epoch;
    int result;
    if (!bus_io()) return I2C_XFER_BUSY;
    result = platform_bus->xfer(handle, addr, w, wn, r, rn);
    /* Preserve successful writes for the client's power bookkeeping. */
    return rn && epoch != fence_epoch ? I2C_IF_NOT_READY : result;
}

static int PLAT_CALL bus_gpio(const char *path, plat_u16 pin)
{
    return bus_io() ? platform_bus->gpio_get(path, pin) : -1;
}

static int PLAT_CALL bus_register(const struct i2c_client *client)
{
    (void)client;
    return forward_bus() ? platform_bus->register_client(&platform_client) : I2C_IF_NOT_READY;
}

static const struct i2c_bus_if local_bus = {
    sizeof(local_bus), I2C_IF_VERSION, bus_addref, bus_release, bus_inventory,
    bus_open, bus_xfer, bus_gpio, NULL, bus_register, NULL
};

int lap_i2c_start(u32 vm, u32 version, u32 caps)
{
    system_vm = vm;
    platform_version = version;
    accepting = serving = version >= HID_PLAT_386_I2C_VERSION && (caps & PLAT_CAP_VALID) &&
                          (caps & PLAT_CAP_BUS) && !(caps & (PLAT_CAP_INPUT | PLAT_CAP_INTREE_I2C));
    retries = I2C_RETRIES;
    return serving;
}

int lap_i2c_serving(void) { return serving; }
int lap_i2c_stop_pending(void) { return stop_pending; }

static void bind_bus(void)
{
    int result = I2C_IF_NOT_READY;

    if (!platform_bus) platform_bus = plat_get_bus_interface();
    if (platform_bus && !valid_bus(platform_bus)) {
        lap_i2c_stop();
        return;
    }
    if (platform_bus) {
        if (!pool_ready) {
            pool_init((u32)arena, (u32)arena, sizeof(arena));
            pool_ready = 1;
        }
        result = hid_i2c_connect(&local_bus, platform_version);
        if (!serving) return;
        if (hid_i2c_connected()) {
            hid_i2c_core_start();
            return;
        }
    }
    /* Without a keyboard to type for Windows can do without the bus; one may be the only one. */
    if (result != I2C_IF_NOT_READY || (!--retries && !lap_keys_wanted())) lap_i2c_stop();
}

void lap_i2c_poll(void)
{
    if ((!serving && !stop_pending) || !system_context() || bus_context) return;
    bus_context = 1;
    if (stop_pending) lap_i2c_stop();
    if (serving && !hid_i2c_connected()) bind_bus();
    drain_notices();
    if (serving && hid_i2c_connected()) {
        hid_i2c_discover();
        drain_notices();
        if (serving && again) {
            again = 0;
            hid_i2c_again();
        }
        if (serving) hid_i2c_poll();
        drain_notices();
    }
    if (stop_pending) lap_i2c_stop();
    bus_context = 0;
}

/* From the timeout: the devices that are set up are read, and nothing else. */
void lap_i2c_read(void)
{
    if (!serving || stop_pending || lap_hwint_depth || bus_context || !hid_i2c_connected()) return;
    bus_context = 1;
    reading_held = 1;
    hid_i2c_poll();
    reading_held = 0;
    bus_context = 0;
}

void lap_i2c_close(void)
{
    u32 flags = irq_save();
    if (accepting || serving) ++fence_epoch;
    accepting = serving = 0;
    stop_pending = platform_bus != NULL;
    irq_restore(flags);
}

static void teardown(void)
{
    tearing_down = 1;
    hid_i2c_stop();
    if (hid_i2c_teardown_busy()) return;
    tearing_down = 0;
    input_client = NULL;
    platform_bus = NULL;
    notice_head = notice_tail = 0;
    fenced = notices_lost = stop_pending = 0;
}

void lap_i2c_stop(void)
{
    lap_i2c_close();
    if (bus_context && system_context()) teardown();
}

/* Every device may be back in its first state: the next poll sets them up again. */
void lap_i2c_again(void)
{
    again = 1;
}

void lap_i2c_exit(void)
{
    int previous = bus_context;

    lap_i2c_close();
    /* VMM delivers System_Exit and Sys_VM_Terminate in the system VM.
       Only those messages and system-VM poll events may forward bus calls.
       PLAT.386 retires every registration in i2cif_force_exit at its own
       Sys_Critical_Exit, after this image exits (order 0A0000001h exits first). */
    bus_context = 1;
    teardown();
    bus_context = previous;
}

/* ---- what the device code asks of its module ---- */

/* A touch screen is a plain absolute pointer; its calibration is slice S9's. */
int TouchHostEnabled(TOUCHHOST_READER reader, void *ctx)
{ (void)reader; (void)ctx; return 0; }
unsigned TouchHostSize(void) { return 0; }
void TouchHostLoadConfig(struct tw_config *cfg, TOUCHHOST_READER fn, void *ctx)
{ (void)cfg; (void)fn; (void)ctx; }
int TouchHostInit(void *state, const u8 *rd, int len, const struct tw_config *cfg,
                  TOUCHHOST_SINK sink, void *ctx, u8 *mode, int max, u8 *id)
{
    (void)state; (void)rd; (void)len; (void)cfg; (void)sink;
    (void)ctx; (void)mode; (void)max; (void)id;
    return 0;
}
int TouchHostReport(void *state, const u8 *rep, int len, tw_u32 now)
{ (void)state; (void)rep; (void)len; (void)now; return 0; }
void TouchHostTick(void *state, tw_u32 now) { (void)state; (void)now; }
void TouchHostReset(void *state) { (void)state; }
int TouchHostHasPen(const void *state) { (void)state; return 0; }
unsigned TouchHostScreenContacts(const void *state) { (void)state; return 0; }
int TouchHostReportId(const void *state, int screen)
{ (void)state; (void)screen; return -1; }
long vxd_touch_config(const char *name, long dflt, int *found)
{ (void)name; *found = 0; return dflt; }
void plat_key(const u8 *sc, int n) { (void)sc; (void)n; }

int tw_stricmp(const char *a, const char *b)
{
    for (;;) {
        unsigned char x = (unsigned char)*a++;
        unsigned char y = (unsigned char)*b++;
        if (x >= 'A' && x <= 'Z') x += 'a' - 'A';
        if (y >= 'A' && y <= 'Z') y += 'a' - 'A';
        if (x != y || !x) return x - y;
    }
}

int hid_diag_i2c_refusal(struct rdch_refusal *r, u32 owner, i2c_handle bus,
                        const char *path)
{
    (void)r; (void)owner; (void)bus; (void)path;
    return 0;
}

int hid_diag_i2c_bus_device(struct rdch_evidence *e, u32 owner, i2c_handle bus,
                            const char *path)
{
    (void)e; (void)owner; (void)bus; (void)path;
    return -1;
}

int hid_diag_i2c_publish_locked(struct rdch_evidence *e, u32 owner, u32 handle,
                                const char *path, struct rdch_i2c_publication *p)
{ (void)p; return hid_diag_i2c_bus_device(e, owner, handle, path); }

void rdch_mod_device_snapshot(unsigned index, const unsigned char *hid,
                              uint32_t step, uint32_t status)
{
    (void)index; (void)hid; (void)step; (void)status;
}

/* The numlock and the like of a keyboard that is let go. */
const struct rdch_peer_lock *rdch_mod_lock_state(void) { return 0; }

void rdch_mod_mouse_abs(unsigned source, int x, int y, int dz, int dw, int buttons)
{
    (void)source;
    lap_i2c_mouse_abs(x, y, dz, dw, buttons);
}

struct hid_i2c_snapshot *hid_snap_i2c_new(const struct acpi_hidi2c *acpi,
    u32 owner, const char *path, unsigned address, unsigned reg, const u8 *hid,
    const u8 *report, unsigned declared, int status)
{
    (void)acpi; (void)owner; (void)path; (void)address; (void)reg;
    (void)hid; (void)report; (void)declared; (void)status;
    return NULL;
}

void hid_snap_i2c_bind(struct hid_i2c_snapshot *s, unsigned protocol, int report_id,
                       unsigned length, unsigned contacts, int fallback, int pen)
{
    (void)s; (void)protocol; (void)report_id; (void)length;
    (void)contacts; (void)fallback; (void)pen;
}
void hid_snap_i2c_refuse(struct hid_i2c_snapshot *s, unsigned step, unsigned reason,
                        u32 detail, u32 detail2)
{ (void)s; (void)step; (void)reason; (void)detail; (void)detail2; }
void hid_diag_i2c_finish(const struct rdch_evidence *e,
                         const struct rdch_i2c_publication *p)
{ (void)e; (void)p; }
struct hid_i2c_snapshot *hid_diag_i2c_stopped(int index)
{ (void)index; return NULL; }
void hid_snap_release(struct hid_i2c_snapshot *s) { (void)s; }
void hid_diag_i2c_firmware_detached(void) {}
void hid_diag_i2c_started(u32 owner, unsigned reason) { (void)owner; (void)reason; }
void hid_snap_controller(u32 owner, int claimed) { (void)owner; (void)claimed; }
void hid_snap_controllers_clear(void) {}
u32 hid_snap_i2c_pci(u32 owner) { (void)owner; return RDCH_UNKNOWN; }
void hid_snap_i2c_candidate(const struct acpi_hidi2c *a, const char *path,
                            u32 owner, unsigned addr, unsigned reg, unsigned reason)
{ (void)a; (void)path; (void)owner; (void)addr; (void)reg; (void)reason; }
void hid_snap_i2c_taken(const struct acpi_hidi2c *a, const char *path, u32 owner,
                        u32 pci, unsigned addr, unsigned reg, u32 irq)
{ (void)a; (void)path; (void)owner; (void)pci; (void)addr; (void)reg; (void)irq; }
void hid_snap_i2c_fallback(int index) { (void)index; }
void hid_snap_i2c_transfer(int index, const u8 *r, unsigned len, int status)
{ (void)index; (void)r; (void)len; (void)status; }
void hid_snap_i2c_touch_collection(int index, int pen) { (void)index; (void)pen; }
void hid_snap_i2c_deliver(int index, const u8 *r, unsigned len, int cal)
{ (void)index; (void)r; (void)len; (void)cal; }
