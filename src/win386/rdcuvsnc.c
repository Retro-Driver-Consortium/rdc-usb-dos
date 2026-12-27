/* rdcuvsnc.c - the class side of the enhanced mode sound and MIDI part
   (design record 0035, section 15): the DOS host's binding of the audio and
   MIDI classes (src/adapt/rdcuaubd.inc) with this host's hooks. The rows it
   registers are served and ticked by the driver's own passes over the rows.

   No system header, no C library. */
#include "rdcuhost.h"
#include "rdcuclcb.h"
#include "rdcuclut.h"
#include "rdcuaubr.h"
#include "rdcuaumb.h"
#include "rdcuaudv.h"
#include "rdcuaud3.h"
#include "rdcuauen.h"
#include "rdcuvsnc.h"

/* the class side's (rdc-usb-function-drivers), and the driver's own call for a
   device's controller (src/vxd/rdcuvcls.c) */
int rdcu_cls_dev_bdf(RDCU_DEV *d, RDCU_U32 *bdf);

void (*rdcu_audio_open_idle)(int dev, int dir);

static void aud_refused(const char *what, ULONG held, ULONG restart, ULONG refill, ULONG late)
{
    (void)what;
    (void)held;
    (void)restart;
    (void)refill;
    (void)late;
    rdcu_vsnd_log("USB audio start refused\n");
}

static void aud_row_refused(void)
{
    rdcu_vsnd_log("audio: class row unavailable\n");
}

/* A full-speed device behind a hub may be behind a transaction translator,
   whose isochronous pipe holds 128 packets on EHCI: the queue is held to that
   on every controller here. */
static int aud_split(RDCU_DEV *d, const RDCU_DEV_INFO *di)
{
    (void)d;
    return di->Parent != NULL;
}

static int aud_bdf(RDCU_DEV *d, u32 *bdf)
{
    RDCU_U32 found;

    if (!rdcu_cls_dev_bdf(d, &found)) return 0;
    *bdf = found;
    return 1;
}

static u32 aud_ticks(void)
{
    return 0;
}

/* With /NOSND this part is not started at all (rdcuvpart.c). */
static int aud_left_out(const char *line)
{
    (void)line;
    return 0;
}

/* the binding's two tables of devices are in the part's block of pages too
   (rdcuvaen.c) */
#define audio_slots (*rdcu_p_audio_slots)
#define midi_slots  (*rdcu_p_midi_slots)
#include "rdcuaubd.inc"

#define SPAN(x) ((sizeof(x) + 7UL) & ~7UL)

unsigned long rdcu_vaen_bytes(void);
char *rdcu_vaen_bind(char *at);
unsigned long rdcu_vasy_bytes(void);
char *rdcu_vasy_bind(char *at);

typedef char rdcu_vsnc_slots_fit[SPAN(audio_slots) + SPAN(midi_slots) <= RDCU_VSND_SLOTS_BYTES ? 1 : -1];

unsigned long rdcu_vsnd_mem_bytes(void)
{
    return SPAN(audio_slots) + SPAN(midi_slots) + rdcu_vaen_bytes() + rdcu_vasy_bytes();
}

/* mem: rdcu_vsnd_mem_bytes() of zeroed memory, before the engine is started. */
void rdcu_vsnd_mem_bind(void *mem)
{
    char *at = mem;

    rdcu_p_audio_slots = (void *)at;
    at += SPAN(audio_slots);
    rdcu_p_midi_slots = (void *)at;
    at += SPAN(midi_slots);
    (void)rdcu_vasy_bind(rdcu_vaen_bind(at));
}

/* No settings are kept yet: a device keeps its own. A stream of a device that
   left is the engine's to mark. */
void rdcu_audio_restore(int number)
{
    (void)number;
}

void rdcu_audio_forget(int number)
{
    (void)number;
}

void rdcu_api_audsave(unsigned long dev)
{
    (void)dev;
}

int rdcu_vsnd_bind(void)
{
    return audio_register();
}

void rdcu_vsnd_unbind(void)
{
    rdcu_audio_unbind();
}

void rdcu_vsnd_release(void)
{
    rdcu_audio_release();
}

void rdcu_vsnd_open_idle(int dev, int dir)
{
    if (rdcu_audio_open_idle) rdcu_audio_open_idle(dev, dir);
}
