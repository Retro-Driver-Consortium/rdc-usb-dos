/* Windows 3.x audio guest probe. The runner selects its mode in WIN.INI. */
#include <windows.h>
#include <mmsystem.h>

#define OUT "C:\\RT\\OUT\\"
#define RATE 22050
#define BUFFERS 4
#define WAVE_BAR 201

typedef UINT (WINAPI *COUNT_FN)(void);
typedef UINT (WINAPI *OPEN_FN)(HWAVEOUT FAR *, UINT, const WAVEFORMAT FAR *,
                               DWORD, DWORD, DWORD);
typedef UINT (WINAPI *HDR_FN)(HWAVEOUT, WAVEHDR FAR *, UINT);
typedef UINT (WINAPI *DEV_FN)(HWAVEOUT);

static HFILE log_file;
static int page_down;
static WAVEHDR headers[BUFFERS + 1];
static HGLOBAL blocks[BUFFERS + 1];

static void log_number(LPCSTR label, UINT i, DWORD value)
{
    char line[80];
    int n = wsprintf(line, "%s %u %lu\r\n", label, i, value);
    _lwrite(log_file, line, n);
}

static int exists(LPCSTR path)
{
    OFSTRUCT of;
    return OpenFile(path, &of, OF_EXIST) != HFILE_ERROR;
}

static int signal_ready(void)
{
    static const char ready[] = "WAVETEST-READY-FOR-QMP";
    HFILE f = _lcreat("A:\\READY.FLG", 0);
    int ok;

    if (f == HFILE_ERROR)
        return 0;
    ok = _lwrite(f, ready, sizeof(ready) - 1) == sizeof(ready) - 1;
    return _lclose(f) == 0 && ok;
}

static void pump(void)
{
    MSG msg;
    while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    Yield();
}

static void wait_ms(DWORD ms)
{
    DWORD start = GetTickCount();
    while (GetTickCount() - start < ms)
        pump();
}

static int fill(UINT i, UINT count, UINT *phase)
{
    short FAR *samples;
    UINT j;

    blocks[i] = GlobalAlloc(GMEM_MOVEABLE, (DWORD)count * sizeof(short));
    if (!blocks[i])
        return 0;
    samples = (short FAR *)GlobalLock(blocks[i]);
    if (!samples)
        return 0;
    headers[i].lpData = (LPSTR)samples;
    headers[i].dwBufferLength = (DWORD)count * sizeof(short);
    /* A triangle wave with phase carried across all four headers. */
    for (j = 0; j < count; j++) {
        UINT ramp = *phase < RATE / 2 ? *phase : RATE - *phase;
        samples[j] = (short)(2 * ramp - RATE / 2);
        *phase += 440;
        if (*phase >= RATE)
            *phase -= RATE;
    }
    return 1;
}

static void play(UINT device, int unplug)
{
    HINSTANCE mm = LoadLibrary("MMSYSTEM.DLL");
    COUNT_FN count;
    OPEN_FN open_wave;
    HDR_FN prepare, write_wave, unprepare;
    DEV_FN reset, close_wave;
    PCMWAVEFORMAT fmt;
    HWAVEOUT out;
    DWORD start, poll;
    UINT i, prepared = 0, phase = 0, rc, before, queued = 0;
    int pending, marker = 0;

    if ((UINT)mm < 32) {
        log_number("MMSYSTEM", 0, (UINT)mm);
        return;
    }
    count = (COUNT_FN)GetProcAddress(mm, "WAVEOUTGETNUMDEVS");
    open_wave = (OPEN_FN)GetProcAddress(mm, "WAVEOUTOPEN");
    prepare = (HDR_FN)GetProcAddress(mm, "WAVEOUTPREPAREHEADER");
    write_wave = (HDR_FN)GetProcAddress(mm, "WAVEOUTWRITE");
    unprepare = (HDR_FN)GetProcAddress(mm, "WAVEOUTUNPREPAREHEADER");
    reset = (DEV_FN)GetProcAddress(mm, "WAVEOUTRESET");
    close_wave = (DEV_FN)GetProcAddress(mm, "WAVEOUTCLOSE");
    if (!count || !open_wave || !prepare || !write_wave || !unprepare || !reset || !close_wave) {
        log_number("EXPORTS", 0, 0);
        goto unload;
    }

    fmt.wf.wFormatTag = WAVE_FORMAT_PCM;
    fmt.wf.nChannels = 1;
    fmt.wf.nSamplesPerSec = RATE;
    fmt.wf.nAvgBytesPerSec = 2UL * RATE;
    fmt.wf.nBlockAlign = 2;
    fmt.wBitsPerSample = 16;
    before = count();
    log_number("DEVICES", 0, before);
    rc = open_wave(&out, device, &fmt.wf, 0, 0, CALLBACK_NULL);
    if (unplug) {
        log_number("BEFORE", device, rc);
        log_number("READY", 0, signal_ready());
        start = GetTickCount();
        while (rc && GetTickCount() - start < 90000UL) {
            wait_ms(250);
            rc = open_wave(&out, device, &fmt.wf, 0, 0, CALLBACK_NULL);
        }
        log_number("DEVICES", 1, count());
    }
    log_number("OPEN", device, rc);
    if (rc)
        goto unload;

    for (i = 0; i < BUFFERS + (UINT)unplug; i++) {
        UINT samples = (i == BUFFERS) ? 128 : (UINT)(3UL * RATE / BUFFERS) + (i >= 2);
        if (!fill(i, samples, &phase)) {
            log_number("ALLOC", i, 0);
            break;
        }
        rc = prepare(out, &headers[i], sizeof(WAVEHDR));
        log_number("PREPARE", i, rc);
        if (rc)
            break;
        prepared++;
    }
    if (prepared == BUFFERS + (UINT)unplug) {
        for (i = 0; i < BUFFERS; i++) {
            rc = write_wave(out, &headers[i], sizeof(WAVEHDR));
            log_number("WRITE", i, rc);
            if (rc)
                break;
            queued++;
        }
        if (unplug && queued == BUFFERS) {
            start = poll = GetTickCount();
            while (GetTickCount() - start < 15000UL) {
                if (GetTickCount() - poll >= 100) {
                    if (exists("A:\\UNPLUG.OK")) {
                        marker = 1;
                        break;
                    }
                    poll = GetTickCount();
                }
                pump();
            }
            log_number("MARKER", 0, marker);
            if (marker) {
                rc = write_wave(out, &headers[BUFFERS], sizeof(WAVEHDR));
                log_number("AFTERWRITE", BUFFERS, rc);
                if (!rc)
                    queued++;
            }
        }
    }

    start = GetTickCount();
    do {
        pending = 0;
        for (i = 0; i < queued; i++)
            pending |= !(headers[i].dwFlags & WHDR_DONE);
        if (pending)
            pump();
    } while (pending && GetTickCount() - start < 7000UL);

    for (i = 0; i < prepared; i++)
        log_number("FLAGS", i, headers[i].dwFlags);
    if (pending)
        log_number("RESET", 0, reset(out));
    for (i = 0; i < prepared; i++) {
        rc = unprepare(out, &headers[i], sizeof(WAVEHDR));
        log_number("UNPREPARE", i, rc);
        if (rc)
            blocks[i] = NULL;   /* The driver may still own this memory. */
    }
    rc = close_wave(out);
    log_number("CLOSE", 0, rc);
    for (i = 0; i < BUFFERS + 1; i++) {
        if (blocks[i]) {
            if (headers[i].lpData)
                GlobalUnlock(blocks[i]);
            GlobalFree(blocks[i]);
        }
    }
    if (rc)
        return;                /* Keep the module loaded until Windows exits. */

unload:
    FreeLibrary(mm);
}

LRESULT CALLBACK __export ProbeProc(HWND window, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_KEYDOWN && wp == VK_NEXT) {
        page_down = 1;
        return 0;
    }
    return DefWindowProc(window, msg, wp, lp);
}

static void mixer(HINSTANCE inst, int restart)
{
    HWND mix = NULL, bar = NULL, probe;
    static WNDCLASS wc;
    DWORD start;
    int before;

    log_number("LAUNCH", 0, WinExec("C:\\RDCU\\RDCUMIX.EXE", SW_SHOWNORMAL));
    start = GetTickCount();
    do {
        mix = FindWindow("RDCUMIX", NULL);
        if (mix)
            bar = GetDlgItem(mix, WAVE_BAR);
        if (bar && IsWindowEnabled(bar))
            break;
        pump();
    } while (GetTickCount() - start < 25000UL);
    if (!bar || !IsWindowEnabled(bar))
        return;
    before = GetScrollPos(bar, SB_CTL);
    log_number("WAVELEVEL", 0, before);
    if (restart)
        return;

    wc.lpfnWndProc = ProbeProc;
    wc.hInstance = inst;
    wc.lpszClassName = "WAVETEST";
    if (!RegisterClass(&wc))
        return;
    probe = CreateWindow("WAVETEST", "Wave test", WS_OVERLAPPED | WS_CAPTION,
                         0, 360, 160, 44, NULL, NULL, inst, NULL);
    if (!probe)
        return;
    ShowWindow(probe, SW_SHOWNORMAL);
    SetFocus(probe);
    log_number("READY", 0, signal_ready());
    start = GetTickCount();
    while (!page_down && GetTickCount() - start < 30000UL)
        pump();
    if (page_down) {
        /* Exercise the mixer's scrollbar handler and its normal save path. */
        SendMessage(mix, WM_VSCROLL, before < 90 ? SB_PAGEDOWN : SB_PAGEUP,
                    MAKELONG(0, bar));
        wait_ms(3000);
        log_number("WAVELEVEL", 1, GetScrollPos(bar, SB_CTL));
    }
    DestroyWindow(probe);
}

int PASCAL WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show)
{
    UINT mode = GetProfileInt("WaveTest", "Mode", 1);
    UINT device = GetProfileInt("WaveTest", "Device", 0);
    int restart = mode == 4 && exists(OUT "MIX1.TXT");

    (void)prev;
    (void)cmd;
    (void)show;
    SetErrorMode(SEM_FAILCRITICALERRORS);
    log_file = _lcreat(mode != 4 ? OUT "WAVE.TXT" :
                      restart ? OUT "MIX2.TXT" : OUT "MIX1.TXT", 0);
    if (log_file == HFILE_ERROR)
        return 1;
    if (mode == 3) {
        MessageBeep(0);
        log_number("MESSAGEBEEP", 0, 1);
        wait_ms(3000);
    } else if (mode == 4) {
        mixer(inst, restart);
    } else {
        play(device, mode == 2);
    }
    log_number("RETURNED", 0, 1);
    _lclose(log_file);
    ExitWindows(0, 0);
    return 0;
}
