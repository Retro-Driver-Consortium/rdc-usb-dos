/* Windows 3.x SYSTEM and WM_TIMER timing, record 0016, sections 14.5-14.6. */
#include <windows.h>
#include <string.h>
#include "rdcutclk.h"

WORD WINAPI CreateSystemTimer(WORD, FARPROC);
WORD WINAPI KillSystemTimer(WORD);

#define LIMIT 4096
#define POST_TIMER (WM_USER + 1)
#define DURATION (30 * PIT_HZ)

static unsigned long coarse_clock(void);
#pragma aux coarse_clock = \
    "rdtsc" "shrd eax,edx,8" "mov edx,eax" "shr edx,16" \
    value [dx ax] modify exact [ax dx]

/* DPMI expects ES:DI. The static frame is in DGROUP, addressed by DS. */
static int simulate(unsigned frame_offset);
#pragma aux simulate = \
    "push bp" "push ds" "push es" "push ds" "pop es" \
    "mov ax,0300h" "mov bx,0017h" "xor cx,cx" "sti" "int 31h" "sbb ax,ax" \
    "pop es" "pop ds" "pop bp" \
    parm [di] value [ax] modify exact [ax bx cx dx si di]

#pragma pack(push, 1)
static struct {
    DWORD edi, esi, ebp, reserved, ebx, edx, ecx, eax;
    WORD flags, es, ds, fs, gs, ip, cs, sp, ss;
} frame;
#pragma pack(pop)
typedef char frame_size[sizeof(frame) == 50 ? 1 : -1];

struct stamp {
    DWORD coarse;
    WORD pit;
};

static struct stamp samples[LIMIT], started, last_task;
static volatile unsigned captured, overflow, phase, system_active;
static unsigned char post_failed[LIMIT];
static unsigned protected_mode, bad, next_fn, write_bad;
static DWORD ratio;
static HWND window;
static HFILE output;
static struct timing task, post, calls[3];

static void stamp(struct stamp *s)
{
    unsigned flags = clock_lock();
    s->pit = pit2_read();
    s->coarse = coarse_clock();
    clock_unlock(flags);
}

static int calibrate(void)
{
    struct stamp a, b, last;
    DWORD ticks = 0, polls = 2000000UL;

    stamp(&a);
    last = a;
    do {
        stamp(&b);
        ticks += (WORD)(last.pit - b.pit);
        last = b;
    } while (ticks < PIT_HZ / 2 && --polls);
    if (!polls)
        return 0;
    ratio = ((b.coarse - a.coarse) * 256UL) / ticks;
    return ratio != 0;
}

static DWORD between(const struct stamp *a, const struct stamp *b)
{
    DWORD estimate, answer;
    WORD phase_ticks = a->pit - b->pit;

    estimate = (DWORD)(((unsigned __int64)(b->coarse - a->coarse) * 256) / ratio);
    answer = (estimate + 32768UL - phase_ticks) & 0xffff0000UL;
    answer += phase_ticks;
    if ((long)(answer - estimate) > 8192L ||
        (long)(estimate - answer) > 8192L || answer >= 0x80000000UL) {
        bad = 1;
        return 0;
    }
    return answer;
}

static int int17(unsigned ax)
{
    if (!protected_mode)
        return printer_call(ax);
    memset(&frame, 0, sizeof(frame));
    frame.eax = ax;
    if (simulate((unsigned)(DWORD)(void __far *)&frame))
        return -1;
    return (WORD)frame.eax;
}

/* SYSTEM runs at interrupt time. Timestamp and post to the task. */
void __far __loadds __saveregs system_tick(void)
{
    unsigned flags = clock_lock();
    unsigned i = captured;
    if (system_active || i == LIMIT) {
        overflow = 1;
        clock_unlock(flags);
        return;
    }
    system_active = 1;
    clock_unlock(flags);
    stamp(&samples[i]);
    captured = i + 1;
    post_failed[i] = !PostMessage(window, POST_TIMER, phase, i);
    system_active = 0;
}

static void bios_sample(struct timing *s, unsigned fn)
{
    struct stamp a, b;
    int ax;

    stamp(&a);
    ax = int17((fn << 8) | 'W');
    stamp(&b);
    if (ax == -1)
        bad = 1;
    else
        status_add(s, between(&a, &b), (WORD)ax >> 8);
}

static void service(unsigned index)
{
    struct stamp a;
    unsigned fn;

    stamp(&a);
    if (between(&started, &a) >= DURATION)
        return;
    timing_add(&task, between(&last_task, &a));
    last_task = a;
    if (index < LIMIT)
        timing_add(&post, between(&samples[index], &a));
    if (phase < 3)
        return;

    fn = next_fn;
    next_fn = (next_fn + 1) % 3;
    bios_sample(&calls[fn], fn);
}

LRESULT CALLBACK __export handler(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (phase && msg == POST_TIMER && wp == phase && (phase & 1)) {
        service((unsigned)lp);
        return 0;
    }
    if (phase && msg == WM_TIMER && wp == phase && !(phase & 1)) {
        service(LIMIT);
        return 0;
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

static void line(const char *s)
{
    unsigned len = lstrlen(s);
    if (_lwrite(output, s, len) != len)
        write_bad = 1;
}

static void trend(const char *name, const struct timing *s, DWORD tail)
{
    char row[128];
    wsprintf(row, "T %s %lu %lu %lu %lu %lu %lu %lu\r\n", (LPSTR)name,
             s->n, s->min, s->max, s->sum, s->late40, s->late60, tail);
    line(row);
}

static void call_row(const char *name, unsigned fn, const struct timing *s)
{
    char row[128];
    wsprintf(row, "I %s %u %lu %lu %lu %lu %lu %u %u %u %u\r\n",
             (LPSTR)name, fn, s->n, s->min, s->max, s->sum,
             s->n ? s->sum / s->n : 0UL, s->both, s->either, s->busy, s->timeout);
    line(row);
}

static int bios_cases(void)
{
    static const char *const names[] = {"native", "busy-sim", "timeout-sim", "chain"};
    struct timing stats;
    unsigned mode, fn, i;

    for (mode = NATIVE; mode <= CHAIN; ++mode) {
        if (int17(HOOK_MODE | mode) != HOOK_ANSWER)
            return 0;
        for (fn = 0; fn < 3; ++fn) {
            memset(&stats, 0, sizeof(stats));
            for (i = 0; i < SAMPLE_COUNT && !bad; ++i)
                bios_sample(&stats, fn);
            call_row(names[mode], fn, &stats);
        }
    }
    return !bad && !write_bad;
}

void __far rdcu_tim_entry(void);
#pragma aux rdcu_tim_entry "rdcu_tim_entry"

static int run_phase(unsigned leg, const char *name)
{
    struct stamp now, stopped, last;
    struct timing callback;
    DWORD elapsed, tail;
    unsigned id, i, failed = 0, system = leg & 1;
    MSG msg;
    char row[128];

    memset(&callback, 0, sizeof(callback));
    memset(&task, 0, sizeof(task));
    memset(&post, 0, sizeof(post));
    memset(calls, 0, sizeof(calls));
    captured = overflow = next_fn = 0;
    stamp(&started);
    last_task = started;
    phase = leg;
    id = system ? CreateSystemTimer(20, (FARPROC)rdcu_tim_entry) :
                  SetTimer(window, leg, 20, NULL);
    if (!id) {
        phase = 0;
        return 0;
    }
    do {
        if (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT)
                bad = 1;
            else
                DispatchMessage(&msg);
        }
        stamp(&now);
        elapsed = between(&started, &now);
    } while (elapsed < DURATION && !bad);

    if (system)
        KillSystemTimer(id);
    else
        KillTimer(window, leg);
    phase = 0;
    if (bad || overflow)
        return 0;

    /* A sample can arrive after the nominal cutoff while the timer is
       being cancelled. Use the same upper boundary for both clocks. */
    stopped = now;
    if (system) {
        last = started;
        for (i = 0; i < captured; ++i) {
            if (between(&started, &samples[i]) >= DURATION)
                break;
            timing_add(&callback, between(&last, &samples[i]));
            last = samples[i];
            failed += post_failed[i];
        }
    }
    wsprintf(row, "W %s %lu %u\r\n", (LPSTR)name, elapsed, failed);
    line(row);
    if (system) {
        tail = elapsed - between(&started, &last);
        trend("callback", &callback, tail);
    }
    trend("task", &task, between(&last_task, &stopped));
    if (system)
        trend("post", &post, 0);
    if (leg >= 3) {
        for (i = 0; i < 3; ++i)
            call_row(name, i, &calls[i]);
    }
    return !bad && !write_bad;
}

int PASCAL WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR command, int show)
{
    static const char *const names[] = {"system", "user", "system-load", "user-load"};
    WNDCLASS wc;
    unsigned i, saved;
    DWORD version = GetVersion();
    char row[80];
    int ok = 0;

    (void)prev;
    (void)command;
    (void)show;
    protected_mode = !!(GetWinFlags() & WF_PMODE);
    output = _lcreat("C:\\RDCU\\WINTIM.TXT", 0);
    if (output == HFILE_ERROR)
        goto exit_windows;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = handler;
    wc.hInstance = inst;
    wc.lpszClassName = "RDCUTIM";
    if (!RegisterClass(&wc))
        goto close;
    window = CreateWindow("RDCUTIM", "RDCUTIM", 0, 0, 0, 0, 0,
                          NULL, NULL, inst, NULL);
    if (!window)
        goto close;
    wsprintf(row, "P 1 %u %u %u\r\n", LOBYTE(LOWORD(version)),
             HIBYTE(LOWORD(version)), protected_mode);
    line(row);
    saved = pit2_start();
    if (int17(HOOK_QUERY) == HOOK_ANSWER && calibrate() && bios_cases()) {
        for (i = 0; i < 4 && run_phase(i + 1, names[i]); ++i)
            ;
        ok = i == 4;
    }
    outp(0x61, (inp(0x61) & ~3) | saved);
    DestroyWindow(window);
    if (ok)
        line("END\r\n");
close:
    if (_lclose(output) == HFILE_ERROR)
        ok = 0;
exit_windows:
    ExitWindows(0, 0);
    return !ok || write_bad;
}
