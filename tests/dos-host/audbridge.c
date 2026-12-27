/* The sound bridge's host side in DOS (record 0035, section 14.7): the block's
   offsets against the public WINAUDIO project's src/inc/winapi.h (struct wincb,
   struct winbridge), a stand-in producer linked through the real-mode address the
   driver gives, the ring's bounds, the engine's reports, the step-backs and the
   producer's unload. The driver's lines are included by the runner. */
#include <stdio.h>
#include <string.h>
#include <stddef.h>
#include "rdcuauen.h"

struct rdcu_apish { u32 shell_lo, shell_hi, wcb_lin, xms_lo, xms_hi; u8 wcb_st; };
static unsigned char low[0x110000];
static unsigned char high[2][8192];
static struct rdcu_apish mailbox;
static struct rdcu_apish *sh = &mailbox;
static char logged[512];

#define HIGH_RING 0x15CC000UL
#define MOVED_RING 0x1600000UL
static unsigned map_calls;
static u32 map_phys, map_len;
static int map_full;

void *plat_mmio(u32 phys, u32 len)
{
    map_calls++;
    map_phys = phys;
    map_len = len;
    if (map_full) return NULL;
    return high[phys == MOVED_RING];
}

static void *plat_rm(u32 faraddr)
{
    return low + ((faraddr >> 16) << 4) + (faraddr & 0xFFFF);
}

static void rdcu_log(const char *s)
{
    strncat(logged, s, sizeof(logged) - strlen(logged) - 1);
}

#include "audbridge.inc"

static int failures;

static void check(const char *label, int ok)
{
    if (!ok) {
        puts(label);
        failures++;
    }
}

static void put32(unsigned char *p, u32 v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}

static u32 get32(const unsigned char *p)
{
    return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24;
}

static unsigned count(const char *what)
{
    unsigned n = 0;
    const char *p = logged;
    while ((p = strstr(p, what)) != NULL) {
        n++;
        p += strlen(what);
    }
    return n;
}

static struct winring *ring_of(unsigned long *mapped)
{
    struct winbridge *p = wcb_peer();
    *mapped = 0;
    return p ? wcb_ring(p, mapped) : NULL;
}

#define OURS 0x50000UL                  /* the driver's block, 5000:0000 */
#define THEIRS 0x30000UL                /* the producer's control block, 3000:0000 */
#define RING 0x40000UL

/* The producer as AUDIOWIN links (USBWIN 1.3's br_link, read as a sequence): its block's
   seg:off into our peer, its ring by physical address in its own bridge block. */
static struct winring *producer(u32 phys, u32 size)
{
    unsigned char *b = low + THEIRS + 2272;
    struct winring *r = NULL;
    memset(low, 0, sizeof(low));
    memset(high, 0, sizeof(high));
    map_calls = 0;
    map_full = 0;
    logged[0] = 0;
    low[0x413] = 640 & 0xFF;
    low[0x414] = 640 >> 8;
    sh->shell_lo = 0x10000;
    sh->shell_hi = 0x18000;
    sh->xms_lo = 0x1000400UL;
    sh->xms_hi = 0x1500400UL;
    sh->wcb_lin = OURS;
    sh->wcb_st = 1;
    wcb_said = 0;
    put32(low + OURS, 0x42433357UL);
    low[OURS + 20] = 1;
    put32(low + OURS + 2272, 0x47524257UL);
    put32(b, 0x47524257UL);
    put32(b + 8, phys);
    put32(b + 16, size);
    put32(b + 20, 48000);
    b[26] = 1;
    put32(low + OURS + 2276, (THEIRS >> 4) << 16);
    if (phys <= sizeof(low) - 32)
        r = (struct winring *)(low + phys);
    else if (phys == HIGH_RING)
        r = (struct winring *)high[0];
    if (r != NULL) {
        r->magic = WINRING_MAGIC;
        r->size = size;
    }
    return r;
}

int main(void)
{
    struct winbridge own;
    struct winring *r;
    unsigned long mapped;
    unsigned char before[2304];

    /* (3) The offsets, from winapi.h: wincb.opts 20, WIN_BROFF 2272, and struct winbridge's
       magic 0, peer 4, state 26, outs 27, beat 28. */
    check("block offsets as winapi.h", WCB_OPTS == 20 && WCB_BRIDGE == 2272 && WCB_PEER == 2276 &&
          WCB_STATE == 2298 && WCB_OUTS == 2299 && WCB_BEAT == 2300 && WCB_BYTES == 2304);

    /* (4) The stand-in producer through the real-mode address. */
    check("real-mode address made linear", aud_linear(0x30000010UL) == 0x30010UL);
    r = producer(RING, 4096);
    check("stand-in producer's block found through the peer field",
          (unsigned char *)wcb_peer() == low + THEIRS + 2272);
    check("ring mapped in place", ring_of(&mapped) == r);
    check("mapped extent is the ring and its queues",
          mapped == 32 + 4096 + sizeof(struct winbrmidi) + sizeof(struct winbrmidiin));
    producer(0xA0000UL - 32 - 4096 - 100, 4096);
    check("mapped extent stops at the top of conventional memory",
          ring_of(&mapped) != NULL && mapped == 32 + 4096 + 100);
    producer(0xA0000UL, 4096);
    check("ring above conventional memory is refused", ring_of(&mapped) == NULL && !mapped);
    producer(0x100000UL, 4096);
    check("ring in the HMA is refused before mapping", ring_of(&mapped) == NULL && !mapped && !map_calls);
    producer(0xA0000UL - 2048, 4096);
    check("ring crossing the top of conventional memory is refused", ring_of(&mapped) == NULL);
    producer(0x17000UL, 4096);
    check("ring over the shell is refused", ring_of(&mapped) == NULL);
    producer(OURS - 1024, 4096);
    check("ring over the block is refused", ring_of(&mapped) == NULL);
    producer(RING, 0);
    put32(low + THEIRS + 2272 + 8, 0);
    check("a producer with no physical ring is not mapped", ring_of(&mapped) == NULL);
    producer(HIGH_RING, 4096);
    high[0][32] = 0x5A;
    r = ring_of(&mapped);
    check("high ring bytes read through its mapping",
          r == (struct winring *)high[0] && r->magic == WINRING_MAGIC &&
          ((unsigned char *)r)[32] == 0x5A);
    check("high ring maps the requested extent",
          map_phys == HIGH_RING && map_len == 32 + 4096 + sizeof(struct winbrmidi) +
          sizeof(struct winbrmidiin) && mapped == map_len && map_calls == 1);
    put32(low + THEIRS + 2272 + 8, MOVED_RING);
    check("a moved high ring is mapped again",
          ring_of(&mapped) == (struct winring *)high[1] && map_phys == MOVED_RING && map_calls == 2);
    producer(0xFFFFF000UL, 4096);
    check("a wrapping high ring is refused before mapping", ring_of(&mapped) == NULL && !mapped && !map_calls);
    producer(sh->xms_lo - 4096, 4096);
    check("a high ring crossing into the locked XMS block is refused before mapping",
          ring_of(&mapped) == NULL && !mapped && !map_calls);
    producer(sh->xms_hi - 1, 4096);
    check("a high ring starting in the locked XMS block is refused before mapping",
          ring_of(&mapped) == NULL && !mapped && !map_calls);
    producer(HIGH_RING, 4096);
    map_full = 1;
    check("a high ring without window space is refused",
          ring_of(&mapped) == NULL && !mapped && map_calls == 1 && !logged[0]);
    producer(RING, 4096);
    put32(low + OURS + 2276, 0xFFFF0100UL);
    check("a producer in the HMA is found", (unsigned char *)wcb_peer() == low + 0xFFFF0 + 0x100 + 2272);
    put32(low + OURS + 2276, (OURS >> 4) << 16);
    check("our own block is not a producer", wcb_peer() == NULL);
    put32(low + OURS + 2276, 0x17000000UL);
    check("a producer block over the shell is refused", wcb_peer() == NULL);

    /* The engine's reports, at their offsets. */
    producer(RING, 4096);
    memset(&own, 0, sizeof(own));
    own.beat = 0x01020304UL;
    own.state = 1;
    own.outs = 0x81;
    wcb_publish(&own);
    check("reports written at beat, state and outs", get32(low + OURS + 2300) == 0x01020304UL &&
          low[OURS + 2298] == 1 && low[OURS + 2299] == 0x81);

    /* (8) The producer's unload: a zero peer, no producer; the engine then reports state 0. */
    put32(low + OURS + 2276, 0);
    check("a zero peer ends the bridge", wcb_peer() == NULL);
    own.state = 0;
    wcb_publish(&own);
    check("state returns to 0", low[OURS + 2298] == 0);

    /* (2) Another program answered D4h at INIT: no answer, the line once. */
    producer(RING, 4096);
    sh->wcb_st = 3;
    wcb_pass();
    wcb_pass();
    check("step-back at INIT logged once",
          count("WINUSB-compatible answer not given: another program answers\n") == 1);
    check("no bridge without the answer", wcb_peer() == NULL);

    /* (6) A later USBWIN in front: the fields cleared, no producer, the line once, and the
       producer's own block left alone. */
    producer(RING, 4096);
    memcpy(before, low + THEIRS, sizeof(before));
    sh->wcb_st = 2;
    wcb_pass();
    wcb_pass();
    check("withdrawn block cleared", !(low[OURS + 20] & 1) && low[OURS + 2298] == 0 &&
          low[OURS + 2299] == 0 && get32(low + OURS + 2272) == 0 && get32(low + OURS + 2276) == 0);
    check("step-back logged once",
          count("WINUSB-compatible answer withdrawn: another program now answers\n") == 1);
    check("withdrawn bridge answers no producer", wcb_peer() == NULL);
    own.outs = 3;
    own.state = 1;
    wcb_publish(&own);
    check("withdrawn block not written by publish", low[OURS + 2299] == 0 && low[OURS + 2298] == 0);
    check("nothing written into the other block", !memcmp(before, low + THEIRS, sizeof(before)));
    check("the block keeps its control block magic", get32(low + OURS) == 0x42433357UL);
    return failures != 0;
}
