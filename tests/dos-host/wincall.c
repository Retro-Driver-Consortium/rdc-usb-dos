/* WINCALL.EXE, for the reading probe-app of tests/dos-host/enhprobe.py: a Windows program in one
   DOS call. WINCALL t s reads the first 16384 bytes of D:\SRC.BIN, marked t and held s seconds
   (hex digits) by the probe images (src/vxd/rdcuvprb.h). It writes "LEG INTO t" to port E9h
   before the call and "LEG BACK t" right after it, then the bytes to C:\RDCU\READt.BIN behind
   the count, and to D:\WROTEt.BIN, and "LEG AFTER t".
   WINCALL L s, for input-callback of enhancedrun.py, reads C:\RDCU\LOCAL.BIN again and again
   for four times s seconds, so that the System VM is inside DOS and the BIOS most of that time.
   "LEG BUTTON 1" and "LEG BUTTON 0" tell of the left mouse button as Windows has it.
   It writes "LEG READS" at its start and "LEG AFTER L" when each time gave the whole file, whose
   bytes enhancedrun.py made to say where they belong, else "LEG FAILED".
   WINCALL t 0 4 reads the 16384 bytes before them first, which a slowed stick is long about, and has the marked read
   given up after a second: with DOS's error message off it fails, "LEG GIVEN UP t" is written after "LEG BACK t", and nothing else is made.
   Each of these first tells the mode Windows runs in, "LEG MODE t ENHANCED", "STANDARD" or "REAL".
   WINCALL alone writes "LEG QUIT" and ends Windows.
   WINCALL W copies the 131072 bytes of C:\RDCU\OWEDW.BIN to D:\OWEDW.BIN and then does the same, so
   that a write cache still owes them.
   WINCALL B writes "LEG RIGHT 1" or "LEG RIGHT 0", the right mouse button as Windows has it, at each
   change and twice a second, until Windows ends. A press between two looks is told too, and "LEG RIGHT AGAIN"
   for one that finds the button down already: it was let go for a moment in between.
   Built as pageprog.c is. */
#include <windows.h>
#include <conio.h>

#define BYTES 16384

static char data[BYTES];

static void say(const char *mark)
{
    while (*mark)
        outp(0xE9, *mark++);
}

static BYTE digit(char c)
{
    return (BYTE)(c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10);
}

#define BLOCKS 64                       /* of BYTES, in LOCAL.BIN */

static int read_on(DWORD ms)
{
    DWORD began = GetTickCount();
    HFILE file;
    unsigned block, i;
    int down = 0;

    say("LEG READS\r\n");
    do {
        file = _lopen("C:\\RDCU\\LOCAL.BIN", READ);
        if (file == HFILE_ERROR)
            return 0;
        for (block = 0; block < BLOCKS; block++) {
            if (_lread(file, data, BYTES) != BYTES)
                return 0;
            if ((GetAsyncKeyState(VK_LBUTTON) < 0) != down) {
                down = !down;
                say(down ? "LEG BUTTON 1\r\n" : "LEG BUTTON 0\r\n");
            }
            for (i = 0; i < BYTES; ++i)
                if ((BYTE)data[i] != (BYTE)(i ^ i >> 8 ^ block * 37))
                    return 0;
        }
        _lclose(file);
    } while (GetTickCount() - began < ms);
    return 1;
}

static void watch(HWND window)
{
    int down = -1, now, since = 0;
    WORD key;
    MSG message;

    SetTimer(window, 1, 55, NULL);
    while (GetMessage(&message, NULL, 0, 0)) {
        if (message.message != WM_TIMER) {
            DispatchMessage(&message);
            continue;
        }
        key = (WORD)GetAsyncKeyState(VK_RBUTTON);
        if ((key & 1) && !(key & 0x8000) && down != 1)
            say("LEG RIGHT 1\r\n");
        if ((key & 1) && (key & 0x8000) && down == 1)
            say("LEG RIGHT AGAIN\r\n");
        now = (key & 0x8000) != 0;
        if (now != down || ++since >= 9) {
            down = now;
            since = 0;
            say(down ? "LEG RIGHT 1\r\n" : "LEG RIGHT 0\r\n");
        }
    }
}

int PASCAL WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show)
{
    /* The value of this entry is Windows' selector of the BIOS data area. */
    BYTE far *bios = (BYTE far *)MAKELP(LOWORD(GetProcAddress(GetModuleHandle("KERNEL"), "__0040H")), 0);
    char name[] = "C:\\RDCU\\READx.BIN", wrote[] = "D:\\WROTEx.BIN", line[] = "LEG AFTER x\r\n";
    char into[] = "LEG INTO x\r\n", back[] = "LEG BACK x\r\n";
    char mode[] = "LEG MODE x ";
    char given[] = "LEG GIVEN UP x\r\n";
    WORD got[2] = { 0, BYTES };
    HWND window;
    HFILE file;

    (void)prev;
    /* A window, so that this is the program in front when Ctrl+Alt+Del is pressed. That of B is
       hidden: Alt+Tab goes between Program Manager and the DOS box. */
    window = CreateWindow("STATIC", "WINCALL", *cmd == 'B' ? WS_OVERLAPPEDWINDOW : WS_OVERLAPPEDWINDOW | WS_VISIBLE, 20, 20, 200, 100,
                 NULL, NULL, inst, NULL);
    (void)show;
    if (*cmd == 'W') {
        HFILE to = _lcreat("D:\\OWEDW.BIN", 0);
        int block, whole = to != HFILE_ERROR;

        file = _lopen("C:\\RDCU\\OWEDW.BIN", READ);
        whole = whole && file != HFILE_ERROR;
        for (block = 0; whole && block < 8; block++)
            whole = _lread(file, data, BYTES) == BYTES && _lwrite(to, data, BYTES) == BYTES;
        if (!whole || _lclose(to) == HFILE_ERROR) {
            say("LEG FAILED\r\n");
            return 1;
        }
    }
    if (!*cmd || *cmd == 'W') {
        say("LEG QUIT\r\n");
        ExitWindows(0, 0);
        return 0;
    }
    if (*cmd == 'L' && lstrlen(cmd) >= 3) {
        int whole = read_on(digit(cmd[2]) * 4000UL);

        say(whole ? "LEG AFTER L\r\n" : "LEG FAILED\r\n");
        return !whole;
    }
    if (*cmd == 'B') {
        watch(window);
        return 0;
    }
    file = _lopen("D:\\SRC.BIN", READ);
    if (file == HFILE_ERROR || lstrlen(cmd) < 3 || !SELECTOROF(bios)) {
        say("LEG FAILED\r\n");
        return 1;
    }
    if (lstrlen(cmd) >= 5 && cmd[4] == '4' && _lread(file, data, BYTES) != BYTES) {
        say("LEG FAILED\r\n");
        return 1;
    }
    bios[0xF2] = digit(cmd[2]);
    bios[0xF3] = lstrlen(cmd) >= 5 ? digit(cmd[4]) : 0;
    if (bios[0xF3])
        SetErrorMode(SEM_FAILCRITICALERRORS);
    bios[0xF1] = digit(cmd[0]);
    into[9] = back[9] = mode[9] = cmd[0];
    say(mode);
    say(GetWinFlags() & WF_ENHANCED ? "ENHANCED\r\n" : GetWinFlags() & WF_STANDARD ? "STANDARD\r\n" : "REAL\r\n");
    say(into);
    got[0] = _lread(file, data, BYTES);
    say(back);
    _lclose(file);
    if (bios[0xF3] & 4) {
        given[13] = cmd[0];
        say(got[0] == (WORD)HFILE_ERROR ? given : "LEG FAILED\r\n");
        return 0;
    }
    name[12] = wrote[8] = line[10] = cmd[0];
    file = _lcreat(name, 0);
    _lwrite(file, (LPCSTR)got, sizeof(got));
    _lwrite(file, data, BYTES);
    _lclose(file);
    file = _lcreat(wrote, 0);           /* a Windows program's own write to USB */
    if (file == HFILE_ERROR || _lwrite(file, data, BYTES) != BYTES || _lclose(file) == HFILE_ERROR) {
        say("LEG FAILED\r\n");
        return 1;
    }
    say(line);
    return 0;
}
