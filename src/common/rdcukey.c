/* rdcukey.c - the body's key translation: a HID usage of the Keyboard page to
   the set-1 scan code bytes a PS/2 keyboard sends, given to the host's plat_key.

   Adapted from WINUSB 1.2's src/core/hid.c (its usage2sc, mod2sc, usage_sc and
   emit), at https://github.com/ages2001/WINUSB, commit
   931b07fed072d1234be0c9c70c0760d43a746722, which carries no notice of its
   own; held to it by scripts/arrival/dos-ranges.json (design record 0003,
   sections 2 and 3). The rest of hid.c is not carried: the key state, typematic
   and the device's side are rdc-usb-function-drivers' HID core's (D7), which gives
   this file one event a key (rdcu_key_event, written new, below, with
   Alt+Print Screen as SysRq, record 0003, section 3.1), and the typematic
   setting of INT 16h function 03h converted for the core (rdcu_typematic,
   written new, section 3.2). */
#include "rdcukey.h"

/* USB usage -> set 1 scan code. 0x00XX plain, 0xE0XX extended, 0xFFxx special */
#define SC_PRTSC 0xFF01
#define SC_PAUSE 0xFF02
static const u16 usage2sc[0x68] = {
    0, 0, 0, 0,
    0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, 0x32, 0x31, 0x18, 0x19,  /* a-p */
    0x10, 0x13, 0x1F, 0x14, 0x16, 0x2F, 0x11, 0x2D, 0x15, 0x2C,                                      /* q-z */
    0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B,                                      /* 1-0 */
    0x1C, 0x01, 0x0E, 0x0F, 0x39, 0x0C, 0x0D, 0x1A, 0x1B, 0x2B, 0x2B, 0x27, 0x28, 0x29, 0x33, 0x34,  /* 28-37 */
    0x35, 0x3A,                                                                                        /* / caps */
    0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x40, 0x41, 0x42, 0x43, 0x44, 0x57, 0x58,                          /* F1-F12 */
    SC_PRTSC, 0x46, SC_PAUSE,
    0xE052, 0xE047, 0xE049, 0xE053, 0xE04F, 0xE051, 0xE04D, 0xE04B, 0xE050, 0xE048,                  /* nav */
    0x45, 0xE035, 0x37, 0x4A, 0x4E, 0xE01C, 0x4F, 0x50, 0x51, 0x4B, 0x4C, 0x4D, 0x47, 0x48, 0x49, 0x52,
    0x53, 0x56, 0xE05D, 0xE05E, 0x59
};
static const u16 mod2sc[8] = { 0x1D, 0x2A, 0x38, 0xE05B, 0xE01D, 0x36, 0xE038, 0xE05C };

static u16 usage_sc(u8 u)
{
    if (u < ARRAY_SIZE(usage2sc)) return usage2sc[u];
    switch (u) {
    case 0x87: return 0x73;     /* Ro */
    case 0x88: return 0x70;     /* Katakana/Hiragana */
    case 0x89: return 0x7D;     /* Yen */
    case 0x8A: return 0x79;     /* Henkan */
    case 0x8B: return 0x7B;     /* Muhenkan */
    }
    return 0;
}
#if defined(RDCU_WIN386_INPUT) || defined(RDCU_TEST_ENH_INPUT)
#define emit_key(source, usage, bytes, count) plat_key(source, usage, bytes, count)
#define KEY_SOURCE unsigned source,
#else
#define emit_key(source, usage, bytes, count) plat_key(bytes, count)
#define KEY_SOURCE
#endif

static void emit(KEY_SOURCE u8 usage, u16 sc, int brk)
{
    u8 b[8];
    int n = 0;

    (void)usage;
    if (sc == SC_PRTSC) {
        if (!brk) { b[0] = 0xE0; b[1] = 0x2A; b[2] = 0xE0; b[3] = 0x37; }
        else { b[0] = 0xE0; b[1] = 0xB7; b[2] = 0xE0; b[3] = 0xAA; }
        emit_key(source, usage, b, 4);
        return;
    }
    if (sc == SC_PAUSE) {
        if (!brk) {
            static const u8 p[6] = { 0xE1, 0x1D, 0x45, 0xE1, 0x9D, 0xC5 };
            emit_key(source, usage, p, 6);
        }
        return;
    }
    if (!sc) return;
    if (sc & 0xFF00) b[n++] = 0xE0;
    b[n++] = (u8)((sc & 0x7F) | (brk ? 0x80 : 0));
    emit_key(source, usage, b, n);
}

/* modifier keys held on all keyboards together, as WINUSB counts them */
static u8 modcount[8];

/* Print Screen held, and whether it is SysRq (design record 0003, section 3.1):
   fixed at its press and kept to its release, so that the release is the break
   of what the BIOS saw pressed */
#if defined(RDCU_WIN386_INPUT) || defined(RDCU_TEST_ENH_INPUT)
static u8 prtsc_down[RDCU_KEY_SOURCES], prtsc_sysrq[RDCU_KEY_SOURCES];
#else
static u8 prtsc_down[1], prtsc_sysrq[1];
#endif

#if defined(RDCU_WIN386_INPUT) || defined(RDCU_TEST_ENH_INPUT)
#define emit_sc(source, usage, sc, brk) emit(source, usage, sc, brk)
#else
#define emit_sc(source, usage, sc, brk) emit(usage, sc, brk)
#endif

/* One key event of the HID core: a usage of the Keyboard page (modifiers E0h to
   E7h), pressed or released; a typematic repeat is a further press. */
void rdcu_key_event(KEY_SOURCE u32 usage, int brk)
{
#if defined(RDCU_WIN386_INPUT) || defined(RDCU_TEST_ENH_INPUT)
    if (source >= RDCU_KEY_SOURCES) return;
#else
    const unsigned source = 0;
#endif
    if (usage >= 0xE0 && usage <= 0xE7) {
        u32 i = usage - 0xE0;
        if (!brk) {
            if (modcount[i]++ == 0) emit_sc(0, (u8)usage, mod2sc[i], 0);
        } else if (modcount[i] && --modcount[i] == 0) {
            emit_sc(0, (u8)usage, mod2sc[i], 1);
        }
        return;
    }
    if (usage > 0xFF) return;
    if (usage == 0x46) {
        /* Alt+Print Screen is SysRq, set 1 54h and D4h with no E0h, as an enhanced
           keyboard and USBNT send it (roadmap question 64); either Alt (usages E2h,
           E6h) counted down at the press */
        if (!brk && !prtsc_down[source]) {
            prtsc_down[source] = 1;
            prtsc_sysrq[source] = (u8)(modcount[2] || modcount[6]);
        }
        if (prtsc_sysrq[source]) {
            u8 b = (u8)(brk ? 0xD4 : 0x54);
            emit_key(source, (u8)usage, &b, 1);
        } else {
            emit_sc(source, (u8)usage, SC_PRTSC, brk);
        }
        if (brk) prtsc_down[source] = prtsc_sysrq[source] = 0;
        return;
    }
    emit_sc(source, (u8)usage, usage_sc((u8)usage), brk);
}

/* INT 16h AX=0305h's BX (BH the delay, BL the rate, as the AT keyboard's command
   F3h takes them) as the HID core takes them (design record 0003, section 3.2):
   the delay (BH + 1) x 250 ms; the period (8 + A) x 2^B x 4.17 ms, A bits 0 to 2
   and B bits 3 and 4 of BL (the PC AT Technical Reference, keyboard command F3h),
   given as the nearest whole number of repeats a second. 0 for a value out of
   range, which changes nothing. */
int rdcu_typematic(u32 bx, u32 *delay_ms, u32 *rate)
{
    u32 bl = bx & 0xFF, bh = (bx >> 8) & 0xFF, us;
    if (bl > 0x1F || bh > 3) return 0;
    *delay_ms = (bh + 1) * 250;
    us = (8 + (bl & 7)) * (1UL << ((bl >> 3) & 3)) * 4170UL;
    *rate = (1000000UL + us / 2) / us;
    return 1;
}
