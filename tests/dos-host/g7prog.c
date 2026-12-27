/* G7PROG.EXE records that the Program Manager window is visible in enhanced mode, and the
   file Windows ran it from. Started by WIN.INI, whose run= line names no arguments: each
   word of it is a program of its own. */
#include <windows.h>

int PASCAL WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show)
{
    MSG msg;
    HWND progman;
    HFILE file;
    DWORD version;
    char path[144];
    char line[200];
    int length;

    (void)prev;
    (void)cmd;
    (void)show;
    if (!SetTimer(NULL, 1, 1000, NULL))
        return 1;
    while (GetMessage(&msg, NULL, 0, 0)) {
        if (msg.message == WM_TIMER) {
            progman = FindWindow("Progman", NULL);
            if (progman && IsWindowVisible(progman))
                break;
        }
        DispatchMessage(&msg);
    }
    KillTimer(NULL, 1);
    if (!(GetWinFlags() & WF_ENHANCED))
        return 1;
    version = GetVersion();
    if (!GetModuleFileName(inst, path, sizeof(path)))
        path[0] = 0;
    length = wsprintf(line, "PROGMAN ENHANCED %u.%u\r\nFROM %s\r\n", LOBYTE(LOWORD(version)), HIBYTE(LOWORD(version)),
                      (LPSTR)path);
    file = _lcreat("C:\\RDCU\\G7PROG.TXT", 0);
    if (file == HFILE_ERROR)
        return 1;
    _lwrite(file, line, length);
    _lclose(file);
    return 0;
}
