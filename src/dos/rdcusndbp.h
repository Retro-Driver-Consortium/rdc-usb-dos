/* rdcusndbp.h - the entries of the sound and MIDI part (design record 0055,
   section 6): the base of RDCUCORE.BIN reaches the part through this table
   alone, filled with stubs that answer "not there" until a loaded part's own
   table is copied over them.

   Written new in rdc-usb-dos; not from WINUSB. */
#ifndef RDCUSNDBP_H
#define RDCUSNDBP_H

#include "rdcuhost.h"
#include "rdcucpu.h"
#include "rdcutest.h"
#include "rdcuaubr.h"
#include "rdcuaumb.h"
#include "rdcuaudv.h"
#include "rdcuaud1.h"
#include "rdcuaud3.h"
#include "rdcuaudd.h"
#include "rdcuaucl.h"
#include "rdcuauen.h"

struct rdcu_sndp {
    RDCUCL_STATUS (*RdcuAuBrAttach)(RDCU_AUBR *br, RDCUCL_INST *audio, const RDCU_AUBR_CFG *cfg, const char *name, USHORT vid, USHORT pid, int *number);
    void (*RdcuAuBrDetach)(RDCU_AUBR *br);
    ULONG (*RdcuAuBrWork)(RDCU_AUBR *br);
    RDCUCL_STATUS (*RdcuAuClMixer)(RDCUCL_INST *inst, ULONG capture, ULONG control, LONG channel, ULONG set, LONG *value, UAC_VOL_RANGE *range);
    RDCUCL_STATUS (*RdcuAuMbAttach)(RDCU_AUMB *mb, RDCUCL_INST *midi, const char *name, USHORT vid, USHORT pid, int *first, int *count);
    void (*RdcuAuMbDetach)(RDCU_AUMB *mb);
    ULONG (*RdcuAuMbWork)(RDCU_AUMB *mb);
    int (*RdcuUac1Parse)(const unsigned char *bytes, unsigned int length, unsigned int control, int highSpeed, UAC1_DESC *result);
    int (*RdcuUac3Function)(const UAC_BYTE *bytes, unsigned int length, unsigned int first, unsigned int *count);
    int (*RdcuUacFunction)(const UAC_BYTE *bytes, unsigned int length, unsigned int first, unsigned int *control, unsigned int *count);
    unsigned int (*RdcuUacVersion)(const UAC_BYTE *bytes, unsigned int length, unsigned int first);
    struct adev * (*adev_get)(int i);
    int (*aeng_busy)(struct adev *a, int dir);
    int (*aeng_ctl)(u32 n, u32 op, u32 arg);
    int (*aeng_dev_midi)(int d, const u8 *p, int len);
    void (*aeng_init)(const struct aehost *h);
    int (*aeng_mix)(int dev, u32 ctl, int set, u32 val, u32 *ret);
    int (*aeng_open)(int dev, u32 dir, u32 ring, u32 rate, u32 bits, u32 ch, u32 flt, u32 *id);
    void (*aeng_poll)(void);
    void (*aeng_set)(void *p, int c, u32 n);
    void (*aeng_shutdown)(void);
    const RDCUCL_CLASS *auclass, *mdclass;
};

/* Before the first use of the part: own is rdcu_params' own word. */
void rdcu_sndp_load(unsigned own);

#endif /* RDCUSNDBP_H */
