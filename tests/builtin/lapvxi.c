/* SPDX-License-Identifier: GPL-2.0-or-later */
/* lapvxi.c - RDCULAP.386's I2C client (src/builtin/vxd/rdculavi.c) between a made-up bus of
   PLAT.386's and a made-up device part (design record 0060, section 15): whose calls pass in
   which context, the owners' notices in their order, the fence behind a detach or a suspend,
   an end with a transfer under way, and tables it refuses. Adapted from rdc-winhid's
   src/vxd/test/ti2c386.c (docs/legal-provenance.md). lapvxd.py builds and runs it. */
#include <assert.h>
#include "vxd.h"
#include "ps2vxd.h"
#include "hidid.h"
#include "platid.h"
#include "hidi2c.h"
#include "usb.h"
#include "rdculav.h"

/* core.h declares some of string.h its own way */
extern int strcmp(const char *, const char *);

volatile unsigned lap_hwint_depth;
static int keyboard;
int lap_keys_wanted(void) { return keyboard; }
static int agains;
void hid_i2c_again(void) { ++agains; }
void lap_i2c_mouse_abs(int x, int y, int dz, int dw, int buttons)
{
    (void)x; (void)y; (void)dz; (void)dw; (void)buttons;
}

static u32 vm = 1;
int bus_calls, bus_probes, bus_connects, bus_releases;
static int connected, null_polls;
static struct i2c_bus_if table;
static const struct i2c_bus_if *wrapped;
static const struct i2c_client *provider;
static int image_refs, owner_refs, state, sequence, nested_notice, shutdown_transfer;

static void bus_call(void)
{
    ++bus_calls;
}

u32 vmm_cur_vm(void) { return vm; }
u32 irq_save(void) { return 0; }
void irq_restore(u32 flags) { (void)flags; }
void pool_init(u32 lin, u32 phys, u32 size)
{
    assert(lin == phys && size == 16384);
}

static int PLAT_CALL addref(plat_u32 owner, const struct i2c_client *client)
{
    assert(client);
    bus_call();
    if (owner == I2C_IF_IMAGE) ++image_refs;
    else {
        assert(owner == 7 && !owner_refs);
        ++owner_refs;
    }
    return 0;
}
static void PLAT_CALL release(plat_u32 owner, const struct i2c_client *client)
{
    assert(client == provider);
    bus_call();
    if (owner == I2C_IF_IMAGE) {
        assert(image_refs == 1 && !owner_refs);
        provider = NULL;
        --image_refs;
        ++bus_releases;
    } else {
        assert(owner == 7 && owner_refs == 1);
        --owner_refs;
    }
}
static void PLAT_CALL inventory(struct i2c_inventory_entry *entries, int max,
                                plat_u32 owner, int *total, int *complete)
{
    (void)entries; (void)max; (void)owner;
    bus_call();
    *total = *complete = 1;
}
static i2c_handle PLAT_CALL open_bus(const char *path, plat_u32 owner)
{
    (void)path; (void)owner;
    bus_call();
    return 1;
}
static int PLAT_CALL transfer(i2c_handle handle, int address, const plat_u8 *w,
                              int wn, plat_u8 *r, int rn)
{
    (void)handle; (void)address; (void)w; (void)wn; (void)r; (void)rn;
    bus_call();
    if (shutdown_transfer) {
        int before = bus_calls;
        shutdown_transfer = 0;
        provider->shutdown();
        assert(bus_calls == before && state == 1);
        assert(wrapped->xfer(handle, address, NULL, 0, NULL, 0) == I2C_XFER_BUSY);
    }
    return 0;
}
static int PLAT_CALL gpio(const char *path, plat_u16 pin)
{
    (void)path; (void)pin;
    bus_call();
    return 1;
}
static int PLAT_CALL register_client(const struct i2c_client *client)
{
    assert(client && !provider && image_refs == 1);
    provider = client;
    bus_call();
    return 0;
}
static const struct i2c_bus_if fixture = {
    44, I2C_IF_VERSION, addref, release, inventory, open_bus, transfer, gpio,
    NULL, register_client, NULL
};

void fake_bus_init(void) { table = fixture; }


const struct i2c_bus_if *plat_get_bus_interface(void)
{
    ++bus_probes;
    if (bus_probes <= null_polls) return NULL;
    return &table;
}

void check_blocked(const struct i2c_bus_if *bus)
{
    int total = -1, complete = -1, before = bus_calls;

    if (!bus) bus = wrapped;

    assert(bus->xfer(1, 0x15, NULL, 0, NULL, 0) == I2C_XFER_BUSY);
    assert(bus->addref(0, NULL) == I2C_IF_NOT_READY);
    assert(bus->register_client(NULL) == I2C_IF_NOT_READY);
    bus->release(0, NULL);
    bus->inventory(NULL, 0, 0, &total, &complete);
    assert(!total && !complete && !bus->open_bus(NULL, 0));
    assert(bus->gpio_get(NULL, 0) == -1 && bus_calls == before);
}

static void PLAT_CALL attached(plat_u32 owner)
{
    assert(!state && !wrapped->addref(owner, NULL));
    state = 1;
    sequence = sequence * 10 + 1;
}

static void PLAT_CALL detached(plat_u32 owner, int hw)
{
    assert(state && !hw && !wrapped->open_bus(NULL, owner));
    if (nested_notice) {
        provider->attach(owner);
        assert(state && owner_refs == 1);
    }
    wrapped->release(owner, NULL);
    state = 0;
    sequence = sequence * 10 + 2;
}

static void PLAT_CALL suspended(plat_u32 owner)
{
    assert(state == 1 && !wrapped->open_bus(NULL, owner));
    assert(wrapped->xfer(1, 0x15, NULL, 0, NULL, 0) == I2C_XFER_BUSY);
    state = 2;
    sequence = sequence * 10 + 3;
}

static void PLAT_CALL resumed(plat_u32 owner)
{
    assert(state == 2 && wrapped->open_bus(NULL, owner));
    state = 1;
    sequence = sequence * 10 + 4;
}

static void PLAT_CALL shutdown(void)
{
    assert(!shutdown_transfer && state == 1);
    sequence = sequence * 10 + 5;
    hid_i2c_stop();
}

void hid_i2c_stop(void);

static const struct i2c_client client = {attached, detached, suspended, resumed, shutdown};

int hid_i2c_connect(const struct i2c_bus_if *bus, u32 version)
{
    assert(version == HID_PLAT_386_I2C_VERSION);
    ++bus_connects;
    vm = 2;
    check_blocked(bus);
    vm = 1;
    lap_hwint_depth = 1;
    check_blocked(bus);
    lap_hwint_depth = 0;
    assert(!bus->addref(I2C_IF_IMAGE, &client));
    assert(!bus->register_client(NULL));
    assert(!bus->xfer(1, 0x15, NULL, 0, NULL, 0));
    connected = 1;
    wrapped = bus;
    return 0;
}
int hid_i2c_connected(void) { return connected; }
void hid_i2c_core_start(void) {}
void hid_i2c_discover(void) {}
static int read_here;
void hid_i2c_poll(void)
{
    if (read_here) {
        plat_u8 byte;
        read_here = wrapped->xfer(1, 0x15, NULL, 0, &byte, 1) == I2C_IF_NOT_READY ? 3 : 2;
    }
    if (shutdown_transfer) {
        plat_u8 byte;
        assert(wrapped->xfer(1, 0x15, NULL, 0, &byte, 1) == I2C_IF_NOT_READY);
    }
}
int hid_i2c_teardown_busy(void) { return 0; }

void hid_i2c_stop(void)
{
    if (!connected) return;
    if (state) {
        wrapped->release(7, NULL);
        state = 0;
    }
    wrapped->release(I2C_IF_IMAGE, NULL);
    connected = 0;
}

int main(int argc, char **argv)
{
    u32 caps = PLAT_CAP_VALID | PLAT_CAP_BUS;
    const char *name = argc == 2 ? argv[1] : "context";
    int accepted = 1, i;

    fake_bus_init();
    if (!strcmp(name, "refused")) {     /* a platform that is too old, has input, or no bus */
        static const u32 bad[] = { PLAT_CAP_BUS, PLAT_CAP_VALID, PLAT_CAP_VALID | PLAT_CAP_BUS | PLAT_CAP_INPUT,
                                   PLAT_CAP_VALID | PLAT_CAP_BUS | PLAT_CAP_INTREE_I2C };

        for (i = 0; i < 4; ++i) assert(!lap_i2c_start(vm, HID_PLAT_386_I2C_VERSION, bad[i]));
        assert(!lap_i2c_start(vm, HID_PLAT_386_I2C_VERSION - 1, caps));
        lap_i2c_poll();
        assert(!bus_probes && !lap_i2c_serving());
        return 0;
    }
    if (!strcmp(name, "context")) caps |= 0x60;
    if (!strncmp(name, "notice-", 7)) {
        int before;
        lap_i2c_start(vm, HID_PLAT_386_I2C_VERSION, caps);
        lap_i2c_poll();
        provider->attach(7);
        lap_i2c_poll();
        assert(sequence == 1 && state == 1 && owner_refs == 1);
        before = bus_calls;
        vm = 2;
        if (!strcmp(name, "notice-reuse")) {
            provider->detach(7, 1);
            provider->attach(7);
        } else if (!strcmp(name, "notice-nested")) {
            nested_notice = 1;
            provider->detach(7, 1);
        } else if (!strcmp(name, "notice-suspend")) {
            provider->suspend(7);
            provider->resume(7);
        } else if (!strcmp(name, "notice-overflow")) {
            for (i = 0; i < 32; ++i) provider->attach(7);
        } else {
            assert(!strcmp(name, "notice-shutdown"));
            shutdown_transfer = 1;
        }
        assert(bus_calls == before);
        vm = 1;
        lap_i2c_poll();
        if (!strcmp(name, "notice-overflow") || !strcmp(name, "notice-shutdown")) {
            assert(sequence == (!strcmp(name, "notice-overflow") ? 1 : 15));
            assert(!connected && !image_refs && !owner_refs && !provider);
            assert(!lap_i2c_serving());
        } else {
            assert(sequence == (!strcmp(name, "notice-suspend") ? 134 : 121));
            assert(connected && state == 1 && owner_refs == 1);
            lap_i2c_exit();
            assert(!owner_refs && !image_refs && !provider);
        }
        return 0;
    }
    if (!strcmp(name, "retry-last") || !strcmp(name, "retry-exhausted")) {
        null_polls = !strcmp(name, "retry-last") ? 99 : 100;
        lap_i2c_start(vm, HID_PLAT_386_I2C_VERSION, caps);
        for (i = 1; i <= null_polls; ++i) {
            lap_i2c_poll();
            assert(bus_probes == i && !bus_connects);
            assert(lap_i2c_serving() == (i < 100));
        }
        lap_i2c_poll();
        assert(bus_probes == 100);
        if (null_polls == 99) assert(connected && bus_connects == 1);
        else assert(!bus_connects && !lap_i2c_serving());
        return 0;
    }
    if (!strcmp(name, "retry-keyboard")) {      /* it may be the PC's only one */
        keyboard = 1;
        null_polls = 500;
        lap_i2c_start(vm, HID_PLAT_386_I2C_VERSION, caps);
        for (i = 0; i <= 500; ++i) lap_i2c_poll();
        assert(lap_i2c_serving() && connected && bus_connects == 1);
        return 0;
    }
    if (!strcmp(name, "held")) {        /* the timeout's read, whichever machine runs */
        lap_i2c_start(vm, HID_PLAT_386_I2C_VERSION, caps);
        lap_i2c_read();
        assert(!bus_probes);            /* and no bind there */
        lap_i2c_poll();
        assert(connected);
        read_here = 1;
        vm = 2;
        lap_hwint_depth = 1;
        lap_i2c_read();
        assert(read_here == 1);         /* not from an interrupt */
        lap_hwint_depth = 0;
        lap_i2c_poll();
        assert(read_here == 1);         /* nor the whole poll in another machine */
        i = bus_calls;
        lap_i2c_read();
        assert(read_here != 1 && bus_calls == i + 1);
        check_blocked(wrapped);         /* closed again behind it */
        vm = 1;
        return 0;
    }
    if (!strcmp(name, "size-76")) table.size = 76;
    else if (!strcmp(name, "size-84")) table.size = 84;
    else if (!strcmp(name, "size-92")) table.size = 92;
    else if (!strcmp(name, "short")) { table.size = 43; accepted = 0; }
    else if (!strcmp(name, "wrong-version")) { ++table.version; accepted = 0; }
    else if (!strcmp(name, "missing-entry")) { table.register_client = NULL; accepted = 0; }
    else assert(!strcmp(name, "context") || !strcmp(name, "size-44"));

    lap_i2c_start(vm, HID_PLAT_386_I2C_VERSION, caps);
    lap_i2c_poll();
    assert(bus_probes == 1 && connected == accepted && bus_connects == accepted);
    assert(bus_calls == (accepted ? 3 : 0));
    if (accepted) {
        check_blocked(wrapped);
        lap_i2c_again();                /* from a power message: applied by the poll, once */
        assert(!agains);
        lap_i2c_poll();
        lap_i2c_poll();
        assert(agains == 1);
        lap_i2c_exit();
        assert(bus_releases == 1);
    } else {
        assert(!lap_i2c_serving());
    }
    return 0;
}
