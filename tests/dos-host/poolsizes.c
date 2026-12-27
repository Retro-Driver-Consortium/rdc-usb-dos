/* poolsizes.c - the sizes poolsplit.py needs from the pinned cores' own
   headers, one "name=value" line each. Built for the build host with the
   image's packing (-zp4) and rdc-usb-core's and rdc-usb-function-drivers'
   folders and the units poolsplit.py writes for the records the cores keep in
   their .c files, and run by poolsplit.py. A 32-bit build gives the image's sizes,
   since the structures hold pointers and 32-bit words alone. Test code. */
#include <stdio.h>
#include "xhci_adapt.h"
#include "xhci_enumctl.h"
#include "xhci_cfgctl.h"
#include "rdcuaubr.h"

unsigned long pool_size_OISO(void);
unsigned long pool_size_EISO(void);
unsigned long pool_size_UISO(void);
unsigned long pool_size_ETT(void);
unsigned long pool_size_AD_SLOT(void);
unsigned long pool_size_AD_PIPE(void);
unsigned long pool_size_USB_XFER(void);
unsigned long pool_size_USB_ISO_PACKET(void);

#define SIZE(type) printf("%s=%lu\n", #type, (unsigned long)sizeof(type))
#define VALUE(name) printf("%s=%lu\n", #name, (unsigned long)(name))

int main(void)
{
    printf("OISO=%lu\nEISO=%lu\nUISO=%lu\nETT=%lu\n", pool_size_OISO(), pool_size_EISO(), pool_size_UISO(), pool_size_ETT());
    printf("AD_SLOT=%lu\nAD_PIPE=%lu\n", pool_size_AD_SLOT(), pool_size_AD_PIPE());
    printf("USB_XFER=%lu\nUSB_ISO_PACKET=%lu\n", pool_size_USB_XFER(), pool_size_USB_ISO_PACKET());
    SIZE(RDCUAU_ES);
    SIZE(RDCU_ISO_PACKET);
    SIZE(XHCI_CORE);
    SIZE(XHCI_ADAPT_CTL);
    SIZE(XHCI_ADAPT_NODE);
    SIZE(HCD_USB_DEVICE);
    SIZE(HCD_DEVICE_HOST);
    SIZE(HCD_PIPE);
    SIZE(HCD_XFER);
    SIZE(HCD_XFER_HOST);
    SIZE(HCD_PIPE_HOST);
    SIZE(XHCI_ISO_SLOT);
    VALUE(XHCI_OFFSET_OF(HCD_ISO_ARENA, Slots));
    VALUE(HCD_PIPE_XFERS);
    VALUE(XHCI_XFER_MAX_ISO_PAGE_PACKETS);
    VALUE(HCD_ISO_DEEP_XFERS);
    VALUE(HCD_ISO_DEEP_MOST_XFERS);
    VALUE(HCD_ISO_DEEP_PACKETS);
    VALUE(HCD_ISO_DEEP_TRBS);
    VALUE(HCD_ISO_DEEP_MOST_TRBS);
    VALUE(XHCI_XFER_MAX_ISO_QUEUE_PACKETS);
    VALUE(XHCI_TRB_BYTES);
    VALUE(XHCI_EVENT_RING_ISO_BYTES);
    VALUE(HCD_SCRATCH_BYTES);
    VALUE(XHCI_HC_BYTES_FOR_SCRATCHPADS(64));
    SIZE(RDCU_AUBR);
    VALUE(RDCUAU_ES_DATA_MAX);
    VALUE(RDCUAU_ES_FB_SLOTS);
    VALUE(RDCUAU_ES_FB_PACKETS);
    VALUE(RDCUAU_ES_PACKETS_MAX);
    return 0;
}
