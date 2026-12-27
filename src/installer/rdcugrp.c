/* rdcugrp.c - RDCUGRP.EXE: the installer's part that runs in Windows 3.0 and 3.1 (design
   record 0009, section 4.11; roadmap task 6.5). RDCUINS.EXE runs in DOS and cannot talk to
   Program Manager, so it writes the group's items into WIN.INI and starts RDCUGRP once
   through the run= line:
       [RdcUsbGroup]
       RdcUsbGroupItems=Read Me|NOTEPAD.EXE C:\RDCUSB\MANUALS\INDEX.TXT;Uninstall|C:\RDCUSB\...
   RDCUGRP waits until Program Manager is ready, deletes the group of its name, if there is
   one, sends [CreateGroup()], [ShowGroup()] and an [AddItem()] for each item over DDE, each
   answer checked, and on Windows 3.1 and later asks Program Manager for the group and its
   items. Only then does it remove the request and itself from WIN.INI. Else both stay for
   the next start of Windows: after GRPMAXSTARTS starts (RdcUsbGroupStarts counts them,
   before the work, so that a crash counts too) it gives up, with a line in RDCUINS.LOG.
   The group is made again whole each time, so that a further start or installing again
   makes no second group and no second item.
   "RDCUGRP /U C:\RDCUSB\RDCUUNI.EXE" is the group's uninstall item: the uninstaller is a
   DOS program, so Windows closes and runs it (ExitWindowsExec, Windows 3.1); it restarts
   the computer when it is done. Windows 3.0 has no ExitWindowsExec: Windows closes, and
   the user runs the uninstaller at the prompt.

   Adapted from WINUSB 1.2's src/win/wingrp.c (WINGRP.EXE), at
   https://github.com/ages2001/WINUSB, commit 931b07fed072d1234be0c9c70c0760d43a746722,
   which carries no notice of its own; held to it by scripts/arrival/dos-ranges.json.
   WINUSB's other packages, its icons and its Windows 95 shortcuts are left out. */
#include <windows.h>
#include <dde.h>
#include <string.h>
#include "rdcuedit.h"
#include "rdcuver.h"

/* this program has no window: its boxes carry Setup's title */
#define TITLE "RDC USB Setup " RDCU_PKG_VERSION
#define GRPMAXSTARTS 3          /* the starts of Windows that try to make the group */
#define GRPTRIESTEXT "3"
#define PMWAIT  60000UL         /* for Program Manager to answer, and to be free */
#define CMDWAIT 20000UL         /* for the answer to one command or question */
#define SETTLE  3000UL          /* for Program Manager to finish its own start */

static HWND hserver;
static int acked;               /* the pending command's answer: 0 none yet, 1 accepted, 2 refused,
                                   3 Program Manager busy */
static int ended;               /* Program Manager ended the conversation */
static int closing;             /* this program's WM_DDE_TERMINATE is posted */
static HANDLE pending;          /* the pending command's memory */
static char val[1024], cmd[2048], reply[4096];
static ATOM asked;              /* the item of the pending question, 0 none */
static int got;                 /* its answer: 0 none yet, 1 in reply[], 2 refused */

/* this program's WM_DDE_TERMINATE, once: one that found no room in the queue is not counted
   as posted, and disconnect() posts it again */
static void terminate(HWND hw)
{
    if (!closing)
        closing = PostMessage(hserver, WM_DDE_TERMINATE, (WORD)hw, 0L);
}

/* Windows 3.0 calls this across tasks for Program Manager's DDE replies.
   Export the callback so its entry loads the helper's data segment. */
LRESULT CALLBACK __export GrpWndProc(HWND hw, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_DDE_ACK:
        if (!hserver) {
            /* answer to WM_DDE_INITIATE: lp = application atom, topic atom */
            hserver = (HWND)wp;
            GlobalDeleteAtom(LOWORD(lp));
            GlobalDeleteAtom(HIWORD(lp));
        } else if ((HWND)wp == hserver && asked && (ATOM)HIWORD(lp) == asked) {
            /* WM_DDE_REQUEST refused: high word the item's atom, which is the asker's */
            got = 2;
            asked = 0;
            GlobalDeleteAtom(HIWORD(lp));
        } else if ((HWND)wp == hserver && pending && (HANDLE)HIWORD(lp) == pending) {
            /* answer to WM_DDE_EXECUTE: low word the status (fAck 8000h), high word the
               command memory, which stays pending after a time-out, for a late answer */
            acked = (LOWORD(lp) & 0x8000) ? 1 : (LOWORD(lp) & 0x4000) ? 3 : 2;
            pending = 0;
            GlobalFree((HANDLE)HIWORD(lp));
        }
        return 0;
    case WM_DDE_DATA:
        /* answer to WM_DDE_REQUEST: low word the data, high word the item's atom */
        if ((HWND)wp == hserver && LOWORD(lp)) {
            HANDLE h = (HANDLE)LOWORD(lp);
            DWORD size = GlobalSize(h);
            DDEDATA FAR *d = size > 4 ? (DDEDATA FAR *)GlobalLock(h) : NULL;
            if (d) {
                int release = d->fRelease, ackreq = d->fAckReq;
                if (asked && (ATOM)HIWORD(lp) == asked && d->cfFormat == CF_TEXT) {
                    LPSTR from = (LPSTR)d->Value;
                    int n = 0;
                    while (n < (int)sizeof(reply) - 1 && (DWORD)n + 4 < size && from[n]) {
                        reply[n] = from[n];
                        n++;
                    }
                    /* text that does not end where it should is no answer */
                    got = (DWORD)n + 4 < size && !from[n] ? 1 : 2;
                    reply[n] = 0;
                    asked = 0;
                }
                GlobalUnlock(h);
                /* the atom goes back with the answer asked for, else it is deleted here */
                if (!ackreq || !PostMessage(hserver, WM_DDE_ACK, (WORD)hw, MAKELONG(0x8000, HIWORD(lp))))
                    GlobalDeleteAtom(HIWORD(lp));
                if (release)
                    GlobalFree(h);
            }
        }
        return 0;
    case WM_DDE_TERMINATE:
        /* Program Manager's end of the conversation: answered where it spoke first, and no
           command or question follows */
        if ((HWND)wp == hserver) {
            ended = 1;
            terminate(hw);
        }
        return 0;
    }
    return DefWindowProc(hw, msg, wp, lp);
}

static void pump(void)
{
    MSG m;
    while (PeekMessage(&m, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessage(&m);
    }
}

static void pause(DWORD ms)
{
    DWORD t;
    for (t = GetTickCount(); GetTickCount() - t < ms;)
        pump();
}

static int execute(HWND hw, const char *c)
{
    HANDLE h = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, lstrlen(c) + 1);
    LPSTR p;
    DWORD t;
    if (!h || ended) {
        if (h)
            GlobalFree(h);
        return -1;
    }
    p = GlobalLock(h);
    if (!p) {
        GlobalFree(h);
        return -1;
    }
    lstrcpy(p, c);
    GlobalUnlock(h);
    acked = 0;
    pending = h;
    if (!PostMessage(hserver, WM_DDE_EXECUTE, (WORD)hw, MAKELONG(0, h))) {
        pending = 0;
        GlobalFree(h);
        return -1;
    }
    for (t = GetTickCount(); !acked && !ended && GetTickCount() - t < CMDWAIT;)
        pump();
    return acked == 1 ? 0 : acked == 2 ? 1 : -1;
}

/* "[CreateGroup(name)][ShowGroup(name,1)][AddItem(command,title)]..." from the request
   "title|command;..." */
static const char *field(const char *p, char *out, int max, char end)
{
    int n = 0;
    while (*p && *p != end && *p != ';' && n < max - 1)
        out[n++] = *p++;
    out[n] = 0;
    while (*p && *p != end && *p != ';')
        p++;
    if (*p == end)
        p++;
    return p;
}

/* Program Manager asked for an item (Windows 3.1 and later: a group's name gives its
   lines): 1 with the text in reply[], 0 refused or not answered */
static int request(HWND hw, const char *item)
{
    ATOM a;
    DWORD t;
    if (ended || !(a = GlobalAddAtom(item)))
        return 0;
    got = 0;
    asked = a;
    if (!PostMessage(hserver, WM_DDE_REQUEST, (WORD)hw, MAKELONG(CF_TEXT, a))) {
        asked = 0;
        GlobalDeleteAtom(a);
        return 0;
    }
    /* after a time-out the atom stays asked, so that a late refusal is known for one */
    for (t = GetTickCount(); !got && !ended && GetTickCount() - t < CMDWAIT;)
        pump();
    return got == 1;
}

/* 1 where the line's first field is name, in quotes or not */
static int first_is(const char *s, const char *name)
{
    int n = lstrlen(name), quoted = *s == '"';
    if (quoted)
        s++;
    return !strncmp(s, name, n) && (quoted ? s[n] == '"' && s[n + 1] == ',' : s[n] == ',');
}

/* 1 where a line after the first of a group's text, "name",path,count,show, is the item of
   this title: "title",... */
static int listed(const char *title)
{
    const char *p = reply;
    while ((p = strchr(p, '\n')) != NULL)
        if (first_is(++p, title))
            return 1;
    return 0;
}

/* the next item of the request: 0 at its end, -1 one passed over, else 1 */
static int item(const char **p, char *title, char *path)
{
    if (!**p)
        return 0;
    *p = field(*p, title, 64, '|');
    *p = field(*p, path, 128, ';');
    return !path[0] || lstrlen(path) + lstrlen(title) + 24 >= (int)sizeof(cmd) ? -1 : 1;
}

/* the group deleted first, then made again with every item: Windows 3.0's Program Manager
   has no [DeleteItem()], and [DeleteGroup()] is refused harmlessly when there is no group
   yet. 0 where every command was accepted and, from Windows 3.1, Program Manager lists the
   group with every item (3.0's answers no question); else -1 at the first that fails */
static int group(HWND hw, const char *name, const char *items)
{
    const char *p = items;
    char path[128], title[64];
    int r;
    wsprintf(cmd, "[DeleteGroup(%s)]", (LPSTR)name);
    if (execute(hw, cmd) < 0)
        return -1;
    wsprintf(cmd, "[CreateGroup(%s)][ShowGroup(%s,1)]", (LPSTR)name, (LPSTR)name);
    if (execute(hw, cmd))
        return -1;
    while ((r = item(&p, title, path)) != 0) {
        if (r < 0)
            continue;
        lstrcpy(cmd, "[AddItem(");
        lstrcat(cmd, path);
        lstrcat(cmd, ",");
        lstrcat(cmd, title);
        lstrcat(cmd, ")]");
        if (execute(hw, cmd))
            return -1;
    }
    if (HIBYTE(LOWORD(GetVersion())) < 10)
        return 0;
    if (!request(hw, name) || !first_is(reply, name))
        return -1;
    for (p = items; (r = item(&p, title, path)) != 0;)
        if (r > 0 && !listed(title))
            return -1;
    return 0;
}

/* Program Manager's window where it is there and not held by a box of its own */
static HWND manager(void)
{
    HWND hpm = FindWindow("Progman", NULL);
    return hpm && IsWindowEnabled(hpm) ? hpm : NULL;
}

/* the conversation with Program Manager, asked of its window alone, once it has had time to
   finish its own start: 1, or 0 where it did not come up in time */
static int connect(HWND hw)
{
    HWND hpm;
    ATOM app, topic;
    DWORD t0;
    for (t0 = GetTickCount(); !hserver && GetTickCount() - t0 < PMWAIT;) {
        if (manager()) {
            pause(SETTLE);
            if ((hpm = manager()) != NULL) {
                app = GlobalAddAtom("PROGMAN");
                topic = GlobalAddAtom("PROGMAN");
                SendMessage(hpm, WM_DDE_INITIATE, (WORD)hw, MAKELONG(app, topic));
                GlobalDeleteAtom(app);
                GlobalDeleteAtom(topic);
            }
        }
        if (!hserver)
            pause(500);
    }
    return hserver != NULL;
}

/* the conversation ended, Program Manager's own end of it waited for; a command's memory
   that it never answered for is then this program's to free */
static void disconnect(HWND hw)
{
    DWORD t;
    terminate(hw);
    for (t = GetTickCount(); !(ended && closing) && GetTickCount() - t < 5000;) {
        pump();
        terminate(hw);
    }
    if (ended && pending) {
        GlobalFree(pending);
        pending = 0;
    }
}

/* a line added to RDCUINS.LOG beside this program, where Setup made it */
static void account(HINSTANCE hi, const char *what)
{
    char p[160];
    int n = GetModuleFileName(hi, p, sizeof(p) - 13);
    HFILE f;
    while (n > 0 && p[n - 1] != '\\')
        n--;
    lstrcpy(p + n, STLOG);
    f = _lopen(p, OF_WRITE);
    if (f == HFILE_ERROR)
        return;
    _llseek(f, 0L, 2);
    _lwrite(f, what, lstrlen(what));
    _lwrite(f, "\r\n", 2);
    _lclose(f);
}

/* removes RDCUGRP.EXE from the run= line of WIN.INI, every other entry kept as it is
   (WINUSB's upper-cased them and cut each at 127 characters); a line longer than the buffer,
   which may have been read in part, is not written back */
static void unrun(void)
{
    static char line[1024], out[1024];
    char tok[16];
    char *p = line, *s;
    int n, k;
    if (GetProfileString("windows", "run", "", line, sizeof(line)) >= (int)sizeof(line) - 1)
        return;
    out[0] = 0;
    for (;;) {
        while (*p == ' ' || *p == ',' || *p == '\t')
            p++;
        if (!*p)
            break;
        s = p;
        while (*p && *p != ' ' && *p != ',' && *p != '\t')
            p++;
        n = (int)(p - s);
        /* the entry's file name, after its last \ or : */
        for (k = n; k > 0 && s[k - 1] != '\\' && s[k - 1] != ':'; k--)
            ;
        if (n - k < (int)sizeof(tok)) {
            memcpy(tok, s + k, n - k);
            tok[n - k] = 0;
            AnsiUpper(tok);
            if (!lstrcmp(tok, GRPEXE) || !lstrcmp(tok, GRPBASE))
                continue;
        }
        if (out[0])
            lstrcat(out, " ");
        k = lstrlen(out);
        memcpy(out + k, s, n);
        out[k + n] = 0;
    }
    WriteProfileString("windows", "run", out);
}

typedef BOOL (FAR PASCAL *EWEPROC)(LPCSTR, LPCSTR);

/* /U the uninstaller */
static void uninstall(LPSTR cl)
{
    char exe[128], msg[400];
    EWEPROC ewe;
    int n;
    while (*cl == ' ')
        cl++;
    for (n = 0; *cl && n < (int)sizeof(exe) - 1; n++)
        exe[n] = *cl++;
    exe[n] = 0;
    if (!exe[0])
        return;
    wsprintf(msg, "Remove the USB driver from this computer?\n\n"
             "Windows closes and the uninstaller %s runs in DOS. When it is done, it restarts "
             "the computer.\n\nSave your work in the other programs first.", (LPSTR)exe);
    if (MessageBox(NULL, msg, TITLE, MB_OKCANCEL | MB_ICONQUESTION) != IDOK)
        return;
    /* ExitWindowsExec: Windows 3.1 and later */
    ewe = (EWEPROC)GetProcAddress(GetModuleHandle("USER"), "ExitWindowsExec");
    if (ewe) {
        ewe(exe, "/REBOOT");
        MessageBox(NULL, "A program did not let Windows close.", TITLE, MB_OK | MB_ICONSTOP);
        return;
    }
    wsprintf(msg, "Windows now closes. Then run %s at the DOS prompt.", (LPSTR)exe);
    if (MessageBox(NULL, msg, TITLE, MB_OKCANCEL | MB_ICONINFORMATION) == IDOK)
        ExitWindows(0, 0);
}

int PASCAL WinMain(HANDLE hi, HANDLE hp, LPSTR cl, int show)
{
    WNDCLASS wc;
    HWND hw, hpm;
    int starts, made = 0;
    (void)show;
    if ((cl[0] == '/' || cl[0] == '-') && (cl[1] == 'U' || cl[1] == 'u') && cl[2] == ' ') {
        uninstall(cl + 3);
        return 0;
    }
    if (!hp) {
        memset(&wc, 0, sizeof(wc));
        wc.lpfnWndProc = GrpWndProc;
        wc.hInstance = hi;
        wc.lpszClassName = "RdcUsbGrp";
        if (!RegisterClass(&wc))
            return 0;
    }
    hw = CreateWindow("RdcUsbGrp", "RdcUsbGrp", WS_OVERLAPPED, 0, 0, 0, 0, NULL, NULL, hi, NULL);
    if (!hw)
        return 0;
    GetProfileString(GRPSEC, GRPKEY, "", val, sizeof(val));
    if (val[0]) {
        starts = GetProfileInt(GRPSEC, GRPSTARTS, 0);
        if (starts < GRPMAXSTARTS) {
            /* counted and written out before the work: a start that cannot be counted
               does none, and no crash is met more than GRPMAXSTARTS times */
            wsprintf(cmd, "%d", starts + 1);
            if (WriteProfileString(GRPSEC, GRPSTARTS, cmd)) {
                starts++;
                WriteProfileString(NULL, NULL, NULL);
                made = connect(hw) && !group(hw, GRPNAME, val);
                if (hserver)
                    disconnect(hw);
            }
        }
        /* Windows 3.0 starts the shell minimized when run= has entries */
        if ((hpm = FindWindow("Progman", NULL)) != NULL && IsIconic(hpm))
            ShowWindow(hpm, SW_RESTORE);
        if (!made && starts >= GRPMAXSTARTS)
            account(hi, "RDCUGRP " RDCU_PKG_VERSION ": The program group " GRPNAME
                        " was not made in " GRPTRIESTEXT " starts of Windows. Run Setup again "
                        "to make it.");
        if (made || starts >= GRPMAXSTARTS) {
            WriteProfileString(GRPSEC, NULL, NULL);
            unrun();
            WriteProfileString(NULL, NULL, NULL);
        }
    } else {
        unrun();
    }
    DestroyWindow(hw);
    return 0;
}
