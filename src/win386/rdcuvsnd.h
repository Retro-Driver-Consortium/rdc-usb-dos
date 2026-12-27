/* rdcuvsnd.h - the sound and MIDI part of the Windows 3.x enhanced mode driver
   (design record 0035, section 15): what its two halves know of each other.

   rdcuvsnd.c holds the part's table, the programs' rings and the calls and
   names no USB service; rdcuvsnc.c binds the audio and MIDI classes. */
#ifndef RDCUVSND_H
#define RDCUVSND_H

#include "rdcuvpart.h"
#include "rdcuvsnc.h"

/* the part's one entry point (rdcuvpart.h) */
const struct rdcu_vpart *rdcu_vsnd_part(const struct rdcu_vpart_core *core);

/* rdcuapi.c, built with RDCU_API_SOUND_ONLY: the sound calls that need no
   ring (the device list, the mixer and MIDI) */
unsigned short rdcu_api_sound(struct rdcu_apireq *r, void *buf);
int rdcu_audio_midiin_shared(int dev, unsigned char *buf, int max, int cmd);

#endif
