/* keymodel.c - src/common/rdcukey.c against the bytes an enhanced keyboard
   sends and the AT keyboard's typematic table (design record 0003, sections
   3.1 and 3.2).

   Written new in rdc-usb-dos; test code, not a driver of this project. Built
   for the build host with Open Watcom 2 and run by scripts\build.ps1 -Target
   src; a failure stops the build.

   plat_key is this file's: it appends the bytes rdcukey.c gives to a buffer,
   which each case compares with the bytes it expects. Every case starts with
   no key held, as the one before it leaves the translation. */
#include <stdio.h>
#include <string.h>
#include "rdcukey.h"

static u8 out[256];
static int nout;
static unsigned checks, failures;

void plat_key(const u8 *sc, int n)
{
    while (n-- > 0 && nout < (int)sizeof(out)) out[nout++] = *sc++;
}

#define DN 0
#define UP 1
#define END 0xFFFF

/* a sequence of events (usage, DN or UP pairs, ended by END) and the bytes
   expected of it */
static void expect(const char *name, const u16 *ev, const u8 *want, int nwant)
{
    int i, ok;
    nout = 0;
    for (i = 0; ev[i] != END; i += 2) rdcu_key_event(ev[i], ev[i + 1]);
    ok = nout == nwant && memcmp(out, want, (size_t)nwant) == 0;
    checks++;
    if (!ok) {
        failures++;
        printf("keymodel: FAIL %s: got", name);
        for (i = 0; i < nout; i++) printf(" %02X", out[i]);
        printf(", want");
        for (i = 0; i < nwant; i++) printf(" %02X", want[i]);
        printf("\n");
    }
}

#define EXPECT(name, ev, want) expect(name, ev, want, (int)sizeof(want))

static void keys(void)
{
    /* section 3.1: Alt+Print Screen, either Alt, made, repeated twice, released */
    static const u16 la[] = { 0xE2, DN, 0x46, DN, 0x46, DN, 0x46, DN, 0x46, UP, 0xE2, UP, END };
    static const u8 la_w[] = { 0x38, 0x54, 0x54, 0x54, 0xD4, 0xB8 };
    static const u16 ra[] = { 0xE6, DN, 0x46, DN, 0x46, DN, 0x46, UP, 0xE6, UP, END };
    static const u8 ra_w[] = { 0xE0, 0x38, 0x54, 0x54, 0xD4, 0xE0, 0xB8 };
    /* Print Screen alone: WINUSB's bytes, its repeat the same four */
    static const u16 ps[] = { 0x46, DN, 0x46, DN, 0x46, UP, END };
    static const u8 ps_w[] = { 0xE0, 0x2A, 0xE0, 0x37, 0xE0, 0x2A, 0xE0, 0x37, 0xE0, 0xB7, 0xE0, 0xAA };
    /* Alt let go before Print Screen: the release is still SysRq's */
    static const u16 af[] = { 0xE2, DN, 0x46, DN, 0xE2, UP, 0x46, DN, 0x46, UP, END };
    static const u8 af_w[] = { 0x38, 0x54, 0xB8, 0x54, 0xD4 };
    /* Alt pressed while Print Screen is held: Print Screen's repeat and break */
    static const u16 al[] = { 0x46, DN, 0xE2, DN, 0x46, DN, 0x46, UP, 0xE2, UP, END };
    static const u8 al_w[] = { 0xE0, 0x2A, 0xE0, 0x37, 0x38, 0xE0, 0x2A, 0xE0, 0x37, 0xE0, 0xB7, 0xE0, 0xAA, 0xB8 };
    /* both Alts, one let go before the press: still SysRq; then Print Screen
       alone again, so the state was not kept */
    static const u16 bo[] = { 0xE2, DN, 0xE6, DN, 0xE2, UP, 0x46, DN, 0x46, UP, 0xE6, UP, 0x46, DN, 0x46, UP, END };
    static const u8 bo_w[] = { 0x38, 0xE0, 0x38, 0xB8, 0x54, 0xD4, 0xE0, 0xB8,
                               0xE0, 0x2A, 0xE0, 0x37, 0xE0, 0xB7, 0xE0, 0xAA };
    /* Ctrl or Shift with Print Screen: no SysRq, WINUSB's bytes */
    static const u16 cp[] = { 0xE0, DN, 0x46, DN, 0x46, UP, 0xE0, UP, END };
    static const u8 cp_w[] = { 0x1D, 0xE0, 0x2A, 0xE0, 0x37, 0xE0, 0xB7, 0xE0, 0xAA, 0x9D };
    /* a release with no press seen (a key held across the take-over): Print
       Screen's break */
    static const u16 rl[] = { 0x46, UP, END };
    static const u8 rl_w[] = { 0xE0, 0xB7, 0xE0, 0xAA };
    /* Alt with another key: not changed */
    static const u16 at[] = { 0xE2, DN, 0x2B, DN, 0x2B, UP, 0xE2, UP, END };
    static const u8 at_w[] = { 0x38, 0x0F, 0x8F, 0xB8 };
    /* Pause: WINUSB's sequence at the press, nothing at the release */
    static const u16 pa[] = { 0x48, DN, 0x48, UP, END };
    static const u8 pa_w[] = { 0xE1, 0x1D, 0x45, 0xE1, 0x9D, 0xC5 };
    EXPECT("left Alt+Print Screen, two repeats", la, la_w);
    EXPECT("right Alt+Print Screen, a repeat", ra, ra_w);
    EXPECT("Print Screen alone, a repeat", ps, ps_w);
    EXPECT("Alt let go first", af, af_w);
    EXPECT("Alt pressed late", al, al_w);
    EXPECT("both Alts, then Print Screen alone", bo, bo_w);
    EXPECT("Ctrl+Print Screen", cp, cp_w);
    EXPECT("a release with no press", rl, rl_w);
    EXPECT("Alt+Tab", at, at_w);
    EXPECT("Pause", pa, pa_w);
}

/* section 3.2: every BX of INT 16h AX=0305h in range, against the AT formula
   in its own arithmetic (period in tenths of a microsecond), and some out of
   range */
static void typematic(void)
{
    u32 bh, bl, d, r;
    static const u32 bad[] = { 0x0020, 0x00FF, 0x0400, 0x041F, 0xFF00, 0x0120 };
    for (bh = 0; bh < 4; bh++) {
        for (bl = 0; bl < 0x20; bl++) {
            double period = (8 + (bl & 7)) * (double)(1 << ((bl >> 3) & 3)) * 4.17;   /* ms */
            u32 want = (u32)(1000.0 / period + 0.5);
            checks++;
            if (!rdcu_typematic((bh << 8) | bl, &d, &r) || d != (bh + 1) * 250 || r != want || r < 2 || r > 30) {
                failures++;
                printf("keymodel: FAIL BX=%04lX: delay %lu, rate %lu, want %lu and %lu\n",
                       (unsigned long)((bh << 8) | bl), (unsigned long)d, (unsigned long)r,
                       (unsigned long)((bh + 1) * 250), (unsigned long)want);
            }
        }
    }
    for (bl = 0; bl < sizeof(bad) / sizeof(bad[0]); bl++) {
        d = r = 12345;
        checks++;
        if (rdcu_typematic(bad[bl], &d, &r) || d != 12345 || r != 12345) {
            failures++;
            printf("keymodel: FAIL BX=%04lX out of range was taken\n", (unsigned long)bad[bl]);
        }
    }
    /* the ends, as MODE CON RATE=32 DELAY=1 and RATE=1 DELAY=4 give them */
    checks++;
    if (!rdcu_typematic(0x0000, &d, &r) || d != 250 || r != 30) { failures++; printf("keymodel: FAIL BX=0000\n"); }
    checks++;
    if (!rdcu_typematic(0x031F, &d, &r) || d != 1000 || r != 2) { failures++; printf("keymodel: FAIL BX=031F\n"); }
}

int main(void)
{
    keys();
    typematic();
    printf("keymodel: %u checks, %u failures\n", checks, failures);
    return failures != 0;
}
