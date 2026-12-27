/* Enhanced-mode keyboard delivery policy, design record 0010 section 7. */
#ifndef RDCUVKBD_H
#define RDCUVKBD_H

#include "rdcukey.h"

typedef struct {
    u8 *bytes;
    unsigned capacity, queued;
    unsigned reserved, repeat;
    u8 down[RDCU_KEY_SOURCES][32];
    u8 held[256];
} RDCU_VKBD;

typedef unsigned (*RDCU_VKBD_FORCE)(u32 focus, const u8 *bytes, unsigned count);

/* Called in the serialized input path. A sequence is admitted as a unit. */
void rdcu_vkbd_queue(RDCU_VKBD *keys, unsigned source, u8 usage, const u8 *bytes, unsigned count);

/* The host calls this only at the end of a global event. The adapter returns
   zero on VKD success, or ECX (the unaccepted count) when carry is set. */
void rdcu_vkbd_event(RDCU_VKBD *keys, int ready, u32 focus, u32 status,
                     RDCU_VKBD_FORCE force);
int rdcu_vkbd_ready(int ready, u32 focus, u32 status);
u8 rdcu_vkbd_leds(u8 bios_shift);
int rdcu_vkbd_sync_leds(int ready, u32 focus, u32 status, const u8 *low_memory, int *previous);

#endif
