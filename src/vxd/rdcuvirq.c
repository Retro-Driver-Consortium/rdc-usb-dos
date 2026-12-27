/* /IRQ on exclusive lines for the Win386 host, record 0010, sections 20.3
 * and 22.4. Written new in rdc-usb-dos.
 *
 * One processor: IF clear excludes the hardware procedure, which VPICD
 * calls with interrupts disabled (VDAG31.TXT, VID_Hw_Int_Proc) and which
 * never enables them. That is its whole exclusion: the pinned helpers' IRQ
 * span only accounts time against a clock profile this driver does not have,
 * and refuses without one. The line stays virtualized to the end of the
 * session. */
#include "rdcuvirq.h"
#include "rdcvcpu.h"
#ifdef RDCU_TEST_TRANSFER
#include "rdcuvfig.h"
#endif
#ifdef RDCU_TEST_HOLD
#include "rdcuvexe.h"
/* The hardware procedure's entries and exits, and the most of it on the stack at once, over all lines:
   told as each line ends, and so only for a PC with one line. */
static volatile u32 probe_entered, probe_left, probe_deepest;
#endif

#define TYPE_XHCI 3
#define INTERRUPTS_ENABLED 0x200UL

#if RDCU_VMM_TARGET != 0x030A
/* Windows 3.0 plans no line (rdcu_irq_plan), and its image has none of VPICD's line
 * services (section 22.7). */
#define rdcu_vpicd_virtualize(irq) 0UL
#define rdcu_vpicd_mask(handle) ((void)(handle))
#define rdcu_vpicd_unmask(handle) ((void)(handle))
#define rdcu_vpicd_eoi(handle) ((void)(handle))
#elif defined(RDCU_TEST_HOLD)
/* Hold 11: another VxD has the line. */
#define rdcu_vpicd_virtualize(irq) (rdcu_test_hold == 11 ? (rdcv_log("RDCU TEST HOLD 11\n"), 0UL) : \
                                    (rdcu_vpicd_virtualize)(irq))
#endif

enum { LINE_OFF, LINE_PLANNED, LINE_VIRTUAL, LINE_CONNECTED, LINE_MASKED };

typedef struct {
    u32 handle;
    u32 rows;       /* offer rows that name the line */
    u32 attached;   /* of them, started and attached */
    u32 handler;    /* slots the hardware procedure serves */
    u32 live;       /* slots told LINE: their interrupt entry is the handler's */
    u32 polled;     /* slots the core moved to polling, NONE still owed */
    u32 unclaimed, burst, claims;
    unsigned state, told;
    int eoi_owed;   /* an open line's last interrupt, still in service at the PIC */
} IRQ_LINE;

static const IRQ_LINE no_line;
static IRQ_LINE lines[RDCU_IRQ_LINES];
static RDCU_CTL *slot_ctl[RDCU_VXD_CONTROLLERS];
static unsigned char slot_line[RDCU_VXD_CONTROLLERS]; /* line + 1, zero for none */
static volatile u32 depth;      /* the hardware procedure is on the stack */

static int clean_control(void)
{
    return (cpu_flags() & INTERRUPTS_ENABLED) && !depth;
}

/* The PIC itself: VPICD's record is not the hardware. */
static int pic_masked(unsigned line)
{
    return (inb((u16)(line < 8 ? 0x21 : 0xA1)) >> (line & 7)) & 1;
}

static void pic_close(unsigned line)
{
    if (line < 8)
        outb(0x21, (u8)(inb(0x21) | 1U << line));
    else
        outb(0xA1, (u8)(inb(0xA1) | 1U << (line - 8)));
}

/* The line VPICD gave this driver for the host's row, whatever its controller's start came
 * to. NULL: none was given, and none is owed a mask. */
static IRQ_LINE *line_of(const RDCU_HOST *host)
{
    unsigned line;

    for (line = 0; host && host->row < RDHO_PCI_MAX && line < RDCU_IRQ_LINES; ++line)
        if (lines[line].handle && (lines[line].rows & (1UL << host->row)))
            return &lines[line];
    return NULL;
}

static void say(const char *before, u32 number, const char *after)
{
    char text[72], digits[10];
    unsigned at = 0, n = 0;

    while (*before)
        text[at++] = *before++;
    do
        digits[n++] = (char)('0' + number % 10);
    while (number /= 10);
    while (n)
        text[at++] = digits[--n];
    while (*after)
        text[at++] = *after++;
    text[at] = 0;
    rdcv_log(text);
}

u32 rdcu_irq_plan(const volatile RDHO_BLOCK *offer)
{
    u32 planned = 0, flags = cpu_save_cli();
    unsigned i;

    for (i = 0; i < RDCU_IRQ_LINES; ++i)
        lines[i] = no_line;
    for (i = 0; i < RDCU_VXD_CONTROLLERS; ++i) {
        slot_ctl[i] = NULL;
        slot_line[i] = 0;
    }
#if RDCU_VMM_TARGET == 0x030A
    if (offer && offer->header.target == RDHO_WIN31 &&
        (rdcu_offered.settings.ownership & RDHO_SW_IRQ) && offer->header.pci_count <= RDHO_PCI_MAX) {
        u32 named = 0, refused = 0;

        for (i = 0; i < offer->header.pci_count; ++i) {
            const RDHO_PCI *row = &rdcu_offered.pci[i];
            u32 line = row->irq_line;

            if (row->irq_owner != RDHO_IRQ_EXCLUSIVE)
                continue;
            if (!rdho_irq_line_valid(line)) {
                refused = ~0UL;
                break;
            }
            named |= 1UL << line;
            lines[line].rows |= 1UL << i;
            /* xHCI stays polled (maintainers). A function that Windows
             * does not own would share the line with the admitted set. */
            if (row->type == TYPE_XHCI ||
                (row->disposition != RDHO_RELEASED && row->disposition != RDHO_CANDIDATE))
                refused |= 1UL << line;
        }
        planned = named & ~refused;
    }
#else
    /* Windows 3.0 has no live /IRQ link (section 22.7). */
    (void)offer;
#endif
    for (i = 0; i < RDCU_IRQ_LINES; ++i) {
        if (planned & (1UL << i))
            lines[i].state = LINE_PLANNED;
        else
            lines[i].rows = 0;
    }
    cpu_restore(flags);
    return planned;
}

/* Clean control, before RdcuCtlStart. The pinned cores switch a line on
 * only in the mode their start was given (RdcuCtlDelivery), and enable it
 * inside the start: the line is virtualized once, held masked and the
 * handler published first, as DOS's stage 4 does (record 0004, section 14). */
RDCU_U32 rdcu_irq_start_mode(RDCU_HOST *host, RDCU_CTL *ctl)
{
    IRQ_LINE *l = NULL;
    u32 handle, flags, bit;
    unsigned line;

    if (!host || !ctl || host->slot >= RDCU_VXD_CONTROLLERS || host->row >= RDHO_PCI_MAX ||
        !clean_control() || rdcu_stop_pending())
        return RDCU_IRQ_NONE;
    for (line = 0; line < RDCU_IRQ_LINES; ++line)
        if ((lines[line].state == LINE_PLANNED || lines[line].state == LINE_VIRTUAL) &&
            (lines[line].rows & (1UL << host->row))) {
            l = &lines[line];
            break;
        }
    if (!l)
        return RDCU_IRQ_NONE;
    if (l->state == LINE_PLANNED) {
        handle = rdcu_vpicd_virtualize(line);
        if (!handle) {
            /* Another owner keeps its delivery and the controllers stay polled. */
            l->state = LINE_OFF;
            l->rows = 0;
            say("USB interrupts refused by VPICD, polling, IRQ ", line, "\n");
            return RDCU_IRQ_NONE;
        }
        flags = cpu_save_cli();
        l->handle = handle;
        l->state = LINE_VIRTUAL;
        cpu_restore(flags);
    }
    rdcu_vpicd_mask(l->handle);
    bit = 1UL << host->slot;
    flags = cpu_save_cli();
    if (l->state != LINE_VIRTUAL || !pic_masked(line)) {
        cpu_restore(flags);
        say("USB interrupts not masked by VPICD, polling, IRQ ", line, "\n");
        return RDCU_IRQ_NONE;
    }
    slot_ctl[host->slot] = ctl;
    slot_line[host->slot] = (unsigned char)(line + 1);
    l->handler |= bit;
    l->live |= bit;
    cpu_restore(flags);
    return RDCU_IRQ_LINE;
}

/* Work context, after RdcuCtlStart. A failed start leaves the handler
 * before RdcuCtlClose. A started controller is polled until every
 * controller on its line has started. One whose NONE does not prove its
 * masks may have lost its enables: it is polled for good, and its handler
 * stays until a later NONE does. */
void rdcu_irq_started(RDCU_HOST *host, RDCU_STATUS status)
{
    IRQ_LINE *l;
    u32 flags, bit;

    if (!host || host->slot >= RDCU_VXD_CONTROLLERS || !slot_line[host->slot])
        return;
    l = &lines[slot_line[host->slot] - 1];
    bit = 1UL << host->slot;
    if (status != RDCU_OK) {
        flags = cpu_save_cli();
        l->handler &= ~bit;
        l->live &= ~bit;
        slot_line[host->slot] = 0;
        slot_ctl[host->slot] = NULL;
        cpu_restore(flags);
        return;
    }
    status = RdcuCtlDelivery(slot_ctl[host->slot], RDCU_IRQ_NONE);
    flags = cpu_save_cli();
    l->live &= ~bit;
    if (status != RDCU_OK)
        l->polled |= bit;
    cpu_restore(flags);
}

void rdcu_irq_attach(RDCU_HOST *host, RDCU_CTL *ctl)
{
    if (!host || !ctl || host->slot >= RDCU_VXD_CONTROLLERS || host->row >= RDHO_PCI_MAX ||
        !slot_line[host->slot] || slot_ctl[host->slot] != ctl)
        return;
    lines[slot_line[host->slot] - 1].attached |= 1UL << host->row;
}

/* Any context. The physical mask request stays in force while the line
 * is virtualized (VDAG31.TXT, VPICD_Physically_Mask). A masked line
 * delivers nothing, so the poll path takes the interrupt entries at once;
 * the handler stays eligible until NONE. */
static void mask_line(IRQ_LINE *l)
{
    u32 flags = cpu_save_cli();

    rdcu_vpicd_mask(l->handle);
    l->state = LINE_MASKED;
    l->live = 0;
    cpu_restore(flags);
}

/* Until its end of interrupt the PIC gives no line of a lower priority either, so it is
 * sent once the line's controllers are off, or cut off from memory. Should one still
 * hold an open line, the next interrupt is kept in service again. */
static void end_owed(IRQ_LINE *l)
{
    u32 flags = cpu_save_cli();

    if (l->eoi_owed) {
        l->eoi_owed = 0;
        ++depth;
        rdcu_vpicd_eoi(l->handle);
        --depth;
    }
    cpu_restore(flags);
}

/* A slot leaves the handler only once NONE proves its source masks;
 * until then the handler stays connected and eligible. */
static void to_polling(IRQ_LINE *l, unsigned slot)
{
    u32 bit = 1UL << slot, flags;

    if (RdcuCtlDelivery(slot_ctl[slot], RDCU_IRQ_NONE) != RDCU_OK)
        return;
    flags = cpu_save_cli();
    l->live &= ~bit;
    l->polled &= ~bit;
    l->handler &= ~bit;
    cpu_restore(flags);
}

/* Every controller on the line started with LINE and is polled. */
static void connect(unsigned line)
{
    IRQ_LINE *l = &lines[line];
    u32 flags, bit, slots;
    unsigned s;

    /* Section 20.3: the handler list is published and the line unmasked
     * before any controller is switched on. */
    flags = cpu_save_cli();
    slots = l->handler;
    l->state = LINE_CONNECTED;
    cpu_restore(flags);
    say("USB interrupts on IRQ ", line, "\n");
    rdcu_vpicd_unmask(l->handle);
    for (s = 0; s < RDCU_VXD_CONTROLLERS; ++s) {
        bit = 1UL << s;
        if (!(slots & bit) || (l->polled & bit))
            continue;
        flags = cpu_save_cli();
        /* A dispatch since the unmask may have masked the line: the rest
         * stay polled and reconcile asks their NONE. */
        if (l->state != LINE_CONNECTED) {
            cpu_restore(flags);
            break;
        }
        l->live |= bit;
        cpu_restore(flags);
        if (RdcuCtlDelivery(slot_ctl[s], RDCU_IRQ_LINE) != RDCU_OK) {
            flags = cpu_save_cli();
            l->live &= ~bit;
            l->polled |= bit;
            cpu_restore(flags);
            to_polling(l, s);
        } else if (l->state != LINE_CONNECTED) {
            /* A dispatch masked the line while the core switched its source
             * on (the call needs IF set): off again now, else at reconcile. */
            to_polling(l, s);
        }
    }
}

void rdcu_irq_reconcile(void)
{
    unsigned line, s;

    /* The stop's DISCONNECT phase owns NONE while closing. */
    if (!clean_control() || rdcu_stop_pending())
        return;
    for (line = 0; line < RDCU_IRQ_LINES; ++line) {
        IRQ_LINE *l = &lines[line];
        u32 move;

        if (l->state == LINE_VIRTUAL && l->attached == l->rows) {
            connect(line);
            move = 0;       /* asked already */
        } else if (l->state == LINE_CONNECTED) {
            move = l->polled & l->handler;
        } else if (l->state == LINE_MASKED) {
            move = l->handler;
        } else {
            continue;
        }
        for (s = 0; s < RDCU_VXD_CONTROLLERS; ++s)
            if (move & (1UL << s))
                to_polling(l, s);
        if (l->state == LINE_CONNECTED && !l->handler)
            mask_line(l);
        if (l->state == LINE_MASKED && !l->told) {
            l->told = 1;
            say("USB interrupts given up, polling, IRQ ", line, "\n");
        }
    }
}

#ifdef RDCU_TEST_TRANSFER
static int dispatch(u32 handle);

int __cdecl rdcu_irq_dispatch(u32 handle)
{
    int taken;

    rdcu_if_enter();
#ifdef RDCU_TEST_HOLD
    if (++probe_entered - probe_left > probe_deepest)
        probe_deepest = probe_entered - probe_left;
#endif
    taken = dispatch(handle);
#ifdef RDCU_TEST_HOLD
    ++probe_left;
#endif
    rdcu_if_leave();
    return taken;
}

static int dispatch(u32 handle)
#else
int __cdecl rdcu_irq_dispatch(u32 handle)
#endif
{
    IRQ_LINE *l = NULL;
    unsigned line, s;
    int refused, claimed = 0;

    if (!handle)
        return 0;
    for (line = 0; line < RDCU_IRQ_LINES; ++line)
        if (lines[line].handle == handle) {
            l = &lines[line];
            break;
        }
    /* Not an owned dispatch: no EOI and no controller. */
    if (!l)
        return 0;
    ++depth;
    refused = l->state != LINE_CONNECTED || rdcu_stop_terminal() || ++l->burst >= RDCU_IRQ_BURST;
    for (s = 0; !refused && s < RDCU_VXD_CONTROLLERS; ++s)
        if ((l->handler & (1UL << s)) && RdcuCtlInterrupt(slot_ctl[s]))
            claimed = 1;
    if (claimed) {
        ++l->claims;
        l->unclaimed = 0;
    } else if (!refused && ++l->unclaimed >= RDCU_IRQ_UNCLAIMED) {
        refused = 1;
    }
    /* Before the EOI, so that an asserted level line cannot reenter. */
    if (refused) {
        mask_line(l);
        if (!pic_masked(line))
            pic_close(line);
        if (!pic_masked(line)) {
            /* The line cannot be closed. Without its EOI the PIC gives it no more, and the
             * pump comes to end USB; end_owed sends it then. */
            l->eoi_owed = 1;
            rdcu_stop_request(RDCU_E_FAILED);
            --depth;
            return 1;
        }
    }
    rdcu_vpicd_eoi(l->handle);
    --depth;
    return 1;
}

void rdcu_irq_settle(void)
{
    unsigned line;

    for (line = 0; line < RDCU_IRQ_LINES; ++line)
        if (lines[line].handle) {
            mask_line(&lines[line]);
            end_owed(&lines[line]);
        }
}

void rdcu_irq_poll(RDCU_CTL *ctl)
{
    unsigned s = 0;

    while (s < RDCU_VXD_CONTROLLERS && !(slot_line[s] && slot_ctl[s] == ctl))
        ++s;
    if (s == RDCU_VXD_CONTROLLERS) {
        (void)RdcuCtlInterrupt(ctl);
    } else {
        IRQ_LINE *l = &lines[slot_line[s] - 1];
        /* The handler's exclusion: no dispatch runs beside this call. */
        u32 flags = rdcv_lock();

        l->burst = 0;
        if (!(l->live & (1UL << s)))
            (void)RdcuCtlInterrupt(ctl);
        rdcv_unlock(flags);
    }
    /* Deferred service, its period and deadlines continue under LINE. */
    RdcuCtlDeferred(ctl);
}

void rdcu_irq_polled(RDCU_HOST *host)
{
    IRQ_LINE *l;
    u32 flags, bit;

    if (!host || host->slot >= RDCU_VXD_CONTROLLERS || !slot_line[host->slot])
        return;
    l = &lines[slot_line[host->slot] - 1];
    bit = 1UL << host->slot;
    flags = cpu_save_cli();
    if (l->handler & bit) {
        l->live &= ~bit;
        l->polled |= bit;
    }
    cpu_restore(flags);
}

RDCU_STATUS rdcu_irq_disconnect(RDCU_HOST *host)
{
    IRQ_LINE *l;
    u32 bit, flags, remaining;

    l = line_of(host);
    if (!l || host->slot >= RDCU_VXD_CONTROLLERS)
        return RDCU_OK;
    if (!clean_control())
        return RDCU_E_REFUSED;
    bit = 1UL << host->slot;
    flags = cpu_save_cli();
    l->live &= ~bit;
    l->polled &= ~bit;
    l->handler &= ~bit;
    remaining = l->handler;
    cpu_restore(flags);
    if (remaining)
        return RDCU_OK;
    mask_line(l);
    end_owed(l);
    if (slot_line[host->slot])
        say("USB interrupts served, ended: ", l->claims, "\n");
#ifdef RDCU_TEST_HOLD
    rdcu_hold_figure("RDIRQ ENTERED", probe_entered);
    rdcu_hold_figure("RDIRQ LEFT", probe_left);
    rdcu_hold_figure("RDIRQ DEEPEST", probe_deepest);
#endif
    return rdcu_irq_proved(host) ? RDCU_OK : RDCU_E_FAILED;
}

int rdcu_irq_proved(const RDCU_HOST *host)
{
    const IRQ_LINE *l = line_of(host);
    int proved;
    u32 flags;

    if (!l)
        return 1;
    flags = cpu_save_cli();
    proved = l->state == LINE_MASKED && !l->handler && pic_masked((unsigned)(l - lines));
    cpu_restore(flags);
    return proved;
}
