/* sftmodel.c - host test of the walk of DOS's system file table and FCB table
   for a file open on a drive (src/vxd/rdcuvsft.c, design record 0010, section
   24.4), over a machine's memory made here.

   Written new in rdc-usb-dos; test code. */
#include <stdio.h>
#include <string.h>
#include "rdcuvsft.h"
#include "rdcuvsft.c"

#define MEM_BYTES       0x20000UL
#define LOL             0x1000UL
#define FILES           0x2000UL
#define FILES2          0x6000UL
#define FCBS            0xA000UL
#define DRIVE_C         (1UL << 2)

static unsigned char mem[MEM_BYTES];
static unsigned long hole_from, hole_to;    /* memory that cannot be read */
static int failures;

static void check(int ok, const char *what)
{
    if (ok) return;
    printf("FAIL %s\n", what);
    failures++;
}

static int rd(void *context, unsigned long linear, void *to, unsigned n)
{
    (void)context;
    if (linear >= MEM_BYTES || n > MEM_BYTES - linear) return 0;
    if (linear < hole_to && linear + n > hole_from) return 0;
    memcpy(to, mem + linear, n);
    return 1;
}

static void word(unsigned long at, unsigned v)
{
    mem[at] = (unsigned char)v;
    mem[at + 1] = (unsigned char)(v >> 8);
}

/* a far pointer at `at` to the linear address, or the end mark */
static void farp(unsigned long at, unsigned long linear)
{
    if (linear == 0xFFFFFFFFUL) {
        word(at, 0xFFFF);
        word(at + 2, 0xFFFF);
    } else {
        word(at, (unsigned)(linear & 15));
        word(at + 2, (unsigned)(linear >> 4));
    }
}

static void entry(unsigned long block, unsigned i, unsigned handles, unsigned info)
{
    unsigned long at = block + 6 + i * 59UL;
    word(at, handles);
    word(at + 5, info);
}

/* two blocks of files, one of FCBs, nothing open */
static void fresh(void)
{
    memset(mem, 0, sizeof(mem));
    hole_from = hole_to = 0;
    farp(LOL + 4, FILES);
    farp(LOL + 0x1A, FCBS);
    farp(FILES, FILES2);
    word(FILES + 4, 5);
    farp(FILES2, 0xFFFFFFFFUL);
    word(FILES2 + 4, 40);
    farp(FCBS, 0xFFFFFFFFUL);
    word(FCBS + 4, 4);
}

static int walk(void)
{
    return rdcu_sft_open(rd, 0, LOL, DRIVE_C);
}

int main(void)
{
    fresh();
    check(walk() == RDCU_SFT_NONE, "nothing open");
    check(rdcu_sft_open(rd, 0, 0, DRIVE_C) == RDCU_SFT_UNKNOWN, "no List of Lists: cannot be told");

    fresh();
    entry(FILES, 0, 1, 2);
    check(walk() == RDCU_SFT_OPEN, "a file open in the first block");
    fresh();
    entry(FILES2, 39, 1, 2);
    check(walk() == RDCU_SFT_OPEN, "a file open as the last entry of the second block");
    fresh();
    entry(FCBS, 3, 1, 2);
    check(walk() == RDCU_SFT_OPEN, "a file open by an FCB");
    fresh();
    entry(FILES, 0, 0xFFFF, 2);
    check(walk() == RDCU_SFT_OPEN, "a count of FFFFh is not a free entry");
    fresh();
    entry(FILES, 0, 0x100, 2);
    check(walk() == RDCU_SFT_OPEN, "the count's high byte counts");
    fresh();
    entry(FILES, 0, 1, 0x42);
    check(walk() == RDCU_SFT_OPEN, "a file not yet written to is open all the same");

    fresh();
    entry(FILES, 0, 0, 2);
    entry(FILES, 1, 1, 3);
    entry(FILES, 2, 1, 0x8002);
    entry(FILES, 3, 1, 0x0082);
    entry(FILES, 4, 1, 0x0022);
    check(walk() == RDCU_SFT_NONE, "closed, other drive, remote and device entries do not count");
    check(rdcu_sft_open(rd, 0, LOL, DRIVE_C | (1UL << 3)) == RDCU_SFT_OPEN, "any of the device's drives");
    fresh();
    entry(FILES, 5, 1, 2);
    check(walk() == RDCU_SFT_NONE, "an entry past the block's count is not read");

    /* what cannot be read or followed */
    fresh();
    hole_from = LOL;
    hole_to = LOL + 0x40;
    check(walk() == RDCU_SFT_UNKNOWN, "the List of Lists cannot be read");
    fresh();
    hole_from = FILES2;
    hole_to = FILES2 + 6;
    check(walk() == RDCU_SFT_UNKNOWN, "a block's header cannot be read");
    fresh();
    hole_from = FILES2 + 6 + 20 * 59UL;
    hole_to = hole_from + 1;
    check(walk() == RDCU_SFT_UNKNOWN, "an entry cannot be read");
    fresh();
    hole_from = FCBS;
    hole_to = FCBS + 6;
    check(walk() == RDCU_SFT_UNKNOWN, "the FCB table cannot be read");
    fresh();
    hole_from = FILES;
    hole_to = FILES + 6;
    entry(FCBS, 0, 1, 2);
    check(walk() == RDCU_SFT_OPEN, "a file seen open is said so whatever else cannot be read");
    fresh();
    farp(FILES, FILES);
    check(walk() == RDCU_SFT_UNKNOWN, "a chain that does not end");
    fresh();
    word(FILES + 4, 256);
    check(walk() == RDCU_SFT_UNKNOWN, "a count no table has");
    fresh();
    farp(LOL + 4, 0);
    check(walk() == RDCU_SFT_UNKNOWN, "a null pointer is no table");

    if (!failures) printf("sftmodel: passed\n");
    return failures ? 1 : 0;
}
