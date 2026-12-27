/* ctxchg.h - rdcuctx.c's two helpers for rdcusvc.c and rdcutsv.c in the
   contract models, which link no work context (rdcuctx.c needs rdcuswt.asm).
   The models run on one thread: a plain exchange stands for XCHG. And
   rdcutbb.c's table load, which they need not: they call the part by its
   own names.

   Written new in rdc-usb-dos; test code. */
unsigned long rdcu_tsv_xchg(volatile unsigned long *p, unsigned long v)
{
    unsigned long old = *p;
    *p = v;
    return old;
}

void rdcu_tsv_fine(struct rdcu_tsv_fine *f, unsigned long ticks, unsigned long *lo, unsigned long *hi)
{
    if (ticks < f->last) f->hi++;
    f->last = ticks;
    *lo = ticks;
    *hi = f->hi;
}

void rdcu_tbp_load(unsigned own)
{
    (void)own;
}

void rdcu_srp_load(unsigned own)
{
    (void)own;
}

void rdcu_sndp_load(unsigned own)
{
    (void)own;
}

void rdcu_camp_load(unsigned own)
{
    (void)own;
}
