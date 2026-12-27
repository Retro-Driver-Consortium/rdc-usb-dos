/* wbvmodel.c - the host test of src/dos/rdcuwbv.c: the DOS driver's rule for taking the
   boot group back after Windows 3.x in 386 enhanced mode started from the USB disk (design
   record 0051, section 5.5).

   Test code, not a driver of this project; written new in rdc-usb-dos. rdcuwbv.c is
   included as it stands, or an altered copy of it (tests/dos-host/wbvalter.py). The cases:
   a group the VxD never took, one it took and gave back clean, each proof missing on its
   own, a stale generation, an invalid block, a PCI device's functions together, the
   limit, the one transition and the admission of a disk call. Each failure prints a FAIL
   line; the exit code is the count of failures. */
#include <stdio.h>

typedef unsigned long u32;

#include "rdcuwbv.c"

#define GEN     0x1234UL
#define CLEAN   0x103UL

static int fails, checks;

static void chk(int ok, const char *what)
{
    checks++;
    if (!ok) {
        fails++;
        printf("FAIL: %s\n", what);
    }
}

/* one function at 00:1d.0, one companion at 00:1d.7, one controller of another device */
static struct wbv_func f[3];
static u32 rule[WBV_FUNCS + 1];   /* one more: the altered limit writes it */

static struct wbv_block good(void)
{
    struct wbv_block b;
    b.valid = 1;
    b.generation = b.taken = b.outcome = GEN;
    b.safe = 1;
    b.clean = CLEAN;
    f[0].bdf = 0xE8;
    f[1].bdf = 0xEF;
    f[2].bdf = 0xA0;
    f[0].row = f[1].row = f[2].row = CLEAN;
    return b;
}

static int all(u32 want)
{
    return rule[0] == want && rule[1] == want && rule[2] == want;
}

static void run(struct wbv_block b)
{
    rule[0] = rule[1] = rule[2] = 99;
    chk(wbv_rules(&b, f, 3, rule) == 1, "three functions are ruled");
}

int main(void)
{
    struct wbv_block b;
    u32 done = 0, i;
    struct wbv_func many[WBV_FUNCS + 1];

    b = good();
    run(b);
    chk(all(WBV_START), "taken and given back clean: started afresh");
    b = good();
    b.taken = b.outcome = 0;
    b.safe = 0;
    run(b);
    chk(all(WBV_KEEP), "never taken: kept running, nothing started twice");
    b = good();
    b.valid = 0;
    run(b);
    chk(all(WBV_OFF), "an invalid block: left off");
    b = good();
    b.valid = 0;
    b.taken = 0;
    run(b);
    chk(all(WBV_OFF), "an invalid block with no marker: still left off");
    b = good();
    b.generation = b.taken = b.outcome = 0;
    run(b);
    chk(all(WBV_OFF), "no generation of DOS's own: left off");
    b = good();
    b.taken = GEN - 1;
    run(b);
    chk(all(WBV_OFF), "a marker of another offer: left off");
    b = good();
    b.outcome = 0;
    run(b);
    chk(all(WBV_OFF), "taken and no outcome published: left off");
    b = good();
    b.outcome = GEN - 1;
    run(b);
    chk(all(WBV_OFF), "an outcome of another offer: left off");
    b = good();
    b.safe = 0;
    run(b);
    chk(all(WBV_OFF), "an outcome to retain: left off");
    b = good();
    f[2].row = CLEAN & ~0x100UL;
    run(b);
    chk(rule[2] == WBV_OFF && rule[0] == WBV_START && rule[1] == WBV_START,
        "a row without its IRQ proof: that function alone left off");
    b = good();
    f[1].row = 4;
    run(b);
    chk(rule[0] == WBV_OFF && rule[1] == WBV_OFF && rule[2] == WBV_START,
        "a companion fenced only: its whole PCI device left off, the other device started");
    for (i = 0; i <= WBV_FUNCS; i++) {
        many[i].bdf = i << 3;
        many[i].row = CLEAN;
    }
    b = good();
    rule[0] = 99;
    chk(wbv_rules(&b, many, WBV_FUNCS + 1, rule) == 0 && rule[0] == 99,
        "past the limit: nothing ruled");

    chk(wbv_once(&done, GEN) == 1, "the first of the three takes it back");
    chk(wbv_once(&done, GEN) == 0, "the second does not");
    chk(wbv_once(&done, GEN + 1) == 1, "a later offer is taken back once again");
    chk(wbv_once(&done, 0) == 0, "no offer, no take-back");

    chk(wbv_admit(WBV_KEEP, 0) == 1, "a kept function serves at once");
    chk(wbv_admit(WBV_START, 0) == 0, "a call waits for the fresh start");
    chk(wbv_admit(WBV_START, 1) == 1, "a started function serves");
    chk(wbv_admit(WBV_OFF, 1) == 0, "a function left off serves nothing");

    printf("wbvmodel: %d checks, %d failures\n", checks, fails);
    return fails;
}
