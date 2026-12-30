/* rdculapy.c - RDCULAP.BIN: the keys of an I2C keyboard on their way from the event ring to
   the loader's queue, and the watch against a keyboard the firmware types as well (design
   record 0061, sections 4 and 6). Written new in rdc-usb-dos. */
#include "core.h"
#include "winring.h"
#include "rdchpeer.h"
#include "rdculapy.h"
#include "rdculaps.h"

typedef char ky_before_the_fits[KY_SET_RESUMES < LAP_FIT_NAMES ? 1 : -1];

#define KY_MOST 12              /* bytes that may wait when a key press is taken */
#define KY_NEAR 250             /* ms between two makes that are one press */
#define KY_MAKES 8

struct make {
    u8 used, code, met;         /* code: set 1, with bit 7 for E0 */
    u32 at;
};

static volatile struct ky_state *state;
static volatile struct ky_block *block;
static volatile struct rdch_peer_block *peer;
static int wanted;
static u8 down[32], foreign_down[32];
static struct make ours[KY_MAKES], foreign[KY_MAKES];
static unsigned doubles;
static u8 gone;                 /* let go for this start */
static u8 log_seen, resumes_seen, typematics_seen, typematic_set;
static u8 foreign_ext, foreign_skip;

int keys_wanted(void) { return wanted; }

static int bit(const u8 *set, unsigned n) { return set[n >> 3] >> (n & 7) & 1; }
static void put_bit(u8 *set, unsigned n, int on)
{
    if (on) set[n >> 3] |= (u8)(1 << (n & 7));
    else set[n >> 3] &= (u8)~(1 << (n & 7));
}

/* the module reads the settings again when the count before them moves on by two */
static void tell_module(void)
{
    if (!peer) return;
    ++peer->settings_seq;
    peer->settings[KY_SET_KEYS] = (u8)((typematic_set ? (block->rate & 31) << KY_SET_RATE |
                                        (block->delay & 3) << KY_SET_DELAY : 1 << KY_SET_DELAY) | wanted);
    peer->settings[KY_SET_RESUMES] = resumes_seen;
    ++peer->settings_seq;
}

void keys_init(volatile struct ky_state *s, volatile struct ky_block *b, int asked, int nokbc,
               volatile struct rdch_peer_block *p)
{
    unsigned i;

    state = s;
    block = b;
    peer = p;
    wanted = 0;
    gone = 0;
    if (!asked) return;
    if (nokbc) {
        state->on = KY_NOKBC;
        return;
    }
    for (i = 0; i < 32; i++)
        if (inb(0x64) != 0xFF) break;
    if (i == 32) {
        state->on = KY_NOPORT;
        return;
    }
    state->on = KY_ON;
    wanted = 1;
    tell_module();
}

static u8 mods_down(void)
{
    return (u8)(bit(down, 0x36) | bit(down, 0x2A) << 1 | (bit(down, 0x1D) | bit(down, 0x9D)) << 2 |
                (bit(down, 0x38) | bit(down, 0xB8)) << 3);
}

static void send(unsigned n, int up)
{
    if (n & 0x80) kq_key(0xE0);
    kq_key((u8)((n & 0x7F) | (up ? 0x80 : 0)));
    put_bit(down, n, !up);
    block->mods |= mods_down();         /* a release counts once it has left the queue: keys_poll */
}

/* Every key this driver has sent down goes up. */
void keys_up(void)
{
    unsigned n;

    for (n = 0; n < 256; n++)
        if (bit(down, n)) send(n, 1);
}

void keys_leave(void)
{
    if (!state || state->on != KY_ON) return;
    keys_up();
    block->more = (u8)!kq_all_in();
}

static struct make *keep(struct make *list, unsigned code)
{
    unsigned i, oldest = 0;

    for (i = 0; i < KY_MAKES && list[i].used; i++)
        if ((s32)(list[i].at - list[oldest].at) < 0) oldest = i;
    if (i == KY_MAKES) i = oldest;
    list[i].used = 1;
    list[i].met = 0;
    list[i].code = (u8)code;
    list[i].at = plat_ms();
    return &list[i];
}

static int meets(struct make *list, unsigned code)
{
    unsigned i;

    for (i = 0; i < KY_MAKES; i++)
        if (list[i].used && !list[i].met && list[i].code == code &&
            plat_ms() - list[i].at <= KY_NEAR) {
            list[i].met = 1;
            return 1;
        }
    return 0;
}

/* The firmware types it: every key up, the module leaves the device, and the user is told. */
static void let_go(void)
{
    keys_up();
    wanted = 0;
    cb->flags &= ~CBF_I2CKBD;
    tell_module();
    block->note = 1;
    gone = 1;                   /* keys_poll: ky_on once the releases have left the queue */
}

static void own_make(unsigned code)
{
    int met = meets(foreign, code);

    keep(ours, code)->met = (u8)met;
    if (met && ++doubles >= 2) let_go();
}

/* A byte INT 15h showed that this driver did not write. */
static void foreign_byte(unsigned c)
{
    unsigned code;

    if (foreign_skip) { foreign_skip--; return; }
    if (c == 0xE1) { foreign_skip = 2; foreign_ext = 0; return; }
    if (c == 0xE0) { foreign_ext = 0x80; return; }
    code = (c & 0x7F) | foreign_ext;
    foreign_ext = 0;
    if (code == 0xAA || code == 0xB6) return;   /* the shifts E0 codes are wrapped in */
    if (c & 0x80) { put_bit(foreign_down, code, 0); return; }
    if (bit(foreign_down, code)) return;        /* it repeats */
    put_bit(foreign_down, code, 1);
    if (meets(ours, code)) {
        if (++doubles >= 2) let_go();
    } else keep(foreign, code);
}

void keys_entry(unsigned key, unsigned flags)
{
    static const u8 pause[6] = { 0xE1, 0x1D, 0x45, 0xE1, 0x9D, 0xC5 };
    unsigned n, i;

    if (!state || state->on != KY_ON) return;
    if (key == KY_PAUSE) {
        if (!wanted || kq_waiting() + sizeof(pause) > KY_MOST) return;
        for (i = 0; i < sizeof(pause); i++) kq_key(pause[i]);
        return;
    }
    n = (key & 0x7F) | (flags & WIN_RING_KEY_EXTENDED ? 0x80 : 0);
    if (flags & WIN_RING_KEY_BREAK) {
        if (bit(down, n)) send(n, 1);
        return;
    }
    if (!wanted || kq_waiting() + (n & 0x80 ? 2U : 1U) > KY_MOST) return;
    if (!bit(down, n) && n != 0xAA) {
        own_make(n);
        if (!wanted) return;
    }
    send(n, 0);
}

void keys_poll(void)
{
    unsigned i;
    int changed = 0;

    if (!state) return;
    if (state->resumes != resumes_seen) {
        resumes_seen = state->resumes;
        changed = 1;
    }
    if (state->on != KY_ON) {
        if (wanted) {                   /* the loader has not put it in force after all */
            wanted = 0;
            changed = 1;
        }
        if (changed) tell_module();
        return;
    }
    if (block->typematics != typematics_seen) {
        typematics_seen = block->typematics;
        typematic_set = 1;
        changed = 1;
    }
    if (changed) tell_module();
    if (!kq_waiting()) block->mods = mods_down();
    /* let go, and the releases are out: this driver types no keyboard now, as RDCUINS reads it */
    if (gone && !kq_waiting()) state->on = KY_OFF;
    if ((u8)(block->head - log_seen) > KY_LOG) log_seen = (u8)(block->head - KY_LOG);
    while (log_seen != block->head) {
        u8 c = block->log[log_seen++ & (KY_LOG - 1)];

        if (wanted) foreign_byte(c);
    }
    /* a press of its own that stayed alone ends the count */
    for (i = 0; i < KY_MAKES; i++) {
        if (ours[i].used && plat_ms() - ours[i].at > KY_NEAR) {
            if (!ours[i].met) doubles = 0;
            ours[i].used = 0;
        }
        if (foreign[i].used && plat_ms() - foreign[i].at > KY_NEAR) foreign[i].used = 0;
    }
}
