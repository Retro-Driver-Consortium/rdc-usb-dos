/* backmodel.c - the host test of rdcuback.c, the image's part of the disks found again
   after Windows: the units noted at a stop, the answers to RDCU_TA_BACK and the bound.
   Written new in rdc-usb-dos; test code. */
#include <stdio.h>

typedef unsigned long u32;
#define BACK_CALLS 100UL
static u32 kept = 0xFFFFFFFFUL;     /* what the block layer was last told to keep */
void blk_keep_units(u32 mask) { kept = mask; }

#include "rdcuback.c"

static int failed, checks;

static void is(u32 got, u32 want, const char *what)
{
    checks++;
    if (got != want) {
        printf("FAIL %s: %lu, expected %lu\n", what, got, want);
        failed++;
    }
}

int main(void)
{
    is(back_owed(0, 100), 0, "nothing noted");
    back_note(5);
    is(back_owed(0, 1000), 1, "both disks out");
    is(back_owed(1, 1500), 1, "one of two found");
    is(back_owed(2, 1600), 1, "another unit filled instead");
    is(back_owed(7, 1700), 0, "both found, and a third");
    is(back_owed(0, 1800), 0, "forgotten once answered");
    back_note(3);
    is(back_owed(1, 20000), 1, "the bound runs from the first ask");
    is(back_owed(1, 24999), 1, "inside the bound");
    is(back_owed(1, 25000), 0, "a disk pulled: the bound");
    is(back_owed(1, 25001), 0, "not waited for twice");
    back_note(1);
    is(back_owed(0, 0xFFFFF000UL), 1, "the clock near its wrap");
    is(back_owed(0, 0x00000100UL), 1, "across the wrap, inside the bound");
    is(back_owed(0, 0x00000400UL), 0, "across the wrap, at the bound");
    back_note(1);
    back_note(0);
    is(back_owed(0, 50), 0, "no disk before: nothing to wait for");
    back_note(0x8000);
    is(back_owed(0x7FFF, 60), 1, "the sixteenth unit");
    is(back_owed(0x8000, 70), 0, "the sixteenth unit found");
    back_note(1);
    {
        u32 i, got = 0;
        for (i = 0; i < 99; i++) got += back_owed(0, 500);
        is(got, 99, "the clock standing still: the asks before their bound");
        is(back_owed(0, 500), 0, "the clock standing still: the bound of asks");
    }
    printf("backmodel.c: %d checks, %d failures\n", checks, failed);
    return failed != 0;
}
