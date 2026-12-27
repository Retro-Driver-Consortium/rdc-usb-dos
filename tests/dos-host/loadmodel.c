/* loadmodel.c - the host test of src/dos/rdculd.inc, the checks of RDCUCORE.BIN's header and
   length at loading (design record 0002, section 4.38). Written new in rdc-usb-dos; test
   code. Built with loadmdl.asm, which includes rdculd.inc itself. */
#include <stdio.h>
#include <string.h>

typedef unsigned long u32;
int __cdecl t_sane(const u32 *hdr);
int __cdecl t_read(u32 ax);
void __cdecl t_set(u32 left, u32 chunk);

#define BASE 0x80004000UL
static int checks, fails;
static u32 chunk;

static void ck(int ok, const char *what)
{
    checks++;
    if (!ok) { fails++; printf("loadmodel: FAIL %s\n", what); }
}

/* a sound header: 207,360 bytes, then BSS and a 24 KB stack */
static void sound(u32 *h)
{
    memset(h, 0, 64);
    h[0] = 0x49434452UL; h[1] = BASE; h[2] = BASE + 207360UL; h[3] = BASE + 300000UL;
    h[4] = BASE + 2596; h[5] = BASE + 3000; h[6] = BASE + 4000; h[7] = BASE + 5000;
    h[8] = BASE + 300000UL; h[9] = 4; h[10] = BASE + 275424UL; h[11] = 5;
}

static void hdr(int i, u32 v, int refused, const char *what)
{
    u32 h[16], was[16];
    sound(h); h[i] = v; memcpy(was, h, 64);
    ck(t_sane(h) == refused, what);
    ck(memcmp(h, was, 64) == 0, "the header unchanged");
}

/* a file of n bytes read in pieces of chunk against a header's length; 1 = refused */
static int file(u32 n, u32 len)
{
    u32 k;
    t_set(len, chunk);
    for (;;) {
        k = n > chunk ? chunk : n;
        if (t_read(0xABCD0000UL | k)) return 1;   /* EAX's high half is not the count */
        if (!k) return 0;
        n -= k;
    }
}

int main(void)
{
    static const u32 lens[] = { 65, 4095, 4096, 4097, 16383, 16384, 16385, 32768, 121744UL, 207360UL };
    u32 h[16], n;
    int i;
    unsigned j;

    sound(h);
    ck(!t_sane(h), "a sound header taken");
    hdr(2, 0, 1, "+8 zero"); hdr(2, BASE - 1, 1, "+8 below the base"); hdr(2, BASE, 1, "+8 the base");
    hdr(2, BASE + 64, 1, "+8 the 64 bytes read only"); hdr(2, 0xFFFFFFFFUL, 1, "+8 past +12");
    hdr(2, BASE + 300001UL, 1, "+8 one past +12"); hdr(2, BASE + 275425UL, 1, "+8 into the stack");
    hdr(2, BASE + 275424UL, 0, "+8 up to the stack");
    hdr(3, 0, 1, "+12 zero"); hdr(3, BASE, 1, "+12 the base"); hdr(3, BASE + 207359UL, 1, "+12 below +8");
    hdr(3, BASE + 299999UL, 1, "+12 below the stack's top");
    hdr(3, 0xFFFFFFFFUL, 0, "+12 past the window: section 4.14's check");
    for (i = 4; i < 8; i++) {
        hdr(i, 0, 1, "an entry of zero"); hdr(i, BASE, 1, "an entry at the header");
        hdr(i, BASE + 47, 1, "an entry at the contract's version");
        hdr(i, BASE + 48, 1, "an entry at the modes' word");
        hdr(i, BASE + 51, 1, "an entry at the modes' last byte");
        hdr(i, BASE + 52, 1, "an entry at the parameters' mark");
        hdr(i, BASE + 55, 1, "an entry at the header's last byte");
        hdr(i, BASE + 56, 0, "an entry right after the header");
        hdr(i, BASE + 207359UL, 0, "an entry at the last byte of the file's part");
        hdr(i, BASE + 207360UL, 1, "an entry at the end of the file's part");
        hdr(i, BASE + 290000UL, 1, "an entry in the BSS"); hdr(i, 0xFFFFFFFFUL, 1, "an entry of all ones");
    }
    hdr(8, 0, 1, "the stack's top zero"); hdr(8, BASE + 300004UL, 1, "the stack's top past the image");
    hdr(8, BASE + 299998UL, 1, "the stack's top not aligned"); hdr(8, BASE + 275424UL, 1, "an empty stack");
    hdr(10, 0, 1, "the stack's base zero"); hdr(10, BASE + 207359UL, 1, "the stack over the file's part");
    hdr(10, BASE + 300000UL, 1, "the stack's base its top");
    sound(h);                           /* 64 bytes that declare 64, their entries within them */
    h[2] = BASE + 64; for (i = 4; i < 8; i++) h[i] = BASE + 56;
    ck(t_sane(h), "a file of the 64 bytes read only");
    h[2] = BASE + 65;
    ck(!t_sane(h), "one byte more");
    for (i = 0; i < 2; i++) {
        chunk = i ? 0x1000 : 0x4000;
        for (j = 0; j < sizeof lens / sizeof lens[0]; j++) {
            n = lens[j];
            ck(!file(n, n), "a whole file"); ck(file(n - 1, n), "one byte short");
            ck(file(n + 1, n), "one byte long"); ck(file(0, n), "nothing read");
            ck(file(n + chunk, n), "a read long"); ck(n < chunk || file(n - chunk, n), "a read short");
            ck(file(n + 0x10000UL, n), "64 KB long");
        }
    }
    t_set(40000UL, 0x4000);             /* the rest would be misplaced */
    ck(!t_read(0x4000) && t_read(100), "a short read in the middle");
    t_set(16384, 0x4000);
    ck(!t_read(0x4000) && !t_read(0), "a whole number of reads, then the end");
    t_set(16384, 0x4000);
    ck(!t_read(0x4000) && t_read(0x4000), "a full read past the length, refused before it is moved");
    printf("  loadmodel: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
