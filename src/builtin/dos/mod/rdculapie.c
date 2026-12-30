/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "usb.h"
#include "i2cif.h"
#include "rdchi2c.h"
#include "vxddiag.h"
#include "rdculapis.h"

/* i2c.c's HID_STEP_LETTERS: the device can send letters, and /I2CKBD is not given */
#define STEP_LETTERS 8

int hid_diag_i2c_refusal(struct rdch_refusal *r, u32 owner, i2c_handle bus,
                        const char *path)
{
    (void)bus; (void)path;
    if (r->reason == RDCH_REASON_HID_SETUP && r->detail == STEP_LETTERS)        /* DRAFT */
        rdch_mod_log_import("RDCULAPI: I2C device left alone: it has letter keys; /I2CKBD takes it\n");
    rdch_mod_record(1, owner, r->id.bus_addr, r->reason, r->step,
                    r->detail, r->detail2, r->hid_ids);
    return 0;
}

int hid_diag_i2c_bus_device(struct rdch_evidence *e, u32 owner, i2c_handle bus,
                            const char *path)
{
    (void)bus; (void)path;
    return rdch_mod_record(2, owner, e->bus_addr, e->state, e->protocol,
                           e->reason, e->fw1, e->irq_line);
}

int hid_diag_i2c_publish_locked(struct rdch_evidence *e, u32 owner, u32 handle,
                                const char *path, struct rdch_i2c_publication *p)
{ (void)p; return hid_diag_i2c_bus_device(e, owner, handle, path); }

void rdch_mod_device_snapshot(unsigned index, const unsigned char *hid,
                              uint32_t step, uint32_t status)
{
    unsigned char data[8 + RDCH_SN_HID_DESC_SIZE];
    unsigned i;
    for (i = 0; i < 4; ++i) {
        data[i] = (unsigned char)(step >> (i * 8));
        data[4 + i] = (unsigned char)(status >> (i * 8));
    }
    if (hid)
        for (i = 0; i < RDCH_SN_HID_DESC_SIZE; ++i) data[8 + i] = hid[i];
    rdch_mod_snapshot(index, data, hid ? sizeof(data) : 8);
}

struct hid_i2c_snapshot *hid_snap_i2c_new(const struct acpi_hidi2c *acpi,
    u32 owner, const char *path, unsigned address, unsigned reg, const u8 *hid,
    const u8 *report, unsigned declared, int status)
{
    (void)acpi; (void)reg; (void)declared;
    if (report && !status) lap_screen_named(path, owner, address, hid);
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
