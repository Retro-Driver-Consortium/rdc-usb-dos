/* spdmodel.c - src/common/rdcuspd.c: the body's pointer speed, the relative
   motion of a mouse scaled by the percentage of the switch /SPEED:n (design
   record 0003, section 6.2).

   Written new in rdc-usb-dos; test code, not a driver of this project. Built
   for the build host and run by scripts\build.ps1 and scripts/build.sh; a
   failure stops the build, and altered copies of rdcuspd.c must each fail it.

   The unit keeps two remainders between calls, so this test runs one sequence
   of reports and holds the arithmetic that the header states: the percentage
   is twice the byte the shell set, 0 and 100 percent leave the motion as it
   is, and every other percentage is applied with the truncation toward zero
   and the remainder kept, one for each axis. The model's own remainders start
   at zero with the unit's. */
#include <stdio.h>
#include "rdcuspd.h"

static unsigned checks, failures;
static long rx, ry;                     /* the model's remainders, as the unit keeps them */

/* one report: the unit's and the model's answers compared, the model's
   remainders moved on as the unit's are documented to move */
static void step(int mspeed, int dx, int dy, const char *what)
{
    long pct = (long)mspeed * 2L;
    long x, y;
    int ex = dx, ey = dy;
    int gx, gy;

    rdcu_mspeed = (u8)mspeed;
    if (pct != 0 && pct != 100) {
        x = (long)dx * pct + rx;
        y = (long)dy * pct + ry;
        ex = (int)(x / 100L);
        ey = (int)(y / 100L);
        rx = x - (long)ex * 100L;
        ry = y - (long)ey * 100L;
    }
    gx = dx;
    gy = dy;
    mouse_speed(&gx, &gy);
    checks++;
    if (gx != ex || gy != ey) {
        failures++;
        printf("spdmodel: FAIL %s: speed %d: got %d,%d, expected %d,%d\n",
               what, mspeed, gx, gy, ex, ey);
    }
}

/* a run of equal reports, each compared, for the patterns the remainders make */
static void run(int mspeed, int dx, int dy, int n, const char *what)
{
    int i;
    for (i = 0; i < n; i++) step(mspeed, dx, dy, what);
}

int main(void)
{
    /* no speed byte: 100 percent, the motion as it is, negative too */
    step(0, 7, -9, "0 percent");
    step(0, -1234, 5678, "0 percent, large");
    /* half the percentage is what the byte holds: 50 is 100 percent, untouched */
    step(50, 7, -9, "100 percent");
    step(50, -1234, 5678, "100 percent, large");
    /* 200 percent doubles, and leaves no remainder */
    step(100, 3, -3, "200 percent");
    step(100, -40, 40, "200 percent, tens");
    /* 50 percent: one count in two, the remainder kept; the second count makes one */
    run(25, 1, 1, 6, "50 percent, one at a time");
    /* the same downward: the truncation is toward zero, so the remainder is negative */
    run(25, -1, -1, 6, "50 percent, down");
    /* 26 percent, the smallest whole percentage above a quarter: a count in four */
    run(13, 1, -1, 12, "26 percent, one at a time");
    /* the axes keep separate remainders: x moves, y stays put */
    run(25, 1, 0, 4, "50 percent, x only");
    run(25, 0, 1, 4, "50 percent, y only");
    /* 300 and 400 percent */
    step(150, 2, -2, "300 percent");
    step(200, 7, -7, "400 percent");
    step(200, -7, 7, "400 percent, down");
    /* a percentage that is not whole in counts, 74 percent */
    run(37, 27, -27, 8, "74 percent");
    /* the byte's top: 510 percent */
    step(255, 100, -100, "510 percent");
    step(255, -1, 1, "510 percent, one at a time");
    /* another run at 50 percent after the faster reports: the remainders are not lost */
    run(25, 3, -3, 9, "50 percent after 510");
    /* and at 100 percent the motion is still untouched, whatever is left over */
    step(50, 5, -5, "100 percent after the rest");
    printf("spdmodel: %u checks, %u failures\n", checks, failures);
    return failures != 0;
}
