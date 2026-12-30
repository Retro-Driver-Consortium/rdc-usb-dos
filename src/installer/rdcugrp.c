/* rdcugrp.c - RDCUGRP.EXE: the installer's part that runs in Windows 3.0 and 3.1 (design
   record 0009, section 4.11; roadmap task 6.5). RDCUINS.EXE runs in DOS and cannot talk to
   Program Manager, so it writes the group's items into WIN.INI and starts RDCUGRP once
   through the run= line:
       [RdcUsbGroup]
       RdcUsbGroupItems=Read Me|NOTEPAD.EXE C:\RDCUSB\MANUALS\INDEX.TXT;Uninstall|C:\RDCUSB\...
   RDCUGRP waits until Program Manager is ready, sends [CreateGroup()] (which opens a group
   of the name that is there), [ShowGroup()] and for each item over DDE an [AddItem()], after
   [ReplaceItem()] from Windows 3.1 where the group holds Setup's item of that title already,
   each answer checked, and on Windows 3.1 and later asks Program Manager for the group and
   its items. No group is deleted. Only then does it remove the request and itself from WIN.INI. Else both stay for
   the next start of Windows: after GRPMAXSTARTS starts (RdcUsbGroupStarts counts them,
   before the work, so that a crash counts too) it gives up, with a line in RDCUINS.LOG.
   From Windows 3.1 a further start or installing again makes no second group and no second
   item; Windows 3.0, which answers no question, can be given an item twice.
   "RDCUGRP /U C:\RDCUSB\RDCUUNI.EXE" is the group's uninstall item, and
   "RDCUGRP /R <uninstaller> <switches>" is what SETUP.EXE runs for its Remove on Windows
   3.1. Both ask the programs first whether Windows may close; where the group holds an item
   that is not Setup's, Setup's own are then deleted from it one by one, and the group only
   where Program Manager lists no item; and where Windows does not close all the same, the
   items are made again.
   The uninstaller is a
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
#define GRPF_WITH_REPLY
#define GRPF_WITH_HAS           /* Windows 3.0 alone: its Program Manager answers no question */
#define GRPF_NO_KIND            /* nothing here is deleted by a group file's content */
#include "rdcugrpf.h"
#include "rdcuver.h"

/* this program has no window: its boxes carry Setup's title */
#define TITLE "RDC USB Setup " RDCU_PKG_VERSION
#define GRPMAXSTARTS 3          /* the starts of Windows that try to make the group */
#define GRPTRIESTEXT "3"
#define PMWAIT  60000UL         /* for Program Manager to answer, and to be free */
#define CMDWAIT 20000UL         /* for the answer to one command or question */
#define SETTLE  3000UL          /* for Program Manager to finish its own start */

static HINSTANCE own_instance;
static HWND hserver;
static int acked;               /* the pending command's answer: 0 none yet, 1 accepted, 2 refused,
                                   3 Program Manager busy */
static int ended;               /* Program Manager ended the conversation */
static int closing;             /* this program's WM_DDE_TERMINATE is posted */
static HANDLE pending;          /* the pending command's memory */
/* a group's text: Program Manager keeps up to 50 items in one, of a name and a path each */
static char val[1024], cmd[2048], reply[16384];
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
    int i, n = lstrlen(name), quoted = *s == '"';
    if (quoted)
        s++;
    /* case counts not: Program Manager answers with the name as the group's maker typed it */
    for (i = 0; i < n && grpf_up(s[i]) == grpf_up(name[i]); i++)
        ;
    return i == n && (quoted ? s[n] == '"' && s[n + 1] == ',' : s[n] == ',');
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

/* the folder of the installation this program belongs to, with its slash */
static unsigned own_folder(char folder[128])
{
    int n = GetModuleFileName(own_instance, folder, 127);

    while (n > 0 && folder[n - 1] != '\\')
        n--;
    folder[n] = 0;
    return n;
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

static int file_read(void *ctx, unsigned at, void *b, unsigned n)
{
    HFILE f = *(HFILE *)ctx;

    return _llseek(f, (long)at, 0) != (long)at || _lread(f, b, n) != n ? -1 : 0;
}

/* Windows 3.0: 1 where a group of the name holds an item of this command already, 0 where the
   item is to be added, -1 where the group is there and its file cannot be read. The group
   files are read for this alone */
static int there(const char *name, const char *command)
{
    static char path[160];
    static const char file[] = "RDCUSB.GRP";
    char key[16];
    HFILE f;
    int i, n, r, unread = 0;

    /* file: what Program Manager makes for the name, its letters without the blank */
    for (i = 1; i < 100; i++) {
        wsprintf(key, "Group%d", i);
        GetPrivateProfileString("Groups", key, "", path, sizeof(path), "PROGMAN.INI");
        if (!path[0])
            continue;
        f = _lopen(path, OF_READ);
        r = f == HFILE_ERROR ? GRPF_UNREAD : grpf_has(file_read, &f, name, command);
        if (f != HFILE_ERROR)
            _lclose(f);
        if (r == GRPF_HAS)
            return 1;
        n = lstrlen(path) - lstrlen(file);
        if (r == GRPF_BROKEN || (r == GRPF_UNREAD && n >= 0 && !lstrcmpi(path + n, file)))
            unread = 1;
    }
    return unread ? -1 : 0;
}

/* the group is made where there is none, else opened, and each item of the request put into it:
   no group is deleted. From Windows 3.1 an item of Setup's of the same title is replaced in its
   place ([ReplaceItem()]); one of the title that is not Setup's is left beside the new one.
   Windows 3.0 has no [ReplaceItem()] and answers no question: an item whose command a group
   of the name holds already is not added again, and where that group cannot be read nothing is
   added. 0 where
   every command was accepted and, from 3.1, Program Manager lists the group with every item; else
   -1 at the first that fails */
static int group(HWND hw, const char *name, const char *items)
{
    const char *p = items;
    char path[128], title[64], folder[128];
    unsigned k;
    int r, asks = HIBYTE(LOWORD(GetVersion())) >= 10;

    if (!asks && there(name, "") < 0) {
        account(own_instance, "RDCUGRP " RDCU_PKG_VERSION ": The program group " GRPNAME
                              " cannot be read. No item was added to it.");
        return -1;              /* the request stays for the next start */
    }
    wsprintf(cmd, "[CreateGroup(%s)][ShowGroup(%s,1)]", (LPSTR)name, (LPSTR)name);
    if (execute(hw, cmd))
        return -1;
    /* an answer too long to take says nothing of what the group holds: adding blind would
       double items, so it is read from its file, as on Windows 3.0 */
    if (asks && !request(hw, name)) {
        asks = 0;
        if (there(name, "") < 0) {
            account(own_instance, "RDCUGRP " RDCU_PKG_VERSION ": The program group " GRPNAME
                                  " cannot be read. No item was added to it.");
            return -1;
        }
    }
    while ((r = item(&p, title, path)) != 0) {
        if (r < 0 || (!asks && there(name, path) == 1))
            continue;
        /* a later answer not taken: adding blind would double an item. The request stays */
        if (asks && !request(hw, name))
            return -1;
        if (asks) {
            if (!grpf_reply_folder(reply, folder, &k))
                k = own_folder(folder);
            if (grpf_reply_title(reply, title, folder, k) == 1) {
                wsprintf(cmd, "[ReplaceItem(%s)]", (LPSTR)title);
                if (execute(hw, cmd) < 0)
                    return -1;
            }
        }
        lstrcpy(cmd, "[AddItem(");
        lstrcat(cmd, path);
        lstrcat(cmd, ",");
        lstrcat(cmd, title);
        lstrcat(cmd, ")]");
        if (execute(hw, cmd))
            return -1;
    }
    if (!asks)
        return 0;
    if (!request(hw, name) || !first_is(reply, name))
        return -1;
    for (p = items; (r = item(&p, title, path)) != 0;)
        if (r > 0 && !listed(title))
            return -1;
    return 0;
}

/* the items taken out, as a request of the engine's: "title|command;" each, so that they can
   be made again where Windows did not close */
static char kept[768];

static void keep(const char *title)
{
    char name[128], command[160];
    const char *p = reply;

    while ((p = grpf_line(p, name, command)) != NULL)
        if (grpf_same(name, title)) {
            if (lstrlen(kept) + lstrlen(title) + lstrlen(command) + 3 < (int)sizeof(kept))
                wsprintf(kept + lstrlen(kept), "%s|%s;", (LPSTR)title, (LPSTR)command);
            return;
        }
}

/* every program asked, as ExitWindows asks it, whether Windows may close: 1, or 0 where one
   says no. Each that said yes is then told that the session goes on */
static int may_close(HWND own)
{
    static HWND top[128];
    int i, n = 0, ok = 1;
    HWND w;

    for (w = GetWindow(GetDesktopWindow(), GW_CHILD); w && n < 128; w = GetWindow(w, GW_HWNDNEXT))
        if (w != own)
            top[n++] = w;
    for (i = 0; i < n && ok; i++)
        if (IsWindow(top[i]) && !SendMessage(top[i], WM_QUERYENDSESSION, 0, 0L))
            ok = 0;
    for (n = ok ? i : i - 1, i = 0; i < n; i++)
        if (IsWindow(top[i]))
            SendMessage(top[i], WM_ENDSESSION, 0, 0L);
    return ok;
}

/* the installation's folder as the uninstaller's path gives it: a removal SETUP.EXE started
   runs the download's RDCUGRP, whose own folder is not the installation's */
static char uni_folder[128];

static unsigned removed_folder(char folder[128])
{
    int n = lstrlen(uni_folder);

    if (!n)
        return own_folder(folder);
    lstrcpy(folder, uni_folder);
    return n;
}

/* before a removal: where the group holds an item that is not Setup's, Setup's own are taken
   out of it one by one, and the group itself only where Program Manager then lists no item. A
   group of Setup's items alone is left to the uninstaller, which takes it whole. Windows 3.0
   can neither say what a group holds nor delete an item: nothing is done there */
static void take_out(HWND hw, const char *name)
{
    static const char *const titles[] = { "Read Me", GRP_TREE, GRP_MIXER, "Camera", "Uninstall" };
    char folder[128];
    unsigned k;
    int i, open = 0;

    if (HIBYTE(LOWORD(GetVersion())) < 10 || !request(hw, name) || !first_is(reply, name))
        return;
    if (!grpf_reply_folder(reply, folder, &k))
        k = removed_folder(folder);
    if (!grpf_reply_foreign(reply, folder, k))
        return;
    for (i = 0; i < sizeof(titles) / sizeof(titles[0]); i++) {
        if (grpf_reply_title(reply, titles[i], folder, k) != 1)
            continue;
        keep(titles[i]);
        if (!open) {
            wsprintf(cmd, "[CreateGroup(%s)]", (LPSTR)name);
            if (execute(hw, cmd))
                return;
            open = 1;
        }
        wsprintf(cmd, "[DeleteItem(%s)]", (LPSTR)titles[i]);
        if (execute(hw, cmd) || !request(hw, name))
            return;
    }
    if (request(hw, name) && first_is(reply, name) && !grpf_reply_items(reply)) {
        wsprintf(cmd, "[DeleteGroup(%s)]", (LPSTR)name);
        execute(hw, cmd);
    }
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
    /* a later conversation starts clean */
    hserver = NULL;
    ended = closing = acked = got = 0;
    asked = 0;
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

static void remove_items(HWND hw)
{
    if (connect(hw))
        take_out(hw, GRPNAME);
    if (hserver)
        disconnect(hw);
}

#define STAYED "A program did not let Windows close. Nothing was removed. Close the other " \
               "programs and try again."

/* Windows 3.1 and later: asked first, Setup's items out of a group that holds another, then
   Windows closed to the uninstaller. Where it does not close, the items are made again */
static void close_to(HWND hw, EWEPROC ewe, const char *exe, const char *args)
{
    int back, n;

    for (n = lstrlen(exe); n > 0 && exe[n - 1] != '\\'; n--)
        ;
    if (n < (int)sizeof(uni_folder)) {
        memcpy(uni_folder, exe, n);
        uni_folder[n] = 0;
    }
    if (!may_close(hw)) {
        MessageBox(NULL, STAYED, TITLE, MB_OK | MB_ICONSTOP);
        return;
    }
    remove_items(hw);
    ewe(exe, args);
    back = !kept[0];
    if (!back && connect(hw))
        back = !group(hw, GRPNAME, kept);
    if (hserver)
        disconnect(hw);
    MessageBox(NULL, back ? STAYED : "A program did not let Windows close. The driver is not "
               "removed, but items of the program group " GRPNAME " are gone. Run Setup again "
               "to remove the driver.", TITLE, MB_OK | MB_ICONSTOP);
}

/* /U the uninstaller */
static void uninstall(HWND hw, LPSTR cl)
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
        close_to(hw, ewe, exe, "/REBOOT");
        return;
    }
    wsprintf(msg, "Windows now closes. Then run %s at the DOS prompt.", (LPSTR)exe);
    if (MessageBox(NULL, msg, TITLE, MB_OKCANCEL | MB_ICONINFORMATION) == IDOK)
        ExitWindows(0, 0);
}

static void removal(HWND hw, LPSTR cl)
{
    char exe[128];
    EWEPROC ewe = (EWEPROC)GetProcAddress(GetModuleHandle("USER"), "ExitWindowsExec");
    int n;

    while (*cl == ' ')
        cl++;
    for (n = 0; *cl && *cl != ' ' && n < (int)sizeof(exe) - 1; n++)
        exe[n] = *cl++;
    exe[n] = 0;
    while (*cl == ' ')
        cl++;
    if (exe[0] && ewe)
        close_to(hw, ewe, exe, cl);
}

int PASCAL WinMain(HANDLE hi, HANDLE hp, LPSTR cl, int show)
{
    WNDCLASS wc;
    HWND hw, hpm;
    int starts, made = 0;
    (void)show;
    own_instance = hi;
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
    if ((cl[0] == '/' || cl[0] == '-') && (cl[1] == 'U' || cl[1] == 'u') && cl[2] == ' ') {
        uninstall(hw, cl + 3);
        DestroyWindow(hw);
        return 0;
    }
    /* /R: a removal of SETUP.EXE's; with the uninstaller and its switches, one that SETUP.EXE
       has had confirmed and that closes Windows from here; alone, the items out and no more */
    if ((cl[0] == '/' || cl[0] == '-') && (cl[1] == 'R' || cl[1] == 'r')) {
        if (cl[2] == ' ')
            removal(hw, cl + 3);
        else
            remove_items(hw);
        DestroyWindow(hw);
        return 0;
    }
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
