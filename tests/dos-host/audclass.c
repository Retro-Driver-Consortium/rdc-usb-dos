/* DOS audio binding with a fake class and bridge. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdcuhost.h"
#include "rdcuclcb.h"
#include "rdcuclut.h"
#include "rdcuaubr.h"
#include "rdcuaumb.h"
#include "rdcuaudv.h"
#include "rdcuaud3.h"
#undef RDCU_E_IO
#undef RDCU_E_BUSY
#include "rdcuapi.h"
#include "rdcuini.h"

#define HCC_EHCI 2u
struct RdcuHost { u32 bdf, type; };
struct RdcuDev { RDCU_DEV_INFO info; };
struct RdcuClHost { RDCU_DEV *dev; };
struct RdcuClInst { unsigned input; };
struct RdcuClDev { unsigned unused; };
struct RdcuClPipe {
    RDCU_ISO_INFO info;
    RDCU_PIPE *Core;
    ULONG IsoInterval, IsoDoneMs;
    BOOLEAN IsoRefillOwed;
};
static ULONG clock_ms;
static u32 rdcu_ticks(void) { return 0; }

RDCU_STATUS RdcuClAcIsoInfo(RDCUCL_PIPE *pipe, RDCU_ISO_INFO *info, BOOLEAN observe)
{
    (void)observe;
    *info = pipe->info;
    return RDCU_OK;
}

ULONG RdcuSvcClockMs(void) { return clock_ms; }

RDCU_STATUS RdcuPipeIsoInfo(RDCU_PIPE *pipe, RDCU_ISO_INFO *info)
{
    return RdcuClAcIsoInfo((RDCUCL_PIPE *)pipe, info, FALSE);
}

#include "audtiming.inc"

static struct RdcuHost controller = { 0x123, HCC_EHCI };
static struct { struct RdcuHost *host; } rdcu_hcc_devs[] = { { &controller } };
static struct adev *devices[MAXADEV];
static unsigned pages, detached, forgotten;
static RDCU_AUBR_CFG opened_queue;
static int fail_allocate, fail_bridge, heap_room;
static unsigned heap_allocations;
static void *heap_block;
static ULONG midi_room, midi_sent, midi_delay, midi_wakes;
static UCHAR midi_bytes[RDCU_AUMB_QUEUE + 8];
static int midi_row_result, midi_fail_second;

static const char *audio_line = "";
static void rdcu_log(const char *line) { audio_line = line; }
/* the switches' word and /NOSND's bit, as src/dos/rdcutest.h has them */
static u32 rdcu_own;
#define RDCU_SW_NOSND 0x0040u
static char audio_log[256];
static unsigned audio_logs;

static void rdcu_logf(u32 level, const char *fmt, ...)
{
    va_list ap;
    (void)level;
    va_start(ap, fmt);
    vsnprintf(audio_log, sizeof(audio_log), fmt, ap);
    va_end(ap);
    audio_logs++;
}
static UCHAR rdcu_cls_dev_place(RDCU_DEV *dev) { return dev ? 0 : 0xFF; }

RDCU_STATUS RdcuDevInfo(RDCU_DEV *dev, RDCU_DEV_INFO *info)
{
    *info = dev->info;
    return RDCU_OK;
}
PVOID RdcuClMemAlloc(ULONG bytes)
{
    void *p = fail_allocate ? NULL : malloc(bytes);
    if (p && heap_room) {
        heap_allocations++;
        heap_block = p;
    } else if (p) {
        pages += (bytes + 4095) / 4096;
    }
    return p;
}
void RdcuClMemFree(PVOID p)
{
    if (p == heap_block) heap_block = NULL;
    else pages -= (midi_row_result ? sizeof(RDCU_AUMB) + 4095 : sizeof(RDCU_AUBR) + 4095) / 4096;
    free(p);
}
RDCU_DEV *RdcuClChDev(const RDCUCL_HOST *host) { return host->dev; }
RDCUCL_STATUS RdcuClDevControl(RDCUCL_DEV *dev, const UCHAR *setup, PVOID buf,
                              ULONG len, ULONG timeout, ULONG *read)
{
    (void)dev;
    (void)setup;
    (void)buf;
    (void)len;
    (void)timeout;
    (void)read;
    return RDCUCL_E_NOT_SUPPLIED;
}
void RdcuClUtCopy(PVOID to, const void *from, ULONG length) { memcpy(to, from, length); }
USHORT RdcuClUtGet16(const void *p)
{
    const u8 *b = p;
    return (USHORT)(b[0] | b[1] << 8);
}

static ULONG claims[8];

RDCUCL_STATUS RdcuClAcClaimInterfaces(RDCUCL_DEV *dev, const ULONG mask[8])
{
    (void)dev;
    memcpy(claims, mask, sizeof(claims));
    return RDCUCL_OK;
}

const UCHAR *RdcuClUtNextDesc(const UCHAR *d, const UCHAR *end)
{
    if (end - d < 2 || d[0] < 2 || end - d < d[0]) return NULL;
    d += d[0];
    return end - d >= 2 && d[0] >= 2 && end - d >= d[0] ? d : NULL;
}

unsigned int RdcuUacVersion(const UAC_BYTE *cfg, unsigned int len, unsigned int iface)
{
    (void)cfg;
    (void)len;
    (void)iface;
    return 2;
}
int RdcuUacFunction(const UAC_BYTE *cfg, unsigned int len, unsigned int iface,
                    unsigned int *control, unsigned int *count)
{
    (void)cfg;
    (void)len;
    *control = iface;
    *count = 4;
    return UAC_OK;
}
int RdcuUac3Function(const UAC_BYTE *cfg, unsigned int len, unsigned int iface, unsigned int *count)
{
    (void)cfg;
    (void)len;
    (void)iface;
    (void)count;
    return UAC_NO_AUDIO;
}
int RdcuUac1Parse(const unsigned char *cfg, unsigned int len, unsigned int iface,
                  int high, UAC1_DESC *result)
{
    (void)cfg;
    (void)len;
    (void)iface;
    (void)high;
    (void)result;
    return UAC1_BAD_DESCRIPTOR;
}

static RDCUCL_STATUS attach(RDCUCL_HOST *host, RDCUCL_DEV *dev, ULONG iface, RDCUCL_INST **inst)
{
    (void)host;
    (void)dev;
    (void)iface;
    *inst = calloc(1, sizeof(**inst));
    return *inst ? RDCUCL_OK : RDCUCL_E_NOMEM;
}
static void detach(RDCUCL_INST *inst) { detached++; free(inst); }
const RDCUCL_CLASS RdcuAuClass = { .Attach = attach, .Detach = detach };

const RDCUCL_CLASS RdcuMdClass = { .Attach = attach, .Detach = detach };

void RdcuMdGetInfo(RDCUCL_INST *inst, RDCUMD_INFO *info)
{
    (void)inst;
    memset(info, 0, sizeof(*info));
    info->Names = info->Outputs = 2;
    info->Inputs = 1;
}
BOOLEAN RdcuMdGetName(RDCUCL_INST *inst, ULONG port, unsigned short name[32])
{
    (void)inst;
    name[0] = (unsigned short)('A' + port);
    name[1] = 0;
    return TRUE;
}
RDCUCL_STATUS RdcuMdBind(RDCUCL_INST *inst, BOOLEAN input, ULONG port,
                        RDCUMD_NOTIFY notify, PVOID context)
{
    (void)inst; (void)input; (void)port; (void)notify; (void)context;
    return RDCUCL_OK;
}
RDCUCL_STATUS RdcuMdSetState(RDCUCL_INST *inst, BOOLEAN input, ULONG port, ULONG state)
{
    if (input) inst->input = state == RDCUMD_RUN ? 2 : 0;
    if (!input && port == 1 && state == RDCUMD_RUN && midi_fail_second)
        return RDCUCL_E_GONE;
    return RDCUCL_OK;
}
RDCUCL_STATUS RdcuMdWrite(RDCUCL_INST *inst, ULONG port, const UCHAR *bytes,
                         ULONG size, ULONG *used)
{
    (void)inst; (void)port;
    *used = size < midi_room ? size : midi_room;
    memcpy(midi_bytes + midi_sent, bytes, *used);
    midi_sent += *used;
    midi_room -= *used;
    return RDCUCL_OK;
}
RDCUCL_STATUS RdcuMdRead(RDCUCL_INST *inst, ULONG port, UCHAR *bytes,
                        ULONG size, ULONG *used)
{
    (void)port;
    *used = 0;
    while (size && inst->input) {
        bytes[(*used)++] = (UCHAR)(0xFA - inst->input--);
        size--;
    }
    return RDCUCL_OK;
}
u32 aeng_ms(void) { return 0; }
u32 aeng_att_cdb(u32 v) { return (65535UL - v) / 32; }
BOOLEAN RdcuClLogLine(const char *line) { (void)line; return TRUE; }
int adev_register(struct adev *a)
{
    int i;
    for (i = 0; i < MAXADEV && devices[i] != a && devices[i] != NULL; i++) {
    }
    if (i == MAXADEV) return -1;
    devices[i] = a;
    a->gone = 0;
    return i;
}
void aeng_remove(struct adev *a) { a->gone = 1; }

static const RDCUCL_CB_ROW *registered, *midi_row;
static const RDCUCL_CLASS *bound_midi;
static RDCUCL_INST *midi_instance;
static RDCUCL_HOST midi_host;
RDCUCL_STATUS RdcuClCbRegister(const RDCUCL_CB_ROW *row)
{
    if (row->SubClass == 3) midi_row = row;
    else registered = row;
    return RDCUCL_OK;
}
RDCUCL_STATUS RdcuClChAttach(const RDCUCL_CLASS *cls, ULONG flags, RDCU_HOST *host,
                            RDCU_DEV *dev, const UCHAR *iface, const UCHAR *end, RDCUCL_HOST **out)
{
    RDCUCL_DEV function;
    (void)flags;
    (void)host;
    if (iface[6] == 3) {
        bound_midi = cls;
        midi_host.dev = dev;
        return cls->Attach(&midi_host, &function, iface[2], &midi_instance);
    }
    (void)end;
    (void)out;
    return RDCUCL_OK;
}
void RdcuClChDetach(const RDCUCL_CLASS *cls, RDCU_DEV *dev);
void RdcuClChService(const RDCUCL_CLASS *cls) { (void)cls; }
void RdcuClChTick(const RDCUCL_CLASS *cls) { (void)cls; }
BOOLEAN RdcuClChHold(RDCUCL_HOST *host) { return host != NULL; }
void RdcuClChRelease(RDCUCL_HOST *host) { (void)host; }
void RdcuClWakeWork(RDCUCL_HOST *host) { if (host == &midi_host) midi_wakes++; }
void RdcuClTimerAt(RDCUCL_HOST *host, ULONG delay) { if (host == &midi_host) midi_delay = delay; }

void aeng_set(void *p, int c, u32 n) { memset(p, c, n); }
struct adev *adev_get(int i) { return i >= 0 && i < MAXADEV ? devices[i] : NULL; }
/* The engine's mute set through its mixer call, which also writes the
   master volume of a device with its own (rdcuauen.c, rdcuaubr.c). */
static unsigned engine_mute_calls;
int aeng_mix(int number, u32 ctl, int set, u32 value, u32 *ret)
{
    struct adev *a = devices[number];
    if (!set) return RDCU_E_BADFN;
    if (ctl == RDCU_MX_MUTE) engine_mute_calls++;
    if (ctl == RDCU_MX_MUTE) a->mute = (u8)value;
    else if (ctl == RDCU_MX_SRC) a->insrc = (u8)value;
    else a->vol[ctl] = value;
    *ret = value;
    return RDCU_E_OK;
}
void rdcu_audio_forget(int number) { forgotten |= 1u << number; }

RDCUCL_STATUS RdcuAuBrAttach(RDCU_AUBR *br, RDCUCL_INST *inst, const RDCU_AUBR_CFG *cfg,
                            const char *name, USHORT vid, USHORT pid, int *number)
{
    int i;
    if (fail_bridge) return RDCUCL_E_NOT_SUPPLIED;
    opened_queue = *cfg;
    if (cfg->TargetMs != 150 || cfg->GrowMs != 10) return RDCUCL_E_PARAM;
    for (i = 0; i < MAXADEV; i++)
        if (devices[i] == &br->Glue.Dev || devices[i] == NULL) break;
    if (i == MAXADEV) return RDCUCL_E_BUSY;
    devices[i] = &br->Glue.Dev;
    br->Audio = inst;
    devices[i]->index = *number = i;
    devices[i]->vid = vid;
    devices[i]->pid = pid;
    strcpy(devices[i]->name, name);
    devices[i]->gone = 0;
    /* as the engine does: full volume, owed to the device */
    devices[i]->vol[MX_MASTER] = br->Volume[0] = br->Volume[1] = 0xFFFFFFFFUL;
    br->VolumeOwed[0] = br->VolumeOwed[1] = TRUE;
    return RDCUCL_OK;
}
void RdcuAuBrDetach(RDCU_AUBR *br)
{
    br->Glue.Dev.gone = 1;
    br->Audio = NULL;
}
ULONG RdcuAuBrWork(RDCU_AUBR *br) { (void)br; return 0xFFFFFFFFUL; }
/* The device's own controls the binding sets: the last mute asked, and how many. */
static unsigned mute_sets;
static LONG mute_value = -1;
static RDCUCL_INST *mute_inst;
static unsigned volume_sets;
static LONG device_level[2] = { -15L * 65536L, -10L * 65536L };     /* as found */
static LONG device_right = 0;     /* added to the playback level of channel 1 */
static int device_right_fails;    /* channel 1's level cannot be read */
static unsigned capture_unmutes; /* the capture unit's mute switched off */
static LONG device_own_mute = 1;    /* the test device starts muted, as QEMU's usb-uac */
RDCUCL_STATUS RdcuAuClMixer(RDCUCL_INST *inst, ULONG capture, ULONG control,
                           LONG channel, ULONG set, LONG *value, UAC_VOL_RANGE *range)
{
    if (control == RDCUAU_CL_VOLUME && channel < 2 && capture < 2) {
        if (set) { volume_sets++; return RDCUCL_OK; }
        if (channel == 1 && !capture && device_right_fails) return RDCUCL_E_IO;
        *value = device_level[capture] + (!capture && channel == 1 ? device_right : 0);
        range->KsMin = -60L * 65536L;
        range->KsMax = 6L * 65536L;
        return RDCUCL_OK;
    }
    if (capture == 1 && control == RDCUAU_CL_MUTE && channel == -1 && set) {
        if (!*value) capture_unmutes++;
        return RDCUCL_OK;
    }
    if (capture || control != RDCUAU_CL_MUTE || channel != -1) return RDCUCL_E_PARAM;
    if (!set) {
        *value = device_own_mute;
        return RDCUCL_OK;
    }
    mute_sets++;
    mute_value = *value;
    mute_inst = inst;
    return RDCUCL_OK;
}

static struct aud_ring_slot {
    u16 handle, frame, size;
    u32 addr;
    u8 dev, gone, running, warned;
} aud_pending, aud_rings[2];

static unsigned busy[2];
static unsigned open_status;

int aeng_busy(struct adev *a, int dir) { return (busy[a->index] >> dir) & 1; }
static void aud_reap(void) {}
static void *aud_ring_open(u32 addr, struct aud_ring_slot *slot)
{
    slot->addr = addr;
    return slot;
}
static int aud_cursors(void *ring, u16 size, u16 frame)
{
    (void)ring; (void)size; (void)frame;
    return 1;
}
static unsigned short rdcu_api_call(struct rdcu_apireq *r, void *ring)
{
    unsigned dev = r->arg0 & 0xFF;
    (void)ring;
    r->retlen = dev + 1;
    if (open_status == RDCU_E_OK)
        busy[dev] |= 1U << ((r->arg0 >> 8) & 1);
    return open_status;
}

#include "audclass.inc"

void RdcuClChDetach(const RDCUCL_CLASS *cls, RDCU_DEV *dev)
{
    unsigned i;
    if (cls == bound_midi && midi_instance != NULL && dev == midi_host.dev) {
        cls->Detach(midi_instance);
        midi_instance = NULL;
        return;
    }
    for (i = 0; i < MAXADEV; i++)
        if (audio_slots[i].device == dev) cls->Detach(audio_slots[i].bridge->Audio);
}

static int failures;
static void check(const char *label, int ok)
{
    if (!ok) {
        puts(label);
        failures++;
    }
}

static void midi_cases(RDCU_DEV *dev, const UCHAR *iface)
{
    struct adev *first, *second;
    UCHAR input;
    UCHAR sysex[RDCU_AUMB_QUEUE + 1];
    const UCHAR note[] = { 0x90, 60, 100 };

    midi_row_result = 1;
    memset(devices, 0, sizeof(devices));
    check("MIDIStreaming row registered", midi_row && midi_row->Class == 1);
    if (!midi_row) return;
    midi_fail_second = 1;
    check("failure after one MIDI port retains its gone entry",
          midi_row->Attach(&controller, dev, iface, iface + 9) == RDCUCL_E_GONE &&
          adev_get(0) && adev_get(0)->gone && pages != 0);
    midi_instance = NULL;
    midi_fail_second = 0;
    if (midi_row->Attach(&controller, dev, iface, iface + 9) != RDCUCL_OK) {
        check("MIDI class attach", 0);
        return;
    }
    first = adev_get(0);
    second = adev_get(1);
    check("two MIDI-only devices with paired directions and names",
          first && second && first->caps == (WINAC_MIDI | WINAC_MIDIIN) &&
          second->caps == WINAC_MIDI && !first->out.rate && !first->in.rate &&
          !strcmp(first->name, "A") && !strcmp(second->name, "B"));
    if (!first || !first->ops->midi || !first->ops->midiin) return;
    memset(sysex, 0x7D, sizeof(sysex));
    sysex[0] = 0xF0;
    sysex[sizeof(sysex) - 2] = 0xF7;
    check("oversize SysEx rejected whole",
          first->ops->midi(first, sysex, sizeof(sysex)) == 2 && midi_sent == 0);
    check("one queue-sized SysEx taken, whole next message refused",
          first->ops->midi(first, sysex, sizeof(sysex) - 1) == 0 &&
          first->ops->midi(first, note, sizeof(note)) == 1 && midi_sent == 0);
    midi_row->Service();
    check("MIDI back pressure asks the worker for a timed pass", midi_delay == RDCU_AUMB_POLL_MS);
    midi_room = 4;
    midi_row->Service();
    check("MIDI drain progress wakes the worker", midi_wakes != 0);
    midi_room = RDCU_AUMB_QUEUE - 4;
    midi_row->Service();
    check("worker drains only the accepted bytes once",
          midi_sent == RDCU_AUMB_QUEUE && !memcmp(midi_bytes, sysex, midi_sent));
    check("input open parks its work", first->ops->midiin(first, NULL, 0, 1) == 0 &&
          first->ops->midiin(first, &input, 1, 0) == -1);
    midi_row->Service();
    check("first input reader takes the first byte",
          first->ops->midiin(first, &input, 1, 0) == 1 && input == 0xF8);
    check("second reader shares the same input queue",
          first->ops->midiin(first, &input, 1, 0) == 1 && input == 0xF9);
    check("input closes", first->ops->midiin(first, NULL, 0, 2) == 0);
    midi_row->Service();
    check("closed input yields no bytes", first->ops->midiin(first, &input, 1, 0) == -1);
    check("queue bytes before removal", first->ops->midi(first, note, sizeof(note)) == 0);
    rdcu_audio_unbind();
    check("removal marks both ports gone", first->gone && second->gone && midi_instance == NULL);
    midi_room = sizeof(note);
    midi_row->Service();
    check("removal drops pending bytes", midi_sent == RDCU_AUMB_QUEUE);
    check("reattach keeps MIDI numbers",
          midi_row->Attach(&controller, dev, iface, iface + 9) == RDCUCL_OK &&
          adev_get(0) == first && adev_get(1) == second && !first->gone && !second->gone);
    midi_row->Service();
    check("no queued bytes replayed on return", midi_sent == RDCU_AUMB_QUEUE);
    check("short message sent after return",
          !first->gone && first->ops->midi && first->ops->midi(first, note, sizeof(note)) == 0 &&
          midi_sent == RDCU_AUMB_QUEUE + sizeof(note) &&
          !memcmp(midi_bytes + RDCU_AUMB_QUEUE, note, sizeof(note)));
    rdcu_audio_unbind();
    memset(devices, 0, sizeof(devices));
    rdcu_audio_release();
    check("MIDI bridge released after engine shutdown", pages == 0);
}

int main(void)
{
    RDCU_DEV dev = { 0 }, different = { 0 };
    RDCUCL_HOST host, second;
    RDCUCL_DEV function;
    RDCUCL_INST *inst = NULL, *other = NULL;
    struct rdcu_volrec saved = { 0 };
    struct adev *first;
    RDCU_AUBR_CFG first_queue, second_queue;
    unsigned i, charge = (sizeof(RDCU_AUBR) + 4095) / 4096;
    const unsigned char serial[] = { 4, 3, 'A', 0 };

    const unsigned char config[] = {
        9, 2, 54, 0, 5, 1, 0, 0x80, 50,
        9, 4, 0, 0, 0, 1, 1, 0x20, 0,
        9, 4, 1, 0, 0, 1, 2, 0x20, 0,
        9, 4, 2, 0, 0, 1, 2, 0x20, 0,
        9, 4, 3, 0, 0, 1, 3, 0x20, 0,
        9, 4, 4, 0, 0, 1, 2, 0x20, 0,
    };

    audio_register();
    check("audio row registered", registered != NULL && registered->Class == 1 && registered->SubClass == 1);
    rdcu_own = RDCU_SW_NOSND;
    check("sound left out: the audio device is declined with its line",
          audio_offer(NULL, NULL, NULL, NULL) == RDCUCL_CB_DECLINED && strstr(audio_line, "left out"));
    audio_line = "";
    check("sound left out: the MIDI device is declined with its line",
          midi_offer(NULL, NULL, NULL, NULL) == RDCUCL_CB_DECLINED && strstr(audio_line, "left out"));
    rdcu_own = 0;
    dev.info.Device[8] = 0x12;
    dev.info.Device[10] = 0x34;
    dev.info.Port = 1;
    dev.info.Speed = RDCU_SPEED_FULL;
    dev.info.Config = config;
    dev.info.ConfigLength = sizeof(config);
    different = dev;
    different.info.Port = 2;
    host.dev = &dev;
    second.dev = &different;
    saved.key = rdcu_ini_crc(0x00120034UL, (const unsigned char *)"USB Audio", 9);
    for (i = 0; i < RDCU_MX_COUNT; i++) saved.vol[i] = i + 1;
    saved.insrc = RDCU_AS_LINE;
    saved.mute = 1;
    rdcu_ini_store(&saved);

    fail_allocate = 1;
    check("low pool has no partial instance", AudioClass.Attach(&host, &function, 0, &inst) == RDCUCL_E_NOMEM &&
          pages == 0 && inst == NULL && detached == 0);
    fail_allocate = 0;
    fail_bridge = 1;
    heap_room = 1;
    check("failed bridge releases function and pages", AudioClass.Attach(&host, &function, 0, &inst) ==
          RDCUCL_E_NOT_SUPPLIED && pages == 0 && detached == 1);
    check("failed bridge returns the first heap allocation", heap_allocations == 1 && heap_block == NULL);
    fail_bridge = 0;
    heap_room = 0;
    if (AudioClass.Attach(&host, &function, 0, &inst) != RDCUCL_OK) return 1;
    check("full-speed EHCI queue capped at 128 ms before allocation",
          opened_queue.LimitMs == 128 && opened_queue.Admit != NULL);
    if (opened_queue.Admit != NULL) {
        static RDCUCL_PIPE data = { { 0, 0, 8, 128, 192, 2, 900, 1024, 900, 0 } };
        static RDCUCL_PIPE feedback = { { 0, 0, 8, 128, 4, 2, 900, 1024, 900, 0 } };
        static RDCUAU_ES_PLAN plan = { 16, 16000, 8, 8, 3072, 24640, 1, 192, 0, &data, &feedback };
        check("128 ms split pipe starts with separate feedback",
              opened_queue.Admit(opened_queue.AdmitContext, 0, &plan) == RDCUCL_OK);
        check("DOS admission leaves the queue and growth limit unchanged",
              plan.Queue == 8 && plan.QueueMax == 8);
        check("accepted admission is silent", audio_logs == 0);
        {
            /* A high-speed stream served every 125 us, on the grants of the
               pinned cores at 320 ms (record 0063, sections 15 and 16). */
            static RDCUCL_PIPE fast = { { 0, 2, 1, 2048, 576, 2, 900, 1024, 900, 0 } };
            static RDCUAU_ES_PLAN fast_plan = { 32, 4000, 32, 32, 18432, 0, 1, 576, 1, &fast, NULL };
            check("EHCI's deep ring admits a 125 us stream",
                  opened_queue.Admit(opened_queue.AdmitContext, 1, &fast_plan) == RDCUCL_OK);
            fast.info.MaxPackets = 128;
            fast.info.Flags = 0;
            check("EHCI's usual ring refuses a 125 us stream",
                  opened_queue.Admit(opened_queue.AdmitContext, 1, &fast_plan) != RDCUCL_OK);
            fast.info.MaxPackets = 510;
            fast.info.Flags = RDCU_ISOF_MOVES;
            check("xHCI's grant refuses a 125 us stream, logged once for both",
                  opened_queue.Admit(opened_queue.AdmitContext, 1, &fast_plan) != RDCUCL_OK &&
                  audio_logs == 1 && strstr(audio_log, "(queue growth)") != NULL);
            /* 44.1 kHz stereo in 180-byte packets plans 21 transfers of 16
               packets, one more than the full-speed grant holds. */
            {
                static RDCUCL_PIPE full = { { 0, 2, 8, 328, 180, 2, 900, 1024, 900, 0 } };
                static RDCUAU_ES_PLAN full_plan = { 16, 16000, 10, 21, 2880, 0, 1, 180, 0, &full, NULL };
                check("the full-speed grant keeps the queue and cuts its growth",
                      opened_queue.Admit(opened_queue.AdmitContext, 1, &full_plan) == RDCUCL_OK &&
                      full_plan.Queue == 10 && full_plan.QueueMax == 20);
                /* On xHCI a 9,408-byte transfer crosses two pages: 18 TRBs a
                   transfer, so 18 transfers in 328, not 20. */
                full.info.Flags = RDCU_ISOF_MOVES;
                full.info.MaxPacketBytes = 588;
                full_plan.QueueMax = 21;
                full_plan.TransferBytes = 9408;
                full_plan.Capacity = 588;
                check("xHCI counts a page crossing against the grant",
                      opened_queue.Admit(opened_queue.AdmitContext, 1, &full_plan) == RDCUCL_OK &&
                      full_plan.Queue == 10 && full_plan.QueueMax == 18);
            }
            /* 192 kHz 16-bit stereo in 100-byte packets: 19 transfers, 76 ms,
               on EHCI's deep ring, against the 93 ms startup estimate. */
            {
                static RDCUAU_ES_PLAN large_plan = { 32, 4000, 19, 19, 3200, 0, 1, 100, 1, &fast, NULL };
                fast.info.MaxPackets = 2048;
                fast.info.Flags = 0;
                check("76 ms at 125 us is refused for its timing",
                      opened_queue.Admit(opened_queue.AdmitContext, 1, &large_plan) != RDCUCL_OK &&
                      strstr(audio_log, "(timing headroom). Queue 76 ms") != NULL);
            }
            audio_slots[0].refused[1] = 0;
            audio_logs = 0;
        }
        plan.QueueMax = 9;
        check("room to grow past the grant is cut, not refused",
              opened_queue.Admit(opened_queue.AdmitContext, 0, &plan) == RDCUCL_OK &&
              plan.Queue == 8 && plan.QueueMax == 8);
        data.info.MaxPackets = 127;
        check("a queue past the grant is refused",
              opened_queue.Admit(opened_queue.AdmitContext, 0, &plan) != RDCUCL_OK);
        check("growth refusal logs estimated timing", audio_logs == 1 &&
              !strcmp(audio_log, "dos: USB audio start refused (queue growth). Queue 128 ms, "
                      "restart lead 8 ms, refill 2 ms, service lateness 93 ms (estimate).\n"));
        clock_ms += 1000;
        check("the retry of a refused start is refused silently",
              opened_queue.Admit(opened_queue.AdmitContext, 0, &plan) != RDCUCL_OK && audio_logs == 1);
        clock_ms += 3000;
        check("a late retry still belongs to the same stream",
              opened_queue.Admit(opened_queue.AdmitContext, 0, &plan) != RDCUCL_OK && audio_logs == 1);
        data.info.MaxPackets = 128;
        data.info.MaxPacketBytes = 191;
        check("undersized packet capacity is refused",
              opened_queue.Admit(opened_queue.AdmitContext, 0, &plan) != RDCUCL_OK);
        check("a different reason logs without rearming", audio_logs == 2 &&
              audio_slots[0].refused[0] == 1 && strstr(audio_log, "(data pipe)") != NULL);
        check("retry of the new reason stays silent",
              opened_queue.Admit(opened_queue.AdmitContext, 0, &plan) != RDCUCL_OK && audio_logs == 2);
        data.info.MaxPacketBytes = 192;
        check("successful admission clears a previous refusal",
              opened_queue.Admit(opened_queue.AdmitContext, 0, &plan) == RDCUCL_OK);
        {
            RDCU_XFER completed = { 0 };
            ULONG late, refill;

            RdcuClAcIsoTiming(&late, &refill);
            check("startup timing estimate", late == 93 && refill == 2);
            data.Core = (RDCU_PIPE *)&data;
            data.IsoInterval = 8;
            completed.PacketCount = 1;
            data.info.Frame = 4;
            AdIsoServiced(&data, &completed);
            RdcuClAcIsoTiming(&late, &refill);
            check("first reading replaces the estimate", late == 4);
            data.info.Frame = 118;
            AdIsoServiced(&data, &completed);
            clock_ms += 3000;
            data.IsoDoneMs = clock_ms;
            data.info.Lead = 27;        /* 128 - 33 - 2: the estimate's 93 */
            check("timing bound itself is refused",
                  opened_queue.Admit(opened_queue.AdmitContext, 0, &plan) != RDCUCL_OK);
            check("timing refusal logs measured timing", audio_logs == 3 &&
                  !strcmp(audio_log, "dos: USB audio start refused (timing headroom). Queue 128 ms, "
                          "restart lead 33 ms, refill 2 ms, service lateness 93 ms (measured).\n"));
            data.info.Lead = 2;
            data.info.Frame = 1;
            AdIsoServiced(&data, &completed);
            RdcuClAcIsoTiming(&late, &refill);
            check("late maximum survives a faster completion", late == 118);
            check("a measured lateness does not refuse a later start",
                  opened_queue.Admit(opened_queue.AdmitContext, 0, &plan) == RDCUCL_OK);
            check("pass lateness retains its peak after a faster completion", RdcuClAcIsoPassLate == 118);
            clock_ms += 11;
            fixture_refill(&data);
            AdIsoServiced(&data, &completed);
            clock_ms++;
            fixture_refill(&data);
            RdcuClAcIsoTiming(&late, &refill);
            check("refill maximum survives a faster refill", refill == 11);
            /* played, idle ten seconds with no service, played again */
            AdIsoServiced(&data, &completed);
            clock_ms += 10000;
            fixture_refill(&data);
            RdcuClAcIsoTiming(&late, &refill);
            check("the idle time is read as a slow refill", refill >= 10000);
            check("a start after a long idle time is admitted",
                  opened_queue.Admit(opened_queue.AdmitContext, 0, &plan) == RDCUCL_OK);
        }
    }
    first_queue = opened_queue;
    first = adev_get(0);
    check("claims both streaming interfaces and leaves MIDI and the next function",
          claims[0] == ((1UL << 1) | (1UL << 2)));
    printf("audio bridge %lu bytes and %u pages, MIDI bridge %lu bytes\n",
           (unsigned long)sizeof(RDCU_AUBR), charge, (unsigned long)sizeof(RDCU_AUMB));
    check("the entire bridge is charged by pages", pages == charge && charge > 32);
    check("restore mixer settings on first arrival", first && first->vol[5] == 6 &&
          first->insrc == RDCU_AS_LINE && first->mute == 1);
    check("a saved mute stays", mute_sets == 1 && mute_value == 1);
    check("the device's volume is not written at arrival", !volume_sets &&
          !audio_slots[0].bridge->VolumeOwed[0] && !audio_slots[0].bridge->VolumeOwed[1]);
    rdcu_audio_mute(0, 0);
    check("a mute the user sets reaches the device's own control", mute_sets == 2 && mute_value == 0 &&
          mute_inst == inst);
    rdcu_audio_mute(5, 1);
    check("a mute for another device leaves this one", mute_sets == 2 && mute_value == 0);
    saved.mute = 0;
    saved.vol[5] = 7;
    rdcu_ini_store(&saved);
    audio_restore_present();
    check("records set apply to a present device and its own mute", first->vol[5] == 7 && first->mute == 0 &&
          mute_sets == 3 && mute_value == 0);
    audio_restore_present();
    check("a record the engine already holds leaves the device", mute_sets == 3);
    saved.mute = 1;
    saved.vol[5] = 100;
    rdcu_ini_store(&saved);
    audio_slots[0].refused[0] = audio_slots[0].refused[1] = 1;
    AudioClass.Detach(inst);
    check("detach clears both refusal latches", !audio_slots[0].refused[0] && !audio_slots[0].refused[1]);
    check("detach marks the reserved device gone", first->gone && forgotten == 1 && pages == charge);
    if (AudioClass.Attach(&second, &function, 0, &other) != RDCUCL_OK) return 1;
    check("another port cannot acquire the reserved number", adev_get(0) == first && first->gone &&
          adev_get(1) != NULL && pages == charge * 2);
    {
        unsigned k;
        for (k = 0; k < MAXADEV && !(audio_slots[k].bridge && audio_slots[k].bridge->Glue.Dev.index == 1); k++) ;
        if (k < MAXADEV && adev_get(1) != NULL) {
            struct audio_slot *s = &audio_slots[k];
            struct adev *a = adev_get(1);
            unsigned sets = mute_sets, calls = engine_mute_calls;

            /* -15 dB and -10 dB as found: shown, not written */
            s->bridge->VolumeOwed[0] = s->bridge->VolumeOwed[1] = TRUE;
            audio_level_keep(s, 1);
            check("the engine shows the device's level",
                  a->vol[MX_MASTER] == audio_linear(1500) * 0x10001UL &&
                  a->vol[MX_INGAIN] == audio_linear(1000) * 0x10001UL);
            check("a level the device has is not written",
                  !s->bridge->VolumeOwed[0] && !s->bridge->VolumeOwed[1]);
            device_right = -3L * 65536L;
            audio_level_keep(s, 1);
            check("channels that differ are shown as the quieter one",
                  !s->bridge->VolumeOwed[0] && a->vol[MX_MASTER] == audio_linear(1800) * 0x10001UL);
            device_right = 0;
            device_right_fails = 1;
            audio_level_keep(s, 1);
            check("a channel that cannot be read counts as the quietest",
                  !s->bridge->VolumeOwed[0] && a->vol[MX_MASTER] == 0x00010001UL);
            device_right_fails = 0;
            device_level[0] = -60L * 65536L;
            audio_level_keep(s, 1);
            check("a device at its least is left there",
                  !s->bridge->VolumeOwed[0] && a->vol[MX_MASTER] == audio_linear(6000) * 0x10001UL);
            device_level[0] = -15L * 65536L;
            a->mute = 0;
            audio_unmute(s, 1);
            check("a device without a saved mute is unmuted", mute_sets == sets + 1 && mute_value == 0);
            a->mute = 1;
            audio_unmute(s, 1);
            check("a muted record leaves the device muted", mute_sets == sets + 1 &&
                  engine_mute_calls == calls);
        }
    }
    second_queue = opened_queue;
    saved.vol[5] = 100;
    rdcu_ini_store(&saved);
    audio_slots[0].refused[0] = 1;
    if (AudioClass.Attach(&host, &function, 0, &inst) != RDCUCL_OK) return 1;
    check("return retains the number and restores saved settings", adev_get(0) == first && !first->gone &&
          first->vol[5] == 100 && pages == charge * 2);
    {
        static RDCUCL_PIPE data = { { 0, 0, 8, 512, 192, 2, 900, 1024, 900, 0 } };
        static RDCUAU_ES_PLAN plan = { 16, 16000, 10, 10, 3072, 24640, 1, 192, 0, &data, NULL };
        static struct rdcu_apireq req = { 0 };

        audio_logs = 0;
        data.info.MaxPacketBytes = 191;
        check("reattach clears the output latch",
              first_queue.Admit(first_queue.AdmitContext, 0, &plan) != RDCUCL_OK && audio_logs == 1);
        check("input has its own refusal latch",
              first_queue.Admit(first_queue.AdmitContext, 1, &plan) != RDCUCL_OK && audio_logs == 2);
        check("another device has its own refusal latch",
              second_queue.Admit(second_queue.AdmitContext, 1, &plan) != RDCUCL_OK && audio_logs == 3);
        data.info.MaxPacketBytes = 192;
        check("input admission succeeds",
              first_queue.Admit(first_queue.AdmitContext, 1, &plan) == RDCUCL_OK);
        data.info.MaxPacketBytes = 191;
        check("input success keeps output refused",
              first_queue.Admit(first_queue.AdmitContext, 0, &plan) != RDCUCL_OK && audio_logs == 3);
        check("input success keeps the other device refused",
              second_queue.Admit(second_queue.AdmitContext, 1, &plan) != RDCUCL_OK && audio_logs == 3);
        check("input failure logs again after success",
              first_queue.Admit(first_queue.AdmitContext, 1, &plan) != RDCUCL_OK && audio_logs == 4);

        check("other direction can refuse on the device to be reopened",
              second_queue.Admit(second_queue.AdmitContext, 0, &plan) != RDCUCL_OK && audio_logs == 5);
        req.fn = RDCU_FN_AUD_OPEN;
        req.arg0 = 0x101;
        req.buf = 1;
        open_status = RDCU_E_BUSY;
        check("failed open leaves the latch armed",
              aud_serve(&req) == RDCU_E_BUSY &&
              second_queue.Admit(second_queue.AdmitContext, 1, &plan) != RDCUCL_OK && audio_logs == 5);
        open_status = RDCU_E_OK;
        check("idle reopen logs another refusal",
              aud_serve(&req) == RDCU_E_OK &&
              second_queue.Admit(second_queue.AdmitContext, 1, &plan) != RDCUCL_OK && audio_logs == 6);
        check("another owner keeps the latch armed",
              aud_serve(&req) == RDCU_E_OK &&
              second_queue.Admit(second_queue.AdmitContext, 1, &plan) != RDCUCL_OK && audio_logs == 6);
        check("reopen leaves the other device armed",
              first_queue.Admit(first_queue.AdmitContext, 1, &plan) != RDCUCL_OK && audio_logs == 6);

        check("reopen leaves the other direction armed",
              second_queue.Admit(second_queue.AdmitContext, 0, &plan) != RDCUCL_OK && audio_logs == 6);

        AudioClass.Detach(inst);
        audio_slots[0].refused[1] = 1;
        if (AudioClass.Attach(&host, &function, 0, &inst) != RDCUCL_OK) return 1;
        check("reattach clears the input latch",
              opened_queue.Admit(opened_queue.AdmitContext, 1, &plan) != RDCUCL_OK && audio_logs == 7);
    }
    rdcu_audio_unbind();
    check("unbind marks both devices gone", forgotten == 3);
    rdcu_audio_release();
    check("engine shutdown can return all bridge pages", pages == 0);

    dev.info.Serial = serial;
    dev.info.SerialLength = sizeof(serial);
    different.info.Serial = serial;
    different.info.SerialLength = sizeof(serial);
    {
        struct audio_identity a = { 0 }, b = { 0 };
        check("serial identity survives a port change",
              audio_identity(&a, &dev, &dev.info, 0) &&
              audio_identity(&b, &different, &different.info, 0) && audio_same(&a, &b));
        b.iface++;
        check("two functions have distinct identities", !audio_same(&a, &b));
    }
    midi_cases(&dev, config + 36);
    {
        /* a saved record that says not muted, then a device with no record */
        unsigned sets, writes, turn, captures;

        dev.info.SerialLength = 0;
        saved.mute = 0;
        rdcu_ini_store(&saved);
        sets = mute_sets;
        if (AudioClass.Attach(&host, &function, 0, &inst) != RDCUCL_OK) return 1;
        check("an arrival with a saved mute off switches the mute off once", mute_sets == sets + 1 && mute_value == 0);
        AudioClass.Detach(inst);
        dev.info.Device[8] = 0x56;
        for (turn = 0; turn < 2; turn++) {
            sets = mute_sets;
            writes = volume_sets;
            captures = capture_unmutes;
            if (AudioClass.Attach(&host, &function, 0, &inst) != RDCUCL_OK) return 1;
            check("an arrival without a record switches the mute off once and writes no volume",
                  mute_sets == sets + 1 && mute_value == 0 && volume_sets == writes);
            check("an arrival switches the capture mute off once", capture_unmutes == captures + 1);
            AudioClass.Detach(inst);
        }
    }
    return failures != 0;
}
