/* SPDX-License-Identifier: GPL-2.0-or-later */
/* RDCULAPI.MOD's side of an I2C keyboard (src/builtin/dos/mod/rdculapic.c, design record
   0061): what a key group is in the ring, the lights' bits, the repeat's setting. */
#include <rdculapic.c>

int printf(const char *, ...);

static struct { unsigned short key; unsigned char flags; } sent[8];
static int count, failed;
static struct rdch_peer_lock lock, *shown = &lock;

static void PLATMOD_CALL put(unsigned char source, unsigned short key, unsigned char flags)
{
    if (source != WIN_RING_SRC_MOD_I2C) failed = 1;
    sent[count].key = key;
    sent[count++].flags = flags;
}
void (PLATMOD_CALL *rdch_mod_key_import)(unsigned char, unsigned short, unsigned char) = put;
const struct rdch_peer_lock *rdch_mod_lock_state(void) { return shown; }

#define CHECK(x) do { if (!(x)) { printf("modkeys:%d: failed: %s\n", __LINE__, #x); failed = 1; } } while (0)
#define KEY(n, k, f) (sent[n].key == (k) && sent[n].flags == (f))

int main(void)
{
    static const u8 a[] = { 0x1E }, a_up[] = { 0x9E }, up[] = { 0xE0, 0x48 }, up_up[] = { 0xE0, 0xC8 },
                    print[] = { 0xE0, 0x2A, 0xE0, 0x37 }, pause[] = { 0xE1, 0x1D, 0x45, 0xE1, 0x9D, 0xC5 },
                    f24_up[] = { 0xF6 };
    static unsigned char set[8];
    u32 delay, rate;

    CHECK(!plat_kbd_wanted());
    kept = set;
    CHECK(!plat_kbd_wanted());
    set[6] = 1;
    CHECK(plat_kbd_wanted());

    CHECK(plat_key_admit(a, 1) && plat_key_admit(a_up, 1) && count == 2);
    CHECK(KEY(0, 0x1E, 0) && KEY(1, 0x1E, WIN_RING_KEY_BREAK));
    count = 0;
    CHECK(plat_key_admit(up, 2) && plat_key_admit(up_up, 2) && count == 2);
    CHECK(KEY(0, 0x48, WIN_RING_KEY_EXTENDED) && KEY(1, 0x48, WIN_RING_KEY_EXTENDED | WIN_RING_KEY_BREAK));
    count = 0;
    CHECK(plat_key_admit(print, 4) && count == 2);
    CHECK(KEY(0, 0x2A, WIN_RING_KEY_EXTENDED) && KEY(1, 0x37, WIN_RING_KEY_EXTENDED));
    count = 0;
    CHECK(plat_key_admit(pause, 6) && count == 1 && KEY(0, 0xE11D, 0));
    count = 0;
    CHECK(plat_key_admit(f24_up, 1) && count == 1 && KEY(0, 0x76, WIN_RING_KEY_BREAK));

    lock.flags = 1; CHECK(plat_kbd_leds() == 4);        /* Scroll, Num, Caps to HID's order */
    lock.flags = 2; CHECK(plat_kbd_leds() == 1);
    lock.flags = 4; CHECK(plat_kbd_leds() == 2);
    shown = 0; CHECK(!plat_kbd_leds());

    set[6] = 1 << 1;
    plat_kbd_typematic(&delay, &rate); CHECK(delay == 500 && rate == 30);
    set[6] = 31 << 3 | 3 << 1 | 1;
    plat_kbd_typematic(&delay, &rate); CHECK(delay == 1000 && rate == 2);
    set[6] = 11 << 3;
    plat_kbd_typematic(&delay, &rate); CHECK(delay == 250 && rate == 10);
    printf(failed ? "modkeys: FAILED\n" : "modkeys: passed\n");
    return failed;
}
