/* rdcuqdiv.c - RDCUCORE.BIN: the 64-bit arithmetic of the image's clock and log
   (rdcu_div64, rdcu_muldiv), in 32-bit halves, with no call to a compiler helper.

   Written new in rdc-usb-dos (design record 0002, section 4.1); not from WINUSB.
   Compiled as part of rdcutest.c, which includes it where these functions stood,
   so that the image is the same; and alone by the host test of design record
   0005, section 4 (tests/arith/ar32test.c), which gives it u32 and u64. */

typedef union {
    u64 v;
    u32 w[2];
} rdcu_u64;

/* hi:lo / d, the quotient saturated at 2^32 - 1 */
static u32 div_hl(u32 hi, u32 lo, u32 d)
{
    u32 q = 0, r = hi;
    int i;
    if (!d) return 0;
    if (hi >= d) return 0xFFFFFFFFUL;
    for (i = 31; i >= 0; i--) {
        u32 top = r >> 31;
        r = (r << 1) | ((lo >> i) & 1);
        q <<= 1;
        if (top || r >= d) {
            r -= d;
            q |= 1;
        }
    }
    return q;
}

u32 rdcu_div64(u64 n, u32 d)
{
    rdcu_u64 x;
    x.v = n;
    return div_hl(x.w[1], x.w[0], d);
}

/* a * b / c with the product in 64 bits */
u32 rdcu_muldiv(u32 a, u32 b, u32 c)
{
    u32 al = a & 0xFFFF, ah = a >> 16, bl = b & 0xFFFF, bh = b >> 16;
    u32 ll = al * bl, lh = al * bh, hl = ah * bl, hh = ah * bh;
    u32 mid = (ll >> 16) + (lh & 0xFFFF) + (hl & 0xFFFF);
    u32 lo = (ll & 0xFFFF) | (mid << 16);
    u32 hi = hh + (lh >> 16) + (hl >> 16) + (mid >> 16);
    return div_hl(hi, lo, c);
}
