/* A small clock for hostmod.c, under the test's hand, in place of the helpers' own
   (rdcvclk.c), which stopmod.c runs. */
#include "rdcvtime.h"
#include "rdcvcpu.h"

#define VTD_HZ 1193182UL
#define STALL_READS 256

extern u32 __cdecl rdcu_vmm_time(void);

static u32 raw_last, elapsed_ms, fraction;
static int clock_started;

/* Called with interrupts off. The heartbeat will sample more frequently
 * than one low-dword wrap (about one hour on VTD).
 */
static void sample(u32 raw)
{
    u32 delta = raw - raw_last;
    if (!clock_started) {
        clock_started = 1;
        raw_last = raw;
        return;
    }
    /* VTD can briefly report an older count. At the sampling cadence
     * here a forward step is always less than half the low-word range.
     */
    if ((s32)delta < 0)
        return;
    raw_last = raw;
#if RDCU_VMM_TARGET == 0x0300
    elapsed_ms += delta;
#else
    elapsed_ms += delta / VTD_HZ * 1000;
    fraction += delta % VTD_HZ * 1000;
    elapsed_ms += fraction / VTD_HZ;
    fraction %= VTD_HZ;
#endif
}

u32 rdcv_ms(void)
{
    u32 ms, flags = cpu_save_cli();
    sample(rdcu_vmm_time());
    ms = elapsed_ms;
    cpu_restore(flags);
    return ms;
}

u32 rdcv_fine(void)
{
    u32 raw, flags = cpu_save_cli();
    sample(rdcu_vmm_time());
    raw = raw_last;
    cpu_restore(flags);
    return raw;
}

u32 rdcv_fine_per_ms(void)
{
#if RDCU_VMM_TARGET == 0x0300
    return 1;
#else
    return VTD_HZ / 1000;
#endif
}

u32 rdcv_clock_kind(void)
{
#if RDCU_VMM_TARGET == 0x0300
    return RDCV_CLK_SYSTIME;
#else
    return RDCV_CLK_VTD;
#endif
}

int rdcv_clock_has_vtd(void)
{
    return rdcv_clock_kind() == RDCV_CLK_VTD;
}

/* In this milestone the contract adapter uses its own cancel-aware waits.
 * The shared pump's legacy inline wait also has this sampling entry.
 */
u32 rdcv_clock_sample(u32 *part, int *held)
{
    u32 ms, flags = cpu_save_cli();
    sample(rdcu_vmm_time());
    *part = fraction / 1000;     /* The pinned pump takes whole VTD counts. */
    *held = 0;
    ms = elapsed_ms;
    cpu_restore(flags);
    return ms;
}

int rdcv_clock_stands(void)
{
    return !(cpu_flags() & 0x200);
}

/* A counter that agrees with the count above, so that it holds no wait back. stopmod.c
 * runs the real one, with and without a counter. */
u32 rdcv_tsc_per_ms(void)
{
    return 1000;
}

u32 rdcv_tsc_ms(u32 *t, u32 *rem)
{
    u32 passed = elapsed_ms - t[0];

    (void)rem;
    t[0] = elapsed_ms;
    return passed;
}

static void wait_counts(u32 minimum)
{
    u32 start = rdcv_fine(), n;
    for (n = 0; n < STALL_READS; ++n)
        if (rdcv_fine() - start >= minimum)
            return;
}

void rdcv_step(void)
{
    wait_counts(rdcv_clock_has_vtd() ? 61 : 1);
}

/* Private clock hooks used by the pinned executor. The model
 * uses the ordinary clock without a qualified epoch.
 */
/* Keeps the core executor on its unqualified path. */
int rdcv_clock_opted_in(void)
{
    return 0;
}

/* Reports that no qualified stop is in progress. */
int rdcv_clock_closing(void)
{
    return 0;
}

/* Leaves context checks to the legacy executor. */
int rdcv_clock_work_context(void)
{
    return 1;
}

/* Reports that no qualified SYNC reservation exists. */
int rdcv_sync_reserved(void)
{
    return 0;
}

/* Has no qualified entry to count. */
void rdcv_clock_entry_begin(void)
{
}

/* Has no qualified handoff to deliver. */
void rdcv_clock_entry_end(void)
{
}

/* Has no qualified heartbeat origin to update. */
void rdcv_clock_callout(void)
{
}

/* Has no qualified admission to revoke. */
void rdcv_clock_fault(u32 reason)
{
    (void)reason;
}

/* Has no qualified span to fault. */
void rdcv_clock_span_fault(void)
{
}

/* Supplies the unqualified exclusion origin. */
void rdcv_clock_exclusion_origin(u32 origin[2])
{
    origin[0] = origin[1] = 0;
}

/* Leaves the legacy exclusion and its saved flags intact. */
int rdcv_clock_exclusion_admit_from(u32 *flags, u32 max_us, const u32 origin[2])
{
    (void)flags;
    (void)max_us;
    (void)origin;
    return RDCV_OK;
}

/* Accepts legacy exclusion without clock accounting. */
int rdcv_clock_exclusion_try_begin(u32 max_us)
{
    (void)max_us;
    return RDCV_OK;
}

/* Ends legacy exclusion without clock accounting. */
int rdcv_clock_exclusion_end(void)
{
    return RDCV_OK;
}

/* Refuses a qualified scan without an epoch. */
int rdcv_clock_scan_begin_from(u32 *flags, u32 kind, u32 max_us,
                               RDCV_RESERVATION *r, const u32 origin[2])
{
    (void)r;
    (void)flags;
    (void)kind;
    (void)max_us;
    (void)origin;
    return RDCV_ERR_STATE;
}

/* Has no admitted scan in which to reserve. */
void rdcv_clock_scan_reserve(u32 kind, u32 max_us, RDCV_RESERVATION *r)
{
    (void)kind;
    (void)max_us;
    (void)r;
}

/* Refuses the qualified stop scan before retry or flag changes. */
int rdcv_clock_stop_scan_begin_from(u32 *flags, u32 max_us, const u32 origin[2],
                                    u32 retry_budget, int *fallback)
{
    (void)flags;
    (void)max_us;
    (void)origin;
    (void)retry_budget;
    *fallback = 1;
    return RDCV_ERR_STATE;
}

/* Refuses a closing exclusion without a stop witness. */
int rdcv_clock_stop_exclusion_admit_from(u32 *flags, u32 max_us, const u32 origin[2],
                                         u32 retry_budget)
{
    (void)flags;
    (void)max_us;
    (void)origin;
    (void)retry_budget;
    return RDCV_ERR_CLOCK;
}

/* Refuses a qualified reservation in the legacy adapter. */
int rdcv_reserve_set(u32 kind, u32 max_us, RDCV_RESERVATION *r)
{
    (void)r;
    (void)kind;
    (void)max_us;
    return RDCV_ERR_STATE;
}

/* Refuses a stop reservation without debiting its budget. */
int rdcv_reserve_stop_set(u32 max_us, u32 *budget_us, RDCV_RESERVATION *r)
{
    (void)r;
    (void)max_us;
    (void)budget_us;
    return RDCV_ERR_STATE;
}

/* Has no qualified reservation to release. */
void rdcv_reserve_end(RDCV_RESERVATION *r)
{
    (void)r;
}

/* Has no qualified clock to check. */
int rdcv_clock_check_live(void)
{
    return RDCV_ERR_CLOCK;
}

/* Has no qualified limits to publish. */
int rdcv_clock_get_limits(RDCV_CLOCK_LIMITS *limits)
{
    (void)limits;
    return RDCV_ERR_CLOCK;
}

/* Cannot prove a qualified gap without an epoch. */
int rdcv_clock_gap(void)
{
    return RDCV_ERR_CLOCK;
}

/* Cannot prove a qualified live window. */
int rdcv_clock_window(u32 span_us)
{
    (void)span_us;
    return RDCV_ERR_CLOCK;
}

/* Cannot prove a qualified stop window. */
int rdcv_clock_stop_window(u32 span_us)
{
    (void)span_us;
    return RDCV_ERR_CLOCK;
}

/* Cannot supply a qualified live stamp. */
int rdcv_clock_stamp(RDCV_ELAPSED *stamp)
{
    (void)stamp;
    return RDCV_ERR_CLOCK;
}

/* Cannot supply a qualified stop stamp. */
int rdcv_clock_stop_stamp(RDCV_ELAPSED *stamp)
{
    (void)stamp;
    return RDCV_ERR_CLOCK;
}

/* Cannot bound a qualified live interval. */
int rdcv_clock_bounds(const RDCV_ELAPSED *start, u32 lower[2], u32 upper[2])
{
    (void)start;
    (void)lower;
    (void)upper;
    return RDCV_ERR_CLOCK;
}

/* Cannot bound a qualified stop interval. */
int rdcv_clock_stop_bounds(const RDCV_ELAPSED *start, u32 lower[2], u32 upper[2])
{
    (void)start;
    (void)lower;
    (void)upper;
    return RDCV_ERR_CLOCK;
}

/* Cannot convert a qualified stamp to a TSC deadline. */
int rdcv_clock_deadline(const RDCV_ELAPSED *stamp, u32 ms, u32 due[2])
{
    (void)stamp;
    (void)ms;
    (void)due;
    return RDCV_ERR_CLOCK;
}

/* Has no qualified elapsed reading to publish. */
int rdcv_elapsed_read(RDCV_ELAPSED *elapsed)
{
    (void)elapsed;
    return RDCV_ERR_CLOCK;
}
