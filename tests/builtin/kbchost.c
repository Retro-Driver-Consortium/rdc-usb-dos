/* kbchost.c - rdc-winhid's kbc.c and rdculapk.c on the host, their port accesses given to
   the model of lapkbc.py. Test code, not a driver of this project; written new in
   rdc-usb-dos. */
#include <string.h>
#include "usb.h"

static u8 (*host_in)(u16);
static void (*host_out)(u16, u8);
static void (*host_delay)(u32);

u8 inb(u16 port) { return host_in(port); }
void outb(u16 port, u8 v) { host_out(port, v); }
void plat_udelay(u32 us) { host_delay(us); }
u32 irq_save(void) { return 0; }
void irq_restore(u32 flags) { (void)flags; }
int (*kbc_aux_frame_pending)(void);
void dos_aux_drop_frame(void) {}

#include "rdculapo.h"
#include "kbc.c"
#undef outb

#include "rdculapk.h"
struct kbk_shared host_shared;
#define KBK_PTR(lin) (&host_shared)
#include "rdculapk.c"

static void stray(u8 b) { (void)b; kbk_taken(); }

void host_init(u8 (*in)(u16), void (*out)(u16, u8), void (*delay)(u32))
{
    host_in = in;
    host_out = out;
    host_delay = delay;
}

/* kbc.c's statics as a fresh image has them */
void host_reset(void)
{
    rollback_pending = transaction_ccb_valid = reopen_pending = reopen_drain = 0;
    transaction_active = 0;
    kbd_nsave = ccb_nstage = 0;
    kbd_full = 0;
    kbc_stray = stray;
}

/* One call into the core: the device command c in a transaction of its own, as the DOS
   glue makes one.  -2: not taken, -1: refused or not answered, 0: acknowledged. */
int host_command(int c)
{
    u8 ccb;
    int r;

    if (!kbk_may_take()) return -2;
    if (kbc_cleanup_owed()) (void)kbc_retry_rollback();
    if (kbc_begin(&ccb)) return -1;
    r = aux_cmd((u8)c);
    if (!r) kbk_taken();
    kbc_end(ccb, 1);
    return r;
}
