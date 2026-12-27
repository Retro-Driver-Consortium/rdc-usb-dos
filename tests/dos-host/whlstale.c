/* whlstale.c - WHLSTALE.EXE, test code for readrun.py --scenario win3 --stale (design
   record 0006, section 3, change M8): a Windows 3.x program that does what a wheel helper
   that dies does to the mouse driver. It registers a window of its own with
   RDCUMOUS.DRV's RdcUsbSetWheelWindow, in the place of RDCUWHL.EXE's, then destroys the
   window and ends without unregistering it, so that the driver holds a window that is
   gone. Not a driver of this project.

   Built by readrun.py with Open Watcom 2: wcc -q -ml -zw -bt=windows, wlink system
   windows. */
#include <windows.h>

typedef void (FAR PASCAL *SETWHEELPROC)(HWND);

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hprev, LPSTR cmd, int show)
{
    WNDCLASS wc;
    HWND hwnd;
    HMODULE hm;
    SETWHEELPROC setw;

    (void)hprev;
    (void)cmd;
    (void)show;
    hm = GetModuleHandle("MOUSE");
    setw = hm ? (SETWHEELPROC)GetProcAddress(hm, "RdcUsbSetWheelWindow") : NULL;
    if (!setw)
        return 1;
    wc.style = 0;
    wc.lpfnWndProc = DefWindowProc;
    wc.cbClsExtra = 0;
    wc.cbWndExtra = 0;
    wc.hInstance = hi;
    wc.hIcon = NULL;
    wc.hCursor = NULL;
    wc.hbrBackground = NULL;
    wc.lpszMenuName = NULL;
    wc.lpszClassName = "RdcuWhlStale";
    if (!RegisterClass(&wc))
        return 1;
    hwnd = CreateWindow("RdcuWhlStale", "", WS_OVERLAPPED, 0, 0, 0, 0, NULL, NULL, hi, NULL);
    if (!hwnd)
        return 1;
    setw(hwnd);
    DestroyWindow(hwnd);
    return 0;
}
