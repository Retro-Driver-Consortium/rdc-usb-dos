/* w3log.c - W3LOG.EXE, test code for readrun.py --scenario win3in (design record 0006,
   section 11): a Windows 3.x program whose one window covers the screen and which adds a
   line to C:\RDCU\W3LOG.TXT for each button pressed on a mouse, with the position the
   message gives ("LB x y", "RB x y", "MB x y"), and for each key pressed, with its virtual
   key and its message's flag word ("KEY vk flags", "SYS vk flags" for WM_SYSKEYDOWN). Its
   first line is "SCREEN cx cy mode version", the screen's size, E, S or R for 386
   enhanced, standard and real mode, and Windows' version. S starts Windows' own Setup
   over it, Q ends Windows. Not a driver of this project.

   Built by readrun.py with Open Watcom 2: wcc -q -ml -zw -bt=windows, wlink system
   windows. */
#include <windows.h>

static int cx, cy;

static void line(LPSTR fmt, WORD a, WORD b)
{
    static char t[48];
    HFILE f;
    int n;

    n = wsprintf(t, fmt, a, b);
    f = _lopen("C:\\RDCU\\W3LOG.TXT", OF_WRITE);
    if (f == HFILE_ERROR)
        f = _lcreat("C:\\RDCU\\W3LOG.TXT", 0);
    if (f == HFILE_ERROR)
        return;
    _llseek(f, 0L, 2);
    _lwrite(f, t, n);
    _lclose(f);
}

LRESULT FAR PASCAL __export proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    PAINTSTRUCT ps;

    switch (m) {
    case WM_LBUTTONDOWN:
        line("LB %u %u\r\n", LOWORD(lp), HIWORD(lp));
        return 0;
    case WM_RBUTTONDOWN:
        line("RB %u %u\r\n", LOWORD(lp), HIWORD(lp));
        return 0;
    case WM_MBUTTONDOWN:
        line("MB %u %u\r\n", LOWORD(lp), HIWORD(lp));
        return 0;
    case WM_KEYDOWN:
        line("KEY %02X %04X\r\n", wp, HIWORD(lp));
        if (wp == 'Q')
            ExitWindows(0L, 0);
        if (wp == 'S')
            WinExec("setup.exe", SW_SHOW);
        return 0;
    case WM_SYSKEYDOWN:
        line("SYS %02X %04X\r\n", wp, HIWORD(lp));
        return 0;
    case WM_SYSKEYUP:
    case WM_SYSCHAR:
        return 0;
    case WM_PAINT:
        BeginPaint(w, &ps);
        EndPaint(w, &ps);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(w, m, wp, lp);
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hprev, LPSTR cmd, int show)
{
    WNDCLASS wc;
    HWND hwnd;
    MSG msg;
    DWORD fl;
    WORD ver;

    (void)hprev;
    (void)cmd;
    (void)show;
    wc.style = 0;
    wc.lpfnWndProc = proc;
    wc.cbClsExtra = 0;
    wc.cbWndExtra = 0;
    wc.hInstance = hi;
    wc.hIcon = NULL;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = GetStockObject(WHITE_BRUSH);
    wc.lpszMenuName = NULL;
    wc.lpszClassName = "RdcuW3Log";
    if (!RegisterClass(&wc))
        return 1;
    cx = GetSystemMetrics(SM_CXSCREEN);
    cy = GetSystemMetrics(SM_CYSCREEN);
    hwnd = CreateWindow("RdcuW3Log", "W3LOG", WS_POPUP | WS_VISIBLE, 0, 0, cx, cy, NULL, NULL, hi, NULL);
    if (!hwnd)
        return 1;
    SetFocus(hwnd);
    fl = GetWinFlags();
    line("SCREEN %u %u", cx, cy);
    line(" %c", (fl & WF_ENHANCED) ? 'E' : (fl & WF_PMODE) ? 'S' : 'R', 0);
    ver = LOWORD(GetVersion());
    line(" %u.%02u\r\n", LOBYTE(ver), HIBYTE(ver));
    while (GetMessage(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    return 0;
}
