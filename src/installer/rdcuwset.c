/*
 * rdcuwset.c - SETUP.EXE, the Windows 3.0, 3.1 and 3.11 front end of the DOS Setup (design
 * record 0053). It reads what is installed and takes the user's choices, and writes them as the
 * file of choices (rdcuchs.h). A new installation on Windows 3.x it then makes itself, with the
 * DOS Setup's engine linked in (rdcusetu.c with RDCU_WINSETUP; section 11). For an update and a
 * removal it closes Windows and has RDCUINS.EXE or RDCUUNI.EXE of DOS do the work. Windows 3.0
 * cannot run a DOS program after it has closed, and Windows 95 and 98 hold the files: there the
 * command to type is shown. On Me the driver is set up from a start disk, with RDCUINS.EXE alone.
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
#include "rdcuwrun.h"
#include "rdcuprobe.h"
#include "rdcudox.h"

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
static int parts_first;             /* the boxes are a new installation's */
static char parts_ser[LAP_SERMAX];    /* the serial touch screen as typed */
static char parts_ser_was[LAP_SERMAX];    /* and as the line had it */
static int parts_ser_again;         /* a change not finished: said whether changed or not */
static const char *lap_other;       /* another maker's mouse driver, which leaves the box cleared */
static char text[TEXTMAX], line[200];
static char uni_args[PMAX + 32];    /* the uninstaller's arguments */

typedef BOOL (FAR PASCAL *EXITEXEC)(LPCSTR, LPCSTR);

#define EW_REBOOT 0x43      /* ExitWindows: the PC restarted (EW_REBOOTSYSTEM), Windows 3.1 */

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

/* Setup's record of the built-in part, in RDCUINS' order (lap_look): of a change to the folder
   asked for that is not finished, else the installation's, the folder's, the default folder's */
static int lap_record(const char *to, struct lapans *a)
{
    char p[PMAX];

    if (lap_ans_read(to, a) && !a->done)
        return 1;
    sprintf(p, "%c:\\RDCUSB", bootdrv);
    return lap_ans_read(dir, a) || lap_ans_read(to, a) || lap_ans_read(p, a);
}

/* the optional parts the installation in folder has (record 0055), as RDCUINS counts them:
   none of a new one; else its settings file, every part where there is none to read, less the
   switches on the driver line. to: the folder asked for. cfg, cfg2: startup files that may
   hold that line, or NULL */
static void installed_parts(const char *folder, const char *to, int recorded, const char *cfg,
                            const char *cfg2)
{
    static char __far tail[LMAX];
    const char *boot[2];
    char p[PMAX], name[PMAX];
    TEXT *t;
    int i, k, there, line_found = 0, ini, lap = 0;

    boot[0] = cfg;
    boot[1] = cfg2;
    tail[0] = 0;
    parts_ser[0] = 0;
    for (k = 0; k < 2 && !line_found; k++) {
        if (!boot[k])
            continue;
        sprintf(p, "%c:\\%s", bootdrv, boot[k]);
        t = t_new();
        if (!t_load(t, p)) {
            lap |= cfg_lap_look(t);
            {
                /* the box begins with the serial screen the line names */
                char opts[256];
                TEXT *c = t_new();

                if (!parts_ser[0] && !t_load(c, p)) {
                    cfg_lap_take(c, opts, 0);
                    lap_serial_take(opts, parts_ser);
                }
                t_free(c);
            }
            cfg_tail(t, tail);
            for (i = 0; i < t->n && !line_found; i++)
                line_found = driver_line(t->l[i], SYSFILE, name);
        }
        t_free(t);
    }
    there = recorded || line_found || (path_join(p, folder, DOSINI) && file_there(p)) ||
            (path_join(p, folder, SYSFILE) && file_there(p));
    /* a new installation starts with what RDCUINS would take for one */
    parts_first = !there;
    parts_now = there ? 0 : scan_new_parts();
    if (there) {
        t = t_new();
        ini = path_join(p, folder, DOSINI) && file_there(p) && !ini_load(t, p);
        parts_now = parts_current(ini ? t : NULL, tail);
        t_free(t);
    }
    /* the built-in part (record 0058, section 8), as RDCUINS ticks it: its line, or what
       the PC's tables name where no installation asked before */
    {
        struct lapans a;
        int have = lap_record(to, &a), line = (lap & LAP_LINE) != 0;
        /* no startup file is read under Windows Me: the record says */
        int decides = lap_decides(have ? &a : NULL, line, line_found);

        if (have && (decides || !line)) {
            char o[256];

            strcpy(o, a.opts);
            parts_ser[0] = 0;
            lap_serial_take(o, parts_ser);
        }
        /* a change not finished: the box shows what it was asked for, and says it again */
        parts_ser_again = have && !a.done && a.screen[0];
        if (parts_ser_again)
            strcpy(parts_ser, lap_none(a.screen) ? "" : a.screen);
        lap_other = NULL;
        if (!line && !have) {
            static const char *const also[2][2] = {
                { "CONFIG.SYS", "AUTOEXEC.BAT" }, { "FDCONFIG.SYS", "FDAUTO.BAT" }
            };

            for (k = 0; k < 2 && !lap_other; k++) {
                sprintf(p, "%c:\\%s", bootdrv, also[1][k]);
                if (!parts_dos || !file_there(p))
                    sprintf(p, "%c:\\%s", bootdrv, also[0][k]);
                t = t_new();
                if (!t_load(t, p))
                    lap_other = lap_mouse(t);
                t_free(t);
            }
        }
        if (decides ? a.part : line || (!have && !lap_other && scan_lap()))
            parts_now |= PART_LAP;
        strcpy(parts_ser_was, parts_ser);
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
        for (i = 0; i < PART_ROWS; i++)
            CheckDlgButton(d, ID_PART + i, (parts_new >> i) & 1);
        {
            /* a download without the part has no box for it */
            char p[PMAX];

            if (!(path_join(p, kit, "RDCULAP.SYS") && file_there(p))) {
                ShowWindow(GetDlgItem(d, ID_PART + PART_COUNT), SW_HIDE);
                ShowWindow(GetDlgItem(d, ID_SERIAL), SW_HIDE);
                ShowWindow(GetDlgItem(d, ID_SERTEXT), SW_HIDE);
            } else if (lap_other) {
                sprintf(line, "%s is loaded: the built-in touch pad is left cleared.", lap_other);
                SetDlgItemText(d, ID_MORE, line);
            }
            SetDlgItemText(d, ID_SERIAL, parts_ser);
            SendDlgItemMessage(d, ID_SERIAL, EM_LIMITTEXT, LAP_SERMAX - 1, 0L);
        }
        /* not said over the ticks of an installation that is there */
        if (parts_first && !lap_other)
            SetDlgItemText(d, ID_MORE, "Setup has ticked the other parts this PC can use. Clear a part "
                           "to save memory. You can change this later.");
        /* on Windows Me no window comes before this one */
        if (family == FAMILY_ME)
            SetDlgItemText(d, IDCANCEL, "Cancel");
        return TRUE;
    }
    if (msg != WM_COMMAND || (wp != IDOK && wp != IDCANCEL))
        return FALSE;
    GetDlgItemText(d, ID_SERIAL, parts_ser, sizeof(parts_ser));
    if (wp == IDOK && IsDlgButtonChecked(d, ID_PART + PART_COUNT) && parts_ser[0] &&
        !lap_serial_ok(parts_ser)) {
        tell(d, "Write the serial touch screen as its port and controller, for example COM2,elo. "
             "A rate and an IRQ may follow, as in COM2,elo,19200,IRQ5. Controllers: elo elo4b elo3b elo6b mtouch penmount penmount6000 penmount3000 egalax.");
        return TRUE;
    }
    /* kept on the way back too */
    parts_new = 0;
    for (i = 0; i < PART_ROWS; i++)
        if (IsDlgButtonChecked(d, ID_PART + i))
            parts_new |= 1u << i;
    EndDialog(d, wp);
    return TRUE;
}

/* the text in its box: an edit control breaks lines at CR LF, and Windows 3.0 has no
   read-only one, so that there nothing more can be typed into it */
static void summary_text(HWND d)
{
    static char __far shown[sizeof(text) + 256];
    const char *s;
    unsigned n = 0;

    for (s = text; *s && n + 3 < sizeof(shown); s++) {
        if (*s == '\n')
            shown[n++] = '\r';
        shown[n++] = *s;
    }
    shown[n] = 0;
    SendDlgItemMessage(d, ID_TEXT, EM_LIMITTEXT, 1, 0L);
    SendDlgItemMessage(d, ID_TEXT, WM_SETTEXT, 0, (LPARAM)(LPSTR)shown);
}

BOOL FAR PASCAL _export SummaryProc(HWND d, UINT msg, WPARAM wp, LPARAM lp)
{
    (void)lp;
    if (msg == WM_INITDIALOG) {
        SetWindowText(d, TITLE);
        summary_text(d);
        SetDlgItemText(d, IDOK, ok_label);
        SetFocus(GetDlgItem(d, IDOK));
        return FALSE;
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

/* 1 where folder holds a file that pattern names */
static int holds(const char *folder, const char *pattern)
{
    struct find_t f;
    char p[PMAX];

    return path_join(p, folder, pattern) &&
           !_dos_findfirst(p, _A_NORMAL | _A_RDONLY | _A_HIDDEN | _A_SYSTEM, &f);
}

/* 1 where folder holds a file of the package, all of whose names begin RDCU */
static int package_in(const char *folder)
{
    return holds(folder, "RDCU*.*");
}

/* a new installation on Windows 3.x is made here, in this window; an update and a removal
   are still the DOS Setup's (design record 0053, section 11). New means that neither the
   folder chosen nor a chosen Windows holds a file of the package that the run would replace,
   since Windows may hold such a file open */
static int in_window(void)
{
    char p[PMAX];
    int i;

    if (family > FAMILY_31 || damaged || strcmp(have, CHS_NONE) || package_in(want->dir) ||
        holds(want->dir, "OEMSETUP.INF"))
        return 0;
    /* Windows 3.0 in real mode has conventional memory alone, which does not hold the engine */
    if (!(GetWinFlags() & WF_PMODE))
        return 0;
    /* manuals there would be written over */
    if (path_join(p, want->dir, PKG_MANDIR) && holds(p, "*.TXT"))
        return 0;
    /* an interrupted run's recovery may touch Program Manager's files: DOS's to do. Its
       journal and notes, or a file it left under a rollback name */
    sprintf(p, "%c:\\", bootdrv);
    if (holds(p, "RDCUTX.*") || holds(p, "*.RD$"))
        return 0;
    for (i = 0; i < want->n; i++)
        if (!path_join(p, want->win[i].dir, "SYSTEM") || package_in(p))
            return 0;
    return 1;
}

/* a line of a startup file runs RDCUDOX.SYS: a change made here waits for the next start */
static int change_waits(void)
{
    static const char *const boot[2] = { "CONFIG.SYS", "FDCONFIG.SYS" };
    char p[PMAX];
    int i, k, r = 0;

    for (k = 0; k < 2; k++) {
        TEXT *t = t_new();

        sprintf(p, "%c:\\%s", bootdrv, boot[k]);
        if (!t_load(t, p))
            for (i = 0; i < t->n && !r; i++)
                r = dev_line(t->l[i], FP_FILE, NULL, NULL);
        t_free(t);
    }
    return r;
}

/* RDCU_UPDATE_HERE 1: an update and a removal are made here where that is safe; 0: by the DOS Setup, always */
#ifndef RDCU_UPDATE_HERE
#define RDCU_UPDATE_HERE 1
#endif
/* 1: also with 32-bit file access, for the guest row that reads what its cache does */
#ifndef RDCU_CACHED_TOO
#define RDCU_CACHED_TOO 0
#endif

/* a change made in this window and put in at the next start (design record 0053, sections 12.7 and
   12.8): where RDCUDOX.SYS can reach every file as DOS reads CONFIG.SYS */
static int start_can(void)
{
    static const char *const boot[2] = { "CONFIG.SYS", "FDCONFIG.SYS" };
    char p[PMAX];
    int i, k, r = 1;

    if (!RDCU_UPDATE_HERE || family > FAMILY_31 || damaged || !strcmp(have, CHS_NONE) || !strcmp(have, CHS_OLD) ||
        dir[0] != bootdrv || !(GetWinFlags() & WF_PMODE) || !w_dos_known() || w_packed() ||
        (!RDCU_CACHED_TOO && w_cached()) || !path_join(p, kit, FP_FILE) || !file_there(p))
        return 0;
    for (i = 0; i < st->nwin; i++)
        if (st->win[i][0] != bootdrv)
            return 0;
    sprintf(p, "%c:\\", bootdrv);
    if (holds(p, "RDCUTX.*") || holds(p, "*.RD$"))
        return 0;
    for (k = 0; k < 2; k++) {
        TEXT *t = t_new();

        sprintf(p, "%c:\\%s", bootdrv, boot[k]);
        r &= t_load(t, p) >= 0 && !cfg_disk_line(t);
        t_free(t);
    }
    return r;
}

static int update_here(void)
{
    int i;

    for (i = 0; i < want->n; i++)
        if (want->win[i].dir[0] != bootdrv)
            return 0;
    return !stricmp(want->dir, dir) && start_can();
}

/* where the work is done: 0 in DOS, after Windows; 1 here; 2 here, and put in at the next start */
static int here;

static int work_place(void)
{
    return in_window() ? 1 : update_here() ? 2 : 0;
}

/* a small PC (record 0055, section 11): Windows 3.1 keeps standard mode, Windows for
   Workgroups 3.11 has none, and of Windows 3.0 nothing is known */
static void add_small_pc(void)
{
    int i, v31 = 0, wfw = 0;
    unsigned kb = scan_ext_kb();

    /* the driver itself does not load, so there is no USB at all */
    /* as RDCUINS will write them: the boxes for WIN /S and /R bring sound and serial ports */
    if (parts_no_load(kb, parts_implied(parts_new, want->std, want->comm, want->wapi)))
        add("\nThis PC has too little memory for Sound and MIDI or Cameras. With one of them "
            "the driver does not load, and USB does not work. Go back and clear both.\n");
    if (!parts_small_pc(kb))
        return;
    /* every one found, chosen or not: the driver's startup line holds for each */
    for (i = 0; i < nwins; i++)
        if (wins[i].ver == WV_31) {
            v31 |= !wins[i].wfw;
            wfw |= wins[i].wfw;
        }
    if (v31)
        add("\nThis PC has little memory. With the driver loaded, Windows may no longer start in "
            "386 enhanced mode. Start Windows with WIN /S instead.\n");
    if (wfw)
        add("\nThis PC has little memory. With the driver loaded, Windows for Workgroups may no "
            "longer start. It needs at least 6 MB.\n");
}

static void summary(void)
{
    int i;

    /* a choice left as it was is not written: RDCUINS keeps what the installation has */
    want->parts[0] = 0;
    /* a new installation is told what the boxes showed, so that RDCUINS's own count of
       one cannot differ from them */
    here = work_place();
    want->ser[0] = 0;
    /* the screen only where the box says something new: the lines keep their own */
    if ((parts_new & PART_LAP) && lap_serial_ok(parts_ser) &&
        (parts_ser_again || stricmp(parts_ser, parts_ser_was) || !(parts_now & PART_LAP)))
        strcpy(want->ser, parts_ser);
    else if ((parts_new & PART_LAP) && !parts_ser[0] && (parts_ser_again || parts_ser_was[0]))
        strcpy(want->ser, "none");
    /* the built-in part's box is always told where it was ticked: RDCUINS adds it on an
       update only when told */
    if (parts_new != parts_now || !strcmp(have, CHS_NONE) || (parts_new & PART_LAP))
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
    add_small_pc();
    if (here == 2)
        add("\nThe update is finished when the PC restarts.");
    else if (here)
        add("\nThe PC has to be restarted afterwards.");
    else
        add_after(0);
    ok_label = strcmp(have, CHS_NONE) ? "&Update" : "&Install";
}

/* the boxes filled for the folder chosen: its own settings where it has any, else those of
   the installation found, which RDCUINS moves. Left alone where that is the folder they were
   filled from, so that the user's ticks stay, but for a folder where a change is not finished */
static void parts_fill(const char *chosen)
{
    static char unfinished[PMAX];       /* the folder of the record the boxes show, or "" */
    struct lapans a;
    char p[PMAX];
    const char *now = lap_ans_read(chosen, &a) && !a.done ? chosen : "";
    const char *folder = (path_join(p, chosen, DOSINI) && file_there(p)) ||
                         (path_join(p, chosen, SYSFILE) && file_there(p)) ? chosen : dir;

    if (!stricmp(folder, parts_dir) && !stricmp(now, unfinished))
        return;
    strcpy(parts_dir, folder);
    strcpy(unfinished, now);
    installed_parts(folder, chosen, parts_recorded, parts_dos ? "FDCONFIG.SYS" : "CONFIG.SYS",
                    parts_dos ? "CONFIG.SYS" : NULL);
}

/* ---------------------------------------------------------------- the work in this window */

static HWND run_wnd;
static int run_failed, run_code;
static int removing;    /* the work is a removal */

BOOL FAR PASCAL _export RunProc(HWND d, UINT msg, WPARAM wp, LPARAM lp)
{
    (void)wp;
    (void)lp;
    if (msg == WM_INITDIALOG) {
        SetWindowText(d, TITLE);
        SetDlgItemText(d, ID_TEXT, removing ? "Setup is preparing the removal. Do not turn off the PC." :
                       "Setup is installing. Do not turn off the PC.");
        return TRUE;
    }
    return FALSE;
}

/* the engine's step of its changes: the bar in the running window. No message is taken, so
   that no other program writes its settings while the files are being changed */
void w_progress(int step, int total)
{
    HWND bar = run_wnd ? GetDlgItem(run_wnd, ID_BAR) : 0;
    HBRUSH blue;
    HDC dc;
    RECT r;

    if (step == 1)
        w_done_begin();         /* the changes start here */
    if (!bar || total <= 0)
        return;
    UpdateWindow(run_wnd);
    dc = GetDC(bar);
    GetClientRect(bar, &r);
    InflateRect(&r, -1, -1);
    r.right = r.left + (int)((long)(r.right - r.left) * (step > total ? total : step) / total);
    blue = CreateSolidBrush(RGB(0, 0, 128));
    FillRect(dc, &r, blue);
    DeleteObject(blue);
    ReleaseDC(bar, dc);
}

/* Windows writes its cached WIN.INI and SYSTEM.INI out and forgets them, so that the engine
   reads what Windows holds and Windows reads what the engine wrote. Not on Windows 3.0: the
   form of the calls with no section came with 3.1 */
static void flush_ini(void)
{
    if (family == FAMILY_30)
        return;
    WriteProfileString(NULL, NULL, NULL);
    WritePrivateProfileString(NULL, NULL, NULL, "SYSTEM.INI");
}

static int probe_get(void *ctx, const char *sec, const char *key, const char *def, char *out,
                     int max)
{
    const char *name = ctx;

    return !stricmp(name, "WIN.INI") ? GetProfileString(sec, key, def, out, max) :
           GetPrivateProfileString(sec, key, def, out, max, name);
}

static void probe_flush(void *ctx)
{
    (void)ctx;
    flush_ini();
}

/* whether name, WIN.INI or SYSTEM.INI of the running Windows, says on the disk what Windows
   holds, once flushed (rdcuprobe.h). Nothing is written into it. 0, or -1 with the user told */
static int flush_tried(const char *name)
{
    char path[PMAX + 16];
    struct probe_ini p;
    int n = GetWindowsDirectory(path, PMAX);

    if (n <= 0 || n >= PMAX)
        return -1;
    if (path[n - 1] != '\\')
        strcat(path, "\\");
    strcat(path, name);
    p.path = path;
    p.flush = probe_flush;
    p.get = probe_get;
    p.ctx = (void *)name;
    if (!ini_probe(&p))
        return 0;
    /* DRAFT in place of the sentences below, once approved: "Setup cannot tell that <file> on
       the disk is what Windows holds, so it has changed nothing. Run RDCUINS from DOS
       instead." */
    sprintf(text, "Windows could not write %s. Setup has changed nothing. Free some space on "
            "the disk and run Setup again.", path);
    tell(NULL, text);
    return -1;
}

/* 1 where the running Windows is one of those chosen */
static int chosen_running(void)
{
    char running[PMAX];
    int i;

    if (!GetWindowsDirectory(running, sizeof(running)))
        return 0;
    for (i = 0; i < want->n && stricmp(want->win[i].dir, running); i++)
        ;
    return i < want->n;
}

static void pump(void)
{
    MSG m;

    while (PeekMessage(&m, NULL, 0, 0, PM_REMOVE)) {
        if (run_wnd && IsDialogMessage(run_wnd, &m))
            continue;
        TranslateMessage(&m);
        DispatchMessage(&m);
    }
}

/* the program group of the running Windows at once: the engine has left RDCUGRP's request in
   WIN.INI for the next start, so RDCUGRP is started now and waited for. Where that fails the
   request stays for the next start */
static void make_group(void)
{
    char exe[PMAX + 16], value[8], running[PMAX];
    DWORD start;
    int i;

    /* only where this run set the running Windows up: else a request there is another's */
    if (!GetWindowsDirectory(running, sizeof(running)))
        return;
    for (i = 0; i < want->n && stricmp(want->win[i].dir, running); i++)
        ;
    if (i == want->n)
        return;
    if (!GetProfileString(GRPSEC, GRPKEY, "", value, sizeof(value)) ||
        !path_join(exe, want->dir, GRPEXE) || !file_there(exe))
        return;
    SetDlgItemText(run_wnd, ID_TEXT, "Setup is making the program group.");
    if (WinExec(exe, SW_SHOWNORMAL) < 32)
        return;
    for (start = GetTickCount(); GetTickCount() - start < 45000;) {
        pump();
        if (!GetProfileString(GRPSEC, GRPKEY, "", value, sizeof(value)))
            break;
    }
    w_flush_disks();            /* the engine's flush was before these writes */
}

BOOL FAR PASCAL _export DoneProc(HWND d, UINT msg, WPARAM wp, LPARAM lp)
{
    (void)lp;
    if (msg == WM_INITDIALOG) {
        SetWindowText(d, TITLE);
        SetDlgItemText(d, ID_TEXT, run_failed ? "Setup did not finish. The details are below." :
                       !rdcu_setup_line ? "Setup has finished. The details are below." :
                       removing && family == FAMILY_31 ? "The removal is ready. Restart the PC to finish it." :
                       removing ? "The removal is ready. Close Windows and restart the PC to finish it." :
                       here == 2 && family == FAMILY_31 ? "The update is ready. Restart the PC to finish it." :
                       here == 2 ? "The update is ready. Close Windows and restart the PC to finish it." :
                       family == FAMILY_31 ? "Setup has finished. Restart the PC to load the driver." :
                       "Setup has finished. Close Windows and restart the PC to load the driver.");
        SetDlgItemText(d, ID_LINE, w_output());
        if (run_failed || family != FAMILY_31 || !rdcu_setup_line) {
            /* no restart from Windows 3.0, none of a run that failed, and none where no
               startup file loads the driver */
            ShowWindow(GetDlgItem(d, IDOK), SW_HIDE);
            SetDlgItemText(d, IDCANCEL, "Close");
        }
        /* Enter presses the button that has the focus: Restart now where it is offered */
        SetFocus(GetDlgItem(d, run_failed || family != FAMILY_31 || !rdcu_setup_line ?
                            IDCANCEL : IDOK));
        return FALSE;
    }
    if (msg != WM_COMMAND || (wp != IDOK && wp != IDCANCEL))
        return FALSE;
    EndDialog(d, wp);
    return TRUE;
}

/* Windows 3.0 without the Multimedia Extensions takes one sound driver (record 0055, section
   3.1): where the USB one would take another's place, the user is asked, in the DOS Setup's
   words, and the answer goes with the choices */
static void ask_sound30(void)
{
    static char cur[VMAX];
    char ini[PMAX], *up;
    TEXT *t;
    int i;

    want->snd30 = 0;
    if (want->std || !(parts_implied(parts_new, want->std, want->comm, want->wapi) & PART_SND))
        return;
    for (i = 0; i < want->n; i++) {
        if (want->win[i].ver < WV_30 || want->win[i].ver >= WV_31 || want->win[i].mme ||
            !path_join(ini, want->win[i].dir, "SYSTEM.INI"))
            continue;
        cur[0] = 0;
        t = t_new();
        if (t_load(t, ini) || ini_find(t, "boot", "sound.drv", cur) < 0)
            cur[0] = 0;
        t_free(t);
        /* as the engine decides it: none named by a path, and not the PC speaker's */
        for (up = cur; *up; up++)
            *up = (char)(*up >= 'a' && *up <= 'z' ? *up - 32 : *up);
        if (!cur[0] || strpbrk(cur, "\\:") || strstr(cur, "WINBEEP.DRV") || strstr(cur, "RDCUBEEP.DRV"))
            continue;
        sprintf(text, "Windows in %s uses the sound driver %.40s. Replace it with the USB one? Setup puts it "
                "back when you remove the package or leave sound out.", want->win[i].dir, cur);
        want->snd30 = MessageBox(NULL, text, TITLE, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES;
        return;                         /* one answer for each Windows 3.0 */
    }
}

/* the files a run edits or adds, as they were before it: their size and CRC-32 */
static long __far seen_size[4 + MAXWIN * 6 + 1];
static unsigned long __far seen_crc[4 + MAXWIN * 6 + 1];

/* the i-th such file into path: 0, or -1 past the last */
static int run_file(int i, char *path)
{
    static const char *const boot[] = { "CONFIG.SYS", "AUTOEXEC.BAT", "FDCONFIG.SYS", "FDAUTO.BAT" };
    static const char *const win[] = { "SYSTEM.INI", "WIN.INI", "SYSTEM\\RDCUMOUS.DRV",
                                       "SYSTEM\\RDCUSND.DRV", "SYSTEM\\RDCUBEEP.DRV",
                                       "SYSTEM\\RDCUCOMM.DRV" };

    if (i < 4) {
        sprintf(path, "%c:\\%s", bootdrv, boot[i]);
        return 0;
    }
    if (i == 4) {
        if (!path_join(path, want->dir, "RDCUSBD.INI"))
            path[0] = 0;
        return 0;
    }
    i -= 5;
    if (i >= want->n * 6)
        return -1;
    if (!path_join(path, want->win[i / 6].dir, win[i % 6]))
        path[0] = 0;
    return 0;
}

static void files_seen(void)
{
    char path[PMAX];
    long size;
    unsigned long crc;
    int i;

    for (i = 0; !run_file(i, path); i++) {
        if (!path[0] || f_sum(path, &size, &crc)) {
            size = -1;
            crc = 0;
        }
        seen_size[i] = size;
        seen_crc[i] = crc;
    }
}

/* after a run that failed: each of those files that is not as it was, by name. Read off the
   disk, so that no change is missed however the run stopped */
static void files_changed(void)
{
    char path[PMAX];
    long size;
    unsigned long crc;
    int i, said = 0;

    for (i = 0; !run_file(i, path); i++) {
        if (!path[0])
            continue;
        if (f_sum(path, &size, &crc)) {
            size = -1;
            crc = 0;
        }
        if (size == seen_size[i] && crc == seen_crc[i])
            continue;
        if (!said)
            w_printf("\nFiles changed or added:\n");      /* DRAFT */
        said = 1;
        w_printf("  %s\n", path);
    }
}

/* the DOS Setup's engine run here on the choices just written: 1, this program then ends */
static int run_here(char *exe)
{
    FARPROC p = MakeProcInstance((FARPROC)RunProc, inst);
    char choices[PMAX];
    HCURSOR old;
    int r;

    run_wnd = CreateDialog(inst, MAKEINTRESOURCE(DLG_RUN), NULL, (DLGPROC)p);
    if (!run_wnd) {
        FreeProcInstance(p);
        choices_path(choices);
        remove(choices);
        tell(NULL, "Not enough memory. Close other programs and run Setup again.");
        return 0;
    }
    UpdateWindow(run_wnd);
    old = SetCursor(LoadCursor(NULL, IDC_WAIT));
    flush_ini();
    /* only where this run edits the running Windows' files; 3.0 has no flush to hold them
       against */
    if (family != FAMILY_30 && chosen_running() &&
        (flush_tried("WIN.INI") || flush_tried("SYSTEM.INI"))) {
        choices_path(choices);
        remove(choices);
        SetCursor(old);
        DestroyWindow(run_wnd);
        run_wnd = 0;
        FreeProcInstance(p);
        return 0;
    }
    files_seen();
    rdcu_setup_hold = here == 2;
    run_code = rdcu_setup_run(exe);
    run_failed = run_code != 0;
    flush_ini();
    if (run_failed)
        files_changed();
    /* a run that refused before it took the file leaves it */
    choices_path(choices);
    if (file_there(choices))
        remove(choices);
    if (!run_failed && here != 2)
        make_group();
    SetCursor(old);
    DestroyWindow(run_wnd);
    run_wnd = 0;
    FreeProcInstance(p);
    if (run_code == RDCU_IN_DOS) {
        /* found only now; nothing was changed, and the choices are still the user's */
        strcpy(text, "Setup has to make this update in DOS. Nothing is changed yet.\n");
        add_after(0);
        tell(NULL, text);
        if (!choices_write())
            hand_over(exe, "/CHOICES", 1);
        return 1;
    }
    r = dialog(DLG_DONE, (FARPROC)DoneProc);
    if (r == IDOK && family == FAMILY_31 && !run_failed && rdcu_setup_line) {
        w_flush_disks();
        ExitWindows(EW_REBOOT, 0);
        tell(NULL, "Windows did not close. Close it yourself, then restart the PC.");
    }
    return 1;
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
        ask_sound30();
        summary();
        r = dialog(DLG_SUMMARY, (FARPROC)SummaryProc);
        /* who installs may have changed while the summary was up: it is shown again */
        if (r == IDOK && here == work_place())
            break;
        if (r == -1)
            return 0;
    }
    if (choices_write())
        return 0;
    path_join(exe, kit, INSTEXE);
    return here ? run_here(exe) : hand_over(exe, "/CHOICES", 1);
}

/* a removal on Windows 3.1 by RDCUGRP /R <uninstaller>, which asks the programs whether
   Windows may close, takes Setup's items out of a group that holds another, closes Windows to
   the uninstaller of DOS and puts the items back where Windows stays: 1 where it was started */
static int group_removal(const char *uninstaller)
{
    char cmd[2 * PMAX + 64], running[PMAX], *w;
    int n;

    /* the download's program, not the installed one: an older one knows no /R <uninstaller>
       and would do nothing */
    if (family != FAMILY_31 || !path_join(cmd, kit, GRPEXE) || !file_there(cmd))
        return 0;
    /* the Program Manager asked is the running Windows': a removal from another alone leaves
       its group be */
    if ((w = strstr(uni_args, "/W:")) != NULL &&
        (!GetWindowsDirectory(running, sizeof(running)) || stricmp(w + 3, running)))
        return 0;
    n = strlen(cmd);
    if (n + strlen(uninstaller) + strlen(uni_args) + 6 >= sizeof(cmd))
        return 0;
    sprintf(cmd + n, " /R %s %s", uninstaller, uni_args);
    /* the command line of a program takes 126 characters */
    return strlen(cmd + n + 1) <= 126 && WinExec(cmd, SW_SHOWNORMAL) >= 32;
}

/* RDCUGRP /R: Setup's items out of a group that holds another, by Program Manager; it is waited
   for, at most 45 seconds */
static void group_items_out(void)
{
    char exe[PMAX + 8], running[PMAX], *w;
    HINSTANCE h;
    DWORD start;

    if (family != FAMILY_31 || !path_join(exe, kit, GRPEXE) || !file_there(exe))
        return;
    /* the Program Manager asked is the running Windows' */
    if ((w = strstr(uni_args, "/W:")) != NULL &&
        (!GetWindowsDirectory(running, sizeof(running)) || stricmp(w + 3, running)))
        return;
    strcat(exe, " /R");
    h = (HINSTANCE)WinExec(exe, SW_SHOWNORMAL);
    if ((UINT)h < 32)
        return;
    for (start = GetTickCount(); GetModuleUsage(h) && GetTickCount() - start < 45000;)
        pump();
}

/* the uninstaller's engine run here on uni_args, for the next start: 1, this program then ends */
static int remove_here(char *exe)
{
    FARPROC p = MakeProcInstance((FARPROC)RunProc, inst);
    char args[sizeof(uni_args)];
    HCURSOR old;

    removing = 1;
    run_wnd = CreateDialog(inst, MAKEINTRESOURCE(DLG_RUN), NULL, (DLGPROC)p);
    if (!run_wnd) {
        FreeProcInstance(p);
        tell(NULL, "Not enough memory. Close other programs and run Setup again.");
        return 0;
    }
    ShowWindow(GetDlgItem(run_wnd, ID_BAR), SW_HIDE);
    UpdateWindow(run_wnd);
    old = SetCursor(LoadCursor(NULL, IDC_WAIT));
    flush_ini();
    if (family != FAMILY_30 && (flush_tried("WIN.INI") || flush_tried("SYSTEM.INI"))) {
        run_code = -1;
    } else {
        strcpy(args, uni_args);
        run_code = rdcu_uninst_run(exe, args, kit);
        flush_ini();
    }
    run_failed = run_code != 0;
    rdcu_setup_line = 1;
    /* a group that holds the user's own items stays, without Setup's */
    if (!run_failed)
        group_items_out();
    SetCursor(old);
    DestroyWindow(run_wnd);
    run_wnd = 0;
    FreeProcInstance(p);
    if (run_code == -1)
        return 0;
    if (run_code == RDCU_IN_DOS) {
        strcpy(text, "Setup has to do this removal in DOS. Nothing is changed yet.\n");
        add_after(1);
        tell(NULL, text);
        if (!group_removal(exe))
            hand_over(exe, uni_args, 0);
        return 1;
    }
    if (dialog(DLG_DONE, (FARPROC)DoneProc) == IDOK && family == FAMILY_31 && !run_failed) {
        ExitWindows(EW_REBOOT, 0);
        tell(NULL, "Windows did not close. Close it yourself, then restart the PC.");
    }
    return 1;
}

static int uninstall(void)
{
    char exe[PMAX];
    char *w;
    int now;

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
    now = start_can();
    if (now)
        add("\nThe driver is removed when the PC restarts.");
    else
        add_after(1);
    ok_label = "&Remove";
    if (dialog(DLG_SUMMARY, (FARPROC)SummaryProc) != IDOK)
        return 0;
    if (now)
        return remove_here(exe);
    if (group_removal(exe))
        return 1;
    /* without it the group is left to the uninstaller, and nothing is touched before Windows
       has closed */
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
    char exe[PMAX], note[160], parts[28];

    /* no choices are handed over here: the parts go on the command line */
    sprintf(dir, "%c:\\RDCUSB", bootdrv);
    installed_parts(dir, dir, 0, NULL, NULL);
    if (dialog(DLG_PARTS, (FARPROC)PartsProc) != IDOK)
        return;
    parts_text(parts_new, parts);
    path_join(exe, kit, "RDCUINS");
    sprintf(line, "%s %s /PARTS:%s", exe, dir, parts);
    if ((parts_new & PART_LAP) && lap_serial_ok(parts_ser) &&
        (parts_ser_again || stricmp(parts_ser, parts_ser_was) || !(parts_now & PART_LAP)))
        sprintf(line + strlen(line), " /SERIAL:%s", parts_ser);
    else if ((parts_new & PART_LAP) && !parts_ser[0] && (parts_ser_again || parts_ser_was[0]))
        strcat(line, " /SERIAL:none");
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
    char running[PMAX];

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
    if (change_waits()) {
        tell(NULL, "Restart the PC first. A change made with Setup waits for the restart.");
        return 0;
    }
    ver = dos_version(&freedos);
    old = SetCursor(LoadCursor(NULL, IDC_WAIT));
    /* the running Windows first: it may lie deeper than the search goes, and off the PATH */
    if (GetWindowsDirectory(running, sizeof(running)))
        scan_running(running, found);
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
