/* rdcuq64.c - RDCUCORE.BIN: the 64-bit arithmetic of the block layer (rdcublk.h),
   in 32-bit halves, with no call to a compiler helper.

   Written new in rdc-usb-dos (design record 0002, section 4.5); not from WINUSB.
   Compiled as part of rdcustor.c, which includes it where these functions stood,
   so that the image is the same; and alone by the host test of design record
   0005, section 4 (tests/arith/ar32test.c), which gives it u32 and u64. */

typedef union {
    u64 v;
    u32 w[2];
} rdcu_q;

u64 rdcu_mul64(u64 a, u32 b)
{
    rdcu_q x, r;
    u32 al, ah, bl, bh, ll, lh, hl, hh, mid;
    x.v = a;
    /* the low half times b, in 16-bit pieces, then the high half's low word */
    al = x.w[0] & 0xFFFF;
    ah = x.w[0] >> 16;
    bl = b & 0xFFFF;
    bh = b >> 16;
    ll = al * bl;
    lh = al * bh;
    hl = ah * bl;
    hh = ah * bh;
    mid = (ll >> 16) + (lh & 0xFFFF) + (hl & 0xFFFF);
    r.w[0] = (ll & 0xFFFF) | (mid << 16);
    r.w[1] = hh + (lh >> 16) + (hl >> 16) + (mid >> 16) + x.w[1] * b;
    return r.v;
}

/* a / b and a % b by long division, bit by bit */
static void divmod64(u64 a, u32 b, u64 *q, u32 *m)
{
    rdcu_q x, r;
    u32 rem = 0, top;
    int i;
    x.v = a;
    r.v = 0;
    if (b == 0) {
        *q = 0;
        *m = 0;
        return;
    }
    for (i = 63; i >= 0; i--) {
        top = rem >> 31;
        rem = (rem << 1) | ((x.w[i >> 5] >> (i & 31)) & 1);
        if (top || rem >= b) {
            rem -= b;
            r.w[i >> 5] |= 1UL << (i & 31);
        }
    }
    *q = r.v;
    *m = rem;
}

u64 rdcu_divq64(u64 a, u32 b)
{
    u64 q;
    u32 m;
    divmod64(a, b, &q, &m);
    return q;
}

u32 rdcu_mod64(u64 a, u32 b)
{
    u64 q;
    u32 m;
    divmod64(a, b, &q, &m);
    return m;
}

u64 rdcu_shl64(u64 a, int n)
{
    rdcu_q x;
    x.v = a;
    if (n >= 64) {
        x.w[0] = x.w[1] = 0;
    } else if (n >= 32) {
        x.w[1] = x.w[0] << (n - 32);
        x.w[0] = 0;
    } else if (n > 0) {
        x.w[1] = (x.w[1] << n) | (x.w[0] >> (32 - n));
        x.w[0] <<= n;
    }
    return x.v;
}

u64 rdcu_shr64(u64 a, int n)
{
    rdcu_q x;
    x.v = a;
    if (n >= 64) {
        x.w[0] = x.w[1] = 0;
    } else if (n >= 32) {
        x.w[0] = x.w[1] >> (n - 32);
        x.w[1] = 0;
    } else if (n > 0) {
        x.w[0] = (x.w[0] >> n) | (x.w[1] << (32 - n));
        x.w[1] >>= n;
    }
    return x.v;
}

static u32 lo32(u64 v)
{
    rdcu_q x;
    x.v = v;
    return x.w[0];
}

static u32 hi32(u64 v)
{
    rdcu_q x;
    x.v = v;
    return x.w[1];
}
