/* rdcuwbv.c - the DOS driver's rule for taking the boot group back after Windows 3.x in
   386 enhanced mode started from the BIOS's USB disk (design record 0051, section 5.5),
   apart from what it acts on. Nothing calls it yet: the quiesce at 1605h, the boot gate
   and the enhanced mode driver's take of the group (sections 5.1 to 5.4) are not built.

   Written new in rdc-usb-dos. It reads only what it is given: u32 (rdcucpu.h) is the
   includer's. Built by tests/dos-host/wbvmodel.c, which gives it the block's words. */

#define WBV_FUNCS       8u

#define WBV_KEEP        0u      /* never taken: running as the quiesce left it */
#define WBV_START       1u      /* started afresh by the owed start */
#define WBV_OFF         2u      /* left off for the run, no register of it touched */

/* what the VxD left in the hand-over block, and what DOS knows of its own offer */
struct wbv_block {
    u32 valid;                  /* the offer was validated (record 0010, section 19.8) */
    u32 generation;             /* DOS's own, never 0 */
    u32 taken;                  /* the start marker: the generation it was written for, 0 never */
    u32 outcome;                /* the generation the exit's outcome was published for, 0 none */
    u32 safe;                   /* that outcome says safe to return */
    u32 clean;                  /* the row of a function halted, fenced and its IRQ line proved */
};

/* one function of the boot group */
struct wbv_func {
    u32 bdf;
    u32 row;                    /* the row the VxD published */
};

/* The functions of one PCI device, an EHCI and its companions, go together */
static u32 wbv_group(u32 bdf)
{
    return bdf >> 3;
}

static u32 wbv_one(const struct wbv_block *b, u32 row)
{
    if (!b->valid || b->generation == 0) return WBV_OFF;
    if (b->taken == 0) return WBV_KEEP;
    if (b->taken != b->generation || b->outcome != b->generation || !b->safe) return WBV_OFF;
    return row == b->clean ? WBV_START : WBV_OFF;
}

/* rule[i] for each of the n functions; 0 where n is past the group's limit, when nothing
   is written and nothing of the group may be touched */
static u32 wbv_rules(const struct wbv_block *b, const struct wbv_func *f, u32 n, u32 *rule)
{
    u32 i, j;
    if (n > WBV_FUNCS) return 0;
    for (i = 0; i < n; i++) {
        rule[i] = wbv_one(b, f[i].row);
        for (j = 0; j < n; j++)
            if (wbv_group(f[j].bdf) == wbv_group(f[i].bdf) && wbv_one(b, f[j].row) == WBV_OFF)
                rule[i] = WBV_OFF;
    }
    return 1;
}

/* The take-back is one transition: at the first real-mode disk call, 1606h or a second
   1605h, whichever comes first. 1 once for each generation; *done is the caller's, 0 at
   the start of the run. */
static u32 wbv_once(u32 *done, u32 generation)
{
    if (generation == 0 || *done == generation) return 0;
    *done = generation;
    return 1;
}

/* A real-mode INT 13h call for a matched disk on a function ruled r is admitted: the
   function kept running, or started after its rule */
static u32 wbv_admit(u32 r, u32 started)
{
    return r == WBV_KEEP || (r == WBV_START && started);
}
