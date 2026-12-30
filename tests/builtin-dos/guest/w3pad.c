/* SPDX-License-Identifier: GPL-2.0-or-later */
/* w3pad.c - W3PAD.EXE, test code for enh.py: a Windows 3.x program whose one window covers
   the screen and which writes a line to port E9h, the emulator's debug console, for each
   mouse button and key pressed and let go and for the pointer's moves: "SCREEN mode
   version", "M x y", "D n x y", "U n x y", "K vk", "k vk", and "S n" for a line or page of its
   scroll bar asked for (0 to 3), which is what the wheel helper does. F3 starts C:\RT\BOX.BAT in a DOS
   session, F2 ends Windows. F4 begins and ends copying C:\RT\BIG.DAT to D: over and over,
   read back and compared: "COPY n ok, or bad, the longest file call in ms, all of it in ms". Not a driver of this project. Built by enh.py with Open
   Watcom 2. */
#include <windows.h>
#include <conio.h>

static void line(LPSTR fmt, WORD a, WORD b, WORD c)
{
    static char t[48];
    int n = wsprintf(t, fmt, a, b, c), i;

    for (i = 0; i < n; ++i) outp(0xE9, t[i]);
}

/* ---- F4: the copy, 8 KB at a timer message, so that Windows goes on beside it ---- */
#define PIECE 8192
static BYTE piece[PIECE], other[PIECE];
static HFILE from = HFILE_ERROR, to = HFILE_ERROR;
static int copying, reading;
static WORD copies;
static DWORD began, longest;

static void copy_close(void)
{
    if (from != HFILE_ERROR) _lclose(from);
    if (to != HFILE_ERROR) _lclose(to);
    from = to = HFILE_ERROR;
}

static void copy_told(WORD good)
{
    copy_close();
    line("COPY %u ", copies++, 0, 0);
    line(good ? "ok %u %u\n" : "bad %u %u\n", (WORD)longest, (WORD)(GetTickCount() - began), 0);
    reading = 0;
    longest = 0;
    if (!good) copying = 0;
}

static void copy_step(void)
{
    static char name[] = "d:\\big0.dat";
    DWORD at = GetTickCount();
    int n, m, i;

    if (from == HFILE_ERROR) {
        name[6] = (char)('0' + copies % 4);
        if (!reading) began = at;
        from = _lopen("c:\\rt\\big.dat", OF_READ);
        to = reading ? _lopen(name, OF_READ) : _lcreat(name, 0);
        if (from == HFILE_ERROR || to == HFILE_ERROR) {
            copy_told(0);
            return;
        }
    }
    n = _lread(from, (LPSTR)piece, PIECE);
    if (n > 0 && !reading && _lwrite(to, (LPSTR)piece, n) != n) n = -1;
    if (n >= 0 && reading) {
        m = _lread(to, (LPSTR)other, PIECE);
        for (i = 0; i < n && m == n; ++i) if (piece[i] != other[i]) m = -1;
        if (m != n) n = -1;
    }
    if (n <= 0) copy_close();
    if (GetTickCount() - at > longest) longest = GetTickCount() - at;
    if (n < 0) copy_told(0);
    else if (!n && reading) copy_told(1);
    else if (!n) reading = 1;
}

LRESULT FAR PASCAL __export proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    PAINTSTRUCT ps;

    switch (m) {
    case WM_VSCROLL:
        if (wp < 4) line("S %u\n", wp, 0, 0);
        return 0;
    case WM_NCMOUSEMOVE:
    case WM_MOUSEMOVE:
        line("M %u %u\n", LOWORD(lp), HIWORD(lp), 0);
        return 0;
    case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN:
        line("D %u %u %u\n", m == WM_LBUTTONDOWN ? 1 : m == WM_RBUTTONDOWN ? 2 : 3, LOWORD(lp), HIWORD(lp));
        return 0;
    case WM_LBUTTONUP: case WM_RBUTTONUP: case WM_MBUTTONUP:
        line("U %u %u %u\n", m == WM_LBUTTONUP ? 1 : m == WM_RBUTTONUP ? 2 : 3, LOWORD(lp), HIWORD(lp));
        return 0;
    case WM_KEYDOWN:
        line("K %u\n", wp, 0, 0);
        if (wp == VK_F2) ExitWindows(0L, 0);
        if (wp == VK_F4) copying = !copying;
        if (wp == VK_F3) WinExec("c:\\rt\\box.bat", SW_SHOW);
        return 0;
    case WM_KEYUP:
        line("k %u\n", wp, 0, 0);
        return 0;
    case WM_TIMER:
        if (copying) copy_step();
        else copy_close();
        return 0;
    case WM_ACTIVATE:
        line(wp ? "ACTIVE\n" : "INACTIVE\n", 0, 0, 0);
        break;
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
    wc.lpszClassName = "RdcuW3Pad";
    if (!RegisterClass(&wc)) return 1;
    hwnd = CreateWindow("RdcuW3Pad", "W3PAD", WS_POPUP | WS_VISIBLE | WS_VSCROLL, 0, 0, GetSystemMetrics(SM_CXSCREEN),
                        GetSystemMetrics(SM_CYSCREEN), NULL, NULL, hi, NULL);
    if (!hwnd) return 1;
    SetFocus(hwnd);
    SetScrollRange(hwnd, SB_VERT, 0, 100, FALSE);
    SetScrollPos(hwnd, SB_VERT, 50, TRUE);
    SetTimer(hwnd, 1, 55, NULL);
    fl = GetWinFlags();
    ver = LOWORD(GetVersion());
    line("SCREEN %c %u.%02u\n", (fl & WF_ENHANCED) ? 'E' : (fl & WF_PMODE) ? 'S' : 'R', LOBYTE(ver), HIBYTE(ver));
    while (GetMessage(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    return 0;
}
