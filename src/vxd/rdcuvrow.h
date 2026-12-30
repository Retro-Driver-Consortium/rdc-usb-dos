/* An offered row against configuration space, at Device_Init and again before
   the start (record 0010, sections 4.4 and 22.6). */
#ifndef RDCUVROW_H
#define RDCUVROW_H
#include "rdcuho.h"
#include "rdcvlib.h"

/* The function at the row's address is still the offered one. */
static __inline int rdcu_row_present(const RDHO_PCI *row)
{
    return rdcv_pci_raw(row->bdf >> 8, (row->bdf >> 3) & 31, row->bdf & 7, 0) ==
           (((u32)row->device << 16) | row->vendor);
}

static __inline int rdcu_row_matches(const RDHO_PCI *row)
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
/* The VxD's own mark in its copy of a row's reserved[1]: a plugged controller
   not started, an xHCI for which Windows gave no working memory or one whose
   registers were not put back after sizing (record 0034, section 4.5). */
#define RDCU_ROW_NOMEM 0x80

/* Nothing answers at the address: what an empty one reads. */
static __inline int rdcu_row_absent(const RDHO_PCI *row)
{
    return rdcv_pci_raw(row->bdf >> 8, (row->bdf >> 3) & 31, row->bdf & 7, 0) == 0xFFFFFFFFUL;
}

/* Whether the slot above an address that reads empty still shows a card: the
   port whose secondary bus it is on, its link active where it reports that, or
   its presence detect where it has a slot (PCI Express Base Specification
   7.5.3.2, 7.5.3.6, 7.5.3.8 and 7.5.3.11). 0 where no such port answers. */
static __inline int rdcu_row_slot_full(const RDHO_PCI *row)
{
    u32 bus = row->bdf >> 8, up, dev, fn, cap, guard, flags;

    for (up = 0; up < bus; up++)
        for (dev = 0; dev < 32; dev++)
            for (fn = 0; fn < 8; fn++) {
                if (rdcv_pci_raw(up, dev, fn, 0) == 0xFFFFFFFFUL) {
                    if (fn == 0) break;
                    continue;
                }
                flags = (rdcv_pci_raw(up, dev, fn, 0x0C) >> 16) & 0xFF;
                if ((flags & 0x7F) != 1 || ((rdcv_pci_raw(up, dev, fn, 0x18) >> 8) & 0xFF) != bus) {
                    if (fn == 0 && !(flags & 0x80)) break;
                    continue;
                }
                cap = rdcv_pci_raw(up, dev, fn, 0x34) & 0xFC;
                for (guard = 48; cap >= 0x40 && guard && (rdcv_pci_raw(up, dev, fn, cap) & 0xFF) != 0x10; guard--)
                    cap = (rdcv_pci_raw(up, dev, fn, cap) >> 8) & 0xFC;
                if (cap < 0x40 || (rdcv_pci_raw(up, dev, fn, cap) & 0xFF) != 0x10) return 0;
                return ((rdcv_pci_raw(up, dev, fn, cap + 0x0C) & 0x00100000UL) &&
                        (rdcv_pci_raw(up, dev, fn, cap + 0x10) & 0x20000000UL)) ||
                       ((rdcv_pci_raw(up, dev, fn, cap) & 0x01000000UL) &&
                        (rdcv_pci_raw(up, dev, fn, cap + 0x18) & 0x00400000UL));
            }
    return 0;
}

/* The function no longer answers as the one offered: a dock pulled, or one
   connected again, its registers reset (record 0034, section 4.5). */
static __inline int rdcu_row_gone(const RDHO_PCI *row)
{
    return !rdcu_row_present(row) ||
        (row->type && rdcv_pci_raw(row->bdf >> 8, (row->bdf >> 3) & 31, row->bdf & 7, 0x10) != row->bar[0]);
}
#endif
