/* Enhanced-mode set-1 queue and BIOS lock-state mapping (0010 section 7). */
#include "rdcuvkbd.h"

/* CB_VM_Status values from the Windows 3.0 and 3.1 VMM.INC. */
#define VM_CREATING 0x04
#define VM_NOT_EXECUTABLE 0x10

int rdcu_vkbd_ready(int ready, u32 focus, u32 status)
{
    return ready && focus && !(status & (VM_CREATING | VM_NOT_EXECUTABLE));
}

static int key_room(RDCU_VKBD *keys, unsigned needed)
{
    unsigned i;

    if (needed > keys->capacity - keys->queued - keys->reserved && keys->repeat) {
        keys->queued -= keys->repeat;
        for (i = 0; i < keys->queued; ++i)
            keys->bytes[i] = keys->bytes[i + keys->repeat];
        keys->repeat = 0;
    }
    return needed <= keys->capacity - keys->queued - keys->reserved;
}

void rdcu_vkbd_queue(RDCU_VKBD *keys, unsigned source, u8 usage, const u8 *bytes, unsigned count)
{
    unsigned i, code, mask, breaking;
    u8 *down, *held;

    if (!count || source >= RDCU_KEY_SOURCES)
        return;
    if (bytes[0] == 0xe1) {
        /* Pause is one self-contained sequence with no separate break. */
        if (!key_room(keys, count))
            return;
    } else {
        /* The translator emits plain, E0-prefixed and Print Screen sequences. */
        code = bytes[count == 4 ? (bytes[1] & 0x80 ? 1 : 3) : count - 1];
        breaking = code & 0x80;
        code = (code & 0x7f) | (bytes[0] == 0xe0 ? 0x80 : 0);
        down = &keys->down[source][usage >> 3];
        mask = 1U << (usage & 7);
        held = &keys->held[code];
        if (breaking) {
            if (!(*down & mask))
                return;
            *down &= (u8)~mask;
            if (--*held)
                return;
            keys->reserved -= count;
        } else if (*down & mask) {
            /* Keep at most one repeat while waiting for VKD. */
            if (keys->queued || count > keys->capacity - keys->reserved)
                return;
            keys->repeat = count;
        } else {
            if (!*held && !key_room(keys, 2 * count))
                return;
            *down |= (u8)mask;
            if ((*held)++)
                return;
            keys->reserved += count;
        }
    }
    for (i = 0; i < count; ++i)
        keys->bytes[keys->queued++] = bytes[i];
}

void rdcu_vkbd_event(RDCU_VKBD *keys, int ready, u32 focus, u32 status,
                     RDCU_VKBD_FORCE force)
{
    unsigned left, accepted, i;

    if (!keys->queued || !rdcu_vkbd_ready(ready, focus, status))
        return;
    /* One byte a call. Where VKD's buffer is full it gives back the count it was called with
       (VKD_Force_Keys restores ECX), so a call for several could not tell how many it took. */
    for (accepted = 0; accepted < keys->queued; ++accepted)
        if (force(focus, keys->bytes + accepted, 1))
            break;
    if (!accepted)
        return;
    keys->repeat = 0;
    left = keys->queued - accepted;
    for (i = 0; i < left; ++i)
        keys->bytes[i] = keys->bytes[accepted + i];
    keys->queued = left;
}

u8 rdcu_vkbd_leds(u8 bios_shift)
{
    return (u8)(((bios_shift >> 5) & 1) | (((bios_shift >> 6) & 1) << 1) |
                (((bios_shift >> 4) & 1) << 2));
}

int rdcu_vkbd_sync_leds(int ready, u32 focus, u32 status, const u8 *low_memory, int *previous)
{
    int leds;

    if (!rdcu_vkbd_ready(ready, focus, status))
        return 0;
    leds = rdcu_vkbd_leds(low_memory[0x417]);
    if (leds == *previous)
        return 0;
    *previous = leds;
    return 1;
}
