/* rdcubusb.c - whether the BIOS uses a USB controller, read and nothing written (design
 * record 0010, section 19.8). Asked at INIT under /WIN, where no controller is started and
 * the BIOS names no device path for the disk DOS started from: a BIOS that runs a
 * controller may have that disk on it.
 *
 * Written new in rdc-usb-dos.
 *
 * In use: a controller running or not halted, an OHCI out of its reset state or with
 * interrupts routed to the BIOS, an EHCI or xHCI the BIOS owns, and one whose registers
 * answer all ones or cannot be mapped. A function whose decoding is off, or with no
 * window this driver could offer, is not in use.
 *
 * The registers: UHCI Design Guide 1.1, section 2.1 (USBCMD 00h bit 0 Run/Stop, USBSTS 02h
 * bit 5 HCHalted); OpenHCI 1.0a, section 7.1.2 (HcControl 04h, HCFS bits 7:6,
 * InterruptRouting bit 8); EHCI 1.0, sections 2.2 (CAPLENGTH 00h, HCCPARAMS 08h, EECP bits
 * 15:8), 2.3.1, 2.3.2 (USBSTS bit 12 HCHalted) and 2.1.7 (USBLEGSUP, BIOS Owned Semaphore
 * bit 16); xHCI 1.2, sections 5.3 (CAPLENGTH, HCCPARAMS1 10h, xECP bits 31:16), 5.4.1,
 * 5.4.2 (USBSTS bit 0 HCHalted) and 7.1 (USB Legacy Support).
 */
#include "rdcuplt.h"
#ifdef RDCU_BUSB_MODEL                  /* tests/dos-host/busbmodel.c answers the ports */
typedef unsigned short u16;
u16 busb_inw(u16 port);
#define inw busb_inw
#else
#include "rdcucpu.h"
#endif

#define NONE 0xFFFFFFFFUL
#define XHCI_WINDOW 0x10000UL

static int uhci_used(unsigned long bdf)
{
    unsigned long bar = rdcu_plt_cfg_read(bdf, 0x20, 4);
    u16 io = (u16)(bar & 0xFFE0);

    if (!(rdcu_plt_cfg_read(bdf, 0x04, 2) & 1) || !(bar & 1) || io == 0) return 0;
    return (inw(io) & 0x0001) != 0 || (inw((u16)(io + 2)) & 0x0020) == 0;   /* Run/Stop; HCHalted */
}

static int owned(unsigned long legsup)
{
    return (legsup & 0xFF) == 1 && (legsup & 0x00010000UL) != 0;            /* BIOS Owned Semaphore */
}

static int mmio_used(unsigned long bdf, unsigned kind)
{
    unsigned long bar = rdcu_plt_cfg_read(bdf, 0x10, 4), r0, op, at, v, next, n;
    volatile void *r;

    if (!(rdcu_plt_cfg_read(bdf, 0x04, 2) & 2) || (bar & 1) || !(bar & ~0xFUL)) return 0;
    if (((bar >> 1) & 3) == 2 && rdcu_plt_cfg_read(bdf, 0x14, 4)) return 0;  /* above 4 GB: never offered */
    r = rdcu_plt_map(bar & ~0xFUL, kind == 3 ? XHCI_WINDOW : 0x1000UL);
    if (r == 0) return 1;
    r0 = rdcu_plt_rd32(r, 0);
    if (r0 == NONE) return 1;
    if (kind == 1) {                                                         /* HcControl */
        v = rdcu_plt_rd32(r, 4);
        return (v & 0x000000C0UL) != 0 || (v & 0x00000100UL) != 0;           /* HCFS, InterruptRouting */
    }
    op = r0 & 0xFF;                                                          /* CAPLENGTH */
    if (rdcu_plt_rd32(r, op) & 1) return 1;                                  /* USBCMD Run/Stop */
    v = rdcu_plt_rd32(r, op + 4);                                            /* USBSTS HCHalted */
    if (kind == 2) {
        if (!(v & 0x00001000UL)) return 1;
        at = (rdcu_plt_rd32(r, 8) >> 8) & 0xFF;                              /* HCCPARAMS EECP */
        return at >= 0x40 && owned(rdcu_plt_cfg_read(bdf, at, 4));
    }
    if (!(v & 1)) return 1;
    at = (rdcu_plt_rd32(r, 0x10) >> 16) << 2;                                /* HCCPARAMS1 xECP */
    for (n = 0; at != 0 && n < 64; n++) {
        if (at > XHCI_WINDOW - 4) return 1;
        v = rdcu_plt_rd32(r, at);
        if ((v & 0xFF) == 1) return owned(v);
        next = (v >> 8) & 0xFF;
        at = next ? at + (next << 2) : 0;
    }
    return at != 0;                     /* a list longer than any controller's: ownership not told */
}

unsigned long rdcu_bios_usb(void)
{
    unsigned long last = rdcu_plt_pci_last(), bdf = 0, id, cls;

    if (last == NONE) return 0;
    while (bdf < 0x10000UL && (bdf >> 8) <= last) {
        unsigned long at = bdf++;

        id = rdcu_plt_cfg_read(at, 0, 4);
        if (!(at & 7) && (id == 0 || id == NONE || !(rdcu_plt_cfg_read(at, 0x0E, 1) & 0x80))) bdf = at + 8;
        if (id == 0 || id == NONE) continue;
        cls = rdcu_plt_cfg_read(at, 8, 4) >> 8;
        if (cls == 0x0C0300UL) {
            if (uhci_used(at)) return 1;
        } else if (cls == 0x0C0310UL || cls == 0x0C0320UL || cls == 0x0C0330UL) {
            if (mmio_used(at, (unsigned)((cls >> 4) & 3))) return 1;
        }
    }
    return 0;
}
