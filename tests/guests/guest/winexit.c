/* winexit.c - ends the Windows session after a number of seconds, for the
 * baseline guests (WIN.INI run=), so that a run leaves Windows without
 * keystrokes. Test code, not a driver.
 *
 *   wcc -q -ml -zw -bt=windows -ox -s winexit.c
 *   wlink system windows file winexit.obj name WINEXIT.EXE
 *
 *   WINEXIT [seconds]          (default 90)
 *
 * Counts one-second WM_TIMER messages of a thread timer, then calls
 * ExitWindows; if a program refuses, it tries again every ten seconds.
 */
#include <windows.h>

int PASCAL WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show)
{
    MSG msg;
    unsigned secs = 0, n = 0;

    (void)inst;
    (void)prev;
    (void)show;
    while (*cmd == ' ')
        cmd++;
    while (*cmd >= '0' && *cmd <= '9')
        secs = secs * 10 + (unsigned)(*cmd++ - '0');
    if (secs == 0)
        secs = 90;
    if (!SetTimer(NULL, 1, 1000, NULL))
        return 1;
    while (GetMessage(&msg, NULL, 0, 0)) {
        if (msg.message == WM_TIMER && ++n >= secs) {
            ExitWindows(0, 0);
            n = secs - 10;
        }
        DispatchMessage(&msg);
    }
    return 0;
}
