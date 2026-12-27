/*
 * prbmodel.c - the callback probe's two rules, IOPL and RF (src/win386/rdcuvpbc.h), read on client frames.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include <stdio.h>
#include <string.h>

typedef unsigned long u32;
#define RDCU_CLIENT_DWORDS 27
enum { CLIENT_RES = 3, CLIENT_EAX = 7, CLIENT_ERROR, CLIENT_EIP, CLIENT_CS, CLIENT_EFLAGS };
#include "rdcuvpbc.h"

static u32 before[RDCU_CLIENT_DWORDS], after[RDCU_CLIENT_DWORDS];
static int checks, failures;

static void reading(u32 flags_before, u32 flags_after)
{
    unsigned i;

    for (i = 0; i < RDCU_CLIENT_DWORDS; ++i)
        before[i] = after[i] = 0x1000UL + i;
    before[CLIENT_EFLAGS] = flags_before;
    after[CLIENT_EFLAGS] = flags_after;
}

static void check(int got, int want, const char *what)
{
    ++checks;
    if (got != want) {
        ++failures;
        printf("FAIL %s\n", what);
    }
}

#define ONLY(a, b) rdcu_probe_iopl_only(before, after, (a), (b))

int main(void)
{
    unsigned i, bit;
    int passed = 0;

    reading(0x00020246UL, 0x00023246UL);
    check(ONLY(0, 0), 1, "IOPL 0 to 3 in V86 with nothing else");
    check(ONLY(0x20, 0x20), 0, "raised in protected mode");
    check(ONLY(0, 0x20), 0, "the mode changed too");
    check(ONLY(0x20, 0), 0, "the mode changed the other way");
    reading(0x00023246UL, 0x00020246UL);
    check(ONLY(0, 0), 0, "IOPL lowered");
    reading(0x00020246UL, 0x00021246UL);
    check(ONLY(0, 0), 0, "IOPL raised to 1 only");
    reading(0x00021246UL, 0x00023246UL);
    check(ONLY(0, 0), 0, "IOPL raised from 1");
    reading(0x00000246UL, 0x00003246UL);
    check(ONLY(0, 0), 0, "a client that is not V86");
    reading(0x00020246UL, 0x00020246UL);
    check(ONLY(0, 0), 0, "nothing differs");
    reading(0x00030246UL, 0x00023246UL);
    check(ONLY(0, 0), 1, "with RF cleared, which is passed on its own");
    reading(0x00020246UL, 0x00033246UL);
    check(ONLY(0, 0), 0, "with RF set");

    for (bit = 0; bit < 32; ++bit) {            /* one other flag at the same time */
        if (bit == 12 || bit == 13)
            continue;
        reading(0x00020246UL, 0x00023246UL ^ (1UL << bit));
        passed += ONLY(0, 0);
    }
    check(passed, 0, "one other flag changed at the same time");
    passed = 0;
    for (i = 0; i < RDCU_CLIENT_DWORDS; ++i) {  /* one other register at the same time */
        if (i == CLIENT_EFLAGS || i == CLIENT_RES || i == CLIENT_ERROR)
            continue;
        reading(0x00020246UL, 0x00023246UL);
        after[i] ^= 1;
        passed += ONLY(0, 0);
    }
    check(passed, 0, "one register changed at the same time");

#define RF(a, b) rdcu_probe_rf_alone(before, after, (a), (b))
    reading(0x00010246UL, 0x00000246UL);
    check(RF(0x20, 0x20), 1, "RF cleared alone");
    check(RF(0, 0x20), 0, "RF cleared and the mode changed");
    reading(0x00000206UL, 0x00010206UL);
    check(RF(0x20, 0x20), 1, "RF set alone");
    reading(0x00020206UL, 0x00030206UL);
    check(RF(0, 0), 1, "RF set alone in V86");
    reading(0x00000206UL, 0x00000206UL);
    check(RF(0, 0), 0, "nothing differs: nothing to count apart");
    passed = 0;
    for (bit = 0; bit < 32; ++bit) {            /* RF with one other flag */
        if (bit == 16)
            continue;
        reading(0x00000206UL, 0x00010206UL ^ (1UL << bit));
        passed += RF(0, 0);
    }
    check(passed, 0, "RF together with another flag is not RF alone");
    passed = 0;
    for (i = 0; i < RDCU_CLIENT_DWORDS; ++i) {  /* RF with one register */
        if (i == CLIENT_EFLAGS || i == CLIENT_RES || i == CLIENT_ERROR)
            continue;
        reading(0x00000206UL, 0x00010206UL);
        after[i] ^= 1;
        passed += RF(0, 0);
    }
    check(passed, 0, "RF together with a register is not RF alone");

    printf("prbmodel: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
