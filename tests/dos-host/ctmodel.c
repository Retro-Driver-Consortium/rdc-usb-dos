/* ctmodel.c - the DOS host on rdc-usb-core's host contract (design record
   0002, section 4.47): src/dos/rdcusvc.c's services and src/dos/rdcuhcc.c's
   controllers, with rdcuos.c's heap, pages and waits, against a model of
   configuration space and a model of the core's entries.

   Written new in rdc-usb-dos; test code, not a driver of this project. Built
   for the build host with Open Watcom 2, and with GCC, with
   -DRDCU_ON_CONTRACT and rdc-usb-core's src/include, and run by
   scripts\build.ps1 -Target src; a failure stops the build, and altered
   copies (ctalter.py) must each fail it.

   rdcucpu.h's ports are inline instructions, so this file stands in for it
   (its guard defined here: the ports reach the model of configuration
   mechanism #1) and includes rdcuos.c, rdcusvc.c and rdcuhcc.c. The work
   stack is a model: a wait parks only where the test says the call is on it
   and its budget spent, and a park moves the clock to the wait's end.

   What it checks:

   - one set of services with design record 0034's Thunderbolt handles
     (its section 11.2; question 919), rdcutsv.c built in: a handle told
     from a controller's record, each kind's calls reaching its own side,
     the exchange's old value, the fine count across the time base's wrap;

   - the services: memory zeroed; pages aligned as asked, a boundary kept by
     the alignment, a block larger than its boundary, an alignment or a
     boundary not a power of two refused, a page given back used again and
     never for a controller whose memory is kept; the pool's reclamation:
     twelve pages freed one at a time, as a controller's release frees its
     pool and its devices' scratch pages, all taken again and the same
     pages every cycle, four cycles leaving the pool as it was; a run
     given back in one call taken in parts of another size; the page
     passed over for an alignment taken again; a second free of a page
     changing nothing; the controller lock, the poll and staging locks
     counted, a wait with one held served inline; the events of both kinds,
     a wait's answers in the
     contract's order (cancelled over signalled over timed out), a sleep and
     a wait with the cancel word set answering cancelled at once without a
     park, a parked wait ended by the word, gone never replaced by stopping
     and a reason of neither ignored; configuration space by the byte, the
     word and the dword, a read past 256 bytes short and zeroed, a write
     past them refused, another function's read bounded by the last bus, Bus
     Master Enable cleared alone; the settings table: every entry, each
     answer as the seam gave it;
   - the controllers: the table from record 0008's, a function left and a
     type the switches leave not taken, a window above 4 GB and one of the
     wrong kind refused; the start in the order EHCI, UHCI, OHCI, xHCI, each
     start's fields (polled, the Command register as first read, the
     windows, the settings); a failed start closed and released, never
     stopped, and not started again; the poll path, the interrupt entry then
     the deferred entry of each started controller; the passes, each
     controller's work entry when woken, at its time or after its period,
     in the table's order; the stop order (the cancel word, the work entry
     until idle, the stop, the close, the release) in the reverse order of
     the types; a start afresh with the word cleared; the hand-back in the
     order OHCI, UHCI, EHCI, xHCI; the destroy of every controller but one
     whose memory is kept;
   - the devices: a present recorded, given to the class side's binding
     where there is one, its absence dropping it;
   - rdcuusbc.c's second part (record 0002, section 4.47), with rdcuirq.c
     built in: the registers of each controller as found, a type the
     switches leave said once; stage 4 on RdcuCtlDelivery: an admitted
     controller started for its line and moved to polling at once, a switch
     on refused for one started polled, the poll path leaving a live one's
     interrupt entry to its handler, an interrupt call asking the live one
     and running one poll path, a live one whose line is held asked before
     the poll path, the core's own move seen once, a move asked, a switch on
     refused leaving it not live, the pass's moves held while a work
     sequence is parked and made after it; the stop
     asked with no cancel word and the registers kept, not answered before
     its bound, at the bound every controller's bus mastering cleared alone
     and the started ones' cancel word set, then no flush and no hand-back;
     the start afresh with a base address register written back, the
     Command register last with bus mastering off; a suspend's stop flushed
     and held with the controllers running, another stop not answered while
     a hold is to end, any other stop flushed with every hold ended; a stop
     asked during a start made after it, a start asked then owed; the BIOS
     hand-back at a suspend's stop, none at a resume event's stop, made
     alone at a restart after it before the restart is answered; a start
     given up at a fence, a start parked at a fence failed at its step and
     its write of Bus Master Enable kept clear; the hand-over's in list left off, not started
     again, handed on at the stop's answer with one whose halt was not
     proven, never handed back, nor its PCI device's other functions; the
     class side's reset steps, kept transfers and tick; the unload keeping
     the block for a controller left off; the figures;
   - the class side bound (section 4.47.3), its calls each a model's that
     counts them: the summary for the shell (a refused start's line, the
     controllers left alone, one above 4 GB and the started ones, a device's
     line with its ports from the root and its interface's class, the storage
     side's lines), sent only in a call of the boot loop, once; the init
     entry's calls of the storage and HID sides and the log's level from /D;
     the timer entry's calls of the storage side (a BIOS disk's sector, a
     request) and the HID side's; one pass of the worker running the class
     side's service; the interface's input devices and each device's driver
     from the glues' bits (HidFunction, MscBound) and a hub by its class, a
     device stopped for its removal marked until it is presented again, the
     answers of a refused stop, and the log's level set: this host's, the
     class side's and the core's at its next start;
   - design record 0034 on the contract (section 4.47.4), the connection
     managers' and the hot plug's units models that count their calls: every
     function the scan found given to the connection managers' scan before
     the first controller is made, their starts asked after the start, the
     boot wait going on while one starts up to its bound; no controller
     started with a hot plug port watched, the worker going on; the hot
     plug's additions queued and made between the passes, none while a stop
     is asked, an EHCI before its companion of the same device, each taken
     into the table and started polled; a told identity that reads another
     not added, nor a type the switches leave or a function the table of
     those left leaves; an addition of a later generation waiting for the removal of
     the earlier; a removal stopping it as gone and keeping it in its slot,
     as the core keeps a controller that went, and its replacement, after it
     or in a freed slot before it, the one that runs there and the one the
     list of controllers names; a slot a stop freed in neither the
     interface's tree nor its list of controllers, nor counted found; a
     function the core's create refuses and one whose window cannot be
     served taken out again with nothing written; the kept record of a
     departure not handed on to the loader nor left off by its in list, a
     halt not proven still handed on; a stop asked while an
     addition's start was parked keeping the new one's registers; a stop asked: its storage device stopped for
     its removal, the controller stopped not gone, its decoding and bus
     mastering cleared, the answer given back; a controller whose halt was
     not proven kept in its slot, not freed; the hot plug's stop taking out
     every controller it gave; the connection managers suspended at a
     suspend's stop and stopped at any other, a stop after a suspend
     winning, the answer held until their part ends, at a stop before the
     boot wait's end too; resumed at the start; their handles run by the
     timer entry while USB runs; a handle's kept block or a connection
     manager not torn down keeping the XMS block at the unload; the
     Thunderbolt view from rdcutb.c. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include <stddef.h>
#define RDCUCPU_H
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned long u32;
typedef unsigned long long u64;
typedef signed char s8;
typedef signed short s16;
typedef signed long s32;
typedef signed long long s64;
#ifndef NULL
#define NULL ((void *)0)
#endif
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
u8 inb(u16 port);
u16 inw(u16 port);
u32 inl(u16 port);
void outb(u16 port, u8 v);
void outw(u16 port, u16 v);
void outl(u16 port, u32 v);

u64 rdtsc64(void);
#ifndef __WATCOMC__
#define __cdecl
#endif

/* Existing DOS binding fixtures keep their class-side doubles. The real
   serial glue is linked separately and uses the adapter's own entries. */
#define RdcuClChConfig ModelClChConfig
#define RdcuClChDev ModelClChDev
#define RdcuClAcResetBegin ModelClAcResetBegin
#define RdcuClAcResetRestore ModelClAcResetRestore
#define RdcuClAcResetEnd ModelClAcResetEnd
#define RdcuClAcXferKept ModelClAcXferKept

#include "rdcuhost.h"
/* rdcuapid.c later uses the DOS interface meaning of RDCU_E_IO. */
enum { CORE_E_IO = RDCU_E_IO };
#include "rdcucore.h"
#define RDCU_TEST_HO19
#include "rdcutest.h"
#include "rdcuirq.h"
#include "rdcuos.c"
#include "rdcusvc.c"
#include "rdcutsv.c"
#include "ctxchg.h"
#include "rdcupsw.h"
static int psw_no_reason;
static RDCU_STATUS routing_reapply(const RDCU_PSW_IO *io, RDCU_PSW_STATE *state,
                                   RDCU_U32 *reason)
{
    if (psw_no_reason) return RDCU_E_FAILED;
    return RdcuPswReapply(io, state, reason);
}
enum { CORE_E_BUSY = RDCU_E_BUSY };
#define RdcuPswReapply routing_reapply
#include "rdcuhcc.c"
#undef RdcuPswReapply
#include "rdcuirq.c"

/* rdcutsv.c's rdcuplt.h (design record 0034, section 11.2; question 919):
   what its eleven services on a Thunderbolt handle reach, as little as the
   case below asks of them */
void *rdcu_plt_alloc(unsigned long size) { return rdcu_heap_alloc((u32)size); }
void rdcu_plt_free(void *p) { rdcu_heap_free(p); }
void *rdcu_plt_dma_alloc(unsigned long size, unsigned long align, unsigned long *phys)
{
    u32 ph = 0;
    void *p = rdcu_dma_take((u32)size, (u32)align, &ph);
    *phys = ph;
    return p;
}
void rdcu_plt_dma_free(void *p, unsigned long size) { rdcu_dma_give(p, (u32)size); }
static int plt_kept;
void rdcu_plt_dma_keep(void) { plt_kept++; }
unsigned long rdcu_plt_ms(void);
unsigned long rdcu_plt_ticks(void);
unsigned long rdcu_plt_khz(void) { return 1000; }
void rdcu_plt_stall(unsigned long us);
int rdcu_plt_log(const char *line) { (void)line; return 1; }
static u32 plt_cfg_reads;
unsigned long rdcu_plt_cfg_read(unsigned long loc, unsigned long off, unsigned long len)
{
    (void)loc; (void)off; (void)len;
    plt_cfg_reads++;
    return 0x12345678UL;
}
void rdcu_plt_cfg_write(unsigned long loc, unsigned long off, unsigned long len, unsigned long val)
{
    (void)loc; (void)off; (void)len; (void)val;
}
unsigned long rdcu_plt_pci_last(void) { return 2; }
void rdcu_plt_pci_raise(unsigned long bus) { (void)bus; }
volatile void *rdcu_plt_map(unsigned long phys, unsigned long len) { (void)phys; (void)len; return 0; }
unsigned long rdcu_plt_rd32(volatile void *base, unsigned long off) { (void)base; (void)off; return 0; }
void rdcu_plt_wr32(volatile void *base, unsigned long off, unsigned long val) { (void)base; (void)off; (void)val; }
void rdcu_plt_deferred(void) {}
int rdcu_plt_budget_spent(void) { return 0; }
void rdcu_plt_budget_start(void) {}
struct rdcu_ctx *rdcu_ctx_current(void) { return 0; }
int rdcu_ctx_park(unsigned long not_before) { (void)not_before; return 0; }

/* rdcuusbc.c, the contract form's work stack, stop, start and shell's calls:
   its stack's functions renamed, so that the units above keep this file's
   model of the work stack; the core's header block (RDCU_HDR) a model's */
static u32 hdr_model[16];
#undef RDCU_HDR
#define RDCU_HDR hdr_model
#define rdcu_park usbc_park
#define rdcu_inline_poll usbc_inline_poll
#define rdcu_on_work_stack usbc_on_work_stack
#define rdcu_budget_spent usbc_budget_spent
void usbc_park(u32 not_before, void *ev);
void usbc_inline_poll(void);
int usbc_on_work_stack(void);
int usbc_budget_spent(void);
static u32 ivt_model[256];             /* the real-mode vector table, for the work body's interrupt scan */
#define RDCU_IVT(n) ivt_model[(n) & 255]
#include "rdcuusbc.c"
#undef rdcu_park
#undef rdcu_inline_poll
#undef rdcu_on_work_stack
#undef rdcu_budget_spent
static u8 bios_locks = 0x20;           /* num lock on, the BIOS data area's 40:17h for rdcu_api_input */
#define RDCU_BIOS_LOCKS bios_locks
#include "rdcuapid.c"
#include "rdculost.c"

/* the storage core's slots, as the hand-over asks them which devices are bound over UAS:
   one slot, of device ho_slot_dev (RDCU_FN_USBTREE's id), over ho_slot_protocol */
static unsigned ho_slot_dev;
static UCHAR ho_slot_protocol;
ULONG UsbScsiSlotCount = 1;
void UsbScsiGetSlot(int slot, SCSI_SLOT_INFO *info)
{
    memset(info, 0, sizeof(*info));
    info->DevIndex = 0xFF;
    if (slot != 0 || ho_slot_dev == 0) return;
    info->Present = 1;
    info->DevIndex = (UCHAR)(ho_slot_dev - 1);
    info->Protocol = ho_slot_protocol;
}
/* rdcublk.h's names of the block layer's memory helpers, this file's own again */
#undef memcpy
#undef memset
#undef memcmp

/* the log's text ring (rdculgx.c, record 0007, section 16), which rdcuapid.c reads: not under test here,
   its own model is lgxmodel.c */
unsigned long rdcu_lgx_read(char *out, unsigned long max) { (void)out; (void)max; return 0; }
int rdcu_lgx_export(unsigned long mode, unsigned long epoch, unsigned long next, unsigned char *out,
                    unsigned long max, unsigned long *got)
{
    (void)mode; (void)epoch; (void)next; (void)out; (void)max;
    *got = 0;
    return RDCU_LGX_FAILED;
}

/* ---- the class side as rdcuusbc.c and rdcuapid.c call it on the contract
   (record 0002, section 4.47.3): each a model that counts its calls ---- */
static int cs_order;                    /* the class side's first calls and the first create, in order */
static int cs_sreg, cs_hreg, cs_sinit, cs_hinit, cs_boot, cs_serve, cs_take, cs_bios, cs_htimer;
static RDCU_DEV *cs_kdev, *cs_sdev;     /* the device a keyboard and a mouse are on; the one storage is bound on */
static int cs_remove_answer, win_slots;
static u32 win_slot_reads;
static u32 cs_removed = 0xFFFFFFFFUL;
void rdcu_stor_register(void) { cs_sreg++; if (cs_order) cs_order = cs_order * 10 + 2; }
#if RDCU_API_V09
static RDCU_DEV *ct_hid_dev;
static int ct_hid_hot;
void ct_hid_register_real(void);
#endif
void rdcu_hid_register(void)
{
    cs_hreg++;
    if (cs_order) cs_order = cs_order * 10 + 3;
#if RDCU_API_V09
    if (ct_hid_dev != NULL) ct_hid_register_real();
#endif
}
/* rdcuapid.c's calls into the list of devices stopped for their removal (rdcustop.c,
   under test in stoplistmodel.c): no row, no slot with a device */
void rdcu_stop_rows_use(RDHO_STOP *rows) { (void)rows; }
int rdcu_stopped_dev(u32 dev) { (void)dev; return 0; }
/* Only the class registration edge is observed. The serial row itself is
   registered by the image worker through the same glue as in RDCUCORE.BIN. */
static int cs_ser, cs_bridge;
static const RDCUCL_CB_ROW *cs_serial_row, *cs_bridge_row;
static RDCU_DEV *cs_serial_dev;
#if RDCU_API_V09
static RDCU_XFER *cs_serial_control, *cs_serial_rx;
static unsigned char cs_ep0, cs_in, cs_out, cs_notify;
static unsigned cs_wire_step, cs_first_line, cs_first_rx, cs_accepted_rx;
static int cs_line_done, cs_rx_after_line;

static void cs_complete(RDCU_XFER **pending, RDCU_STATUS status, unsigned long actual)
{
    RDCU_XFER *x = *pending;
    *pending = NULL;
    x->Status = status;
    x->Actual = actual;
    x->Complete(x);
}
#endif
static ULONG cs_room = RDCUCL_CB_ROWS_MAX;
static struct rdcu_req serial_slot;
static struct rdcu_ser_area serial_area;
/* The startup fixture offers no serial device or pipe to the class adapter. */
RDCU_STATUS RdcuCtlFrame(RDCU_CTL *ctl, RDCU_FRAME *now)
{ (void)ctl; (void)now; return RDCU_E_NOT_SUPPLIED; }
RDCU_STATUS RdcuPipeIsoInfo(RDCU_PIPE *pipe, RDCU_ISO_INFO *info)
{ (void)pipe; (void)info; return RDCU_E_NOT_SUPPLIED; }
RDCU_U32 RdcuDevControl(RDCU_DEV *dev, const RDCU_U8 *setup,
                        RDCU_U32 length, RDCU_U32 policy, RDCU_U32 *bytes)
{
    (void)dev; (void)setup; (void)length; (void)policy; (void)bytes;
    return RDCU_CTL_NOT_SENT;
}
RDCU_U32 RdcuDevControlData(RDCU_DEV *dev, void *buffer, RDCU_U32 max)
{ (void)dev; (void)buffer; (void)max; return 0; }
RDCU_STATUS RdcuXferCancel(RDCU_PIPE *pipe)
{ (void)pipe; return RDCU_E_NOT_SUPPLIED; }
RDCU_STATUS RdcuDevSelectAlt(RDCU_DEV *dev, RDCU_U32 number, RDCU_U32 alternate)
{ (void)dev; (void)number; (void)alternate; return RDCU_E_NOT_SUPPLIED; }
RDCU_STATUS RdcuDevReset(RDCU_DEV *dev, RDCU_U32 kind)
{ (void)dev; (void)kind; return RDCU_E_NOT_SUPPLIED; }


#if RDCU_API_V09
/* Keep the other class fixtures on their existing models. The HID fixture
   runs the real DOS registration, class walk, HID row and HID core. */
#define RdcuClCbRegister ct_cb_register
#define RdcuClCbRoom ct_cb_room
#define RdcuClCbPresentReport ct_cb_present_report
#define RdcuClCbPresent ct_cb_present
#define RdcuClCbAbsent ct_cb_absent
#define RdcuClCbAbsentDone ct_cb_absent_done
#define RdcuClCbService ct_cb_service
#define RdcuClCbTick ct_cb_tick
#include "rdcuclcb.c"
#undef RdcuClCbRegister
#undef RdcuClCbRoom
#undef RdcuClCbPresentReport
#undef RdcuClCbPresent
#undef RdcuClCbAbsent
#undef RdcuClCbAbsentDone
#undef RdcuClCbService
#undef RdcuClCbTick

#define HidFunction ct_hid_function
#define HidKeyboardCount ct_hid_keyboard_count
#define HidMouseCount ct_hid_mouse_count
#include "rdcuhdsg.c"
#undef HidFunction
#undef HidKeyboardCount
#undef HidMouseCount

#define rdcu_hid_register ct_hid_register_real
#define rdcu_hid_init ct_hid_init
#define rdcu_hid_timer ct_hid_timer
#define rdcu_hid_figures ct_hid_figures
#include "rdcuhid.c"
#undef rdcu_hid_register
#undef rdcu_hid_init
#undef rdcu_hid_timer
#undef rdcu_hid_figures

/* Only the keyboard controller and BIOS edge is faked. */
struct rdcu_kq_stats rdcu_kqst;
void rdcu_kq_init(u32 lin) { (void)lin; }
void rdcu_ptr_init(u32 lin) { (void)lin; }
void rdcu_kq_poll(void) {}
u32 rdcu_kq_typematic(u32 *bx) { *bx = 0; return 0; }
int rdcu_typematic(u32 bx, u32 *delay, u32 *rate)
{ (void)bx; (void)delay; (void)rate; return 0; }
u8 plat_kbd_leds(void) { return 0; }
void rdcu_key_event(u32 usage, int brk) { (void)usage; (void)brk; }
void plat_mouse(int x, int y, int dz, int dw, int buttons)
{ (void)x; (void)y; (void)dz; (void)dw; (void)buttons; }
void plat_mouse_abs(int x, int y, int dz, int dw, int buttons)
{ (void)x; (void)y; (void)dz; (void)dw; (void)buttons; }

static RDCUCL_CB_ROW ct_hid_row;
static unsigned ct_hid_offers;
static u32 ct_hid_at_offer;
static RDCUCL_STATUS ct_hid_answer;

static RDCUCL_STATUS ct_hid_attach(RDCU_HOST *host, RDCU_DEV *dev,
                                 const UCHAR *iface, const UCHAR *end)
{
    ct_hid_offers++;
    ct_hid_at_offer = rdcu_hcc_devs[0].xfer_state;
    ct_hid_answer = HidRow.Attach(host, dev, iface, end);
    return ct_hid_answer;
}

#endif

/* The rows left: the serial glue registers its two only where both fit. */
ULONG RdcuClCbRoom(void) { return cs_room; }
RDCUCL_STATUS RdcuClCbRegister(const RDCUCL_CB_ROW *row)
{
#if RDCU_API_V09
    if (ct_hid_dev != NULL && row == &HidRow) {
        ct_hid_row = *row;
        ct_hid_row.Attach = ct_hid_attach;
        return ct_cb_register(&ct_hid_row);
    }
#endif
    if (strcmp(row->Name, "serial") == 0) {
        cs_serial_row = row;
        cs_ser += cs_order == 123 && row->Class == 2 && row->SubClass == 2 ? 1 : 2;
    } else if (strcmp(row->Name, "serial-bridge") == 0) {
        cs_bridge_row = row;
        cs_bridge += cs_order == 123 && cs_ser == 1 && row->Class == 0xFF &&
            row->SubClass == RDCUCL_CB_ANY && !row->Leaving && !row->Left &&
            !row->Service && !row->Tick ? 1 : 2;
    }
    return RDCUCL_OK;
}
void rdcu_stor_init(const struct rdcu_params *p) { (void)p; cs_sinit++; }
u8 rdcu_mspeed;
void rdcu_hid_init(const struct rdcu_params *p) { rdcu_mspeed = (u8)p->mspeed; cs_hinit++; }
void rdcu_stor_boot(void) { cs_boot++; }
void rdcu_stor_summary(void (*say)(const char *fmt, ...)) { say("RDCUDOS: drive %c: a USB disk's partition %u\n", 'D', 1UL); }
/* an INT 13h request goes through rdcustor.c's states (rdcu_stor_take, rdcu_stor_serve) */
static struct rdcu_req ct_i13;
void rdcu_stor_serve(void)
{
    cs_serve++;
    if (ct_i13.state == RDCU_RQ_TAKEN) ct_i13.state = RDCU_RQ_DONE;
}
u32 rdcu_stor_take(u32 arg)
{
    cs_take++;
    if (arg != RDCU_TA_I13 || ct_i13.state != RDCU_RQ_NEW) return 0;
    ct_i13.state = RDCU_RQ_TAKEN;
    rdcu_work_wake = 1;
    return ct_i13.state;
}
void rdcu_stor_bios(void) { cs_bios++; }
u32 rdcu_stor_scratch(void) { return 0; }

static struct blkdev ho_bios_disk;
static unsigned ho_bios_served;
static u32 ho_bios_low, ho_bios_high;

const struct blkdev *rdcu_stor_bios_disk(unsigned index, u32 *low, u32 *high)
{
    if (!(ho_bios_served & (1U << index))) return NULL;
    *low = ho_bios_low;
    *high = ho_bios_high;
    return &ho_bios_disk;
}
/* rdcuwbs.c, the storage side of the link to the Windows 9x boot VxD (record 0051,
   section 6), which its own model tests (wbmodel.c, wbshmodel.py): no BIOS disk here */
int rdcu_wb_disk(u32 k, struct rdcu_wb_bdisk *o) { (void)k; (void)o; return 0; }
int rdcu_wb_disk_crc(u32 k, u32 n, u32 *crc) { (void)k; (void)n; (void)crc; return 0; }
void rdcu_wb_units_off(void) {}
void rdcu_wb_units_on(void) {}
void rdcu_wb_refind(u32 k) { (void)k; }
static u32 ct_slots_dev;
u32 rdcu_stor_slots(u32 dev, u32 *uas) { *uas = 0; return dev == ct_slots_dev ? 2 : 0; }
int rdcu_stor_remove(u32 dev) { cs_removed = dev; return cs_remove_answer; }
void rdcu_hid_timer(void) { cs_htimer++; }
void rdcu_hid_figures(const char *when) { (void)when; }
ULONG HidFunction(RDCU_DEV *d) { return d != NULL && d == cs_kdev ? HIDSG_F_KEYBOARD | HIDSG_F_MOUSE : 0; }
BOOLEAN MscBound(RDCU_DEV *d) { return (BOOLEAN)(d != NULL && d == cs_sdev); }
ULONG HidKeyboardCount(void) { return 1; }
ULONG HidMouseCount(void) { return 2; }
struct wincb *cb;
u8 *bounce;
int rdcu_blk_debug;
int blk_count(void) { return 0; }
static struct blkdev ho_unit_disk;
struct blkdev *blk_get(int i) { return i == 2 && ho_unit_disk.crc0 ? &ho_unit_disk : NULL; }
int cd_count(void) { return 0; }
static struct blkdev ho_cd;             /* unit 1's drive, while ho_cd_there */
static int ho_cd_there;
struct blkdev *cd_unit(int u) { return u == 1 && ho_cd_there ? &ho_cd : NULL; }
unsigned rdcu_cd_device(int unit) { return unit == 1 && ho_cd_there ? 4 : 0; }
int cd_dos_request(unsigned char *buf) { (void)buf; return 0; }
static u8 ident_ram[0x1000];
static u16 ident_base_kb = 640;

void *plat_rm(u32 segoff)
{
    u32 linear = (segoff >> 16) * 16 + (segoff & 0xFFFF);

    if (segoff == 0x413) return &ident_base_kb;
    if (linear >= 0x20000 && linear < 0x20000 + sizeof(ident_ram))
        return ident_ram + linear - 0x20000;
    return NULL;
}
void RdcuMsSlLog(ULONG level, const char *fmt, ...) { (void)level; (void)fmt; }
void rdcu_ini_logger(void (*log)(const char *line)) { (void)log; }
int rdcu_ini_read(const char *text, unsigned long len, const char *path) { (void)text; (void)len; (void)path; return 0; }
int rdcu_ini_count(void) { return 0; }
int rdcu_ini_get(struct rdcu_volrec *out, int max) { (void)out; (void)max; return 0; }
int rdcu_ini_set(const struct rdcu_volrec *in, int n) { (void)in; (void)n; return 0; }
unsigned long rdcu_ini_path(char *out, unsigned long max) { (void)out; (void)max; return 0; }
u32 rdcu_kq_flags(void) { return 0; }
u32 rdcu_kq_wheel(void) { return 0; }
u32 rdcu_kq_room(u32 *read) { *read = 0; return 15; }
u64 rdcu_mul64(u64 a, u32 b) { return a * b; }
u64 rdcu_shr64(u64 a, int n) { return a >> n; }
u64 rdcu_shl64(u64 a, int n) { return a << n; }
void *rdcu_memcpy(void *d, const void *s2, u32 n) { return memcpy(d, s2, n); }
void *rdcu_memset(void *d, int c, u32 n) { return memset(d, c, n); }
int rdcu_memcmp(const void *a, const void *b, u32 n) { return memcmp(a, b, n); }
void RdcuClUtCopy(PVOID to, const void *from, ULONG length) { memcpy(to, from, length); }
/* rdcuclb.c built in (section 4.47.3): the class side's entries it names, models */
static RDCU_DEV *cs_chdev;
static int cs_departed, cs_cfg;
static RDCUCL_CH_CONFIG cs_cfg_fn;
static unsigned ct_claimed, ct_uncertain;
#if RDCU_API_V09
static unsigned ct_eligible_during_attach;
#endif
RDCU_STATUS RdcuClCbPresentReport(RDCU_HOST *h, RDCU_DEV *d, unsigned *taken, unsigned *uncertain)
{
    if (d == cs_serial_dev) {
        RDCU_DEV_INFO di;
        RDCUCL_STATUS s;
        const RDCUCL_CB_ROW *row;

        RdcuDevInfo(d, &di);
        row = di.Config[14] == 2 ? cs_serial_row : cs_bridge_row;
        s = row->Attach(h, d, di.Config + 9, di.Config + di.ConfigLength);
        *taken = s == RDCUCL_OK;
        *uncertain = 0;
        return *taken ? RDCU_OK : RDCU_E_FAILED;
    }
#if RDCU_API_V09
    if (ct_hid_dev != NULL && d == ct_hid_dev)
        return ct_cb_present_report(h, d, taken, uncertain);
    if (ct_claimed || ct_uncertain) {
        struct rdcu_xfer_dev info;
        xfer_info(1, &info);
        ct_eligible_during_attach = info.eligible;
    }
#endif
    *taken = ct_claimed;
    *uncertain = ct_uncertain;
    return RDCU_OK;
}
RDCU_U32 RdcuClCbAbsent(RDCU_HOST *h, RDCU_DEV *d)
{
    ULONG ticket;
    (void)h;
    if (!cs_serial_dev || d != cs_serial_dev) return 0;
    cs_serial_row->Leaving(d);
    ticket = RdcuClChAbsent(d);
    cs_serial_row->Left(d);
    return ticket;
}
RDCU_BOOL RdcuClCbAbsentDone(RDCU_HOST *h, RDCU_U32 t) { (void)h; (void)t; return RDCU_TRUE; }
void RdcuClCbService(void) {}
void RdcuClCbTick(void) {}
void RdcuClAcResetBegin(RDCU_DEV *d) { (void)d; }
RDCU_STATUS RdcuClAcResetRestore(RDCU_DEV *d) { (void)d; return RDCU_OK; }
void RdcuClAcResetEnd(RDCU_DEV *d, RDCU_STATUS st) { (void)d; (void)st; }
RDCU_BOOL RdcuClAcXferKept(RDCU_XFER *x) { (void)x; return RDCU_FALSE; }
void RdcuClChConfig(RDCUCL_CH_CONFIG get) { cs_cfg_fn = get; cs_cfg++; if (cs_order == 0) cs_order = 1; }
RDCU_DEV *RdcuClChDev(const RDCUCL_HOST *host) { (void)host; return cs_chdev; }
RDCUCL_STATUS MscAttach(RDCU_HOST *h, RDCU_DEV *d, const UCHAR *i, const UCHAR *e) { (void)h; (void)d; (void)i; (void)e; return RDCUCL_OK; }
/* a storage glue that refuses one device, given through rdcu_cls_msc_attach */
static RDCU_DEV *cs_refused;
static RDCUCL_STATUS cs_attach(RDCU_HOST *h, RDCU_DEV *d, const UCHAR *i, const UCHAR *e)
{
    (void)h; (void)i; (void)e;
    return d == cs_refused ? RDCUCL_E_NOT_SUPPLIED : RDCUCL_OK;
}
void MscLeft(RDCU_DEV *d) { (void)d; }
void MscService(void) {}
void MscTick(void) {}
void rdcu_stor_departed(void) { cs_departed++; }
/* rdcumssn.h's name of the slot layer's setting, from rdcuapid.c's includes: rdcuos.c's own again */
#undef OsGetConfig
#include "rdcuclb.c"

static int fails, checks;

/* rdcu_hcc_signalled for one controller: its deadline due */
static int rdcu_hcc_signalled_one(u32 i)
{
    const struct RdcuHost *h = &rdcu_hcc[i];
    return h->state == HCC_STARTED && h->defer_set && (s32)(rdcu_ms() - h->defer_due) >= 0 && rdcu_hcc_signalled();
}

static void check(int ok, const char *what, u32 v)
{
    checks++;
    if (!ok) {
        fails++;
        printf("FAIL %s (%lu, %lx)\n", what, (unsigned long)v, (unsigned long)v);
    }
}

/* ---- the platform ---- */
u32 rdcu_opts, rdcu_opts2, rdcu_own, rdcu_have_tsc = 1, rdcu_mode;
static u32 now_us;
static int on_stack, budget_spent, parks, inline_polls, park_cancel, park_signalled;
static char logbuf[16384];

static u32 ms_offset;                   /* added to the clock, to reach its 32-bit wrap */
u32 rdcu_ms(void) { return now_us / 1000 + ms_offset; }
u32 rdcu_ticks(void) { return now_us; }
u32 rdcu_khz(void) { return 1000; }
static jmp_buf frozen_escape;
static unsigned frozen_stalls;
static int freeze_stalls;
void rdcu_udelay(u32 us)
{
    if (freeze_stalls) {
        if (++frozen_stalls == 8) longjmp(frozen_escape, 1);
    } else {
        now_us += us;
    }
}
u32 rdcu_log_line(const char *s) { rdcu_log(s); return 1; }
unsigned long rdcu_plt_ms(void) { return rdcu_ms(); }
unsigned long rdcu_plt_ticks(void) { return rdcu_ticks(); }
void rdcu_plt_stall(unsigned long us) { rdcu_udelay((u32)us); }
void rdcu_log(const char *s)
{
    size_t n = strlen(logbuf);
    if (n + strlen(s) < sizeof(logbuf)) strcat(logbuf, s);
}
void rdcu_logu(u32 v) { char b[16]; sprintf(b, "%lu", (unsigned long)v); rdcu_log(b); }
void rdcu_logx(u32 v) { char b[16]; sprintf(b, "%lx", (unsigned long)v); rdcu_log(b); }
static void poll_started_controllers(void)
{
    u32 i, now = rdcu_ms();
    for (i = 0; i < rdcu_hcc_n; i++) rdcu_hcc_poll(i, now);
}

int rdcu_on_work_stack(void) { return on_stack; }
int rdcu_budget_spent(void) { return budget_spent; }
void rdcu_inline_poll(void) { inline_polls++; }
/* a park moves the clock to the wait's end, or, with park_cancel, sets the
   cancel word of the first controller as the timer's stop would */
void rdcu_park(u32 not_before, void *ev)
{
    (void)ev;
    parks++;
#if RDCU_API_V09
    if (cs_serial_control) {
        if (cs_serial_control->Setup[1] == 0x20) cs_line_done = 1;
        cs_complete(&cs_serial_control, RDCU_OK, cs_serial_control->Length);
        return;
    }
#endif
    if (park_cancel) {
        /* the timer's look at the parked wait (rdcuusbc.c) before and after the word */
        park_signalled = rdcu_os_signalled(ev) ? 1 : 0;
        rdcu_hcc[0].cancel = RDCU_CANCEL_STOPPING;
        park_signalled |= rdcu_os_signalled(ev) ? 2 : 0;
        return;
    }
    now_us = not_before * 1000;
}
static u8 mmio[4][0x10000];
static u32 mmio_maps;
void *plat_mmio(u32 phys, u32 len)
{
    (void)phys;
    (void)len;
    return mmio[mmio_maps++ & 3];
}

/* what rdcuusbc.c calls beyond the units above: the work stack's switch, the
   clock, the log's ring, the figures' sources, and the storage side's calls,
   each counted */
/* the switch back to the core stack: nothing, or, for a run of the work body,
   a jump out of it at its first switch (class_side) */
static jmp_buf sw_out;
static int sw_jump;
static void (*sw_model)(void);
void __cdecl rdcu_switch(u32 *save, u32 sp)
{
    (void)save;
    (void)sp;
    if (sw_jump) longjmp(sw_out, 1);
    if (sw_model) sw_model();
}
void __cdecl rdcu_work_start(void) {}
u64 rdtsc64(void) { return 0; }
u64 tsc_base;
u32 ms_base;
u32 bios_ticks(void) { return 0; }
void rdcu_log_buffered(int on) { (void)on; }
void rdcu_log_drain(u32 max) { (void)max; }
u32 rdcu_stack_used(u32 lo, u32 hi, u32 fill) { (void)lo; (void)hi; (void)fill; return 0; }
u32 rdcu_muldiv(u32 a, u32 b, u32 c) { return c ? (u32)((u64)a * b / c) : 0; }
struct rdcu_log_stats rdcu_logst;
struct rdcu_pit_stats rdcu_pit;
struct rdcu_rtc_stats rdcu_rtc;
u32 rdcu_pit_ok(void) { return 1; }
u32 rdcu_pit_edges(void) { return 0; }
static int st_flush, st_hold, st_hold_end, st_hold_started, st_held, st_watch;
static u32 flush_state, flush_cancel;   /* the first controller's, when the flush ran */
static void (*flush_wait)(void);        /* the shell's calls while the flush is parked */
/* rdcublk.c's and rdcustor.c's, for what a disk may lack (record 0002, section 4.55) */
void rdcu_stor_flush(const char *why)
{
    (void)why;
    st_flush++;
    flush_state = rdcu_hcc[0].state;
    flush_cancel = rdcu_hcc[0].cancel;
    if (flush_wait) flush_wait();
}
void rdcu_stor_hold(void) { st_hold++; }
void rdcu_stor_hold_end(const char *why) { (void)why; st_hold_end++; }
void rdcu_stor_hold_started(void) { st_hold_started++; }
u32 rdcu_stor_held(void) { return (u32)st_held; }
u32 rdcu_stor_present(void) { return 0; }   /* rdcuback.c: its own test is backmodel.c */
void rdcu_wb_win_forget(void) { }
static u32 note_ms;                             /* the time Windows' note of the BIOS disks takes */
void rdcu_wb_win_note(void)                     /* rdcuwbs.c's: bmmodel.c */
{
    if (!note_ms) return;
    now_us += note_ms * 1000ul;
    rdcu_usb_timer(RDCU_TA_STOP);               /* the shell's call while the reads are parked */
}
void rdcu_wb_win_back(u32 kept) { (void)kept; }
void blk_keep_units(u32 mask) { (void)mask; }
void rdcu_stor_watch(void) { st_watch++; }
/* the stop list's forgetting of what it saw: how often, and after how many watches */
static int st_stoplist, st_stoplist_at;
void rdcu_stopped_hand_over(void) {}
void rdcu_stopped_unseen(void) { st_stoplist++; st_stoplist_at = st_watch; }
void rdcu_stor_figures(const char *when) { (void)when; }

/* configuration mechanism #1 over a model of eight functions */
static u8 cfg[RDHO_PCI_MAX + 1][256];
static u32 cfg_bdf[RDHO_PCI_MAX + 1], cfg_n, cf8;
static u32 cfg_reads, cfg_writes;

void rdcu_stor_reserve(void)
{
    win_slots++;
    win_slot_reads = cfg_reads;
}
static unsigned psw_pci, psw_routes, psw_binds, psw_bad_readback;
static int psw_trace, psw_refuse, psw_block_restore, refuse_legsup;
static void tr(const char *what, u32 i);

static void route_access(int write)
{
    u32 off = cf8 & 0xFC;
    psw_pci++;
    if (!psw_trace || off < 0xD0 || off > 0xDC) return;
    psw_routes++;
    if (off == 0xD0 || off == 0xD8) tr(write ? "w" : "r", off);
}
static int bme_stuck;                  /* that many clears of Bus Master Enable do not take */
static int cfg_find(u32 bdf)
{
    u32 i;
    for (i = 0; i < cfg_n; i++)
        if (cfg_bdf[i] == bdf) return (int)i;
    return -1;
}
static u8 *cfg_at(u32 off)
{
    int k = cfg_find((cf8 >> 8) & 0xFFFF);
    return k < 0 ? NULL : &cfg[k][(cf8 & 0xFC) + off];
}
u32 inl(u16 port)
{
    u8 *p;
    if (port == 0xCF8) return cf8;
    cfg_reads++;
    route_access(0);
    p = cfg_at(0);
    if (psw_bad_readback == 2 && (cf8 & 0xFC) == 0xD0 && p) {
        psw_bad_readback = 0;
        return (u32)(p[0] ^ 0x80) | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24;
    }
    return p == NULL ? 0xFFFFFFFFUL : (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24;
}
void outl(u16 port, u32 v)
{
    u8 *p;
    if (port == 0xCF8) {
        cf8 = v;
        return;
    }
    cfg_writes++;
    route_access(1);
    if ((cf8 & 0xFC) == 0xD0) {
        if (psw_block_restore) return;
        if (psw_bad_readback == 1) psw_bad_readback = 2;
    }
    p = cfg_at(0);
    if (p) {
        p[0] = (u8)v;
        p[1] = (u8)(v >> 8);
        p[2] = (u8)(v >> 16);
        p[3] = (u8)(v >> 24);
    }
}
static u8 master_imr = 0xFF, slave_imr = 0xFF;
static u8 slave_imr_at_bme_off;

void outw(u16 port, u16 v)
{
    u8 *p = (port & ~3) == 0xCFC ? cfg_at(port & 2) : NULL;
    if ((port & ~3) == 0xCFC) cfg_writes++;
    if (refuse_legsup && (cf8 & 0xFC) == 0xC0) return;
    if (p && (cf8 & 0xFC) == 4 && (p[0] & 4) && !(v & 4))
        slave_imr_at_bme_off = slave_imr;
    if (p && (cf8 & 0xFC) == 4 && !(port & 2) && (p[0] & 4) && !(v & 4) && bme_stuck) {
        bme_stuck--;                    /* the write is made and Bus Master Enable stays set */
        return;
    }
    if (p) {
        p[0] = (u8)v;
        p[1] = (u8)(v >> 8);
    }
}
void outb(u16 port, u8 v)
{
    u8 *p = (port & ~3) == 0xCFC ? cfg_at(port & 3) : NULL;
    if ((port & ~3) == 0xCFC) cfg_writes++;
    if (p) p[0] = v;
    if (port == 0x21) master_imr = v;
    if (port == 0xA1) slave_imr = v;
}
u8 inb(u16 port)
{
    if (port == 0x21) return master_imr;
    if (port == 0xA1) return slave_imr;
    if (port == 0x20 || port == 0xA0) return 0;   /* the request registers: nothing asked */
    return 0xFF;
}
static int start_keeps;                 /* a start that fails could not prove the halt */
static u8 *cfg_at_bdf(u32 bdf);
static u16 uhci_reg = 0;                /* what the UHCI's ports read */
u16 inw(u16 port) { (void)port; return uhci_reg; }

static u8 *cfg_at_bdf(u32 bdf) { return cfg[cfg_find(bdf)]; }

static void cfg_add(u32 bdf, u32 vid_did, u32 progif, u32 bar0, u32 bar1, u32 bar4)
{
    u8 *c = cfg[cfg_n];
    cfg_bdf[cfg_n++] = bdf;
    memset(c, 0, 256);
    c[0] = (u8)vid_did; c[1] = (u8)(vid_did >> 8); c[2] = (u8)(vid_did >> 16); c[3] = (u8)(vid_did >> 24);
    c[4] = 0x07; c[5] = 0x04;                   /* I/O, memory, bus master, Interrupt Disable */
    c[8] = 0x02; c[9] = (u8)progif; c[10] = 0x03; c[11] = 0x0C;
    c[0x10] = (u8)bar0; c[0x11] = (u8)(bar0 >> 8); c[0x12] = (u8)(bar0 >> 16); c[0x13] = (u8)(bar0 >> 24);
    c[0x14] = (u8)bar1; c[0x15] = (u8)(bar1 >> 8); c[0x16] = (u8)(bar1 >> 16); c[0x17] = (u8)(bar1 >> 24);
    c[0x20] = (u8)bar4; c[0x21] = (u8)(bar4 >> 8);
}

/* ---- the model of the core's entries: a trace of calls ---- */
static char trace[2048];
static RDCU_STATUS start_answer[8];
static RDCU_U32 work_answer[8], work_nb[8];
#if RDCU_API_V09
static int check_work_hold;
#endif
static int never_idle, halts;
static int idle_on_cancel;
static unsigned sweep_visits[2], unload_probes[2], unload_idle_at[2];
static int sweep_test, sweep_advance, sweep_park, unload_test;
static u32 iaa_wait, iaa_deadline, iaa_parked, iaa_wrong_delivery;
static RDCU_BOOL stop_answer[8], isr_answer[8];
static RDCU_STATUS delivery_answer[8];
static u32 none_failures[8];
static int fence_in_start = -1, fence_late;
static RDCU_START last_start;
static u32 last_cancel_at_stop, works_in_stop;
struct fctl {
    RDCU_CTL_HEAD head;
    u32 i;
    RDCU_STATUS (*psw_hook)(void *, RDCU_U32);
    void *psw_context;
};
static struct fctl fctls[8];
static int creates;
const RDCU_CORE RdcuCoreUhci, RdcuCoreOhci, RdcuCoreEhci, RdcuCoreXhci;
static RDCU_HOST *host_of[8];

static void tr(const char *what, u32 i)
{
    char b[24];
    sprintf(b, "%s%lu ", what, (unsigned long)i);
    if (strlen(trace) + strlen(b) < sizeof(trace)) strcat(trace, b);
}
static u32 idx(RDCU_CTL *c) { return ((struct fctl *)(void *)c)->i; }

static int create_refuse;              /* the core's create refuses (as the EHCI core the AMD-8111's) */
RDCU_STATUS RdcuCtlCreate(RDCU_HOST *host, const RDCU_PCI_ID *id, RDCU_CTL **ctl)
{
    u32 i;
    if (create_refuse) {
        *ctl = RDCU_NULL;
        return RDCU_E_NOT_SUPPLIED;
    }
    i = (u32)creates++;
    if (cs_order != 0 && cs_order < 1000) cs_order = cs_order * 10 + 4;
    (void)id;
    fctls[i].i = i;
    fctls[i].psw_hook = NULL;
    fctls[i].psw_context = NULL;
    host_of[i] = host;
    *ctl = (RDCU_CTL *)(void *)&fctls[i];
    tr("C", i);
    return RDCU_OK;
}
RDCU_STATUS RdcuXhciPswBind(RDCU_CTL *ctl,
                           RDCU_STATUS (*hook)(void *, RDCU_U32), void *context)
{
    struct fctl *f = &fctls[idx(ctl)];
    psw_binds++;
    if (psw_refuse) return RDCU_E_REFUSED;
    f->psw_hook = hook;
    f->psw_context = context;
    return RDCU_OK;
}

static int model_xhci_bme;
static u32 bme_at_start;

RDCU_STATUS RdcuCtlStart(RDCU_CTL *ctl, const RDCU_START *start, RDCU_STARTED *started)
{
    tr("S", idx(ctl));
    last_start = *start;
    check((last_start.Caps & RDCU_CAP_SEGMENT_BOUNDED) != 0,
          "the controller start carries the segment bound", host_of[idx(ctl)]->type);
    check((last_start.Caps & (RDCU_CAP_INTX_OWNED | RDCU_CAP_DMA_ZEROED)) == 0,
          "the controller start grants neither INTx ownership nor zeroed DMA", last_start.Caps);
    started->WorkPeriodMs = 50;
    if ((int)idx(ctl) == fence_in_start) {
        /* the fence comes while this start is parked before its enable: its
           step answers and its own write of Bus Master Enable */
        u8 c[2];
        RDCU_U32 mv;
        RDCU_STATUS s;
        rdcu_hcc_fence();
        /* past its last step (fence_late): no step to fail, the start succeeds */
        s = fence_late ? RDCU_OK : RdcuSvcCtlStep(host_of[idx(ctl)], RDCU_STEP_BEFORE_ENABLE);
        c[0] = 0x07;
        c[1] = 0x00;
        RdcuSvcPciWrite(host_of[idx(ctl)], 4, c, 2, &mv);
        return s;
    }
    if (model_xhci_bme) {
        RDCU_HOST *host = host_of[idx(ctl)];
        bme_at_start = rdcu_pci_found(host->bdf, 4) & 4;
        if (bme_at_start == 0) {
            RDCU_U32 moved;
            u8 command[2] = { 7, 1 };
            if ((start->Caps & RDCU_CAP_XHCI_RESTORE_BME) == 0)
                return RDCU_E_FAILED;
            if (RdcuSvcPciWrite(host, 4, command, 2, &moved) != RDCU_OK ||
                moved != sizeof(command) || (rdcu_pci_found(host->bdf, 4) & 4) == 0)
                return RDCU_E_FAILED;
        }
    }
    if (fctls[idx(ctl)].psw_hook) {
        RDCU_STATUS status;
        /* Model the real core's phase boundary before reset and Run. */
        tr("take", idx(ctl));
        tr("halt", idx(ctl));
        status = fctls[idx(ctl)].psw_hook(fctls[idx(ctl)].psw_context, RDCU_XHCI_PSW_APPLY);
        if (status != RDCU_OK) return status;
        tr("run", idx(ctl));
    }
    if (start_keeps && start_answer[idx(ctl)] != RDCU_OK) {
        cfg_at_bdf(host_of[idx(ctl)]->bdf)[4] |= 4;
        RdcuSvcDmaKeep(host_of[idx(ctl)]);
    }
    return start_answer[idx(ctl)];
}
RDCU_BOOL RdcuCtlInterrupt(RDCU_CTL *ctl) { tr("I", idx(ctl)); return isr_answer[idx(ctl)]; }
RDCU_STATUS RdcuCtlDelivery(RDCU_CTL *ctl, RDCU_U32 mode)
{
    u32 i = idx(ctl);
    tr(mode == RDCU_IRQ_NONE ? "N" : "L", i);
    if (mode == RDCU_IRQ_NONE && refuse_legsup) {
        const u8 mask[2] = { 0, 0x8F };
        RDCU_U32 moved;
        return RdcuSvcPciWrite(host_of[i], 0xC0, mask, sizeof(mask), &moved);
    }
    if (mode == RDCU_IRQ_NONE && none_failures[i]) {
        none_failures[i]--;
        return RDCU_E_FAILED;
    }
    return delivery_answer[i];
}
void RdcuCtlDeferred(RDCU_CTL *ctl) { tr("D", idx(ctl)); }
RDCU_U32 RdcuCtlWork(RDCU_CTL *ctl, RDCU_U32 *nb)
{
    u32 i = idx(ctl);
    if (sweep_test) {
        tr("W", i);
        ++sweep_visits[i];
        if (i == 0 && sweep_visits[i] == 1) {
            now_us += sweep_advance;
            if (sweep_park) usbc_park(rdcu_ms(), NULL);
        }
        *nb = rdcu_ms();
        return sweep_visits[i] < 3 ? RDCU_WORK_PASS_DONE : RDCU_WORK_IDLE;
    }
    if (unload_test && host_of[i]->cancel != RDCU_CANCEL_NONE) {
        tr("W", i);
        ++unload_probes[i];
        return unload_probes[i] == unload_idle_at[i] ? RDCU_WORK_IDLE : RDCU_WORK_PARKED;
    }
    if (never_idle && host_of[i]->cancel != RDCU_CANCEL_NONE) return RDCU_WORK_PARKED;
    tr("W", i);
#if RDCU_API_V09
    if (check_work_hold)
        check(host_of[i]->in_work && host_of[i]->work_last == RDCU_WORK_IDLE,
              "running work holds its controller sequence without replacing the last reply", i);
#endif
    if (iaa_wait && host_of[i]->cancel == RDCU_CANCEL_STOPPING) {
        /* Model the pinned EHCI core's 20 ms IAA wait with no delivered IAA. */
        if (!(slave_imr & 8) || !host_of[i]->live) iaa_wrong_delivery++;
        if (rdcu_ms() < iaa_deadline) {
            iaa_parked++;
            return RDCU_WORK_PARKED;
        }
        return RDCU_WORK_IDLE;
    }
    if (host_of[i]->cancel != RDCU_CANCEL_NONE) {
        works_in_stop++;
        return !idle_on_cancel && works_in_stop % 3 ? RDCU_WORK_PARKED : RDCU_WORK_IDLE;
    }
#if RDCU_API_V09
    if (ct_hid_dev != NULL && !rdcu_hcc_devs[0].dev) {
        if (!!booted == ct_hid_hot) RdcuSvcDevPresent(host_of[i], ct_hid_dev);
    }
#endif
    *nb = work_nb[i];
    return work_answer[i];
}
static RDCU_BOOL last_stop_gone;
RDCU_BOOL RdcuCtlStop(RDCU_CTL *ctl, RDCU_BOOL gone)
{
    u32 i = idx(ctl);
    last_stop_gone = gone;
    last_cancel_at_stop = host_of[i]->cancel;
#if RDCU_API_V09
    /* End the receive before absence retires its binding. The cancel word
       keeps the completion callback from submitting another receive. */
    if (cs_serial_rx) cs_complete(&cs_serial_rx, RDCU_E_CANCELLED, 0);
#endif
    if (cs_serial_dev) RdcuSvcDevAbsent(host_of[i], cs_serial_dev);
    tr("P", i);
    if (fctls[i].psw_hook && (gone || stop_answer[i])) {
        tr(gone ? "gone" : "halt", i);
        (void)fctls[i].psw_hook(fctls[i].psw_context,
                               gone ? RDCU_XHCI_PSW_GONE : RDCU_XHCI_PSW_RESTORE);
    }
    /* a halt is not proven by gone (rdcuhost.h, RdcuCtlStop): the core keeps
       a controller that went */
    if (gone && fctls[i].psw_hook) (void)RdcuSvcBusMasterOff(host_of[i]);
    if (!stop_answer[i] || gone) {
        RdcuSvcDmaKeep(host_of[i]);
        return RDCU_FALSE;
    }
    return stop_answer[i];
}
void RdcuCtlClose(RDCU_CTL *ctl) { tr("X", idx(ctl)); }
RDCU_BOOL RdcuCtlHalt(RDCU_CTL *ctl) { tr("H", idx(ctl)); halts++; return RDCU_TRUE; }
void RdcuCtlRelease(RDCU_CTL *ctl) { tr("R", idx(ctl)); }
RDCU_STATUS RdcuCtlBiosReturn(RDCU_CTL *ctl, RDCU_U32 *outcome)
{
    tr("B", idx(ctl));
    *outcome = RDCU_BIOS_NO_PROTOCOL;
    return RDCU_OK;
}
void RdcuCtlDestroy(RDCU_CTL *ctl) { tr("Z", idx(ctl)); }
RDCU_STATUS RdcuCtlBiosRecord(RDCU_CTL *ctl, RDCU_BIOS_RECORD *out) { (void)ctl; (void)out; return RDCU_E_REFUSED; }
static RDCU_DEV_INFO dev_info;
/* the api answers' devices, and their RdcuDevInfo (the apid() test) */
static RDCU_DEV *apid_devs[8];
static RDCU_DEV_INFO apid_infos[8];
static u32 apid_ndevs;
RDCU_STATUS RdcuDevInfo(RDCU_DEV *dev, RDCU_DEV_INFO *info)
{
    u32 i;
    for (i = 0; i < apid_ndevs; i++)
        if (apid_devs[i] == dev) {
            *info = apid_infos[i];
            return RDCU_OK;
        }
    *info = dev_info;
    return RDCU_OK;
}

/* The contract model leaves transfer progress to explicit completion. */
static RDCU_XFER *xfd_test_xfer;
static unsigned char xfd_test_pipe;
static unsigned xfd_test_opens, xfd_test_closes, xfd_test_resets;
#if RDCU_API_V09
static int xfd_test_nobw;
#endif

RDCU_PIPE *RdcuDevPipe0(RDCU_DEV *dev)
{
#if RDCU_API_V09
    if (cs_serial_dev && dev == cs_serial_dev) return (RDCU_PIPE *)&cs_ep0;
#endif
    (void)dev;
    return (RDCU_PIPE *)&xfd_test_pipe;
}

RDCU_STATUS RdcuPipeOpen(RDCU_DEV *dev, const RDCU_U8 *endpoint, RDCU_PIPE **pipe)
{
    xfd_test_opens++;
#if RDCU_API_V09
    if (cs_serial_dev && dev == cs_serial_dev) {
        switch (endpoint[2]) {
        case 0x81: *pipe = (RDCU_PIPE *)&cs_in; return RDCU_OK;
        case 0x02: *pipe = (RDCU_PIPE *)&cs_out; return RDCU_OK;
        case 0x83: *pipe = (RDCU_PIPE *)&cs_notify; return RDCU_OK;
        default: return RDCU_E_PARAM;
        }
    }
    if (xfd_test_nobw && (endpoint[3] & 3) == 3) return RDCU_E_NOBW;
#else
    (void)endpoint;
#endif
    *pipe = RdcuDevPipe0(dev);
    return RDCU_OK;
}

RDCU_STATUS RdcuPipeReset(RDCU_PIPE *pipe) { (void)pipe; xfd_test_resets++; return RDCU_OK; }
RDCU_STATUS RdcuPipeClose(RDCU_PIPE *pipe) { (void)pipe; xfd_test_closes++; return RDCU_OK; }
/* no device here has bulk streams */
RDCU_STATUS RdcuPipeStreamsQuery(RDCU_PIPE *p, RDCU_U32 *count, RDCU_U32 *answer)
{ (void)p; (void)count; (void)answer; return RDCU_E_NOT_SUPPLIED; }
RDCU_STATUS RdcuPipeStreamsOpen(RDCU_PIPE *p, RDCU_U32 count, RDCU_U32 declaration,
                                RDCU_PIPE **streams, RDCU_U32 *answer)
{ (void)p; (void)count; (void)declaration; (void)streams; (void)answer; return RDCU_E_NOT_SUPPLIED; }
RDCU_STATUS RdcuPipeStreamsClose(RDCU_PIPE *p) { (void)p; return RDCU_E_NOT_SUPPLIED; }

RDCU_STATUS RdcuXferSubmit(RDCU_PIPE *pipe, RDCU_XFER *xfer)
{
#if RDCU_API_V09
    if (pipe == (RDCU_PIPE *)&cs_ep0) {
        static const u8 coding[] = { 0, 0xC2, 1, 0, 0, 0, 8 };

        if (cs_serial_control) return CORE_E_BUSY;
        if (!cs_first_line && xfer->Setup[0] == 0x21 && xfer->Setup[1] == 0x20 &&
            xfer->Length == sizeof(coding) && !memcmp(xfer->Buffer, coding, sizeof(coding)))
            cs_first_line = ++cs_wire_step;
        cs_serial_control = xfer;
        return RDCU_OK;
    }
    if (pipe == (RDCU_PIPE *)&cs_in) {
        if (host_of[0]->cancel != RDCU_CANCEL_NONE) return CORE_E_BUSY;
        if (!cs_first_rx) {
            cs_first_rx = ++cs_wire_step;
            cs_rx_after_line = cs_line_done;
        }
        if (cs_serial_rx) return CORE_E_BUSY;
        if (!cs_accepted_rx) cs_accepted_rx = ++cs_wire_step;
        cs_serial_rx = xfer;
        return RDCU_OK;
    }
    if (pipe == (RDCU_PIPE *)&cs_notify || pipe == (RDCU_PIPE *)&cs_out) return CORE_E_BUSY;
#endif
    if (pipe != xfer->Pipe || xfd_test_xfer != NULL) return CORE_E_BUSY;
    xfd_test_xfer = xfer;
    return RDCU_OK;
}

RDCU_BOOL RdcuXferCancelOne(RDCU_PIPE *pipe, RDCU_XFER *xfer)
{
    return xfd_test_xfer == xfer && xfer->Pipe == pipe;
}

RDCU_U32 RdcuXferCancelRequest(RDCU_PIPE *pipe)
{
    return xfd_test_xfer != NULL && xfd_test_xfer->Pipe == pipe;
}

/* design record 0034's units on the contract (section 4.47.4): the entries
   of rdcutbo.c, rdcutb.c and rdcuhp.c that rdcuusbc.c and rdcuapid.c call */
static unsigned tbo_applies, tbo_opts2, tb_scan_n;
static int tb_scan_creates = -1, tb_boots, tb_runs, tb_downs, tb_down_how, tb_ups, tb_shut_answer, tb_down_wait;
static int hp_want, hp_settle, ej_calls;
static u32 tb_start_until, ej_dev;
static unsigned long tb_scan_locs[4];
void rdcu_tbo_apply(unsigned opts2)
{
    tbo_applies++;
    tbo_opts2 = opts2;
}
void rdcu_tb_scan(const unsigned long *locs, unsigned n, unsigned long missed)
{
    unsigned i;
    (void)missed;
    tb_scan_n = n;
    for (i = 0; i < n && i < 4; i++) tb_scan_locs[i] = locs[i];
    tb_scan_creates = creates;
}
void rdcu_tb_boot(void) { tb_boots++; }
int rdcu_tb_starting(void) { return (s32)(rdcu_ms() - tb_start_until) < 0; }
void rdcu_tb_run(void) { tb_runs++; }
void rdcu_tb_down(int how) { tb_downs++; tb_down_how = how; }
int rdcu_tb_down_done(void)
{
    if (tb_down_wait == 0) return 1;
    tb_down_wait--;
    return 0;
}
void rdcu_tb_up(void) { tb_ups++; }
static int shut_seq, nv_shut_at, tb_shut_at;
int rdcu_tb_shutdown(void) { tb_shut_at = ++shut_seq; return tb_shut_answer; }
/* rdcutbo.c's switches, which rdcuusbc.c reads for the NVMe side */
int rdcu_tb_notb, rdcu_tb_notbpcie;
/* design record 0052: the NVMe side as rdcuusbc.c calls it (rdcunvd.c), recorded */
static int nv_init_off = -1, nv_runs, nv_serves, nv_downs, nv_down_how, nv_down_wait, nv_ups, nv_fences;
static int nv_shut_answer;
void rdcu_nv_init(int off) { nv_init_off = off; }
static unsigned long nv_closes, nv_run_closed;
void rdcu_nv_close(void) { nv_closes++; }
void rdcu_nv_run(void)
{
    nv_runs++;
    nv_run_closed = nv_closes;
    nv_closes = 0;
}
void rdcu_nv_serve(void) { nv_serves++; }
int rdcu_nv_starting(void) { return 0; }
void rdcu_nv_down(int how) { nv_downs++; nv_down_how = how; }
void rdcu_nv_rollback(void) { rdcu_nv_down(RDCU_TB_STOP); }
int rdcu_nv_down_done(void)
{
    if (nv_down_wait == 0) return 1;
    nv_down_wait--;
    return 0;
}
static int nv_out_answer = 1;
int rdcu_nv_out(void) { return nv_out_answer; }
void rdcu_nv_up(void) { nv_ups++; }
void rdcu_nv_taken_back(void) { }
void rdcu_nv_fence_now(void) { nv_fences++; }
int rdcu_nv_shutdown(void) { nv_shut_at = ++shut_seq; return nv_shut_answer; }
void rdcu_nv_figures(void) {}
void rdcu_nvp_load(unsigned long own) { (void)own; }
unsigned long rdcu_nvb_unsafe_gone(void) { return 0; }
static int nv_offer_on[2];
int rdcu_nv_offered(unsigned i, struct rdcu_nv_offered *out)
{
    if (i >= 2 || !nv_offer_on[i]) return 0;
    out->bdf = (unsigned short)(0x500 + i);
    out->vendor = 0x144D;
    out->device = 0xA808;
    out->class_rev = 0x01080200UL;
    out->bar0 = 0xFE800000UL;
    out->barlen = 0x4000UL;
    out->pages_pa = 0x200000UL;
    out->bounce_pa = 0x210000UL;
    return 1;
}
unsigned rdcu_tb_view(void *out, unsigned max) { (void)out; return max == 0 ? 3u : 1u; }
int rdcu_hp_wanted(void) { return hp_want; }
int rdcu_hp_settling(void) { return hp_settle; }
u32 rdcu_tpl_kept;
int rdcu_stor_eject(u32 dev) { ej_calls++; ej_dev = dev; return 0; }
/* the button's two steps (rdcuej.c): the answers by device index */
static int may_answer[4], unl_answer[4];
static u32 may_calls;
int rdcu_stor_may_stop(u32 dev) { may_calls++; return dev < 4 ? may_answer[dev] : 0; }
int rdcu_stor_eject_unlisted(u32 dev) { ej_calls++; ej_dev = dev; return dev < 4 ? unl_answer[dev] : 0; }

/* the class side's binding */
static int binds, unbinds;
static RDCU_STATUS bind_present(RDCU_HOST *h, RDCU_DEV *d, unsigned *taken, unsigned *uncertain)
{
    (void)h;
    (void)d;
    *taken = 0;
    *uncertain = 1;
    binds++;
    return RDCU_E_NOT_SUPPLIED;
}
static RDCU_U32 bind_absent(RDCU_HOST *h, RDCU_DEV *d) { (void)h; (void)d; unbinds++; return 7; }
static int b_begin, b_restore, b_end, b_kept, b_service, b_tick;
static RDCU_STATUS b_end_status;
static void bind_begin(RDCU_DEV *d) { (void)d; b_begin++; }
static RDCU_STATUS bind_restore(RDCU_DEV *d) { (void)d; b_restore++; return RDCU_E_FAILED; }
static void bind_end(RDCU_DEV *d, RDCU_STATUS s) { (void)d; b_end++; b_end_status = s; }
static RDCU_BOOL bind_kept(RDCU_XFER *x) { (void)x; b_kept++; return RDCU_TRUE; }
static void bind_service(void) { b_service++; }
static void bind_tick(void) { b_tick++; }
static const struct rdcu_hcc_bind binder = { bind_present, bind_absent, NULL, NULL, bind_begin, bind_restore,
                                             bind_end, bind_kept, bind_service, bind_tick };

static u8 pool[80 * 4096 + 4096];

static void services(void)
{
    struct RdcuHost h, h2;
    RDCU_EVENT ev;
    RDCU_DEVADDR a;
    u8 *p, *q;
    u32 i, base = ((u32)pool + 4095) & ~4095UL, t0, v;
    RDCU_SETTING set[RDCU_SET_COUNT];
    u8 buf[8];
    RDCU_U32 moved;

    memset(&h, 0, sizeof(h));
    memset(&h2, 0, sizeof(h2));
    /* the pool at physical 100000h: the heap its first two fifths, 32 pages,
       pages after */
    rdcu_os_init(base, 0x100000UL, 80 * 4096, 2);
    p = (u8 *)RdcuSvcMemAlloc(100);
    check(p != NULL && p[0] == 0 && p[99] == 0, "memory zeroed", 0);
    RdcuSvcMemFree(p);

    p = (u8 *)RdcuSvcDmaAlloc(&h, 100, 64, 0, &a);
    check(p != NULL && (a & 4095) == 0 && a >= 0x100000UL + 16 * 4096, "a page for a small block", a);
    q = (u8 *)RdcuSvcDmaAlloc(&h, 4096, 8192, 0, &a);
    check(q != NULL && (a & 8191) == 0, "an alignment above a page kept", a);
    check(rdcu_os.dma_skipped == 1, "the page passed over counted", rdcu_os.dma_skipped);
    q = (u8 *)RdcuSvcDmaAlloc(&h, 3 * 4096, 0, 16384, &a);
    check(q != NULL && (a & 16383) == 0 && (a & ~16383UL) == ((a + 3 * 4096 - 1) & ~16383UL),
          "a boundary kept, the block not across it", a);
    check(RdcuSvcDmaAlloc(&h, 8192, 0, 4096, &a) == NULL && a == 0, "a block larger than its boundary refused", a);
    check(RdcuSvcDmaAlloc(&h, 64, 3000, 0, &a) == NULL, "an alignment not a power of two refused", 0);
    check(RdcuSvcDmaAlloc(&h, 64, 0, 6000, &a) == NULL, "a boundary not a power of two refused", 0);
    check(RdcuSvcDmaAlloc(&h, 0, 0, 0, &a) == NULL, "a block of no bytes refused", 0);
    RdcuSvcDmaFree(&h, p, 100);
    q = (u8 *)RdcuSvcDmaAlloc(&h, 100, 0, 0, &a);
    check(q == p && rdcu_os.dma_reused == 1, "a page given back used again", rdcu_os.dma_reused);
    h2.dma_kept = 1;
    RdcuSvcDmaFree(&h2, q, 100);
    check(RdcuSvcDmaAlloc(&h, 100, 0, 0, &a) != q, "a kept controller's page never handed out again", 0);

    /* the locks and a wait with one held */
    RdcuSvcCtlLock(&h);
    RdcuSvcPollLock(&h);
    check(rdcu_lock_depth == 2 && h.lock_depth == 1 && h.poll_depth == 1, "the locks counted", rdcu_lock_depth);
    on_stack = 1;
    budget_spent = 1;
    parks = 0;
    i = rdcu_os.breaches;
    RdcuSvcSleep(&h, 2);
    check(parks == 0 && rdcu_os.breaches == i + 1, "a wait with a lock held served inline", parks);
    RdcuSvcPollUnlock(&h, 0);
    RdcuSvcCtlUnlock(&h, 0);
    RdcuSvcStageUnlock(&h, 0);
    check(rdcu_lock_depth == 0 && h.stage_depth == 0, "an unlock of a lock not held changes nothing", rdcu_lock_depth);
    /* the timer lock (design record 0037, gap T): counted in the sum, so that a
       wait with it held is served inline, and let go */
    RdcuSvcTimerLock(&h);
    check(rdcu_lock_depth == 1 && h.timer_depth == 1, "the timer lock counted", rdcu_lock_depth);
    parks = 0;
    i = rdcu_os.breaches;
    RdcuSvcSleep(&h, 2);
    check(parks == 0 && rdcu_os.breaches == i + 1, "a wait with the timer lock held served inline", parks);
    RdcuSvcTimerUnlock(&h, 0);
    RdcuSvcTimerUnlock(&h, 0);
    check(rdcu_lock_depth == 0 && h.timer_depth == 0, "the timer lock let go, once", rdcu_lock_depth);

    /* the waits */
    t0 = rdcu_ms();
    check(RdcuSvcSleep(&h, 5) == RDCU_WAIT_ELAPSED && rdcu_ms() - t0 >= 5 && parks == 1, "a sleep parks and ends",
          rdcu_ms() - t0);
    RdcuSvcEventInit(&h, &ev, RDCU_EVENT_SYNCHRONIZATION);
    RdcuSvcEventSet(&h, &ev);
    check(RdcuSvcEventWait(&h, &ev, 10) == RDCU_WAIT_SIGNALLED, "a set event signalled", 0);
    check(RdcuSvcEventWait(&h, &ev, 10) == RDCU_WAIT_TIMED_OUT, "a synchronization event consumed", 0);
    RdcuSvcEventInit(&h, &ev, RDCU_EVENT_NOTIFICATION);
    RdcuSvcEventSet(&h, &ev);
    RdcuSvcEventWait(&h, &ev, 10);
    check(RdcuSvcEventWait(&h, &ev, 10) == RDCU_WAIT_SIGNALLED, "a notification event stays set", 0);
    RdcuSvcEventReset(&h, &ev);
    check(RdcuSvcEventWait(&h, &ev, 0) == RDCU_WAIT_TIMED_OUT, "a reset event times out", 0);
    RdcuSvcEventSet(&h, &ev);
    RdcuSvcWaitCancel(&h, RDCU_CANCEL_STOPPING);
    parks = 0;
    check(RdcuSvcEventWait(&h, &ev, 10) == RDCU_WAIT_CANCELLED && parks == 0, "cancelled over signalled, no park", 0);
    check(RdcuSvcSleep(&h, 10) == RDCU_WAIT_CANCELLED && parks == 0, "a sleep cancelled at once", 0);
    RdcuSvcWaitCancel(&h, RDCU_CANCEL_GONE);
    RdcuSvcWaitCancel(&h, RDCU_CANCEL_STOPPING);
    check(RdcuSvcWaitCancelled(&h) == RDCU_CANCEL_GONE, "gone never replaced by stopping", h.cancel);
    h.cancel = RDCU_CANCEL_NONE;
    RdcuSvcWaitCancel(&h, 7);
    check(h.cancel == RDCU_CANCEL_NONE, "a reason of neither ignored", h.cancel);
    /* a parked wait ended by the word: the timer's look at it, and the wait's own */
    rdcu_hcc[0].cancel = RDCU_CANCEL_NONE;
    park_cancel = 1;
    RdcuSvcEventReset(&h, &ev);
    check(RdcuSvcEventWait(&rdcu_hcc[0], &ev, 1000) == RDCU_WAIT_CANCELLED, "a parked wait ended by the word", 0);
    check(park_signalled == 2, "the timer resumes a parked wait when its word is set, not before", park_signalled);
    park_cancel = 0;
    rdcu_hcc[0].cancel = RDCU_CANCEL_NONE;
    on_stack = 0;
    budget_spent = 0;

    /* configuration space */
    cfg_n = 0;
    cfg_add(0x0010, 0x7112808DUL, 0x00, 0, 0, 0xC001);
    h.bdf = 0x0010;
    check(RdcuSvcPciRead(&h, 0, buf, 4, &moved) == RDCU_OK && moved == 4 && buf[0] == 0x8D && buf[3] == 0x71,
          "a dword read", moved);
    check(RdcuSvcPciRead(&h, 2, buf, 2, &moved) == RDCU_OK && buf[0] == 0x12 && buf[1] == 0x71, "a word read", buf[0]);
    memset(buf, 0x55, sizeof(buf));
    check(RdcuSvcPciRead(&h, 254, buf, 4, &moved) == RDCU_E_SHORT && moved == 0 && buf[0] == 0 && buf[3] == 0,
          "a read past 256 bytes short and zeroed", moved);
    buf[0] = 0x34; buf[1] = 0x12;
    check(RdcuSvcPciWrite(&h, 0x40, buf, 2, &moved) == RDCU_OK && cfg[0][0x40] == 0x34 && cfg[0][0x41] == 0x12,
          "a word written", cfg[0][0x40]);
    buf[0] = 0xAB; buf[1] = 0xCD; buf[2] = 0xEF;
    check(RdcuSvcPciWrite(&h, 0x45, buf, 3, &moved) == RDCU_OK && cfg[0][0x45] == 0xAB && cfg[0][0x47] == 0xEF &&
          cfg[0][0x44] == 0 && cfg[0][0x48] == 0, "an unaligned run written by the byte", cfg[0][0x46]);
    check(RdcuSvcPciWrite(&h, 255, buf, 2, &moved) == RDCU_E_PARAM && moved == 0, "a write past 256 bytes refused",
          moved);
    check(RdcuSvcPciReadAt(&h, 0, 2, 0, 0, buf, 4, &moved) == RDCU_OK && buf[0] == 0x8D, "another function read", 0);
    check(RdcuSvcPciReadAt(&h, 3, 2, 0, 0, buf, 4, &moved) == RDCU_E_PARAM && buf[0] == 0,
          "a bus past the last refused", buf[0]);
    check(RdcuSvcPciReadAt(&h, 0, 3, 0, 0, buf, 4, &moved) == RDCU_OK && buf[0] == 0xFF,
          "a function not there reads all ones", buf[0]);
    h.id.Vendor = cfg[0][0] | (cfg[0][1] << 8);
    h.id.Device = cfg[0][2] | (cfg[0][3] << 8);
    check(RdcuSvcBusMasterOff(&h) == RDCU_OK && cfg[0][4] == 0x03 && cfg[0][5] == 0x04,
          "Bus Master Enable cleared alone", cfg[0][4]);
    /* design record 0064: the core's word that it is gone does not keep it from being cut off while
       its place answers; the hot plug's does, and so does another function there */
    cfg[0][4] = 0x07;
    h.cancel = RDCU_CANCEL_GONE;
    check(RdcuSvcBusMasterOff(&h) == RDCU_OK && cfg[0][4] == 0x03, "one whose registers are gone cut off", cfg[0][4]);
    cfg[0][4] = 0x07;
    h.pulled = 1;
    check(RdcuSvcBusMasterOff(&h) == RDCU_OK && cfg[0][4] == 0x07, "one the hot plug told gone not written", cfg[0][4]);
    h.pulled = 0;
    h.id.Device ^= 1;
    check(RdcuSvcBusMasterOff(&h) == RDCU_OK && cfg[0][4] == 0x07, "another function at its place not written", cfg[0][4]);
    h.id.Device ^= 1;
    bme_stuck = 2;
    check(RdcuSvcBusMasterOff(&h) == RDCU_OK && cfg[0][4] == 0x03, "a write that does not take made again", bme_stuck);
    cfg[0][4] = 0x07;
    bme_stuck = 100;
    check(RdcuSvcBusMasterOff(&h) == RDCU_E_FAILED && bme_stuck == 97, "one that never takes said so", bme_stuck);
    bme_stuck = 0;
    cfg[0][4] = 0x03;
    h.cancel = RDCU_CANCEL_NONE;

    /* the settings */
    rdcu_mode = RDCU_MODE_DOS;
    rdcu_opts = OPT_DEBUG;
    rdcu_own = RDCU_SW_MULTITT;
    rdcu_svc_settings(set);
    for (i = 0, v = 1; i < RDCU_SET_COUNT; i++)
        if (set[i].Id != i) v = 0;
    check(v, "every setting at its index", 0);
#ifdef RDCU_SET_ISO_QUEUE_MS
    check(RDCU_SET_ISO_QUEUE_MS == 9 && RDCU_SET_COUNT > RDCU_SET_ISO_QUEUE_MS &&
          RDCU_SET_TABLE_VERSION >= 5,
          "version 5 has ten settings with the ISO queue duration at row 9", RDCU_SET_COUNT);
    check(set[RDCU_SET_ISO_QUEUE_MS].State == RDCU_SET_FOUND,
          "DOS marks the ISO queue duration found", set[RDCU_SET_ISO_QUEUE_MS].State);
    check(set[RDCU_SET_ISO_QUEUE_MS].Value == 320,
          "DOS gives the ISO queue 320 ms", set[RDCU_SET_ISO_QUEUE_MS].Value);
#endif
#ifdef RDCU_SET_XHCI_EXTENDED_TBC
    check(RDCU_SET_XHCI_EXTENDED_TBC == 8 &&
          set[RDCU_SET_XHCI_EXTENDED_TBC].State == RDCU_SET_ABSENT &&
          set[RDCU_SET_XHCI_EXTENDED_TBC].Value == RDCU_SET_XHCI_EXTENDED_TBC_DEFAULT,
          "DOS leaves setting 8 absent at the extended TBC default", set[RDCU_SET_XHCI_EXTENDED_TBC].Value);
#endif
#ifdef RDCU_SET_XHCI_PACKET_ALIGN
    check(RDCU_SET_XHCI_PACKET_ALIGN == 10 && RDCU_SET_XHCI_DOORBELL_READBACK == 11 &&
          RDCU_SET_ISO_BEFORE_INTERRUPT == 12 && RDCU_SET_COUNT == 13 && RDCU_SET_TABLE_VERSION == 7,
          "version 7 has thirteen settings, the two xHCI rules at rows 10 and 11", RDCU_SET_COUNT);
    check(set[RDCU_SET_XHCI_PACKET_ALIGN].State == RDCU_SET_ABSENT &&
          set[RDCU_SET_XHCI_PACKET_ALIGN].Value == RDCU_SET_XHCI_PACKET_ALIGN_DEFAULT &&
          set[RDCU_SET_XHCI_DOORBELL_READBACK].State == RDCU_SET_ABSENT &&
          set[RDCU_SET_XHCI_DOORBELL_READBACK].Value == RDCU_SET_XHCI_DOORBELL_READBACK_DEFAULT,
          "DOS leaves the xHCI packet alignment and doorbell read-back absent without a key or switch", 0);
    check(set[RDCU_SET_ISO_BEFORE_INTERRUPT].State == RDCU_SET_ABSENT &&
          set[RDCU_SET_ISO_BEFORE_INTERRUPT].Value == 1,
          "DOS leaves the recording before an interrupt pipe at the core's default", 0);
#endif
    check(set[RDCU_SET_OHCI_OUT_PACKETS].State == RDCU_SET_ABSENT &&
          set[RDCU_SET_OHCI_OUT_PACKETS].Value == RDCU_SET_OHCI_OUT_PACKETS_DEFAULT &&
          set[RDCU_SET_USB3_HUBS].State == RDCU_SET_ABSENT &&
          set[RDCU_SET_USB3_HUBS].Value == RDCU_SET_USB3_HUBS_DEFAULT &&
          set[RDCU_SET_VENDOR_CONFIG].State == RDCU_SET_ABSENT &&
          set[RDCU_SET_VENDOR_CONFIG].Value == RDCU_SET_VENDOR_CONFIG_DEFAULT &&
          set[RDCU_SET_AMD_SMBUS_REV].State == RDCU_SET_ABSENT &&
          set[RDCU_SET_AMD_SMBUS_REV].Value == RDCU_SET_AMD_SMBUS_REV_DEFAULT,
          "the other unset core settings keep their defaults", 0);
    check(set[RDCU_SET_MAX_PCI_BUS].Value == 2 && set[RDCU_SET_MAX_PCI_BUS].State == RDCU_SET_FOUND,
          "the last bus the PCI BIOS's", set[RDCU_SET_MAX_PCI_BUS].Value);
    check(set[RDCU_SET_DEBUG_LEVEL].Value == 3 && set[RDCU_SET_HUB_MULTI_TT].Value == 1, "/D and /MULTITT", 0);
    check(set[RDCU_SET_XHCI_COMMAND_TIMEOUT_MS].State == RDCU_SET_ABSENT &&
          set[RDCU_SET_XHCI_COMMAND_TIMEOUT_MS].Value == RDCU_SET_XHCI_COMMAND_TIMEOUT_DEFAULT,
          "a setting this host has not given absent, at the contract's default", 0);
    logbuf[0] = 0;
    rdcu_svc_xhci_timeout_init(1000);
    rdcu_svc_settings(set);
    check(set[RDCU_SET_XHCI_COMMAND_TIMEOUT_MS].State == RDCU_SET_FOUND &&
          set[RDCU_SET_XHCI_COMMAND_TIMEOUT_MS].Value == 1000,
          "/XHCITO gives the core a found timeout", set[RDCU_SET_XHCI_COMMAND_TIMEOUT_MS].Value);
    check(logbuf[0] == 0, "timeout logged only with /V", 0);
    rdcu_opts = OPT_VERBOSE;
    rdcu_svc_xhci_timeout_init(60000);
    check(strcmp(logbuf, "dos: xhci: command timeout 60000 ms\n") == 0, "/V logs the override", 0);
    logbuf[0] = 0;
    rdcu_svc_xhci_timeout_init(0xFFFFUL);
    rdcu_svc_settings(set);
    check(set[RDCU_SET_XHCI_COMMAND_TIMEOUT_MS].State == RDCU_SET_FOUND &&
          set[RDCU_SET_XHCI_COMMAND_TIMEOUT_MS].Value == RDCU_SET_XHCI_COMMAND_TIMEOUT_DEFAULT,
          "out of range /XHCITO selects the default", set[RDCU_SET_XHCI_COMMAND_TIMEOUT_MS].Value);
    check(strcmp(logbuf, "dos: xhci: command timeout 5000 ms\n") == 0, "/V logs the effective default", 0);
    rdcu_mode = RDCU_MODE_BOOT;
    logbuf[0] = 0;
    rdcu_svc_xhci_timeout_init(12000);
    rdcu_svc_settings(set);
    check(set[RDCU_SET_XHCI_COMMAND_TIMEOUT_MS].State == RDCU_SET_ABSENT &&
          set[RDCU_SET_XHCI_COMMAND_TIMEOUT_MS].Value == RDCU_SET_XHCI_COMMAND_TIMEOUT_DEFAULT && logbuf[0] == 0,
          "boot mode keeps the default without a DOS timeout log", 0);
    rdcu_mode = RDCU_MODE_DOS;
    rdcu_opts = 0;
    rdcu_own = 0;
    rdcu_svc_settings(set);
    check(set[RDCU_SET_DEBUG_LEVEL].State == RDCU_SET_ABSENT && set[RDCU_SET_HUB_MULTI_TT].State == RDCU_SET_ABSENT,
          "no switch, no setting found", 0);
}

/* The contract's release (record 0002, section 4.47): RdcuCtlRelease frees
   every page of a controller's pool and each device's scratch page, one call
   each through RdcuSvcDmaFree. A controller of more pages than the old
   eight-run cache kept gives them all back; repeated release and take leave
   the pool as it was. */
static void dma_reclaim(void)
{
    struct RdcuHost h;
    void *p[12];
    RDCU_DEVADDR a;
    u32 first[12], base, k, i, ok, skip0;
    u8 *r;

    memset(&h, 0, sizeof(h));
    /* a pool of the test's own: 80 pages, the heap two fifths, 32 pages, the
       rest DMA */
    rdcu_os_init(((u32)pool + 4095) & ~4095UL, 0x100000UL, 80 * 4096, 2);
    base = rdcu_os.dma_used;
    for (k = 0; k < 4; k++) {
        for (i = 0; i < 12; i++) {
            p[i] = RdcuSvcDmaAlloc(&h, 4096, 4096, 0, &a);
            check(p[i] != NULL && (a & 4095) == 0, "a page of a controller's twelve", i);
        }
        check(rdcu_os.dma_used == base + 12, "the twelve pages counted in use", rdcu_os.dma_used - base);
        if (k == 0) {
            for (i = 0; i < 12; i++) first[i] = (u32)p[i];
        } else {
            ok = 1;
            for (i = 0; i < 12; i++)
                if ((u32)p[i] != first[i]) ok = 0;
            check(ok, "the same twelve pages, every cycle", k);
        }
        /* the release's one page at a time */
        for (i = 0; i < 12; i++) RdcuSvcDmaFree(&h, p[i], 4096);
        check(rdcu_os.dma_used == base, "every page of the twelve given back", rdcu_os.dma_used - base);
    }
    /* a page given back twice is not taken twice */
    RdcuSvcDmaFree(&h, p[0], 4096);
    check(rdcu_os.dma_used == base, "a second free of a page changes nothing", rdcu_os.dma_used - base);

    /* a run given back in one call (a class adapter's buffer) taken in parts */
    r = (u8 *)RdcuSvcDmaAlloc(&h, 4 * 4096, 0, 0, &a);
    check(r != NULL, "a run of four pages", 0);
    RdcuSvcDmaFree(&h, r, 4 * 4096);
    p[0] = RdcuSvcDmaAlloc(&h, 2 * 4096, 0, 0, &a);
    p[1] = RdcuSvcDmaAlloc(&h, 2 * 4096, 0, 0, &a);
    check(p[0] == (void *)r && p[1] == (void *)(r + 2 * 4096), "a run taken in parts of another size", 0);
    RdcuSvcDmaFree(&h, p[0], 2 * 4096);
    RdcuSvcDmaFree(&h, p[1], 2 * 4096);
    check(rdcu_os.dma_used == base, "the parts given back", rdcu_os.dma_used - base);

    /* the page passed over for an alignment is not lost either */
    p[0] = RdcuSvcDmaAlloc(&h, 4096, 0, 0, &a);
    skip0 = rdcu_os.dma_skipped;
    p[1] = RdcuSvcDmaAlloc(&h, 4096, 8192, 0, &a);
    check(p[1] != NULL && (a & 8191) == 0 && rdcu_os.dma_skipped == skip0 + 1,
          "an alignment above a page kept, its page passed over counted", rdcu_os.dma_skipped - skip0);
    RdcuSvcDmaFree(&h, p[0], 4096);
    RdcuSvcDmaFree(&h, p[1], 4096);
    p[2] = RdcuSvcDmaAlloc(&h, 2 * 4096, 0, 0, &a);
    check(p[2] == p[0], "the page passed over handed out again", 0);
    RdcuSvcDmaFree(&h, p[2], 2 * 4096);
    check(rdcu_os.dma_used == base, "the pool as it was", rdcu_os.dma_used - base);
}

static void hide_add(u32 bdf, u32 type, u32 why)
{
    rdcu_hide.hc[rdcu_hide.n].bdf = (u16)bdf;
    rdcu_hide.hc[rdcu_hide.n].type = (u8)type;
    rdcu_hide.hc[rdcu_hide.n++].why = (u8)why;
}

static void controllers(void)
{
    u32 i, n;
    cfg_n = 0;
    memset(&rdcu_hide, 0, sizeof(rdcu_hide));
    /* a machine: an xHCI, an OHCI, a UHCI, an EHCI (in that scan order), a
       UHCI left by a list, an xHCI with its window above 4 GB, an OHCI whose
       BAR is I/O, and an EHCI the /NOEHCI switch would leave */
    cfg_add(0x0008, 0x00011B36UL, 0x30, 0xFEB00004UL, 0, 0);
    cfg_add(0x0010, 0x00038086UL, 0x10, 0xFEB10000UL, 0, 0);
    cfg_add(0x0018, 0x24C28086UL, 0x00, 0, 0, 0xC041);
    cfg_add(0x001A, 0x24CD8086UL, 0x20, 0xFEB20000UL, 0, 0);
    cfg_add(0x0020, 0x24C48086UL, 0x00, 0, 0, 0xC061);
    cfg_add(0x0028, 0x00011B36UL, 0x30, 0xFEC00004UL, 0x00000001UL, 0);
    cfg_add(0x0030, 0x00038086UL, 0x10, 0x0000E001UL, 0, 0);
    hide_add(0x0008, 0x30, RDCU_HW_TAKEN);
    hide_add(0x0010, 0x10, RDCU_HW_TAKEN);
    hide_add(0x0018, 0x00, RDCU_HW_TAKEN);
    hide_add(0x001A, 0x20, RDCU_HW_TAKEN);
    hide_add(0x0020, 0x00, RDCU_HW_NOHC);
    hide_add(0x0028, 0x30, RDCU_HW_TAKEN);
    hide_add(0x0030, 0x10, RDCU_HW_TAKEN);
    rdcu_opts = 0;
    n = rdcu_hcc_found();
    check(n == 6, "a function left not taken", n);
    check(rdcu_hcc[0].type == HCC_XHCI && rdcu_hcc[2].type == HCC_UHCI && rdcu_hcc[2].bar == 0xC040,
          "the types and UHCI's ports", rdcu_hcc[2].bar);
    check(rdcu_hcc[0].id.Class == RDCU_PCI_CLASS_XHCI && rdcu_hcc[0].id.Vendor == 0x1B36 &&
          rdcu_hcc[0].id.Device == 1 && rdcu_hcc[0].id.Revision == 2, "the identity", rdcu_hcc[0].id.Class);
    check(rdcu_hcc[4].state == HCC_REFUSED && rdcu_hcc[5].state == HCC_REFUSED && rdcu_hcc[0].state == HCC_FOUND,
          "a window above 4 GB and an I/O BAR refused", rdcu_hcc[4].state);
    rdcu_opts = OPT_NOEHCI;                     /* /NOEHCI: rdcu_hc_leave's bit 2 */
    check(rdcu_hcc_found() == 5 && rdcu_hcc[3].type != HCC_EHCI, "a type the switches leave not taken", 0);
    rdcu_opts = 0;
    rdcu_hcc_found();

    /* the start: EHCI, UHCI, OHCI, xHCI; the OHCI's start fails */
    trace[0] = 0;
    for (i = 0; i < 8; i++) {
        start_answer[i] = RDCU_OK;
        stop_answer[i] = RDCU_TRUE;
        work_answer[i] = RDCU_WORK_IDLE;
    }
    cfg[3][4] = 0x00; cfg[3][5] = 0x04;         /* the EHCI's Command register: nothing on, Interrupt Disable */
    start_answer[2] = RDCU_E_FAILED;            /* the third made: the OHCI */
    n = rdcu_hcc_start_all();
    /* made in the order EHCI (0, rdcu_hcc[3]), UHCI (1, [2]), OHCI (2, [1]), xHCI (3, [0]) */
    check(strcmp(trace, "C0 S0 C1 S1 C2 S2 X2 R2 C3 S3 ") == 0 && n == 3,
          "made and started EHCI, UHCI, OHCI, xHCI; a failed start closed and released", n);
    if (strcmp(trace, "C0 S0 C1 S1 C2 S2 X2 R2 C3 S3 ") != 0) printf("  trace: %s\n", trace);
    check(rdcu_hcc[1].state == HCC_FAILED && rdcu_hcc[0].state == HCC_STARTED, "the failed start's state",
          rdcu_hcc[1].state);
    check(last_start.IrqMode == RDCU_IRQ_NONE && last_start.Version == RDCU_CONTRACT_VERSION &&
          last_start.Size == sizeof(RDCU_START) && last_start.SettingCount == RDCU_SET_COUNT &&
          last_start.SettingsVersion == RDCU_SET_TABLE_VERSION && last_start.Settings != NULL &&
          last_start.Caps == RDCU_CAP_SEGMENT_BOUNDED && last_start.FineRate == 0 &&
          last_start.Firmware == NULL, "the start's fields", last_start.IrqMode);
    check(last_start.Windows[0].Kind == RDCU_WINDOW_MEMORY && last_start.Windows[0].Base != NULL &&
          last_start.Windows[0].Length == 0x10000UL, "an xHCI's window", (u32)last_start.Windows[0].Length);
    check(rdcu_hcc[3].pci_cmd == 0x0400 && cfg[3][4] == 0x02 && cfg[3][5] == 0x00 && host_of[0] == &rdcu_hcc[3],
          "the Command register as first read; memory decoding on, Interrupt Disable off", rdcu_hcc[3].pci_cmd);
    check(rdcu_hcc[2].state == HCC_STARTED && cfg[2][4] == 0x07, "UHCI's I/O decoding", cfg[2][4]);

    /* the poll path: the interrupt entry then the deferred entry of each started one, the table's order */
    trace[0] = 0;
    poll_started_controllers();
    check(strcmp(trace, "I3 D3 I1 D1 I0 D0 ") == 0, "the poll path", 0);
    if (strcmp(trace, "I3 D3 I1 D1 I0 D0 ") != 0) printf("  trace: %s\n", trace);

    /* the passes: each started one woken at its start; then by its time */
    trace[0] = 0;
    work_answer[3] = RDCU_WORK_PARKED;
    work_nb[3] = rdcu_ms() + 30;
#if RDCU_API_V09
    check_work_hold = 1;
#endif
    rdcu_hcc_pass();
#if RDCU_API_V09
    check_work_hold = 0;
#endif
    check(strcmp(trace, "W3 W1 W0 ") == 0, "a pass in the table's order", 0);
    work_nb[3] = rdcu_ms() + 1000;              /* its next park: past the steps below */
    trace[0] = 0;
    rdcu_hcc_pass();
    check(trace[0] == 0, "none due: no work entry", 0);
    now_us += 31000;
    rdcu_hcc_pass();
    check(strcmp(trace, "W3 ") == 0, "a parked one at its time", 0);
    trace[0] = 0;
    now_us += 20000;
    rdcu_hcc_pass();
    check(strcmp(trace, "W1 W0 ") == 0, "an idle one after its period", 0);
    trace[0] = 0;
    RdcuSvcWakeWork(&rdcu_hcc[2]);
    check(rdcu_work_wake == 1 && rdcu_hcc_signalled(), "a wake", 0);
    rdcu_hcc_pass();
    check(strcmp(trace, "W1 ") == 0, "the woken one alone", 0);
    RdcuSvcDeferAt(&rdcu_hcc[0], 10);
    RdcuSvcDeferAt(&rdcu_hcc[0], 5);
    RdcuSvcDeferAt(&rdcu_hcc[0], 20);
    check(rdcu_ms() > 50 && rdcu_hcc[0].defer_due == rdcu_ms() + 5, "a delay from now, the earliest kept",
          rdcu_hcc[0].defer_due);
    rdcu_hcc[0].defer_set = 0;
    rdcu_hcc[0].kick = 0;
    rdcu_hcc[0].wake = 0;
    ms_offset = 0xFFFFFFF0UL - rdcu_ms();       /* the clock 15 ms short of its wrap */
    RdcuSvcDeferAt(&rdcu_hcc[0], 40);           /* due past the wrap, at 24 */
    RdcuSvcDeferAt(&rdcu_hcc[0], 10);           /* due before it, at 0xFFFFFFFA: the earlier */
    check(rdcu_hcc[0].defer_due == 0xFFFFFFFAUL, "the earliest kept, the later past the wrap", rdcu_hcc[0].defer_due);
    rdcu_hcc[0].defer_set = 0;
    RdcuSvcDeferAt(&rdcu_hcc[0], 10);
    RdcuSvcDeferAt(&rdcu_hcc[0], 40);
    check(rdcu_hcc[0].defer_due == 0xFFFFFFFAUL, "the earliest kept, asked first", rdcu_hcc[0].defer_due);
    rdcu_hcc[0].defer_set = 0;
    RdcuSvcDeferAt(&rdcu_hcc[0], 20);           /* due at 4, past the wrap */
    now_us += 18000;                            /* the clock at 2, past the wrap */
    check(rdcu_ms() == 2 && !rdcu_hcc[0].kick && !rdcu_hcc_signalled_one(0), "a deadline past the wrap not due before it", rdcu_ms());
    now_us += 2000;
    check(rdcu_hcc_signalled_one(0), "due at it", rdcu_ms());
    rdcu_hcc[0].defer_set = 0;
    ms_offset = 0;
    now_us -= 20000;
    work_answer[3] = RDCU_WORK_IDLE;

    /* the stop order, xHCI, OHCI (failed: none), UHCI, EHCI; the xHCI's halt not proven */
    trace[0] = 0;
    stop_answer[1] = RDCU_FALSE;                /* the second made: the UHCI */
    works_in_stop = 0;
    n = rdcu_hcc_stop_all(0, 0);
    check(strstr(trace, "W3 W3 W3 P3 X3 R3 ") == trace, "the work entry until idle, then stop, close, release", 0);
    check(strcmp(trace, "W3 W3 W3 P3 X3 R3 W1 W1 W1 P1 N1 X1 R1 W0 W0 W0 P0 N0 X0 R0 ") == 0,
          "the stop in the reverse order of the types", 0);
    if (strcmp(trace, "W3 W3 W3 P3 X3 R3 W1 W1 W1 P1 N1 X1 R1 W0 W0 W0 P0 N0 X0 R0 ") != 0) printf("  trace: %s\n", trace);
    check(last_cancel_at_stop == RDCU_CANCEL_STOPPING, "the cancel word set before the stop", last_cancel_at_stop);
    check(n == 1 && rdcu_hcc[2].dma_kept && rdcu_hcc_kept() == 1, "a halt not proven: its memory kept", n);

    /* a start afresh: the stopped ones, not the failed one nor the kept one, the word cleared */
    trace[0] = 0;
    n = rdcu_hcc_start_all();
    check(strcmp(trace, "S0 S3 ") == 0 && n == 2 && rdcu_hcc[3].cancel == RDCU_CANCEL_NONE,
          "a start afresh, not of the failed one or the kept one", n);
    if (strcmp(trace, "S0 S3 ") != 0) printf("  trace: %s\n", trace);
    rdcu_hcc_stop_all(0, 0);

    /* a stop whose work entry answers parked twice before idle, on the work stack
       with the call's budget spent: each retry parks (the call returns to the
       timer and is resumed later) and none is a busy wait, the stop still made in
       its order; the retries a millisecond apart */
    trace[0] = 0;
    n = rdcu_hcc_start_all();
    check(n == 2, "both started, for the stop whose retries park", n);
    on_stack = 1;
    budget_spent = 1;
    works_in_stop = 0;
    parks = 0;
    inline_polls = 0;
    logbuf[0] = 0;
    trace[0] = 0;
    i = rdcu_ms();
    rdcu_hcc_stop_all(0, 0);
    check(strcmp(trace, "W3 W3 W3 P3 X3 R3 W0 W0 W0 P0 N0 X0 R0 ") == 0, "the stop parked between its retries made in its order", 0);
    check(parks == 4 && inline_polls == 0, "each retry of the stop parked, none waited inline", parks);
    check(rdcu_ms() - i >= 4 && rdcu_ms() - i < 10, "the retries a millisecond apart", rdcu_ms() - i);
    check(strstr(logbuf, "inline") == NULL, "no wait served inline on the work stack", 0);
    on_stack = 0;
    budget_spent = 0;

    /* a stop whose work entry never answers idle: halted and fenced, never
       stopped, closed, released or freed, not started again; on the work stack
       the retries park up to the stop's bound, as a stop in one call would
       not, and the bound still ends them */
    trace[0] = 0;
    n = rdcu_hcc_start_all();
    check(n == 2, "both started again", n);
    never_idle = 1;
    on_stack = 1;
    budget_spent = 1;
    parks = 0;
    trace[0] = 0;
    i = rdcu_hcc[0].bdf;
    cfg[0][4] = 0x06;
    rdcu_hcc_stop_all(0, 0);
    never_idle = 0;
    on_stack = 0;
    budget_spent = 0;
    check(parks >= 2 * (STOP_WORK_MS - 1), "a stop never idle parked at each retry up to its bound", parks);
    check(strstr(trace, "P3") == NULL && strstr(trace, "R3") == NULL && strstr(trace, "H3") != NULL &&
          rdcu_hcc[0].state == HCC_STUCK && rdcu_hcc[0].dma_kept, "a stop never idle: halted and kept", rdcu_hcc[0].state);
    check(cfg[0][4] == 0x02, "its bus mastering cleared", cfg[0][4]);
    check(halts == 2 && rdcu_hcc[3].state == HCC_STUCK, "each such controller halted", halts);
    trace[0] = 0;
    check(rdcu_hcc_start_all() == 0 && trace[0] == 0, "a stuck controller not started again", 0);

    /* the hand-back, OHCI, UHCI, EHCI, xHCI; then the destroy but of the kept one */
    trace[0] = 0;
    n = rdcu_hcc_bios_all();
    check(strcmp(trace, "B1 ") == 0 && n == 1 && rdcu_hcc[1].start_residual &&
          rdcu_hcc[1].bios_outcome == RDCU_BIOS_REFUSED,
          "a failed legacy start keeps its mask residual and receives no BIOS offer", n);
    if (strcmp(trace, "B1 ") != 0) printf("  trace: %s\n", trace);
    trace[0] = 0;
    rdcu_hcc_destroy_all();
    check(strcmp(trace, "Z2 ") == 0, "destroyed but the kept and stuck ones", 0);
    if (strcmp(trace, "Z2 ") != 0) printf("  trace: %s\n", trace);
    check(rdcu_hcc_started() == 0 && rdcu_hcc[2].state == HCC_STOPPED && rdcu_hcc_kept() == 3,
          "nothing runs, the kept ones' state kept", rdcu_hcc_kept());
}

static void devices(void)
{
    RDCU_DEV *d1 = (RDCU_DEV *)(void *)&fctls[6], *d2 = (RDCU_DEV *)(void *)&fctls[7];
    u32 i, n = 0;
    memset(rdcu_hcc_devs, 0, sizeof(rdcu_hcc_devs));
    rdcu_hcc_presents = 0xFFFFFFFFUL;
    dev_info.Device[8] = 0x81;
    dev_info.Device[9] = 0x07;
    check(RdcuSvcDevPresent(&rdcu_hcc[0], d1) == RDCU_OK && rdcu_hcc_devs[0].dev == d1 &&
          rdcu_hcc_devs[0].gen == 1 &&
          strstr(logbuf, "device 781:0 presented, port 0 of the root") != NULL, "a present recorded and logged", 0);
    rdcu_hcc_bind = &binder;
    check(RdcuSvcDevPresent(&rdcu_hcc[0], d2) == RDCU_E_NOT_SUPPLIED && binds == 1, "the binding's answer", binds);
    check(RdcuSvcDevAbsent(&rdcu_hcc[0], d1) == 7 && unbinds == 1 && rdcu_hcc_devs[0].dev == NULL,
          "an absence dropped, the binding's ticket", unbinds);
    check(RdcuSvcDevAbsentDone(&rdcu_hcc[0], 7) == RDCU_TRUE, "a ticket done where the binding has no look", 0);
    rdcu_hcc_bind = NULL;
    for (i = 0; i < RDCU_HCC_DEVS + 2; i++) n += rdcu_hcc_dev_add(&rdcu_hcc[0], d1);
    check(n == RDCU_HCC_DEVS - 1, "the table full", n);
}

/* ---- the seam form's parts on the contract (record 0002, section 4.47's second
   part): an EHCI at 00:03.0 and its UHCI companion at 00:03.1, both on line 11,
   an OHCI at 00:04.0 on line 10, and an xHCI /NOXHCI leaves ---- */
static struct rdcu_irq_block blk;
static struct rdcu_hand hb;

static void second_machine(void)
{
    u32 i;
    cfg_n = 0;
    memset(&rdcu_hide, 0, sizeof(rdcu_hide));
    memset(rdcu_hcc, 0, sizeof(rdcu_hcc));
    creates = 0;
    cfg_add(0x0018, 0x24CD8086UL, 0x20, 0xFEB20000UL, 0, 0);
    cfg_add(0x0019, 0x24C28086UL, 0x00, 0, 0, 0xC041);
    cfg_add(0x0020, 0x00038086UL, 0x10, 0xFEB10000UL, 0, 0);
    cfg_add(0x0028, 0x00011B36UL, 0x30, 0xFEB00004UL, 0, 0);
    cfg[0][0x3C] = 11;
    cfg[1][0x3C] = 11;
    cfg[2][0x3C] = 10;
    hide_add(0x0018, 0x20, RDCU_HW_TAKEN);
    hide_add(0x0019, 0x00, RDCU_HW_TAKEN);
    hide_add(0x0020, 0x10, RDCU_HW_TAKEN);
    hide_add(0x0028, 0x30, RDCU_HW_TAKEN);
    for (i = 0; i < 8; i++) {
        start_answer[i] = RDCU_OK;
        stop_answer[i] = RDCU_TRUE;
        work_answer[i] = RDCU_WORK_IDLE;
        isr_answer[i] = RDCU_FALSE;
        delivery_answer[i] = RDCU_OK;
    }
    rdcu_opts = OPT_NOXHCI;
    rdcu_mode = RDCU_MODE_DOS;
    rdcu_hcc_found();
}

/* a disk that needs long to flush its cache: Windows' start waits up to 30 s, any other stop 3 s */
static u32 slow_ms, slow_kind, slow_answer, slow_fenced;
static void slow_calls(void)
{
    now_us += slow_ms * 1000ul;
    slow_answer = apm_call(slow_kind);
    slow_fenced = rdcu_hcc_fenced;
}

static u32 slow_t0;
static void slow_silent(void)
{
    now_us += slow_ms * 1000ul;
}

static void slow_flush(void)
{
    static const struct {
        u32 first, during, ms, answer, fenced;
        const char *what;
    } cases[] = {
        { RDCU_TA_STOP | RDCU_TA_NEWSTOP | RDCU_TA_SLOWOK, RDCU_TA_STOP, 29999, RDCU_TR_FLUSHING, 0, "Windows' start waits for a slow flush" },
        { RDCU_TA_STOP | RDCU_TA_NEWSTOP | RDCU_TA_SLOWOK, RDCU_TA_STOP, 30000, RDCU_TR_STOPPED, 1, "a flush that never ends is fenced after 30 s" },
        { RDCU_TA_STOP | RDCU_TA_NEWSTOP | RDCU_TA_SLOWOK, RDCU_TA_STOPRS, 3000, RDCU_TR_STOPPED, 1, "a restart asked in the flush does not wait for it" },
        { RDCU_TA_STOP | RDCU_TA_NEWSTOP | RDCU_TA_SLOWOK, RDCU_TA_STOPAPM, 3000, RDCU_TR_STOPPED, 1, "a suspend asked in the flush does not wait for it" },
        { RDCU_TA_STOP | RDCU_TA_NEWSTOP | RDCU_TA_SLOWOK, RDCU_TA_STOPNH, 3000, RDCU_TR_STOPPED, 1, "a resume's stop asked in the flush does not wait for it" },
        { RDCU_TA_STOP | RDCU_TA_NEWSTOP, RDCU_TA_STOP, 3000, RDCU_TR_STOPPED, 1, "a caller that did not ask to wait keeps 3 s" },
        { RDCU_TA_STOPAPM | RDCU_TA_NEWSTOP | RDCU_TA_SLOWOK, RDCU_TA_STOPAPM, 3000, RDCU_TR_STOPPED, 1, "a suspend keeps 3 s" },
        { RDCU_TA_STOPNH | RDCU_TA_NEWSTOP | RDCU_TA_SLOWOK, RDCU_TA_STOPNH, 3000, RDCU_TR_STOPPED, 1, "a resume's stop keeps 3 s" }
    };
    u32 i, n = rdcu_hcc_n;

    rdcu_hcc_n = 0;                     /* the wait alone: no controller to stop */
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        memset(&apm, 0, sizeof(apm));
        rdcu_hcc_fenced = 0;
        slow_ms = cases[i].ms;
        slow_kind = cases[i].during;
        /* by the shell's own call, whose dispatch must know the action under its two flags */
        check(!(rdcu_usb_timer(cases[i].first) & (RDCU_TR_STOPPED | RDCU_TR_FLUSHING)) && apm.stop_req &&
              apm.slow_ok == (i < 5 ? RDCU_TA_SLOWOK : 0), "the slow flush's stop asked", i);
        flush_wait = slow_calls;
        apm_stop();
        flush_wait = NULL;
        check(slow_answer == cases[i].answer && slow_fenced == cases[i].fenced, cases[i].what, slow_answer);
        check(!apm.flushing && (cases[i].fenced || apm.t0 == rdcu_ms()),
              "the stop order has 3 s of its own after the flush", apm.t0);
    }
    /* no call sees the flush's end pass a bound: the time is not started again */
    for (i = 0; i < 2; i++) {
        memset(&apm, 0, sizeof(apm));
        rdcu_hcc_fenced = 0;
        apm_call(RDCU_TA_STOP | RDCU_TA_NEWSTOP | RDCU_TA_SLOWOK);
        slow_t0 = apm.t0;
        slow_ms = i ? 1000 : 30000;
        if (i) now_us += 3000 * 1000ul;
        flush_wait = slow_silent;
        apm_stop();
        flush_wait = NULL;
        check(apm.t0 == slow_t0, i ? "a flush begun after the bound" : "a flush that outlasted its bound", apm.t0);
    }
    /* a flush near its bound, then Windows' note: the note's reads are not fenced */
    memset(&apm, 0, sizeof(apm));
    rdcu_hcc_fenced = 0;
    apm_call(RDCU_TA_STOP | RDCU_TA_NEWSTOP | RDCU_TA_SLOWOK);
    apm.win = 1;
    slow_ms = 29500;
    note_ms = 1000;
    flush_wait = slow_silent;
    apm_stop();
    flush_wait = NULL;
    note_ms = 0;
    check(!rdcu_hcc_fenced && apm.t0 == rdcu_ms(), "the note after a slow flush has a bound of its own", apm.t0);
    memset(&apm, 0, sizeof(apm));
    rdcu_hcc_fenced = 0;
    rdcu_hcc_n = n;
}

static void second_part(void)
{
    u32 n, r, adm[2] = { 0x0018, 0x0020 }, k;
    RDCU_DEV *d = (RDCU_DEV *)(void *)&fctls[6];

    second_machine();
    check(rdcu_hcc_n == 3 && rdcu_hcc[0].line == 11 && rdcu_hcc[2].line == 10, "the table, each one's line", rdcu_hcc_n);

    /* the registers as found: each controller of the table; a type left said once */
    logbuf[0] = 0;
    regs_all("as found");
    check(strstr(logbuf, "dos: EHCI at 18 as found: HCSPARAMS") != NULL &&
          strstr(logbuf, "dos: UHCI at 19 as found: legacy support") != NULL &&
          strstr(logbuf, "dos: OHCI at 20 as found: revision") != NULL, "the registers of each controller", 0);
    check(strstr(logbuf, "dos: xHCI at 28: left alone: /NOXHCI") != NULL && strstr(logbuf, "xHCI at 28 as found") == NULL,
          "a type the switches leave said, its registers not read", 0);
    logbuf[0] = 0;
    regs_all("after the start");
    check(strstr(logbuf, "/NOXHCI") == NULL, "said once", 0);

    /* stage 4: the admitted ones started for their line and moved to polling at once */
    memset(&blk, 0, sizeof(blk));
    memset(&rdcu_irq, 0, sizeof(rdcu_irq));
    rdcu_irq.b = &blk;
    rdcu_irq.on = 1;
    rdcu_irq.nadm = 2;
    rdcu_irq.adm[0] = blk.bdf[0] = (u16)adm[0];
    rdcu_irq.adm[1] = blk.bdf[1] = (u16)adm[1];
    blk.admitted_slots[11] = 1;
    blk.admitted_slots[10] = 2;
    blk.line[10].state = blk.line[11].state = RDCU_IS_HOOKED;
    blk.wanted = (1u << 10) | (1u << 11);
    refused = usb_none = usb_inited = booted = 0;
    w.state = W_IRQ_PLAN;
    r = rdcu_usb_timer(RDCU_TA_BOOT);
    check((r & RDCU_TR_IRQ_PLAN) && w.state == W_IRQ_PLAN,
          "the worker stays yielded until the shell has installed its stubs", r);
    blk.line[10].vec = blk.line[11].vec = 1;
    rdcu_irq_before_start(&rdcu_irq, &k4);
    rdcu_hcc_irq_plan(adm, 2);
    check(rdcu_hcc[0].irq_want && !rdcu_hcc[1].irq_want && rdcu_hcc[2].irq_want, "stage 4's admitted controllers", 0);
    trace[0] = 0;
    n = rdcu_hcc_start_all();
    check(strcmp(trace, "C0 S0 N0 C1 S1 C2 S2 N2 ") == 0 && n == 3,
          "an admitted controller started for its line and moved to polling at once", n);
    if (strcmp(trace, "C0 S0 N0 C1 S1 C2 S2 N2 ") != 0) printf("  trace: %s\n", trace);
    check(rdcu_hcc[0].irq_mode == RDCU_IRQ_LINE && rdcu_hcc[1].irq_mode == RDCU_IRQ_NONE && !rdcu_hcc[0].live &&
          !rdcu_hcc[2].live, "polled until the pass switches it on", rdcu_hcc[0].irq_mode);
    trace[0] = 0;
    check(rdcu_hcc_irq_on(1) == RDCU_E_PARAM && trace[0] == 0, "one started polled not switched on", 0);
    check(rdcu_hcc_irq_on(0) == RDCU_OK && strcmp(trace, "L0 ") == 0 && rdcu_hcc[0].live, "switched on to its start's mode",
          rdcu_hcc[0].live);
    trace[0] = 0;
    poll_started_controllers();
    check(strcmp(trace, "D0 I1 D1 I2 D2 ") == 0, "the poll path leaves a live controller's interrupt entry to its handler",
          0);
    if (strcmp(trace, "D0 I1 D1 I2 D2 ") != 0) printf("  trace: %s\n", trace);

    /* An interrupt call on the installed stub. */
    blk.line[11].state = RDCU_IS_LIVE;
    usb_inited = 1;
    usb_none = 0;
    booted = 1;
    w.state = W_DEAD;
    isr_answer[0] = RDCU_TRUE;
    trace[0] = 0;
    r = rdcu_usb_timer(RDCU_TA_IRQ | (11u << 8));
    check(r == RDCU_TR_CLAIMED && strcmp(trace, "I0 D0 I1 D1 I2 D2 ") == 0 && rdcu_hcc[0].isr_claims == 1,
          "an interrupt call: the handler's entry of the live one, then the poll path", r);
    if (strcmp(trace, "I0 D0 I1 D1 I2 D2 ") != 0) printf("  trace: %s\n", trace);
    isr_answer[0] = RDCU_FALSE;
    blk.line[11].held = RDCU_IH_REQ;
    trace[0] = 0;
    poll_path();
    check(strcmp(trace, "I0 D0 I1 D1 I2 D2 ") == 0,
          "a held live line's causes are taken by the poll, for the watchdog", 0);
    blk.line[11].held = 0;
    check(rdcu_hcc_irq_watch(0) == 0, "no move told, none seen", 0);
    RdcuSvcDeliveryPolled(&rdcu_hcc[0]);
    check(rdcu_hcc_irq_watch(0) == 1 && rdcu_hcc[0].live,
          "the watchdog notice keeps the handler eligible until NONE", rdcu_hcc[0].live);
    trace[0] = 0;
    poll_path();
    check(strncmp(trace, "I0 D0 ", 6) == 0, "a polled notice permits the poll interrupt entry", 0);
    check(rdcu_hcc_irq_off(0) == RDCU_OK && !rdcu_hcc[0].live && rdcu_hcc_irq_watch(0) == 0,
          "NONE completes the watchdog move", rdcu_hcc[0].live);
    rdcu_hcc_irq_on(0);
    trace[0] = 0;
    rdcu_hcc_irq_off(0);
    check(strcmp(trace, "N0 ") == 0 && !rdcu_hcc[0].live, "the move to polling asked", 0);
    delivery_answer[0] = RDCU_E_PARAM;
    check(rdcu_hcc_irq_on(0) == RDCU_E_PARAM && !rdcu_hcc[0].live && !rdcu_hcc[0].mask_owed,
          "a declined switch on leaves proven polling alone", 0);
    delivery_answer[0] = RDCU_E_FAILED;
    check(rdcu_hcc_irq_on(0) == RDCU_E_FAILED && rdcu_hcc[0].mask_owed,
          "an unproven switch on requires NONE", rdcu_hcc[0].mask_owed);
    delivery_answer[0] = RDCU_OK;
    rdcu_hcc_irq_off(0);
    rdcu_hcc_irq_on(0);
    /* the pass's moves wait while a controller's work sequence is parked */
    rdcu_irq.owed[11] = 1;
    rdcu_hcc[2].work_last = RDCU_WORK_PARKED;
    trace[0] = 0;
    irq_pass();
    check(trace[0] == 0 && rdcu_irq.owed[11] == 1 && rdcu_hcc[0].live, "no move while a work sequence is parked", 0);
    rdcu_hcc[2].work_last = RDCU_WORK_PASS_DONE;
    blk.line[10].state = RDCU_IS_HANDED;
    irq_pass();
    check(strcmp(trace, "N0 ") == 0 && rdcu_irq.owed[11] == 0 && !rdcu_hcc[0].live, "the owed move made after it", 0);
    if (strcmp(trace, "N0 ") != 0) printf("  trace: %s\n", trace);
    rdcu_hcc[2].work_last = RDCU_WORK_IDLE;
    blk.line[11].state = RDCU_IS_LIVE;
    rdcu_hcc_irq_on(0);

    slow_flush();
    /* the stop asked: no cancel word yet, the registers kept */
    memset(&apm, 0, sizeof(apm));
    rdcu_hcc_fenced = 0;
    cfg[2][4] = 0x07;
    r = apm_call(RDCU_TA_STOP);
    check(r == 0 && apm.stop_req && rdcu_hcc[0].cancel == RDCU_CANCEL_NONE && rdcu_hcc[2].cfg_kept &&
          rdcu_hcc[2].cfg[0] == 0x0007, "the stop asked: no cancel word, the registers kept", r);
    now_us += 2999000;
    check(apm_call(RDCU_TA_STOP) == 0 && !rdcu_hcc_fenced, "not answered before the bound", 0);
    now_us += 1000;
    slave_imr = slave_imr_at_bme_off = 0xF3;  /* IRQ10 and IRQ11 open */
    rdcu_hcc[0].work_last = RDCU_WORK_PARKED;
    w.state = W_PARKED;
    trace[0] = 0;
    r = apm_call(RDCU_TA_STOP);
    check(r == RDCU_TR_STOPPED && rdcu_hcc_fenced && rdcu_stop_fenced() && apm.fences == 1 &&
          rdcu_hcc[0].contained && rdcu_hcc[0].mask_owed &&
          !rdcu_hcc_irq_live() && !rdcu_hcc_mask_pending(),
          "the fence contains the live LINE source and answers the stop", r);
    check(slave_imr == 0xFF && slave_imr_at_bme_off == 0xFF,
          "the fence masks the exclusive PIC inputs before clearing BME", slave_imr_at_bme_off);
    check(!trace[0] && w.state == W_PARKED,
          "the fence makes no core entry while the worker is parked", w.state);
    rdcu_hcc[0].live = 1;
    check(apm_call(RDCU_TA_STOP) == 0, "the stop guard rejects a fenced source still marked live", 0);
    rdcu_hcc[0].live = 0;
    {
        struct rdcu_irq_line saved = blk.line[11];
        u32 wanted = blk.wanted;
        /* Enter the timer's poll path while the worker waits for a vector. */
        w.state = W_IRQ_PLAN;
        blk.wanted |= 1;
        blk.line[11].state = RDCU_IS_LIVE;
        blk.line[11].held = RDCU_IH_REQ;
        last_poll_ms = rdcu_ms() - 1;
        rdcu_usb_timer(RDCU_TA_BOOT);
        check(slave_imr == 0xFF, "a timer call keeps the fenced PIC input masked", slave_imr);
        blk.line[11] = saved;
        blk.wanted = wanted;
        w.state = W_DEAD;
    }
    check(!(cfg[0][4] & 4) && !(cfg[1][4] & 4) && !(cfg[2][4] & 4) && (cfg[2][4] & 3) == 3,
          "every controller's bus mastering cleared alone", cfg[2][4]);
    check(rdcu_hcc[0].cancel == RDCU_CANCEL_STOPPING && rdcu_hcc[2].cancel == RDCU_CANCEL_STOPPING,
          "the started ones' cancel word set by the fence", rdcu_hcc[0].cancel);
    st_flush = 0;
    apm.back_owed = 1;
    works_in_stop = 0;
    trace[0] = 0;
    apm_stop();
    check(st_flush == 0 && strchr(trace, 'B') == NULL && strstr(trace, "P2 ") != NULL && strstr(trace, "P0 ") != NULL &&
          apm.stopped && !rdcu_hcc[0].live, "after the fence: no flush, no hand-back, the stop order made", st_flush);
    if (st_flush || strchr(trace, 'B') != NULL) printf("  trace: %s\n", trace);
    check(apm_call(RDCU_TA_STOP) == RDCU_TR_STOPPED,
          "the fenced stop answers after exclusive source proof", 0);

    /* the start afresh: the fence taken off, a base address register the resume
       changed written back, bus mastering left off */
    cfg[2][0x12] = 0;
    cfg[2][0x13] = 0;
    st_hold_started = 0;
    check(apm_call(RDCU_TA_START) == 0 && apm.start_req, "the start asked", 0);
    trace[0] = 0;
    apm_start();
    check(!rdcu_hcc_fenced && strcmp(trace, "S0 N0 S1 S2 N2 ") == 0 && !apm.stopped && st_hold_started == 1,
          "the start afresh after a fenced stop", rdcu_hcc_fenced);
    if (strcmp(trace, "S0 N0 S1 S2 N2 ") != 0) printf("  trace: %s\n", trace);
    check(cfg[2][0x13] == 0xFE && cfg[2][0x12] == 0xB1 && cfg[2][4] == 0x03,
          "a base address register written back, the Command register last, bus mastering off", cfg[2][4]);

    /* a suspend's stop: the flush and the hold while the controllers run */
    st_flush = st_hold = st_hold_end = 0;
    r = apm_call(RDCU_TA_STOPAPM);
    check(r == 0 && apm.hold, "a suspend's stop: the disks to be held", r);
    works_in_stop = 0;
    st_stoplist = 0;
    st_stoplist_at = -1;
    st_watch = 0;
    apm_stop();
    check(st_stoplist == 1 && st_stoplist_at == 0 && st_watch == 1,
          "a controllers' stop: the stopped devices kept, before the disks are watched", (u32)st_stoplist);
    check(st_flush == 1 && st_hold == 1 && st_hold_end == 0 && flush_state == HCC_STARTED &&
          flush_cancel == RDCU_CANCEL_NONE && apm.stopped, "before a suspend: flushed and held, the controllers running",
          (u32)st_flush);
    check(apm_call(RDCU_TA_STOPAPM) == RDCU_TR_STOPPED, "then answered stopped", 0);
    st_held = 1;
    r = apm_call(RDCU_TA_STOP);
    check(r == 0 && apm.unhold, "another stop while a disk is held: not answered before the holds end", r);
    apm.unhold = 0;
    st_held = 0;
    check(apm_call(RDCU_TA_STOP) == RDCU_TR_STOPPED, "answered once they have", 0);
    apm_call(RDCU_TA_START);
    works_in_stop = 0;
    apm_start();
    st_flush = st_hold = st_hold_end = 0;
    apm_call(RDCU_TA_STOP);
    apm_stop();
    check(st_flush == 1 && st_hold == 0 && st_hold_end >= 1, "any other stop: flushed, every hold ended", (u32)st_hold);
    apm_call(RDCU_TA_START);
    apm_start();

    /* the BIOS hand-back: at a stop as any other; none at a resume event's
       stop; made alone at a restart after it, before the restart is answered */
    trace[0] = 0;
    apm_call(RDCU_TA_STOPAPM);
    works_in_stop = 0;
    apm_stop();
    check(strstr(trace, "B1 B0 ") != NULL || strstr(trace, "B2 B1 B0 ") != NULL, "a suspend's stop hands the controllers back",
          0);
    if (strstr(trace, "B1 B0 ") == NULL) printf("  trace: %s\n", trace);
    apm_call(RDCU_TA_STOPAPM);
    apm_call(RDCU_TA_START);
    apm_start();
    trace[0] = 0;
    apm_call(RDCU_TA_STOPNH);
    works_in_stop = 0;
    apm_stop();
    check(strchr(trace, 'B') == NULL && apm.unreturned, "a resume event's stop: no hand-back", 0);
    check(apm_call(RDCU_TA_STOPNH) == RDCU_TR_STOPPED, "and answered", 0);
    r = apm_call(RDCU_TA_STOPRS);
    check(r == 0 && apm.back_req, "a restart after it: the hand-back owed, not answered yet", r);
    trace[0] = 0;
    apm_back_late();
    check(strstr(trace, "B1 B0 ") != NULL && !apm.back_req && !apm.unreturned, "the hand-back alone", 0);
    check(apm_call(RDCU_TA_STOPRS) == RDCU_TR_STOPPED, "then the restart answered", 0);
    apm_call(RDCU_TA_START);
    apm_start();

    /* a stop asked during a start: made after it; a start asked then, owed */
    apm.starting = 1;
    r = apm_call(RDCU_TA_STOP);
    check(r == 0 && apm.stop_req && !apm.stopped, "a stop asked during a start: made after it", r);
    apm_call(RDCU_TA_START);
    check(apm.start_owed && !apm.start_req, "a start asked then: owed", 0);
    apm.starting = 0;
    apm.start_owed = 0;
    works_in_stop = 0;
    apm_stop();
    apm.start_req = 0;

    /* a fence during a start: the start gives up */
    rdcu_hcc_fenced = 1;
    trace[0] = 0;
    check(rdcu_hcc_start_all() == 0 && trace[0] == 0, "a start given up at a fence", 0);
    rdcu_hcc_fenced = 0;
    /* a fence while a start is parked: its step fails it, its own write of Bus
       Master Enable keeps the bit clear, nothing started after it */
    fence_in_start = 2;
    cfg[2][4] = 0x03;
    trace[0] = 0;
    n = rdcu_hcc_start_all();
    fence_in_start = -1;
    check(n == 2 && strcmp(trace, "S0 N0 S1 S2 X2 R2 ") == 0 && rdcu_hcc[2].state == HCC_FAILED,
          "a fence while a start is parked: the start fails at its step", n);
    if (strcmp(trace, "S0 N0 S1 S2 X2 R2 ") != 0) printf("  trace: %s\n", trace);
    check(cfg[2][4] == 0x03, "a write of Bus Master Enable after the fence kept clear", cfg[2][4]);
    {
        u8 run[8];
        RDCU_U32 mv;
        memcpy(run, cfg[2], 8);
        run[4] = 0x07;
        RdcuSvcPciWrite(&rdcu_hcc[2], 0, run, 5, &mv);
        check(cfg[2][4] == 0x03 && mv == 5, "a byte run from 0 across the Command register kept clear", cfg[2][4]);
        RdcuSvcPciWrite(&rdcu_hcc[2], 4, run + 4, 4, &mv);
        check(cfg[2][4] == 0x03, "a dword at 4 kept clear", cfg[2][4]);
    }
    rdcu_hcc_fenced = 0;
    check(RdcuSvcCtlStep(&rdcu_hcc[2], RDCU_STEP_BEFORE_ENABLE) == RDCU_OK, "no fence, the step answered", 0);
    works_in_stop = 0;
    rdcu_hcc_stop_all(0, 0);
    /* the fence after a start's last step: it succeeds, cut off, and the stop
       after it is made */
    rdcu_hcc[2].state = HCC_STOPPED;
    fence_in_start = 1;
    fence_late = 1;
    cfg[1][4] = 0x01;
    trace[0] = 0;
    n = rdcu_hcc_start_all();
    fence_in_start = -1;
    fence_late = 0;
    check(n == 2 && strcmp(trace, "S0 N0 S1 ") == 0 && rdcu_hcc[1].state == HCC_STARTED && !(cfg[1][4] & 4),
          "a fence after a start's last step: started, its bus mastering kept clear, nothing started after it", n);
    if (strcmp(trace, "S0 N0 S1 ") != 0) printf("  trace: %s\n", trace);
    works_in_stop = 0;
    rdcu_hcc_stop_all(0, 0);
    check(rdcu_hcc[1].state == HCC_STOPPED && rdcu_hcc[0].state == HCC_STOPPED, "and the stop after it made", 0);
    rdcu_hcc_fenced = 0;
    rdcu_hcc[2].state = HCC_STOPPED;            /* model the OHCI with a proven stop again */
    rdcu_hcc[2].start_residual = 0;

    /* the hand-over block, mode 2: the in list's controller left off at the start */
    memset(&hb, 0, sizeof(hb));
    hb.magic = RDCU_HAND_MAGIC;
    hb.n_in = 1;
    hb.in[0] = 0x0020;
    uprm.hand_lin = (u32)&hb;
    rdcu_mode = RDCU_MODE_BOOT;
    cfg[2][4] = 0x07;
    apm_call(RDCU_TA_START);
    check(rdcu_hcc[2].off && cfg[2][4] == 0x03, "the in list's controller left off, its bus mastering cleared", cfg[2][4]);
    trace[0] = 0;
    apm_start();
    check(strstr(trace, "S2") == NULL && strstr(trace, "S0") != NULL, "a controller left off not started again", 0);
    apm_call(RDCU_TA_STOP);
    works_in_stop = 0;
    apm_stop();
    r = apm_call(RDCU_TA_STOP);
    check(r == RDCU_TR_STOPPED && hb.n_out == 1 && hb.out[0] == 0x0020, "the out list at the stop's answer", hb.n_out);
    rdcu_hcc[1].dma_kept = 1;
    hand_write();
    check(hb.n_out == 2 && hb.out[1] == 0x0019, "a controller whose halt was not proven handed on", hb.n_out);
    rdcu_hcc[1].dma_kept = 0;
    trace[0] = 0;
    rdcu_hcc_bios_all();
    check(strcmp(trace, "B1 B0 ") == 0, "the hand-back passes over one left off", 0);
    rdcu_hcc[1].off = 1;
    trace[0] = 0;
    rdcu_hcc_bios_all();
    check(trace[0] == 0, "and every function of its PCI device", 0);
    rdcu_hcc[1].off = 0;

    /* the class side's upcalls */
    rdcu_hcc_bind = &binder;
    RdcuSvcDevResetBegin(&rdcu_hcc[0], d);
    r = (u32)RdcuSvcDevResetRestore(&rdcu_hcc[0], d);
    RdcuSvcDevResetEnd(&rdcu_hcc[0], d, RDCU_E_FAILED);
    check(b_begin == 1 && r == (u32)RDCU_E_FAILED && b_end == 1 && b_end_status == RDCU_E_FAILED,
          "a device reset's three steps given to the class side", r);
    k = rdcu_hcc[0].kept_xfers;
    RdcuSvcXferKept(&rdcu_hcc[0], NULL);
    check(b_kept == 1 && rdcu_hcc[0].kept_xfers == k + 1, "a kept transfer told to the class side first", 0);
    apm_call(RDCU_TA_START);
    apm_start();
    rdcu_mode = RDCU_MODE_DOS;
    now_us += 1000;
    rdcu_usb_timer(RDCU_TA_HOOK);
    check(b_tick == 1, "the class side's tick from the timer entry", (u32)b_tick);
    rdcu_hcc_bind = NULL;

    /* the unload: the block kept for a controller left off, the out list
       written at INIT's failure, the figures */
    w.state = W_IDLE;
    hb.n_out = 0;
    logbuf[0] = 0;
    idle_on_cancel = 1;
    r = (u32)rdcu_usb_shutdown();
    idle_on_cancel = 0;
    check((int)r == USB_ERR_DMAKEPT && hb.n_out == 1, "the unload keeps the block for a controller left off", r);
    check(strstr(logbuf, "dos: figures at shut down: work stack used") != NULL, "the figures at the unload", 0);
}

/* One set of services in the image (design record 0034, section 11.2;
   question 919): a Thunderbolt handle's call reaches rdcutsv.c, a
   controller's stays with this file; the fine count and the exchange */
static void one_set(void)
{
    static RDCU_TSV_HOST t;
    struct RdcuHost h;
    RDCU_U32 v = 5, moved = 9, lo, hi, hi0, cpu = 7;
    u8 b[4];
    u32 w0 = rdcu_work_wake;
    memset(&h, 0, sizeof(h));
    h.magic = RDCU_HCC_MAGIC;
    rdcu_tsv_init(RDCU_TSV_H(&t), RDCU_TSV_CM, 0x0100UL, 0);
    check(rdcu_tsv_is(RDCU_TSV_H(&t)) && !rdcu_tsv_is(&h), "one set: a handle told from a controller's record", 0);
    RdcuSvcWakeWork(RDCU_TSV_H(&t));
    check(t.Wake == 1 && h.wake == 0 && rdcu_work_wake == w0, "one set: a handle's wake its own", t.Wake);
    RdcuSvcWakeWork(&h);
    check(h.wake == 1, "one set: a controller's wake its own", h.wake);
    plt_cfg_reads = 0;
    check(RdcuSvcPciRead(RDCU_TSV_H(&t), 0, b, 4, &moved) == RDCU_OK && moved == 4 && b[0] == 0x78 && plt_cfg_reads == 1,
          "one set: a handle's own function read through rdcutsv.c", plt_cfg_reads);
    check(RdcuSvcPciWriteAt(&h, 0, 0, 0, 0, b, 1, &moved) == RDCU_E_NOT_SUPPLIED,
          "one set: a controller has no route to write another function", 0);
    rdcu_tsv_init(RDCU_TSV_H(&t), RDCU_TSV_HP, 0, 0);
    check(RdcuSvcPciWriteAt(RDCU_TSV_H(&t), 0, 0, 0, 0, RDCU_NULL, 0, &moved) == RDCU_OK,
          "one set: the hot plug's handle has its route", 0);
    rdcu_tsv_init(RDCU_TSV_H(&t), RDCU_TSV_CM, 0x0100UL, 0);
    h.cancel = RDCU_CANCEL_NONE;
    RdcuSvcWaitCancel(RDCU_TSV_H(&t), RDCU_CANCEL_GONE);
    check(RdcuSvcWaitCancelled(RDCU_TSV_H(&t)) == RDCU_CANCEL_GONE && h.cancel == RDCU_CANCEL_NONE &&
          RdcuSvcWaitCancelled(&h) == RDCU_CANCEL_NONE, "one set: the cancel words apart", t.Cancel);
    rdcu_tsv_init(RDCU_TSV_H(&t), RDCU_TSV_CM, 0x0100UL, 0);
    check(RdcuSvcSleep(RDCU_TSV_H(&t), 0) == RDCU_WAIT_ELAPSED && t.Sleeps == 1, "one set: a handle's sleep rdcutsv.c's",
          t.Sleeps);
    plt_kept = 0;
    h.dma_kept = 0;
    RdcuSvcDmaKeep(RDCU_TSV_H(&t));
    check(t.DmaKept == 1 && plt_kept == 1 && h.dma_kept == 0, "one set: a handle's keep its own", plt_kept);
    check(RdcuSvcAtomicXchg(&v, 9) == 5 && v == 9, "one set: the exchange answers the old value", v);
    now_us = 0xFFFFFF00UL;
    RdcuSvcClockFine(&lo, &hi0, &cpu);
    now_us = 0x100UL;
    RdcuSvcClockFine(&lo, &hi, &cpu);
    check(lo == 0x100UL && hi == hi0 + 1 && cpu == 0, "one set: the fine count across the time base's wrap", hi);
    now_us = 0;
}

/* the API data on the contract (record 0002, section 4.47): rdcuapid.c's tree,
   descriptors and controllers, from the host's tables and RdcuDevInfo */
static void api_desc(u8 *d, u32 vid, u32 pid, u8 cls, u8 sub, u8 proto)
{
    u32 i;
    for (i = 0; i < 18; i++) d[i] = 0;
    d[0] = 18;
    d[1] = 1;                       /* device */
    d[2] = 0x00;
    d[3] = 0x02;                    /* USB 2.0 */
    d[4] = cls;
    d[5] = sub;
    d[6] = proto;
    d[7] = 64;
    d[8] = (u8)vid;
    d[9] = (u8)(vid >> 8);
    d[10] = (u8)pid;
    d[11] = (u8)(pid >> 8);
    d[12] = 0x00;
    d[13] = 0x01;                   /* bcdDevice 1.00 */
}

static void apid(void)
{
    static const RDCU_U8 cfg_a[9] = { 9, 2, 0x20, 0, 1, 0, 0, 0, 100 };
    static const RDCU_U8 cfg_c[9] = { 9, 2, 0x20, 0, 2, 0, 0, 0, 50 };
    static const RDCU_U8 ser_a[6] = { 6, 3, 0x53, 0x00, 0x31, 0x00 };
    RDCU_DEV *a = (RDCU_DEV *)(void *)&fctls[4];
    RDCU_DEV *b = (RDCU_DEV *)(void *)&fctls[5];
    RDCU_DEV *c = (RDCU_DEV *)(void *)&fctls[6];
    struct rdcu_usbnode tree[8];
    struct rdcu_hc hcs[8];
    const RDCU_U8 *dd, *cc;
    unsigned cflen, n;
    struct rdcu_params p;
    struct rdcu_apish slot;

    memset(&rdcu_hcc, 0, sizeof(rdcu_hcc));
    memset(&rdcu_hcc_devs, 0, sizeof(rdcu_hcc_devs));
    memset(&rdcu_hide, 0, sizeof(rdcu_hide));
    memset(apid_infos, 0, sizeof(apid_infos));
    rdcu_hcc_n = 0;
    apid_ndevs = 0;

    /* two controllers, a UHCI and an EHCI, both started */
    rdcu_hcc[0].magic = RDCU_HCC_MAGIC;
    rdcu_hcc[0].bdf = 0x0008;
    rdcu_hcc[0].type = HCC_UHCI;
    rdcu_hcc[0].id.Vendor = 0x8086;
    rdcu_hcc[0].id.Device = 0x24C2;
    rdcu_hcc[0].bar = 0xC041;
    rdcu_hcc[0].state = HCC_STARTED;
    rdcu_hcc[1].magic = RDCU_HCC_MAGIC;
    rdcu_hcc[1].bdf = 0x0010;
    rdcu_hcc[1].type = HCC_EHCI;
    rdcu_hcc[1].id.Vendor = 0x8086;
    rdcu_hcc[1].id.Device = 0x24CD;
    rdcu_hcc[1].bar = 0xFEB20000;
    rdcu_hcc[1].state = HCC_STARTED;
    rdcu_hcc_n = 2;

    /* three devices: two on the UHCI's root ports, the second a hub with a child */
    rdcu_hcc_devs[0].dev = a;
    rdcu_hcc_devs[0].host = &rdcu_hcc[0];
    rdcu_hcc_devs[1].dev = b;
    rdcu_hcc_devs[1].host = &rdcu_hcc[0];
    rdcu_hcc_devs[2].dev = c;
    rdcu_hcc_devs[2].host = &rdcu_hcc[0];

    apid_devs[0] = a;
    api_desc(apid_infos[0].Device, 0x1111, 0x2222, 0x00, 0x00, 0x00);
    apid_infos[0].Speed = RDCU_SPEED_FULL;
    apid_infos[0].Config = cfg_a;
    apid_infos[0].ConfigLength = 9;
    apid_infos[0].Port = 1;
    apid_infos[0].Address = 37;
    apid_infos[0].Parent = RDCU_NULL;
    apid_infos[0].Serial = ser_a;
    apid_infos[0].SerialLength = 6;

    apid_devs[1] = b;
    api_desc(apid_infos[1].Device, 0x3333, 0x4444, 0x09, 0x00, 0x00);
    apid_infos[1].Speed = RDCU_SPEED_HIGH;
    apid_infos[1].Config = RDCU_NULL;
    apid_infos[1].ConfigLength = 0;
    apid_infos[1].Port = 2;
    apid_infos[1].Parent = RDCU_NULL;
    apid_infos[1].Serial = RDCU_NULL;

    apid_devs[2] = c;
    api_desc(apid_infos[2].Device, 0x5555, 0x6666, 0x00, 0x00, 0x00);
    apid_infos[2].Speed = RDCU_SPEED_LOW;
    apid_infos[2].Config = cfg_c;
    apid_infos[2].ConfigLength = 9;
    apid_infos[2].Port = 1;
    apid_infos[2].Parent = b;
    apid_infos[2].Serial = RDCU_NULL;
    apid_ndevs = 3;

    /* configuration space: the two controllers' identity and interrupt line,
       and an xHCI whose window lies above 4 GB */
    cfg_n = 0;
    cfg_add(0x0008, 0x24C28086UL, 0x00, 0, 0, 0xC041);
    cfg_add(0x0010, 0x24CD8086UL, 0x20, 0xFEB20000UL, 0, 0);
    cfg_add(0x0018, 0x00011B36UL, 0x30, 0xFEC00004UL, 0x00000001UL, 0);
    cfg[0][0x3C] = 11;
    cfg[1][0x3C] = 5;
    cfg[2][0x3C] = 0xFF;
    rdcu_opts = 0;

    memset(&p, 0, sizeof(p));
    p.pci_mech = 1;
    p.pci_last = 255;
    memset(&slot, 0, sizeof(slot));
    p.api_lin = (u32)&slot;
    rdcu_api_init(&p);
    rdcu_api_keep();
    check(slot.kept[0] == RDCU_API_VERSION && slot.kept[1] == 0,
          "kept INFO version for this flag", slot.kept[0]);
    sh = NULL;

    /* the tree */
    n = rdcu_api_tree(tree, 8);
    check(n == 5, "the tree's count", n);
    check(tree[0].type == RDCU_UN_HC && tree[0].id == (RDCU_ID_HC | 0) &&
          tree[0].hctype == RDCU_HCT_UHCI && tree[0].pciloc == 0x0008 &&
          tree[0].vid == 0x8086 && tree[0].pid == 0x24C2 && tree[0].irq == 11 &&
          tree[0].mmio == 0xC041, "the UHCI controller's node", tree[0].mmio);
    check(tree[1].type == RDCU_UN_DEV && tree[1].id == 1 && tree[1].depth == 1 &&
          tree[1].port == 1 && tree[1].parent == RDCU_ID_HC && tree[1].speed == 1 &&
          tree[1].vid == 0x1111 && tree[1].pid == 0x2222 && tree[1].iface_count == 1 &&
          tree[1].maxpower == 200 && tree[1].hctype == RDCU_HCT_UHCI &&
          strcmp(tree[1].serial, "S1") == 0, "the first device's node", tree[1].id);
    check(tree[1].addr == 37 && tree[2].addr == 0, "its address, 0 where the core has none", tree[1].addr);
    check(tree[2].type == RDCU_UN_DEV && tree[2].id == 2 && tree[2].port == 2 &&
          tree[2].parent == RDCU_ID_HC && tree[2].speed == 2 && tree[2].vid == 0x3333,
          "the hub's node", tree[2].id);
    check(tree[3].type == RDCU_UN_DEV && tree[3].id == 3 && tree[3].depth == 2 &&
          tree[3].port == 1 && tree[3].parent == 2 && tree[3].speed == 0 &&
          tree[3].vid == 0x5555, "the hub's child", tree[3].parent);
    check(tree[4].type == RDCU_UN_HC && tree[4].id == (RDCU_ID_HC | 1) &&
          tree[4].hctype == RDCU_HCT_EHCI && tree[4].pciloc == 0x0010 &&
          tree[4].vid == 0x8086 && tree[4].pid == 0x24CD && tree[4].irq == 5 &&
          tree[4].mmio == 0xFEB20000, "the EHCI controller's node", tree[4].mmio);

    /* the descriptors */
    check(rdcu_api_desc(1, &dd, &cc, &cflen) == 1 && memcmp(dd, apid_infos[0].Device, 18) == 0 &&
          cc == cfg_a && cflen == 9, "a device's descriptors", cflen);
    check(rdcu_api_desc(3, &dd, &cc, &cflen) == 1 && cc == cfg_c && cflen == 9,
          "the hub child's descriptors", cflen);
    check(rdcu_api_desc(2, &dd, &cc, &cflen) == 1 && cc == RDCU_NULL && cflen == 0,
          "a device without a configuration", cflen);
    check(rdcu_api_desc(0, &dd, &cc, &cflen) == 0 && rdcu_api_desc(4, &dd, &cc, &cflen) == 0,
          "no device past the table", 0);

    /* the controllers */
    n = rdcu_api_hcs(hcs, 8);
    check(n == 3, "the controllers' count", n);
    check(hcs[0].type == RDCU_HCT_UHCI && hcs[0].pciloc == 0x0008 && hcs[0].node == 0 &&
          hcs[0].state == RDCU_HC_SERVED && hcs[0].base == 0xC040 && hcs[0].vid == 0x8086,
          "a served UHCI listed", hcs[0].base);
    check(hcs[1].type == RDCU_HCT_EHCI && hcs[1].pciloc == 0x0010 && hcs[1].node == 1 &&
          hcs[1].state == RDCU_HC_SERVED && hcs[1].base == 0xFEB20000,
          "a served EHCI listed", hcs[1].base);
    check(hcs[2].type == RDCU_HCT_XHCI && hcs[2].pciloc == 0x0018 && hcs[2].node == 0xFF &&
          hcs[2].state == RDCU_HC_ABOVE4G && hcs[2].base_hi == 1 &&
          hcs[2].why == RDCU_HCW_TAKEN, "a window above 4 GB listed", hcs[2].state);
    apid_ndevs = 0;
    cfg_n = 0;
    rdcu_hcc_n = 0;
}

/* The class side on the contract (record 0002, section 4.47.3): the summary
   for the shell, the init and timer entries' calls of the storage and HID
   sides, a pass of the worker, the interface's answers from the glues */
static void class_side(void)
{
    static char shell_text[512];
    RDCU_DEV *a = (RDCU_DEV *)(void *)&fctls[4];
    RDCU_DEV *b = (RDCU_DEV *)(void *)&fctls[5];
    RDCU_DEV *c = (RDCU_DEV *)(void *)&fctls[6];
    static const RDCU_U8 cfg_k[18] = { 9, 2, 18, 0, 1, 1, 0, 0xA0, 50, 9, 4, 0, 0, 1, 3, 1, 1, 0 };
    struct rdcu_params p;
    struct rdcu_usbnode tree[8];
    struct rdcu_input in;
    RDCU_SETTING set[RDCU_SET_COUNT];
    u32 r, n;

    /* a start refused: its line in the summary, sent in a call of the boot loop
       alone, and only once */
    memset(&p, 0, sizeof(p));
    p.pci_last = 0xFFFFFFFFUL;
    p.text_lin = (u32)(unsigned long)shell_text;
    p.text_size = sizeof(shell_text);
    text_len = 0;
    text_sent = 0;
    text[0] = 0;
    shell_text[0] = 0;
    cs_sinit = cs_hinit = 0;
    r = rdcu_usb_init(&p);
    check(r == REFUSE_PCI && strstr(text, "RDCUDOS: USB not started: no PCI BIOS reporting configuration mechanism #1;\r\n")
          != NULL && cs_sinit == 0, "a refused start's line in the summary, the storage side not set up", r);
    r = rdcu_usb_timer(RDCU_TA_HOOK);
    check(r == RDCU_TR_NOUSB && shell_text[0] == 0, "the summary not sent but in a call of the boot loop", r);
    rdcu_usb_timer(RDCU_TA_BOOT);
    check(strcmp(shell_text, text) == 0 && text_sent == 1, "the summary sent in a call of the boot loop", text_len);
    shell_text[0] = 0;
    rdcu_usb_timer(RDCU_TA_BOOT);
    check(shell_text[0] == 0, "and only once", 0);

    /* a start: the storage and HID sides set up, the log's level from /D; the
       controllers left alone and the summary's lines of the table */
    cfg_n = 0;
    memset(&rdcu_hide, 0, sizeof(rdcu_hide));
    memset(rdcu_hcc, 0, sizeof(rdcu_hcc));
    cfg_add(0x0018, 0x24CD8086UL, 0x20, 0xFEB20000UL, 0, 0);
    cfg_add(0x0020, 0x00038086UL, 0x10, 0xFEB10004UL, 0x00000002UL, 0);
    memset(&p, 0, sizeof(p));
    p.pci_last = 0;
    p.pci_mech = 1;
    p.pool_lin = (u32)(unsigned long)pool;
    p.pool_size = 64 * 4096;
    p.opts = OPT_DEBUG;
    p.mspeed = 65;
    rdcu_mspeed = 0;
    p.text_lin = (u32)(unsigned long)shell_text;
    p.text_size = sizeof(shell_text);
    text_len = 0;
    text_sent = 0;
    text[0] = 0;
    refused = 0;
    rdcu_log_level = 2;
    r = rdcu_usb_init(&p);
    check(r == 0 && cs_sinit == 1 && cs_hinit == 1 && rdcu_log_level == 3,
          "the init entry: the storage and HID sides set up, the log's level LOG_DBG with /D", r);
    check(rdcu_mspeed == p.mspeed, "DOS HID init latches the configured pointer speed", rdcu_mspeed);
    rdcu_opts = 0;
    rdcu_hcc_found();
    say_above_4g();
    check(rdcu_hcc_n == 2 && rdcu_hcc[1].state == HCC_REFUSED &&
          strstr(text, "RDCUDOS: OHCI at 00:04.0: registers above 4 GB (00000002feb10000), not served\r\n") != NULL,
          "a controller above 4 GB said with where its registers are", rdcu_hcc_n);
    rdcu_hcc[0].state = HCC_STARTED;
    say_started();
    check(strstr(text, "RDCUDOS: EHCI at 00:03.0 (8086:24cd), memory feb20000\r\n") != NULL &&
          strstr(text, "OHCI at 00:04.0 (8086:0003)") == NULL, "each started controller said, one refused not", 0);

    /* a device presented: its line with its ports from the root, its first
       interface's class where the device leaves it to its interfaces */
    memset(rdcu_hcc_devs, 0, sizeof(rdcu_hcc_devs));
    memset(apid_infos, 0, sizeof(apid_infos));
    apid_devs[0] = b;
    api_desc(apid_infos[0].Device, 0x3333, 0x4444, 0x09, 0x00, 0x00);
    apid_infos[0].Speed = RDCU_SPEED_HIGH;
    apid_infos[0].Port = 3;
    apid_devs[1] = a;
    api_desc(apid_infos[1].Device, 0x046D, 0xC31C, 0x00, 0x00, 0x00);
    apid_infos[1].Speed = RDCU_SPEED_LOW;
    apid_infos[1].Config = cfg_k;
    apid_infos[1].ConfigLength = 18;
    apid_infos[1].Port = 2;
    apid_infos[1].Parent = b;
    apid_devs[2] = c;
    api_desc(apid_infos[2].Device, 0x0781, 0x5567, 0x00, 0x00, 0x00);
    apid_infos[2].Speed = RDCU_SPEED_HIGH;
    apid_infos[2].Port = 4;
    apid_ndevs = 3;
    /* the hub b the core keeps as its own and does not present (rdc-usb-core's
       rdcudev.c); a, the keyboard behind it, and c, a stick on the root */
    devices_said = 0;
    RdcuSvcDevPresent(&rdcu_hcc[0], a);
    RdcuSvcDevPresent(&rdcu_hcc[0], c);
    check(devices_said == 2 && strstr(text, "3333:4444") == NULL &&
          strstr(text, "RDCUDOS: USB device 046d:c31c on EHCI port 3.2, low speed, interface class 03/01/01, 1 interface(s)\r\n")
          != NULL && strstr(text, "RDCUDOS: USB device 0781:5567 on EHCI port 4, high speed, device class 00/00/00, 0 interface(s)\r\n")
          != NULL, "a device's line: its ports from the root through a hub not presented, the class of its first interface",
          devices_said);

    /* a pass of the worker: the controllers' work entries, then the class side's service */
    rdcu_hcc_bind = &binder;
    b_service = 0;
    rdcu_hcc[0].state = HCC_FOUND;
    rdcu_usb_pass();
    check(b_service == 1, "a pass of the worker runs the class side's service", (u32)b_service);
    rdcu_hcc_bind = NULL;
    rdcu_hcc[0].state = HCC_STARTED;
    fctls[0].i = 0;
    rdcu_hcc[0].ctl = (RDCU_CTL *)(void *)&fctls[0];

    /* the timer entry: a BIOS disk's sector at INIT and a request taken by the
       storage side, the HID side's call each timer call once USB runs */
    cs_bios = cs_take = cs_htimer = 0;
    usb_inited = 1;
    usb_none = 0;
    w.state = W_DEAD;
    rdcu_usb_timer(RDCU_TA_BIOS);
    rdcu_usb_timer(RDCU_TA_DOS);
    check(cs_bios == 1 && cs_take == 1 && cs_htimer == 1,
          "the timer entry: a BIOS disk's sector, a request, the HID side's call", (u32)cs_htimer);

    /* the interface: the input devices and the drivers from the glues' bits */
    cs_kdev = a;
    cs_sdev = c;
    memset(&in, 0, sizeof(in));
    rdcu_api_input(&in);
    check(in.ndev == 1 && in.dev[0].id == 1 && in.dev[0].kinds == (RDCU_IN_KBD | RDCU_IN_MOUSE) && in.keyboards == 1,
          "the input devices from HidFunction", in.ndev);
    memset(tree, 0, sizeof(tree));
    n = rdcu_api_tree(tree, 8);
    check(n == 4 && tree[1].id == 1 && tree[1].depth == 1 && tree[1].port == 2 && tree[1].parent == RDCU_ID_HC &&
          tree[1].driver == RDCU_UD_KBD && tree[2].id == 2 && tree[2].driver == RDCU_UD_BOT && tree[2].luns == 0,
          "a device behind a hub not presented under the controller; each device's driver from the glues", n);

    /* a device stopped for its removal: marked until presented again; a refusal answered */
    cs_remove_answer = USB_OK;
    check(rdcu_api_eject(2) == RDCU_E_OK && cs_removed == 1, "a device stopped at its place in the table", cs_removed);
    n = rdcu_api_tree(tree, 8);
    check((tree[2].portstatus & RDCU_PS_SAFE) != 0 && (tree[1].portstatus & RDCU_PS_SAFE) == 0,
          "the stopped device marked, another not", tree[2].portstatus);
    RdcuSvcDevAbsent(&rdcu_hcc[0], c);
    RdcuSvcDevPresent(&rdcu_hcc[0], c);
    n = rdcu_api_tree(tree, 8);
    check(rdcu_dev_gen(1) != 0 && tree[2].id == 2 && (tree[2].portstatus & RDCU_PS_SAFE) == 0,
          "presented again, the mark gone", 0);
    cs_remove_answer = USB_ERR_BUSY;
    check(rdcu_api_eject(2) == RDCU_E_DENIED, "a slot serving a BIOS disk refused", 0);
    cs_remove_answer = USB_ERR_PARAM;
    check(rdcu_api_eject(1) == RDCU_E_BADFN && rdcu_api_eject(9) == RDCU_E_NODEV,
          "no storage slot, and no device at the id", 0);

    /* a hub presented and listed (a hub by its class), another behind it not, and
       a device behind that: under the nearest presented hub */
    {
        RDCU_DEV *h1 = (RDCU_DEV *)(void *)&fctls[1], *h2 = (RDCU_DEV *)(void *)&fctls[2];
        RDCU_DEV *d = (RDCU_DEV *)(void *)&fctls[3];
        memset(rdcu_hcc_devs, 0, sizeof(rdcu_hcc_devs));
        apid_devs[3] = h1;
        api_desc(apid_infos[3].Device, 0x0451, 0x2046, 0x09, 0x00, 0x00);
        apid_infos[3].Speed = RDCU_SPEED_FULL;
        apid_infos[3].Port = 1;
        apid_devs[4] = h2;
        api_desc(apid_infos[4].Device, 0x0451, 0x2077, 0x09, 0x00, 0x00);
        apid_infos[4].Speed = RDCU_SPEED_FULL;
        apid_infos[4].Port = 3;
        apid_infos[4].Parent = h1;
        apid_devs[5] = d;
        api_desc(apid_infos[5].Device, 0x0781, 0x5530, 0x00, 0x00, 0x00);
        apid_infos[5].Speed = RDCU_SPEED_FULL;
        apid_infos[5].Port = 2;
        apid_infos[5].Parent = h2;
        apid_ndevs = 6;
        RdcuSvcDevPresent(&rdcu_hcc[0], h1);
        RdcuSvcDevPresent(&rdcu_hcc[0], d);
        n = rdcu_api_tree(tree, 8);
        check(n == 4 && tree[1].id == 1 && tree[1].driver == RDCU_UD_HUB && tree[2].id == 2 && tree[2].depth == 2 &&
              tree[2].parent == 1 && tree[2].port == 2, "a device under its nearest presented hub", n);
        memset(rdcu_hcc_devs, 0, sizeof(rdcu_hcc_devs));
    }

    /* the storage side's hooks and its row, rdcuclb.c's: a device's number its
       place, the queue's lock counted, the wake the worker's, a departure for
       each device offered a storage interface, taken or not, once */
    {
        RDCU_DEV *x = (RDCU_DEV *)(void *)&fctls[1], *y = (RDCU_DEV *)(void *)&fctls[2];
        RDCU_DEV *z = (RDCU_DEV *)(void *)&fctls[3];
        u32 d0 = rdcu_lock_depth;
        rdcu_hcc_devs[5].dev = x;
        cs_chdev = x;
        check(rdcu_cls_dev_place(x) == 5 && rdcu_cls_dev_place(y) == 0xFF &&
              RdcuMsSlDevice((RDCUCL_HOST *)(void *)&fctls[0]) == 5 && RdcuMsSlDevice(NULL) == 0xFF,
              "a device's number its place in the host's table, 0xFF none", rdcu_cls_dev_place(x));
        (void)RdcuMsSlLock();
        (void)RdcuMsSlLock();
        r = rdcu_lock_depth;
        RdcuMsSlUnlock(NULL);
        RdcuMsSlUnlock(NULL);
        check(r == d0 + 2 && rdcu_lock_depth == d0, "the slot layer's lock counted, and let go", r);
        rdcu_work_wake = 0;
        RdcuMsSlWake();
        check(rdcu_work_wake == 1, "the slot layer's wake the worker's", 0);
        cs_departed = 0;
        rdcu_cls_stor_row.Attach(NULL, x, NULL, NULL);
        rdcu_cls_stor_row.Attach(NULL, x, NULL, NULL);
        cs_refused = y;
        rdcu_cls_msc_attach = cs_attach;
        r = (u32)rdcu_cls_stor_row.Attach(NULL, y, NULL, NULL);
        check(r == (u32)RDCUCL_E_NOT_SUPPLIED, "the glue's refusal answered", r);
        rdcu_cls_msc_attach = MscAttach;
        rdcu_cls_stor_row.Leaving(z);
        check(cs_departed == 0, "a device offered no storage interface: no departure", (u32)cs_departed);
        rdcu_cls_stor_row.Leaving(x);
        rdcu_cls_stor_row.Leaving(x);
        rdcu_cls_stor_row.Leaving(y);
        rdcu_cls_stor_row.Leaving(y);
        check(cs_departed == 2, "one departure for each device offered a storage interface, two interfaces or one", (u32)cs_departed);
        memset(rdcu_hcc_devs, 0, sizeof(rdcu_hcc_devs));
    }

    {
        struct rdcu_params p;
        memset(&p, 0, sizeof(p));
        p.mode = RDCU_MODE_DOS;
        p.ser_area_lin = (u32)&serial_area;
        p.req_ser_lin = (u32)&serial_slot;
        rdcu_usb_init(&p);
        serial_slot.state = RDCU_RQ_NEW;
        check(rdcu_ser_take(0) && serial_slot.state == RDCU_RQ_TAKEN,
              "DOS hands the serial area and request to the image", serial_slot.state);
        p.mode = RDCU_MODE_BOOT;
        p.ser_area_lin = p.req_ser_lin = 0;
        rdcu_usb_init(&p);
        serial_slot.state = RDCU_RQ_NEW;
        check(!rdcu_ser_take(0) && !rdcu_ser_take(1) && serial_slot.state == RDCU_RQ_NEW,
              "the loader gives no serial addresses", serial_slot.state);
    }


    /* the log's level: this host's and the class side's at once, the core's at
       its next start through the settings table */
    rdcu_log_set = 0;
    rdcu_api_setopt(RDCU_OPT_DEBUG, 4);
    rdcu_svc_settings(set);
    check(rdcu_api_getopt(RDCU_OPT_DEBUG) == 4 && rdcu_log_level == 4 && RdcuClUtLevel == 4 &&
          set[RDCU_SET_DEBUG_LEVEL].Value == 4 && set[RDCU_SET_DEBUG_LEVEL].State == RDCU_SET_FOUND,
          "the log's level set: this host's, the class side's, the core's table", set[RDCU_SET_DEBUG_LEVEL].Value);
    rdcu_log_set = 0;
    rdcu_log_level = 2;
    cs_kdev = cs_sdev = NULL;
    usb_inited = 0;
    apid_ndevs = 0;
    cfg_n = 0;
    rdcu_hcc_n = 0;
    memset(rdcu_hcc_devs, 0, sizeof(rdcu_hcc_devs));
}

/* ---- design record 0034 on the contract (record 0002, section 4.47.4) ---- */
static void phase10(void)
{
    static char shell_text[512];
    static int dev_x;
    struct rdcu_params p;
    unsigned long loc = 0, gen = 0, why = 0;
    u32 t0, r, i, n0, k;
    int kept_idx;

    /* every function the init entry's scan found kept for the connection
       managers' scan; an EHCI and a USB4 host interface */
    cfg_n = 0;
    memset(&rdcu_hide, 0, sizeof(rdcu_hide));
    memset(rdcu_hcc, 0, sizeof(rdcu_hcc));
    rdcu_hcc_n = 0;
    cfg_add(0x0018, 0x24CD8086UL, 0x20, 0xFEB20000UL, 0, 0);
    cfg_add(0x0020, 0x15EA8086UL, 0x40, 0xFEB40000UL, 0, 0);
    memset(&p, 0, sizeof(p));
    p.pci_last = 0;
    p.pci_mech = 1;
    p.pool_lin = (u32)(unsigned long)pool;
    p.pool_size = 64 * 4096;
    p.text_lin = (u32)(unsigned long)shell_text;
    p.text_size = sizeof(shell_text);
    text_len = 0;
    text_sent = 0;
    text[0] = 0;
    refused = 0;
    rdcu_opts = 0;
    rdcu_opts2 = OPT2_NOTBUSB | OPT2_PCIHP;
    tbo_applies = 0;
    tbo_opts2 = 0;
    nv_init_off = -1;
    r = rdcu_usb_init(&p);
    /* record 0052: no NVMe drive is admitted unless /NVME asks */
    check(nv_init_off == 1, "without /NVME: the NVMe side's admission off", (u32)nv_init_off);
    {
        u32 applies = tbo_applies, seen = tbo_opts2;
        rdcu_opts2 |= OPT2_NVME;
        nv_init_off = -1;
        r = rdcu_usb_init(&p);
        check(nv_init_off == 0, "with /NVME: admission on", (u32)nv_init_off);
        rdcu_opts2 |= OPT2_NOTB;
        nv_init_off = -1;
        r = rdcu_usb_init(&p);
        check(nv_init_off == 1, "/NVME with /NOTB: admission off", (u32)nv_init_off);
        rdcu_opts2 &= ~(OPT2_NVME | OPT2_NOTB);
        r = rdcu_usb_init(&p);
        tbo_applies = applies;
        tbo_opts2 = seen;
    }
    rdcu_opts2 = 0;
    check(tbo_applies == 1, "the second options word applied once at init", tbo_applies);
    check(tbo_opts2 == (OPT2_NOTBUSB | OPT2_PCIHP), "the second options word passed through at init", tbo_opts2);
    check(r == 0 && ntbloc == 2 && tbloc[0] == 0x0018 && tbloc[1] == 0x0020,
          "every function the scan found kept for the connection managers' scan", ntbloc);

    /* the work body: the scan given before the first controller is made, the
       starts asked after the start, the boot wait going on while one starts */
    for (i = 0; i < 8; i++) {
        start_answer[i] = RDCU_OK;
        stop_answer[i] = RDCU_TRUE;
        work_answer[i] = RDCU_WORK_IDLE;
    }
    fence_in_start = -1;
    rdcu_hcc_fenced = 0;
    rdcu_hcc_bind = NULL;
    rdcu_mode = RDCU_MODE_DOS;
    creates = 0;
    tb_scan_creates = -1;
    tb_scan_n = 0;
    tb_boots = 0;
    hp_want = hp_settle = 0;
    tb_start_until = rdcu_ms() + 3000;
    usb_none = 0;
    t0 = rdcu_ms();
    sw_jump = 1;
    if (setjmp(sw_out) == 0) rdcu_work_body();
    sw_jump = 0;
    r = rdcu_ms() - t0;
    check(tb_scan_n == 2 && tb_scan_locs[1] == 0x0020 && tb_scan_creates == 0 && creates == 1,
          "the functions given to the connection managers' scan before the first controller is made", (u32)tb_scan_creates);
    check(tb_boots == 1 && rdcu_hcc[0].state == HCC_STARTED, "the connection managers' starts asked after the start",
          (u32)tb_boots);
    check(r >= 3000 && r < 3300, "the boot wait going on while a connection manager starts", r);
    creates = 0;
    tb_start_until = rdcu_ms() + 20000;
    t0 = rdcu_ms();
    sw_jump = 1;
    if (setjmp(sw_out) == 0) rdcu_work_body();
    sw_jump = 0;
    r = rdcu_ms() - t0;
    check(r >= 5000 && r < 5300, "and no longer than its bound", r);
    tb_start_until = rdcu_ms();

    /* no controller started, a hot plug port watched: the worker goes on */
    creates = 0;
    start_answer[0] = RDCU_E_FAILED;
    hp_want = 1;
    text[0] = 0;
    text_len = 0;
    w.state = W_RUNNING;
    sw_jump = 1;
    if (setjmp(sw_out) == 0) rdcu_work_body();
    sw_jump = 0;
    check(usb_none == 0 && w.state == W_IDLE &&
          strstr(text, "RDCUDOS: no USB controller started; PCI Express hot plug watched\r\n") != NULL,
          "no controller started with a hot plug port: the worker goes on", w.state);
    hp_want = 0;
    start_answer[0] = RDCU_OK;

    /* the hot plug's additions: an OHCI and its EHCI of one device behind a port */
    memset(rdcu_hcc, 0, sizeof(rdcu_hcc));
    rdcu_hcc_n = 0;
    rdcu_hcc_found();
    creates = 0;
    rdcu_hcc_start_all();
    n0 = rdcu_hcc_n;
    cfg_add(0x0100, 0x00038086UL, 0x10, 0xFEB50000UL, 0, 0);
    cfg_add(0x0101, 0x24CD8086UL, 0x20, 0xFEB60000UL, 0, 0);
    memset(&apm, 0, sizeof(apm));
    hpq_n = hpa_n = 0;
    rdcu_work_wake = 0;
    rdcu_hp_add(0x0100, 5, 0x00038086UL, 0x0C0310UL);
    rdcu_hp_add(0x0101, 5, 0x24CD8086UL, 0x0C0320UL);
    check(hpq_n == 2 && rdcu_work_wake == 1, "the additions queued, the worker woken", hpq_n);
    apm.stop_req = 1;
    hp_serve();
    check(hpq_n == 2 && rdcu_hcc_n == n0, "no addition while a stop is asked", rdcu_hcc_n);
    apm.stop_req = 0;
    trace[0] = 0;
    hp_serve();
    check(rdcu_hcc_n == n0 + 2 && rdcu_hcc[n0].bdf == 0x0101 && rdcu_hcc[n0].type == HCC_EHCI &&
          rdcu_hcc[n0 + 1].bdf == 0x0100 && rdcu_hcc[n0 + 1].type == HCC_OHCI && strcmp(trace, "C1 S1 C2 S2 ") == 0,
          "the EHCI of the device added and started first, then its companion", rdcu_hcc_n);
    if (strcmp(trace, "C1 S1 C2 S2 ") != 0) printf("  trace: %s\n", trace);
    /* the cases below read these two slots: an altered copy that placed them
       otherwise has failed above, and goes no further */
    if (rdcu_hcc_n != n0 + 2 || rdcu_hcc[n0].bdf != 0x0101 || rdcu_hcc[n0 + 1].bdf != 0x0100) return;
    check(rdcu_hcc[n0].state == HCC_STARTED && rdcu_hcc[n0 + 1].state == HCC_STARTED && rdcu_hcc[n0].hp &&
          rdcu_hcc[n0].hp_gen == 5 && last_start.IrqMode == RDCU_IRQ_NONE && hp_starts >= 2,
          "each taken into the table and started polled", rdcu_hcc[n0].state);

    /* a later generation waits for the removal of the earlier; the removal as
       gone kept in its slot, retired, as rdc-usb-core keeps a controller that
       went (rdcuhost.h, RdcuCtlStop: a halt is not proven by gone), its
       registers not written; an identity that reads another is not added */
    rdcu_hp_add(0x0100, 6, 0x12345678UL, 0x0C0310UL);
    rdcu_hp_gone(0x0100, 5);
    trace[0] = 0;
    works_in_stop = 0;
    k = cfg[2][4];
    hp_serve();
    check(hpq_n == 1 && hpq[hpq_head].gen == 6 && rdcu_hcc[n0 + 1].state == HCC_STOPPED && rdcu_hcc[n0 + 1].dma_kept &&
          rdcu_hcc[n0 + 1].retired && !rdcu_hcc[n0 + 1].vacant && !rdcu_hcc[n0 + 1].hp && last_stop_gone == RDCU_TRUE &&
          strstr(trace, "P2 X2 R2 ") != NULL && strchr(trace, 'Z') == NULL && cfg[2][4] == k,
          "the later generation waits; the earlier stopped as gone, kept in its slot, its registers not written",
          rdcu_hcc[n0 + 1].state);
    if (strstr(trace, "P2 X2 R2 ") == NULL) printf("  trace: %s\n", trace);
    hp_serve();
    check(hpq_n == 0 && rdcu_hcc_n == n0 + 2, "an identity that reads another not added", hpq_n);

    /* its replacement in a slot after the kept one: the one that runs there */
    rdcu_hp_add(0x0100, 7, 0x00038086UL, 0x0C0310UL);
    hp_serve();
    check(rdcu_hcc_n == n0 + 3 && rdcu_hcc[n0 + 2].hp && rdcu_hcc[n0 + 2].hp_gen == 7 &&
          rdcu_hcc[n0 + 2].state == HCC_STARTED, "a replacement taken into the next slot", rdcu_hcc_n);
    if (rdcu_hcc_n != n0 + 3 || rdcu_hcc[n0 + 2].ctl == NULL) return;
    check(rdcu_hc_runs(0x0100) == 1, "a kept record passed over for the replacement that runs", 0);
    cfg[2][0x0E] = 0x80;                /* 01:00 a multi-function device, so the list reads 01:00.1 too */
    memset(rdcu_hcc_devs, 0, sizeof(rdcu_hcc_devs));
    apid_ndevs = 0;
    pci_last = 1;
    {
        struct rdcu_hc hl[8];
        u32 nh = rdcu_api_hcs(hl, 8), m, node = 0;
        for (m = 0; m < nh && m < 8; m++)
            if (hl[m].pciloc == 0x0100) node = hl[m].node;
        check(node == n0 + 2, "the controllers' list: the replacement, not the kept record", node);
    }

    /* a refused stop (design record 0059): the controller and its disks left
       as they were where a disk cannot be stopped; one failing after that has
       the controller started again; every stop answered */
    memset(rdcu_hcc_devs, 0, sizeof(rdcu_hcc_devs));
    for (k = 0; k < 2; k++) {
        rdcu_hcc_devs[k].dev = (RDCU_DEV *)(void *)&dev_x;
        rdcu_hcc_devs[k].host = &rdcu_hcc[n0];
    }
    ct_slots_dev = 0;
    ej_calls = may_calls = 0;
    memset(may_answer, 0, sizeof(may_answer));
    memset(unl_answer, 0, sizeof(unl_answer));
    /* a press within five seconds of a suspend or a hand-over: the core asks
       five seconds after it */
    hp_veto_stops();
    now_us += 9000000UL;
    rdcu_hp_stop(0x0101, 5);
    hp_serve();
    check(rdcu_hp_answer(&loc, &gen, &why) == 1 && why == RDCU_HPW_OTHER && may_calls == 0,
          "a stop nine seconds after a suspend: refused, no disk asked", (u32)why);
    now_us += 1100000UL;
    may_answer[0] = 1;
    rdcu_hp_stop(0x0101, 5);
    hp_serve();
    check(may_calls == 1 && ej_calls == 0 && rdcu_hcc[n0].state == HCC_STARTED && rdcu_hcc[n0].hp,
          "a disk's flush fails: nothing stopped, the controller left running", (u32)ej_calls);
    check(rdcu_hp_answer(&loc, &gen, &why) == 1 && loc == 0x0101 && gen == 5 && why == RDCU_HPW_UNWRITTEN,
          "answered as refused, data not written", (u32)why);
    may_answer[0] = 2;
    rdcu_hp_stop(0x0101, 5);
    hp_serve();
    check(rdcu_hp_answer(&loc, &gen, &why) == 1 && why == RDCU_HPW_IN_USE && rdcu_hcc[n0].state == HCC_STARTED,
          "a disk in use: refused", (u32)why);
    may_answer[0] = 0;
    apm.stop_req = 1;
    may_calls = 0;
    rdcu_hp_stop(0x0101, 5);
    hp_serve();
    check(rdcu_hp_answer(&loc, &gen, &why) == 1 && why == RDCU_HPW_OTHER && may_calls == 0 &&
          rdcu_hcc[n0].state == HCC_STARTED, "the controllers stopping: refused, no disk asked", (u32)why);
    apm.stop_req = 0;
    /* a suspend's stop made before the worker takes the button's up: the disks
       out of its sight, the controller not running: refused all the same */
    apm.stopped = 1;
    rdcu_hcc[n0].state = HCC_STOPPED;
    rdcu_hp_stop(0x0101, 5);
    hp_serve();
    check(rdcu_hp_answer(&loc, &gen, &why) == 1 && why == RDCU_HPW_OTHER && rdcu_hcc[n0].hp,
          "after a suspend's stop: refused, the controller not taken out", (u32)why);
    apm.stopped = 0;
    rdcu_hcc[n0].state = HCC_STARTED;
    st_held = 1;
    may_calls = 0;
    rdcu_hp_stop(0x0101, 5);
    hp_serve();
    check(rdcu_hp_answer(&loc, &gen, &why) == 1 && why == RDCU_HPW_OTHER && may_calls == 0 &&
          rdcu_hcc[n0].state == HCC_STARTED, "a disk held and not found again: refused, no disk asked", (u32)why);
    st_held = 0;
    rdcu_hp_stop(0x0101, 5);
    rdcu_hp_unstop(0x0101, 5);
    hp_serve();
    check(rdcu_hp_answer(&loc, &gen, &why) == 0 && rdcu_hcc[n0].state == HCC_STARTED && ej_calls == 0,
          "a queued stop taken back: not made", (u32)ej_calls);
    may_answer[0] = 0;
    unl_answer[0] = 3;
    trace[0] = 0;
    rdcu_hp_stop(0x0101, 5);
    hp_serve();
    check(rdcu_hp_answer(&loc, &gen, &why) == 1 && why == RDCU_HPW_OTHER, "a unit fails at its stop: refused", (u32)why);
    check(rdcu_hcc[n0].hp && rdcu_hcc[n0].hp_gen == 5 && rdcu_hcc[n0].bdf == 0x0101 &&
          rdcu_hcc[n0].state == HCC_STARTED && strstr(trace, "Z1 ") != NULL,
          "and the controller started again", rdcu_hcc[n0].state);
    memset(unl_answer, 0, sizeof(unl_answer));
    rdcu_hp_stop(0x0101, 5);
    rdcu_hp_regen(0x0101, 5, 41);
    check(rdcu_hcc[n0].hp_gen == 41 && hpq[hpq_head].gen == 41, "a renewed generation: the controller's and the queued",
          rdcu_hcc[n0].hp_gen);
    rdcu_hp_regen(0x0101, 41, 5);
    rdcu_hp_unstop(0x0101, 5);
    hp_serve();

    /* a stop asked: its storage device stopped for its removal, the controller
       stopped not gone and freed, its decoding and bus mastering cleared, the
       answer given */
    memset(rdcu_hcc_devs, 0, sizeof(rdcu_hcc_devs));
    rdcu_hcc_devs[0].dev = (RDCU_DEV *)(void *)&dev_x;
    rdcu_hcc_devs[0].host = &rdcu_hcc[n0];
    ej_calls = 0;
    ej_dev = 99;
    cfg[3][4] = 0x07;
    trace[0] = 0;
    rdcu_hp_stop(0x0101, 5);
    hp_serve();
    check(ej_calls == 1 && ej_dev == 0 && last_stop_gone == RDCU_FALSE && rdcu_hcc[n0].vacant &&
          rdcu_hcc[n0].state == HCC_FREED && strchr(trace, 'Z') != NULL && (cfg[3][4] & 7) == 0,
          "a stop: its disk stopped for its removal first, stopped, freed, decoding and bus mastering off",
          (u32)ej_calls);
    check(rdcu_hp_answer(&loc, &gen, &why) == 1 && loc == 0x0101 && gen == 5 && rdcu_hp_answer(&loc, &gen, &why) == 0,
          "the stop's answer given back once", (u32)loc);
    memset(rdcu_hcc_devs, 0, sizeof(rdcu_hcc_devs));

    /* a freed slot holds no controller for the interface: not in the tree, not
       matched in the controllers' list, not counted found */
    {
        struct rdcu_usbnode tn[8];
        struct rdcu_hc hl[8];
        struct rdcu_usb_info ui;
        u32 nh, m, node = 0;
        usb_inited = 1;
        rdcu_usb_info(&ui);
        check(ui.found == n0 + 2, "a freed slot not counted found", ui.found);
        check(rdcu_api_tree(tn, 8) == n0 + 2, "a freed slot not in the tree", 0);
        nh = rdcu_api_hcs(hl, 8);
        for (m = 0; m < nh && m < 8; m++)
            if (hl[m].pciloc == 0x0101) node = hl[m].node;
        check(node == 0xFF, "a freed slot not matched in the controllers' list", node);
        check(rdcu_hc_runs(0x0101) == 0, "nothing runs at a freed slot's location", 0);
    }

    /* the replacement stopped, freeing its slot; another taken into the first
       freed slot, before the kept record: the one that runs there, the one the
       list names */
    rdcu_hp_stop(0x0100, 7);
    hp_serve();
    (void)rdcu_hp_answer(&loc, &gen, &why);
    rdcu_hp_add(0x0100, 8, 0x00038086UL, 0x0C0310UL);
    hp_serve();
    check(rdcu_hcc_n == n0 + 3 && rdcu_hcc[n0 + 2].vacant && !rdcu_hcc[n0].vacant && rdcu_hcc[n0].hp &&
          rdcu_hcc[n0].bdf == 0x0100 && rdcu_hcc[n0].hp_gen == 8 && rdcu_hcc[n0].state == HCC_STARTED,
          "the first freed slot taken by the next addition", rdcu_hcc[n0].state);
    if (rdcu_hcc[n0].ctl == NULL) return;
    check(rdcu_hc_runs(0x0100) == 1, "the replacement before the kept record runs", 0);
    {
        struct rdcu_hc hl[8];
        u32 nh = rdcu_api_hcs(hl, 8), m, node = 0;
        for (m = 0; m < nh && m < 8; m++)
            if (hl[m].pciloc == 0x0100) node = hl[m].node;
        check(node == n0, "the controllers' list: the replacement before the kept record", node);
    }
    pci_last = 0;
    /* the loader's hand-over: the kept record of a departure not handed on, so
       that its replacement is not left off; a current controller whose halt
       was not proven still is */
    {
        struct rdcu_hand_hc hh[RDCU_HCC_MAX];
        u16 in1[1];
        u32 nh, m, bad = 0, seen = 0;
        rdcu_hcc[0].dma_kept = 1;
        nh = rdcu_hcc_hand_list(hh, RDCU_HCC_MAX);
        for (m = 0; m < nh; m++) {
            if (hh[m].bdf == 0x0100 && hh[m].kept) bad++;
            if (hh[m].bdf == 0x0100 && !hh[m].kept) seen++;
            if (hh[m].bdf == 0x0018 && hh[m].kept) seen += 10;
        }
        check(bad == 0 && seen == 11, "the hand-over: a kept departure not handed on, a halt not proven still is",
              bad * 100 + seen);
        rdcu_hcc[0].dma_kept = 0;
        in1[0] = 0x0100;
        check(rdcu_hcc_hand_take(in1, 1) == 1 && rdcu_hcc[n0].off && !rdcu_hcc[n0 + 1].off,
              "the hand-over's in list: the controller there now left off, not the kept record", rdcu_hcc[n0 + 1].off);
        rdcu_hcc[n0].off = 0;
    }

    /* a controller whose halt was not proven at a stop kept in its slot */
    kept_idx = (int)idx(rdcu_hcc[n0].ctl);
    stop_answer[kept_idx] = RDCU_FALSE;
    trace[0] = 0;
    works_in_stop = 0;
    rdcu_hp_stop(0x0100, 8);
    hp_serve();
    (void)rdcu_hp_answer(&loc, &gen, &why);
    check(rdcu_hcc[n0].dma_kept && rdcu_hcc[n0].retired && !rdcu_hcc[n0].vacant && rdcu_hcc[n0].state == HCC_STOPPED &&
          strchr(trace, 'Z') == NULL, "a controller whose halt was not proven kept in its slot, not freed",
          rdcu_hcc[n0].state);
    stop_answer[kept_idx] = RDCU_TRUE;

    /* the hot plug's stop: every controller it gave taken out */
    rdcu_hp_add(0x0101, 9, 0x24CD8086UL, 0x0C0320UL);
    hp_serve();
    check(rdcu_hcc[n0 + 2].hp && rdcu_hcc[n0 + 2].bdf == 0x0101 && rdcu_hcc[n0 + 2].state == HCC_STARTED,
          "added again in the slot a stop freed", rdcu_hcc[n0 + 2].state);
    /* a stop asked while an addition's start was parked: the new one's
       registers kept with the others', for the start after that stop */
    rdcu_hp_stop(0x0101, 9);
    hp_serve();
    (void)rdcu_hp_answer(&loc, &gen, &why);
    apm.stop_req = 1;
    hp_add_one(0x0101, 9, 0x24CD8086UL);
    apm.stop_req = 0;
    check(rdcu_hcc[n0 + 2].hp && rdcu_hcc[n0 + 2].state == HCC_STARTED && rdcu_hcc[n0 + 2].cfg_kept,
          "a stop asked during an addition's start: its registers kept", rdcu_hcc[n0 + 2].cfg_kept);
    rdcu_hp_add(0x0100, 10, 0x00038086UL, 0x0C0310UL);
    rdcu_hp_drop();
    check(rdcu_hp_dropped() == 0, "not dropped before the worker's serve", 0);
    hp_serve();
    check(rdcu_hp_dropped() == 1 && rdcu_hcc[n0 + 2].vacant && hpq_n == 0, "the hot plug's stop: what it gave taken out",
          hpq_n);

    /* as the seam's UsbAddController admitted them: a type the switches leave,
       and a function the table of those left leaves, not added, nothing written;
       a function whose core's create refuses it (the AMD-8111's EHCI) and one
       whose register window cannot be served taken out again, nothing written */
    k = (u32)creates;
    i = cfg[3][4];
    rdcu_opts = OPT_NOEHCI;
    rdcu_hp_add(0x0101, 11, 0x24CD8086UL, 0x0C0320UL);
    hp_serve();
    check(creates == (int)k && rdcu_hcc[n0 + 2].vacant && rdcu_hcc_hp_find(0x0101, 0) == NULL && cfg[3][4] == i,
          "a type /NOEHCI leaves not added by the hot plug", (u32)creates);
    rdcu_opts = 0;
    hide_add(0x0101, 0x20, RDCU_HW_NOHC);
    rdcu_hide.hidden = 1;
    rdcu_hp_add(0x0101, 12, 0x24CD8086UL, 0x0C0320UL);
    hp_serve();
    check(creates == (int)k && rdcu_hcc[n0 + 2].vacant && rdcu_hcc_hp_find(0x0101, 0) == NULL && cfg[3][4] == i,
          "a function the table leaves not added by the hot plug", (u32)creates);
    rdcu_hide.hidden = 0;
    rdcu_hide.n--;
    cfg_add(0x0102, 0x74631022UL, 0x20, 0xFEB70000UL, 0, 0);
    cfg_add(0x0103, 0x00038086UL, 0x10, 0x0000E001UL, 0, 0);
    create_refuse = 1;
    rdcu_hp_add(0x0102, 13, 0x74631022UL, 0x0C0320UL);
    hp_serve();
    create_refuse = 0;
    check(rdcu_hcc[n0 + 2].vacant && rdcu_hcc_hp_find(0x0102, 0) == NULL && cfg[4][4] == 0x07 && cfg[4][5] == 0x04,
          "a function the core's create refuses taken out again, its Command register not written", cfg[4][4]);
    rdcu_hp_add(0x0103, 14, 0x00038086UL, 0x0C0310UL);
    hp_serve();
    check(rdcu_hcc[n0 + 2].vacant && rdcu_hcc_hp_find(0x0103, 0) == NULL && cfg[5][4] == 0x07 && cfg[5][5] == 0x04,
          "a function whose window cannot be served taken out again, its Command register not written", cfg[5][4]);

    /* the connection managers at the stop and the start */
    memset(&apm, 0, sizeof(apm));
    booted = 1;
    usb_inited = 1;
    usb_none = 0;
    st_held = 0;
    tb_downs = tb_ups = 0;
    r = apm_call(RDCU_TA_STOPAPM);
    check(r == 0 && apm.stop_req && tb_downs == 0, "a suspend's stop asked: the connection managers after the controllers",
          (u32)tb_downs);
    apm.stop_req = 0;
    apm.stopped = 1;
    check(nv_downs != 0 && nv_down_how == RDCU_TB_SUSPEND, "the NVMe stops asked with the stop (record 0052)",
          (u32)nv_downs);
    nv_down_wait = 2;
    r = apm_call(RDCU_TA_STOPAPM);
    check(r == 0 && tb_downs == 0, "the connection managers not stopped before every NVMe stop's outcome", (u32)tb_downs);
    r = apm_call(RDCU_TA_STOPAPM);
    check(r == 0 && tb_downs == 0 && nv_down_wait == 0, "nor in the next call", (u32)tb_downs);
    tb_down_wait = 1;
    r = apm_call(RDCU_TA_STOPAPM);
    check(r == 0 && tb_downs == 1 && tb_down_how == RDCU_TB_SUSPEND, "suspended at a suspend's stop, the answer held",
          (u32)tb_down_how);
    r = apm_call(RDCU_TA_STOPAPM);
    check(r == RDCU_TR_STOPPED, "answered once their part has ended", r);
    r = apm_call(RDCU_TA_STOP);
    check(r == RDCU_TR_STOPPED && tb_down_how == RDCU_TB_STOP, "a stop after a suspend wins", (u32)tb_down_how);
    apm_call(RDCU_TA_STOPAPM);
    check(tb_down_how == RDCU_TB_STOP, "and a suspend's stop after it does not undo it", (u32)tb_down_how);
    apm.tb_how = 0;
    apm_call(RDCU_TA_STOPNH);
    check(tb_down_how == RDCU_TB_SUSPEND, "a resume event's stop suspends them", (u32)tb_down_how);
    apm_call(RDCU_TA_STOPRS);
    check(tb_down_how == RDCU_TB_STOP, "a restart's stop stops them", (u32)tb_down_how);
    apm.start_req = 0;
    nv_ups = 0;
    tb_downs = 0;
    r = apm_call(RDCU_TA_START);
    check(tb_downs == 1 && tb_down_how == RDCU_TB_STARTING,
          "a start asked: a button's latched press forgotten", (u32)tb_down_how);
    check(tb_ups == 1 && apm.tb_how == 0 && apm.start_req == 1, "resumed at the start", (u32)tb_ups);
    check(nv_ups == 1, "the NVMe controllers started again beside them", (u32)nv_ups);
    memset(&apm, 0, sizeof(apm));
    booted = 0;
    tb_downs = 0;
    tb_down_wait = 1;
    nv_down_wait = 1;
    r = apm_call(RDCU_TA_STOP);
    check(r == 0 && tb_downs == 0, "a stop before the boot wait's end: an NVMe stop's outcome first", r);
    r = apm_call(RDCU_TA_STOP);
    check(r == 0 && tb_downs == 1 && tb_down_how == RDCU_TB_STOP, "a stop before the boot wait's end: stopped first", r);
    r = apm_call(RDCU_TA_STOP);
    check(r == RDCU_TR_STOPPED, "and answered once it has", r);

    /* the timer entry runs their handles while USB runs */
    booted = 1;
    w.state = W_DEAD;
    tb_runs = 0;
    nv_runs = 0;
    rdcu_usb_timer(RDCU_TA_HOOK);
    check(nv_runs == 1, "the NVMe stacks run once a timer call", (u32)nv_runs);
    nv_runs = 0;
    rdcu_usb_timer(RDCU_TA_STOP);
    check(nv_runs == 1, "once in a stop's call too, before its result", (u32)nv_runs);
    check(nv_run_closed, "no NVMe start begun in that call", (u32)nv_closes);
    /* INIT's rollback (record 0052, section 13, point 3): the ordered NVMe stops by
       back-to-back calls before the shut down entry */
    nv_downs = nv_runs = 0;
    nv_down_wait = 1;
    r = rdcu_usb_timer(RDCU_TA_NVSTOP);
    check(r == 0 && nv_downs == 1 && nv_runs == 1, "the rollback's NVMe stops asked and run, not yet ended", r);
    r = rdcu_usb_timer(RDCU_TA_NVSTOP);
    check(r == RDCU_TR_STOPPED, "answered stopped once every outcome is read", r);
    uprm.own |= RDCU_SW_WIN;
    nv_downs = 0;
    r = rdcu_usb_timer(RDCU_TA_NVSTOP);
    uprm.own &= ~RDCU_SW_WIN;
    check(r == RDCU_TR_STOPPED && nv_downs == 0, "/WIN: none started, answered at once", r);
    usb_none = 1;
    rdcu_usb_timer(RDCU_TA_HOOK);
    check(tb_runs == 2, "the handles run by the timer entry while USB runs", (u32)tb_runs);
    usb_none = 0;

    /* the unload keeps the XMS block for a handle's kept block or a connection
       manager not torn down */
    usb_inited = 0;
    rdcu_tpl_kept = 1;
    check(rdcu_usb_shutdown() == USB_ERR_DMAKEPT, "a handle's kept block keeps the XMS block", 0);
    rdcu_tpl_kept = 0;
    tb_shut_answer = 1;
    check(rdcu_usb_shutdown() == USB_ERR_DMAKEPT, "a connection manager not torn down keeps it", 0);
    tb_shut_answer = 0;
    nv_shut_answer = 1;
    check(rdcu_usb_shutdown() == USB_ERR_DMAKEPT, "an NVMe controller's pages kept keep it (record 0052)", 0);
    check(nv_shut_at != 0 && nv_shut_at < tb_shut_at, "the NVMe controllers fenced before the tunnels' teardown",
          (u32)nv_shut_at);
    nv_shut_answer = 0;
    check(rdcu_usb_shutdown() == 0, "neither: the block given back", 0);

    /* the Thunderbolt view */
    check(rdcu_api_tbt(NULL, 0) == 3, "the Thunderbolt view from rdcutb.c", 0);

    booted = 0;
    usb_inited = 0;
    cfg_n = 0;
    rdcu_hcc_n = 0;
    memset(&apm, 0, sizeof(apm));
}

static void routing_setup(u32 opts, u32 why, u32 subsystem)
{
    cfg_n = creates = 0;
    psw_trace = 0;
    logbuf[0] = trace[0] = 0;
    memset(rdcu_hcc, 0, sizeof(rdcu_hcc));
    memset(&rdcu_hide, 0, sizeof(rdcu_hide));
    rdcu_opts = opts;
    rdcu_hcc_fenced = 0;
    start_answer[0] = RDCU_OK;
    stop_answer[0] = RDCU_TRUE;
    works_in_stop = 0;
    cfg_add(0x00A0, 0x1E318086UL, 0x30, 0xFEB00004UL, 0, 0);
    hide_add(0x00A0, 0x30, why);
    rdcu_pci_put(0x00A0, 0x2C, subsystem, 4);
    rdcu_pci_put(0x00A0, 0xDC, 0x03, 4);
    rdcu_pci_put(0x00A0, 0xD4, 0x0C, 4);
    rdcu_pci_put(0x00A0, 0xD8, 0x41, 4);
    rdcu_pci_put(0x00A0, 0xD0, 0x24, 4);
    psw_trace = 1;
    psw_routes = psw_binds = psw_bad_readback = 0;
    psw_refuse = psw_block_restore = psw_no_reason = 0;
    hpq_head = hpq_n = hpa_head = hpa_n = hp_drop_req = hp_drop_done = 0;
    rdcu_hcc_found();
}

static void routing(void)
{
    struct rdcu_hand_hc hand[1];
    struct RdcuHost *h = &rdcu_hcc[0];
    RDCU_PSW_STATE zero;
    unsigned long loc, gen, why;
    unsigned before;
    RDCU_U32 moved, value;
    u32 n;

    routing_setup(0, RDCU_HW_TAKEN, 0);
    n = rdcu_hcc_start_all();
    check(n == 1 && psw_binds == 1 &&
          strstr(trace, "take0 halt0 r216 r208 w216 r216 w208 r208 run0 ") != NULL,
          "routing bound before start, applied after takeover and halt in D8h then D0h order", n);
    check(rdcu_pci_found(0x00A0, 0xD8) == 0x43 && rdcu_pci_found(0x00A0, 0xD0) == 0x2C,
          "routing wrote the exact OR of each mask with its original register", 0);
    check(strstr(logbuf, "port routing active") != NULL, "active routing logged", 0);
    psw_no_reason = 1;
    check(psw_hook(h, RDCU_XHCI_PSW_REAPPLY) == RDCU_E_FAILED &&
          strstr(logbuf, "port routing reason 0\n") != NULL,
          "routing logged zero when the helper supplied no reason", 0);
    psw_no_reason = 0;
    rdcu_pci_put(0x00A0, 0xD8, 0xC1, 4);
    rdcu_pci_put(0x00A0, 0xD0, 0xA4, 4);
    trace[0] = 0;
    check(psw_hook(&rdcu_hcc[0], RDCU_XHCI_PSW_REAPPLY) == RDCU_OK &&
          strstr(trace, "w216 r216 w208 r208 ") != NULL,
          "routing reapplied with exact readbacks after losing its settings", 0);
    trace[0] = 0;
    rdcu_hcc_stop_all(0, 0);
    rdcu_hcc_bios_all();
    check(strstr(trace, "halt0 r216 w216 r216 r208 w208 r208 X0 R0 B0 ") != NULL,
          "routing restored after halt and before release and BIOS hand-back", 0);
    check(rdcu_pci_found(0x00A0, 0xD8) == 0xC1 && rdcu_pci_found(0x00A0, 0xD0) == 0xA4,
          "routing restored the saved masked bits and kept the unrelated bits", 0);

    n = rdcu_hcc_start_all();
    check(n == 1 && psw_binds == 1 && rdcu_pci_found(0x00A0, 0xD8) == 0xC3,
          "routing started afresh using the same binding", n);
    before = psw_pci;
    rdcu_hcc[0].pulled = 1;                     /* the hot plug's word */
    rdcu_hcc_stop_all(1, 0);
    memset(&zero, 0, sizeof(zero));
    check(psw_pci == before && hcc_psw[0].retired &&
          memcmp(&hcc_psw[0].state, &zero, sizeof(zero)) == 0,
          "routing GONE retired the entire state without any PCI access", psw_pci - before);
    before = psw_pci;
    check(psw_hook(&rdcu_hcc[0], RDCU_XHCI_PSW_REAPPLY) == RDCU_E_GONE && psw_pci == before,
          "routing could not reach a replacement at the retired BDF", psw_pci - before);

    routing_setup(OPT_NOROUTE, RDCU_HW_TAKEN, 0);
    n = rdcu_hcc_start_all();
    rdcu_hcc_stop_all(0, 0);
    check(n == 1 && psw_binds == 0 && psw_routes == 0,
          "/NOROUTE left routing untouched on start and stop", psw_routes);

    routing_setup(OPT_NOXHCI, RDCU_HW_TAKEN, 0);
    n = rdcu_hcc_start_all();
    check(n == 0 && psw_binds == 0 && psw_routes == 0,
          "/NOXHCI excluded the controller and its routing", n);
    routing_setup(0, RDCU_HW_NOHC, 0);
    n = rdcu_hcc_start_all();
    check(n == 0 && psw_binds == 0 && psw_routes == 0,
          "PCI location exclusion left routing untouched", n);

    routing_setup(0, RDCU_HW_TAKEN, 0x90A8104DUL);
    n = rdcu_hcc_start_all();
    check(n == 1 && psw_binds == 0 && psw_routes == 0,
          "subsystem 104D:90A8 started without routing", psw_routes);

    routing_setup(0, RDCU_HW_TAKEN, 0);
    h->dma_kept = 1;
    before = psw_pci;
    check(rdcu_hcc_start_all() == 0 && psw_binds == 0 && psw_pci == before,
          "DMA kept barred the first bind and its PCI reads", psw_binds);
    h->dma_kept = 0;
    h->off = 1;
    check(rdcu_hcc_start_all() == 0 && psw_binds == 0 && psw_pci == before,
          "a controller left off had no first bind or PCI reads", psw_binds);
    h->off = 0;
    h->retired = 1;
    check(rdcu_hcc_start_all() == 0 && psw_binds == 0 && psw_pci == before,
          "a retired controller had no first bind or PCI reads", psw_binds);
    h->retired = 0;
    (void)psw_hook(h, RDCU_XHCI_PSW_GONE);
    check(rdcu_hcc_start_all() == 0 && psw_binds == 0 && psw_pci == before,
          "proven loss barred the first bind and its PCI reads", psw_binds);

    routing_setup(0, RDCU_HW_TAKEN, 0);
    RdcuSvcWaitCancel(h, RDCU_CANCEL_GONE);
    before = psw_pci;
    check(rdcu_hcc_start_all() == 0 && h->state == HCC_FOUND &&
          h->ctl == NULL && psw_binds == 0 && psw_pci == before,
          "a lost function made no PCI access or binding on its first start", psw_pci - before);

    routing_setup(0, RDCU_HW_TAKEN, 0);
    rdcu_hcc_start_all();
    h->hp = 1;
    h->hp_gen = 9;
    rdcu_hcc_cfg_save_one(h);
    rdcu_hcc_stop_all(0, 0);
    rdcu_hp_gone(h->bdf, h->hp_gen);
    before = psw_pci;
    check(h->cfg_kept && h->cancel == RDCU_CANCEL_GONE && !hcc_psw[0].retired &&
          !hcc_psw[0].state.Pending && rdcu_hcc_start_all() == 0 &&
          h->state == HCC_STOPPED && h->cancel == RDCU_CANCEL_GONE &&
          psw_pci == before,
          "loss before hot-plug cleanup barred saved PCI config restore and restart", psw_pci - before);
    hp_serve();

    routing_setup(0, RDCU_HW_TAKEN, 0);
    psw_refuse = 1;
    n = rdcu_hcc_start_all();
    check(n == 1 && psw_binds == 1 && psw_routes == 0 &&
          strstr(logbuf, "port routing declined (binding refused)") != NULL,
          "a refused routing bind was logged and left ordinary xHCI start available", n);

    routing_setup(0, RDCU_HW_TAKEN, 0);
    psw_bad_readback = 1;
    n = rdcu_hcc_start_all();
    check(n == 0 && rdcu_hcc[0].status == CORE_E_IO &&
          rdcu_pci_found(0x00A0, 0xD8) == 0x41 && rdcu_pci_found(0x00A0, 0xD0) == 0x24,
          "routing rejected a readback differing outside the mask and rolled back", n);
    routing_setup(0, RDCU_HW_TAKEN, 0);
    rdcu_hcc_start_all();
    psw_bad_readback = 1;
    n = rdcu_hcc_stop_all(0, 0);
    rdcu_hcc_destroy_all();
    check(n == 1 && rdcu_hcc_kept() == 1 && rdcu_hcc[0].ctl != NULL,
          "routing kept the handle after an unverified restore", n);
    routing_setup(0, RDCU_HW_TAKEN, 0);
    rdcu_hcc_start_all();
    h->hp = 1;
    h->hp_gen = 7;
    psw_block_restore = 1;
    rdcu_hp_stop(h->bdf, h->hp_gen);
    hp_serve();
    n = rdcu_hcc_hand_list(hand, 1);
    rdcu_hcc_destroy_all();
    check(h->retired && h->ctl != NULL && rdcu_hcc_kept() == 1 &&
          rdcu_hcc_hp_find(h->bdf, 7) == h && n == 1 &&
          hand[0].bdf == h->bdf && hand[0].kept && !rdcu_hp_answer(&loc, &gen, &why),
          "orderly hot-plug stop retained the pending binding and withheld the acknowledgement", n);
    before = psw_pci;
    check(rdcu_hcc_start_all() == 0 &&
          psw_hook(h, RDCU_XHCI_PSW_REAPPLY) == RDCU_E_FAILED && psw_pci == before,
          "pending orderly stop allowed no restart or reapply", psw_pci - before);
    psw_block_restore = 0;
    hp_serve();
    check(rdcu_hcc_kept() == 0 && h->vacant && h->ctl == NULL &&
          rdcu_hcc_hand_list(hand, 1) == 0 &&
          rdcu_pci_found(h->bdf, 0xD0) == 0x24 &&
          rdcu_hp_answer(&loc, &gen, &why) && loc == h->bdf && gen == 7,
          "orderly hot-plug retry restored routes before releasing the slot and acknowledging", rdcu_hcc_kept());

    routing_setup(0, RDCU_HW_TAKEN, 0);
    rdcu_hcc_start_all();
    h->hp = 1;
    h->hp_gen = 8;
    psw_block_restore = 1;
    rdcu_hp_stop(h->bdf, h->hp_gen);
    hp_serve();
    psw_block_restore = 0;
    rdcu_hp_gone(h->bdf, h->hp_gen);
    before = psw_pci;
    check(h->cancel == RDCU_CANCEL_GONE && hpq[hpq_head].kind != HPQ_STOP,
          "loss immediately cancelled pending work of that generation", h->cancel);
    check(psw_hook(h, RDCU_XHCI_PSW_RESTORE) == RDCU_E_GONE && psw_pci == before,
          "a restore reached before the loss event was served made no PCI access", psw_pci - before);
    value = 0xFFFFFFFFUL;
    check(RdcuSvcPciRead(h, 4, &value, 4, &moved) == RDCU_E_GONE &&
          moved == 0 && value == 0 && psw_pci == before,
          "a PCI read for the lost function returned GONE and zero bytes", 0);
    check(RdcuSvcPciWrite(h, 4, &value, 4, &moved) == RDCU_E_GONE &&
          moved == 0 && psw_pci == before,
          "a PCI write for the lost function returned GONE and zero bytes", 0);
    hp_serve();
    check(h->vacant && hcc_psw[0].retired && rdcu_hcc_kept() == 0 &&
          !rdcu_hp_answer(&loc, &gen, &why) &&
          psw_hook(h, RDCU_XHCI_PSW_RESTORE) == RDCU_E_GONE && psw_pci == before,
          "loss cancelled the queued restore and left an identical replacement untouched", psw_pci - before);
    psw_trace = 0;
}

static void xhci_restart_bme(void)
{
    struct RdcuHost *h = &rdcu_hcc[0];
    u32 n;

    routing_setup(OPT_NOROUTE, RDCU_HW_TAKEN, 0);
    model_xhci_bme = 1;
    rdcu_pci_put(h->bdf, 4, 0x0107, 2);
    n = rdcu_hcc_start_all();
    check(n == 1 && bme_at_start == 4 &&
          (last_start.Caps & RDCU_CAP_XHCI_RESTORE_BME) == 0,
          "cold xHCI start has BME without a restore grant", n);
    rdcu_hcc_cfg_save();
    trace[0] = 0;
    rdcu_hcc_stop_all(0, 0);
    rdcu_hcc_bios_all();
    check(!h->dma_kept && strstr(trace, "P0 X0 R0 B0 ") != NULL,
          "orderly xHCI handoff stopped, closed, released, then returned to BIOS", h->dma_kept);
    rdcu_pci_put(h->bdf, 4, 0x0507, 2);
    n = rdcu_hcc_start_all();
    check(n == 1 && bme_at_start == 0 &&
          last_start.Caps == (RDCU_CAP_SEGMENT_BOUNDED | RDCU_CAP_XHCI_RESTORE_BME) &&
          (rdcu_pci_found(h->bdf, 4) & 4) != 0 && psw_binds == 0,
          "xHCI restart delegates BME restore after safe PCI config restore", n);

    /* a hot plug's function: placed with Bus Master off, Interrupt Disable
       set, never started here before */
    routing_setup(OPT_NOROUTE, RDCU_HW_TAKEN, 0);
    model_xhci_bme = 1;
    rdcu_pci_put(h->bdf, 4, 0x0400, 2);
    h->hp = 1;
    n = rdcu_hcc_start_all();
    check(n == 1 && bme_at_start == 0 &&
          (last_start.Caps & RDCU_CAP_XHCI_RESTORE_BME) != 0 &&
          (rdcu_pci_found(h->bdf, 4) & 4) != 0,
          "a hot plug xHCI placed with Bus Master off starts, the set granted to the core", n);
    model_xhci_bme = psw_trace = 0;
}

/* A disk on port 4 of a hub on port 2 of a hub on root port 9 of 03:02.2, as the
   host's table has it: fourth in it. */
static void handover_place(int on)
{
    static u32 ids[3];
    static u32 bdf;
    unsigned i;

    apid_ndevs = on ? 3 : 0;
    for (i = 0; i < 3; i++) {
        apid_devs[i] = (RDCU_DEV *)(void *)&ids[i];
        memset(&apid_infos[i], 0, sizeof(apid_infos[i]));
        apid_infos[i].Parent = i < 2 ? (RDCU_DEV *)(void *)&ids[i + 1] : RDCU_NULL;
    }
    apid_infos[0].Port = 4;
    apid_infos[1].Port = 2;
    apid_infos[2].Port = 9;
    if (on) {
        bdf = rdcu_hcc[0].bdf;
        rdcu_hcc[0].bdf = 0x0312;
        rdcu_hcc_devs[3].dev = apid_devs[0];
        rdcu_hcc_devs[3].host = &rdcu_hcc[0];
    } else {
        rdcu_hcc[0].bdf = bdf;
        memset(&rdcu_hcc_devs[3], 0, sizeof(rdcu_hcc_devs[3]));
    }
    ho_unit_disk.owner = ho_bios_disk.owner = on ? 4 : 0;
}

/* Each way a disk's place is not known: no place at all, never a part of one. */
static void handover_places(void)
{
    struct blkdev disk;
    RDCU_DEV_INFO saved;
    u32 port, route;

    memset(&disk, 0, sizeof(disk));
    handover_place(1);
    disk.owner = 4;
    disk_place(&disk, &port, &route);
    check(port == 0x031209UL && route == 0x24, "a disk's place is its controller, root port and hub ports", route);
    saved = apid_infos[0];
    apid_infos[0].Parent = RDCU_NULL;
    disk_place(&disk, &port, &route);
    check(port == 0x031204UL && route == 0, "a disk on a root port has no hub ports", route);
    apid_infos[0].Port = 0x100;
    disk_place(&disk, &port, &route);
    check(port == 0 && route == 0, "a root port past a byte is no place", port);
    apid_infos[0] = saved;
    apid_infos[0].Port = 16;
    disk_place(&disk, &port, &route);
    check(port == 0 && route == 0, "a hub port past four bits is no place", port);
    apid_infos[0].Port = 0;
    disk_place(&disk, &port, &route);
    check(port == 0 && route == 0, "a port not known is no place", port);
    apid_infos[0] = saved;
    apid_infos[2].Parent = apid_devs[2];
    disk_place(&disk, &port, &route);
    check(port == 0 && route == 0, "a chain of hubs with no root is no place", port);
    apid_infos[2].Parent = RDCU_NULL;
    disk.owner = 3;
    disk_place(&disk, &port, &route);
    check(port == 0 && route == 0, "a device that left has no place", port);
    disk.owner = RDCU_HCC_DEVS + 1;
    disk_place(&disk, &port, &route);
    check(port == 0 && route == 0, "an owner past the table has no place", port);
    disk.owner = 0;
    disk_place(&disk, &port, &route);
    check(port == 0 && route == 0, "a disk of no device has no place", port);
    handover_place(0);
}

static void handover_units(void)
{
    static struct wincb table;
    static RDHO_BLOCK offer;
    static const RDHO_UNIT mounted = {
        4, UT_FIXED, US_PRESENT | US_WPROT, 3, 0x01234567UL, 0xFEDCBA98UL,
        { 0xFFFFFFF8UL, 0x81 }, 0x8008, 0x31415926UL, 241, 0, { 0, 0 }, 0xC4C32AA1UL,
        0x031209UL, 0x24
    };
    static const RDHO_UNIT reserved = {
        5, UT_SLOT, US_CHANGED, 1, 0x76543210UL, 0x89ABCDEFUL,
        { 0x56780000UL, 0x23 }, 16, 0x27182818UL, 19, 0, { 0, 0 }, 0, 0, 0
    };
    static const RDHO_UNIT empty;
    struct wincb *saved = cb;

    cb = &table;
    cb->firstdrive = 4;
    cb->nunits = 2;
    cb->units[0].type = UT_FIXED;
    cb->units[0].state = US_PRESENT | US_WPROT;
    cb->units[0].disk = 2;
    cb->units[0].part = 3;
    cb->units[0].key = 0x01234567UL;
    cb->units[0].key2 = 0xFEDCBA98UL;
    cb->units[0].lba = 0xFFFFFFF8UL;
    cb->units[0].lba_hi = 0x81;
    cb->units[0].sectors = 0x8008;
    cb->units[0].serial = 0x31415926UL;
    cb->units[0].gen = 241;
    cb->units[1].type = UT_SLOT;
    cb->units[1].state = US_CHANGED;
    cb->units[1].disk = 2;
    cb->units[1].part = 1;
    cb->units[1].key = 0x76543210UL;
    cb->units[1].key2 = 0x89ABCDEFUL;
    cb->units[1].lba = 0x56780000UL;
    cb->units[1].lba_hi = 0x23;
    cb->units[1].sectors = 16;
    cb->units[1].serial = 0x27182818UL;
    cb->units[1].gen = 19;

    ho_unit_disk.crc0 = 0xC4C32AA1UL;
    handover_place(1);
    memset(&offer, 0xA5, sizeof(offer));
    memset(&ho_tables, 0xA5, sizeof(ho_tables));
    check(snapshot_units(&offer) && offer.header.unit_count == 2,
          "hand-over exports two DOS units", offer.header.unit_count);
    check(memcmp(&ho_tables.units[0], &mounted, sizeof(mounted)) == 0,
          "hand-over preserves mounted unit identity, media state and 512-byte LBAs", 0);
    check(memcmp(&ho_tables.units[1], &reserved, sizeof(reserved)) == 0,
          "hand-over preserves reserved unit order and last identity", 0);
    check(!ho_tables.units[0].transport, "hand-over says no UAS of a unit where no slot is bound", 0);
    ho_slot_dev = 4;
    ho_slot_protocol = 0x50;
    check(snapshot_units(&offer) && !ho_tables.units[0].transport,
          "hand-over says no UAS of a unit served over Bulk-Only", ho_tables.units[0].transport);
    ho_slot_protocol = 0x62;
    check(snapshot_units(&offer) && ho_tables.units[0].transport == RDHO_UNIT_UAS,
          "hand-over says UAS of a unit served over it", ho_tables.units[0].transport);
    ho_slot_dev = 5;
    check(snapshot_units(&offer) && !ho_tables.units[0].transport,
          "hand-over takes no other device's UAS", ho_tables.units[0].transport);
    ho_slot_dev = 0;
    handover_place(0);
    check(memcmp(&ho_tables.units[2], &empty, sizeof(empty)) == 0 &&
          memcmp(&ho_tables.units[15], &empty, sizeof(empty)) == 0,
          "hand-over zeros unused rows", 0);

    cb->firstdrive = 10;
    cb->nunits = RDHO_UNIT_MAX;
    check(snapshot_units(&offer) && offer.header.unit_count == RDHO_UNIT_MAX &&
          ho_tables.units[15].letter == 25, "hand-over admits a full table through Z:", 0);
    cb->nunits++;
    check(!snapshot_units(&offer) && offer.header.unit_count == RDHO_UNIT_MAX,
          "hand-over refuses a clamped source count", 0);
    cb->nunits--;
    cb->firstdrive++;
    check(!snapshot_units(&offer), "hand-over refuses a drive letter beyond Z:", 0);
    cb = NULL;
    check(snapshot_units(&offer) && !offer.header.unit_count &&
          memcmp(&ho_tables.units[0], &empty, sizeof(empty)) == 0 &&
          memcmp(&ho_tables.units[15], &empty, sizeof(empty)) == 0,
          "hand-over refreshes an empty table without stale rows", 0);
    check(rdcu_ho_snapshot(RDHO_LOW - 1) == RDCU_TR_IDLE &&
          rdcu_ho_snapshot(RDHO_HIGH - RDHO_SIZE + 1) == RDCU_TR_IDLE,
          "hand-over refuses a pointer outside conventional memory", 0);
    cb = saved;
}

/* Physical memory as the image's page tables have it: the pages the shell marked. */
static u32 proof_base, proof_mark[RDHO_DMA_DOCK_BYTES / 4096];
static unsigned proof_reads, proof_unmapped = ~0U;
unsigned long rdcu_plt_peek(unsigned long phys, unsigned char *out, unsigned long len)
{
    u32 page = (phys - proof_base) / 4096;

    proof_reads++;
    if (phys & 4095 || len != 4 || page >= RDHO_DMA_DOCK_BYTES / 4096) return 0;
    memcpy(out, &proof_mark[page], 4);
    return page == proof_unmapped ? 0 : len;
}

static void handover_proof(void)
{
    RDHO_BLOCK *offer = (RDHO_BLOCK *)ident_ram;
    static const u32 low[] = { 0, 1, 4095 };
    unsigned i, page;

    /* the block stands in conventional memory, whose addresses the model cannot use */
    memset(offer, 0, sizeof(*offer));
    offer->dma_phys = proof_base = 0x231000UL;
    offer->dma_bytes = RDHO_DMA_BYTES;
    for (i = 0; i < 3; i++) {
        offer->tables_phys = 0x231000UL + low[i];
        for (page = 0; page < RDHO_DMA_BYTES / 4096; page++)
            proof_mark[page] = offer->tables_phys + page * 4096;
        check(prove_memory(offer) == RDCU_TR_HO_DMA_PROVED, "each page with its mark proves the memory", low[i]);
    }
    for (page = 0; page < RDHO_DMA_BYTES / 4096; page += 85) {
        proof_mark[page] ^= 0x1000;
        check(prove_memory(offer) == RDCU_TR_IDLE, "one page elsewhere is no proof", page);
        proof_mark[page] ^= 0x1000;
    }
    proof_reads = 0;
    offer->tables_phys++;
    check(prove_memory(offer) == RDCU_TR_IDLE && !proof_reads, "a first mark of another page is no proof", 0);
    offer->tables_phys--;
    offer->dma_bytes -= 4096;
    check(prove_memory(offer) == RDCU_TR_IDLE && !proof_reads, "memory of another size is not proved", 0);
    offer->dma_bytes += 4096;
    offer->dma_phys += 4;
    check(prove_memory(offer) == RDCU_TR_IDLE && !proof_reads, "memory not on a page boundary is not proved", 0);
    offer->dma_phys -= 4;
    /* a dock's block of 2 MB, proved to its last page */
    offer->dma_bytes = RDHO_DMA_DOCK_BYTES;
    for (page = 0; page < RDHO_DMA_DOCK_BYTES / 4096; page++)
        proof_mark[page] = offer->tables_phys + page * 4096;
    check(prove_memory(offer) == RDCU_TR_HO_DMA_PROVED, "a block of 2 MB proved", 0);
    proof_mark[RDHO_DMA_DOCK_BYTES / 4096 - 1] ^= 0x1000;
    check(prove_memory(offer) == RDCU_TR_IDLE, "its last page elsewhere is no proof", 0);
    offer->dma_bytes = RDHO_DMA_BYTES;
    proof_unmapped = 200;
    check(prove_memory(offer) == RDCU_TR_IDLE, "memory the image cannot map is not proved", 0);
    proof_unmapped = ~0U;
    check(rdcu_ho_dma(RDHO_LOW - 1) == RDCU_TR_IDLE && rdcu_ho_dma(RDHO_HIGH - RDHO_SIZE + 1) == RDCU_TR_IDLE,
          "the proof refuses an offer outside conventional memory", 0);
}

static void handover_media(void)
{
    static struct wincb table;
    struct wincb *saved = cb;
    unsigned drive;

    cb = &table;
    cb->firstdrive = 4;
    cb->nunits = 3;
    cb->units[0].type = UT_FIXED;
    cb->units[0].state = US_PRESENT;
    cb->units[1].type = UT_SLOT;
    cb->units[1].state = US_PRESENT;
    cb->units[2].type = UT_SLOT;
    cb->units[2].state = 0;
    for (drive = 4; drive <= 6; drive++)
        check(rdcu_ho_media(drive) == RDCU_TR_HO_MEDIA_SERVED,
              "hand-over rejects every owned DOS letter, including reserved slots", drive);
    check(rdcu_ho_media(3) == RDCU_TR_HO_MEDIA_CLEAR &&
          rdcu_ho_media(7) == RDCU_TR_HO_MEDIA_CLEAR,
          "hand-over clears adjacent non-USB letters", 0);
    cb->nunits = 0;
    check(rdcu_ho_media(4) == RDCU_TR_HO_MEDIA_CLEAR, "no DOS units own a letter", 0);
    check(rdcu_ho_media(26) == RDCU_TR_IDLE, "invalid companion drive", 0);
    cb->nunits = WIN_MAXUNITS + 1;
    check(rdcu_ho_media(2) == RDCU_TR_IDLE, "truncated companion media table", 0);
    cb->nunits = 1;
    cb->firstdrive = 26;
    check(rdcu_ho_media(2) == RDCU_TR_IDLE, "invalid companion media unit range", 0);
    cb->nunits = 0;

    cb->nmounted = 2;
    cb->mounted[0].biosdrv = 0x80;
    cb->mounted[0].pad[0] = 2;
    cb->mounted[1].biosdrv = 0x81;
    cb->mounted[1].pad[0] = 3;
    ho_bios_served = 1U << 1;
    check(rdcu_ho_media(2) == RDCU_TR_HO_MEDIA_CLEAR, "BIOS-owned companion drive", 0);
    check(rdcu_ho_media(3) == RDCU_TR_HO_MEDIA_SERVED, "driver-served BIOS companion drive", 0);
    cb->nmounted = 0xFF;
    check(rdcu_ho_media(3) == RDCU_TR_HO_MEDIA_CLEAR, "unknown BIOS map lets non-unit letters through", 0);
    cb->firstdrive = 4;
    cb->nunits = 1;
    check(rdcu_ho_media(4) == RDCU_TR_HO_MEDIA_SERVED, "unknown BIOS map keeps known unit letters", 0);
    ho_bios_served = 0;
    cb = NULL;
    check(rdcu_ho_media(2) == RDCU_TR_IDLE, "missing companion media table", 0);
    cb = saved;
}

/* The drive of a CD unit goes to Windows with its place, so that it keeps its unit. */
static void handover_cds(void)
{
    static const RDHO_CD drive = { 1, 0, { 0, 0 }, 0x13579BDFUL, 2, 0x031209UL, 0x24 };
    static const RDHO_CD empty;

    ho_cd.key = drive.key;
    ho_cd.key2 = drive.key2;
    ho_cd_there = 1;
    handover_place(1);
    memset(&ho_tables, 0xA5, sizeof(ho_tables));
    snapshot_cds();
    check(memcmp(&ho_tables.cds[1], &drive, sizeof(drive)) == 0,
          "hand-over copies a CD unit's drive, its identity and place", 0);
    ho_slot_dev = 4;                    /* rdcu_cd_device(1) */
    ho_slot_protocol = 0x62;
    snapshot_cds();
    check(ho_tables.cds[1].transport == RDHO_UNIT_UAS, "hand-over says UAS of a CD drive served over it",
          ho_tables.cds[1].transport);
    ho_slot_dev = 0;
    check(memcmp(&ho_tables.cds[0], &empty, sizeof(empty)) == 0 &&
          memcmp(&ho_tables.cds[7], &empty, sizeof(empty)) == 0, "hand-over clears a CD unit with no drive", 0);
    handover_place(0);
    ho_cd_there = 0;
    snapshot_cds();
    check(memcmp(&ho_tables.cds[1], &empty, sizeof(empty)) == 0, "hand-over drops a CD drive that left", 0);
}

static void handover_bios(void)
{
    static struct wincb table;
    static RDHO_BLOCK offer;
    static const RDHO_BIOS disk = {
        0x81, RDHO_BIOS_SERVED, 1024, 255, 63, 0x76543210UL, 5,
        { 0x89ABCDEFUL, 0x12345678UL }, 0x2B3C4D5EUL, 0x031209UL, 0x24
    };
    static const RDHO_BIOS empty;
    struct wincb *saved = cb;

    cb = &table;
    table.nbios = CB_MAXBIOS;
    table.biosgeom[1][1] = 4;
    table.biosgeom[1][2] = 255;
    table.biosgeom[1][3] = 63;
    ho_bios_disk.key = disk.key;
    ho_bios_disk.key2 = disk.key2;
    ho_bios_disk.crc0 = disk.crc;
    ho_bios_low = disk.capacity.low;
    ho_bios_high = disk.capacity.high;
    ho_bios_served = (1U << 1) | (1U << 7);
    handover_place(1);
    memset(&offer, 0xA5, sizeof(offer));
    memset(&ho_tables, 0xA5, sizeof(ho_tables));
    check(snapshot_bios(&offer) == RDCU_TR_HO_SNAPSHOT && offer.header.bios_count == 2 &&
          memcmp(&ho_tables.bios[0], &disk, sizeof(disk)) == 0,
          "hand-over copies the served BIOS drive, geometry, identity, place and wide capacity", 0);
    ho_slot_dev = 4;
    ho_slot_protocol = 0x62;
    check(snapshot_bios(&offer) == RDCU_TR_HO_SNAPSHOT &&
          ho_tables.bios[0].state == (RDHO_BIOS_SERVED | RDHO_BIOS_UAS),
          "hand-over says UAS of a BIOS drive served over it", ho_tables.bios[0].state);
    ho_slot_dev = 0;
    check(snapshot_bios(&offer) == RDCU_TR_HO_SNAPSHOT, "hand-over reads the BIOS drives again", 0);
    handover_place(0);
    check(ho_tables.bios[1].drive == 0x87 && !ho_tables.bios[1].cylinders &&
          memcmp(&ho_tables.bios[2], &empty, sizeof(empty)) == 0 &&
          memcmp(&ho_tables.bios[7], &empty, sizeof(empty)) == 0,
          "hand-over compacts served BIOS rows in order and clears unused rows", 0);
    ho_bios_served = 0xFF;
    check(snapshot_bios(&offer) == RDCU_TR_HO_SNAPSHOT && offer.header.bios_count == RDHO_BIOS_MAX &&
          ho_tables.bios[0].drive == 0x80 && ho_tables.bios[7].drive == 0x87,
          "hand-over admits a full BIOS table", 0);
    table.nbios++;
    check(snapshot_bios(&offer) == RDCU_TR_HO_BIOS_COUNT,
          "hand-over refuses an oversized BIOS table", 0);
    table.nbios--;
    table.biosgeom[1][3]++;
    check(snapshot_bios(&offer) == RDCU_TR_HO_BIOS_GEOM,
          "hand-over refuses invalid BIOS geometry", 0);
    table.biosgeom[1][3] = 0;
    table.biosgeom[1][2] = 0;  /* DH=FFh wraps to zero in the resident byte. */
    check(snapshot_bios(&offer) == RDCU_TR_HO_BIOS_HEADS,
          "hand-over refuses zero BIOS heads with cylinders", 0);
    table.biosgeom[1][1] = 0;
    table.biosgeom[1][3] = 63;
    check(snapshot_bios(&offer) == RDCU_TR_HO_BIOS_HEADS,
          "hand-over refuses zero BIOS heads with sectors per track", 0);
    table.biosgeom[1][3] = 0;
    check(snapshot_bios(&offer) == RDCU_TR_HO_SNAPSHOT,
          "hand-over accepts all-zero BIOS geometry", 0);
    ho_bios_low = 0;
    ho_bios_high = 0;
    check(snapshot_bios(&offer) == RDCU_TR_HO_BIOS_CAPACITY,
          "hand-over refuses zero capacity for a served BIOS disk", 0);
    ho_bios_served = 0;
    check(snapshot_bios(&offer) == RDCU_TR_HO_SNAPSHOT && !offer.header.bios_count &&
          memcmp(&ho_tables.bios[0], &empty, sizeof(empty)) == 0 &&
          memcmp(&ho_tables.bios[7], &empty, sizeof(empty)) == 0,
          "hand-over refreshes an empty BIOS table without stale rows", 0);
    cb = saved;
}

/* Record 0010, section 22.4: classify names a row's line only under /IRQ
   and only as stage 4 offers it. */
static u32 irq_line_bdf, irq_line_segment;
static u32 fake_irq_line(u32 bdf, u32 segment)
{
    irq_line_bdf = bdf;
    irq_line_segment = segment;
    return bdf == 0x20 ? 11 : 0;
}

static void handover_irq(RDHO_PCI *row)
{
    RDHO_PCI copy = *row;

    rdcu_ho_irq_line = NULL;
    copy.irq_line = 5;
    copy.irq_owner = RDHO_IRQ_EXCLUSIVE;
    classify_row(&copy, RDHO_SW_IRQ, 0x1234, 1);
    check(copy.irq_line == 0 && copy.irq_owner == RDHO_IRQ_UNOWNED,
          "hand-over leaves the line unowned before stage 4 plans", 0);
    rdcu_ho_irq_line = fake_irq_line;
    copy.bdf = 0x20;
    classify_row(&copy, 0, 0x1234, 1);
    check(copy.irq_line == 0 && copy.irq_owner == RDHO_IRQ_UNOWNED,
          "hand-over names no line without /IRQ", 0);
    classify_row(&copy, RDHO_SW_IRQ, 0x1234, 1);
    check(copy.irq_line == 11 && copy.irq_owner == RDHO_IRQ_EXCLUSIVE &&
          irq_line_bdf == 0x20 && irq_line_segment == 0x1234 &&
          copy.disposition == handover_disposition(&copy, RDHO_SW_IRQ),
          "hand-over names the exclusive line stage 4 offers", 0);
    classify_row(&copy, RDHO_SW_IRQ, 0x1234, 0);
    check(copy.irq_line == 0 && copy.irq_owner == RDHO_IRQ_UNOWNED,
          "hand-over names no line where Windows uses none", 0);
    copy.bdf = 0x28;
    classify_row(&copy, RDHO_SW_IRQ, 0x1234, 1);
    check(copy.irq_line == 0 && copy.irq_owner == RDHO_IRQ_UNOWNED,
          "hand-over leaves a line stage 4 does not offer unowned", 0);
    rdcu_ho_irq_line = NULL;
}

static void handover_pci(void)
{
    static RDHO_BLOCK offer;
    static const RDHO_PCI xhci = {
        0x0101, 3, RDHO_EXCLUDED, 0x1234, 0x5678, 0x0C, 3, 0x30, 2,
        { 0xFEB0000CUL, 0x12345678UL, 0xA0000008UL, 0xB001UL, 0xC031UL, 0xA1000000UL },
        0xABCD, 0xEF01, 0, 0, { 0 }
    };
    static const RDHO_PCI empty[RDHO_PCI_MAX];
    struct hc_pci pci = { 0x0101, 0x56781234UL, 0x0C033002UL, 3 };
    unsigned i;

    pci_last = 2;
    cfg_n = 0;
    cfg_add(0, 0x11118086UL, 0, 0, 0, 0xD041);
    cfg_add(0x0100, 0x22228086UL, 0x10, 0xFED00000UL, 0, 0);
    cfg[1][0x0E] = 0x80;
    cfg_add(xhci.bdf, pci.id, xhci.interface_code, xhci.bar[0], xhci.bar[1], xhci.bar[4]);
    for (i = 2; i < 6; i++)
        rdcu_pci_put(xhci.bdf, 0x10 + i * 4, xhci.bar[i], 4);
    rdcu_pci_put(xhci.bdf, 0x2C, 0xEF01ABCDUL, 4);
    cfg_add(0x0108, 0x33338086UL, 0x20, 0xFEC00000UL, 0, 0);
    cfg_add(0x0200, 0x44448086UL, 0xFE, 0, 0, 0); /* USB device function */
    memset(&offer, 0xA5, sizeof(offer));
    memset(&ho_tables, 0xA5, sizeof(ho_tables));
    check(snapshot_pci(&offer) && offer.header.pci_count == 4 &&
          offer.header.pci_mechanism == 1 && offer.header.last_bus == 2 &&
          ho_tables.pci[0].bdf == 0 && ho_tables.pci[0].type == 0 && ho_tables.pci[0].bar[4] == 0xD041 &&
          ho_tables.pci[1].bdf == 0x0100 && ho_tables.pci[1].type == 1 &&
          ho_tables.pci[3].bdf == 0x0108 && ho_tables.pci[3].type == 2,
          "hand-over shares the USB host scan and captures the PCI BIOS limits", 0);
    check(memcmp(&ho_tables.pci[2], &xhci, sizeof(xhci)) == 0,
          "hand-over copies PCI identity, class and all raw BARs including the high dword", 0);
    check(memcmp(ho_tables.pci + 4, empty, sizeof(empty) - 4 * sizeof(RDHO_PCI)) == 0,
          "hand-over clears all PCI rows past the count", 0);
    check(!snapshot_pci_row(&offer, &pci), "hand-over refuses a duplicate PCI BDF", 0);
    pci.bdf = 0x0208;
    pci.type = 2;
    check(!snapshot_pci_row(&offer, &pci), "hand-over refuses a PCI type/class mismatch", 0);
    pci.type = 3;
    offer.header.pci_mechanism = 0;
    check(!snapshot_pci_row(&offer, &pci), "hand-over refuses PCI rows without mechanism #1", 0);

    cfg_n = 0;
    for (i = 0; i < RDHO_PCI_MAX; i++)
        cfg_add(i * 8, 0x55558086UL, 0x20, 0, 0, 0);
    check(snapshot_pci(&offer) && offer.header.pci_count == RDHO_PCI_MAX &&
          ho_tables.pci[RDHO_PCI_MAX - 1].bdf == (RDHO_PCI_MAX - 1) * 8,
          "hand-over admits a full PCI table", 0);
    cfg_add(RDHO_PCI_MAX * 8, 0x55558086UL, 0x20, 0, 0, 0);
    check(!snapshot_pci(&offer) && offer.header.pci_count == RDHO_PCI_MAX,
          "hand-over refuses an oversized PCI table", 0);
    {   /* a dock numbered above the BIOS's last bus (record 0034, section 4.5) */
        struct RdcuHost kept = rdcu_hcc[0];
        u32 n = rdcu_hcc_n;

        memset(&rdcu_hcc[0], 0, sizeof(rdcu_hcc[0]));
        rdcu_hcc[0].bdf = 0x0200;
        rdcu_hcc[0].hp = 1;
        rdcu_hcc_n = 1;
        dock_short = 0;
        pci_last = 0;
        pci_last_bus = 2;               /* the hot plug reached it */
        cfg_n = 0;
        cfg_add(0, 0x55558086UL, 0x20, 0, 0, 0);
        cfg_add(0x0200, 0x55558086UL, 0x30, 0, 0, 0);
        ho_tables.settings.entries[RDCU_SET_MAX_PCI_BUS].value = 0;
        check(snapshot_pci(&offer) && offer.header.pci_count == 2 && offer.header.last_bus == 2 &&
              ho_tables.settings.entries[RDCU_SET_MAX_PCI_BUS].value == 2 && !pci_last,
              "a dock's bus above the BIOS's last: both limits raised, for this scan alone", 0);
        cfg_n = 0;
        for (i = 0; i < RDHO_PCI_MAX; i++)
            cfg_add(i * 8, 0x55558086UL, 0x20, 0, 0, 0);
        cfg_add(0x0200, 0x55558086UL, 0x30, 0, 0, 0);
        check(snapshot_pci(&offer) && offer.header.pci_count == RDHO_PCI_MAX,
              "a dock's controller past a full table does not cost the offer", 0);
        dock_short = 1;
        cfg_n = 0;
        cfg_add(0, 0x55558086UL, 0x20, 0, 0, 0);
        cfg_add(0x0200, 0x55558086UL, 0x30, 0, 0, 0);
        ho_tables.settings.entries[RDCU_SET_MAX_PCI_BUS].value = 2;
        check(snapshot_pci(&offer) && offer.header.pci_count == 1 && offer.header.last_bus == 0 &&
              !ho_tables.settings.entries[RDCU_SET_MAX_PCI_BUS].value,
              "a dock left out: both bus limits the BIOS's", 0);
        dock_short = 0;
        pci_last_bus = 0;
        rdcu_hcc[0] = kept;
        rdcu_hcc_n = n;
        pci_last = 2;
    }

    /* a bus past the PCI BIOS's last, reached by the hot plug */
    pci_last_bus = 3;
    cfg_n = 0;
    cfg_add(0, 0x55558086UL, 0x20, 0, 0, 0);
    cfg_add(0x0300, 0x55558086UL, 0x20, 0, 0, 0);
    check(snapshot_pci(&offer) && offer.header.pci_count == 2 && offer.header.last_bus == 3 &&
          ho_tables.pci[1].bdf == 0x0300,
          "hand-over holds a controller past the PCI BIOS's last bus, and names that bus", 0);
    cfg_n = 0;
    for (i = 0; i < RDHO_PCI_MAX; i++)
        cfg_add(i * 8, 0x55558086UL, 0x20, 0, 0, 0);
    cfg_add(0x0300, 0x55558086UL, 0x20, 0, 0, 0);
    check(snapshot_pci(&offer) && offer.header.pci_count == RDHO_PCI_MAX && offer.header.last_bus == 3,
          "hand-over with a full table leaves a later bus out and keeps the offer", 0);
    pci_last_bus = pci_last;

    pci_last = 0xFFFFFFFFUL;
    check(snapshot_pci(&offer) && !offer.header.pci_count &&
          !offer.header.pci_mechanism && !offer.header.last_bus &&
          memcmp(ho_tables.pci, empty, sizeof(empty)) == 0,
          "hand-over clears the PCI inventory when mechanism #1 is unavailable", 0);
}

static void ini_settings(void)
{
    static const unsigned levels[] = {0, 2, 4};
    static const char ini_path[] = "C:\\RDCU\\RDCUSBD.INI";
    static const char *const default_log =
        "dos: setting RdcUsbDebugLevel = 2 (the core's default)\n"
        "dos: setting RdcUsbSerialRxSize = 1024 (the core's default)\n";
    static struct {
        struct rdcu_ini_result in;
        struct rdcu_ini_msg msg;
    } disk, work;
    static struct rdcu_ini_result saved;
    struct rdcu_ini_result *in = &disk.in;
    struct rdcu_ini_row *row = in->rows;
    RDCU_SETTING table[RDCU_SET_COUNT];
    RDHO_SETTINGS offer;
    unsigned i;

    check(sizeof(struct rdcu_ini_result) == 26 + 12 * RDCU_INI_KEY_COUNT &&
          offsetof(struct rdcu_ini_result, rows) == 26 &&
          offsetof(struct rdcu_ini_result, path_lin) == 16 &&
          offsetof(struct rdcu_ini_result, msg_off) == 22 &&
          sizeof(struct rdcu_ini_row) == 12 && offsetof(struct rdcu_ini_row, source) == 6 &&
          offsetof(struct rdcu_ini_row, present) == 7 &&
          offsetof(struct rdcu_ini_result, omitted) == 24 &&
          offsetof(struct rdcu_ini_row, offered) == 8 &&
          sizeof(struct rdcu_ini_msg) == 28 && offsetof(struct rdcu_ini_msg, value) == 4 &&
          offsetof(struct rdcu_ini_msg, offered) == 8 && offsetof(struct rdcu_ini_msg, name) == 12,
          "INIT settings wire layout", 0);
    check(sizeof(struct rdcu_ini_io) == 51 && offsetof(struct rdcu_ini_io, text) == 7 &&
          offsetof(struct rdcu_ini_io, output) == 19 && offsetof(struct rdcu_ini_io, size) == 23 &&
          offsetof(struct rdcu_ini_io, console) == 27,
          "INIT stream request wire layout", 0);
    memset(&disk, 0, sizeof(disk));
    in->magic = RDCU_INI_MAGIC;
    in->version = RDCU_INI_VERSION;
    in->key_count = RDCU_INI_KEY_COUNT;
    in->path_lin = (u32)ini_path;
    rdcu_opts = rdcu_own = rdcu_log_set = 0;
    xhci_timeout_ms = 0;
    pci_last_bus = 7;
    for (i = 0; i < 6; ++i) {
        const char *settings;
        logbuf[0] = 0;
        in->file_status = i == 1 ? RDCU_INI_SKIPPED : i == 0 ? RDCU_INI_MISSING : RDCU_INI_READ;
        in->settings = i == 4;
        in->msg_count = in->errors = i == 5;
        in->msg_off = sizeof(*in);
        disk.msg.code = RDCU_INI_NUMBER;
        disk.msg.line = 12;
        disk.msg.key_index = RDCU_INI_SERIALRXSIZE_ID;
        row[RDCU_INI_SERIALRXSIZE_ID].value = 4096;
        row[RDCU_INI_SERIALRXSIZE_ID].source = i == 5 ? RDCU_INI_DROPPED : RDCU_INI_DEFAULT;
        row[RDCU_INI_SERIALRXSIZE_ID].present = 0;
        if (i == 4) {
            row[RDCU_INI_USB3HUBS_ID].value = 0;
            row[RDCU_INI_USB3HUBS_ID].source = RDCU_INI_FILE;
            row[RDCU_INI_USB3HUBS_ID].present = 1;
        } else row[RDCU_INI_USB3HUBS_ID].source = RDCU_INI_DEFAULT;
        rdcu_ini_init(in, sizeof(*in) + in->msg_count * sizeof(disk.msg), &work, sizeof(work));
        rdcu_init_log_level(rdcu_opts);
        rdcu_svc_settings(table);
        check(table[RDCU_SET_DEBUG_LEVEL].State == RDCU_SET_ABSENT &&
              table[RDCU_SET_DEBUG_LEVEL].Value == RDCU_SET_DEBUG_LEVEL_DEFAULT &&
              table[RDCU_SET_USB3_HUBS].State == (i == 4 ? RDCU_SET_FOUND : RDCU_SET_ABSENT),
              "missing, skipped, empty, absent and invalid settings take defaults", i);
        check(OsGetConfig("RdcUsbDebugLevel", 0) == 2 &&
              OsGetConfig("RdcUsbSerialRxSize", 1024) == 1024,
              "no explicit value reaches a named query", i);
        settings = strstr(logbuf, i == 4 ? "dos: setting RdcUsbDebugLevel" : "dos: setting ");
        check(settings && !strcmp(settings, default_log), "unchanged settings log without an explicit value", i);
        if (i == 4)
            check(strstr(logbuf, "RdcUsbUsb3Hubs = 0 (the file, line 0)") != NULL,
                  "settings read through the contract are logged", i);
        if (i == 5)
            check(strstr(logbuf, "RDCUSBD.INI line 12: no number in RdcUsbSerialRxSize") != NULL,
                  "invalid value has a message row", i);
    }

    memset(&disk, 0, sizeof(disk));
    in->magic = RDCU_INI_MAGIC;
    in->version = RDCU_INI_VERSION;
    in->key_count = RDCU_INI_KEY_COUNT;
    in->file_status = RDCU_INI_READ;
    in->msg_off = sizeof(*in);
    row[RDCU_INI_ISOQUEUEMS_ID].source = RDCU_INI_FILE;
    row[RDCU_INI_ISOQUEUEMS_ID].present = 1;
    row[RDCU_INI_HUBMULTITT_ID].source = RDCU_INI_FILE;
    row[RDCU_INI_HUBMULTITT_ID].value = row[RDCU_INI_HUBMULTITT_ID].present = 1;
    row[RDCU_INI_SERIALRXSIZE_ID].source = RDCU_INI_FILE;
    row[RDCU_INI_SERIALRXSIZE_ID].present = 1;
    row[RDCU_INI_SERIALRXSIZE_ID].line = 3;
    row[RDCU_INI_SERIALRXSIZE_ID].value = 2048;
    row[RDCU_INI_DOSRTC_ID].source = RDCU_INI_FILE;
    row[RDCU_INI_DOSRTC_ID].present = 1;
    row[RDCU_INI_DOSRTC_ID].value = 2;
    row[RDCU_INI_DOSCONTROLLERS_ID].source = RDCU_INI_SWITCH;
    row[RDCU_INI_XHCICOMMANDTIMEOUTMS_ID].source = RDCU_INI_SWITCH;
    row[RDCU_INI_XHCICOMMANDTIMEOUTMS_ID].present = 1;
    row[RDCU_INI_XHCICOMMANDTIMEOUTMS_ID].value = 6000;
    row[RDCU_INI_DEBUGLEVEL_ID].source = RDCU_INI_FILE;
    row[RDCU_INI_DEBUGLEVEL_ID].present = 1;
    for (i = 0; i <= ARRAY_SIZE(levels); ++i) {
        unsigned level = i < ARRAY_SIZE(levels) ? levels[i] : 3;

        rdcu_opts = i == ARRAY_SIZE(levels) ? OPT_DEBUG : 0;
        row[RDCU_INI_DEBUGLEVEL_ID].value = i == ARRAY_SIZE(levels) ? 4 : level;
        logbuf[0] = 0;
        saved = *in;
        rdcu_ini_init(in, sizeof(*in) + in->msg_count * sizeof(disk.msg), &work, sizeof(work));
        /* A later query cannot depend on either copy used at INIT. */
        memset(&disk, 0, sizeof(disk));
        memset(&work, 0, sizeof(work));
        rdcu_svc_xhci_timeout_init(8000);
        rdcu_init_log_level(rdcu_opts);
        check(!rdcu_log_set && rdcu_log_level == level && RdcuClUtLevel == level &&
              rdcu_blk_debug == (level >= 2),
              "INIT applies the effective debug level through the runtime path", i);
        rdcu_svc_settings(table);
        memset(&offer, 0, sizeof(offer));
        check(snapshot_settings(&offer, 0, table, RDCU_SET_COUNT) &&
              offer.log_level == level && offer.entries[RDCU_SET_DEBUG_LEVEL].value == level &&
              (offer.ownership & RDHO_SW_MULTITT) &&
              offer.entries[RDCU_SET_HUB_MULTI_TT].value == 1 &&
              offer.entries[RDCU_SET_MAX_PCI_BUS].value == 7,
              "the offer carries merged debug and MultiTT alongside the BIOS bus", i);
        check(offer.entries[RDCU_SET_ISO_QUEUE_MS].value == 0 &&
              offer.entries[RDCU_SET_ISO_QUEUE_MS].state == RDHO_SETTING_APPLICABLE &&
              table[RDCU_SET_ISO_QUEUE_MS].State == RDCU_SET_FOUND,
              "the offer carries the explicit zero ISO queue from the file", i);
        check(table[RDCU_SET_DEBUG_LEVEL].State == RDCU_SET_FOUND &&
              table[RDCU_SET_XHCI_COMMAND_TIMEOUT_MS].State == RDCU_SET_FOUND &&
              table[RDCU_SET_XHCI_COMMAND_TIMEOUT_MS].Value == 8000 &&
              OsGetConfig("RdcUsbDebugLevel", 2) == level &&
              OsGetConfig("RdcUsbXhciCommandTimeoutMs", 5000) == 8000 &&
              OsGetConfig("RdcUsbHubMultiTt", 0) == 1 &&
              OsGetConfig("RdcUsbSerialRxSize", 1024) == 2048 &&
              OsGetConfig("RdcUsbDosRtc", 0) == 2 &&
              OsGetConfig("RdcUsbDosControllers", 1) == 0 &&
              OsGetConfig("RdcUsbMaxPciBus", 0) == 7,
              "named and contract answers survive INIT and retain switch precedence", i);
        check(strstr(logbuf, "RdcUsbSerialRxSize = 2048 (the file, line 3)") &&
              strstr(logbuf, i == ARRAY_SIZE(levels) ? "(the switch /D)" : "(the file, line 0)"),
              "named answers log their sources", i);
        *in = saved;
    }
    rdcu_api_setopt(RDCU_OPT_DEBUG, 0);
    rdcu_svc_settings(table);
    check(table[RDCU_SET_DEBUG_LEVEL].Value == 0 && OsGetConfig("RdcUsbDebugLevel", 2) == 0,
          "runtime SETOPT wins over both the file and /D", 0);
#ifdef RDCU_SET_XHCI_PACKET_ALIGN
    {
        /* rdc-usb-core record 0121, section 9: any value found goes to the core as it is */
        static const RDCU_U32 values[][2] = {
            {0, 1}, {1, 2}, {2, 0}, {7, 3}, {0xFFFFFFFFUL, 2}, {3, 0xFFFFFFFFUL}};
        unsigned j;

        for (j = 0; j < ARRAY_SIZE(values); ++j) {
            saved = *in;
            row[RDCU_INI_XHCIPACKETALIGN_ID].source = RDCU_INI_FILE;
            row[RDCU_INI_XHCIPACKETALIGN_ID].present = 1;
            row[RDCU_INI_XHCIPACKETALIGN_ID].value = values[j][0];
            row[RDCU_INI_XHCIDOORBELLREADBACK_ID].source = j & 1 ? RDCU_INI_SWITCH : RDCU_INI_FILE;
            row[RDCU_INI_XHCIDOORBELLREADBACK_ID].present = 1;
            row[RDCU_INI_XHCIDOORBELLREADBACK_ID].value = values[j][1];
            logbuf[0] = 0;
            rdcu_ini_init(in, sizeof(*in) + in->msg_count * sizeof(disk.msg), &work, sizeof(work));
            rdcu_svc_settings(table);
            memset(&offer, 0, sizeof(offer));
            check(table[RDCU_SET_XHCI_PACKET_ALIGN].State == RDCU_SET_FOUND &&
                  table[RDCU_SET_XHCI_PACKET_ALIGN].Value == values[j][0] &&
                  table[RDCU_SET_XHCI_DOORBELL_READBACK].State == RDCU_SET_FOUND &&
                  table[RDCU_SET_XHCI_DOORBELL_READBACK].Value == values[j][1],
                  "the xHCI packet alignment and doorbell read-back reach the core unchanged", j);
            check(snapshot_settings(&offer, 0, table, RDCU_SET_COUNT) && offer.count == 13 &&
                  offer.version == 7 &&
                  offer.entries[RDCU_SET_XHCI_PACKET_ALIGN].value == values[j][0] &&
                  offer.entries[RDCU_SET_XHCI_DOORBELL_READBACK].value == values[j][1] &&
                  offer.entries[RDCU_SET_XHCI_PACKET_ALIGN].state == RDHO_SETTING_APPLICABLE &&
                  offer.entries[RDCU_SET_XHCI_DOORBELL_READBACK].state == RDHO_SETTING_APPLICABLE,
                  "the offer carries both xHCI rules as found", j);
            *in = saved;
            row[RDCU_INI_XHCIPACKETALIGN_ID].source = RDCU_INI_DEFAULT;
            row[RDCU_INI_XHCIPACKETALIGN_ID].present = 0;
            row[RDCU_INI_XHCIDOORBELLREADBACK_ID].source = RDCU_INI_DEFAULT;
            row[RDCU_INI_XHCIDOORBELLREADBACK_ID].present = 0;
        }
        rdcu_ini_init(in, sizeof(*in) + in->msg_count * sizeof(disk.msg), &work, sizeof(work));
        rdcu_svc_settings(table);
        check(table[RDCU_SET_XHCI_PACKET_ALIGN].State == RDCU_SET_ABSENT &&
              table[RDCU_SET_XHCI_DOORBELL_READBACK].State == RDCU_SET_ABSENT &&
              table[RDCU_SET_XHCI_PACKET_ALIGN].Value == 1 &&
              table[RDCU_SET_XHCI_DOORBELL_READBACK].Value == 1,
              "no key and no switch leave both xHCI rules absent at 1", 0);
        {
            /* the settings results unavailable: the switches from the shell's block */
            static struct rdcu_hcsw sw;

            memset(&sw, 0, sizeof(sw));
            sw.magic = RDCU_HCSW_MAGIC;
            sw.xhci[0].value = 7;
            sw.xhci[0].given = 1;
            sw.xhci[1].value = 0xFFFFFFFFUL;
            sw.xhci[1].given = 1;
            rdcu_ini_init((const struct rdcu_ini_result *)RDCU_INI_UNAVAILABLE, 0, NULL, 0);
            rdcu_ini_xhci_rules(&sw);
            rdcu_svc_settings(table);
            check(table[RDCU_SET_XHCI_PACKET_ALIGN].State == RDCU_SET_FOUND &&
                  table[RDCU_SET_XHCI_PACKET_ALIGN].Value == 7 &&
                  table[RDCU_SET_XHCI_DOORBELL_READBACK].State == RDCU_SET_FOUND &&
                  table[RDCU_SET_XHCI_DOORBELL_READBACK].Value == 0xFFFFFFFFUL,
                  "the xHCI rule switches reach the core without the settings results", 0);
            sw.xhci[1].given = 0;
            rdcu_ini_init((const struct rdcu_ini_result *)RDCU_INI_UNAVAILABLE, 0, NULL, 0);
            rdcu_ini_xhci_rules(&sw);
            rdcu_ini_xhci_rules(NULL);
            rdcu_svc_settings(table);
            check(table[RDCU_SET_XHCI_PACKET_ALIGN].State == RDCU_SET_FOUND &&
                  table[RDCU_SET_XHCI_DOORBELL_READBACK].State == RDCU_SET_ABSENT &&
                  table[RDCU_SET_XHCI_DOORBELL_READBACK].Value == 1,
                  "a switch not given leaves its xHCI rule absent", 0);
            sw.magic = 0;
            sw.xhci[1].given = 1;
            rdcu_ini_init((const struct rdcu_ini_result *)RDCU_INI_UNAVAILABLE, 0, NULL, 0);
            rdcu_ini_xhci_rules(&sw);
            rdcu_svc_settings(table);
            check(table[RDCU_SET_XHCI_PACKET_ALIGN].State == RDCU_SET_ABSENT &&
                  table[RDCU_SET_XHCI_DOORBELL_READBACK].State == RDCU_SET_ABSENT,
                  "a switch block the shell did not fill is not read", 0);
            rdcu_ini_init(NULL, 0, NULL, 0);
        }
    }
#endif
    for (i = 0; i < 3; ++i) {
        in->magic = i == 0 ? 0 : RDCU_INI_MAGIC;
        in->version = i == 1 ? 0 : RDCU_INI_VERSION;
        in->key_count = i == 2 ? 0 : RDCU_INI_KEY_COUNT;
        logbuf[0] = 0;
        rdcu_ini_init(in, sizeof(*in) + in->msg_count * sizeof(disk.msg), &work, sizeof(work));
        check(OsGetConfig("RdcUsbSerialRxSize", 1024) == 1024 &&
              strstr(logbuf, "invalid INIT results, ignored"),
              "incorrect INIT magic, version and count are rejected", i);
    }
    rdcu_ini_init((const struct rdcu_ini_result *)RDCU_INI_UNAVAILABLE, 0, NULL, 0);
    check(strstr(logbuf, "settings file diagnostics unavailable") != NULL,
          "stream fallback reaches the INIT log", 0);
    rdcu_ini_init(NULL, 0, NULL, 0);
    xhci_timeout_ms = 0;
    rdcu_opts = rdcu_log_set = 0;
    rdcu_init_log_level(rdcu_opts);
}

static void handover_settings(void)
{
    static RDHO_BLOCK offer;
    static struct wincb shell;
    static const RDHO_SETTING empty[RDHO_SETTING_MAX];
    RDCU_SETTING table[RDCU_SET_COUNT];
    RDCU_SETTING oversized[RDHO_SETTING_MAX + 1];
    unsigned i;

    cb = &shell;
    cb->slotreq = 0x82;
    cfg_n = 0;
    pci_last_bus = pci_last = 2;
    rdcu_opts = OPT_NOXHCI | OPT_NOOHCI | OPT_NOEHCI | OPT_DEBUG;
    rdcu_opts2 = OPT2_NOTBUSB;
    rdcu_own = RDCU_SW_MULTITT | RDCU_SW_IRQ;
    rdcu_log_set = 1;
    rdcu_log_level = 4;
    rdcu_mspeed = 75;
    xhci_timeout_ms = 7200;
    offer.header.switches = RDHO_SW_WIN;
    cfg_add(0x08, 0x11118086UL, 0x30, 0xFEB00000UL, 0, 0);

    rdcu_svc_settings(table);
    check(snapshot_offer(&offer) == RDCU_TR_HO_SNAPSHOT &&
          ho_tables.settings.version == RDCU_SET_TABLE_VERSION &&
          ho_tables.settings.count == RDCU_SET_COUNT,
          "hand-over captures the version and count of the timed settings snapshot", 0);
    check(ho_tables.settings.opts == rdcu_opts && ho_tables.settings.opts2 == rdcu_opts2 &&
          ho_tables.settings.log_level == 4 && ho_tables.settings.pointer_speed == 150 &&
          ho_tables.settings.slot_request == 0x82 &&
          ho_tables.settings.ownership == (RDHO_SW_WIN | RDHO_SW_MULTITT | RDHO_SW_IRQ),
          "hand-over carries the current DOS scalar settings", 0);
    for (i = 0; i < RDCU_SET_COUNT; i++)
        check(ho_tables.settings.entries[i].id == i &&
              ho_tables.settings.entries[i].value == table[i].Value,
              "hand-over preserves ordered core IDs and effective values", i);
    check(ho_tables.settings.entries[RDCU_SET_HUB_MULTI_TT].state == RDHO_SETTING_APPLICABLE &&
          ho_tables.settings.entries[RDCU_SET_DEBUG_LEVEL].state == RDHO_SETTING_APPLICABLE &&
          ho_tables.settings.entries[RDCU_SET_XHCI_COMMAND_TIMEOUT_MS].state == RDHO_SETTING_EXCLUDED &&
          ho_tables.settings.entries[RDCU_SET_OHCI_OUT_PACKETS].state == RDHO_SETTING_EXCLUDED &&
          ho_tables.settings.entries[RDCU_SET_USB3_HUBS].state == RDHO_SETTING_EXCLUDED &&
          ho_tables.settings.entries[RDCU_SET_AMD_SMBUS_REV].state == RDHO_SETTING_EXCLUDED &&
          ho_tables.settings.entries[RDCU_SET_MAX_PCI_BUS].state == RDHO_SETTING_EXCLUDED,
          "hand-over gives type exclusions precedence over row applicability", 0);
    check(offer.header.pci_count == 1 &&
          handover_disposition(&ho_tables.pci[0], ho_tables.settings.ownership) == RDHO_EXCLUDED,
          "hand-over keeps the xHCI row excluded with an explicit XHCITO", 0);
#ifdef RDCU_SET_XHCI_EXTENDED_TBC
    check(ho_tables.settings.entries[8].value == RDCU_SET_XHCI_EXTENDED_TBC_DEFAULT &&
          ho_tables.settings.entries[8].state == RDHO_SETTING_EXCLUDED,
          "hand-over carries extended TBC with the xHCI exclusion", 0);
#endif
#ifdef RDCU_SET_ISO_QUEUE_MS
    check(ho_tables.settings.entries[9].value == 320 &&
          ho_tables.settings.entries[9].state == RDHO_SETTING_APPLICABLE,
          "hand-over carries the host-owned ISO queue duration", 0);
#endif
#ifdef RDCU_SET_XHCI_PACKET_ALIGN
    check(sizeof(RDHO_BLOCK) == 168 && RDHO_SIZE == 168 && sizeof(RDHO_TABLES) == 2544 &&
          RDHO_SETTING_MAX == 13 && RDHO_VERSION == 21,
          "the thirteen-row offer is layout 21: 168 resident bytes, tables of 2544", (unsigned)sizeof(RDHO_TABLES));
    for (i = RDCU_SET_XHCI_PACKET_ALIGN; i <= RDCU_SET_XHCI_DOORBELL_READBACK; i++)
        check(ho_tables.settings.entries[i].id == i && ho_tables.settings.entries[i].value == 1 &&
              ho_tables.settings.entries[i].state == RDHO_SETTING_EXCLUDED,
              "hand-over carries the xHCI rules with the xHCI exclusion", i);
    check(ho_tables.settings.entries[RDCU_SET_ISO_BEFORE_INTERRUPT].value == 1 &&
          rdho_setting_state(RDCU_SET_ISO_BEFORE_INTERRUPT, RDHO_OPT_NOUHCI >> 2) == RDHO_SETTING_EXCLUDED &&
          rdho_setting_state(RDCU_SET_ISO_BEFORE_INTERRUPT, RDHO_OPT_NOUHCI >> 3) == RDHO_SETTING_APPLICABLE,
          "hand-over carries the recording's place with the EHCI exclusion", 0);
#endif

    rdcu_own = rdcu_log_set = rdcu_mspeed = xhci_timeout_ms = 0;
    rdcu_opts = 0;
    rdcu_log_level = RDCU_SET_DEBUG_LEVEL_DEFAULT;
    check(snapshot_offer(&offer) == RDCU_TR_HO_SNAPSHOT &&
          ho_tables.settings.ownership == RDHO_SW_WIN &&
          ho_tables.settings.entries[RDCU_SET_XHCI_COMMAND_TIMEOUT_MS].state == RDHO_SETTING_APPLICABLE &&
          ho_tables.settings.entries[RDCU_SET_XHCI_COMMAND_TIMEOUT_MS].value == RDCU_SET_XHCI_COMMAND_TIMEOUT_DEFAULT &&
          ho_tables.settings.pointer_speed == 100,
          "hand-over refreshes defaults on a new snapshot", 0);
#ifdef RDCU_SET_XHCI_PACKET_ALIGN
    for (i = RDCU_SET_XHCI_PACKET_ALIGN; i <= RDCU_SET_XHCI_DOORBELL_READBACK; i++)
        check(ho_tables.settings.entries[i].state == RDHO_SETTING_APPLICABLE,
              "hand-over marks the xHCI rules applicable while xHCI is served", i);
    check(rdho_setting_state(RDCU_SET_XHCI_PACKET_ALIGN, RDHO_OPT_NOUHCI >> 3) == RDHO_SETTING_EXCLUDED &&
          rdho_setting_state(RDCU_SET_XHCI_DOORBELL_READBACK, RDHO_OPT_NOUHCI >> 2) == RDHO_SETTING_APPLICABLE &&
          rdho_setting_state(RDCU_SET_COUNT, 0) == RDHO_SETTING_UNKNOWN,
          "the xHCI rules follow /NOXHCI alone", 0);
#endif
    table[1].Id = 100;
    check(snapshot_settings(&ho_tables.settings, RDHO_SW_WIN, table, 2) &&
          ho_tables.settings.entries[1].id == 100 &&
          ho_tables.settings.entries[1].state == RDHO_SETTING_UNKNOWN &&
          memcmp(ho_tables.settings.entries + 2, empty, sizeof(empty) - 2 * sizeof(RDHO_SETTING)) == 0,
          "hand-over clears unused settings rows", 0);
    memset(oversized, 0, sizeof(oversized));
    check(!snapshot_settings(&ho_tables.settings, RDHO_SW_WIN, oversized, RDHO_SETTING_MAX + 1),
          "hand-over refuses more than its settings capacity", 0);
    cb = NULL;
}

/* Record 0034, section 4.5: the hot plug's rows marked and polled, and none
   beyond what the enhanced mode driver serves. */
static void handover_plugged(void)
{
    static struct RdcuHost kept[10];
    u32 n = rdcu_hcc_n, i;

    memcpy(kept, rdcu_hcc, sizeof(kept));
    memset(ho_tables.pci, 0, sizeof(ho_tables.pci));
    memset(rdcu_hcc, 0, sizeof(kept));
    for (i = 0; i < 10; i++) {
        ho_tables.pci[i].bdf = (u16)(0x100 + i * 8);
        ho_tables.pci[i].disposition = RDHO_RELEASED;
        ho_tables.pci[i].irq_line = 11;
        ho_tables.pci[i].irq_owner = RDHO_IRQ_EXCLUSIVE;
        rdcu_hcc[i].bdf = 0x100 + i * 8;
        rdcu_hcc[i].hp = i == 1 || i >= 8;
    }
    rdcu_hcc_n = 10;
    plugged_rows(10);
    check(!ho_tables.pci[0].reserved[1] && ho_tables.pci[0].irq_line == 11, "a controller of the scan as it was", 0);
    check(ho_tables.pci[1].reserved[1] == RDHO_ROW_PLUGGED && !ho_tables.pci[1].irq_line &&
          ho_tables.pci[1].irq_owner == RDHO_IRQ_UNOWNED, "a hot plug row marked, polled", 0);
    check(ho_tables.pci[1].disposition == RDHO_RELEASED && ho_tables.pci[8].disposition == RDHO_EXCLUDED &&
          ho_tables.pci[9].disposition == RDHO_EXCLUDED && ho_tables.pci[7].disposition == RDHO_RELEASED,
          "eight offered, the last plugged ones left out", 0);
    /* a dock pulled while Windows ran: nothing written, not started */
    memset(rdcu_hcc, 0, sizeof(kept));
    rdcu_hcc[0].bdf = 0x100;
    rdcu_hcc[0].hp = 1;
    rdcu_hcc[0].type = HCC_XHCI;
    rdcu_hcc[0].state = HCC_STOPPED;
    rdcu_hcc[0].restart_owed = 1;
    rdcu_hcc[0].id.Vendor = 0x1234;
    rdcu_hcc[0].id.Device = 0x5678;
    /* a stopped controller has its handle: one started by mistake is then a
       failed check, not a fault of the model */
    rdcu_hcc[0].ctl = kept[0].ctl;
    rdcu_hcc_n = 1;
    logbuf[0] = 0;
    (void)rdcu_hcc_start_pending();
    check(rdcu_hcc[0].state == HCC_STOPPED && strstr(logbuf, "no longer there") != NULL,
          "a plugged controller that is gone is not started", 0);
    rdcu_hcc[0].hp = 0;
    rdcu_hcc[0].restart_owed = 1;
    rdcu_hcc_handover = 1;
    logbuf[0] = 0;
    (void)rdcu_hcc_start_pending();
    check(rdcu_hcc[0].state == HCC_STOPPED && strstr(logbuf, "no longer there") != NULL,
          "after Windows a controller of the scan that is gone is not started either", 0);
    rdcu_hcc_handover = 0;
    memcpy(rdcu_hcc, kept, sizeof(kept));
    rdcu_hcc_n = n;
}

static void handover_trace(void)
{
    static RDHO_BLOCK offer;
    static const RDHO_PCI pci = {
        0x12AB, 3, RDHO_CANDIDATE, 0xABCD, 0x1234, 0x0C, 3, 0x30, 0x9A,
        {0x12345004UL, 1, 0x789ABCDEUL, 0, 0xC001, 0xFFFFFFFFUL}, 0x4321, 0xDCBA
    };
    offer.header.pci_count = 1;
    offer.header.unit_count = 2;
    offer.header.bios_count = 3;
    offer.header.pci_mechanism = 1;
    offer.header.last_bus = 0x12;
    ho_tables.pci[0] = pci;
    ho_tables.settings.opts = 0x12345678UL;
    ho_tables.settings.opts2 = 0x87654321UL;
    ho_tables.settings.ownership = RDHO_SW_WIN | RDHO_SW_MULTITT;
    ho_tables.settings.pointer_speed = 150;
    ho_tables.settings.log_level = 2;
    ho_tables.settings.slot_request = 0x84;
    ho_tables.settings.version = 3;
    ho_tables.settings.count = 2;
    ho_tables.settings.entries[0].id = 7;
    ho_tables.settings.entries[0].value = 0x1234;
    ho_tables.settings.entries[0].state = RDHO_SETTING_EXCLUDED;
    ho_tables.settings.entries[1].id = 0xABCD;
    ho_tables.settings.entries[1].value = 0xFEDCBA98UL;
    ho_tables.settings.entries[1].state = RDHO_SETTING_UNKNOWN;
    logbuf[0] = 0;
    handover_log(&offer);
    check(strcmp(logbuf,
                 "HO19 COUNTS 01 02 03 01 12\n"
                 "HO19 PCI 12AB 03 03 ABCD 1234 0C03309A "
                 "12345004 00000001 789ABCDE 00000000 0000C001 FFFFFFFF 4321 DCBA\n"
                 "HO19 SETTINGS 12345678 87654321 00000009 0096 02 84 0003 0002\n"
                 "HO19 SET 00000007 00001234 00000002\n"
                 "HO19 SET 0000ABCD FEDCBA98 00000001\n") == 0,
          "classified hand-over trace preserves field order and width", 0);
}

/* What the shell prints at 1606h, asked for as it asks. */
static const char *said_after(u32 off)
{
    static char line[256];
    u32 i, c;

    c = rdcu_ho_notice(off);
    if (c == RDCU_TR_HO_WAIT) return "wait";
    for (i = 0; c && i < sizeof(line) - 1; i++) {
        c = rdcu_ho_notice(off | (i + 1) << 8);
        if (c == 0) break;
        line[i] = (char)c;
    }
    line[i] = 0;
    return line;
}

/* rdcubm.c's: the storage core's losses into the marks, before they are offered */
static int losses_taken;
void rdcu_stor_losses(void) { losses_taken++; }

/* design record 0002, section 4.55: what a disk may lack, across a hand-over */
static void handover_lost(void)
{
    static RDHO_TABLES kept;
    static RDHO_BLOCK offer;
    RDHO_LOST *lost = &ho_tables.lost;
    RDHO_LOST as_offered;

    kept = ho_tables;
    memset(&ho_tables, 0, sizeof(ho_tables));
    blk_lost_reset(0);
    blk_lost_set(5, 0, 1000, 512);
    blk_lost_set(5, 0, 2000, 512);              /* two cards of one make */
    blk_lost_set(6, 1, (u64)0xFFFFFFFFUL + 1, 4096);
    losses_taken = 0;
    ho_lost();
    check(!lost->word && !lost->unnamed[0] && losses_taken == 1 && lost->marks[0].key == 5 && lost->marks[0].last == 999 &&
          lost->marks[1].last == 1999 && lost->marks[1].ssize == 512 && lost->marks[2].key2 == 1 &&
          lost->marks[2].last == 0xFFFFFFFFUL && !lost->marks[3].ssize,
          "4.55: the offer carries each mark with its disk's size", lost->marks[0].last);
    check(blk_lost_sync == ho_told, "4.55: the Windows driver's word is taken when the marks are next asked", 0);
    as_offered = *lost;
    ho_told();
    check(blk_lost_has(5, 0, 1000, 512), "4.55: without the Windows driver's word, the marks as they were", 0);

    /* the Windows driver: all taken, one card's told there, a loss of its own */
    lost_from_tables(&as_offered);
    check(blk_lost_has(6, 1, (u64)0xFFFFFFFFUL + 1, 4096) && blk_lost_has(5, 0, 2000, 512),
          "4.55: the other side has every mark", 0);
    (void)blk_lost_take(5, 0, 1000, 512);
    blk_lost_set(9, 0, 3000, 512);
    lost_to_tables(lost);
    lost->word = RDHO_LOST_KNOWN;
    /* DOS, whose own table still holds what was told there */
    blk_lost_sync = 0;
    lost_from_tables(&as_offered);
    blk_lost_sync = ho_told;
    check(!blk_lost_has(5, 0, 1000, 512), "4.55: told in Windows: it does not come back", 0);
    check(blk_lost_has(5, 0, 2000, 512), "4.55: the same make's other size keeps its mark", 0);
    check(blk_lost_has(9, 0, 3000, 512), "4.55: lost in Windows: DOS tells it", 0);
    check(!lost->word, "4.55: the word is taken once", lost->word);
    (void)blk_lost_take(9, 0, 3000, 512);
    ho_told();
    check(!blk_lost_has(9, 0, 3000, 512), "4.55: and not again", 0);

    /* more losses than places: their bits go over and come back */
    blk_lost_reset(0x830201);
    ho_lost();
    check(lost->unnamed[0] == 1 && lost->unnamed[1] == 2 && lost->unnamed[2] == 0x83, "4.55: the bits of the losses past the table go over", lost->unnamed[0]);
    lost->word = RDHO_LOST_KNOWN;
    lost->unnamed[0] = lost->unnamed[1] = 0;    /* told there */
    ho_told();
    check(blk_lost_unnamed() == 0x830000, "4.55: told there: forgotten, the rest kept", 0);
    lost->unnamed[0] = 4;
    lost->word = RDHO_LOST_KNOWN;
    (void)snapshot_offer(&offer);
    check(blk_lost_unnamed() == 0x830004, "4.55: a word not yet taken, before the next offer writes the tables", 0);
    blk_lost_sync = 0;
    blk_lost_reset(0);
    ho_tables = kept;
}

static void handover_notice(RDHO_BLOCK *offer)
{
    static const char served[] =
        "USB was not available while Windows 3.0 ran in 386 enhanced mode. USB is served\r\n"
        "again now. Under Windows 3.0, USB devices work in standard mode (WIN /S).\r\n";
    u8 target = offer->header.target, switches = offer->header.switches;

    offer->header.generation = 9;
    offer->header.switches &= ~RDHO_SW_WIN;
    handover_lost();
    (void)said_after(0);
    check(!strcmp(said_after(0), ""), "nothing is said without an offer", 0);
    check(!strcmp(said_after(1), "RDCUDOS: USB is off until the PC is restarted.\r\n"),
          "USB that stays off is said, with an offer or without one", 0);

    offer->header.target = RDHO_WIN31;
    offer->result.phase = RDHO_DECLINED;                /* the VxD ran */
    blk_lost_set(5, 0, 1000, 512);
    (void)classify_offer(offer);
    check(ho_tables.lost.marks[0].key == 5 && ho_tables.lost.marks[0].ssize == 512,
          "4.55: the offer is finished with the marks in its tables", ho_tables.lost.marks[0].key);
    blk_lost_reset(0);
    blk_lost_sync = 0;
    check(ho_tables.pci[0].disposition == RDHO_RELEASED, "the notice's fixture has a released controller", 0);
    rdcu_hcc[0].state = HCC_STARTED;
    check(!strcmp(said_after(0), ""), "nothing is said after Windows 3.1", 0);

    offer->header.target = RDHO_WIN30;
    rdcu_hcc[0].state = HCC_STOPPED;
    offer->result.phase = RDHO_DECLINED;                /* the VxD ran and declined */
    (void)classify_offer(offer);
    apm.stopped = apm.start_req = 1;
    check(!strcmp(said_after(0), "wait"), "Windows 3.0: DOS's start is waited for", 0);
    now_us += 4900000UL;
    apm.stopped = apm.start_req = 0;
    apm.starting = 1;
    check(!strcmp(said_after(0), "wait"), "and until it has ended", 0);
    apm.starting = 0;
    rdcu_hcc[0].state = HCC_STARTED;
    check(!strcmp(said_after(0), served), "Windows 3.0: said once DOS serves USB again", 0);
    check(!strcmp(said_after(0), ""), "and once for a session", 0);

    rdcu_hcc[0].state = HCC_STOPPED;
    (void)classify_offer(offer);
    apm.stopped = 1;
    check(!strcmp(said_after(0), "wait"), "a start that does not end is waited for", 0);
    now_us += 5000000UL;
    check(!strcmp(said_after(0), ""), "and no longer than the limit, with nothing said", 0);
    apm.stopped = 0;
    (void)classify_offer(offer);
    rdcu_hcc[0].state = HCC_FAILED;
    check(!strcmp(said_after(0), ""), "nothing is said where the controller did not start", 0);
    rdcu_hcc[0].state = HCC_REFUSED;
    (void)classify_offer(offer);
    check(!strcmp(said_after(0), ""), "nothing is said where DOS had no controller", 0);

    rdcu_hcc[0].state = HCC_STARTED;
    (void)classify_offer(offer);
    offer->result.terminal = RDHO_EXIT_SAFE;
    check(!strcmp(said_after(0), ""), "nothing is said after Windows 3.0 had USB", 0);
    offer->header.switches |= RDHO_SW_WIN;
    (void)classify_offer(offer);
    check(!strcmp(said_after(0), ""), "nor under /WIN", 0);
    offer->result.terminal = 0;

    (void)classify_offer(offer);
    check(!strcmp(said_after(0),
                  "USB was not available while Windows 3.0 ran in 386 enhanced mode. USB stays\r\n"
                  "off, as /WIN asks.\r\n"), "Windows 3.0 under /WIN: said without a start", 0);
    (void)classify_offer(offer);
    check(!strncmp(said_after(1), "RDCUDOS: USB is off", 19), "a stop that failed comes first", 0);

    /* The answer still pending: the VxD never ran (question of 3.0 and 3.1 alike). */
    offer->result.phase = RDHO_PENDING;
    (void)classify_offer(offer);
    check(!strcmp(said_after(0),
                  "RDCUDOS: Windows ended before its USB driver started. USB stays off, as /WIN\r\n"
                  "asks. If Windows reported too little memory, remove other device= lines from\r\n"
                  "the [386Enh] section of SYSTEM.INI, or start RDCUDOS with /NOVXD.\r\n"),
          "Windows ended before the driver, under /WIN", 0);
    offer->header.switches &= ~RDHO_SW_WIN;
    offer->header.target = RDHO_WIN31;
    rdcu_hcc[0].state = HCC_STOPPED;
    (void)classify_offer(offer);
    apm.stopped = apm.start_req = 1;
    check(!strcmp(said_after(0), "wait"), "Windows ended before the driver: DOS's start is waited for", 0);
    apm.stopped = apm.start_req = 0;
    rdcu_hcc[0].state = HCC_STARTED;
    check(!strcmp(said_after(0),
                  "RDCUDOS: Windows ended before its USB driver started. USB is served again now.\r\n"
                  "If Windows reported too little memory, remove other device= lines from the\r\n"
                  "[386Enh] section of SYSTEM.INI, or start RDCUDOS with /NOVXD.\r\n"),
          "Windows 3.1 ended before the driver: said once DOS serves USB again", 0);
    check(!strcmp(said_after(0), ""), "Windows ended before the driver: said once", 0);
    (void)classify_offer(offer);
    offer->result.phase = RDHO_EXIT;
    offer->result.terminal = RDHO_EXIT_SAFE;
    check(!strcmp(said_after(0), ""), "nothing of it after a session with USB", 0);
    offer->result.terminal = 0;
    offer->result.phase = RDHO_PENDING;
    offer->header.target = target;
    offer->header.switches = switches;
}

/* What Windows needs is weighed before anything is reserved. */
static void windows_memory(RDHO_BLOCK *offer)
{
    static const struct { u8 target, type, off; u32 extra; } cases[] = {
        { RDHO_WIN31, HCC_UHCI, 0, 0 }, { RDHO_WIN30, HCC_UHCI, 0, 0 },
        { RDHO_WIN31, HCC_XHCI, 0, RDHO_NEED_XHCI_KB }, { RDHO_WIN31, HCC_XHCI, 1, 0 }
    };
    RDHO_BLOCK saved = *offer;
    RDHO_TABLES tables = ho_tables;
    struct RdcuHost host = rdcu_hcc[0];
    u32 i, need;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        offer->header.target = cases[i].target;
        rdcu_hcc[0].type = cases[i].type;
        rdcu_hcc[0].off = cases[i].off;
        need = (cases[i].target == RDHO_WIN30 ? RDHO_NEED_WIN30_KB : RDHO_NEED_WIN31_KB) + RDHO_NEED_VXD_KB +
               RDHO_NEED_BUFFER_KB + RDHO_NEED_HEAP_KB + RDHO_NEED_DMA_KB + RDHO_NEED_MARGIN_KB + cases[i].extra;
        offer->tables_phys = need << 16 | RDHO_NEED_DMA_KB;
        check(memory_for_windows(offer) == RDCU_TR_HO_MEMORY_OK, "enough memory for Windows and its driver", i);
        offer->tables_phys = (need - 1) << 16 | RDHO_NEED_DMA_KB;
        check(memory_for_windows(offer) == RDCU_TR_IDLE, "too little memory for Windows and its driver", i);
        offer->tables_phys = 0xFFFFUL << 16 | (RDHO_NEED_DMA_KB - 1);
        check(memory_for_windows(offer) == RDCU_TR_IDLE, "no block for the offer's own memory", i);
        offer->tables_phys = 0;
        check(memory_for_windows(offer) == RDCU_TR_IDLE, "no free memory at all", i);
    }
    /* The PC the figure comes from: 8 MB left 1,612 KB free, and Windows 3.1 with the driver did
       not start; 10 MB leaves 3,660 KB, and it does, but no longer with an xHCI since the image
       holds the sound and camera parts; 12 MB leaves 2,048 KB more. */
    offer->header.target = RDHO_WIN31;
    rdcu_hcc[0].type = HCC_XHCI;
    rdcu_hcc[0].off = 0;
    offer->tables_phys = 3648UL << 16 | 3648;
    check(memory_for_windows(offer) == RDCU_TR_IDLE, "10 MB has not with an xHCI", 0);
    offer->tables_phys = 5696UL << 16 | 5696;
    check(memory_for_windows(offer) == RDCU_TR_HO_MEMORY_OK, "12 MB has room with an xHCI", 0);
    rdcu_hcc[0].type = HCC_UHCI;
    rdcu_hcc[0].off = 0;
    offer->header.target = RDHO_WIN31;
    offer->tables_phys = 3660UL << 16 | 3660;
    check(memory_for_windows(offer) == RDCU_TR_HO_MEMORY_OK, "10 MB has room for Windows 3.1 and its driver", 0);
    offer->tables_phys = 1612UL << 16 | 1612;
    check(memory_for_windows(offer) == RDCU_TR_IDLE, "8 MB has not", 0);
    check(rdcu_ho_memory(RDHO_LOW - 1) == RDCU_TR_IDLE && rdcu_ho_memory(RDHO_HIGH - RDHO_SIZE + 1) == RDCU_TR_IDLE,
          "the memory is not weighed for an offer outside conventional memory", 0);
    /* a dock's xHCI never costs the computer's own the hand-over (record 0034, section 4.5) */
    rdcu_hcc[0].type = HCC_XHCI;
    rdcu_hcc[0].off = 0;
    rdcu_hcc[0].hp = 1;
    need = RDHO_NEED_WIN31_KB + RDHO_NEED_VXD_KB + RDHO_NEED_BUFFER_KB + RDHO_NEED_HEAP_KB + RDHO_NEED_DMA_KB +
           RDHO_NEED_MARGIN_KB;
    offer->tables_phys = (need + RDHO_NEED_XHCI_KB) << 16 | RDHO_NEED_DMA_KB;
    check(memory_for_windows(offer) == RDCU_TR_HO_MEMORY_OK && !dock_short && ho_keeps(RDCU_TR_HO_SNAPSHOT),
          "room for the dock's xHCI: kept for Windows", 0);
    offer->tables_phys = (need + RDHO_NEED_XHCI_KB - 1) << 16 | RDHO_NEED_DMA_KB;
    check(memory_for_windows(offer) == RDCU_TR_HO_MEMORY_OK && dock_short && !ho_keeps(RDCU_TR_HO_SNAPSHOT),
          "no room for the dock's xHCI: handed over without the dock", 0);
    offer->tables_phys = (need - 1) << 16 | RDHO_NEED_DMA_KB;
    check(memory_for_windows(offer) == RDCU_TR_IDLE && !dock_short, "no room even without the dock", 0);
    offer->dma_bytes = RDHO_DMA_BYTES;
    offer->tables_phys = (need + RDHO_NEED_XHCI_KB + 1024) << 16 | (RDHO_NEED_DMA_KB + 1024);
    check(memory_for_windows(offer) == RDCU_TR_HO_MEMORY_OK && offer->dma_bytes == RDHO_DMA_DOCK_BYTES,
          "room for it: the dock's block is 2 MB", offer->dma_bytes);
    offer->dma_bytes = RDHO_DMA_BYTES;
    offer->tables_phys = (need + RDHO_NEED_XHCI_KB + 1023) << 16 | (RDHO_NEED_DMA_KB + 1024);
    check(memory_for_windows(offer) == RDCU_TR_HO_MEMORY_OK && offer->dma_bytes == RDHO_DMA_BYTES && !dock_short,
          "one KB short of it: 1 MB, the dock still offered", 0);
    offer->tables_phys = (need + RDHO_NEED_XHCI_KB + 1024) << 16 | (RDHO_NEED_DMA_KB + 1023);
    check(memory_for_windows(offer) == RDCU_TR_HO_MEMORY_OK && offer->dma_bytes == RDHO_DMA_BYTES,
          "no block large enough for 2 MB: 1 MB", 0);
    rdcu_hcc[0].hp = 0;
    offer->tables_phys = 0xFFFFUL << 16 | 0xFFFF;
    check(memory_for_windows(offer) == RDCU_TR_HO_MEMORY_OK && offer->dma_bytes == RDHO_DMA_BYTES,
          "without a hot plug controller the block stays 1 MB", 0);
    offer->tables_phys = 0;                     /* the words below follow a decline for memory */
    (void)memory_for_windows(offer);
    rdcu_hcc[0].hp = 0;

    cfg_n = 7;
    offer->header.switches = 0;
    rdcu_hcc[0].state = HCC_STOPPED;
    (void)decline_offer(offer);
    rdcu_hcc[0].state = HCC_STARTED;
    check(!strcmp(said_after(0), "USB was not available in Windows: too little extended memory was free. USB is\r\n"
                                 "served again now.\r\n"), "too little memory: said after Windows 3.1", 0);
    check(!strcmp(said_after(0), ""), "too little memory: said once", 0);
    (void)memory_for_windows(offer);
    offer->header.switches = RDHO_SW_WIN;
    (void)decline_offer(offer);
    check(!strcmp(said_after(0), "USB was not available in Windows: too little extended memory was free. USB\r\n"
                                 "stays off, as /WIN asks.\r\n"), "too little memory: said under /WIN", 0);
    offer->header.switches = 0;
    rdcu_hcc[0].state = HCC_STOPPED;
    (void)memory_for_windows(offer);
    (void)decline_offer(offer);
    offer->header.generation = 9;
    offer->result.phase = RDHO_DECLINED;
    (void)classify_offer(offer);
    rdcu_hcc[0].state = HCC_STARTED;
    check(!strcmp(said_after(0), ""), "a later start with an offer says nothing of memory", 0);
    /* WIN twice in a batch file: no idle point between, so the first words still wait. */
    offer->header.switches = 0;
    rdcu_hcc[0].state = HCC_STOPPED;
    (void)memory_for_windows(offer);
    (void)decline_offer(offer);
    rdcu_hcc[0].state = HCC_STARTED;
    check(rdcu_ho_notice(0) == 1, "too little memory: words to say", 0);
    offer->header.generation = 10;
    offer->result.phase = RDHO_DECLINED;
    (void)classify_offer(offer);
    rdcu_hcc[0].state = HCC_STARTED;
    check(!strcmp(said_after(0), "USB was not available in Windows: too little extended memory was free. USB is\r\n"
                                 "served again now.\r\n"), "words not yet written are kept over a later session", 0);
    check(!strcmp(said_after(0), ""), "kept words are said once", 0);
    cfg_n = 0;
    rdcu_hcc[0] = host;
    ho_tables = tables;
    *offer = saved;
}

/* No memory to offer: nothing was captured, and the notice is kept all the same. */
static void declined_notice(RDHO_BLOCK *offer)
{
    static const struct { u8 target, switches, state; const char *said; } cases[] = {
        { RDHO_WIN30, 0, HCC_STARTED, "USB was not available while Windows 3.0 ran in 386 enhanced mode. USB is served" },
        { RDHO_WIN30, 0, HCC_FAILED, "" },
        { RDHO_WIN30, RDHO_SW_WIN, HCC_STOPPED, "USB was not available while Windows 3.0 ran in 386 enhanced mode. USB stays" },
        { RDHO_WIN31, 0, HCC_STARTED, "" }
    };
    RDHO_BLOCK saved = *offer;
    RDHO_TABLES tables = ho_tables;
    u32 i, state = rdcu_hcc[0].state;
    const char *said;

    cfg_n = 7;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        memset(&ho_tables, 0, sizeof(ho_tables));
        offer->header.target = cases[i].target;
        offer->header.switches = cases[i].switches;
        offer->header.pci_count = 0;
        offer->header.generation = 0;
        offer->result.terminal = RDHO_EXIT_SAFE;        /* a session of Windows 3.1x before */
        offer->result.phase = RDHO_PENDING;             /* no offer: not "ended before the driver" */
        rdcu_hcc[0].state = HCC_STOPPED;
        (void)decline_offer(offer);
        check(!offer->header.generation && !ho_tables.signature, "a start without an offer finishes no tables", i);
        rdcu_hcc[0].state = cases[i].state;
        said = said_after(0);
        check(cases[i].said[0] ? !strncmp(said, cases[i].said, strlen(cases[i].said)) : !said[0],
              "no memory for Windows: what DOS says after it", i);
    }
    cfg_n = 0;
    rdcu_hcc[0].state = state;
    ho_tables = tables;
    *offer = saved;
}

static void handover_dispositions(void)
{
    static RDHO_BLOCK offer;
    u32 phys, classified;
    unsigned i;

    cfg_n = creates = works_in_stop = rdcu_hcc_fenced = 0;
    trace[0] = 0;
    rdcu_opts = OPT_NOOHCI;
    memset(rdcu_hcc, 0, sizeof(rdcu_hcc));
    memset(&rdcu_hide, 0, sizeof(rdcu_hide));
    pci_last = 0;
    cfg_add(0x08, 0x11118086UL, 0, 0, 0, 0xC041);
    cfg_add(0x10, 0x22228086UL, 0, 0, 0, 0xC061);
    cfg_add(0x18, 0x33338086UL, 0, 0, 0, 0xC081);
    cfg_add(0x20, 0x44448086UL, 0x20, 0xFEB00000UL, 0, 0);
    cfg_add(0x28, 0x55558086UL, 0x30, 0xFEB10004UL, 1, 0);
    cfg_add(0x30, 0x66668086UL, 0x10, 0xFEB20000UL, 0, 0);
    cfg_add(0x38, 0x77778086UL, 0, 0, 0, 0xC0A1);
    hide_add(0x08, 0, RDCU_HW_TAKEN);
    hide_add(0x10, 0, RDCU_HW_TAKEN);
    hide_add(0x18, 0, RDCU_HW_NOHC);
    hide_add(0x38, 0, RDCU_HW_LOADER);
    rdcu_hide.hidden = 1;
    for (i = 0; i < 2; i++) {
        start_answer[i] = RDCU_OK;
        stop_answer[i] = RDCU_TRUE;
    }
    check(rdcu_hcc_found() == 2 && rdcu_hcc_start_all() == 2,
          "hand-over model starts both served functions", 0);
    check(snapshot_pci(&offer) && offer.header.pci_count == 7,
          "hand-over captures before the injected halt failure", 0);
    stop_answer[1] = RDCU_FALSE;
    check(rdcu_hcc_stop_all(0, 0) == 1 && rdcu_hcc[1].state == HCC_STOPPED &&
          rdcu_hcc[1].dma_kept, "hand-over model injects a failed halt", 0);

    check(handover_disposition(&ho_tables.pci[0], 0) == RDHO_LEFT_OFF,
          "hand-over leaves a stop without a firmware outcome off", 0);
    rdcu_hcc_bios_all();
    hcc_take(&rdcu_hcc[rdcu_hcc_n++], 0x20, HCC_EHCI);
    cfg_n = 0;  /* The classifier must use the snapshot, even with no live PCI rows. */
    check(handover_disposition(&ho_tables.pci[0], 0) == RDHO_RELEASED,
          "hand-over releases a cleanly stopped function", 0);
    check(handover_disposition(&ho_tables.pci[1], 0) == RDHO_LEFT_OFF,
          "hand-over leaves a failed halt with retained DMA off", 0);
    check(handover_disposition(&ho_tables.pci[2], RDHO_SW_WIN) == RDHO_EXCLUDED,
          "hand-over excludes a function left by /NOHC under /WIN", 0);
    check(handover_disposition(&ho_tables.pci[3], RDHO_SW_WIN) == RDHO_CANDIDATE &&
          handover_disposition(&ho_tables.pci[3], 0) == RDHO_EXCLUDED,
          "hand-over admits an unstarted function only under /WIN", 0);
    check(handover_disposition(&ho_tables.pci[4], RDHO_SW_WIN) == RDHO_EXCLUDED,
          "hand-over excludes a BAR above 4 GB under /WIN", 0);
    check(handover_disposition(&ho_tables.pci[5], RDHO_SW_WIN) == RDHO_EXCLUDED,
          "hand-over excludes a switched-off type under /WIN", 0);
    check(handover_disposition(&ho_tables.pci[6], RDHO_SW_WIN) == RDHO_LEFT_OFF,
          "hand-over leaves a controller with an unproven loader halt off under /WIN", 0);
    rdcu_opts |= OPT_NOUHCI;
    check(handover_disposition(&ho_tables.pci[6], RDHO_SW_WIN) == RDHO_EXCLUDED,
          "hand-over excludes an unproven loader halt of a switched-off type", 0);
    rdcu_opts &= ~OPT_NOUHCI;
    handover_irq(&ho_tables.pci[0]);
    rdcu_ho_irq_line = fake_irq_line;

    /* The rows Windows may start are named in the resident header, and the tables are
       finished under the shell's generation. */
    memset(&ho_tables.settings, 0, sizeof(ho_tables.settings));
    ho_tables.settings.ownership = RDHO_SW_WIN;
    ho_tables.signature = ho_tables.generation = 0;
    offer.eligible = 0xFFFF;
    offer.tables_phys = offer.tables_bytes = 0;
    offer.header.generation = ho_tables.reserved = 0;
    check(classify_offer(&offer) == RDCU_TR_IDLE && !ho_tables.signature && !offer.tables_phys,
          "hand-over finishes no tables without a generation", 0);
    offer.header.generation = 9;
    ho_tables.settings.ownership = RDHO_SW_WIN | RDHO_SW_IRQ;
    offer.header.target = RDHO_WIN30;
    check(classify_offer(&offer) == RDCU_TR_HO_CLASSIFIED && !ho_tables.pci[3].irq_owner && !ho_tables.pci[3].irq_line,
          "hand-over names no line for Windows 3.0", 0);
    offer.header.target = RDHO_WIN31;
    check(classify_offer(&offer) == RDCU_TR_HO_CLASSIFIED && ho_tables.pci[3].bdf == 0x20 &&
          ho_tables.pci[3].irq_owner == RDHO_IRQ_EXCLUSIVE && ho_tables.pci[3].irq_line == 11 &&
          !ho_tables.pci[0].irq_owner,
          "hand-over names a line for Windows 3.1", 0);
    ho_tables.settings.ownership = RDHO_SW_WIN;
    rdcu_ho_irq_line = NULL;
    offer.header.target = 0;
    phys = pool_phys0;
    pool_phys0 = pool_lin0 + 0x5000UL;
    classified = classify_offer(&offer);
    check(classified == RDCU_TR_HO_CLASSIFIED &&
          offer.eligible == ((1U << 0) | (1U << 3)),
          "hand-over names the released and the candidate rows", offer.eligible);
    check(ho_tables.pci[0].disposition == RDHO_RELEASED && ho_tables.pci[1].disposition == RDHO_LEFT_OFF &&
          ho_tables.pci[3].disposition == RDHO_CANDIDATE && ho_tables.pci[5].disposition == RDHO_EXCLUDED &&
          !ho_tables.pci[0].irq_owner,
          "hand-over stores each row's outcome", 0);
    check(ho_tables.signature == RDHO_TABLES_SIGNATURE && ho_tables.size == sizeof(ho_tables) &&
          ho_tables.version == RDHO_VERSION && ho_tables.generation == 9 && !ho_tables.reserved,
          "hand-over stamps the tables with the offer's generation", 0);
    check(offer.tables_phys == (u32)(unsigned long)&ho_tables + 0x5000UL && offer.tables_bytes == sizeof(ho_tables),
          "hand-over gives the tables' physical address and size", 0);
    pool_phys0 = phys;
    check(ho_tables.nvme[0].bdf == RDHO_NVME_NONE && ho_tables.nvme[1].bdf == RDHO_NVME_NONE,
          "no NVMe row where no controller was stopped for Windows", 0);
    nv_offer_on[1] = 1;
    check(classify_offer(&offer) == RDCU_TR_HO_CLASSIFIED && ho_tables.nvme[0].bdf == RDHO_NVME_NONE &&
          ho_tables.nvme[1].bdf == 0x501 && ho_tables.nvme[1].vendor == 0x144D && ho_tables.nvme[1].device == 0xA808 &&
          !ho_tables.nvme[1].flags && ho_tables.nvme[1].class_rev == 0x01080200UL &&
          ho_tables.nvme[1].bar0 == 0xFE800000UL && ho_tables.nvme[1].barlen == 0x4000UL &&
          ho_tables.nvme[1].generation == 9 && ho_tables.nvme[1].pages_pa == 0x200000UL &&
          ho_tables.nvme[1].bounce_pa == 0x210000UL,
          "hand-over gives a stopped NVMe controller its row", 0);
    nv_offer_on[1] = 0;
    check(classify_offer(&offer) == RDCU_TR_HO_CLASSIFIED && ho_tables.nvme[1].bdf == RDHO_NVME_NONE,
          "a row of an earlier session is not offered again", 0);

    rdcu_hcc_fenced = 1;
    check(handover_disposition(&ho_tables.pci[0], 0) == RDHO_LEFT_OFF,
          "hand-over leaves a globally fenced function off", 0);
    rdcu_hcc_fenced = 0;
    rdcu_hcc[0].bios_outcome = RDCU_BIOS_NO_ANSWER;
    check(handover_disposition(&ho_tables.pci[0], 0) == RDHO_LEFT_OFF,
          "hand-over leaves an unsuccessful firmware return off", 0);
    rdcu_hcc[0].bios_outcome = RDCU_BIOS_NOT_ACQUIRED;
    check(handover_disposition(&ho_tables.pci[0], 0) == RDHO_RELEASED,
          "hand-over releases a stopped function with no firmware obligation", 0);
    rdcu_hcc[0].state = HCC_FAILED;
    check(handover_disposition(&ho_tables.pci[0], RDHO_SW_WIN) == RDHO_LEFT_OFF,
          "hand-over leaves a failed start off under /WIN", 0);
    rdcu_hcc[0].state = HCC_STOPPED;
    handover_notice(&offer);
    declined_notice(&offer);
    windows_memory(&offer);
    rdcu_hcc[0].state = HCC_FAILED;      /* as it was for what follows */
}

static void win_discovery(void)
{
    struct rdcu_params p;
    struct rdcu_usb_info info;
    static RDHO_BLOCK offer;
    static const u32 actions[] = { RDCU_TA_HOOK, RDCU_TA_STOP, RDCU_TA_START,
                                   RDCU_TA_HOOK, RDCU_TA_STOPRS };
    u32 i, init_reads;

    cfg_n = cfg_reads = cfg_writes = mmio_maps = creates = 0;
    cs_hinit = cs_htimer = win_slots = 0;
    booted = refused = usb_inited = usb_none = rdcu_hcc_fenced = 0;
    tb_shut_answer = 1;                  /* the shutdown path must not ask it */
    memset(&w, 0, sizeof(w));
    memset(&apm, 0, sizeof(apm));
    memset(rdcu_hcc, 0, sizeof(rdcu_hcc));
    memset(rdcu_hcc_devs, 0, sizeof(rdcu_hcc_devs));
    memset(&p, 0, sizeof(p));
    p.own = RDCU_SW_WIN;
    p.mspeed = 75;
    rdcu_mspeed = 0;
    p.opts = rdcu_opts = OPT_NOOHCI;
    p.pci_mech = 1;
    p.pool_lin = (u32)(unsigned long)pool;
    p.pool_size = 64 * 4096;
    cfg_add(0x08, 0x11118086UL, 0, 0, 0, 0xC041);
    cfg_add(0x10, 0x22228086UL, 0x10, 0xFEB10000UL, 0, 0);
    cfg_add(0x18, 0x33338086UL, 0x20, 0xFEB20004UL, 1, 0);
    cfg_add(0x20, 0x44448086UL, 0x30, 0xFEB30000UL, 0, 0);
    check(rdcu_usb_init(&p) == 0 && rdcu_hide.n == 4 && cfg_reads && !cfg_writes,
          "/WIN INIT discovers by PCI reads", cfg_reads);
    init_reads = cfg_reads;
    check(!cs_hinit && !win_slots && w.state == W_NEW, "/WIN INIT skips HID and the worker", cs_hinit);

    check(rdcu_usb_timer(RDCU_TA_BOOT) == RDCU_TR_BOOTED && win_slots == 1 && win_slot_reads > init_reads,
          "/WIN reads controller windows before reserving slots", win_slots);
    check(!cfg_writes && !mmio_maps && !creates, "/WIN boot makes no controller writes or mappings", cfg_writes);
    rdcu_usb_info(&info);
    check(info.found == 3 && !info.served && !info.devices, "/WIN discovers without serving devices", info.found);

    cfg_add(0x28, 0x55558086UL, 0x30, 0xFEB40000UL, 0, 0);
    cb = NULL;
    offer.header.switches = RDHO_SW_WIN;
    ho_tables.signature = RDHO_TABLES_SIGNATURE;
    check(snapshot_offer(&offer) == RDCU_TR_HO_SNAPSHOT && offer.header.pci_count == 5,
          "/WIN captures the PCI inventory for 1605h", offer.header.pci_count);
    check(!ho_tables.signature, "a new snapshot withdraws the finished tables", ho_tables.signature);
    check(ho_tables.settings.count == RDCU_SET_COUNT &&
          ho_tables.settings.version == RDCU_SET_TABLE_VERSION,
          "/WIN carries the full settings table", ho_tables.settings.count);
    check(ho_tables.settings.pointer_speed == 2 * p.mspeed,
          "/WIN hand-over carries the configured pointer speed", ho_tables.settings.pointer_speed);
    check(handover_disposition(&ho_tables.pci[0], RDHO_SW_WIN) == RDHO_CANDIDATE &&
          handover_disposition(&ho_tables.pci[1], RDHO_SW_WIN) == RDHO_EXCLUDED &&
          handover_disposition(&ho_tables.pci[2], RDHO_SW_WIN) == RDHO_EXCLUDED &&
          handover_disposition(&ho_tables.pci[3], RDHO_SW_WIN) == RDHO_CANDIDATE &&
          handover_disposition(&ho_tables.pci[4], RDHO_SW_WIN) == RDHO_EXCLUDED,
          "/WIN candidates require an eligible INIT record", 0);
    for (i = 0; i < ARRAY_SIZE(actions); i++)
        check(rdcu_usb_timer(actions[i]) == RDCU_TR_IDLE && !cfg_writes && !mmio_maps &&
              !creates && !cs_htimer && w.state == W_NEW,
              "/WIN timer, stop and return leave the worker and controllers alone", actions[i]);
#if RDCU_API_V09
    check(rdcu_usb_timer(RDCU_TA_API_STOP) == RDCU_TR_IDLE &&
          rdcu_usb_timer(RDCU_TA_API_BOUNDED) == RDCU_TR_IDLE,
          "/WIN cannot enter the generic DOS timer branches", 0);
#endif
    check(rdcu_usb_shutdown() == 0 && !cfg_writes && !mmio_maps && !creates,
          "/WIN shutdown bypasses hardware teardown", cfg_writes);
}

static void stop_mask_proof(void)
{
    static struct rdcu_shell shell;
    static struct rdcu_irq_block block;
    struct RdcuHost *h = &rdcu_hcc[0];
    u32 scenario;
    for (scenario = 0; scenario < 15; scenario++) {
        refuse_legsup = 0;
        memset(h, 0, sizeof(*h));
        memset(&rdcu_irq, 0, sizeof(rdcu_irq));
        memset(&apm, 0, sizeof(apm));
        rdcu_mode = RDCU_MODE_DOS;
        uprm.shell_lin = (u32)&shell;
        rdcu_hcc_fenced = 0;
        rdcu_hcc_n = 1;
        h->type = HCC_UHCI;
        h->line = 11;
        h->bdf = 0x28;
        h->ctl = (RDCU_CTL *)&fctls[0];
        h->state = HCC_STARTED;
        h->live = 1;
        host_of[0] = h;
        delivery_answer[0] = RDCU_OK;
        none_failures[0] = scenario == 0 ? 1 : 4;
        memset(&block, 0, sizeof(block));
        rdcu_irq.b = &block;
        rdcu_irq.on = 1;
        rdcu_irq.nadm = 1;
        rdcu_irq.adm[0] = h->bdf;
        block.line[11].state = RDCU_IS_LIVE;
        block.line[11].vec = 1;
        block.admitted_slots[11] = 1;
        h->irq_mode = RDCU_IRQ_LINE;
        h->irq_want = 1;
        if (scenario == 2) {
            cfg_n = 0;
            cfg_add(h->bdf, 0x12348086UL, 0, 0, 0, 0x101);
            cfg[0][0xC1] = 0x20;
            block.shared = 1u << 11;
            block.bdf[0] = (u16)h->bdf;
            refuse_legsup = 1;
        }
        stop_answer[0] = RDCU_TRUE;
        usb_inited = 1;
        refused = 0;
        uprm.own = 0;
        w.state = W_IDLE;
        booted = 1;
        usb_none = 0;
        works_in_stop = 0;
        never_idle = 0;
        trace[0] = logbuf[0] = 0;
        if (scenario >= 3) {
            none_failures[0] = scenario == 3 ? 3 : scenario >= 6 ? 8 : 0;
            start_answer[0] = RDCU_OK;
            h->work_last = RDCU_WORK_PARKED;
            if (scenario == 13) {
                apm_stop();
                check(apm.mask_back && rdcu_hcc_mask_pending(), "normal stop leaves mask proof pending", 0);
                trace[0] = 0;
                check(apm_call(RDCU_TA_STOPRS | RDCU_TA_NEWSTOP) == 0 && apm.stop_req,
                      "restart takes over the pending stop", 0);
                apm_stop();
                check(!strcmp(trace, "N0 ") && h->contained &&
                      apm_call(RDCU_TA_STOPRS) == RDCU_TR_STOPPED,
                      "restart answers after one retry of an already stopped controller", 0);
            } else if (scenario == 14) {
                h->work_last = RDCU_WORK_IDLE;
                h->mask_owed = 1;
                h->line = 0xFF;
                h->irq_mode = RDCU_IRQ_NONE;
                h->irq_want = rdcu_irq.on = 0;
                h->mask_retry_at = rdcu_ms();
                now_us += 1999000;
                irq_pass();
                check(!trace[0] && !h->contained, "unrouted live debt waits within its window", 0);
                now_us += 1000;
                irq_pass();
                check(!strcmp(trace, "N0 ") && h->contained && !h->live && !rdcu_hcc_mask_pending(),
                      "unrouted live debt gets one final retry and containment", 0);
            } else if (scenario == 9) {
                u32 t0 = rdcu_ms();
                check(apm_call(RDCU_TA_STOPRS | RDCU_TA_NEWSTOP) == 0 && apm.stop_req,
                      "restart queues the stop before answering", 0);
                apm_stop();
                check(rdcu_ms() - t0 < MASK_RETRY_MS && !apm.mask_back &&
                      h->state == HCC_MASK_OWED && h->contained && strstr(trace, "P0 N0 N0 ") &&
                      none_failures[0] == 6 && apm_call(RDCU_TA_STOPRS) == RDCU_TR_STOPPED &&
                      apm_call(RDCU_TA_STOPRS) == RDCU_TR_STOPPED,
                      "restart contains after the first failed retry and answers repeated polls", h->state);
            } else if (scenario == 10 || scenario == 11) {
                h->work_last = RDCU_WORK_IDLE;
                block.line[11].state = RDCU_IS_HOOKED;
                h->mask_owed = 1;
                none_failures[0] = scenario == 10 ? 1 : 0;
                irq_pass();
                check(block.line[11].state == RDCU_IS_OWED && !h->contained,
                      "exclusive mask debt opens a bounded service window", 0);
                shell.irq0 += 37;       /* the worker missed the deadline tick */
                trace[0] = 0;
                irq_pass();
                check(!strcmp(trace, "N0 ") &&
                      (scenario == 10 ? (h->contained && h->mask_owed && (slave_imr & 8)) :
                       (!h->contained && !h->mask_owed && block.line[11].state == RDCU_IS_HOOKED)),
                      "expiry makes one last attempt at mask proof or contains", scenario);
                if (scenario == 10) {
                    shell.irq0++;
                    trace[0] = 0;
                    irq_pass();
                    check(!trace[0], "the expired source gets no more background retries", 0);
                    none_failures[0] = 0;
                    apm_stop();
                    check(h->state == HCC_STOPPED && !h->mask_owed && !h->contained,
                          "a later stop retries the previously live source", h->state);
                }
            } else if (scenario == 12) {
                booted = 0;
                h->work_last = RDCU_WORK_IDLE;
                h->mask_owed = 1;
                h->mask_retry_last = rdcu_ms();
                none_failures[0] = 0;
                check(apm_call(RDCU_TA_STOPAPM | RDCU_TA_NEWSTOP) == 0 && apm.stop_req,
                      "boot stop waits for pending proof only", 0);
                now_us += 55000;
                check(apm_call(RDCU_TA_STOPAPM) == RDCU_TR_STOPPED && !apm.stop_req &&
                      !rdcu_hcc_fenced && !h->contained && !h->mask_owed && !strcmp(trace, "N0 "),
                      "boot stop retries NONE and clears its request once answered", 0);
                booted = 1;
            } else if (scenario == 3) {
                h->irq_mode = RDCU_IRQ_NONE;
                h->live = h->irq_want = rdcu_irq.on = 0;
                apm_stop();
                check(h->state == HCC_MASK_OWED && apm.mask_back,
                      "a poll-only controller still owes its source proof", h->state);
                check(strstr(logbuf, "its interrupt mask was not proven: controller kept\n") != NULL,
                      "poll-only mask failure says the controller is kept", 0);
                check(apm_call(RDCU_TA_STOP) == 0,
                      "a poll-only mask failure waits for the normal stop retry", h->state);
                apm_call(RDCU_TA_START);
                apm_start();
                check(h->restart_owed && h->state == HCC_MASK_OWED,
                      "resume records a start for a controller awaiting a mask", h->state);
                now_us += 55000;
                irq_pass();
                check(h->state == HCC_MASK_OWED, "a failed deferred retry keeps the stop pending", h->state);
                now_us += 55000;
                irq_pass();
                check(h->state == HCC_STARTED && !h->restart_owed && strstr(trace, "N0 X0 R0 S0 "),
                      "a poll-only retry releases the controller and runs its owed start", h->state);
            } else if (scenario == 4) {
                never_idle = 1;
                apm_stop();
                never_idle = 0;
                trace[0] = 0;
                isr_answer[0] = RDCU_TRUE;
                api_kept_once = 0;
                usb_none = 1;
                check(h->state == HCC_STUCK && h->contained && !h->live && h->mask_owed &&
                      rdcu_usb_timer(RDCU_TA_IRQ | (11u << 8)) == 0 &&
                      !api_kept_once && !trace[0] && apm_call(RDCU_TA_STOPRS) == RDCU_TR_STOPPED,
                      "a contained stuck controller stays out of the ISR and answers restart", h->state);
                usb_none = 0;
                isr_answer[0] = RDCU_FALSE;
            } else if (scenario == 6) {
                apm_stop();
                trace[0] = 0;
                none_failures[0] = 0;
                check(apm_call(RDCU_TA_STOP | RDCU_TA_NEWSTOP) == 0 && apm.stop_req,
                      "a second stop queues work while the source proof is owed", h->state);
                apm_stop();
                check(h->state == HCC_STOPPED && strstr(trace, "N0 X0 R0 ") == trace &&
                      apm_call(RDCU_TA_STOP) == RDCU_TR_STOPPED,
                      "the second stop retries the mask before answering", h->state);
            } else if (scenario == 7) {
                apm_stop();
                now_us += 2000000;
                trace[0] = logbuf[0] = 0;
                irq_pass();
                check(strstr(logbuf, "its interrupt mask is still not proven: contained at the host, no BIOS hand-back\n") != NULL,
                      "the first containment records the controller outcome", 0);
                logbuf[0] = 0;
                report_owed_masks();
                check(logbuf[0] == 0, "the contained controller is logged only once", 0);
                check(!strcmp(trace, "N0 ") && h->state == HCC_MASK_OWED &&
                      h->contained && h->mask_owed && !h->live && !rdcu_hcc_mask_pending() &&
                      (slave_imr & 8) && block.line[11].state == RDCU_IS_OWED,
                      "the retry at the window bound contains the owed source", h->state);
                check(!apm.mask_back && h->bios_outcome == RDCU_BIOS_REFUSED &&
                      !strstr(trace, "B0 ") && apm_call(RDCU_TA_STOPRS) == RDCU_TR_STOPPED,
                      "containment answers restart with BIOS hand-back refused", h->state);
                check(apm_call(RDCU_TA_STOPAPM | RDCU_TA_NEWSTOP) == RDCU_TR_STOPPED &&
                      apm_call(RDCU_TA_STOPAPM) == RDCU_TR_STOPPED && !apm.stop_req,
                      "first and later polls answer a contained stop without requeueing", h->state);
                none_failures[0] = 0;
                apm_stop();
                check(h->state == HCC_STOPPED && !h->contained && !h->mask_owed,
                      "a later successful NONE releases a contained controller", h->state);
            } else if (scenario == 8) {
                u32 t0 = rdcu_ms();
                h->type = HCC_EHCI;
                none_failures[0] = 0;
                slave_imr &= ~8u;
                iaa_wait = 1;
                iaa_deadline = t0 + 20;
                iaa_parked = iaa_wrong_delivery = 0;
                check(apm_call(RDCU_TA_STOP) == 0, "EHCI stop waits for the drain", 0);
                apm_stop();
                iaa_wait = 0;
                check(iaa_parked && !iaa_wrong_delivery && rdcu_ms() >= iaa_deadline,
                      "the live EHCI drain waits for its IAA deadline on a masked line", iaa_parked);
                check(rdcu_ms() - t0 < APM_STOP_MS && h->state == HCC_STOPPED &&
                      apm_call(RDCU_TA_STOP) == RDCU_TR_STOPPED,
                      "the EHCI stop answers within its bound without an IAA interrupt", rdcu_ms() - t0);
            } else {
                int off = rdcu_hcc_irq_off(0);
                check(off == CORE_E_BUSY && !trace[0],
                      "delivery refuses a parked work sequence", (u32)off);
                if (trace[0]) printf("  trace: %s\n", trace);
                apm_stop();
                check(strstr(trace, "W0 W0 W0 P0 N0 ") == trace,
                      "APM drains parked work before changing delivery", 0);
            }
            continue;
        }
        if (scenario == 0) {
            stop_one(h, 0, 0, 0);
            check(strstr(trace, "P0 N0 N0 X0 R0 ") && !h->mask_owed && h->state == HCC_STOPPED,
                  "stop retries a failed proof once before close", h->state);
        } else {
            if (scenario == 1) {
                works_in_stop = 2;     /* This case reaches mask proof on the first probe. */
                check(rdcu_usb_shutdown() == USB_ERR_DMAKEPT, "unload keeps the block with a mask owed", 0);
            } else
                apm_stop();
            check(strstr(trace, "P0 N0 N0 ") && !strstr(trace, "X0 ") && !strstr(trace, "R0 ") &&
                  !strstr(trace, "B0 ") && h->mask_owed && h->live && h->state == HCC_MASK_OWED,
                  "persistent failure keeps the handler and skips BIOS hand-back", h->state);
            check(strstr(logbuf, "its interrupt mask was not proven: handler kept\n") != NULL,
                  "line-mode mask failure says the handler is kept", scenario);
            check(rdcu_hcc_kept() == 1 && block.line[11].state == RDCU_IS_OWED &&
                  block.line[11].vec && !(block.stopped & (1u << 11)),
                  "the mask-owed controller retains its allocation and vector", scenario);
            if (scenario == 2) {
                check(apm_call(RDCU_TA_STOPAPM) == 0 && apm_call(RDCU_TA_STOP) == 0,
                      "a shared source owing proof vetoes APM and Windows stopped answers", 0);
                check(h->pci_mask_refused && (cfg[0][0xC1] & 0x20),
                      "APM reports a UHCI LEGSUP PCI mask write refusal", 0);
            }
            check(!strcmp(shell.mask_text, "RDCUDOS: interrupt mask unproven on 00:05.0 (IRQ 11):\r\n"
                                           "the line is kept closed and the BIOS hand-back is refused.\r\n"),
                  "the shell receives the full owed-mask line", scenario);
            check(strstr(logbuf, "dos: irq: controller 00:05.0 on IRQ 11: interrupt mask unproven, "
                                 "contained at the host, no BIOS hand-back\n") != NULL,
                  "the log receives the owed-mask line with LF only", scenario);
        }
    }
    /* A polled legacy start has no legal NONE retry after it fails. */
    memset(&apm, 0, sizeof(apm));
    rdcu_irq.on = 0;
    h->state = HCC_STOPPED;
    h->irq_want = h->live = h->mask_owed = 0;
    h->contained = h->contained_logged = 0;
    start_answer[0] = RDCU_E_FAILED;
    start_one(h);
    check(h->state == HCC_FAILED && h->start_residual && h->irq_mode == RDCU_IRQ_NONE,
          "an unadmitted failed start leaves a source residual", h->state);
    apm.stopped = 1;
    trace[0] = 0;
    check(!k4_mask_owed(0) && !rdcu_hcc_mask_pending() && !rdcu_hcc_kept() &&
          apm_call(RDCU_TA_STOPAPM) == RDCU_TR_STOPPED &&
          apm_call(RDCU_TA_STOP) == RDCU_TR_STOPPED && apm_call(RDCU_TA_STOPRS) == RDCU_TR_STOPPED,
          "a failed start residual allows APM, Windows and restart to proceed", 0);
    check(rdcu_hcc_bios_all() == 1 && h->bios_outcome == RDCU_BIOS_REFUSED && !trace[0],
          "failed start bars BIOS hand-back without another controller call", 0);
    rdcu_hcc_n = 3;
    h[1] = h[0];
    h[1].bdf = 0x130;
    h[1].line = 15;
    h[1].start_residual = 0;
    h[1].contained = h[1].mask_owed = 1;
    h[1].contained_logged = 0;
    h[2] = h[0];
    h[2].bdf = 0x138;
    h[2].start_residual = 0;
    h[2].live = 1;
    logbuf[0] = 0;
    report_owed_masks();
    check(!strcmp(shell.mask_text, "RDCUDOS: interrupt mask may be owed on 00:05.0\r\n"
                                   "after a failed start; the BIOS hand-back is refused.\r\n"
                                   "RDCUDOS: interrupt mask unproven on 01:06.0:\r\n"
                                   "the BIOS hand-back is refused.\r\n"),
          "the shell fits both diagnostics and omits a merely live controller", 0);
    check(!strcmp(logbuf, "dos: irq: controller 00:05.0: interrupt mask may be owed after a failed start, "
                          "no BIOS hand-back\n"
                          "dos: irq: controller 01:06.0: interrupt mask unproven, "
                          "contained at the host, no BIOS hand-back\n"),
          "the log identifies both controller outcomes and omits a merely live controller", 0);
    logbuf[0] = 0;
    report_owed_masks();
    check(!logbuf[0], "both the failed-start residual and containment are logged once", 0);
    booted = 0;
    apm.stop_req = 1;
    apm.t0 = rdcu_ms() - APM_STOP_MS;
    check(apm_call(RDCU_TA_STOPRS) == RDCU_TR_STOPPED && !apm.stop_req &&
          h[2].live && !h[2].contained && !rdcu_hcc_fenced,
          "the boot wait answers and clears the request without fencing a healthy controller", 0);
    rdcu_hcc_n = 1;
    booted = 1;

    refuse_legsup = 0;
    h->ctl = (RDCU_CTL *)&fctls[0];
    h->start_residual = 0;
    h->state = HCC_STARTED;
    h->type = HCC_XHCI;
    h->mask_owed = 0;
    h->live = 1;
    none_failures[0] = 1;              /* the halt must settle the owed live entry */
    stop_one(h, 0, 0, 0);
    check(h->state == HCC_STOPPED && !h->live, "stop closes the xHCI handler's entry", h->state);
    uprm.shell_lin = 0;
}

/* design record 0051, sections 5.1 and 6: the boot group kept through the stop of the
   others, and a function the Windows 9x boot VxD may still drive left off: stopped as gone,
   so that no register of it is touched, its memory kept, never started again */
static void boot_group(void)
{
    struct RdcuHost *h = &rdcu_hcc[0];
    u32 i, keep = 1;
    memset(rdcu_hcc_devs, 0, sizeof(rdcu_hcc_devs));
    rdcu_hcc_n = 3;
    for (i = 0; i < 3; i++) {
        memset(&h[i], 0, sizeof(h[i]));
        h[i].bdf = 0x28 + i * 8;
        h[i].type = HCC_XHCI;
        h[i].state = HCC_STARTED;
        h[i].ctl = (RDCU_CTL *)&fctls[i];
        host_of[i] = &h[i];
        stop_answer[i] = RDCU_TRUE;
        work_answer[i] = RDCU_WORK_IDLE;
        none_failures[i] = 0;
    }
    idle_on_cancel = 1;
    trace[0] = 0;
    rdcu_hcc_stop_but(&keep, 1);
    check(h[0].state == HCC_STOPPED && h[1].state == HCC_STARTED && h[1].cancel == RDCU_CANCEL_NONE &&
          h[2].state == HCC_STOPPED && !strstr(trace, "1 "), "the boot group's controller runs on, the others stopped", 0);
    if (strstr(trace, "1 ")) printf("  trace: %s\n", trace);
    trace[0] = 0;
    last_stop_gone = RDCU_FALSE;
    cfg[0][4] = 0x06;
    rdcu_hcc_abandon(1, "a test");
    check(last_stop_gone == RDCU_TRUE && h[1].off && h[1].dma_kept && h[1].state != HCC_STARTED &&
          strstr(trace, "P1 ") && !strstr(trace, "H1 ") && !strstr(trace, "N1 "),
          "a function left off: stopped as gone, no halt or delivery call, its memory kept", h[1].state);
    if (!strstr(trace, "P1 ")) printf("  trace: %s\n", trace);
    trace[0] = 0;
    start_one(&h[1]);
    check(h[1].state != HCC_STARTED && !strstr(trace, "S1 "), "a function left off is not started again", h[1].state);
    trace[0] = 0;
    rdcu_hcc_abandon(1, "a test");
    rdcu_hcc_abandon(0, "a test");
    rdcu_hcc_abandon(3, "a test");
    check(!trace[0] && !h[0].off, "only a controller that runs is left off so", 0);
    /* the take-back's first call: what Windows took is neither polled nor worked on until the
       worker has decided it, nor is the class side run; the others are */
    {
        static RDCU_MSBV_DOSCLAIM b;
        u32 state, id = usb_inited, none = usb_none, ref = refused, st = w.state, lp = last_poll_ms;
        for (state = RDCU_MSBV_DOS_OFFERED; state <= RDCU_MSBV_DOS_TAKEN; state++) {
            int taken = state == RDCU_MSBV_DOS_TAKEN;
            u32 ht = cs_htimer;
            for (i = 0; i < 3; i++) {
                memset(&h[i], 0, sizeof(h[i]));
                h[i].bdf = 0x28 + i * 8;
                h[i].type = HCC_XHCI;
                h[i].state = HCC_STARTED;
                h[i].ctl = (RDCU_CTL *)&fctls[i];
                h[i].wake = 1;
            }
            memset(&wb, 0, sizeof(wb));
            memset(&b, 0, sizeof(b));
            wb_table();
            wb.plan.nf = 1;
            wb.plan.f[0] = 1;
            b.Signature = RDCU_MSBV_DOSCLAIM_SIGNATURE;
            b.Version = RDCU_MSBV_VERSION3;
            b.Size = sizeof(b);
            b.Session = wb.session = 9;
            b.State = state;
            b.Generation = taken ? 77 : 0;
            b.FuncCount = 1;
            b.Funcs[0].Id.Device = (UCHAR)(h[1].bdf >> 3);
            wb.block_lin = (u32)&b;
            wb.offered = 1;
            usb_inited = 1;
            usb_none = refused = 0;
            w.state = W_DEAD;               /* the worker not come to it yet */
            last_poll_ms = rdcu_ms() - 1;
            trace[0] = 0;
            rdcu_usb_timer(RDCU_TA_WB_BACK | RDCU_TA_NEWSTOP | RDCU_TA_SLOWOK);    /* the shell's first call */
            check(h[1].windows == (u32)taken && !h[0].windows && !h[2].windows && wb.back_req,
                  "the take-back asked: what Windows took marked", state);
            check((strstr(trace, "D1 ") == NULL) == taken && strstr(trace, "D0 ") && strstr(trace, "D2 "),
                  "the take-back's first call polls nothing Windows took", state);
            check((cs_htimer == ht) == taken, "no class timer while it is not decided", state);
            trace[0] = 0;
            rdcu_hcc_pass();
            check((strstr(trace, "W1 ") == NULL) == taken && strstr(trace, "W0 "), "no work of it either", state);
            if (taken) {
                wbb_stop(1);
                check(!h[1].windows && h[1].state == HCC_STOPPED && !wb_undecided(), "decided: its stop made", 0);
            }
        }
        memset(&wb, 0, sizeof(wb));
        usb_inited = id;
        usb_none = none;
        refused = ref;
        w.state = st;
        last_poll_ms = lp;
    }
    memset(h, 0, sizeof(h[0]) * 3);
    rdcu_hcc_n = 1;
}

/* the worker while the group is offered: no controller's work is come to, so that none can
   sleep inside a controller when the VxD takes the group; INT 13h is served all the same */
static unsigned bq_yields;
static int bq_serve, bq_nv;
static u32 bq_watch;
static void boot_quiet_yield(void)
{
    if (w.state == W_DEAD) longjmp(sw_out, 1);
    if (!booted || w.state != W_IDLE) return;
    switch (bq_yields++) {
    case 0:                             /* the first pass past the boot wait: the offer stands */
        wb.quiet = 1;
        ct_i13.state = RDCU_RQ_NEW;     /* the shell's request, and its first timer call's part */
        rdcu_stor_take(RDCU_TA_I13);
        break;
    case 1:
        check(strstr(trace, "W0 ") == NULL && (u32)st_watch == bq_watch, "offered: no controller's work, no watch of the disks", 0);
        check(cs_serve > bq_serve && ct_i13.state == RDCU_RQ_DONE, "offered: an INT 13h request taken and done", ct_i13.state);
        check(nv_serves > bq_nv, "quiet, the block not filled: the NVMe disks taken out", (u32)nv_serves);
        wb.offered = 1;
        break;
    case 2:
        check(nv_serves == bq_nv, "the block filled: the NVMe side not come to", (u32)nv_serves);
        wb.offered = 0;
        wb.back_req = 1;                /* never taken: nothing offered in this table, all goes on */
        break;
    case 3:
        check(!wb.quiet && wb.back_done && strstr(trace, "W0 ") != NULL, "taken back: the controllers' work again", 0);
        longjmp(sw_out, 1);
    }
    trace[0] = 0;
    bq_serve = cs_serve;
    bq_nv = nv_serves;
    bq_watch = (u32)st_watch;
    rdcu_hcc[0].wake = 1;
    w.sweeps = 0;
}

/* the first call of the quiesce, by the timer entry with the bits the shell's stop loop
   sends first (rdcures.inc, apm_stop_body) */
static void boot_quiesce_first(void)
{
    u32 id = usb_inited, none = usb_none, wake = rdcu_work_wake, r;
    memset(&wb, 0, sizeof(wb));
    usb_inited = 1;
    usb_none = 0;
    wb.planned = 1;
    last_poll_ms = rdcu_ms();
    r = rdcu_usb_timer(RDCU_TA_WB_QUIESCE | RDCU_TA_NEWSTOP | RDCU_TA_SLOWOK);
    check(!(r & RDCU_TR_STOPPED) && wb.req, "the shell's first call asks the quiesce", r);
    memset(&wb, 0, sizeof(wb));
    usb_inited = id;
    usb_none = none;
    rdcu_work_wake = wake;
}

/* the quiesce's calls and the NVMe controllers (record 0052, section 13, point 4) */
static void boot_quiesce_nv(void)
{
    u32 id = usb_inited, none = usb_none, wake = rdcu_work_wake, r;
    int ups = nv_ups;
    memset(&wb, 0, sizeof(wb));
    usb_inited = 1;
    usb_none = 0;
    nv_downs = 0;
    r = wb_qcall(1);
    check(r == RDCU_TR_STOPPED && nv_downs == 0, "no group planned: no NVMe stop asked", r);
    wb.planned = 1;
    /* by the timer entry, with the bits the shell's stop loop sends first (rdcures.inc, apm_stop_body) */
    last_poll_ms = rdcu_ms();
    r = rdcu_usb_timer(RDCU_TA_WB_QUIESCE | RDCU_TA_NEWSTOP | RDCU_TA_SLOWOK);
    check(!(r & RDCU_TR_STOPPED) && wb.req, "the shell's first call asks the quiesce", r);
    check(nv_downs == 1 && nv_down_how == RDCU_TB_SUSPEND, "the NVMe stops asked as a suspend's", (u32)nv_downs);
    wb.req = 0;
    wb.quiet = 1;                       /* the worker's part made */
    nv_down_wait = 1;
    nv_out_answer = 0;
    r = wb_qcall(0);
    check(r == 0 && nv_down_wait == 0, "the quiesce not answered before every NVMe stop's outcome", r);
    rdcu_work_wake = 0;
    r = wb_qcall(0);
    check(r == 0 && rdcu_work_wake, "nor before the NVMe disks are out, the worker woken for it", r);
    nv_out_answer = 1;
    r = wb_qcall(0);
    check(r == RDCU_TR_STOPPED && wb.quiet && !wb.given_up, "answered once they are", r);
    wb_bcall(1);
    check(nv_ups == ups + 1, "the take-back starts the NVMe controllers again", (u32)nv_ups);
    memset(&wb, 0, sizeof(wb));
    usb_inited = id;
    usb_none = none;
    rdcu_work_wake = wake;
}

static void boot_quiet(void)
{
    memset(&wb, 0, sizeof(wb));
    memset(&apm, 0, sizeof(apm));
    memset(rdcu_hcc, 0, sizeof(rdcu_hcc));
    rdcu_hcc_n = 0;
    creates = 0;
    start_answer[0] = RDCU_OK;
    work_answer[0] = RDCU_WORK_IDLE;
    rdcu_hcc_bind = NULL;
    rdcu_hcc_fenced = 0;
    booted = 0;
    usb_none = refused = 0;
    bq_yields = 0;
    w.state = W_RUNNING;
    sw_model = boot_quiet_yield;
    if (setjmp(sw_out) == 0) rdcu_work_body();
    sw_model = NULL;
    ct_i13.state = RDCU_RQ_FREE;
    check(bq_yields == 4, "the worker's passes round the offer made", bq_yields);
    memset(&wb, 0, sizeof(wb));
    memset(rdcu_hcc, 0, sizeof(rdcu_hcc));
    rdcu_hcc_n = 1;
    usb_none = 0;
    booted = 1;
    w.state = W_DEAD;
}

#if RDCU_API_V09
static int handle_status(unsigned long handle)
{
    struct rdcu_apireq req = { 0 };
    req.arg0 = handle;
    return rdcu_xfer_poll(&req, NULL, 1);
}

static void ident_shell_range(void)
{
    struct rdcu_apish *saved = sh;
    struct rdcu_apish *slot = (struct rdcu_apish *)(ident_ram + 0x100);
    struct rdcu_apireq *req = (struct rdcu_apireq *)slot->slot;
    static const struct {
        u32 offset;
        const char *test;
    } ranges[] = {
        { 0x20, "IDENT cannot write into the resident public block" },
        { 0x100 + offsetof(struct rdcu_apish, caller), "IDENT cannot write into resident api_ptr" },
        { 0x400, "IDENT cannot write into resident shell code" }
    };
    u8 before[RDCU_USBIDENT_BYTES];
    unsigned i;

    memset(ident_ram, 0xA5, sizeof(ident_ram));
    memset(slot, 0, sizeof(*slot));
    slot->caller = 0x30000000UL;
    slot->shell_lo = 0x20000UL;
    slot->shell_hi = 0x20600UL;
    slot->req.lin = (u32)req;
    sh = slot;
    req->fn = RDCU_FN_USB_IDENT;
    req->arg0 = 1;
    req->buflen = sizeof(before);
    for (i = 0; i < sizeof(ranges) / sizeof(ranges[0]); i++) {
        memcpy(before, ident_ram + ranges[i].offset, sizeof(before));
        req->buf = 0x20000000UL + ranges[i].offset;
        slot->req.state = RDCU_RQ_NEW;
        rdcu_api_take(1);
        check(req->status == RDCU_E_BADARG && req->retlen == 0 && slot->req.state == RDCU_RQ_DONE &&
              memcmp(before, ident_ram + ranges[i].offset, sizeof(before)) == 0, ranges[i].test, req->status);
    }
    req->buf = 0x20000600UL;
    slot->req.state = RDCU_RQ_NEW;
    rdcu_api_take(1);
    check(req->status == RDCU_E_OK && req->retlen == sizeof(before),
          "IDENT accepts the first byte after the resident shell", req->status);
    sh = saved;
}

static void held_worker_poll(void)
{
    struct rdcu_apish *saved = sh;
    struct rdcu_apish *slot = (struct rdcu_apish *)(ident_ram + 0x100);
    struct rdcu_apireq *req = (struct rdcu_apireq *)slot->slot;
    unsigned state = w.state;

    memset(slot, 0, sizeof(*slot));
    slot->req.lin = (u32)req;
    sh = slot;
    w.state = W_PARKED;
    check(rdcu_usb_timer(RDCU_TA_API_BOUNDED) == RDCU_TR_API_HELD,
          "the bounded entry reports a parked worker", 0);
    req->fn = RDCU_FN_USB_POLL;
    slot->req.state = RDCU_RQ_NEW;
    check(rdcu_usb_timer(RDCU_TA_API_LARGE) == RDCU_TR_API_HELD &&
          slot->req.state == RDCU_RQ_DONE && req->status == RDCU_E_BUSY && req->retlen == 5 &&
          w.state == W_PARKED,
          "large poll admission refuses a worker that has since parked", req->status);
    w.state = state;
    sh = saved;
}

static void xfer_stuck(const struct rdcu_hcc_dev *present)
{
    struct RdcuHost *h = &rdcu_hcc[0], other = { 0 };
    struct rdcu_apireq req = { 0 };
    unsigned long handles[RDCU_XFER_OPENS];
    unsigned i;

    memset(h, 0, sizeof(*h));
    h->ctl = (RDCU_CTL *)(void *)&fctls[0];
    h->state = other.state = HCC_STARTED;
    host_of[0] = h;
    for (i = 0; i <= RDCU_XFER_OPENS; i++) {
        rdcu_hcc_devs[i] = *present;
        rdcu_hcc_devs[i].host = i == RDCU_XFER_OPENS ? &other : h;
        rdcu_hcc_devs[i].xfer_gen = ++xfer_presents;
        if (i == RDCU_XFER_OPENS) break;
        req.arg0 = i + 1;
        req.arg1 = rdcu_hcc_devs[i].xfer_gen;
        req.arg2 = RDCU_USB_LEASE_MAX << RDCU_USB_OPEN_LEASE_SHIFT;
        check(rdcu_xfer_open(&req) == RDCU_E_OK, "open a long lease on the controller to be lost", i);
        handles[i] = req.retlen;
    }
    req.fn = RDCU_FN_USB_CONTROL;
    req.arg0 = handles[0];
    req.arg1 = 0x0880;
    req.arg2 = 0;
    req.buflen = 1;
    check(rdcu_xfer_start(&req, NULL) == RDCU_E_OK, "admit transfer before controller sticks", 0);
    rdcu_api_xfer_tick();
    check(xfd_test_xfer != NULL, "controller sticks with an accepted transfer", 0);
    req.arg0 = i + 1;
    req.arg1 = rdcu_hcc_devs[i].xfer_gen;
    req.buflen = 0;
    check(rdcu_xfer_open(&req) == RDCU_E_BUSY && req.retlen == 3, "all native slots charged", 0);
    never_idle = 1;
    check(rdcu_hcc_take_out(h, 1) && h->state == HCC_STUCK, "lost controller stays STUCK without an absence upcall", 0);
    never_idle = 0;
    rdcu_api_xfer_tick();
    check(rdcu_xfer_open(&req) == RDCU_E_OK, "STUCK owners free capacity for another controller", 0);
    for (i = 0; i < RDCU_XFER_OPENS - 1; i++) {
        struct rdcu_apireq fresh = {0};
        rdcu_hcc_devs[i] = *present;
        rdcu_hcc_devs[i].host = &other;
        rdcu_hcc_devs[i].xfer_gen = ++xfer_presents;
        fresh.arg0 = i + 1;
        fresh.arg1 = rdcu_hcc_devs[i].xfer_gen;
        check(rdcu_xfer_open(&fresh) == RDCU_E_OK, "all four owner slots reusable before a kept notice", i);
    }
    if (xfd_test_xfer != NULL) {
        RDCU_XFER notice = *xfd_test_xfer;
        xfd_test_xfer = NULL;
        RdcuSvcXferKept(h, &notice);
    }
    for (i = 0; i < RDCU_XFER_OPENS; i++)
        check(handle_status(handles[i]) == RDCU_E_NODEV, "lost controller handle revoked", i);
    check(rdcu_usb_timer(RDCU_TA_API_STOP) == RDCU_TR_STOPPED &&
          handle_status(req.retlen) == RDCU_E_NODEV,
          "V86 recovery's image stop revokes a live native handle", 0);
    rdcu_api_xfer_tick();
    check(rdcu_xfer_open(&req) == RDCU_E_OK, "V86 recovery permits a fresh owner of the existing presentation", 0);
    rdcu_xfer_stop();
    rdcu_api_xfer_tick();
    memset(rdcu_hcc_devs, 0, sizeof(rdcu_hcc_devs));
}

static void xfer_periodic_budget(RDCU_DEV_INFO *di)
{
    static const struct {
        u32 speed;
        u16 packet;
        u8 burst;
        u16 advertised;
        int fits;
        const char *name;
    } cases[] = {
        { RDCU_SPEED_FULL, 64, 0, 0, 1, "full-speed interrupt fits" },
        { RDCU_SPEED_FULL, 255, 0, 0, 0, "full-speed interrupt exceeds the budget" },
        { RDCU_SPEED_LOW, 8, 0, 0, 1, "low-speed interrupt fits" },
        { RDCU_SPEED_LOW, 64, 0, 0, 0, "low-speed interrupt exceeds the budget" },
        { RDCU_SPEED_SUPER, 1024, 6, 7168, 1, "SuperSpeed interrupt fits" },
        { RDCU_SPEED_SUPER, 1024, 7, 7168, 0, "SuperSpeed interrupt burst exceeds the budget" },
        { RDCU_SPEED_SUPER, 1024, 6, 8192, 0, "SuperSpeed interrupt advertised bytes exceed the budget" }
    };
    u8 config[] = {
        9, 2, 0, 0, 1, 1, 0, 0x80, 1,
        9, 4, 0, 0, 1, 0xFF, 0, 0, 0,
        7, 5, 0x81, 3, 0, 0, 1,
        6, 0x30, 0, 0, 0, 0
    };
    u8 *ep = config + 18, *companion = ep + 7;
    const u8 *saved_config = di->Config;
    u32 saved_length = di->ConfigLength, saved_speed = di->Speed;
    unsigned i;

    di->Config = config;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        struct rdcu_apireq req = {0};
        unsigned opened = xfd_test_opens;
        unsigned short status;

        di->Speed = cases[i].speed;
        config[2] = di->ConfigLength = di->Speed == RDCU_SPEED_SUPER ? sizeof(config) : 25;
        ep[4] = (u8)cases[i].packet;
        ep[5] = (u8)(cases[i].packet >> 8);
        /* Only one companion term crosses the limit in each refusal. */
        companion[2] = cases[i].burst;
        companion[4] = (u8)cases[i].advertised;
        companion[5] = (u8)(cases[i].advertised >> 8);
        req.arg0 = 1;
        req.arg1 = rdcu_hcc_devs[0].xfer_gen;
        status = rdcu_xfer_open(&req);
        check(status == RDCU_E_OK, "open a fresh owner for the interrupt pipe", i);
        if (status != RDCU_E_OK) break;

        /* RESETEP opens through the same path as READQ without a data transfer. */
        req.fn = RDCU_FN_USB_RESETEP;
        req.arg0 = req.retlen;
        req.arg1 = ep[2];
        status = rdcu_xfer_start(&req, NULL);
        check(status == RDCU_E_OK, "queue the interrupt pipe reset", i);
        if (status == RDCU_E_OK) {
            req.arg1 = req.retlen;
            rdcu_api_xfer_tick();
            status = rdcu_xfer_poll(&req, NULL, 1);
            check(cases[i].fits ? status == RDCU_E_OK && xfd_test_opens == opened + 1 :
                  status == RDCU_E_BUSY && req.retlen == 6 && xfd_test_opens == opened,
                  cases[i].name, status);
        }
        check(rdcu_xfer_close(req.arg0) == RDCU_E_OK, "close the interrupt pipe owner", i);
        rdcu_api_xfer_tick();
    }
    di->Config = saved_config;
    di->ConfigLength = saved_length;
    di->Speed = saved_speed;
}

static void xfer_admission(void)
{
    static unsigned char dma[128 * 1024];
    static u8 cfg[] = {
        9, 2, 43, 0, 2, 1, 0, 0x80, 1,
        9, 4, 0, 0, 1, 0xFF, 0, 0, 0,
        7, 5, 0x81, 2, 64, 0, 0,
        9, 4, 1, 0, 0, 0xFF, 0, 0, 0,
        9, 4, 1, 1, 0, 0xFF, 0, 0, 0
    };
    struct RdcuHost host;
    struct rdcu_xfer_dev info;
    struct rdcu_apireq req;
    RDCU_DEV *dev = (RDCU_DEV *)(void *)&fctls[1];
    RDCU_DEV_INFO *di = &apid_infos[0];
    unsigned long handle, old_gen;
    struct rdcu_hcc_dev present;

    memset(&host, 0, sizeof(host));
    memset(di, 0, sizeof(*di));
    memset(&req, 0, sizeof(req));
    memset(rdcu_hcc_devs, 0, sizeof(rdcu_hcc_devs));
    rdcu_hcc_fenced = 0;
    host.state = HCC_STARTED;
    cs_sdev = NULL;
    ct_slots_dev = RDCU_HCC_DEVS;
    apid_devs[0] = dev;
    apid_ndevs = 1;
    api_desc(di->Device, 0x1234, 0x5678, 0, 0, 0);
    di->Config = cfg;
    di->ConfigLength = sizeof(cfg);
    di->MaxControl = 4096;
    di->MaxTransfer = 65536UL;
    di->Speed = RDCU_SPEED_FULL;
    di->Device[3] = 2;
    di->Device[17] = 1;
    rdcu_hcc_bind = &cls_bind;
    rdcu_api_xfer_ops(&xfer_ops);

    ct_claimed = ct_eligible_during_attach = 1;
    RdcuSvcDevPresent(&host, dev);
    xfer_info(1, &info);
    check(!ct_eligible_during_attach && !info.eligible &&
          (rdcu_hcc_devs[0].xfer_state & HCC_XFER_CLAIMED), "generic refuses pending and class-bound composite", 0);
    RdcuSvcDevAbsent(&host, dev);
    ct_claimed = 0;
    ct_uncertain = 1;
    RdcuSvcDevPresent(&host, dev);
    xfer_info(1, &info);
    check(!info.eligible && (rdcu_hcc_devs[0].xfer_state & HCC_XFER_UNPROVED),
          "generic refuses an attachment with unproved unwind", 0);
    RdcuSvcDevAbsent(&host, dev);
    ct_uncertain = 0;

    cfg[39] = 8;
    RdcuSvcDevPresent(&host, dev);
    xfer_info(1, &info);
    check(!info.eligible && (rdcu_hcc_devs[0].xfer_state & HCC_XFER_STORAGE),
          "generic refuses storage on another alternate with no storage row", 0);
    RdcuSvcDevAbsent(&host, dev);
    cfg[39] = 0xFF;
    di->Device[4] = 8;
    RdcuSvcDevPresent(&host, dev);
    xfer_info(1, &info);
    check(!info.eligible, "generic refuses a storage device class", 0);
    RdcuSvcDevAbsent(&host, dev);
    di->Device[4] = 0;
    ct_slots_dev = 0;
    RdcuSvcDevPresent(&host, dev);
    ct_slots_dev = RDCU_HCC_DEVS;
    xfer_info(1, &info);
    check(!info.eligible && (rdcu_hcc_devs[0].xfer_state & HCC_XFER_STORAGE),
          "generic remembers storage registration after its slots are removed", 0);
    RdcuSvcDevAbsent(&host, dev);
    di->HubMtt = RDCU_TRUE;
    RdcuSvcDevPresent(&host, dev);
    xfer_info(1, &info);
    check(!info.eligible && (rdcu_hcc_devs[0].xfer_state & HCC_XFER_HUB), "generic refuses a core hub", 0);
    RdcuSvcDevAbsent(&host, dev);
    di->HubMtt = RDCU_FALSE;
    di->ConfigLength--;
    RdcuSvcDevPresent(&host, dev);
    xfer_info(1, &info);
    check(!info.eligible, "generic refuses an incomplete configuration", 0);
    RdcuSvcDevAbsent(&host, dev);
    di->ConfigLength++;

    RdcuSvcDevPresent(&host, dev);
    xfer_info(1, &info);
    old_gen = info.generation;
    present = rdcu_hcc_devs[0];
    ident_shell_range();
    check(info.eligible && info.vid == 0x1234 && info.pid == 0x5678, "generic publishes a proven unclaimed device", 0);
    host.off = 1;
    xfer_info(1, &info);
    check(!info.eligible, "generic requires an exclusively hosted controller", 0);
    host.off = 0;
    req.arg0 = 1;
    req.arg1 = old_gen;
    check(rdcu_xfer_open(&req) == RDCU_E_OK, "generic opens the DOS host presentation", 0);
    handle = req.retlen;
    check(RdcuSvcDevRefunction(&host, dev) == RDCU_OK && handle_status(handle) == RDCU_E_NODEV,
          "generic refunction revokes before going on", 0);
    check(rdcu_xfer_open(&req) == RDCU_E_DENIED, "generic refunction withdraws eligibility", 0);
    RdcuSvcDevAbsent(&host, dev);
    RdcuSvcDevPresent(&host, dev);
    check(rdcu_xfer_open(&req) == RDCU_E_NODEV, "generic rejects the previous DOS host generation", 0);
    req.arg1 = rdcu_hcc_devs[0].xfer_gen;
    check(rdcu_xfer_open(&req) == RDCU_E_OK, "generic opens a fresh DOS host presentation", 0);
    handle = req.retlen;
    {
        RDCU_XFER notice;
        unsigned opened = xfd_test_opens;

        rdcu_xfd_init((u32)dma, 0x200000UL, sizeof(dma));
        cfg[21] = 3;
        cfg[24] = 1;
        xfd_test_nobw = 1;
        req.fn = RDCU_FN_USB_READQ;
        req.arg0 = handle;
        req.arg1 = 0x81;
        req.arg2 = 2;
        req.buflen = 1;
        check(rdcu_xfer_start(&req, NULL) == RDCU_E_OK, "generic interrupt ticket admitted on parked controller", 0);
        req.arg1 = req.retlen;
        host.work_last = RDCU_WORK_PARKED;
        host.not_before = rdcu_ms() + 10;
        rdcu_api_xfer_tick();
        req.buflen = 0;
        check(xfd_test_opens == opened && rdcu_xfer_poll(&req, NULL, 1) == RDCU_E_PENDING,
              "parked controller defers the interrupt pipe open", 0);
        now_us += 2000;
        rdcu_api_xfer_tick();
        check(xfd_test_opens == opened && rdcu_xfer_poll(&req, NULL, 1) == RDCU_E_XFERTIMEOUT,
              "deferred open still expires at its admission deadline", 0);
        req.arg1 = 0x81;
        req.arg2 = 0;
        req.buflen = 1;
        check(rdcu_xfer_start(&req, NULL) == RDCU_E_OK, "generic interrupt ticket admitted for core check", 0);
        req.arg1 = req.retlen;
        rdcu_api_xfer_tick();
        check(xfd_test_opens == opened && rdcu_xfer_poll(&req, NULL, 1) == RDCU_E_PENDING,
              "a later ticket also waits while parked", 0);
        host.work_last = RDCU_WORK_PASS_DONE;
        host.in_work = 1;
        rdcu_api_xfer_tick();
        check(xfd_test_opens == opened && rdcu_xfer_poll(&req, NULL, 1) == RDCU_E_PENDING,
              "open waits inside a work call even when the last reply was not PARKED", 0);
        host.in_work = 0;
        rdcu_api_xfer_tick();
        req.buflen = 0;
        check(xfd_test_xfer == NULL && rdcu_xfer_poll(&req, NULL, 1) == RDCU_E_BUSY && req.retlen == 6,
              "core NOBW is a terminal interrupt admission refusal", 0);
        xfd_test_nobw = 0;
        {
            unsigned counted = xfd_test_opens;
            di->Speed = RDCU_SPEED_HIGH;
            cfg[22] = 0x58;
            cfg[23] = 0x0a;              /* 600 bytes, two transactions */
            req.arg1 = 0x81;
            req.buflen = 1;
            check(rdcu_xfer_start(&req, NULL) == RDCU_E_OK, "generic queues expensive interrupt", 0);
            req.arg1 = req.retlen;
            rdcu_api_xfer_tick();
            check(xfd_test_opens == counted && rdcu_xfer_poll(&req, NULL, 1) == RDCU_E_BUSY &&
                  req.retlen == 6, "host refuses expensive interrupt before core admission", 0);
            cfg[24] = 3;                 /* 1200 bytes in four microframes fits */
            req.arg1 = 0x81;
            check(rdcu_xfer_start(&req, NULL) == RDCU_E_OK, "generic queues slower interrupt", 0);
            req.arg1 = req.retlen;
            rdcu_api_xfer_tick();
            check(xfd_test_opens == counted + 1 && xfd_test_xfer != NULL,
                  "lower interrupt frequency reaches and passes core admission", 0);
            if (xfd_test_xfer != NULL) {
                RDCU_XFER *done = xfd_test_xfer;
                xfd_test_xfer = NULL;
                done->Status = RDCU_OK;
                done->Actual = 0;
                done->Complete(done);
            }
            check(rdcu_xfer_poll(&req, NULL, 1) == RDCU_E_OK, "slower interrupt collects", 0);
            check(rdcu_xfer_close(handle) == RDCU_E_OK, "close the tested interrupt pipe", 0);
            rdcu_api_xfer_tick();
            xfer_periodic_budget(di);
            req.arg0 = 1;
            req.arg1 = rdcu_hcc_devs[0].xfer_gen;
            check(rdcu_xfer_open(&req) == RDCU_E_OK, "reopen for page-list tests", 0);
            handle = req.retlen;
            di->Speed = RDCU_SPEED_FULL;
            cfg[22] = 64;
            cfg[23] = cfg[24] = 0;
        }
        cfg[21] = 2;
        host.type = HCC_XHCI;
        di->SgMax = 1;
        req.fn = RDCU_FN_USB_CONTROL;
        req.arg0 = handle;
        req.arg1 = 0x0880;
        req.arg2 = 0;
        req.buflen = 1;
        check(rdcu_xfer_start(&req, NULL) == RDCU_E_OK, "generic control admitted in host", 0);
        req.arg1 = req.retlen;
        rdcu_api_xfer_tick();
        check(xfd_test_xfer && xfd_test_xfer->Setup[1] == 8 && xfd_test_xfer->Length == 1 &&
              xfd_test_xfer->Buffer == dma && xfd_test_xfer->Direction == RDCU_DIR_IN &&
              xfd_test_xfer->Pages && xfd_test_xfer->PageCount == 1,
              "generic control reaches the default pipe with setup and bounce", 0);
        if (xfd_test_xfer != NULL) {
            notice = *xfd_test_xfer;
            xfd_test_xfer = NULL;
            notice.Status = RDCU_E_KEPT;
            RdcuSvcXferKept(&host, &notice);
        }
        req.buflen = 0;
        check(rdcu_xfer_poll(&req, NULL, 1) == RDCU_E_IO,
              "generic completion claims the kept notice by context", 0);
        check(rdcu_xfer_emb_pinned && !host.dma_kept, "generic keep pins only the EMB", 0);
        w.state = W_IDLE;
        refused = usb_inited = uprm.own = rdcu_tpl_kept = 0;
        tb_shut_answer = 0;
        check(rdcu_usb_shutdown() == USB_ERR_DMAKEPT, "generic keep prevents freeing the EMB", 0);
        rdcu_xfer_emb_pinned = 0;
    }
    {
        static const u8 qualifier[] = {10, 6, 0, 2, 0, 0, 0, 64, 2, 0};
        unsigned opened = xfd_test_opens, closed = xfd_test_closes, reset = xfd_test_resets;
        u8 answer[sizeof(qualifier)];

        req.arg1 = 0x07010680UL;
        req.buflen = 9;
        check(rdcu_xfer_start(&req, NULL) == RDCU_E_BADARG, "other speed blocked before qualifier", 0);
        check(rdcu_xfer_close(handle) == RDCU_E_OK, "close first presentation's kept pipe", 0);
        rdcu_api_xfer_tick();
        req.arg0 = 1;
        req.arg1 = rdcu_hcc_devs[0].xfer_gen;
        req.buflen = 0;
        check(rdcu_xfer_open(&req) == RDCU_E_OK, "reopen after individual kept notice", 0);
        handle = req.retlen;
        req.arg0 = handle;
        req.arg1 = 0x06000680UL;
        req.buflen = sizeof(qualifier);
        check(rdcu_xfer_start(&req, NULL) == RDCU_E_OK, "admit qualifier control", 0);
        req.arg1 = req.retlen;
        rdcu_api_xfer_tick();
        if (xfd_test_xfer != NULL) {
            RDCU_XFER *done = xfd_test_xfer;
            xfd_test_xfer = NULL;
            check(!done->Pages && !done->PageCount && done->DevAddr,
                  "SgMax below length uses contiguous DevAddr", 0);
            memcpy(done->Buffer, qualifier, sizeof(qualifier));
            done->Status = RDCU_OK;
            done->Actual = sizeof(qualifier);
            done->Complete(done);
        }
        check(rdcu_xfer_poll(&req, answer, 1) == RDCU_E_OK && rdcu_hcc_devs[0].xfer_other_configs == 2,
              "DOS host cache receives qualifier count", 0);
        req.fn = RDCU_FN_USB_RESETEP;
        req.arg1 = 0x81;
        req.buflen = 0;
        check(rdcu_xfer_start(&req, NULL) == RDCU_E_OK, "open bulk pipe before port reset", 0);
        req.arg1 = req.retlen;
        host.work_last = RDCU_WORK_IDLE;
        host.stage_depth = 1;
        rdcu_api_xfer_tick();
        check(xfd_test_opens == opened && rdcu_xfer_poll(&req, NULL, 1) == RDCU_E_PENDING,
              "controller staging defers pipe work", 0);
        host.stage_depth = 0;
        rdcu_api_xfer_tick();
        check(xfd_test_opens == opened + 1 && xfd_test_resets == reset + 1 &&
              rdcu_xfer_poll(&req, NULL, 1) == RDCU_E_OK, "bulk pipe opens and resets when work is free", 0);
        req.arg1 = 0x81;
        check(rdcu_xfer_start(&req, NULL) == RDCU_E_OK, "reset already open data pipe", 0);
        req.arg1 = req.retlen;
        host.work_last = RDCU_WORK_PARKED;
        rdcu_api_xfer_tick();
        check(xfd_test_resets == reset + 1 && rdcu_xfer_poll(&req, NULL, 1) == RDCU_E_PENDING,
              "parked controller defers reset of an already open pipe", 0);
        host.work_last = RDCU_WORK_IDLE;
        rdcu_api_xfer_tick();
        check(xfd_test_resets == reset + 2 && rdcu_xfer_poll(&req, NULL, 1) == RDCU_E_OK,
              "reset retries when controller work ends", 0);
        RdcuSvcDevResetBegin(&host, dev);
        (void)RdcuSvcDevResetRestore(&host, dev);
        RdcuSvcDevResetEnd(&host, dev, RDCU_OK);
        rdcu_api_xfer_tick();
        check(xfd_test_opens == opened + 1 && xfd_test_closes == closed &&
              !rdcu_hcc_devs[0].xfer_other_configs && handle_status(handle) == RDCU_E_NODEV,
              "reset upcalls invalidate qualifier cache and leave core to close the old pipe", 0);
    }
    {
        unsigned closed = xfd_test_closes;

        req.arg0 = 1;
        req.arg1 = rdcu_hcc_devs[0].xfer_gen;
        check(rdcu_xfer_open(&req) == RDCU_E_OK, "open owner for a parked close", 0);
        handle = req.retlen;
        req.arg0 = handle;
        req.arg1 = 0x81;
        check(rdcu_xfer_start(&req, NULL) == RDCU_E_OK, "open dormant data pipe", 0);
        rdcu_api_xfer_tick();
        host.work_last = RDCU_WORK_PARKED;
        check(rdcu_xfer_close(handle) == RDCU_E_OK, "close revokes while controller is parked", 0);
        rdcu_api_xfer_tick();
        req.arg0 = 1;
        req.arg1 = rdcu_hcc_devs[0].xfer_gen;
        check(xfd_test_closes == closed && rdcu_xfer_open(&req) == RDCU_E_BUSY && req.retlen == 2,
              "parked controller defers closing the idle data pipe", 0);
        host.work_last = RDCU_WORK_PASS_DONE;
        rdcu_api_xfer_tick();
        check(xfd_test_closes == closed + 1 && rdcu_xfer_open(&req) == RDCU_E_OK,
              "close retries and releases the owner when controller work ends", 0);
        handle = req.retlen;
    }
    req.arg0 = 1;
    RdcuSvcDevAbsent(&host, dev);
    check(handle_status(handle) == RDCU_E_NODEV && rdcu_hcc_devs[0].dev == NULL,
          "generic absence revokes and drops the DOS host presentation", 0);
    rdcu_api_xfer_tick();
    held_worker_poll();
    xfer_stuck(&present);
    xfer_presents = 0xFFFFFFFEUL;
    rdcu_hcc_presents = 0xFFFFFFFEUL;
    RdcuSvcDevPresent(&host, dev);
    check(rdcu_hcc_devs[0].xfer_gen == 0xFFFFFFFFUL, "generic uses the last presentation generation", 0);
    RdcuSvcDevAbsent(&host, dev);
    RdcuSvcDevPresent(&host, dev);
    req.arg1 = 0;
    check(rdcu_hcc_devs[0].xfer_gen == 0 && rdcu_xfer_open(&req) == RDCU_E_BUSY && req.retlen == 3,
          "generic presentation generation exhausts without reuse", 0);

    old_gen = rdcu_dev_gen(0);
    ct_slots_dev = 0;
    cs_remove_answer = USB_OK;
    check(old_gen != 0 && rdcu_api_eject(1) == RDCU_E_OK && stopped(1),
          "legacy eject marks a live presentation after native exhaustion", 0);
    RdcuSvcDevAbsent(&host, dev);
    check(rdcu_dev_gen(0) == 0, "legacy generation is zero while absent", 0);
    RdcuSvcDevPresent(&host, dev);
    check(rdcu_dev_gen(0) != 0 && rdcu_dev_gen(0) != old_gen && !stopped(1),
          "legacy replug changes generation and clears the eject mark", 0);
    RdcuSvcDevAbsent(&host, dev);
    ct_slots_dev = RDCU_HCC_DEVS;
}

#endif

static void bound_fixture(void)
{
    memset(&w, 0, sizeof(w));
    memset(&apm, 0, sizeof(apm));
    memset(&uprm, 0, sizeof(uprm));
    memset(&rdcu_irq, 0, sizeof(rdcu_irq));
    memset(&rdcu_hcc_devs, 0, sizeof(rdcu_hcc_devs));
    memset(&rdcu_hcc, 0, sizeof(rdcu_hcc));
    rdcu_irq.b = &blk;
    memset(&blk, 0, sizeof(blk));
    memset(none_failures, 0, sizeof(none_failures));
    cfg_n = creates = 0;
    cfg_add(0x0018, 0x24CD8086UL, 0x20, 0xFEB20000UL, 0, 0);
    cfg_add(0x0020, 0x24C28086UL, 0x00, 0, 0, 0xC041);
    memset(&rdcu_hide, 0, sizeof(rdcu_hide));
    rdcu_opts = rdcu_opts2 = rdcu_own = 0;
    rdcu_mode = RDCU_MODE_DOS;
    hide_add(0x0018, 0x20, RDCU_HW_TAKEN);
    hide_add(0x0020, 0x00, RDCU_HW_TAKEN);
    rdcu_hcc_fenced = 0;
    start_answer[0] = start_answer[1] = RDCU_OK;
    stop_answer[0] = stop_answer[1] = RDCU_TRUE;
    delivery_answer[0] = delivery_answer[1] = RDCU_OK;
    rdcu_hcc_found();
    check(rdcu_hcc_start_all() == 2, "bound fixture starts two controller types", rdcu_hcc_n);
    usb_inited = 1;
    booted = refused = usb_none = 0;
    w.state = W_IDLE;
    w.budget_ticks = 2 * rdcu_khz();
    w.last_pass = rdcu_ms();
    rdcu_work_wake = 0;
    rdcu_tpl_kept = tb_shut_answer = 0;
#if RDCU_API_V09
    rdcu_xfer_emb_pinned = 0;
#endif
    trace[0] = 0;
}

static int extra_pass;
static void sweep_switch(void)
{
    if (w.state == W_PARKED) {
        void (*resume)(void) = sw_model;
        sw_model = NULL;
        check(rdcu_usb_timer(RDCU_TA_BOOT) & RDCU_TR_RAN,
              "admitted timer call resumes the same sweep", 0);
        sw_model = resume;
        return;
    }
    rdcu_usb_pass();
    if (extra_pass) rdcu_usb_pass();
    w.state = W_IDLE;
    w.last_pass = rdcu_ms();
    rdcu_work_wake = 0;
}

static void sweep_bounds(void)
{
    unsigned scenario;
    for (scenario = 0; scenario < 5; scenario++) {
        unsigned first = (scenario == 1 || scenario == 4) ? 1 : 2;
        unsigned classes = scenario == 2 ? 2 : 1;
        u32 ran;
        bound_fixture();
        sweep_visits[0] = sweep_visits[1] = 0;
        sweep_test = 1;
        sweep_advance = first == 1 ? 2000 : 0;
        extra_pass = scenario == 2;
        sweep_park = scenario == 3;
        if (scenario == 4) now_us = 0xFFFFFF00UL;
        rdcu_hcc[0].wake = rdcu_hcc[1].wake = rdcu_work_wake = 1;
        w.last_pass = rdcu_ms();
        last_poll_ms = rdcu_ms();
        b_service = 0;
        rdcu_hcc_bind = &binder;
        sw_model = sweep_switch;
        ran = rdcu_usb_timer(RDCU_TA_BOOT);
        check((ran & RDCU_TR_RAN) && sweep_visits[0] == first && sweep_visits[1] == first,
              "both controllers visited within the admitted sweep count and time limits", scenario);
        check(b_service == classes, "class service runs once at each pass boundary", b_service);
        check(rdcu_hcc[0].work_last == RDCU_WORK_PASS_DONE &&
              rdcu_hcc[0].not_before == rdcu_ms(),
              "the bound preserves the immediately due reply and deadline", scenario);
        extra_pass = sweep_park = 0;
        ran = rdcu_usb_timer(RDCU_TA_HOOK);
        check((ran & RDCU_TR_RAN) && sweep_visits[0] == 3 && sweep_visits[1] == 3 &&
              b_service == classes + 1, "the next timer call admits due work and class service", scenario);
        sw_model = NULL;
        sweep_test = 0;
        rdcu_hcc_bind = NULL;
    }
}

static int shutdown_with_frozen_clock(void)
{
    int answer;
    frozen_stalls = 0;
    if (setjmp(frozen_escape)) {
        freeze_stalls = 0;
        check(0, "unload attempted to wait with a frozen clock", frozen_stalls);
        return 0;
    }
    freeze_stalls = 1;
    answer = rdcu_usb_shutdown();
    freeze_stalls = 0;
    return answer;
}

static void unload_bounds(void)
{
    unsigned scenario;
    for (scenario = 0; scenario < 5; scenario++) {
        int answer;
        bound_fixture();
        unload_probes[0] = unload_probes[1] = 0;
        unload_idle_at[0] = scenario == 3 ? 1 : scenario == 2 ? 0 : scenario == 1 ? 2 : 1;
        unload_idle_at[1] = scenario == 3 ? 2 : 1;
        unload_test = 1;
        logbuf[0] = 0;
        cfg[0][4] |= 4;
        cfg[1][4] |= 4;
        if (scenario == 3) rdcu_hcc[1].live = 1;
        w.state = scenario == 4 ? W_PARKED : W_IDLE;
        answer = scenario == 2 ? shutdown_with_frozen_clock() : rdcu_usb_shutdown();
        unload_test = 0;
        check(answer == (scenario == 0 ? 0 : USB_ERR_DMAKEPT),
              "unload returns the kept result on non-idle work or a parked worker", scenario);
        check((strstr(logbuf, "exceptional unload: cancelled work replied non-idle, halted, fenced and kept\n")
                != NULL) == (scenario >= 1 && scenario <= 3),
              "only a non-idle unload probe logs the exceptional result", scenario);
        if (scenario == 4) {
            check(!unload_probes[0] && !unload_probes[1] && !trace[0],
                  "unload cannot probe a parked worker's controllers", 0);
        } else {
            unsigned kept = scenario == 3 ? 1 : 0;
            check(unload_probes[0] == 1 && unload_probes[1] == 1 && strstr(trace, "W1 ") == trace,
                  "unload probes once per controller in reverse start order", scenario);
            if (scenario != 0) {
                check(rdcu_hcc[kept].state == HCC_STUCK && rdcu_hcc[kept].dma_kept &&
                      rdcu_hcc[kept].ctl != NULL && !(cfg[kept][4] & 4) &&
                      strstr(trace, kept ? "H1 " : "H0 ") && rdcu_hcc[kept].bios_outcome == RDCU_BIOS_REFUSED &&
                      (scenario != 3 || (rdcu_hcc[1].contained && rdcu_hcc[1].mask_owed && !rdcu_hcc[1].live)),
                      "unload halts and fences the non-idle controller and keeps its state", scenario);
                check(!strstr(trace, kept ? "P1 " : "P0 ") && !strstr(trace, kept ? "X1 " : "X0 ") &&
                      !strstr(trace, kept ? "R1 " : "R0 ") && !strstr(trace, kept ? "B1 " : "B0 ") &&
                      !strstr(trace, kept ? "Z1 " : "Z0 ") && rdcu_hcc[1 - kept].state == HCC_FREED,
                      "unload skips stop, close, release, hand-back and destroy only for the kept controller", scenario);
            } else {
                check(rdcu_hcc[0].state == HCC_FREED && rdcu_hcc[1].state == HCC_FREED &&
                      strstr(trace, "B0 ") && strstr(trace, "B1 "),
                      "idle probes allow release and BIOS hand-back", 0);
            }
        }
    }
}

static void serial_wakes_worker(void)
{
    struct rdcu_ser_rq request = { RDCU_SER_PASS, 0xFFFF, 0, { 0 }, 0 };
    u32 resumes = w.resumes, r;

    uprm.own = refused = usb_none = 0;
    usb_inited = 1;
    rdcu_hcc_n = 0;
    w.state = W_IDLE;
    w.last_pass = last_poll_ms = rdcu_ms();
    rdcu_work_wake = 0;
    rdcu_ser_area((u32)&serial_area);
    rdcu_ser_request((u32)&serial_slot);
    serial_slot.lin = (u32)&request;
    serial_slot.state = RDCU_RQ_NEW;

    /* With no controller work or elapsed polling interval, only the
       serial request can cause the timer to enter the worker. */
    r = rdcu_usb_timer(RDCU_TA_SER);
    check((r & RDCU_TR_RAN) && w.resumes == resumes + 1 &&
          serial_slot.state == RDCU_RQ_TAKEN,
          "serial request immediately resumes the idle worker", r);
}

static void serial_without_worker(void)
{
    struct rdcu_ser_rq request = { RDCU_SER_PASS, 0xFFFF, 0, { 0 }, 0 };
    unsigned mode;

    rdcu_ser_request((u32)&serial_slot);
    for (mode = 0; mode < 5; mode++) {
        uprm.own = mode == 3 ? RDCU_SW_WIN : 0;
        refused = mode == 1 ? REFUSE_HIDE : 0;
        usb_none = mode == 2;
        w.state = mode == 0 ? W_DEAD : mode == 4 ? W_IRQ_PLAN : W_IDLE;
        request.status = 0;
        rdcu_work_wake = 0;
        serial_slot.lin = (u32)&request;
        serial_slot.state = RDCU_RQ_NEW;
        rdcu_usb_timer(RDCU_TA_SER);
        check(serial_slot.state == RDCU_RQ_DONE && request.status == 0xFFFF && !rdcu_work_wake,
              "timer rejects serial request without a worker", mode);
        request.status = 0;
        serial_slot.state = RDCU_RQ_TAKEN;
        rdcu_usb_timer(RDCU_TA_SER);
        check(serial_slot.state == RDCU_RQ_DONE && request.status == 0xFFFF && !rdcu_work_wake,
              "timer completes an already taken serial request without a worker", mode);
    }
}

/* The image's worker starts class registration before making its first controller. */
static void serial_registration(int enabled, ULONG room)
{
    struct rdcu_params p;
    ULONG saved_room = cs_room;
    memset(&p, 0, sizeof(p));
    p.mode = RDCU_MODE_DOS;
    p.ser_area_lin = enabled ? (u32)&serial_area : 0;
    p.req_ser_lin = enabled ? (u32)&serial_slot : 0;
    p.own = enabled ? 0 : RDCU_SW_NOSER;
    rdcu_usb_init(&p);
    memset(&rdcu_hide, 0, sizeof(rdcu_hide));
    hide_add(0x0018, 0x20, RDCU_HW_TAKEN);
    cfg_n = 0;
    cfg_add(0x0018, 0x24CD8086UL, 0x20, 0xFEB20000UL, 0, 0);
    memset(rdcu_hcc, 0, sizeof(rdcu_hcc));
    creates = 0;
    start_answer[0] = RDCU_E_FAILED;
    fence_in_start = -1;
    rdcu_hcc_fenced = 0;
    cs_order = 0;
    cs_cfg = 0;
    cs_ser = cs_bridge = 0;
    cs_room = room;
    logbuf[0] = 0;
    rdcu_hcc_bind = NULL;
    rdcu_mode = RDCU_MODE_DOS;
    sw_jump = 1;
    if (setjmp(sw_out) == 0) rdcu_work_body();
    sw_jump = 0;
    check(cs_order == 1234 && cs_cfg == 1 && cs_cfg_fn == (RDCUCL_CH_CONFIG)OsGetConfig,
          "the class side bound, the storage and HID rows registered, then the first controller made", (u32)cs_order);
    if (enabled && room == 1) {
        check(cs_ser == 0 && cs_bridge == 0,
              "one free row leaves both serial rows unregistered", (u32)cs_ser | (u32)cs_bridge << 16);
        check(strstr(logbuf, "dos: serial: the class was not registered\n") != NULL,
              "one free row logs the serial registration refusal", 0);
    } else {
        check(cs_ser == enabled && cs_bridge == enabled,
              enabled ? "both serial rows registered in order after HID and before the first controller" :
                        "/NOSER suppresses both serial rows at startup", (u32)cs_ser | (u32)cs_bridge << 16);
    }
    cs_room = saved_room;
    check(rdcu_hcc_bind != NULL && rdcu_hcc_bind->present == RdcuClCbPresentReport && rdcu_hcc_bind->service == RdcuClCbService,
          "the binding's entries given to the upcalls", 0);
    check(strstr(text, "RDCUDOS: no USB controller started\r\n") != NULL, "no controller started said", 0);
    rdcu_hcc_bind = NULL;
    start_answer[0] = RDCU_OK;
    usb_none = 0;
    w.state = W_DEAD;
}

#if RDCU_API_V09
/* The fake controller reports arrival from Work in either enumeration pass. */
static unsigned ct_hid_yields;

static void ct_hid_yield(void)
{
    if (w.state == W_DEAD || (booted && (!ct_hid_hot || ct_hid_yields++)))
        longjmp(sw_out, 1);
    /* The timer starts a new work budget and wakes work for a port change. */
    w.sweeps = 0;
    if (booted) rdcu_hcc[0].wake = 1;
}

static void xfer_hid_publication(int hot, int alternate, int nohid)
{
    static const u8 base[] = {
        9, 2, 36, 0, 2, 1, 0, 0x80, 1,
        9, 4, 0, 0, 0, 0xFF, 0, 0, 0,
        9, 4, 1, 0, 0, 0xFF, 0, 0, 0,
        9, 4, 1, 1, 0, 0xFF, 0, 0, 0
    };
    u8 cfg[sizeof(base)];
    u8 *iface = cfg + (alternate ? 27 : 18);
    struct rdcu_params p = {0};
    struct rdcu_apireq req = {0};
    struct rdcu_usbident ident = {0};
    unsigned short status;
    RDCU_DEV_INFO *di = &apid_infos[0];

    memcpy(cfg, base, sizeof(cfg));
    /* There is no interrupt IN endpoint, so the core rejects alternate zero. */
    iface[5] = 3;
    iface[6] = iface[7] = nohid ? 0 : 1;
    ct_hid_dev = (RDCU_DEV *)(void *)&fctls[1];
    apid_devs[0] = ct_hid_dev;
    apid_ndevs = 1;
    memset(di, 0, sizeof(*di));
    api_desc(di->Device, 0x1234, 0x5678, 0, 0, 0);
    di->Device[17] = 1;
    di->Config = cfg;
    di->ConfigLength = sizeof(cfg);
    di->MaxControl = 4096;
    di->MaxTransfer = 65536UL;
    di->Speed = RDCU_SPEED_FULL;
    di->Port = 1;

    p.mode = RDCU_MODE_DOS;
    p.own = RDCU_SW_NOSER;
    rdcu_usb_init(&p);
    rdcu_opts = nohid ? OPT_NOHID : 0;
    memset(&rdcu_hide, 0, sizeof(rdcu_hide));
    hide_add(0x0018, 0x20, RDCU_HW_TAKEN);
    cfg_n = 0;
    cfg_add(0x0018, 0x24CD8086UL, 0x20, 0xFEB20000UL, 0, 0);
    memset(rdcu_hcc, 0, sizeof(rdcu_hcc));
    memset(rdcu_hcc_devs, 0, sizeof(rdcu_hcc_devs));
    memset(&apm, 0, sizeof(apm));
    memset(&rdcu_irq, 0, sizeof(rdcu_irq));
    rdcu_hcc_fenced = 0;
    rdcu_os_init(((u32)pool + 4095) & ~4095UL, 0x100000UL, 80 * 4096, 2);
    cs_sdev = NULL;
    ct_slots_dev = RDCU_HCC_DEVS;
    creates = 0;
    now_us = 0;
    w.sweeps = 0;
    xfer_presents = 0;
    start_answer[0] = RDCU_OK;
    work_answer[0] = RDCU_WORK_IDLE;
    fence_in_start = -1;
    booted = usb_none = 0;
    ct_hid_hot = hot;
    ct_hid_offers = ct_hid_yields = 0;
    ct_hid_at_offer = 0;
    sw_model = ct_hid_yield;
    if (setjmp(sw_out) == 0) rdcu_work_body();
    sw_model = NULL;

    check(booted && rdcu_hid_registered() == !nohid &&
          CbCount == (unsigned)!nohid, "startup records the real HID registration result", CbCount);
    check(ct_hid_offers == (!alternate && !nohid ? 1U : 0U) &&
          (!ct_hid_offers || ct_hid_answer == RDCUCL_E_PARAM),
          "the registered HID row refuses a keyboard without an interrupt IN endpoint", ct_hid_answer);
    if (!alternate && !nohid)
        check(ct_hid_at_offer & HCC_XFER_UNPROVED,
              hot ? "hot plug protects the boot keyboard before HID attaches" :
                    "initial enumeration protects the boot keyboard before HID attaches", ct_hid_at_offer);
    check(rdcu_hcc_devs[0].dev == ct_hid_dev &&
          rdcu_hcc_devs[0].xfer_state == (HCC_XFER_READY | HCC_XFER_UNPROVED),
          nohid ? "generic refuses HID without a registered row" :
                  "a published boot keyboard is unproved", rdcu_hcc_devs[0].xfer_state);
    req.arg0 = 1;
    req.buflen = sizeof(ident);
    status = rdcu_xfer_ident(&req, &ident);
    check(status == RDCU_E_OK && ident.generation && !(ident.flags & RDCU_USB_IDENT_ELIGIBLE),
          "IDENT omits the eligibility flag used by RDCUXFER /LIST", ident.flags);
    req.arg1 = ident.generation;
    status = rdcu_xfer_open(&req);
    check(status == RDCU_E_DENIED,
          hot && alternate ? "generic OPEN denies a hot-plugged boot keyboard on another alternate" :
                             "generic OPEN denies the published HID device", status);
    if (status == RDCU_E_OK) {
        rdcu_xfer_close(req.retlen);
        rdcu_api_xfer_tick();
    }
    RdcuSvcDevAbsent(&rdcu_hcc[0], ct_hid_dev);
    ct_hid_dev = NULL;
    apid_ndevs = 0;
}
#endif

static void serial_stuck_outside_table(void)
{
#if RDCU_API_V09
    /* Switch from the bridge fixture to CDC ACM for both hand-overs,
       so opening after each restart exercises the inline receive pump. */
    static const u8 cdc[] = {
        9, 2, 67, 0, 2, 1, 0, 0x80, 50,
        9, 4, 0, 0, 1, 2, 2, 1, 0,
        5, 0x24, 0, 0x10, 1,
        5, 0x24, 1, 0, 1,
        4, 0x24, 2, 6,
        5, 0x24, 6, 0, 1,
        7, 5, 0x83, 3, 16, 0, 8,
        9, 4, 1, 0, 2, 0x0A, 0, 0, 0,
        7, 5, 0x81, 2, 64, 0, 0,
        7, 5, 0x02, 2, 64, 0, 0
    };
#endif
    static const u8 config[] = {
        9, 2, 32, 0, 1, 1, 0, 0x80, 50,
        9, 4, 0, 0, 2, 0xFF, 0xFF, 0xFF, 0,
        7, 5, 0x81, 2, 64, 0, 0,
        7, 5, 0x02, 2, 64, 0, 0
    };
    struct RdcuHost *h = &rdcu_hcc[0];
    struct rdcu_ser_block *port = &serial_area.ports[0];
    u8 devices[RDCU_HCC_DEVS + 1], gen;
    unsigned i;
#if RDCU_API_V09
    struct rdcu_apireq req = { 0 };
    struct rdcu_serport row;
#endif

    /* The real class adapter relies on the lock and registration checks above. */
    if (fails || !cs_bridge_row) return;
    rdcu_os_init(((u32)pool + 4095) & ~4095UL, 0x100000UL, 80 * 4096, 2);
    rdcu_ser_area((u32)&serial_area);
    rdcu_cls_bind();
    memset(rdcu_hcc_devs, 0, sizeof(rdcu_hcc_devs));
    for (i = 0; i < RDCU_HCC_DEVS; i++)
        rdcu_hcc_dev_add(&rdcu_hcc[1], (RDCU_DEV *)&devices[i]);
    memset(&dev_info, 0, sizeof(dev_info));
    dev_info.Config = config;
    dev_info.ConfigLength = sizeof(config);
    dev_info.Device[8] = 0x03;
    dev_info.Device[9] = 0x04;
    dev_info.Device[10] = 0x01;
    dev_info.Device[11] = 0x60;
    dev_info.Device[12] = 0x00;
    dev_info.Device[13] = 0x04;
    dev_info.Port = 1;
    port->com = 2;
    cs_serial_dev = (RDCU_DEV *)&devices[RDCU_HCC_DEVS];
    check(RdcuSvcDevPresent(h, cs_serial_dev) == RDCU_OK && port->present,
          "serial port binds when the host device table is full", port->present);
    for (i = 0; i < RDCU_HCC_DEVS; i++)
        check(rdcu_hcc_devs[i].dev != cs_serial_dev, "serial device is outside the table", i);
#if RDCU_API_V09
    req.buflen = sizeof(row);
    check(rdcu_ser_list(&req, &row) == RDCU_E_OK && req.retlen == sizeof(row) &&
          row.kind == RDCU_SER_KIND_FTDI && row.vid == 0x0403 && !row.id,
          "live serial row outside the tree still identifies its bridge", req.retlen);
    rdcu_hcc_devs[0].dev = rdcu_hcc_devs[1].dev = cs_serial_dev;
    rdcu_hcc_devs[1].host = h;
    check(rdcu_ser_list(&req, &row) == RDCU_E_OK && row.id == 2,
          "serial row looks up both device and host", row.id);
    rdcu_hcc_devs[0].dev = (RDCU_DEV *)&devices[0];
    rdcu_hcc_devs[1].dev = (RDCU_DEV *)&devices[1];
    rdcu_hcc_devs[1].host = &rdcu_hcc[1];
#endif
    h->ctl = (RDCU_CTL *)&fctls[0];
    fctls[0].i = 0;
    host_of[0] = h;
    h->state = HCC_STARTED;
    h->cancel = RDCU_CANCEL_NONE;
#if RDCU_API_V09
    rdcu_mode = RDCU_MODE_DOS;
    rdcu_hcc_n = 1;
    rdcu_hcc_fenced = 0;
    memset(&rdcu_irq, 0, sizeof(rdcu_irq));
    memset(&apm, 0, sizeof(apm));
    usb_inited = booted = 1;
    usb_none = 0;
    h->type = HCC_UHCI;
    h->irq_mode = RDCU_IRQ_NONE;
    h->line = 0xFF;
    h->off = h->mask_owed = h->dma_kept = 0;
    stop_answer[0] = RDCU_TRUE;
    delivery_answer[0] = start_answer[0] = RDCU_OK;
    none_failures[0] = 0;
    RdcuSvcDevAbsent(h, cs_serial_dev);
    dev_info.Config = cdc;
    dev_info.ConfigLength = sizeof(cdc);
    dev_info.MaxControl = 4096;
    dev_info.Device[8] = 0x34;
    dev_info.Device[9] = 0x12;
    check(RdcuSvcDevPresent(h, cs_serial_dev) == RDCU_OK && port->present,
          "CDC device present before the host stop and restart cases", port->present);
    for (i = 0; i < 2; i++) {
        u32 action = i ? RDCU_TA_STOP : RDCU_TA_STOPAPM;
        const char *stopped = i ? "Windows hand-over preserves the serial target" :
                                  "APM stop preserves the serial target";
        const char *resumed = i ? "Windows return preserves the serial target" :
                                  "APM resume preserves the serial target";

        req.arg1 = 115200;
        check(rdcu_ser_rate(&req) == RDCU_E_OK && req.retlen == 115200,
              "serial override accepted before controller stop", action);
        req.arg1 = 0;
        check(apm_call(action | RDCU_TA_NEWSTOP) == 0 && apm.stop_req &&
              apm.hold == !i, "serial case queues the requested host stop", action);
        apm_stop();
        check(apm_call(action) == RDCU_TR_STOPPED && h->state == HCC_STOPPED &&
              !port->present && rdcu_ser_rate(&req) == RDCU_E_OK && req.retlen == 115200,
              stopped, req.retlen);
        apm_call(RDCU_TA_START);
        check(apm.start_req, "serial case queues the restart", action);
        apm_start();
        check(h->state == HCC_STARTED &&
              RdcuSvcDevPresent(h, cs_serial_dev) == RDCU_OK && port->present &&
              rdcu_ser_rate(&req) == RDCU_E_OK && req.retlen == 115200,
              resumed, req.retlen);
        check(cs_serial_rx == NULL,
              i ? "Windows return has no pending bulk IN before reopen" :
                  "APM resume has no pending bulk IN before reopen", action);
        cs_wire_step = cs_first_line = cs_first_rx = cs_accepted_rx = 0;
        cs_line_done = cs_rx_after_line = 0;
        port->fe = RDCU_SER_OPEN;
        port->data = 8;
        budget_spent = on_stack = 1;
        cs_serial_row->Service();
        cs_serial_row->Tick();
        budget_spent = on_stack = 0;
        check(cs_rx_after_line && cs_first_line && cs_first_rx > cs_first_line,
              i ? "Windows return sends the first line request before bulk IN" :
                  "APM resume sends the first line request before bulk IN", cs_first_rx);
        check(cs_first_line && cs_accepted_rx > cs_first_line && cs_serial_rx,
              i ? "Windows return accepts its own bulk IN after the line request" :
                  "APM resume accepts its own bulk IN after the line request", cs_accepted_rx);
    }
    req.arg1 = 115200;
    check(rdcu_ser_rate(&req) == RDCU_E_OK && req.retlen == 115200,
          "serial override accepted before a stuck stop", req.retlen);
    req.arg1 = 0;
#endif
    gen = port->gen;
    never_idle = 1;
    stop_one(h, 0, 0, 0);
    never_idle = 0;
    check(h->state == HCC_STUCK && !port->present && port->gen == (u8)(gen + 1),
          "stuck stop withdraws the unlisted serial device", port->gen);
#if RDCU_API_V09
    check(rdcu_ser_list(&req, &row) == RDCU_E_OK && row.rate == 115200 &&
          !(row.state & RDCU_SER_STATE_PRESENT) && !row.id && !row.kind && !row.vid && !row.pid && !row.name[0],
          "controller stop retains the target and clears live fields", row.rate);
#endif
    cs_serial_dev = NULL;
    memset(rdcu_hcc_devs, 0, sizeof(rdcu_hcc_devs));
}

/* Read the assembled shell's wire bytes and write the actual VxD payload. */
static int ini_fixture(int argc, char **args)
{
    static union {
        struct rdcu_ini_result result;
        u8 bytes[RDCU_INI_MAX_BLOCK];
    } input, work;
    RDCU_SETTING table[RDCU_SET_COUNT];
    RDHO_SETTINGS settings;
    FILE *file = fopen(args[1], "rb");
    size_t len;
    int ok;

    if (!file) return 1;
    len = fread(input.bytes, 1, sizeof(input.bytes), file);
    ok = !ferror(file);
    fclose(file);
    if (!ok || len < sizeof(input.result)) return 1;

    input.result.path_lin = 0; /* The original DOS segment is outside this process. */
    rdcu_opts = strtoul(args[3], NULL, 0);
    rdcu_own = strtoul(args[4], NULL, 0);
    pci_last_bus = 7;
    if (argc == 7) {
        memset(&blk, 0, sizeof(blk));
        rdcu_irq.on = 1;
        rdcu_irq.b = &blk;
        blk.wanted = strtoul(args[6], NULL, 0) ? 1u << 11 : 0;
    }
    rdcu_ini_init(&input.result, len, &work, sizeof(work));
    if (strstr(logbuf, "invalid INIT results")) return 1;
    rdcu_svc_xhci_timeout_init(strtoul(args[5], NULL, 0));
    rdcu_init_log_level(rdcu_opts);
    rdcu_svc_settings(table);
    OsGetConfig("RdcUsbUseInterrupts", 0);
    OsGetConfig("RdcUsbOhciOutPackets", 0);
    OsGetConfig("RdcUsbTestEject", 0);
    OsGetConfig("RdcUsbTestSyncFail", 0);
    memset(&settings, 0, sizeof(settings));
    if (!snapshot_settings(&settings, 0, table, RDCU_SET_COUNT)) return 1;
    file = fopen(args[2], "wb");
    if (!file) return 1;
    ok = fwrite(&settings, sizeof(settings), 1, file) == 1;
    if (fclose(file) != 0 || !ok) return 1;
    fputs(logbuf, stdout);
    return 0;
}

/* design record 0064: a controller that stops answering while its place in configuration space
   still does, and one whose halt is not proven, lose their access to memory, each type */
static u32 count_of(const char *s)
{
    const char *p = logbuf;
    u32 n = 0;
    while ((p = strstr(p, s)) != NULL) n++, p++;
    return n;
}

static void dead_machine(void)
{
    static volatile u32 alive = 0x01000020UL;
    u32 i;
    cfg_n = 0;
    memset(&rdcu_hide, 0, sizeof(rdcu_hide));
    cfg_add(0x0008, 0x00011B36UL, 0x30, 0xFEB00004UL, 0, 0);
    cfg_add(0x0010, 0x00038086UL, 0x10, 0xFEB10000UL, 0, 0);
    cfg_add(0x0018, 0x24C28086UL, 0x00, 0, 0, 0xC041);
    cfg_add(0x001A, 0x24CD8086UL, 0x20, 0xFEB20000UL, 0, 0);
    hide_add(0x0008, 0x30, RDCU_HW_TAKEN);
    hide_add(0x0010, 0x10, RDCU_HW_TAKEN);
    hide_add(0x0018, 0x00, RDCU_HW_TAKEN);
    hide_add(0x001A, 0x20, RDCU_HW_TAKEN);
    rdcu_opts = 0;
    rdcu_own = 0;
    rdcu_hcc_fenced = 0;
    rdcu_hcc_handover = 0;
    memset(rdcu_hcc, 0, sizeof(rdcu_hcc));
    rdcu_hcc_found();
    uhci_reg = 0;
    bme_stuck = 0;
    for (i = 0; i < 8; i++) {
        start_answer[i] = RDCU_OK;
        stop_answer[i] = RDCU_TRUE;
        work_answer[i] = RDCU_WORK_IDLE;
    }
    trace[0] = 0;
    creates = 0;
    check(rdcu_hcc_start_all() == 4, "dead: four controllers started", rdcu_hcc_started());
    for (i = 0; i < 4; i++) {
        if (rdcu_hcc[i].type != HCC_UHCI) rdcu_hcc[i].regs = &alive;
        cfg[i][4] = 0x07;
    }
    logbuf[0] = 0;
}

static void dead_controllers(void)
{
    static volatile u32 ones = 0xFFFFFFFFUL;
    u32 i, w0;
    static volatile u32 live = 0x01000020UL;
    for (i = 0; i < 4; i++) {
        /* the core's word that it is gone */
        dead_machine();
        rdcu_hcc_poll(i, rdcu_ms());
        check(cfg[i][4] == 0x07 && !logbuf[0], "dead: one that answers left alone", i);
        rdcu_hcc[i].cancel = RDCU_CANCEL_GONE;
        rdcu_hcc_poll(i, rdcu_ms());
        w0 = cfg_writes;
        rdcu_hcc_poll(i, rdcu_ms());
        check(cfg[i][4] == 0x03 && cfg_writes == w0 && count_of("it no longer answers: cut off from memory") == 1 &&
              cfg[(i + 1) & 3][4] == 0x07, "dead: cut off alone, once, and said", i);
        /* its core failed it and could not prove the halt */
        dead_machine();
        RdcuSvcReportFailed(&rdcu_hcc[i], 1, RDCU_NULL);
        rdcu_hcc_poll(i, rdcu_ms());
        check(cfg[i][4] == 0x07, "dead: one that failed and answers left to its core", i);
        RdcuSvcDmaKeep(&rdcu_hcc[i]);
        if (rdcu_hcc[i].type == HCC_XHCI) {
            /* the core's fence, made with its own writes and not taken */
            u32 done = 0;
            u8 off[2] = { 0x03, 0x00 }, on[2] = { 0x07, 0x00 };
            rdcu_hcc_poll(i, rdcu_ms());
            check(cfg[i][4] == 0x07, "dead: an xHCI that keeps one page goes on", i);
            RdcuSvcPciWrite(&rdcu_hcc[i], 4, off, 2, &done);
            RdcuSvcPciWrite(&rdcu_hcc[i], 4, on, 2, &done);
            rdcu_hcc_poll(i, rdcu_ms());
            check(cfg[i][4] == 0x07, "dead: an xHCI that has recovered goes on", i);
            RdcuSvcPciWrite(&rdcu_hcc[i], 4, off, 2, &done);
            cfg[i][4] = 0x07;
        }
        rdcu_hcc_poll(i, rdcu_ms());
        check(cfg[i][4] == 0x03 && count_of("its halt was not proven: cut off from memory") == 1, "dead: an unproven halt cut off while it runs", i);
        /* pulled: not written, nothing said */
        dead_machine();
        rdcu_hcc[i].pulled = 1;
        rdcu_hcc[i].cancel = RDCU_CANCEL_GONE;
        rdcu_hcc_poll(i, rdcu_ms());
        check(cfg[i][4] == 0x07, "dead: a place the hot plug emptied not written", i);
        dead_machine();
        cfg[i][0] = cfg[i][1] = cfg[i][2] = cfg[i][3] = 0xFF;
        rdcu_hcc[i].cancel = RDCU_CANCEL_GONE;
        w0 = cfg_writes;
        rdcu_hcc_poll(i, rdcu_ms());
        check(cfg[i][4] == 0x07 && cfg_writes == w0 && !count_of("cut off"), "dead: gone from the bus: not written, nothing said", i);
        /* it was all ones for a moment: looked at again */
        cfg[i][0] = (u8)rdcu_hcc[i].id.Vendor;
        cfg[i][1] = (u8)(rdcu_hcc[i].id.Vendor >> 8);
        cfg[i][2] = (u8)rdcu_hcc[i].id.Device;
        cfg[i][3] = (u8)(rdcu_hcc[i].id.Device >> 8);
        rdcu_hcc_poll(i, rdcu_ms());
        check(cfg[i][4] == 0x03 && count_of(": cut off from memory") == 1, "dead: a moment of all ones: cut off once it answers", i);
        /* the same at its stop: the retry is not lost with the start */
        dead_machine();
        stop_answer[idx(rdcu_hcc[i].ctl)] = RDCU_FALSE;
        cfg[i][0] = cfg[i][1] = cfg[i][2] = cfg[i][3] = 0xFF;
        works_in_stop = 0;
        rdcu_hcc_stop_all(0, 0);
        check(!rdcu_hcc[i].cut && rdcu_hcc[i].cut_why != RDCU_NULL, "dead: nothing answers at the stop: still owed", i);
        cfg[i][0] = (u8)rdcu_hcc[i].id.Vendor;
        cfg[i][1] = (u8)(rdcu_hcc[i].id.Vendor >> 8);
        cfg[i][2] = (u8)rdcu_hcc[i].id.Device;
        cfg[i][3] = (u8)(rdcu_hcc[i].id.Device >> 8);
        cfg[i][4] = 0x07;
        rdcu_hcc_poll(i, rdcu_ms());
        check(cfg[i][4] == 0x03 && rdcu_hcc[i].cut, "dead: cut off once it answers, after the stop", i);
        {   /* its core turns it on no more, until a start */
            u32 done = 0;
            u8 on[2] = { 0x07, 0x00 };
            RdcuSvcPciWrite(&rdcu_hcc[i], 4, on, 2, &done);
            check(cfg[i][4] == 0x03 && done == 2, "dead: a recovery's write leaves bus mastering off", cfg[i][4]);
        }
        /* a driver that goes tries what is owed itself, and not for ever */
        rdcu_hcc[i].cut = 0;
        cfg[i][4] = 0x07;
        bme_stuck = 7;
        rdcu_hcc_cut_owed(250);
        check(cfg[i][4] == 0x03 && rdcu_hcc[i].cut && !bme_stuck, "dead: what is owed made before the driver goes", bme_stuck);
        rdcu_hcc[i].cut = 0;
        cfg[i][4] = 0x07;
        bme_stuck = 1000000;
        w0 = rdcu_ms();
        rdcu_hcc_cut_owed(250);
        check(!rdcu_hcc[i].cut && rdcu_ms() - w0 >= 250 && rdcu_ms() - w0 < 400, "dead: ... for so long at most", rdcu_ms() - w0);
        bme_stuck = 0;
        stop_answer[idx(rdcu_hcc[i].ctl)] = RDCU_TRUE;
        /* a write that does not take: said once, tried at each poll */
        dead_machine();
        rdcu_hcc[i].cancel = RDCU_CANCEL_GONE;
        bme_stuck = 7;
        rdcu_hcc_poll(i, rdcu_ms());
        rdcu_hcc_poll(i, rdcu_ms());
        check(cfg[i][4] == 0x07 && count_of("NOT cut off from memory") == 1, "dead: not cut off, said once", bme_stuck);
        rdcu_hcc_poll(i, rdcu_ms());
        check(cfg[i][4] == 0x03 && rdcu_hcc[i].cut, "dead: tried again until it is", bme_stuck);
        /* the xHCI's way: failed, its registers all ones for a while */
        dead_machine();
        RdcuSvcReportFailed(&rdcu_hcc[i], 5, RDCU_NULL);
        if (rdcu_hcc[i].type == HCC_UHCI) uhci_reg = 0xFFFF;
        else rdcu_hcc[i].regs = &ones;
        rdcu_hcc_poll(i, rdcu_ms());
        now_us += 4999000;
        rdcu_hcc_poll(i, rdcu_ms());
        check(cfg[i][4] == 0x07, "dead: registers all ones for a moment: not yet", i);
        uhci_reg = 0;
        if (rdcu_hcc[i].type != HCC_UHCI) rdcu_hcc[i].regs = &live;
        rdcu_hcc_poll(i, rdcu_ms());
        now_us += 3000000;
        if (rdcu_hcc[i].type == HCC_UHCI) uhci_reg = 0xFFFF;
        else rdcu_hcc[i].regs = &ones;
        rdcu_hcc_poll(i, rdcu_ms());
        check(cfg[i][4] == 0x07, "dead: back between: the time begins again", i);
        now_us += 5000000;
        rdcu_hcc_poll(i, rdcu_ms());
        check(cfg[i][4] == 0x03, "dead: all ones for 5 s: cut off", i);
        uhci_reg = 0;
        /* a stop whose halt is not proven, its interrupt mask proven */
        dead_machine();
        stop_answer[idx(rdcu_hcc[i].ctl)] = RDCU_FALSE;
        cfg[i][4] = 0x07;
        works_in_stop = 0;
        rdcu_hcc_stop_all(0, 0);
        check(rdcu_hcc[i].state == HCC_STOPPED && rdcu_hcc[i].dma_kept && cfg[i][4] == 0x03 && cfg[(i + 1) & 3][4] == 0x07,
              "dead: a stop with no proof of a halt leaves no bus mastering on", cfg[i][4]);
        /* the same, the write not taken at the stop: tried again after it, no core entered */
        dead_machine();
        stop_answer[idx(rdcu_hcc[i].ctl)] = RDCU_FALSE;
        cfg[i][4] = 0x07;
        works_in_stop = 0;
        bme_stuck = 3;
        rdcu_hcc_stop_all(0, 0);
        check(rdcu_hcc[i].state == HCC_STOPPED && cfg[i][4] == 0x07 && count_of("NOT cut off") == 1, "dead: a stop's write not taken: said", bme_stuck);
        w0 = rdcu_hcc[i].interrupts;
        rdcu_hcc_poll(i, rdcu_ms());
        check(cfg[i][4] == 0x03 && rdcu_hcc[i].cut && rdcu_hcc[i].interrupts == w0, "dead: tried again after the stop", cfg[i][4]);
        stop_answer[idx(rdcu_hcc[i].ctl)] = RDCU_TRUE;
        /* the registers gone, then a stop: kept, cut off */
        dead_machine();
        rdcu_hcc[i].cancel = RDCU_CANCEL_GONE;
        works_in_stop = 0;
        rdcu_hcc_stop_all(0, 0);
        check(rdcu_hcc[i].dma_kept && cfg[i][4] == 0x03, "dead: a stop of one gone by its registers cuts it off", cfg[i][4]);
        /* a failed start that keeps its memory */
        dead_machine();
        works_in_stop = 0;
        rdcu_hcc_stop_all(0, 0);
        cfg[i][4] = 0x07;
        start_answer[idx(rdcu_hcc[i].ctl)] = RDCU_E_FAILED;
        start_keeps = 1;
        rdcu_hcc_start_all();
        start_keeps = 0;
        check(rdcu_hcc[i].state == HCC_FAILED && !(cfg[i][4] & 4), "dead: a failed start with no proof of a halt cut off", cfg[i][4]);
        start_answer[idx(rdcu_hcc[i].ctl)] = RDCU_OK;
    }
    /* cut off once is not for good: a start afresh is a new one */
    dead_machine();
    rdcu_hcc[0].cut = rdcu_hcc[0].cut_said = 1;
    works_in_stop = 0;
    rdcu_hcc_stop_all(0, 0);
    rdcu_hcc_start_all();
    check(rdcu_hcc[0].state == HCC_STARTED && !rdcu_hcc[0].cut && !rdcu_hcc[0].cut_said, "dead: a start afresh watched again", rdcu_hcc[0].cut);
    works_in_stop = 0;
    rdcu_hcc_stop_all(0, 0);
    rdcu_hcc_destroy_all();
    rdcu_hcc_n = 0;
}

int main(int argc, char **argv)
{
    if (argc == 6 || argc == 7) return ini_fixture(argc, argv);
    if (argc != 1) return 1;
    one_set();
    /* The class adapter's list lock spins on the exchange tested here: a wrong answer
       would hang every later check, so it ends the run with its own failure. */
    if (fails) {
        printf("ctmodel: %d checks, %d failures\n", checks, fails);
        return 1;
    }
    services();
    dma_reclaim();
    controllers();
    devices();
    dead_controllers();
    second_part();
    apid();
    handover_places();
    handover_proof();
    handover_units();
    handover_media();
    handover_bios();
    handover_cds();
    class_side();
    phase10();
    routing();
    xhci_restart_bme();
    handover_pci();
    handover_dispositions();
    handover_trace();
    handover_plugged();
    ini_settings();
    handover_settings();
    win_discovery();
    stop_mask_proof();
    boot_group();
    boot_quiet();
    boot_quiesce_first();
    boot_quiesce_nv();
#if RDCU_API_V09
    xfer_admission();
#endif
    sweep_bounds();
    unload_bounds();
    serial_wakes_worker();
    serial_without_worker();
    serial_registration(1, RDCUCL_CB_ROWS_MAX);
    serial_stuck_outside_table();
    serial_registration(1, 1);
    serial_registration(0, RDCUCL_CB_ROWS_MAX);
#if RDCU_API_V09
    /* The real class glue takes a lock with the atomic service tested above. */
    if (!fails) {
        xfer_hid_publication(0, 1, 1);
        xfer_hid_publication(0, 0, 0);
        xfer_hid_publication(0, 1, 0);
        xfer_hid_publication(1, 0, 0);
        xfer_hid_publication(1, 1, 0);
    }
#endif
    printf("ctmodel: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
