/* SPDX-License-Identifier: GPL-2.0-or-later */
/* lapsteps.h - test code: compiled into rdculavh.c by build-builtin-386.py --steps for the
   guest rows of enh.py. A line at port E9h, an emulator's debug console, for each change of
   the pad's owner: which, what it came to, how long it took. No key and no byte of the pad. */
static void step_line(const char *what, int result, u32 since)
{
    char line[64];
    int i, n = ksnprintf(line, sizeof(line), "LAP %s %d, %lu ms, state %d vkd3 %u\n", what, result,
                         plat_ms() - since, state, vkd3);

    for (i = 0; i < n; ++i) outb(0xE9, (u8)line[i]);
}
#define STEP_START u32 step_at = plat_ms();
#define STEP_CAME_TO(what, result) step_line(what, result, step_at)
