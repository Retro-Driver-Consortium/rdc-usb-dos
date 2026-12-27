/* rdcuback.c - RDCUDOS.SYS's image: the disks found again before DOS goes on after
   Windows (design record 0002, section 4.16). The stop at Windows' start takes every
   disk out and the start at its end finds them again in the worker's later passes, a
   second or more later; until then their letters are hidden, and a command given at
   once found "Invalid drive specification". So the stop for Windows'
   start is asked as RDCU_TA_STOPWIN, whose first call notes the units that hold a disk,
   and after the start the shell asks RDCU_TA_BACK until each of them holds one again, for at most
   BACK_MS of the image's own clock from the first ask, or BACK_CALLS asks should that
   clock stand still. A
   disk pulled while Windows ran costs that wait once and leaves its letter hidden, as
   before. Which disk is taken for which unit is not touched here. Written new in
   rdc-usb-dos; included by rdcuusbc.c, and by backmodel.c, its host test. */

#define BACK_MS 5000u
#ifndef BACK_CALLS
#define BACK_CALLS 4000000UL        /* some tens of seconds of calls: only a stopped clock gets there */
#endif

void blk_keep_units(u32 mask);      /* rdcublk.c: their slots go to another disk last */

static u32 back_mask;               /* bit n: unit n held a disk when the stop was asked */
static u32 back_t0, back_calls;

/* the stop for Windows' start begins: present as rdcu_stor_present answers */
static void back_note(u32 present)
{
    back_mask = present;
    back_calls = 0;
    blk_keep_units(present);
}

/* 1 while a noted unit holds no disk yet and the bound runs; 0 otherwise, and the
   noted units are forgotten */
static u32 back_owed(u32 present, u32 now)
{
    if (!back_mask) return 0;
    if (!back_calls) back_t0 = now;
    if ((present & back_mask) == back_mask || now - back_t0 >= BACK_MS || ++back_calls >= BACK_CALLS) {
        back_mask = 0;
        blk_keep_units(0);
        return 0;
    }
    return 1;
}
