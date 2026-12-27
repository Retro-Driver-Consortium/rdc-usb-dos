/* Host decision fixture for design record 0010, sections 6.3 and 19.2-19.8. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define KB UINT64_C(1024)
#define PAGE (4 * KB)
#define DMA_LIMIT (UINT64_C(1) << 32)
#define CONTROLLERS 2
#define ALL_CONTROLLERS ((1u << CONTROLLERS) - 1)

enum decline {
    NO_DECLINE, WRONG_TARGET, NO_RUNG, ALLOC_FAILED, LOCK_FAILED, BAD_RANGE
};

enum exit_proof {
    UNKNOWN, UNTOUCHED, HALTED, FENCED, RETAINED
};

struct preflight {
    int target_matches, rung_fits, alloc_ok, lock_ok;
    uint64_t lock_address, physical_base, request_kb;
};

struct dma_descriptor {
    uint32_t base, bytes;
};

struct handover {
    unsigned generation, previous_chain;
    struct dma_descriptor dma;
};

struct dos {
    int win_only, gate_open, in_windows;
    unsigned running, prior_chain, returned_chain, active_generation;
    enum decline decline;
    struct handover offer;
    /* A separate reservation from the DOS image. The handle stays private. */
    int dma_allocated, dma_locked;
    char calls[16];
};

static unsigned checks, failures;

static void check(int pass, const char *name)
{
    ++checks;
    if (!pass) {
        ++failures;
        fprintf(stderr, "FAIL %s\n", name);
    }
}

static void record_call(struct dos *dos, char call)
{
    size_t len = strlen(dos->calls);
    assert(len + 1 < sizeof(dos->calls));
    dos->calls[len] = call;
    dos->calls[len + 1] = '\0';
}

static struct dos boot_dos(int win_only)
{
    struct dos dos = {0};
    dos.win_only = win_only;
    dos.gate_open = !win_only;
    dos.running = win_only ? 0 : ALL_CONTROLLERS;
    dos.prior_chain = 0x1234;
    return dos;
}

static int allocate_dma(struct dos *dos, const struct preflight *input)
{
    record_call(dos, 'A');
    dos->dma_allocated = input->alloc_ok;
    return dos->dma_allocated;
}

static int lock_dma(struct dos *dos, const struct preflight *input)
{
    record_call(dos, 'L');
    dos->dma_locked = input->lock_ok;
    return dos->dma_locked;
}

static void release_dma(struct dos *dos)
{
    if (dos->dma_locked) {
        record_call(dos, 'U');
        dos->dma_locked = 0;
    }
    if (dos->dma_allocated) {
        record_call(dos, 'F');
        dos->dma_allocated = 0;
    }
}

/* Use an exclusive end in wider arithmetic. The last byte must fit in 32 bits. */
static int valid_span(uint64_t base, uint64_t bytes)
{
    return bytes != 0 && bytes <= UINT32_MAX && bytes % KB == 0 &&
           base < DMA_LIMIT && bytes <= DMA_LIMIT - base;
}

static int valid_descriptor(uint64_t base, uint64_t bytes)
{
    return valid_span(base, bytes) && base % PAGE == 0 && bytes % PAGE == 0;
}

static int make_descriptor(const struct preflight *input,
                           struct dma_descriptor *dma)
{
    uint64_t base = input->lock_address;
    uint64_t bytes, padding;

    /* The mismatch fixture has no proof that the reported address is physical. */
    if (base != input->physical_base || input->request_kb > UINT32_MAX / KB)
        return 0;
    bytes = input->request_kb * KB;
    if (!valid_span(base, bytes))
        return 0;

    /* Offer only whole pages inside the raw allocation. */
    padding = (PAGE - base % PAGE) % PAGE;
    if (padding >= bytes)
        return 0;
    base += padding;
    bytes -= padding;
    bytes -= bytes % PAGE;
    if (!valid_descriptor(base, bytes))
        return 0;
    dma->base = (uint32_t)base;
    dma->bytes = (uint32_t)bytes;
    return 1;
}

static enum decline reserve_dma(struct dos *dos, const struct preflight *input,
                                struct dma_descriptor *dma)
{
    if (!input->target_matches)
        return WRONG_TARGET;
    if (!input->rung_fits)
        return NO_RUNG;
    if (!allocate_dma(dos, input))
        return ALLOC_FAILED;
    if (!lock_dma(dos, input))
        return LOCK_FAILED;
    if (!make_descriptor(input, dma))
        return BAD_RANGE;
    return NO_DECLINE;
}

static void dos_stop(struct dos *dos)
{
    record_call(dos, 'S');
    dos->gate_open = 0;
    dos->running = 0;
}

static void enter_windows(struct dos *dos, const struct preflight *input)
{
    struct dma_descriptor dma = {0};

    dos->returned_chain = dos->prior_chain;
    dos->decline = reserve_dma(dos, input, &dma);
    if (dos->decline != NO_DECLINE)
        release_dma(dos);

    dos_stop(dos);
    dos->in_windows = 1;
    if (dos->decline != NO_DECLINE)
        return;

    dos->offer.dma = dma;
    dos->offer.previous_chain = dos->prior_chain;
    dos->active_generation = 1;
    dos->offer.generation = dos->active_generation;
    dos->returned_chain = 0x5678;
    record_call(dos, 'P');
}

static void leave_windows(struct dos *dos, int trustworthy, unsigned generation,
                          const enum exit_proof proof[CONTROLLERS])
{
    unsigned i;

    if (!dos->in_windows)
        return;
    dos->in_windows = 0;
    if (dos->active_generation) {
        unsigned active = dos->active_generation;
        int matches = active == dos->offer.generation && active == generation;

        dos->active_generation = 0;
        memset(&dos->offer, 0, sizeof(dos->offer));
        if (!matches)
            return;
        if (!trustworthy)
            return;
        for (i = 0; i < CONTROLLERS; ++i) {
            if (proof[i] == UNKNOWN)
                return;
            if (proof[i] == RETAINED)
                return;
            /* A verified fence keeps the block and USB off as well (question 1328). */
            if (proof[i] == FENCED)
                return;
        }
        release_dma(dos);
    }

    if (!dos->win_only) {
        record_call(dos, 'R');
        dos->running = ALL_CONTROLLERS;
        dos->gate_open = 1;
    }
}

static void test_descriptors(void)
{
    check(valid_descriptor(0x100000, PAGE), "aligned page accepted");
    check(valid_descriptor(DMA_LIMIT - PAGE, PAGE), "last physical page accepted");
    check(!valid_descriptor(0x100000, 0), "zero size rejected");
    check(!valid_descriptor(0x100001, PAGE), "unaligned base rejected");
    check(!valid_descriptor(0x100000, PAGE + KB), "unaligned length rejected");
    check(!valid_descriptor(0x100000, PAGE + 1), "fractional KB rejected");
    check(!valid_descriptor(DMA_LIMIT + PAGE, PAGE), "base above 4 GB rejected");
    check(!valid_descriptor(DMA_LIMIT, PAGE), "base at 4 GB rejected");
    check(!valid_descriptor(DMA_LIMIT - PAGE, 2 * PAGE), "wrapping range rejected");
    check(!valid_descriptor(0, DMA_LIMIT), "size outside descriptor rejected");
}

static void test_declines(void)
{
    static const struct {
        struct preflight input;
        enum decline reason;
        const char *calls;
    } cases[] = {
        {{1, 1, 0, 1, 0x100000, 0x100000, 8}, ALLOC_FAILED, "AS"},
        {{1, 1, 1, 0, 0x100000, 0x100000, 8}, LOCK_FAILED, "ALFS"},
        {{1, 1, 1, 1, DMA_LIMIT + PAGE, DMA_LIMIT + PAGE, 8}, BAD_RANGE, "ALUFS"},
        {{1, 1, 1, 1, DMA_LIMIT - PAGE, DMA_LIMIT - PAGE, 8}, BAD_RANGE, "ALUFS"},
        {{1, 1, 1, 1, 0x100000, 0x100000, DMA_LIMIT / KB + 4}, BAD_RANGE, "ALUFS"},
        {{1, 1, 1, 1, 0x100400, 0x100400, 3}, BAD_RANGE, "ALUFS"},
        {{1, 1, 1, 1, 0x100000, 0x100000, 0}, BAD_RANGE, "ALUFS"},
        /* EMM386-like reported address differs from the physical address. */
        {{1, 1, 1, 1, 0x200000, 0x100000, 8}, BAD_RANGE, "ALUFS"},
        {{1, 0, 1, 1, 0x100000, 0x100000, 8}, NO_RUNG, "S"},
        {{0, 1, 1, 1, 0x100000, 0x100000, 8}, WRONG_TARGET, "S"},
    };
    unsigned i;
    int win_only;

    for (win_only = 0; win_only <= 1; ++win_only) {
        for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
            struct dos dos = boot_dos(win_only);
            enter_windows(&dos, &cases[i].input);
            check(dos.decline == cases[i].reason, "preflight records internal decline");
            check(!strcmp(dos.calls, cases[i].calls), "decline unwinds before DOS stop");
            check(dos.in_windows && !dos.gate_open && !dos.running,
                  "decline stops DOS controllers and keeps USB off in Windows");
            check(!dos.dma_allocated && !dos.dma_locked, "decline releases partial reservation");
            check(dos.returned_chain == dos.prior_chain && !dos.offer.generation &&
                  !dos.offer.previous_chain && !dos.offer.dma.base && !dos.offer.dma.bytes,
                  "decline returns prior chain alone");
            leave_windows(&dos, 0, 0, NULL);
            check(!dos.in_windows && dos.running == (win_only ? 0 : ALL_CONTROLLERS) &&
                  dos.gate_open == !win_only,
                  "decline return starts DOS afresh unless WIN");
            check(dos.calls[strlen(dos.calls) - 1] == (win_only ? 'S' : 'R'),
                  "decline return uses ordinary DOS restart without VxD result");
        }
    }
}

static void test_offers(void)
{
    static const struct {
        int trustworthy;
        enum exit_proof proof[CONTROLLERS];
        unsigned fresh;
        int retain;
    } exits[] = {
        {1, {HALTED, HALTED}, ALL_CONTROLLERS, 0},
        {1, {FENCED, HALTED}, 0, 1},
        {1, {FENCED, FENCED}, 0, 1},
        {1, {HALTED, UNKNOWN}, 0, 1},
        {1, {UNKNOWN, FENCED}, 0, 1},
        {0, {HALTED, HALTED}, 0, 1},
        {1, {UNTOUCHED, UNTOUCHED}, ALL_CONTROLLERS, 0},
    };
    static const struct {
        struct preflight input;
        uint32_t base, bytes;
    } addresses[] = {
        /* HIMEM-like aligned address, and an identity-mapped lock needing trim. */
        {{1, 1, 1, 1, 0x100000, 0x100000, 8}, 0x100000, 8192},
        {{1, 1, 1, 1, 0x200400, 0x200400, 9}, 0x201000, 4096},
    };
    unsigned i, j, fresh;
    int win_only;
    for (win_only = 0; win_only <= 1; ++win_only) {
        for (i = 0; i < sizeof(addresses) / sizeof(addresses[0]); ++i) {
            for (j = 0; j < sizeof(exits) / sizeof(exits[0]); ++j) {
                struct dos dos = boot_dos(win_only);
                enter_windows(&dos, &addresses[i].input);
                check(!strcmp(dos.calls, "ALSP"), "offer locks before stop and publishes after stop");
                check(!dos.decline && dos.in_windows && !dos.gate_open && !dos.running &&
                      dos.dma_locked && dos.dma_allocated, "offer holds separate DMA with DOS stopped");
                check(dos.offer.generation && dos.offer.previous_chain == dos.prior_chain &&
                      dos.returned_chain != dos.prior_chain, "offer links prior startup chain");
                check(dos.offer.dma.base == addresses[i].base &&
                      dos.offer.dma.bytes == addresses[i].bytes, "offer describes whole physical pages");

                leave_windows(&dos, exits[j].trustworthy, 1, exits[j].proof);
                fresh = win_only ? 0 : exits[j].fresh;
                check(dos.dma_locked == exits[j].retain && dos.dma_allocated == exits[j].retain,
                      "DMA release requires proof for every controller");
                check(!dos.in_windows && !dos.offer.generation &&
                      !dos.offer.dma.base && !dos.offer.dma.bytes, "return revokes offer and descriptor");
                check(dos.running == fresh && dos.gate_open == (fresh != 0),
                      "fresh start honors WIN and retention");
                check(!strcmp(dos.calls, exits[j].retain ? "ALSP" : fresh ? "ALSPUFR" : "ALSPUF"),
                      "return unlocks then frees before any fresh start");
                leave_windows(&dos, exits[j].trustworthy, 1, exits[j].proof);
                check(!strcmp(dos.calls, exits[j].retain ? "ALSP" : fresh ? "ALSPUFR" : "ALSPUF"),
                      "duplicate return leaves ownership alone");
            }
        }
    }
}

static void test_retention(void)
{
    const struct preflight input = {1, 1, 1, 1, 0x100000, 0x100000, 100};
    const enum exit_proof untouched[] = {UNTOUCHED, UNTOUCHED};
    const enum exit_proof retained[] = {HALTED, RETAINED};
    struct dos dos = boot_dos(0);

    enter_windows(&dos, &input);
    leave_windows(&dos, 1, 2, untouched);
    check(dos.dma_locked && !dos.gate_open && !dos.active_generation,
          "stale generation cannot release the DMA reservation");
    leave_windows(&dos, 1, 1, untouched);
    check(dos.dma_locked && !dos.gate_open,
          "duplicate exit cannot release retained XMS");

    dos = boot_dos(0);
    enter_windows(&dos, &input);
    leave_windows(&dos, 1, 1, retained);
    check(dos.dma_allocated && dos.dma_locked && !dos.gate_open,
          "explicit retention keeps the XMS lock");
}

int main(void)
{
    test_descriptors();
    test_declines();
    test_offers();
    test_retention();
    printf("enhxmsmodel: %u checks, %u failures\n", checks, failures);
    return failures != 0;
}
