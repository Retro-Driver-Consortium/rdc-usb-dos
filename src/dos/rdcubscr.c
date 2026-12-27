/* rdcubscr.c - the INIT BIOS sector buffer (record 0002, section 4.49).
   Included by rdcustor.c and by the host model. */
#define SCRATCH_TOP     0xA000u
#define SCRATCH_GUARD   0x100u
#define SCRATCH_SECTOR  32u
#define SCRATCH_BLOCKS  512u
#define SCRATCH_REACH 0x1000u

/* DOS does not allocate between selection and the BIOS reads. Keep its
   ownership ranges sorted so the live IVT can be checked before each read. */
static struct scratch_block {
    u16 header, end;
    u16 owner;
} scratch_blocks[SCRATCH_BLOCKS];
static unsigned scratch_count, scratch_segment;
static int scratch_announced, scratch_tail;

static unsigned scratch_word(const volatile u8 *p)
{
    return p[0] | ((unsigned)p[1] << 8);
}

static int scratch_bad(const char *reason, unsigned at)
{
    kprintf("BIOS sector buffer own (MCB chain: %s at %04x)\n", reason, at);
    return 0;
}

static int scratch_chain(const volatile u8 *low, unsigned first)
{
    unsigned at = first;
    scratch_count = 0;
    if (!first) return scratch_bad("missing first MCB", at);
    while (at < SCRATCH_TOP && scratch_count < SCRATCH_BLOCKS) {
        const volatile u8 *mcb = low + ((u32)at << 4);
        unsigned mark = mcb[0];
        unsigned next = (u16)(at + 1u + scratch_word(mcb + 3));
        if (mark != 'M' && mark != 'Z') return scratch_bad("bad mark", at);
        if (next <= at) return scratch_bad("not increasing", at);
        if (next > SCRATCH_TOP) {
            if (mark == 'Z') return scratch_bad("past top", at);
            /* The UMB link is outside the conventional ownership ranges. */
            return 1;
        }
        scratch_blocks[scratch_count].header = (u16)at;
        scratch_blocks[scratch_count].end = (u16)next;
        scratch_blocks[scratch_count++].owner = scratch_word(mcb + 1);
        at = next;
        if (mark == 'Z') return 1;
    }
    if (at < SCRATCH_TOP) return scratch_bad("too many blocks", at);
    return 1;
}

static int scratch_owned(unsigned seg)
{
    unsigned lo = 0, hi = scratch_count;
    while (lo < hi) {
        unsigned mid = lo + (hi - lo) / 2;
        const struct scratch_block *b = &scratch_blocks[mid];
        if (seg <= b->header) hi = mid;
        else if (seg >= b->end) lo = mid + 1;
        else return b->owner != 0;
    }
    return 0;
}

static int scratch_loader_owner(unsigned owner, unsigned first,
                                unsigned ss)
{
    return ss >= first && owner && owner <= ss &&
           ss - owner <= SCRATCH_GUARD;
}

static int scratch_in_tail(const struct scratch_block *tail, unsigned para)
{
    return para > tail->header && para < tail->end;
}

struct scratch_vector {
    unsigned index, seg, off;
};

static unsigned scratch_vectors(const volatile u8 *low, unsigned first,
                                unsigned ceiling, const struct scratch_block *tail,
                                unsigned candidate, struct scratch_vector *last)
{
    unsigned n;
    for (n = 0; n < 256; ++n) {
        const volatile u8 *entry = low + n * 4;
        unsigned seg, off, para, bound;
        /* The CP/M compatibility CALL FAR spans both slots. */
        if (n == 0x30 || n == 0x31) continue;
        seg = scratch_word(entry + 2);
        off = scratch_word(entry);
        para = seg + (off >> 4);
        bound = seg < first ? first : seg;
        /* Keep the handler's whole segment clear when its entry is in
           unowned memory at or above the first MCB. */
        if (para >= first && bound < ceiling &&
            (!scratch_owned(para) ||
             (tail && para >= candidate && scratch_in_tail(tail, para)))) {
            ceiling = bound;
            if (last) {
                last->index = n;
                last->seg = seg;
                last->off = off;
            }
        }
    }
    return ceiling;
}

/* At exactly 64 KB below the candidate, remember which targets were
   present at selection. A new target at that boundary retires the sector. */
static u32 scratch_edge[256];
static struct scratch_vector scratch_limit;

static int scratch_tail_gap(const volatile u8 *low, const struct scratch_block *tail,
                            unsigned candidate, unsigned cutoff,
                            struct scratch_vector *last)
{
    unsigned n, nearest = 0;
    int lowered = last && last->index != 0x100u;
    for (n = 0; n < 256; ++n) {
        const volatile u8 *entry = low + n * 4;
        unsigned seg, off, para, reach;
        if (n == 0x30 || n == 0x31) continue;
        seg = scratch_word(entry + 2);
        off = scratch_word(entry);
        para = seg + (off >> 4);
        reach = para + SCRATCH_REACH;
        if (last) scratch_edge[n] = 0;
        if (!scratch_in_tail(tail, para) || para >= cutoff) continue;
        if (!last) {
            if (reach > candidate ||
                (reach == candidate && scratch_edge[n] != (u32)off + 1u)) return 0;
        } else {
            if (reach == candidate) scratch_edge[n] = (u32)off + 1u;
            if (reach > candidate || para > nearest) {
                nearest = para;
                if (reach > candidate || !lowered) {
                    last->index = n;
                    last->seg = seg;
                    last->off = off;
                }
            }
            if (reach > candidate) return 0;
        }
    }
    return 1;
}

static unsigned scratch_own(const char *reason)
{
    scratch_segment = 0;
    kprintf("BIOS sector buffer own (%s)\n", reason);
    return 0;
}

static unsigned scratch_no_room(unsigned first, unsigned stack, unsigned ret,
                                unsigned packet, unsigned bounds, unsigned guard,
                                unsigned ceiling, const struct scratch_vector *last,
                                const volatile u8 *low, int tried, unsigned candidate,
                                const char *reason)
{
    static const char hex[] = "0123456789abcdef";
    char blocks[12 * 12 + 1], *p = blocks;
    unsigned i = scratch_count > 12 ? scratch_count - 12 : 0;
    const struct scratch_block *tail = scratch_count ? &scratch_blocks[scratch_count - 1] : 0;
    struct scratch_vector below = { 0x100u, 0, 0 };
    unsigned targets = 0;
    u32 nearest = 0, start = (u32)candidate << 4;
    if (tried) {
        unsigned n;
        for (n = 0; n < 256; ++n) {
            const volatile u8 *entry = low + n * 4;
            unsigned seg, off, para;
            u32 target;
            if (n == 0x30 || n == 0x31) continue;
            seg = scratch_word(entry + 2);
            off = scratch_word(entry);
            target = ((u32)seg << 4) + off;
            para = (unsigned)(target >> 4);
            if (!scratch_in_tail(tail, para)) continue;
            ++targets;
            if (target < start && target > nearest) {
                nearest = target;
                below.index = n;
                below.seg = seg;
                below.off = off;
            }
        }
    }
    for (; i < scratch_count; ++i) {
        const struct scratch_block *b = &scratch_blocks[i];
        unsigned j;
        p[0] = ' ';
        p[5] = ':';
        for (j = 0; j < 4; ++j) {
            unsigned shift = 12 - 4 * j;
            p[1 + j] = hex[(b->header >> shift) & 15];
            p[6 + j] = hex[(b->end >> shift) & 15];
        }
        p[10] = ':';
        p[11] = hex[b->owner != 0];
        p += 12;
    }
    *p = 0;
    kprintf("BIOS sector buffer own (no room) mcb=%04x n=%x ss=%04x ret=%04x pkt=%04x ceil=%04x/%04x/%04x ivt=%02x@%04x:%04x "
            "owner=%04x ownerok=%u tail=%04x:%04x why=%s tried=%u targets=%u below=%02x@%04x:%04x gap=%lx bytes\n",
            first, scratch_count, stack, ret, packet, bounds, guard, ceiling,
            last->index, last->seg, last->off, tail ? tail->owner : 0,
            tried, tail ? tail->header : 0, tail ? tail->end : 0, reason, tried, targets,
            below.index, below.seg, below.off, (unsigned long)(nearest ? start - nearest : 0));
    kprintf("BIOS sector buffer MCBs%s\n", blocks);
    return 0;
}

static unsigned bios_scratch(const struct rdcu_biosin *in, const volatile u8 *low, u32 shell)
{
    unsigned i, ceiling, first, ss, stack, ret, packet, bounds, guard;
    const struct scratch_block *tail;
    const volatile u8 *request;
    u32 frame;
    unsigned sp, tail_candidate = 0;
    int tried = 0;
    const char *reason;
    /* Index 100h marks no lowering vector, including a skipped scan. */
    struct scratch_vector last = { 0x100u, 0, 0 };
    switch (in->scratch_op) {
    case RDCU_BS_RECHECK:
        if (!scratch_segment) return 0;
        ceiling = scratch_segment + SCRATCH_SECTOR;
        tail = scratch_tail ? &scratch_blocks[scratch_count - 1] : 0;
        if (scratch_vectors(low, scratch_blocks[0].header, ceiling, tail, ceiling, 0) < ceiling ||
            (tail && !scratch_tail_gap(low, tail, scratch_segment, ceiling, 0)))
            return scratch_own("vector changed");
        if (!scratch_announced) {
            if (scratch_tail)
                kprintf("BIOS sector buffer conv at %04x (tail) ivt=%02x@%04x:%04x owner=%04x ownerok=1\n",
                        scratch_segment, scratch_limit.index, scratch_limit.seg, scratch_limit.off,
                        tail->owner);
            else
                kprintf("BIOS sector buffer conv at %04x\n", scratch_segment);
            scratch_announced = 1;
        }
        return scratch_segment;
    case RDCU_BS_MAPPING:
        return scratch_segment ? scratch_own("VCPI mapping") : 0;
    case RDCU_BS_READ:
        return scratch_segment ? scratch_own("borrowed read failed") : 0;
    case RDCU_BS_HIGH:
        break;
    default:
        return 0;
    }
    scratch_segment = 0;
    scratch_announced = 0;
    scratch_tail = 0;
    if (!scratch_chain(low, in->scratch_first)) return 0;

    /* Low static addresses cannot overlap the arena. Where SS itself is
       in the arena or above it, keep the whole stack segment clear. */
    first = in->scratch_first;
    ss = stack = scratch_word(low + shell + in->scratch_ss_slot);
    sp = scratch_word(low + shell + in->scratch_sp_slot);
    frame = (u32)stack << 4;
    if (stack < first) stack += sp >> 4;
    /* The saved flags precede the far return IP and CS on the DOS stack. */
    ret = scratch_word(low + frame + (u16)(sp + 4)) +
          (scratch_word(low + frame + (u16)(sp + 2)) >> 4);
    request = low + shell + in->scratch_req_slot;
    packet = scratch_word(request + 2) + (scratch_word(request) >> 4);
    ceiling = SCRATCH_TOP + SCRATCH_GUARD;
    if (stack >= first && stack < ceiling) ceiling = stack;
    else stack = 0;
    if (ret >= first && ret < ceiling) ceiling = ret;
    if (packet >= first && packet < ceiling) ceiling = packet;
    bounds = ceiling;
    if (ceiling <= SCRATCH_GUARD)
        return scratch_no_room(first, stack, ret, packet, bounds, 0, 0, &last, low, 0, 0, "ceiling");
    ceiling -= SCRATCH_GUARD;
    guard = ceiling;
    ceiling = scratch_vectors(low, first, ceiling, 0, 0, &last);
    for (i = 0; i < scratch_count; ++i) {
        const struct scratch_block *b = &scratch_blocks[i];
        unsigned end = b->end < ceiling ? b->end : ceiling;
        if (!b->owner && end >= b->header + 1u + SCRATCH_GUARD + SCRATCH_SECTOR)
            scratch_segment = end - SCRATCH_SECTOR;
    }
    if (scratch_segment) return scratch_segment;

    /* MS-DOS builds the free chain after CONFIG.SYS. During INIT the
       available conventional memory below SYSINIT is in its owned tail. */
    if (scratch_count != 1) {
        reason = "count!=1";
    } else if (!scratch_loader_owner(scratch_blocks[0].owner, first, ss)) {
        reason = "owner";
    } else {
        unsigned end, candidate;
        tried = 1;
        reason = "ceiling";
        tail = &scratch_blocks[0];
        end = tail->end < guard ? tail->end : guard;
        if (end >= first + 1u + SCRATCH_GUARD + SCRATCH_SECTOR) {
            candidate = end - SCRATCH_SECTOR;
            last.index = 0x100u;
            last.seg = last.off = 0;
            ceiling = scratch_vectors(low, first, end, tail, candidate, &last);
            if (ceiling >= SCRATCH_SECTOR) tail_candidate = ceiling - SCRATCH_SECTOR;
            reason = "ivt-ceiling";
            if (ceiling >= first + 1u + SCRATCH_GUARD + SCRATCH_SECTOR) {
                if (scratch_tail_gap(low, tail, tail_candidate, candidate, &last)) {
                    scratch_limit = last;
                    scratch_tail = 1;
                    scratch_segment = tail_candidate;
                    return scratch_segment;
                }
                reason = "gap<1000h";
            }
        }
    }
    return scratch_no_room(first, stack, ret, packet, bounds, guard, ceiling, &last, low, tried, tail_candidate, reason);
}
