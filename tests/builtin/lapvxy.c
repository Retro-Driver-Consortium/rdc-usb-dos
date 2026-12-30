/* SPDX-License-Identifier: GPL-2.0-or-later */
/* lapvxy.c - RDCULAP.386's keyboard part (src/builtin/vxd/rdculavy.c) with the queue it uses,
   between the calls the device code makes and a made-up VKD (design record 0060, section 16):
   whole keys in their order, a full queue and a full VKD, releases that always go, a machine
   that is being created, the lock lights, and Windows' end. lapvxd.py builds and runs it. */
#include <stdio.h>
#include <stdlib.h>
#include <setjmp.h>
#include <string.h>
#include "rdcuvkbd.h"

int plat_kbd_wanted(void);
u8 plat_kbd_leds(void);
int plat_key_admit(const u8 *sc, int n);
void lap_keys_start(int on);
int lap_keys_wait(void);
void lap_keys_send(void);
void lap_keys_lights(void);
void lap_keys_ended(u32 vm);
void lap_keys_leave(u32 vm);

static u8 low[0x500], got[512];
static u32 machine[2];
static unsigned n, room = 512;
static int nested;                      /* VKD waits inside this call for another key; 2: and does not come back */
static u32 current = 1;
static jmp_buf ended;
u32 vmm_cur_vm(void) { return current; }
int lap_keys_held(void);
static u32 focus;

u32 lap_kbd_owner(void) { return focus; }
unsigned lap_force_keys(const u8 *codes, u32 count)
{
    if (count != 1) { puts("FAIL more than a byte in one call"); exit(1); }
    if (!room) return 1;
    --room;
    got[n++] = *codes;
    if (nested == 2 && *codes == 0x53) longjmp(ended, 1);
    if (nested && *codes == 0x53) {
        nested = 0;
        if (!lap_keys_held()) { puts("FAIL the call is not known to be held"); exit(1); }
        plat_key_admit((const u8 *)"\x1C", 1);
        lap_keys_send();
    }
    return 0;
}

static void expect(int ok, const char *what)
{
    if (!ok) { printf("FAIL %s\n", what); exit(1); }
}

static int key(const char *bytes, int count) { return plat_key_admit((const u8 *)bytes, count); }
#define KEY(s) key(s, sizeof(s) - 1)
static void saw(const char *bytes, unsigned count, const char *what)
{
    expect(n == count && !memcmp(got, bytes, count), what);
    n = 0;
}
#define SAW(s, what) saw(s, sizeof(s) - 1, what)

int main(int argc, char **argv)
{
    const char *c = argv[1];
    unsigned i, taken;
    char one[1];

    (void)argc;
    machine[1] = (u32)low;
    focus = (u32)machine;
    lap_keys_start(1);
    if (!strcmp(c, "wish")) {
        expect(plat_kbd_wanted(), "wanted with the bit");
        lap_keys_start(0);
        expect(!plat_kbd_wanted(), "not without it");
    } else if (!strcmp(c, "keys")) {
        expect(KEY("\x1E") && KEY("\xE0\x4B") && KEY("\x9E") && KEY("\xE0\xCB"), "keys not taken");
        expect(!n && lap_keys_wait(), "bytes outside the event");
        lap_keys_send();
        SAW("\x1E\xE0\x4B\x9E\xE0\xCB", "the order of the bytes");
        expect(!lap_keys_wait(), "nothing waits");
        expect(KEY("\x9E"), "a release of a key that is up");
        lap_keys_send();
        SAW("", "a release nobody pressed");
        expect(KEY("\xE0\x2A\xE0\x37") && KEY("\xE0\xB7\xE0\xAA"), "Print Screen");
        lap_keys_send();
        SAW("\xE0\x2A\xE0\x37\xE0\xB7\xE0\xAA", "Print Screen's bytes");
        expect(KEY("\xE1\x1D\x45\xE1\x9D\xC5"), "Pause");
        lap_keys_send();
        SAW("\xE1\x1D\x45\xE1\x9D\xC5", "Pause's bytes");
        expect(KEY("\xE0\x46\xE0\xC6"), "Ctrl+Break");
        lap_keys_send();
        SAW("\xE0\x46\xE0\xC6", "Ctrl+Break's bytes");
        expect(KEY("\x4B") && KEY("\xE0\x4B"), "the grey key beside the other");
        lap_keys_send();
        SAW("\x4B\xE0\x4B", "the two of one code");
    } else if (!strcmp(c, "full")) {
        room = 0;
        for (taken = 0, i = 1; i < 0x59; ++i) {
            *one = (char)i;
            if (!key(one, 1)) break;
            ++taken;
        }
        expect(taken == 32 && i < 0x59, "a press is refused where its release has no room");
        expect(!KEY("\xE1\x1D\x45\xE1\x9D\xC5"), "Pause is refused");
        for (i = 1; i <= taken; ++i) {
            *one = (char)(i | 0x80);
            expect(key(one, 1), "a release is refused");
        }
        room = 10;
        lap_keys_send();
        expect(n == 10 && lap_keys_wait(), "what VKD takes");
        expect(!KEY("\xE1\x1D\x45\xE1\x9D\xC5") || lap_keys_wait(), "Pause beside a full queue");
        room = 512;
        lap_keys_send();
        for (i = 0; i < 64; ++i)
            expect(got[i] == (i < 32 ? i + 1 : (i - 31) | 0x80), "a byte lost or twice");
        expect(!lap_keys_wait(), "all gone");
        *one = (char)0x58;
        expect(key(one, 1), "a refused key offered again");
    } else if (!strcmp(c, "repeat")) {
        expect(KEY("\x1E"), "the press");
        for (i = 0; i < 100; ++i) expect(KEY("\x1E"), "a repeat that is refused would be offered for ever");
        lap_keys_send();
        expect(n >= 1 && n <= 2, "repeats pile up");
        n = 0;
        expect(KEY("\x1E"), "a repeat");
        lap_keys_send();
        SAW("\x1E", "a repeat's byte");
        KEY("\x9E");
        lap_keys_send();
        SAW("\x9E", "the release");
    } else if (!strcmp(c, "machine")) {
        KEY("\x1E");
        machine[0] = 4;
        lap_keys_send();
        SAW("", "a key into a machine that is being created");
        machine[0] = 0;
        focus = 0;
        lap_keys_send();
        SAW("", "a key without a focus machine");
        focus = (u32)machine;
        lap_keys_send();
        SAW("\x1E", "the key afterwards");
    } else if (!strcmp(c, "message")) {
        nested = 1;
        KEY("\xE0\x53");
        KEY("\x1D");
        lap_keys_send();
        SAW("\xE0\x53\x1D\x1C", "the keys while VKD waits for one");
        expect(!lap_keys_wait() && !lap_keys_held(), "nothing is left");
    } else if (!strcmp(c, "ended")) {
        nested = 2;                     /* the machine VKD was called in ends at the user's word */
        KEY("\xE0\x53");
        if (!setjmp(ended)) lap_keys_send();
        expect(lap_keys_held(), "a call that has not come back is not known");
        lap_keys_ended(2);
        expect(lap_keys_held(), "another machine's end takes the call away");
        lap_keys_ended(1);
        expect(!lap_keys_held(), "the call of a machine that has ended is held for ever");
        nested = n = 0;
        KEY("\x1E");
        lap_keys_send();
        SAW("\x1E", "the keys afterwards");
        expect(!lap_keys_held(), "a call that came back is held");
    } else if (!strcmp(c, "lights")) {
        low[0x417] = 0x20;
        lap_keys_lights();
        expect(plat_kbd_leds() == 1, "Num Lock");
        low[0x417] = 0x40;
        lap_keys_lights();
        expect(plat_kbd_leds() == 2, "Caps Lock");
        low[0x417] = 0x10;
        lap_keys_lights();
        expect(plat_kbd_leds() == 4, "Scroll Lock");
        focus = 0;
        lap_keys_lights();
        expect(plat_kbd_leds() == 4, "the lights without a focus machine");
    } else if (!strcmp(c, "end")) {
        KEY("\x2A");
        KEY("\x1E");
        lap_keys_send();
        n = 0;
        low[0x417] = 0xF2;
        low[0x418] = 0xF3;
        low[0x496] = 0x1C;
        KEY("\x9E");
        KEY("\xAA");
        lap_keys_leave((u32)machine);
        SAW("\x9E\xAA", "the releases at Windows' end");
        expect(low[0x417] == 0xF0 && low[0x418] == 0xF0 && low[0x496] == 0x10, "the BIOS's Shift, Ctrl and Alt");
        expect(!plat_kbd_wanted(), "a keyboard taken after the end");
        low[0x417] = 0xF2;
        lap_keys_leave((u32)machine);
        expect(low[0x417] == 0xF2, "another keyboard's Shift");
    } else return 2;
    puts("ok");
    return 0;
}
