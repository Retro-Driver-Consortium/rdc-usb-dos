/*
 * rdcuwset.c - SETUP.EXE, the Windows 3.0, 3.1 and 3.11 front end of the DOS Setup (design
 * record 0053). It reads what is installed and takes the user's choices. It changes no file of
 * the system: it writes the file of choices (rdcuchs.h), closes Windows and has RDCUINS.EXE or
 * RDCUUNI.EXE of DOS do the work. Windows 3.0 cannot run a DOS program after it has closed, and
 * Windows 95 and 98 hold the files: there the command to type is shown. On Me the driver is set up
 * from a start disk, with RDCUINS.EXE alone.
 *
 * The approach and w16_exit_exec, IsDBCSLeadByte and own_dir are from rdc-winhid's
 * src/dos/win/setup16.c and win16com.c, GPL-2.0-or-later; docs/legal-provenance.md names the
 * commit. All texts are DRAFT.
 */
#include <windows.h>
#include <dos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdcuedit.h"
#include "rdcuscan.h"
#include "rdcuchs.h"
#include "rdcupkg.h"
#include "rdcuver.h"
#include "rdcuwset.h"

#define TITLE "RDC USB Setup " RDCU_PKG_VERSION
#define INSTEXE "RDCUINS.EXE"
#define UNINEXE "RDCUUNI.EXE"
#define TEXTMAX 1200

enum { FAMILY_30, FAMILY_31, FAMILY_9X, FAMILY_ME };

static HINSTANCE inst;
static int family;
static char bootdrv;
static char kit[PMAX];              /* the download's DOS folder */
static char dir[PMAX];              /* the folder of the installation there is, or the default */
static char have[24];               /* its version, CHS_NONE or CHS_OLD */
static int damaged, newer, has_9x, wins_cut;
static struct winst wins[MAXWIN];   /* the ones the DOS Setup would set up */
static int nwins;
static STATE *st;                   /* what is recorded as installed */
static struct choices *want;       /* the choices, kept when the main window comes back */
static int chosen_before;
static int box_std, box_comm;       /* these two as left, whether or not a Windows takes them */
static int line_wapi;               /* a startup file loads RDCUWAPI.COM: an update keeps it */
static unsigned parts_now, parts_new;   /* the optional parts installed, and the ones ticked */
static char parts_dir[PMAX];        /* the folder whose settings the boxes were filled from */
static int parts_recorded, parts_dos;   /* what installed_parts was told of the installation */
static char text[TEXTMAX], line[200];
static char uni_args[PMAX + 32];    /* the uninstaller's arguments */

typedef BOOL (FAR PASCAL *EXITEXEC)(LPCSTR, LPCSTR);

/* The C library's start-up code calls this, and Windows 3.0 does not export it: a static import
   would keep the program from loading there */
BOOL WINAPI IsDBCSLeadByte(BYTE c)
{
    typedef BOOL (FAR PASCAL *LEADBYTE)(BYTE);
    HMODULE kernel = GetModuleHandle("KERNEL");
    LEADBYTE fn = kernel ? (LEADBYTE)GetProcAddress(kernel, "IsDBCSLeadByte") : NULL;
    return fn ? fn(c) : FALSE;
}

static EXITEXEC exit_exec(void)
{
    HMODULE user = GetModuleHandle("USER");
    return user ? (EXITEXEC)GetProcAddress(user, "ExitWindowsExec") : NULL;
}

static void tell(HWND w, const char *s)
{
    MessageBox(w, s, TITLE, MB_OK | MB_ICONINFORMATION | (w ? 0 : MB_TASKMODAL));
}

/* rdcuedit.c's report of a problem */
void warn(const char *msg, const char *arg)
{
    (void)msg;
    (void)arg;
}

/* rdcuedit.c prints only where memory runs out, on the way it reads here, and then ends the
   program: said in a window, since this program has no screen of text */
int printf(const char *fmt, ...)
{
    tell(NULL, fmt);
    return 0;
}

/* a name of this program's own making or of PATH: whole already, or not taken */
static int full(const char *in, char *out)
{
    if (!chs_path_ok(in))
        return -1;
    strcpy(out, in);
    AnsiUpper(out);
    return 0;
}

static unsigned dos_version(int *freedos)
{
    union REGS r;
    memset(&r, 0, sizeof(r));
    r.x.ax = 0x3000;
    intdos(&r, &r);
    *freedos = r.h.bh == 0xFD;
    return r.h.al;
}

/* ---------------------------------------------------------------- what is there */

static void found(const char *d)
{
    struct winst w;

    if (!scan_probe(d, &w))
        return;
    if (IS9X(&w))
        has_9x = 1;
    else if (w.ver >= WV_30 && win_put(wins, &nwins, &w) == WIN_FULL)
        wins_cut = 1;
}

static void installed(int freedos)
{
    static const unsigned long mine[4] = { RDCU_PKG_V1, RDCU_PKG_V2, RDCU_PKG_V3, RDCU_PKG_V4 };
    int r = scan_installed(bootdrv, freedos, dir, have, st);

    AnsiUpper(dir);
    damaged = r < 0;
    newer = !r && st_vcmp(st->ver, mine) > 0;
}

/* a text file names a file: 1 or 0 */
static int names(const char *folder, const char *file, const char *what)
{
    char p[PMAX];
    TEXT *t;
    int r;

    if (!path_join(p, folder, file))
        return 0;
    t = t_new();
    r = !t_load(t, p) && t_names(t, what);
    t_free(t);
    return r;
}

/* the optional parts the installation in folder has (record 0055), as RDCUINS counts them:
   none of a new one; else its settings file, every part where there is none to read, less the
   switches on the driver line. cfg, cfg2: startup files that may hold that line, or NULL */
static void installed_parts(const char *folder, int recorded, const char *cfg, const char *cfg2)
{
    static char __far tail[LMAX];
    const char *boot[2];
    char p[PMAX], name[PMAX];
    TEXT *t;
    int i, k, there, line_found = 0, ini;

    boot[0] = cfg;
    boot[1] = cfg2;
    tail[0] = 0;
    for (k = 0; k < 2 && !line_found; k++) {
        if (!boot[k])
            continue;
        sprintf(p, "%c:\\%s", bootdrv, boot[k]);
        t = t_new();
        if (!t_load(t, p)) {
            cfg_tail(t, tail);
            for (i = 0; i < t->n && !line_found; i++)
                line_found = driver_line(t->l[i], SYSFILE, name);
        }
        t_free(t);
    }
    there = recorded || line_found || (path_join(p, folder, DOSINI) && file_there(p)) ||
            (path_join(p, folder, SYSFILE) && file_there(p));
    parts_now = 0;
    if (there) {
        t = t_new();
        ini = path_join(p, folder, DOSINI) && file_there(p) && !ini_load(t, p);
        parts_now = parts_current(ini ? t : NULL, tail);
        t_free(t);
    }
    parts_new = parts_now;
}

/* ---------------------------------------------------------------- the main window */

static void show_parts(HWND d)
{
    struct winst w[MAXWIN];
    int i, n = 0, std;

    for (i = 0; i < nwins; i++)
        if (SendDlgItemMessage(d, ID_WINS, LB_GETSEL, i, 0L) > 0)
            w[n++] = wins[i];
    std = chs_std_state(w, n);
    EnableWindow(GetDlgItem(d, ID_STD), std == CHS_STD_OPEN);
    /* the line under the two boxes says what they do, or why they are grey; it stays enabled
       while it gives the reason, to be read */
    SetDlgItemText(d, ID_STDHINT, std == CHS_STD_ONLY386 ? "The selected Windows runs only in 386 enhanced mode." :
                   "This replaces Windows' own mouse and sound drivers.");
    EnableWindow(GetDlgItem(d, ID_STDHINT), std != CHS_STD_NONE);
    EnableWindow(GetDlgItem(d, ID_COMM), std == CHS_STD_OPEN);
}

/* the user chose this one, or has not chosen yet */
static int was_chosen(const struct winst *w)
{
    int i;

    for (i = 0; i < want->n; i++)
        if (!strcmp(want->win[i].dir, w->dir))
            return 1;
    return !chosen_before;
}

static void show_main(HWND d)
{
    int i;
    char root[4];

    SetWindowText(d, TITLE);
    if (damaged)
        sprintf(line, "Installed now: the record in %s cannot be read.", dir);
    else if (!strcmp(have, CHS_NONE))
        strcpy(line, "Installed now: nothing.");
    else if (!strcmp(have, CHS_OLD))
        sprintf(line, "Installed now: an early version in %s.", dir);
    else
        sprintf(line, "Installed now: version %s in %s.", have, dir);
    SetDlgItemText(d, ID_NOW, line);
    if (!chosen_before) {
        /* the drivers for WIN /S and WIN /R start clear, in an update too: the DOS Setup brings the
           ones in use up to date by itself, and a tick would set them up in every chosen Windows
           and take back a sound card's keys that the user gave back */
        sprintf(root, "%c:\\", bootdrv);
        strcpy(want->dir, dir);
        line_wapi = names(root, "AUTOEXEC.BAT", WAPICOM) || names(root, "FDAUTO.BAT", WAPICOM);
        want->dos = 1;
    }
    SetDlgItemText(d, ID_DIR, want->dir);
    SendDlgItemMessage(d, ID_DIR, EM_LIMITTEXT, CHS_DIR, 0L);
    for (i = 0; i < nwins; i++) {
        sprintf(line, "%s   %s", wins[i].dir, win_name(&wins[i]));
        SendDlgItemMessage(d, ID_WINS, LB_ADDSTRING, 0, (LPARAM)(LPSTR)line);
        SendDlgItemMessage(d, ID_WINS, LB_SETSEL, was_chosen(&wins[i]), (LPARAM)i);
    }
    CheckDlgButton(d, ID_STD, box_std);
    CheckDlgButton(d, ID_COMM, box_comm);
    if (has_9x) {
        CheckDlgButton(d, ID_DOS, want->dos);
    } else {
        ShowWindow(GetDlgItem(d, ID_DOS), SW_HIDE);
        ShowWindow(GetDlgItem(d, ID_DOSHINT), SW_HIDE);
    }
    show_parts(d);
    if (strcmp(have, CHS_NONE))
        SetDlgItemText(d, IDOK, "&Update...");
    else if (!damaged)
        EnableWindow(GetDlgItem(d, ID_REMOVE), FALSE);
    if (damaged || newer)
        EnableWindow(GetDlgItem(d, IDOK), FALSE);
    SetDlgItemText(d, ID_NOTE,
                   newer ? "The installed version is newer than this one. Use the newer Setup to update." :
                   damaged ? "Remove it first, then install again." :
                   wins_cut ? "Not every Windows installation fits in the list. For the others, run RDCUINS from DOS." :
                   strcmp(have, CHS_NONE) ?
                   "Drivers in use are updated without a tick. Clearing a box does not remove them. Driver settings are kept." :
                   "Driver settings can be changed later. SETTINGS.TXT lists them.");
}

/* the installation folder as typed: 1 where Setup can use it */
static int take_dir(HWND d)
{
    unsigned kind;
    int n;

    AnsiUpper(want->dir);
    n = strlen(want->dir);
    if (n > 3 && want->dir[n - 1] == '\\')
        want->dir[n - 1] = 0;
    if (!chs_path_ok(want->dir) || !want->dir[3]) {
        tell(d, "Enter a folder with its drive, such as C:\\RDCUSB. Each name can have 8 characters, "
                "a dot and 3 more, without spaces.");
        return 0;
    }
    kind = GetDriveType(want->dir[0] - 'A');
    if (kind != DRIVE_FIXED && kind != DRIVE_REMOVABLE) {
        tell(d, "Choose a folder on a disk of this PC. DOS needs it before Windows starts.");
        return 0;
    }
    return 1;
}

/* another DOS USB driver, which the DOS Setup refuses: said before Windows closes */
static int other_driver(HWND d)
{
    static const char *const boot[2] = { "CONFIG.SYS", "FDCONFIG.SYS" };
    static const char *const ini[2] = { "WIN.INI", "SYSTEM.INI" };
    char p[PMAX], where[PMAX + 4];
    const char *part = NULL;
    int i, k;

    for (k = 0; k < 2 && !part; k++) {
        sprintf(p, "%c:\\%s", bootdrv, boot[k]);
        setup_scan(p, -1, &part, where);
    }
    for (i = 0; i < want->n && !part; i++)
        for (k = 0; k < 2 && !part; k++)
            if (path_join(p, want->win[i].dir, ini[k]))
                setup_scan(p, k, &part, where);
    if (!part)
        return 0;
    sprintf(text, "%s is in %s. Remove that USB driver first, then run Setup again.", part, where);
    tell(d, text);
    return 1;
}

/* the window as the user left it */
static void keep_main(HWND d)
{
    int i;

    memset(want, 0, sizeof(*want));
    GetDlgItemText(d, ID_DIR, want->dir, CHS_DIR + 1);
    for (i = 0; i < nwins; i++)
        if (SendDlgItemMessage(d, ID_WINS, LB_GETSEL, i, 0L) > 0)
            want->win[want->n++] = wins[i];
    box_std = IsDlgButtonChecked(d, ID_STD);
    box_comm = IsDlgButtonChecked(d, ID_COMM);
    want->dos = IsDlgButtonChecked(d, ID_DOS);
    chosen_before = 1;
}

static int take_main(HWND d)
{
    int i;

    keep_main(d);
    if (!take_dir(d))
        return 0;
    for (i = 0; i < want->n; i++)
        if (!chs_path_ok(want->win[i].dir)) {
            sprintf(text, "Setup cannot use the folder name %s here. Clear it in the list and set it up "
                    "with RDCUINS from DOS.", want->win[i].dir);
            tell(d, text);
            return 0;
        }
    if (other_driver(d))
        return 0;
    strcpy(want->ver, RDCU_PKG_VERSION);
    strcpy(want->source, kit);
    strcpy(want->inst, have);
    strcpy(want->at, dir);
    want->to_win = family == FAMILY_31;
    i = chs_std_for(want->win, want->n);
    want->std = i && box_std;
    want->comm = i && box_comm;
    want->wapi = !has_9x && line_wapi;
    want->dos = has_9x && want->dos;
    return 1;
}

BOOL FAR PASCAL _export MainProc(HWND d, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_INITDIALOG) {
        show_main(d);
        return TRUE;
    }
    if (msg != WM_COMMAND)
        return FALSE;
    if (wp == ID_WINS && HIWORD(lp) == LBN_SELCHANGE)
        show_parts(d);
    else if (wp == ID_REMOVE) {
        keep_main(d);
        EndDialog(d, wp);
    } else if (wp == IDCANCEL || (wp == IDOK && take_main(d)))
        EndDialog(d, wp);
    else
        return FALSE;
    return TRUE;
}

/* ---------------------------------------------------------------- the other windows */

static const char *ok_label;

BOOL FAR PASCAL _export PartsProc(HWND d, UINT msg, WPARAM wp, LPARAM lp)
{
    int i;

    (void)lp;
    if (msg == WM_INITDIALOG) {
        SetWindowText(d, TITLE);
        for (i = 0; i < PART_COUNT; i++)
            CheckDlgButton(d, ID_PART + i, (parts_new >> i) & 1);
        /* on Windows Me no window comes before this one */
        if (family == FAMILY_ME)
            SetDlgItemText(d, IDCANCEL, "Cancel");
        return TRUE;
    }
    if (msg != WM_COMMAND || (wp != IDOK && wp != IDCANCEL))
        return FALSE;
    /* kept on the way back too */
    parts_new = 0;
    for (i = 0; i < PART_COUNT; i++)
        if (IsDlgButtonChecked(d, ID_PART + i))
            parts_new |= 1u << i;
    EndDialog(d, wp);
    return TRUE;
}

BOOL FAR PASCAL _export SummaryProc(HWND d, UINT msg, WPARAM wp, LPARAM lp)
{
    (void)lp;
    if (msg == WM_INITDIALOG) {
        SetWindowText(d, TITLE);
        SetDlgItemText(d, ID_TEXT, text);
        SetDlgItemText(d, IDOK, ok_label);
        return TRUE;
    }
    if (msg != WM_COMMAND || (wp != IDOK && wp != IDCANCEL))
        return FALSE;
    EndDialog(d, wp);
    return TRUE;
}

BOOL FAR PASCAL _export RemoveProc(HWND d, UINT msg, WPARAM wp, LPARAM lp)
{
    int i;

    if (msg == WM_INITDIALOG) {
        SetWindowText(d, TITLE);
        for (i = 0; i < st->nwin; i++)
            SendDlgItemMessage(d, ID_WINS, LB_ADDSTRING, 0, (LPARAM)(LPSTR)st->win[i]);
        CheckRadioButton(d, ID_ALL, ID_ONE, ID_ALL);
        /* from the only one there is, the uninstaller takes the whole package out */
        EnableWindow(GetDlgItem(d, ID_ONE), st->nwin > 1);
        EnableWindow(GetDlgItem(d, ID_WINS), FALSE);
        sprintf(line, "&Keep the files in %s", dir);
        SetDlgItemText(d, ID_KEEP, line);
        return TRUE;
    }
    if (msg != WM_COMMAND)
        return FALSE;
    if (wp == ID_ALL || wp == ID_ONE) {
        i = IsDlgButtonChecked(d, ID_ONE);
        EnableWindow(GetDlgItem(d, ID_WINS), i);
        if (i && SendDlgItemMessage(d, ID_WINS, LB_GETCURSEL, 0, 0L) == LB_ERR)
            SendDlgItemMessage(d, ID_WINS, LB_SETCURSEL, 0, 0L);
        return TRUE;
    }
    if (wp == IDOK) {
        strcpy(uni_args, "/Y /REBOOT");
        if (IsDlgButtonChecked(d, ID_KEEP))
            strcat(uni_args, " /K");
        if (IsDlgButtonChecked(d, ID_ONE)) {
            i = (int)SendDlgItemMessage(d, ID_WINS, LB_GETCURSEL, 0, 0L);
            if (i < 0 || i >= st->nwin || !chs_path_ok(st->win[i])) {
                tell(d, "Choose a Windows installation from the list.");
                return TRUE;
            }
            strcat(strcat(uni_args, " /W:"), st->win[i]);
        }
    } else if (wp != IDCANCEL) {
        return FALSE;
    }
    (void)lp;
    EndDialog(d, wp);
    return TRUE;
}

static const char *cmd_note;

BOOL FAR PASCAL _export CommandProc(HWND d, UINT msg, WPARAM wp, LPARAM lp)
{
    (void)lp;
    if (msg == WM_INITDIALOG) {
        SetWindowText(d, TITLE);
        SetDlgItemText(d, ID_TEXT, text);
        SetDlgItemText(d, ID_LINE, line);
        SetDlgItemText(d, ID_NOTE, cmd_note);
        return TRUE;
    }
    if (msg != WM_COMMAND || (wp != IDOK && wp != IDCANCEL))
        return FALSE;
    EndDialog(d, wp);
    return TRUE;
}

static int dialog(int id, FARPROC fn)
{
    FARPROC p = MakeProcInstance(fn, inst);
    int r = DialogBox(inst, MAKEINTRESOURCE(id), NULL, (DLGPROC)p);
    FreeProcInstance(p);
    if (r == -1)
        tell(NULL, "Not enough memory. Close other programs and run Setup again.");
    return r;
}

/* ---------------------------------------------------------------- the hand-over */

static void choices_path(char *p)
{
    sprintf(p, "%c:\\" CHS_FILE, bootdrv);
}

/* whether the choices may be written to p: 1 nothing is there, or a file of choices; 0 a file
   of the user's own, which is neither written over nor, after a failure, deleted; -1 the file
   there cannot be read */
static int choices_free(const char *p)
{
    char head[10];
    FILE *f;
    size_t n;
    int r = -1;

    if (!file_there(p))
        return 1;
    if ((f = fopen(p, "rb")) != NULL) {
        n = fread(head, 1, sizeof(head), f);
        if (!ferror(f))
            r = chs_ours(head, (unsigned)n);
        fclose(f);
    }
    return r;
}

static int choices_write(void)
{
    char p[PMAX], *buf = malloc(CHS_BYTES + 1);
    unsigned n = buf ? chs_text(want, buf, CHS_BYTES) : 0;
    FILE *f;
    int bad = 1, can;

    choices_path(p);
    can = choices_free(p);
    if (n && can > 0 && (f = fopen(p, "wb")) != NULL) {
        bad = fwrite(buf, 1, n, f) != n;
        bad |= fclose(f) != 0;
        if (bad)
            remove(p);
    }
    free(buf);
    if (bad) {
        chs_refusal(text, p, !can);
        tell(NULL, text);
    }
    return bad;
}

/* exe run by DOS with args: 1 where this program is to end, 0 where the user went back */
static int hand_over(const char *exe, const char *args, int file)
{
    char p[PMAX];
    EXITEXEC fn = exit_exec();
    int r;

    choices_path(p);
    if (family == FAMILY_31 && fn) {
        fn(exe, args);
        if (file)
            remove(p);
        tell(NULL, "Windows did not close, so nothing was changed. Close the other programs and try again.");
        return 0;
    }
    strcpy(text, file ? "Your choices are saved. Nothing is changed yet.\n\nWrite down this command:" :
                 "Nothing is changed yet.\n\nWrite down this command:");
    cmd_note = family == FAMILY_9X ? "Restart the PC in MS-DOS mode and run the command there." :
               "OK closes Windows. Then run the command at the DOS prompt.";
    r = strlen(exe) - 4;                /* without .EXE */
    sprintf(line, "%.*s %s", r, exe, args);
    if (dialog(DLG_COMMAND, (FARPROC)CommandProc) != IDOK) {
        if (file)
            remove(p);
        return 0;
    }
    if (family <= FAMILY_31) {
        ExitWindows(0, 0);
        tell(NULL, "Windows did not close. Close it yourself, then run the command.");
    }
    return 1;
}

static void add(const char *s)
{
    if (strlen(text) + strlen(s) < sizeof(text))
        strcat(text, s);
}

/* what follows once the user has agreed */
static void add_after(int removing)
{
    if (family == FAMILY_31)
        add(removing ? "\nWindows closes, and the work is done in DOS. Then the PC restarts.\n"
                       "Save your work in other programs first." :
                       "\nWindows closes, and the work is done in DOS. Then Setup asks whether to restart the PC.\n"
                       "Save your work in other programs first.");
    else
        add("\nThe work is done in DOS. Next, Setup shows the command to run there.");
}

static void summary(void)
{
    int i;

    /* a choice left as it was is not written: RDCUINS keeps what the installation has */
    want->parts[0] = 0;
    if (parts_new != parts_now)
        parts_text(parts_new, want->parts);
    sprintf(text, "Setup will:\n\n- copy the driver and its programs to %s\n", want->dir);
    if (!has_9x || want->dos)
        add("- add the driver to the DOS startup files\n");
    for (i = 0; i < want->n && i < 3; i++) {
        /* the DOS Setup writes nothing into Windows for Workgroups 3.11 */
        sprintf(line, want->win[i].wfw && !pkg_gate_31 ? "- change nothing in %s in %s\n" : "- set up %s in %s\n",
                win_name(&want->win[i]), want->win[i].dir);
        add(line);
    }
    if (want->n > i) {
        sprintf(line, "- set up %d more Windows installations\n", want->n - i);
        add(line);
    }
    if (want->std)
        add("- replace Windows' mouse and sound drivers\n");
    if (want->comm)
        add("- add the serial and printer port driver\n");
    add("\nSetup keeps a copy of each file it edits.\n");
    add_after(0);
    ok_label = strcmp(have, CHS_NONE) ? "&Update" : "&Install";
}

/* the boxes filled for the folder chosen: its own settings where it has any, else those of
   the installation found, which RDCUINS moves. Left alone where that is the folder they were
   filled from, so that the user's ticks stay */
static void parts_fill(const char *chosen)
{
    char p[PMAX];
    const char *folder = path_join(p, chosen, DOSINI) && file_there(p) ? chosen : dir;

    if (!stricmp(folder, parts_dir))
        return;
    strcpy(parts_dir, folder);
    installed_parts(folder, parts_recorded, parts_dos ? "FDCONFIG.SYS" : "CONFIG.SYS",
                    parts_dos ? "CONFIG.SYS" : NULL);
}

/* the parts, then what Setup will do; Back goes from each to the window before it */
static int install(void)
{
    char exe[PMAX];
    int r;

    parts_fill(want->dir);
    for (;;) {
        if (dialog(DLG_PARTS, (FARPROC)PartsProc) != IDOK)
            return 0;
        summary();
        r = dialog(DLG_SUMMARY, (FARPROC)SummaryProc);
        if (r == IDOK)
            break;
        if (r == -1)
            return 0;
    }
    if (choices_write())
        return 0;
    path_join(exe, kit, INSTEXE);
    return hand_over(exe, "/CHOICES", 1);
}

static int uninstall(void)
{
    char exe[PMAX];
    char *w;

    if (dialog(DLG_REMOVE, (FARPROC)RemoveProc) != IDOK)
        return 0;
    /* the installed uninstaller knows its own record; the download's where there is none */
    if (!path_join(exe, dir, UNINEXE) || !chs_path_ok(exe) || !file_there(exe))
        path_join(exe, kit, UNINEXE);
    if ((w = strstr(uni_args, "/W:")) != NULL)
        sprintf(text, "Setup will remove the driver from the Windows in %s.\nIf no other Windows uses "
                "the driver, %s.\n", w + 3, strstr(uni_args, "/K") ?
                "it is removed from DOS too, and its files are kept" : "all of it is removed");
    else
        sprintf(text, "Setup will remove the driver, its lines in the DOS startup files and its parts in "
                "Windows%s.\n", strstr(uni_args, "/K") ? ", and keep its files" : "");
    add_after(1);
    ok_label = "&Remove";
    if (dialog(DLG_SUMMARY, (FARPROC)SummaryProc) != IDOK)
        return 0;
    return hand_over(exe, uni_args, 0);
}

/* ---------------------------------------------------------------- the start */

/* the DOS folder beside this program, on a disk that DOS still has when Windows has closed */
static int find_kit(void)
{
    char p[PMAX], *b;
    int n = GetModuleFileName(inst, p, sizeof(p));

    p[n > 0 && n < (int)sizeof(p) ? n : 0] = 0;
    b = strrchr(p, '\\');
    if (!b || b - p > PMAX - 40) {
        tell(NULL, "The folder name is too long. Copy the download to a shorter path.");
        return 0;
    }
    strcpy(b, "\\DOS");
    AnsiUpper(p);
    strcpy(kit, p);
    if (!chs_path_ok(kit)) {
        tell(NULL, "DOS cannot use this folder name. Copy the download to a folder with short names "
                   "and no spaces.");
        return 0;
    }
    if (!path_join(p, kit, INSTEXE) || !file_there(p)) {
        tell(NULL, "DOS\\" INSTEXE " was not found. Extract the whole download and run SETUP.EXE from it.");
        return 0;
    }
    n = GetDriveType(kit[0] - 'A');
    if (n != DRIVE_FIXED && n != DRIVE_REMOVABLE) {
        tell(NULL, "Copy the download to a hard disk first. DOS may not find a CD or network drive after "
                   "Windows closes.");
        return 0;
    }
    return 1;
}

static int which_windows(void)
{
    char p[PMAX];
    struct winst w;
    WORD v = LOWORD(GetVersion());

    if (GetWinFlags() & 0x4000) {       /* WF_WINNT */
        tell(NULL, "This driver is for DOS and Windows 3.x. For Windows NT, use rdc-usb-windows.");
        return 0;
    }
    if (LOBYTE(v) < 3) {
        tell(NULL, "Exit Windows and run DOS\\" INSTEXE " from the DOS prompt.");
        return 0;
    }
    if (LOBYTE(v) > 3 || HIBYTE(v) >= 95) {
        family = GetWindowsDirectory(p, sizeof(p)) && scan_probe(p, &w) && w.ver == WV_ME ?
                 FAMILY_ME : FAMILY_9X;
        has_9x = 1;
    } else {
        family = exit_exec() ? FAMILY_31 : FAMILY_30;
    }
    return 1;
}

/* Windows Me: its start loads no DOS driver, so the one that is set up is the start disk's DOS.
   Started from that disk, RDCUINS finds the disk's own startup files, and no choice made here */
static void show_me(void)
{
    char exe[PMAX], note[160], parts[24];

    /* no choices are handed over here: the parts go on the command line */
    sprintf(dir, "%c:\\RDCUSB", bootdrv);
    installed_parts(dir, 0, NULL, NULL);
    if (dialog(DLG_PARTS, (FARPROC)PartsProc) != IDOK)
        return;
    parts_text(parts_new, parts);
    path_join(exe, kit, "RDCUINS");
    sprintf(line, "%s %s /PARTS:%s", exe, dir, parts);
    strcpy(text, "Windows Me does not load DOS drivers when it starts. To use this driver in DOS, start "
           "the PC from a start disk and run this command:");
    sprintf(note, "RDCUINS adds the driver to the start disk. To remove it, start the PC from that disk "
            "again and run %c:\\RDCUSB\\RDCUUNI.", bootdrv);
    cmd_note = note;
    dialog(DLG_COMMAND, (FARPROC)CommandProc);
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE prev, LPSTR cmd, int show)
{
    union REGS r;
    HCURSOR old;
    unsigned ver;
    int freedos, done = 0;

    (void)cmd;
    (void)show;
    inst = hi;
    if (prev)
        return 0;
    SetErrorMode(SEM_FAILCRITICALERRORS);
    scan_full = full;
    if (!which_windows() || !find_kit())
        return 1;
    st = st_new();
    want = malloc(sizeof(*want));
    if (!want) {
        tell(NULL, "Not enough memory. Close other programs and run Setup again.");
        return 1;
    }
    memset(&r, 0, sizeof(r));
    r.x.ax = 0x3305;
    intdos(&r, &r);
    bootdrv = (char)(r.h.al == 0xFF || r.h.dl < 1 || r.h.dl > 26 ? 'C' : 'A' + r.h.dl - 1);
    memset(want, 0, sizeof(*want));
    if (family == FAMILY_ME) {
        show_me();
        return 0;
    }
    ver = dos_version(&freedos);
    old = SetCursor(LoadCursor(NULL, IDC_WAIT));
    scan_dirs(getenv("PATH"), found);
    /* a Windows 95 to Me beside this one counts only where its DOS is the one that started */
    if (ver < 7 || freedos)
        has_9x = 0;
    installed(freedos);
    parts_recorded = damaged || strcmp(have, CHS_NONE);
    parts_dos = freedos;
    SetCursor(old);
    while (!done) {
        switch (dialog(DLG_MAIN, (FARPROC)MainProc)) {
        case IDOK:
            done = install();
            break;
        case ID_REMOVE:
            done = uninstall();
            break;
        default:
            done = 1;
        }
    }
    free(want);
    st_free(st);
    return 0;
}
