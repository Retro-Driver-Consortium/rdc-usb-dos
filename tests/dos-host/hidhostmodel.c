/* hidhostmodel.c - src/dos/rdcuhid.c: the HID core's DOS side (design record
   0003): the key events' pacing and ring, the lock state's order, the
   typematic setting and the pointer events' buttons.

   Written new in rdc-usb-dos; test code, not a driver of this project. Built
   for the build host and run by scripts\build.ps1 and scripts/build.sh; a
   failure stops the build, and altered copies of rdcuhid.c must each fail it.

   The core's and the class's calls are faked here, as the other models of
   this folder fake them: the clock, the key events, the queue's init, poll,
   typematic count and flags, the lock state, the LED and typematic settings,
   the pointer's two paths, the class registration and the figures. The model
   records what the unit passed and holds the order and the values below. */
#include <stdio.h>
#include <string.h>
#include "rdcuhost.h"
#include "rdcucpu.h"
#include "rdcuhdsg.h"
#include "rdcuosn.h"
#include "rdcutest.h"
#include "rdcukey.h"
#include "rdcuspd.h"

static unsigned checks, failures;

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("hidhostmodel: FAIL %s\n", what);
    }
}

/* ---- the fakes ---- */

u32 rdcu_opts;                          /* rdcutest.h's switch word */
u8 rdcu_mspeed;                         /* rdcuspd.h's half percentage */
struct rdcu_kq_stats rdcu_kqst;

static u32 now;
u32 rdcu_ms(void) { return now; }
static unsigned log_calls;
void rdcu_log(const char *s) { (void)s; log_calls++; }

static unsigned kq_init_calls, kq_poll_calls;
static u32 kq_lin;
void rdcu_kq_init(u32 lin) { kq_init_calls++; kq_lin = lin; }
static u32 ptr_lin_seen;
void rdcu_ptr_init(u32 lin) { ptr_lin_seen = lin; }  /* record 0049: the pointer block's address, 0 when none */
void rdcu_kq_poll(void) { kq_poll_calls++; }
static u32 kq_flags;
u32 rdcu_kq_flags(void) { return kq_flags; }
static u32 kq_seq;
static u32 kq_bx;
u32 rdcu_kq_typematic(u32 *bx) { *bx = kq_bx; return kq_seq; }
static int typ_valid;
static unsigned typ_calls;
static u32 typ_bx;
int rdcu_typematic(u32 bx, u32 *delay_ms, u32 *rate)
{
    typ_calls++;
    typ_bx = bx;
    if (!typ_valid) return 0;
    *delay_ms = 250;
    *rate = 30;
    return 1;
}

static u8 leds_value;
u8 plat_kbd_leds(void) { return leds_value; }
static unsigned led_calls;
static u32 led_mask;
void HidSetLeds(ULONG NtIndicators) { led_calls++; led_mask = (u32)NtIndicators; }
static unsigned set_typ_calls;
static u32 set_typ_delay, set_typ_rate;
void HidSetTypematic(ULONG DelayMs, ULONG RateCps)
{
    set_typ_calls++;
    set_typ_delay = (u32)DelayMs;
    set_typ_rate = (u32)RateCps;
}
ULONG HidKeyboardCount(void) { return 1; }
ULONG HidMouseCount(void) { return 1; }

static unsigned reg_calls;
static int reg_ret;
RDCUCL_STATUS RdcuClCbRegister(const RDCUCL_CB_ROW *row)
{
    (void)row;
    reg_calls++;
    return reg_ret;
}
const RDCUCL_CB_ROW HidRow = { 0 };

static unsigned usb_log_calls;
static const char *usb_log_format;
void rdcu_logf(u32 level, const char *fmt, ...)
{
    (void)level;
    usb_log_format = fmt;
    usb_log_calls++;
}

static unsigned mouse_calls, abs_calls;
static int last_dx, last_dy, last_dz, last_dw, last_buttons;
static int last_ax, last_ay, abs_dz, abs_dw, abs_buttons;
void plat_mouse(int dx, int dy, int dz, int dw, int buttons)
{
    mouse_calls++;
    last_dx = dx; last_dy = dy; last_dz = dz; last_dw = dw; last_buttons = buttons;
}
void plat_mouse_abs(int x, int y, int dz, int dw, int buttons)
{
    abs_calls++;
    last_ax = x; last_ay = y; abs_dz = dz; abs_dw = dw; abs_buttons = buttons;
}

static unsigned key_n;
static u16 key_usage[256];
static u16 key_brk[256];
void rdcu_key_event(u32 usage, int brk)
{
    if (key_n < 256) {
        key_usage[key_n] = (u16)usage;
        key_brk[key_n] = (u16)(brk != 0);
    }
    key_n++;
}

int main(void)
{
    struct rdcu_params p;
    USB_KEY_EVENT ev, evs[65];
    USB_MOUSE_EVENT me;
    int i;

    /* the setup: the queue's block and the speed byte taken from the parameters */
    memset(&p, 0, sizeof(p));
    p.kq_lin = 0xABCUL;
    p.mspeed = 0;
    rdcu_mspeed = 99;
    rdcu_hid_init(&p);
    check(kq_init_calls == 1 && kq_lin == 0xABCUL && rdcu_mspeed == 0, "the setup");
    check(ptr_lin_seen == 0, "no pointer block without a parameter");
    p.mode = RDCU_MODE_DOS;
    p.ptr_lin = 0x1230UL;
    rdcu_hid_init(&p);
    check(ptr_lin_seen == 0x1230UL, "the pointer block taken from the parameters in DOS mode");
    p.mode = RDCU_MODE_BOOT;
    rdcu_hid_init(&p);
    check(ptr_lin_seen == 0, "no pointer block in the boot mode");
    p.mode = 0;
    p.ptr_lin = 0;
    rdcu_hid_init(&p);
    kq_init_calls = 1;
    /* /NOHID leaves the class unregistered, and the timer then does nothing */
    rdcu_opts = OPT_NOHID;
    log_calls = 0;
    rdcu_hid_register();
    check(reg_calls == 0 && log_calls == 1, "/NOHID");
    rdcu_hid_timer();
    check(led_calls == 0 && typ_calls == 0 && kq_poll_calls == 0, "no timer work before the class");
    /* record 0049, section 6: with a pointer block (DOS mode, a nonzero address) the unregistered
       timer still runs the pointer's poll, once for each call; with none, or in the boot mode, not */
    p.mode = RDCU_MODE_DOS;
    p.ptr_lin = 0x1230UL;
    rdcu_hid_init(&p);
    kq_poll_calls = 0;
    rdcu_hid_timer();
    rdcu_hid_timer();
    rdcu_hid_timer();
    check(kq_poll_calls == 3 && led_calls == 0 && typ_calls == 0,
          "/NOHID with a pointer block polls the pointer once per timer call");
    p.mode = RDCU_MODE_BOOT;
    rdcu_hid_init(&p);
    kq_poll_calls = 0;
    rdcu_hid_timer();
    check(kq_poll_calls == 0, "/NOHID in the boot mode does no poll");
    p.mode = RDCU_MODE_DOS;
    p.ptr_lin = 0;
    rdcu_hid_init(&p);
    kq_poll_calls = 0;
    rdcu_hid_timer();
    check(kq_poll_calls == 0, "/NOHID without a pointer block does no poll");
    p.mode = 0;
    kq_init_calls = 1;
    /* /NOKBC is said, and the class is registered */
    rdcu_opts = OPT_NOKBC;
    log_calls = 0;
    rdcu_hid_register();
    check(reg_calls == 1 && log_calls == 1, "/NOKBC");
    /* no switch: registered, and the speed byte logged when set */
    rdcu_opts = 0;
    rdcu_hid_register();
    check(reg_calls == 2, "registered");
    p.mspeed = 100;
    rdcu_hid_init(&p);
    check(rdcu_mspeed == 100 && kq_init_calls == 2, "the speed byte");
    usb_log_calls = 0;
    rdcu_hid_register();
    check(reg_calls == 3 && usb_log_calls == 1, "the speed logged");

    /* the lock state: 0 first (the unit starts at none), then each change once,
       the BIOS's order (num 1, caps 2, scroll 4) given in the core's */
    now = 1000;
    leds_value = 0;
    kq_seq = 0;
    kq_bx = 0;
    rdcu_hid_timer();
    check(led_calls == 1 && led_mask == 0 && kq_poll_calls == 1, "the lock state, none");
    rdcu_hid_timer();
    check(led_calls == 1 && kq_poll_calls == 2, "the lock state unchanged");
    leds_value = 1;
    rdcu_hid_timer();
    check(led_calls == 2 && led_mask == ULED_NUM, "num lock");
    check(usb_log_calls == 3 &&
          strcmp(usb_log_format, "dos: hid: lock state given to the core\n") == 0,
          "a changed lock state logs only the event");
    leds_value = 2;
    rdcu_hid_timer();
    check(led_mask == ULED_CAPS, "caps lock");
    leds_value = 4;
    rdcu_hid_timer();
    check(led_mask == ULED_SCROLL, "scroll lock");
    leds_value = 7;
    rdcu_hid_timer();
    check(led_mask == (ULED_NUM | ULED_CAPS | ULED_SCROLL), "all three");
    leds_value = 3;
    rdcu_hid_timer();
    check(led_calls == 6 && led_mask == (ULED_NUM | ULED_CAPS), "num and caps");
    /* the typematic setting: taken once per change, a range out of range passed over */
    typ_calls = set_typ_calls = 0;
    kq_seq = 5;
    kq_bx = 0x1A00UL;
    typ_valid = 1;
    rdcu_hid_timer();
    check(typ_calls == 1 && typ_bx == 0x1A00UL && set_typ_calls == 1 && set_typ_delay == 250 && set_typ_rate == 30,
          "a typematic setting");
    rdcu_hid_timer();
    check(typ_calls == 1 && set_typ_calls == 1, "the same setting, not taken again");
    kq_seq = 6;
    kq_bx = 0;
    typ_valid = 0;
    rdcu_hid_timer();
    check(typ_calls == 2 && set_typ_calls == 1, "a setting out of range passed over");
    kq_seq = 7;
    kq_bx = 0x1B00UL;
    typ_valid = 1;
    rdcu_hid_timer();
    check(typ_calls == 3 && set_typ_calls == 2, "a second setting");

    /* the key events: the first at once, a second within 8 ms queued and sent by
       a timer call at the gap, two more one per gap, and a release at once */
    key_n = 0;
    ev.Usage = 0x04;
    ev.Flags = UKEY_MAKE;
    usb_log_calls = 0;
    OsKbdInput(&ev, 0);
    check(usb_log_calls == 0, "an empty batch is silent");
    OsKbdInput(&ev, 1);
    check(usb_log_calls == 1 &&
          strcmp(usb_log_format, "dos: hid: a key event arrived from a keyboard\n") == 0,
          "the first key event logs its arrival");
    check(key_n == 1 && key_usage[0] == 0x04 && key_brk[0] == 0, "the first key at once");
    now += 7;
    ev.Usage = 0x05;
    OsKbdInput(&ev, 1);
    check(key_n == 1, "the second key waits");
    rdcu_hid_timer();
    check(key_n == 1, "the timer before the gap");
    now += 1;
    rdcu_hid_timer();
    check(key_n == 2 && key_usage[1] == 0x05, "the timer at the gap");
    ev.Usage = 0x06;
    OsKbdInput(&ev, 1);
    ev.Usage = 0x07;
    OsKbdInput(&ev, 1);
    check(key_n == 2, "two waiting");
    rdcu_hid_timer();
    check(key_n == 2, "one timer, no gap");
    now += 8;
    rdcu_hid_timer();
    check(key_n == 3 && key_usage[2] == 0x06, "one key a timer call");
    rdcu_hid_timer();
    check(key_n == 3, "the second waits its gap");
    now += 8;
    rdcu_hid_timer();
    check(key_n == 4 && key_usage[3] == 0x07, "the second key after its gap");
    now += 8;
    ev.Usage = 0x08;
    ev.Flags = UKEY_BREAK;
    OsKbdInput(&ev, 1);
    check(key_n == 5 && key_usage[4] == 0x08 && key_brk[4] == 1, "a release at once");
    check(usb_log_calls == 1, "later key events are silent");

    /* the ring full: 63 events wait, the 64th hands the whole ring on in order
       with itself, nothing dropped */
    now += 8;
    key_n = 0;
    for (i = 0; i < 65; i++) {
        evs[i].Usage = (USHORT)(0x10 + i);
        evs[i].Flags = UKEY_MAKE;
    }
    OsKbdInput(evs, 65);
    check(key_n == 65, "the ring full hands on every event");
    for (i = 0; i < 65; i++)
        if (key_usage[i] != (u16)(0x10 + i)) break;
    check(i == 65, "the ring full keeps the order");
    rdcu_hid_timer();
    check(key_n == 65, "nothing left after the ring full");

    /* the pointer: the buttons' bits, the wheel only with its flag, the pan, and
       the absolute path */
    me.ButtonFlags = UMOU_LEFT_DOWN;
    me.Wheel = 2;
    me.Pan = 0;
    me.Absolute = 0;
    me.X = 5;
    me.Y = -3;
    OsMouseInput(&me);
    check(mouse_calls == 1 && last_dx == 5 && last_dy == -3 && last_dz == 0 && last_buttons == 1,
          "left down, and a wheel without its flag ignored");
    me.ButtonFlags = (USHORT)(UMOU_WHEEL | UMOU_RIGHT_DOWN);
    me.Wheel = 3;
    me.Pan = -4;
    me.X = 0;
    me.Y = 0;
    OsMouseInput(&me);
    check(mouse_calls == 2 && last_dz == 3 && last_dw == -4 && last_buttons == 3, "right down and the wheel");
    me.ButtonFlags = UMOU_MIDDLE_DOWN;
    me.Wheel = 0;
    me.Pan = 0;
    OsMouseInput(&me);
    check(last_buttons == 7, "middle down");
    me.ButtonFlags = UMOU_B4_DOWN;
    OsMouseInput(&me);
    check(last_buttons == 15, "the fourth button");
    me.ButtonFlags = UMOU_B5_DOWN;
    OsMouseInput(&me);
    check(last_buttons == 31, "the fifth button");
    me.ButtonFlags = (USHORT)(UMOU_LEFT_UP | UMOU_RIGHT_UP | UMOU_MIDDLE_UP | UMOU_B4_UP | UMOU_B5_UP);
    OsMouseInput(&me);
    check(last_buttons == 0, "every button up");
    me.ButtonFlags = 0;
    me.Absolute = 1;
    me.X = 1000;
    me.Y = 2000;
    OsMouseInput(&me);
    check(abs_calls == 1 && last_ax == 1000 && last_ay == 2000 && abs_buttons == 0, "an absolute position");
    /* the figures' two lines */
    usb_log_calls = 0;
    rdcu_hid_figures("after");
    check(usb_log_calls == 2, "the figures");
    printf("hidhostmodel: %u checks, %u failures\n", checks, failures);
    return failures != 0;
}
