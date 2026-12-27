/* rdcusndbb.c - the base's side of the sound and MIDI part (design record 0055,
   section 6): the table of entries with its stubs, the functions the base
   calls, each through the table, and the table's loading. A stub answers as the engine does with no
   device: not there.

   Written new in rdc-usb-dos; not from WINUSB. */
#include "rdcusndbp.h"

/* the class tables of the part, by address; with the part out a table of
   nothing, which the registration copies and no offer reaches (the offers are
   declined under /NOSND, rdcuaubd.inc) */
static const RDCUCL_CLASS noclass;
const RDCUCL_CLASS *rdcu_snd_auclass = &noclass;
const RDCUCL_CLASS *rdcu_snd_mdclass = &noclass;

static RDCUCL_STATUS stub_RdcuAuBrAttach(RDCU_AUBR *br, RDCUCL_INST *audio, const RDCU_AUBR_CFG *cfg, const char *name, USHORT vid, USHORT pid, int *number)
{
    (void)br;
    (void)audio;
    (void)cfg;
    (void)name;
    (void)vid;
    (void)pid;
    (void)number;
    return RDCUCL_E_PARAM;
}

static void stub_RdcuAuBrDetach(RDCU_AUBR *br)
{
    (void)br;
}

static ULONG stub_RdcuAuBrWork(RDCU_AUBR *br)
{
    (void)br;
    return 0xFFFFFFFFUL;
}

static RDCUCL_STATUS stub_RdcuAuClMixer(RDCUCL_INST *inst, ULONG capture, ULONG control, LONG channel, ULONG set, LONG *value, UAC_VOL_RANGE *range)
{
    (void)inst;
    (void)capture;
    (void)control;
    (void)channel;
    (void)set;
    (void)value;
    (void)range;
    return RDCUCL_E_PARAM;
}

static RDCUCL_STATUS stub_RdcuAuMbAttach(RDCU_AUMB *mb, RDCUCL_INST *midi, const char *name, USHORT vid, USHORT pid, int *first, int *count)
{
    (void)mb;
    (void)midi;
    (void)name;
    (void)vid;
    (void)pid;
    (void)first;
    (void)count;
    return RDCUCL_E_PARAM;
}

static void stub_RdcuAuMbDetach(RDCU_AUMB *mb)
{
    (void)mb;
}

static ULONG stub_RdcuAuMbWork(RDCU_AUMB *mb)
{
    (void)mb;
    return 0xFFFFFFFFUL;
}

static int stub_RdcuUac1Parse(const unsigned char *bytes, unsigned int length, unsigned int control, int highSpeed, UAC1_DESC *result)
{
    (void)bytes;
    (void)length;
    (void)control;
    (void)highSpeed;
    (void)result;
    return 0;
}

static int stub_RdcuUac3Function(const UAC_BYTE *bytes, unsigned int length, unsigned int first, unsigned int *count)
{
    (void)bytes;
    (void)length;
    (void)first;
    (void)count;
    return 0;
}

static int stub_RdcuUacFunction(const UAC_BYTE *bytes, unsigned int length, unsigned int first, unsigned int *control, unsigned int *count)
{
    (void)bytes;
    (void)length;
    (void)first;
    (void)control;
    (void)count;
    return 0;
}

static unsigned int stub_RdcuUacVersion(const UAC_BYTE *bytes, unsigned int length, unsigned int first)
{
    (void)bytes;
    (void)length;
    (void)first;
    return 0;
}

static struct adev * stub_adev_get(int i)
{
    (void)i;
    return 0;
}

static int stub_aeng_busy(struct adev *a, int dir)
{
    (void)a;
    (void)dir;
    return 0;
}

static int stub_aeng_ctl(u32 n, u32 op, u32 arg)
{
    (void)n;
    (void)op;
    (void)arg;
    return WINE_BADFN;
}

static int stub_aeng_dev_midi(int d, const u8 *p, int len)
{
    (void)d;
    (void)p;
    (void)len;
    return WINE_NODEV;
}

static void stub_aeng_init(const struct aehost *h)
{
    (void)h;
}

static int stub_aeng_mix(int dev, u32 ctl, int set, u32 val, u32 *ret)
{
    (void)dev;
    (void)ctl;
    (void)set;
    (void)val;
    (void)ret;
    return WINE_NODEV;
}

static int stub_aeng_open(int dev, u32 dir, u32 ring, u32 rate, u32 bits, u32 ch, u32 flt, u32 *id)
{
    (void)dev;
    (void)dir;
    (void)ring;
    (void)rate;
    (void)bits;
    (void)ch;
    (void)flt;
    (void)id;
    return WINE_NODEV;
}

static void stub_aeng_poll(void)
{
}

static void stub_aeng_set(void *p, int c, u32 n)
{
    unsigned char *d = (unsigned char *)p;

    while (n--) *d++ = (unsigned char)c;
}

static void stub_aeng_shutdown(void)
{
}

static struct rdcu_sndp sndp = {
    stub_RdcuAuBrAttach,
    stub_RdcuAuBrDetach,
    stub_RdcuAuBrWork,
    stub_RdcuAuClMixer,
    stub_RdcuAuMbAttach,
    stub_RdcuAuMbDetach,
    stub_RdcuAuMbWork,
    stub_RdcuUac1Parse,
    stub_RdcuUac3Function,
    stub_RdcuUacFunction,
    stub_RdcuUacVersion,
    stub_adev_get,
    stub_aeng_busy,
    stub_aeng_ctl,
    stub_aeng_dev_midi,
    stub_aeng_init,
    stub_aeng_mix,
    stub_aeng_open,
    stub_aeng_poll,
    stub_aeng_set,
    stub_aeng_shutdown,
};

/* the part boundary object's word: the address of the part's own table */
extern const struct rdcu_sndp * const rdcu_sndp_where;

void rdcu_sndp_load(unsigned own)
{
    if (!(own & RDCU_SW_SNDOUT)) {
        sndp = *rdcu_sndp_where;      /* a part left out is not read: its pages are not present */
        rdcu_snd_auclass = sndp.auclass;
        rdcu_snd_mdclass = sndp.mdclass;
    }
}

RDCUCL_STATUS RdcuAuBrAttach(RDCU_AUBR *br, RDCUCL_INST *audio, const RDCU_AUBR_CFG *cfg, const char *name, USHORT vid, USHORT pid, int *number)
{
    return sndp.RdcuAuBrAttach(br, audio, cfg, name, vid, pid, number);
}

void RdcuAuBrDetach(RDCU_AUBR *br)
{
    sndp.RdcuAuBrDetach(br);
}

ULONG RdcuAuBrWork(RDCU_AUBR *br)
{
    return sndp.RdcuAuBrWork(br);
}

RDCUCL_STATUS RdcuAuClMixer(RDCUCL_INST *inst, ULONG capture, ULONG control, LONG channel, ULONG set, LONG *value, UAC_VOL_RANGE *range)
{
    return sndp.RdcuAuClMixer(inst, capture, control, channel, set, value, range);
}

RDCUCL_STATUS RdcuAuMbAttach(RDCU_AUMB *mb, RDCUCL_INST *midi, const char *name, USHORT vid, USHORT pid, int *first, int *count)
{
    return sndp.RdcuAuMbAttach(mb, midi, name, vid, pid, first, count);
}

void RdcuAuMbDetach(RDCU_AUMB *mb)
{
    sndp.RdcuAuMbDetach(mb);
}

ULONG RdcuAuMbWork(RDCU_AUMB *mb)
{
    return sndp.RdcuAuMbWork(mb);
}

int RdcuUac1Parse(const unsigned char *bytes, unsigned int length, unsigned int control, int highSpeed, UAC1_DESC *result)
{
    return sndp.RdcuUac1Parse(bytes, length, control, highSpeed, result);
}

int RdcuUac3Function(const UAC_BYTE *bytes, unsigned int length, unsigned int first, unsigned int *count)
{
    return sndp.RdcuUac3Function(bytes, length, first, count);
}

int RdcuUacFunction(const UAC_BYTE *bytes, unsigned int length, unsigned int first, unsigned int *control, unsigned int *count)
{
    return sndp.RdcuUacFunction(bytes, length, first, control, count);
}

unsigned int RdcuUacVersion(const UAC_BYTE *bytes, unsigned int length, unsigned int first)
{
    return sndp.RdcuUacVersion(bytes, length, first);
}

struct adev * adev_get(int i)
{
    return sndp.adev_get(i);
}

int aeng_busy(struct adev *a, int dir)
{
    return sndp.aeng_busy(a, dir);
}

int aeng_ctl(u32 n, u32 op, u32 arg)
{
    return sndp.aeng_ctl(n, op, arg);
}

int aeng_dev_midi(int d, const u8 *p, int len)
{
    return sndp.aeng_dev_midi(d, p, len);
}

void aeng_init(const struct aehost *h)
{
    sndp.aeng_init(h);
}

int aeng_mix(int dev, u32 ctl, int set, u32 val, u32 *ret)
{
    return sndp.aeng_mix(dev, ctl, set, val, ret);
}

int aeng_open(int dev, u32 dir, u32 ring, u32 rate, u32 bits, u32 ch, u32 flt, u32 *id)
{
    return sndp.aeng_open(dev, dir, ring, rate, bits, ch, flt, id);
}

void aeng_poll(void)
{
    sndp.aeng_poll();
}

void aeng_set(void *p, int c, u32 n)
{
    sndp.aeng_set(p, c, n);
}

void aeng_shutdown(void)
{
    sndp.aeng_shutdown();
}
