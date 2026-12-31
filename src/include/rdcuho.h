/* Private DOS to Win386 exchange. Design record 0010, sections 19.2 and 19.8.
   The block is in the DOS driver's resident part. The tables are in the DOS core's
   static memory, in the locked XMS block it runs in. */
#ifndef RDCUHO_H
#define RDCUHO_H

#include "rdcuhost.h"

#if RDCU_SET_COUNT < 8
#error "The handover requires at least eight core settings"
#endif

#define RDHO_SIGNATURE 0x4F484452UL
#define RDHO_VERSION 21
#define RDHO_SIZE 168
#define RDHO_TABLES_SIGNATURE 0x54484452UL
#define RDHO_TABLES_SIZE (2484 + 12 * (RDHO_SETTING_MAX - 8))
#define RDHO_DMA_BYTES (1024UL * 1024)
#define RDHO_DMA_DOCK_BYTES (2 * RDHO_DMA_BYTES) /* with a hot plug controller offered (record 0034, section 4.5) */
#define RDHO_HEAP_PAGES 128      /* the VxD's working memory, 4 KB pages */
#define RDHO_HEAP_XHCI_PAGES 128 /* and for each xHCI controller */
/* The working memory on a machine with room (record 0010, section 6.3): where Windows has
   RDHO_HEAP_ROOM_PAGES free at the start, a second disk and the serial ports fit beside the
   others, and with the camera part a camera's transfers too. Where the larger piece cannot
   be had, the next smaller one is taken, down to RDHO_HEAP_PAGES. The xHCI's pages come on
   top of each. */
#define RDHO_HEAP_ROOM_PAGES 1024 /* 4 MB free */
#define RDHO_HEAP_BIG_PAGES 192  /* 768 KB */
#define RDHO_HEAP_CAM_PAGES 256  /* 1 MB, with the camera part */
/* The free extended memory, in KB, that DOS wants before it offers the controllers
   (record 0010, section 22.7). What Windows takes for itself is provisional, to be
   set from readings; the VxD's is held to the linked image by build-win386.py. */
/* For 3.0 the figure also holds the image once more: its stub takes pages for it while the
   loader's copy is still there (record 0010, section 22.7). */
#define RDHO_NEED_WIN30_KB 2048UL
#define RDHO_NEED_WIN31_KB 640UL
#define RDHO_NEED_VXD_KB 1072UL
#define RDHO_NEED_BUFFER_KB 64UL /* the disk requests' buffer, taken at Device_Init */
#define RDHO_NEED_HEAP_KB (RDHO_HEAP_PAGES * 4UL)
#define RDHO_NEED_XHCI_KB (RDHO_HEAP_XHCI_PAGES * 4UL)
#define RDHO_NEED_DMA_KB (RDHO_DMA_BYTES / 1024 + 4)
#define RDHO_NEED_MARGIN_KB 64UL
#define RDHO_PACKAGE_SIZE 32
#define RDHO_PCI_MAX 16
#define RDHO_START_MAX 8 /* the controllers the enhanced mode driver serves */
/* reserved[1] of a PCI row: the hot plug added the controller, a dock's or a
   slot's (record 0034, section 4.5); reserved[0] is why DOS left a controller, and
   the bytes after are zero. */
#define RDHO_ROW_PLUGGED 1
#define RDHO_PCI_TYPE_MAX 3 /* UHCI, OHCI, EHCI, xHCI. */
#define RDHO_PCI_CLASS(type) (0x0C0300UL | ((RDCU_U32)(type) << 4))
#define RDHO_UNIT_MAX 16
#define RDHO_UNIT_TYPE_MAX 2 /* DOS RDCU_UT_SLOT, after NONE and FIXED. */
#define RDHO_BIOS_MAX 8
#define RDHO_BIOS_FIRST 0x80
#define RDHO_CD_MAX 8 /* the units of RDCUCD.SYS */
#define RDHO_NAMED_MAX 16
#define RDHO_NVME_MAX 2 /* NVMe controllers in a dock */
#define RDHO_NVME_NONE 0xFFFF /* the bdf of an empty row */
#define RDHO_NVME_UNSAFE 1 /* written back: data written to the drive may be lost */
#define RDHO_BIOS_SERVED 1
/* DOS served the disk over UAS (record 0046, section 9.8): a unit's or a CD drive's
   `transport`, a BIOS disk's `state` beside RDHO_BIOS_SERVED. Without it Windows
   keeps the disk at that place on Bulk-Only. */
#define RDHO_UNIT_UAS 1
#define RDHO_BIOS_UAS 2
/* RDHO_SETTINGS uas_flags */
#define RDHO_UAS_OFF 1          /* RdcUsbDosNoUas */
#define RDHO_BIOS_CYL_MAX 1024
#define RDHO_BIOS_HEAD_MAX 255
#define RDHO_BIOS_SPT_MAX 63
#define RDHO_MOUSE_SIZE 16 /* Resident mq_flags through mb_absy. */
#define RDHO_SETTING_MAX RDCU_SET_COUNT
#define RDHO_LOW 0x500UL
#define RDHO_HIGH 0xA0000UL
#define RDHO_SW_WIN 1
#define RDHO_SW_NOVXD 2
#define RDHO_SW_IRQ 4
#define RDHO_SW_MULTITT 8
/* Parts of the enhanced mode driver the user left out (record 0055, section 6). */
#define RDHO_SW_NOSER 16
#define RDHO_SW_NOSND 32
#define RDHO_SW_NOCAM 64
#define RDHO_SW_OFFER (RDHO_SW_WIN | RDHO_SW_IRQ | RDHO_SW_MULTITT | RDHO_SW_NOSER | \
                       RDHO_SW_NOSND | RDHO_SW_NOCAM)
/* DOS opts uses descending exclusion bits from UHCI through xHCI. */
#define RDHO_OPT_NOUHCI 0x00200000UL
/* /NOHID and /NOMSC: the devices are left alone in Windows as in DOS. */
#define RDHO_OPT_NOHID 0x0080UL
#define RDHO_OPT_NOMSC 0x0100UL
#define RDHO_OPT_NOROUTE 0x00400000UL /* /NOROUTE: Intel port routing as found */

/* The settings the class drivers read by name, handed over as pairs of an id
   and a value, so that the next one needs no new layout: the id, the DOS
   setting's key, the name the class asks. An id is never used again; a pair
   whose id the reader does not know is passed over, and id 0 is no pair. */
#define RDHO_NAMED_LIST(X) \
    X(1, HIDREPORTWHEEL, "RdcUsbHidReportWheel") \
    X(2, HIDMOUSEINTERVAL, "RdcUsbHidMouseInterval") \
    X(3, HIDTOUCHHOLDTIME, "RdcUsbHidTouchHoldTime") \
    X(4, STORAGEMAXDISKS, "RdcUsbStorageMaxDisks") \
    X(5, STORAGEMAXTRANSFERKB, "RdcUsbStorageMaxTransferKB") \
    X(6, UASNOATAPASSTHROUGH, "RdcUsbUasNoAtaPassThrough") \
    X(7, UASFASTRESET, "RdcUsbUasFastReset") \
    X(8, UASMAXCOMMANDS, "RdcUsbUasMaxCommands") \
    X(9, UASFIXEDTAG, "RdcUsbUasFixedTag")

enum { RDHO_SETTING_APPLICABLE, RDHO_SETTING_UNKNOWN, RDHO_SETTING_EXCLUDED };

#if RDCU_SET_COUNT > 13
#error "Review rdho_setting_state for the new core settings"
#endif

static __inline RDCU_U32 rdho_setting_state(RDCU_U32 id, RDCU_U32 opts)
{
    RDCU_U32 exclude = 0;

    switch (id) {
    case RDCU_SET_XHCI_COMMAND_TIMEOUT_MS:
#ifdef RDCU_SET_XHCI_EXTENDED_TBC
    case RDCU_SET_XHCI_EXTENDED_TBC:
#endif
#ifdef RDCU_SET_XHCI_PACKET_ALIGN
    case RDCU_SET_XHCI_PACKET_ALIGN:
    case RDCU_SET_XHCI_DOORBELL_READBACK:
#endif
    case RDCU_SET_USB3_HUBS:
        exclude = RDHO_OPT_NOUHCI >> 3;
        break;
    case RDCU_SET_OHCI_OUT_PACKETS:
        exclude = RDHO_OPT_NOUHCI >> 1;
        break;
    case RDCU_SET_AMD_SMBUS_REV:
    case RDCU_SET_MAX_PCI_BUS:
#ifdef RDCU_SET_ISO_BEFORE_INTERRUPT
    case RDCU_SET_ISO_BEFORE_INTERRUPT:
#endif
        exclude = RDHO_OPT_NOUHCI >> 2;
        break;
    case RDCU_SET_DEBUG_LEVEL:
    case RDCU_SET_HUB_MULTI_TT:
#ifdef RDCU_SET_ISO_QUEUE_MS
    case RDCU_SET_ISO_QUEUE_MS:
#endif
    case RDCU_SET_VENDOR_CONFIG:
        break;
    default:
        return RDHO_SETTING_UNKNOWN;
    }
    return opts & exclude ? RDHO_SETTING_EXCLUDED : RDHO_SETTING_APPLICABLE;
}

enum { RDHO_REVOKED, RDHO_OFFERED };
enum { RDHO_WIN30 = 1, RDHO_WIN31 };
enum { RDHO_PENDING, RDHO_DECLINED, RDHO_PREPARED, RDHO_RUNNING, RDHO_EXIT };
enum { RDHO_EXCLUDED, RDHO_RELEASED, RDHO_LEFT_OFF, RDHO_CANDIDATE };
enum { RDHO_UNTOUCHED, RDHO_STARTING, RDHO_STARTED, RDHO_CLEAN,
       RDHO_FENCED, RDHO_UNFENCED };

/* Exit payload proof. The publisher writes phase last. */
#define RDHO_EXIT_SAFE 1
#define RDHO_EXIT_RETAIN 2
#define RDHO_IRQ_PROVED 0x100UL

/* DOS's ownership of a row's interrupt line at 1605h. Only an exclusive
   line of this driver's stage 4 may be virtualized under /IRQ. */
#define RDHO_IRQ_UNOWNED 0
#define RDHO_IRQ_EXCLUSIVE 1

/* The lines stage 4 can admit (record 0004, section 5.2): not 0 to 2,
   the cascade's partner 8, 13, or the IDE lines 14 and 15. */
static __inline int rdho_irq_line_valid(RDCU_U32 line)
{
    return line >= 3 && line <= 12 && line != 8;
}

#pragma pack(push, 1)
typedef struct {
    RDCU_U16 offset, segment;
} RDHO_FAR;

typedef struct {
    RDCU_U32 low, high;
} RDHO_U64;

typedef struct {
    RDCU_U32 signature;
    RDCU_U16 size, version;
    RDCU_U32 generation;
    RDCU_U8 state, target;
    RDCU_U8 switches, reserved0;    /* RDHO_SW_*, from INIT */
    RDCU_U32 contract;
    RDCU_U8 package[RDHO_PACKAGE_SIZE];
    RDHO_FAR mouse;
    RDCU_U16 mouse_size;
    RDCU_U8 pci_count, unit_count, bios_count, pci_mechanism, last_bus, reserved1;  /* reserved1: 0 as offered; the Windows driver writes at its close
                                   the BIOS disks it saw present the whole time, bit k for 80h + k (record 0015) */
} RDHO_HEADER;

typedef struct {
    RDCU_U16 bdf;
    RDCU_U8 type, disposition;
    RDCU_U16 vendor, device;
    RDCU_U8 class_code, subclass, interface_code, revision;
    RDCU_U32 bar[6];
    RDCU_U16 subsystem_vendor, subsystem_device;
    RDCU_U8 irq_line, irq_owner; /* RDHO_IRQ_*; the line only when exclusive */
    RDCU_U8 reserved[6];
} RDHO_PCI;

typedef struct {
    RDCU_U32 id, value, state;
} RDHO_SETTING;

typedef struct {
    RDCU_U32 opts, opts2, ownership;
    RDCU_U16 pointer_speed;
    RDCU_U8 log_level, slot_request;
    RDCU_U16 version, count;
    RDHO_SETTING entries[RDHO_SETTING_MAX];
    /* the DOS linear address of the sound bridge's block (rdcuwcb.inc); 0: none */
    RDCU_U32 bridge;
    RDCU_U32 uas_bot_drive;     /* RdcUsbDosBotDrive, vendor << 16 | product; 0 none */
    RDCU_U8 uas_flags;          /* RDHO_UAS_* */
    RDCU_U8 reserved[3];
} RDHO_SETTINGS;

typedef struct {
    RDCU_U8 letter, type, state, partition;
    RDCU_U32 key, key2;
    RDHO_U64 start;
    RDCU_U32 sectors, serial;
    RDCU_U8 media_generation, transport, reserved[2];
    RDCU_U32 crc;               /* of the disk's first 512 bytes; 0 not known */
    RDCU_U32 port, route;       /* the disk's place (rdcuplac.h); port 0 not known */
} RDHO_UNIT;

typedef struct {
    RDCU_U8 drive, state;
    RDCU_U16 cylinders, heads, sectors_per_track;
    RDCU_U32 key, key2;
    RDHO_U64 capacity;
    RDCU_U32 crc, port, route;  /* as RDHO_UNIT's */
} RDHO_BIOS;

/* The drive of a unit of the CD device, by its unit number. */
typedef struct {
    RDCU_U8 present, transport, reserved[2];
    RDCU_U32 key, key2, port, route;    /* as RDHO_UNIT's */
} RDHO_CD;

/* One setting of RDHO_NAMED_LIST that DOS has a value for. */
typedef struct {
    RDCU_U32 id, value;
} RDHO_NAMED;

/* A storage device stopped for its removal (record 0010, section 24.4), by its place
   (rdcuplac.h); port 0: a free row. applied: a bit for each slot of the side that
   holds the controllers, set once that slot's disk was stopped or left; the side
   that leaves them clears it. seen: a device was at the place on this side. here:
   this side made the stop, so its watch stops nothing more by itself. */
#define RDHO_STOP_MAX 8
#define RDCU_STOR_FULL (-64)    /* rdcu_stor_remove: the list has no row for another stop */
typedef struct {
    RDCU_U32 port, route;
    RDCU_U16 applied;
    RDCU_U8 seen, here;
} RDHO_STOP;

/* An NVMe controller of a dock, offered only after DOS's stop of it came out clean:
   CC.EN 0 and bus master off (record 0052). Never the computer's own drive. */
typedef struct {
    RDCU_U16 bdf;               /* RDHO_NVME_NONE: the row is empty */
    RDCU_U16 vendor, device, flags;     /* flags: 0 as offered; RDHO_NVME_UNSAFE set by Windows' driver */
    RDCU_U32 class_rev;         /* configuration dword 8 */
    RDCU_U32 bar0, barlen;      /* physical address of BAR0 and its length */
    RDCU_U32 generation;        /* the header's */
    /* The controller's memory, DOS's own in its locked block, never Windows': six
       4 KB pages (admin queues, I/O queues, PRP list, Identify) and the 64 KB
       bounce buffer. DOS does not touch it until Windows has ended. */
    RDCU_U32 pages_pa, bounce_pa;
} RDHO_NVME;

/* What disks may lack across a hand-over (design record 0002, section 4.55). DOS writes its
   marks after the stop's flush; the Windows driver takes them all, and before its
   controllers stop writes back what it has then, with word RDHO_LOST_KNOWN, which DOS takes
   once in place of its own. A mark is a disk's identity, last block and block size (bits 0
   to 15 of ssize), with the last block's bits 32 to 39 at RDHO_MARK_HIGH; a
   row with block size 0 is free; RDHO_MARK_FLUSHED with the size: a flush has told it,
   a removal has not. unnamed: 24 bits for the losses past the table
   (rdculost.c). */
#define RDHO_LOST_MAX   8
#define RDHO_LOST_KNOWN 1
#define RDHO_MARK_FLUSHED 0x80000000UL
#define RDHO_MARK_HIGH  16
typedef struct {
    RDCU_U32 key, key2, last, ssize;
} RDHO_MARK;

typedef struct {
    RDCU_U8 word, unnamed[3];
    RDHO_MARK marks[RDHO_LOST_MAX];
} RDHO_LOST;

typedef struct {
    RDCU_U32 generation;
    RDCU_U8 phase, terminal, reserved0[2];
    RDHO_FAR v86_entry;
    RDCU_STATUS reason;
    RDCU_U32 pci[RDHO_PCI_MAX];
} RDHO_RESULT;

typedef struct {
    RDHO_HEADER header;
    RDCU_U32 tables_phys, tables_bytes;
    RDCU_U32 dma_phys, dma_bytes;
    RDCU_U16 resident_segment, resident_bytes;
    RDCU_U16 eligible;          /* a bit for each PCI row Windows may start */
    RDCU_U16 reserved;
    RDHO_RESULT result;
} RDHO_BLOCK;

typedef struct {
    RDCU_U32 signature;
    RDCU_U16 size, version;
    RDCU_U32 generation;        /* the header's, copied as the rows are finished */
    RDCU_U32 reserved;
    RDHO_PCI pci[RDHO_PCI_MAX];
    RDHO_SETTINGS settings;
    RDHO_UNIT units[RDHO_UNIT_MAX];
    RDHO_BIOS bios[RDHO_BIOS_MAX];
    RDHO_CD cds[RDHO_CD_MAX];
    RDHO_STOP stops[RDHO_STOP_MAX];
    RDHO_NAMED named[RDHO_NAMED_MAX];
    RDHO_LOST lost;
    RDHO_NVME nvme[RDHO_NVME_MAX];
} RDHO_TABLES;
#pragma pack(pop)

#endif
