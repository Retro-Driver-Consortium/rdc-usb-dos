/* An offered row against configuration space, at Device_Init and again before
   the start (record 0010, sections 4.4 and 22.6). */
#ifndef RDCUVROW_H
#define RDCUVROW_H
#include "rdcuho.h"
#include "rdcvlib.h"

/* The function at the row's address is still the offered one. */
static int rdcu_row_present(const RDHO_PCI *row)
{
    return rdcv_pci_raw(row->bdf >> 8, (row->bdf >> 3) & 31, row->bdf & 7, 0) ==
           (((u32)row->device << 16) | row->vendor);
}

static int rdcu_row_matches(const RDHO_PCI *row)
{
    u32 bus = row->bdf >> 8, dev = (row->bdf >> 3) & 31, fn = row->bdf & 7;
    u32 class_rev = (RDHO_PCI_CLASS(row->type) << 8) | row->revision;
    unsigned int i;

    if (!rdcu_row_present(row) ||
        rdcv_pci_raw(bus, dev, fn, 8) != class_rev ||
        rdcv_pci_raw(bus, dev, fn, 0x2C) !=
            (((u32)row->subsystem_device << 16) | row->subsystem_vendor))
        return 0;
    for (i = 0; i < 6; ++i)
        if (rdcv_pci_raw(bus, dev, fn, 0x10 + i * 4) != row->bar[i])
            return 0;
    return 1;
}
#endif
