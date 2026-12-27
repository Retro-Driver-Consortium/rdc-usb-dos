/*
 * rdcusetu.c - the installer and the uninstaller of the DOS driver, run from DOS (design
 * record 0009): RDCUINS.EXE, and with -DUNINST RDCUUNI.EXE, each linked with rdcuedit.c,
 * which edits the files' text. From WINUSB 1.2's src/tools/winsetup.c (commit 931b07f),
 * its lines placed by scripts/arrival/dos-ranges.json.
 *
 * The installer copies the package to a directory (default: RDCUSB at the root of the boot
 * drive), adds DEVICE=...\RDCUDOS.SYS to CONFIG.SYS after the memory managers and the
 * other block device drivers, with its CD device RDCUCD.SYS after it and MSCDEX's line in
 * AUTOEXEC.BAT, and, for each Windows 3.0 or 3.1 started in real or standard
 * mode, sets up RDCUMOUS.DRV and RDCUWHL.EXE in SYSTEM.INI and WIN.INI and the sound
 * drivers RDCUSND.DRV and RDCUBEEP.DRV in SYSTEM.INI; for each Windows
 * 3.0 or 3.1 it asks RDCUGRP.EXE, through WIN.INI, for the program group, with an item for
 * the camera program where the package has it; with /WAPI it adds RDCUWAPI.COM's line to
 * AUTOEXEC.BAT (design record 0007, section 15); at its end it offers
 * RDCUMKB.EXE's start floppy or partition (design record 0017, section 9). Every edited file
 * is kept first as *.RDU. The uninstaller reverses all of it, the group included, and puts
 * each kept original back where nothing else changed. Both refuse to run inside Windows.
 */
#define PKG      "RDCUSB"
#define INSTEXE  "RDCUINS.EXE"

static int put_back;            /* this run put the files of an interrupted one back */

/* the host test's models: RDCU_SETUP_MODEL Setup's entry and its edits, RDCU_UNINST_MODEL the
   uninstaller's run, and RDCU_RUN_MODEL, after the first in the same file, the rest of Setup and
   cfg_strip */
#if !defined(RDCU_UNINST_MODEL) && !defined(RDCU_RUN_MODEL)
#ifndef RDCU_SETUP_MODEL
#include <dos.h>
#endif

#include "rdcuedit.h"

/* Fail critical errors such as an empty drive or a sharing violation without a prompt. */
static int __far critical_error(unsigned deverr, unsigned errcode, unsigned __far *devhdr)
{
    (void)deverr; (void)errcode; (void)devhdr;
#ifndef UNINST
    setup_critical_seen = 1;
#endif
    _hardresume(_HARDERR_FAIL);
    return _HARDERR_FAIL;
}

#endif

#if !defined(UNINST) && !defined(RDCU_UNINST_MODEL) && !defined(RDCU_RUN_MODEL)
static const char comm_mode_notice[] =
    "  Use WIN /S, or WIN /R on Windows 3.0, for PC serial "
    "and printer ports.\n"
    "  USB serial is available in Windows 3.0 real mode (WIN /R) and\n"
    "  Windows 3.1 standard mode (WIN /S).\n"
    "  USB serial is unavailable in Windows 3.0 standard mode (WIN /S).\n";

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdcuwins.h"
#include "rdcuver.h"
#include "rdcupkg.h"
#include "rdcuchs.h"
#ifdef RDC_SCREENS
/* With the full screens the output is shown on them (rdcscr.h). */
#include "rdcscr.h"
#define printf scr_printf
#define fprintf scr_fprintf
#define vprintf scr_vprintf
#endif

/* Setup's exit codes besides 0, 1, 2 and 3 (design record 0048, section 10.2) */
#define SETUP_STOPPED   4       /* /Y met a question with no safe answer: nothing changed */
#define SETUP_CONFLICT  5       /* another DOS USB driver found (D12) */
#define SETUP_DOWNGRADE 6       /* an older Setup than the one installed: nothing changed */

/* Where Setup reads the console, and its answer under /Y (record 0048, section 10.2):
     win_choose         which Windows installations: all of them, as /ALL; a scan
                        list cut at MAXWIN distinct installations stops the run
                        with SETUP_STOPPED before any change
     boot_offer, ask    "Make one now": not asked; the maker is not offered
     boot_offer, drive  the drive for the maker: not reached
     setup_confirm      "Continue": not asked
   /CHOICES answers all of them by the choices made in SETUP.EXE (record 0053).
   No other place of RDCUINS.EXE reads the console. RDCUUNI.EXE: its "Continue"
   is skipped by its own /Y, as built; /REBOOT's key is waited for with or
   without /Y. */

static int recover(void);

/* The live file takes precedence. When it is missing, check the rollback
   names that recovery could use to put it back. */
static int setup_read(const char *path, int kind, const char **part, char *found)
{
    char staged[PMAX + 4];
    int i, r, rollback = 1;

    for (i = 0; i < 3; i++) {
        if (i == 0)
            strcpy(staged, path);
        else if (i == 1)
            f_stage(staged, path, "RD$");
        else
            f_aside(staged, path, "RD$");
        r = setup_scan(staged, kind, part, found);
        if (*part || r < 0 || (i == 0 && r == 0))
            return r;
        if (r == 0)
            rollback = 0;
    }
    return rollback;
}

/* Read only until all selected installations have passed the refusal check. */
static int setup_check(const char *cfg, const char *fd,
                       const struct winst *selected, int count, FILE *out)
{
    static const char *const ini[] = { "WIN.INI", "SYSTEM.INI" };
    char path[PMAX], found[PMAX + 4];
    const char *part = NULL;
    int i, j, r, dos_part;

    r = setup_read(cfg, -1, &part, found);
    if (r < 0)
        goto unread;
    if (!part) {
        r = setup_scan(fd, -1, &part, found);
        if (r < 0)
            goto unread;
    }
    dos_part = part != NULL;
    for (i = 0; !part && i < count; i++) {
        if (selected[i].ver < WV_30 || IS9X(&selected[i]))
            continue;
        for (j = 0; !part && j < 2; j++) {
            if (!path_join(path, selected[i].dir, ini[j])) {
                strcpy(found, selected[i].dir);
                goto unread;
            }
            if (setup_read(path, j, &part, found) < 0)
                goto unread;
        }
    }
    if (part) {
        if (dos_part && (!strcmp(part, "USBWIN.SYS") || !strcmp(part, "USBWCD.SYS")))
            fprintf(out, "Found %s in %s, from another USB driver. Remove that driver with its own"
                         " uninstaller or as its instructions say, then run Setup again.\n", part, found);
        else if (dos_part && strcmp(part, "WINUSB.SYS"))
            fprintf(out, "Found %s in %s. Remove that line, then run Setup again.\n",
                    part, found);
        else
            fprintf(out, "Found %s in %s. Use WINUSB's UNINUSB.EXE to remove it"
                         " and its Windows parts, then run Setup again.\n", part, found);
        return SETUP_CONFLICT;
    }
    return 0;

unread:
    fprintf(out, "Cannot read %s. Setup stopped.\n", found);
    return 1;
}

static char bootdrv = 'C';
static struct winst wins[MAXWIN];
static int nwins;
static int wins_cut;            /* the scan found more than MAXWIN distinct installations */
static int setup_yes;           /* /Y: no question asked */
static int dosdrv;              /* /DOS: the DOS driver in CONFIG.SYS of MS-DOS 7 too */
static int std_mode;            /* /STD: Windows 3.0 and 3.1 started in real or standard mode */
static int comm_mode;           /* /COMM: install the Windows communications driver and helper */

static struct choices *chosen;  /* /CHOICES: what the user chose in SETUP.EXE */

static char **set_args;
static int set_count;
/* the optional parts (design record 0055): the choice of /PARTS: or of Setup's question,
   whether there is one, whether this is a new installation, and /WAPI as given */
static unsigned parts_mask;
static int parts_set, parts_fresh, parts_wapi;
static unsigned parts_before = PART_ALL;    /* what the installation there is has */
static const char *snd_opts;                /* /O as given, for /NOSND */
static int snd_ini_unread;                  /* the settings file is there and cannot be read */

static int setup_validate_pairs(void)
{
    int i;
    for (i = 0; i < set_count; i++) {
        const char *reason = ini_pair_error(set_args[i]);
        if (reason) {
            printf("Invalid setting: %s (%s)\n", set_args[i], reason);
            return 1;
        }
    }
    return 0;
}

static char setup_start(void);
static int setup_console(void);
static int handle_console(int handle);
static int setup_freedos(void);
static void setup_boot_path(char *path, const char *name);
static void setup_usage(void);
static int setup_show(const char *dir);
static int windows_running(void);
static void strip_slash(char *p);
static int win_select(const char *given, int verbose);
static int win_choose(void);
static int truename(const char *in, char *out);
static void own_dir(char *out, const char *argv0);
static void full_name(char *path);
static int setup_install(const char *src, char *cfg, char *dir,
                         const char *opts, int nowin, int wapi);
static int setup_preflight(char *dir, int nowin);
static int setup_take(const char *argv0, char *dir);

static int freedos;             /* the running DOS is FreeDOS */

/* the boot file the running DOS reads: FreeDOS takes its own FDCONFIG.SYS or
   FDAUTO.BAT where that is there, and leaves the other name unread */
static void boot_target(char *path, const char *usual, const char *own)
{
    FILE *f;

    if (freedos) {
        setup_boot_path(path, own);
        if ((f = fopen(path, "rb")) != NULL) {
            fclose(f);
            return;
        }
    }
    setup_boot_path(path, usual);
}

static int plain_text;          /* /PLAIN: no full screens */

#ifdef RDC_SCREENS
/* ---------------------------------------------------------------- the full screens
   (rdc-winhid design record 0043; rdcscr.c). They ask what the plain questions ask and
   hand the answers to the same code. */
#include <ctype.h>
#include "rdcscrd.h"

static int ui_quit;             /* the user quit at a question */
static int ui_writing;          /* the changes have begun: nothing to quit any more */
static int ui_restart_ok;       /* a line loads the driver: a restart takes it up */
static int ui_step, ui_total;
static unsigned long ui_run;    /* the output from the answer to the summary */

static int ui_start(void)
{
    static const char *const welcome[] = {
        "Welcome to Setup.",
        "",
        "This program installs the RDC USB driver for DOS.",
        "",
        "  -  Press ENTER to set up the driver.",
        "  -  Press ESC to quit without changing anything."
    };
    if (!scrd_start("RDC USB for DOS Setup " RDCU_PKG_VERSION))
        return 0;
    if (!scr_welcome(welcome, 6))
        ui_quit = 1;
    return 1;
}

static int ui_ask(const char *q)
{
    static char text[PMAX + VMAX + 204];
    int summary, def, a;
    unsigned n;

    if (ui_quit)
        return 0;
    while (*q == '\n')
        q++;
    summary = !strcmp(q, "Continue");
    def = summary;
    n = sprintf(text, "%.*s", (int)sizeof(text) - 2, q);
    if (n && text[n - 1] != '.' && text[n - 1] != '?')
        strcpy(text + n, "?");
    scrd_flush_keys();          /* a key typed ahead answers nothing */
    if (ui_writing)
        return !scr_finish(0, SCR_TAIL, text, "Yes", "No", def ? 0 : 1);
    /* the summary from the first line, so that a warning of the checks is read before Yes */
    a = scr_question(summary ? "Summary" : 0, text, def, summary ? 0 : SCR_TAIL);
    if (a < 0) {
        ui_quit = 1;
        return 0;
    }
    return a;
}

/* win_choose's answer from a list instead of numbers */
static int ui_win_choose(void)
{
    static struct scr_row rows[MAXWIN];
    static char near_label[MAXWIN][64];
    unsigned char take[MAXWIN];
    char cut[96];
    int i, k, cur = 0;

    /* said again on the list itself: it is not every installation */
    sprintf(cut, "More than %d Windows installations were found: only the first %d are listed.",
            MAXWIN, MAXWIN);
    memset(take, 1, sizeof(take));
    scrd_flush_keys();
    for (;;) {
        for (i = 0; i < nwins; i++) {
            sprintf(near_label[i], "%-24.40s %.20s", wins[i].dir, win_name(&wins[i]));
            rows[i].mark = take[i] ? 'x' : ' ';
            rows[i].label = near_label[i];
            rows[i].desc = strlen(wins[i].dir) > 40 ? wins[i].dir : 0;
        }
        k = scr_menu("Choose the Windows to set up", 0, rows, nwins, &cur,
                     "With none selected, only the DOS driver is set up.",
                     wins_cut ? cut : 0);
        if (k == SCR_NEXT)
            break;
        if (k == SCR_QUIT) {
            ui_quit = 1;
            return 0;
        }
        take[k] = !take[k];
    }
    return win_take(wins, &nwins, take);
}

/* setup_parts' answer from a list: parts_before marked, as Enter keeps it */
static void ui_parts(const char *const *name)
{
    static const char *const about[PART_COUNT] = {
        "USB serial adapters as COM ports.",
        "USB sound cards and MIDI devices.",
        "USB cameras, for programs that use the camera interface.",
        "Devices behind a Thunderbolt or USB4 port or dock.",
        "Lets other programs transfer to and from USB devices.",
        "USB Bluetooth adapters, for BTWIN in Windows."
    };
    struct scr_row rows[PART_COUNT];
    unsigned m = parts_before;
    int i, k, cur = 0;

    scrd_flush_keys();
    for (;;) {
        for (i = 0; i < PART_COUNT; i++) {
            rows[i].mark = m & (1u << i) ? 'x' : ' ';
            rows[i].label = name[i];
            rows[i].desc = about[i];
        }
        k = scr_menu("Choose the optional parts", "Keyboards, mice, disks and CD drives are always loaded.",
                     rows, PART_COUNT, &cur, 0, 0);
        if (k == SCR_NEXT)
            break;
        if (k == SCR_QUIT) {
            ui_quit = 1;
            return;
        }
        m ^= 1u << k;
    }
    parts_mask = m;
    parts_set = 1;
}

/* the drive for the start disk's maker: 0 to leave it */
static int ui_drive(char *line)
{
    const char *below = "RDCUMKB.EXE then runs in plain text and Setup comes back afterwards.";

    for (;;) {
        if (!scr_input(0, "The drive to make it on (for example A:), or nothing to leave it:", below,
                       line, 8) || !line[0])
            return 0;
        if (isalpha((unsigned char)line[0]) && line[1] == ':' && !line[2])
            return 1;
        below = "Please give a drive letter and a colon.";
    }
}

/* one more step of the changes on the screen */
static void ui_next(void)
{
    if (scr_active())
        scr_progress("Setup is installing. Do not turn off the computer.", 0, ui_run,
                     ++ui_step, ui_total);
}
#define UI_NEXT() ui_next()
#else
#define UI_NEXT()
#endif

static int setup_main(int argc, char **argv)
{
    char dir[PMAX] = "", win[PMAX] = "";
    static char __far opts[LMAX];
    char cfg[PMAX], fd[PMAX], src[PMAX];
    void (__interrupt __far *previous)(void);
    int i, useropts = 0, nowin = 0, allwin = 0, status = 1, ready = 0, wapi = 0, show = 0;
    int vxd_after_o = 0, take = 0;

    opts[0] = 0;
    set_args = argv + 1;
    set_count = 0;
    /* PATH and CHAIN can name a removable drive with no disk. */
    previous = _dos_getvect(0x24);
    _harderr(critical_error);
    bootdrv = setup_start();
    freedos = setup_freedos();
    for (i = 1; i < argc; i++) {
        char *a = argv[i];
        if (a[0] == '/' || a[0] == '-') {
            if (!stricmp(a + 1, "O")) {
                for (i++; i < argc; i++) {
                    if (strlen(opts) + strlen(argv[i]) + 2 > sizeof(opts)) {
                        setup_usage();
                        goto start_done;
                    }
                    /* one list for every configuration: the selector is each one's own
                       (record 0048, section 10.4) */
                    if (pkg_vxd_words(argv[i], NULL, 0, NULL) > 0) {
                        vxd_after_o = 1;
                        break;
                    }
                    if (opts[0])
                        strcat(opts, " ");
                    strcat(opts, argv[i]);
                }
                useropts = 1;
                break;
            } else if (!strnicmp(a + 1, "SET:", 4)) {
                /* Keep the original argument, including spaces and further equals signs. */
                set_args[set_count++] = a + 5;
            } else if (!strnicmp(a + 1, "PARTS:", 6)) {
                if (parts_list(a + 7, &parts_mask)) {
                    setup_usage();
                    goto start_done;
                }
                parts_set = 1;
            } else if (!strnicmp(a + 1, "W:", 2) && a[3] && strlen(a + 3) < PMAX) {
                strcpy(win, a + 3);
                strip_slash(win);
            } else if (!stricmp(a + 1, "SHOW")) {
                show = 1;
            } else if (!stricmp(a + 1, "NOWIN")) {
                nowin = 1;
            } else if (!stricmp(a + 1, "ALL")) {
                allwin = 1;
            } else if (!stricmp(a + 1, "DOS")) {
                dosdrv = 1;
            } else if (!stricmp(a + 1, "STD")) {
                std_mode = 1;
            } else if (!stricmp(a + 1, "WAPI")) {
                wapi = 1;
            } else if (!stricmp(a + 1, "COMM")) {
                comm_mode = 1;
            } else if (!stricmp(a + 1, "Y")) {
                setup_yes = 1;
            } else if (!stricmp(a + 1, "CHOICES")) {
                /* the file has every answer: no other switch beside it */
                if (argc != 2) {
                    setup_usage();
                    goto start_done;
                }
                take = 1;
            } else if (!stricmp(a + 1, "Q")) {
                ed_quiet = 1;
            } else if (!stricmp(a + 1, "PLAIN")) {
                plain_text = 1;
            } else {
                setup_usage();
                status = a[1] == '?' ? 0 : 1;
                goto start_done;
            }
        } else if (!dir[0] && strlen(a) < PMAX) {
            strcpy(dir, a);
        } else {
            setup_usage();
            goto start_done;
        }
    }
    /* The order of a run (record 0048, section 10.2): the arguments (1), Windows (2),
       /SHOW (3), the refusals before recovery (4), recovery (5), the rest of the
       preflight (6), the changes (7). */
    say(PKG " setup\n\n");
    if (vxd_after_o) {
        printf("/WINVXD: is not taken after /O: each configuration's line keeps its own.\n");
        goto start_done;
    }
    if (setup_validate_pairs())
        goto start_done;
    if (windows_running()) {
        printf("Please exit Windows (or the task switcher) and run " INSTEXE " from DOS.\n");
        status = 2;
        goto start_done;
    }
    comm_fullpath = truename;
    full_name(win);
    if (show) {
        status = setup_show(dir);
        goto start_done;
    }
#ifdef RDC_SCREENS
    /* /CHOICES, /Y, /Q and redirected input or output keep the plain text */
    if (!take && !setup_yes && !ed_quiet && !plain_text && setup_console() && handle_console(1) &&
        ui_start() && ui_quit) {
        printf("Nothing changed.\n");
        goto start_done;
    }
#endif
    if (take) {
        chosen = calloc(1, sizeof(*chosen));
        if (!chosen || setup_take(argv[0], dir))
            goto start_done;
        nowin = nwins == 0;
        wapi = chosen->wapi;
        if (chosen->parts[0]) {
            if (parts_list(chosen->parts, &parts_mask)) {
                printf("The choices from SETUP.EXE are damaged. Nothing changed.\n");
                goto start_done;
            }
            parts_set = 1;
        }
    } else if (!nowin) {
        if (win_select(win, win[0] || allwin || setup_yes))
            goto start_done;
        if (wins_cut && !win[0]) {
            if (setup_yes) {
                printf("More than %d Windows installations were found, so the list is incomplete:\n"
                       "nothing changed. Name one with /W:windir, or run without /Y.\n", MAXWIN);
                status = SETUP_STOPPED;
                goto start_done;
            }
            printf("More than %d Windows installations were found: only the first %d are listed.\n",
                   MAXWIN, MAXWIN);
        }
        if (!nwins && win[0]) {
            printf("No Windows installation was found in %s.\n", win);
            goto start_done;
        }
        if (!nwins) {
            /* plain DOS: the DOS driver alone */
            say("No Windows installation found: the DOS driver only (/W:<windows directory> adds Windows).\n");
            nowin = 1;
        } else if (!win[0] && !allwin && !setup_yes && setup_console() && !win_choose()) {
            say("No Windows chosen: the DOS driver only.\n");
            nowin = 1;
        }
#ifdef RDC_SCREENS
        if (ui_quit) {
            printf("Nothing changed.\n");
            goto start_done;
        }
#endif
    }
    setup_boot_path(cfg, "CONFIG.SYS");
    setup_boot_path(fd, "FDCONFIG.SYS");
    status = setup_check(cfg, fd, wins, nowin ? 0 : nwins, stdout);
    if (!status) {
        own_dir(src, argv[0]);
        if (comm_mode) {
            char driver[PMAX], helper[PMAX];
            const char *pair[COMM_FILES];

            pair[COMM_DRIVER] = driver;
            pair[COMM_HELPER] = helper;
            if (!path_join(driver, src, COMMDRV) || !path_join(helper, src, COMMHELP) ||
                comm_sources_ready(pair))
                status = 1;
        }
    }
    ready = status == 0;

start_done:
    _dos_setvect(0x24, previous);
#ifdef RDC_SCREENS
    if (scr_active())
        scrd_hook_critical();
#endif
    if (!ready)
        return status;
    if (recover())
        return 1;
    boot_target(cfg, "CONFIG.SYS", "FDCONFIG.SYS");
    status = setup_preflight(dir, nowin);
    if (status)
        return status;
    return setup_install(src, cfg, dir, useropts ? opts : NULL, nowin, wapi);
}

static STATE *setup_st;         /* the state the preflight read; the changes write it */
static int setup_legacy;        /* an installation from before versions were recorded */

/* the images the driver's lines name after this run: 1 the 3.1x one, 2 the 3.0 one */
static int enh_mask;
static int enh_novxd;           /* a configuration starts Windows without the driver */

/* 1 where this run sets w up for 386 enhanced mode: its image's row open and the image named
   on a driver line (records 0048, section 3.6, and 0010, section 19) */
static int enh_for(const struct winst *w)
{
    return !IS9X(w) && ((w->ver == WV_31 && pkg_gate_31 && (enh_mask & 1)) ||
                        (w->ver == WV_30 && pkg_gate_30 && (enh_mask & 2)));
}

static int wfw_clean(const struct winst *w);
static int enh_mouse(const struct winst *w);
static int enh_sound(const struct winst *w);
static char img_src[PMAX];      /* the folder the enhanced mode images are copied from */

/* the Bluetooth part of this run (record 0055): as the settings file and the switches leave
   it once written, before that as asked, else as the installation there is has it */
static int parts_known;
static unsigned parts_final;

static int bt_chosen(void)
{
    return ((parts_known ? parts_final : parts_set ? parts_mask : parts_before) & PART_BT) != 0;
}

/* the camera part, the same way */
static int cam_chosen(void)
{
    return ((parts_known ? parts_final : parts_set ? parts_mask : parts_before) & PART_CAM) != 0;
}

/* 1 where w's SYSTEM.INI holds the bridge's line or its mark */
static int bt_line_in(const struct winst *w)
{
    char f[PMAX];
    TEXT *t;
    int there;

    if (w->ver < WV_30 || IS9X(w) || !path_join(f, w->dir, "SYSTEM.INI"))
        return 0;
    t = t_new();
    there = !t_load(t, f) && bt_named(t);
    t_free(t);
    return there;
}

/* a Windows installation Setup edits, and so records (record 0048, section 10.1) */
static int setup_records(const struct winst *w)
{
    return w->ver >= WV_30 && !IS9X(w) &&
           (!wfw_clean(w) || enh_mouse(w) || enh_sound(w) || (enh_for(w) && bt_chosen()));
}

/* the state in from, where there is one, joined to this run's of dir (setup_moved) */
static int setup_join(const char *dir, const char *from)
{
    char path[PMAX];
    STATE *old;
    int i, r, legacy;

    if (!stricmp(from, dir) || !path_join(path, from, STFILE) || !comm_file_state(path))
        return 0;
    old = st_new();
    r = st_check(from, old, &legacy);
    /* what a list names and no longer holds anything of the package takes no place in the joined
       one; each by its own state */
    st_curpath[0] = 0;
    st_cur = setup_st;
    st_prune(setup_st, win_pending);
    st_cur = old;
    if (!r)
        st_prune(old, win_pending);
    st_cur = setup_st;
    /* the group each Windows has now was asked for by from's Setup: dir's record is an older one's */
    for (i = 0; !r && i < old->nwin; i++)
        st_unset(setup_st, STS_GROUPS, old->win[i]);
    if (!r && st_merge(setup_st, old)) {
        printf("%s and %s record more than one installation can hold: nothing changed.\n"
               "Run RDCUUNI in %s first.\n", from, dir, from);
        r = 1;
    }
    st_free(old);
    return r;
}

/* the state of an installation in another folder, which the driver's line names: the line is about
   to name dir, so its installations and records join dir's, or the uninstaller would not find
   them. 0, or the exit code of a refusal (said) */
static int setup_moved(const char *dir)
{
    static const char *const files[] = { "CONFIG.SYS", "FDCONFIG.SYS" };
    char path[PMAX], driver[PMAX], from[PMAX];
    TEXT *t;
    int i, k, r = 0;

    for (k = 0; k < 2 && !r; k++) {
        setup_boot_path(path, files[k]);
        t = t_new();
        if (t_load(t, path))
            t->n = 0;
        for (i = 0; i < t->n && !r; i++) {
            if (!dev_line(t->l[i], SYSFILE, driver, NULL))
                continue;
            boot_path(path, driver, bootdrv);
            if (*path) {
                dir_of(from, path);
                r = setup_join(dir, from);
            }
        }
        t_free(t);
    }
    if (r || !path_join(path, dir, STFILE) || comm_file_state(path))
        return r;
    /* a first installation into dir: the default folder's too, which the line named before it
       was taken out by hand */
    sprintf(from, "%c:\\RDCUSB", bootdrv);
    return setup_join(dir, from);
}

/* the installation folder's longest name, with room for the names below it; the host test runs
   in a work folder of any length */
#ifndef SETUP_DIRMAX
#define SETUP_DIRMAX 60
#endif

/* the rest of the preflight, after recovery (record 0048, section 10.2, step 6): the
   folder, the state and version test, the in-memory pruning of the recorded Windows
   installations and the limit of their list; nothing of the run is written */
static int setup_preflight(char *dir, int nowin)
{
    char to[PMAX];
    const char *add[MAXWIN];
    int i, n = 0, r;

    if (!dir[0])
        sprintf(dir, "%c:\\RDCUSB", bootdrv);
    if (truename(dir, to)) {
        printf("Invalid directory: %s\n", dir);
        return 1;
    }
    strcpy(dir, to);
    /* a root: its line would hold a doubled separator that the uninstaller cannot follow */
    if (strlen(dir) <= 3) {
        printf("Invalid directory: %s\n", dir);
        return 1;
    }
    if (strlen(dir) > SETUP_DIRMAX) {
        printf("Directory name too long: %s\n", dir);
        return 1;
    }
    if (!setup_st)
        setup_st = st_new();
    r = st_check(dir, setup_st, &setup_legacy);
    if (!r)
        r = setup_moved(dir);
    if (r)
        return r;
    /* the run's state, kept in memory until the first change writes it (section 10.1) */
    st_cur = setup_st;
    st_curpath[0] = 0;
    st_prune(setup_st, win_pending);
    st_tries_out(setup_st);
    for (i = 0; !nowin && i < nwins; i++)
        if (setup_records(&wins[i]))
            add[n++] = wins[i].dir;
    if (setup_st->nwin + st_new_count(setup_st, add, n) > ST_MAXWIN) {
        printf("Setup records at most %d Windows installations, and these are recorded:\n",
               ST_MAXWIN);
        for (i = 0; i < setup_st->nwin; i++)
            printf("  %s\n", setup_st->win[i]);
        printf("Nothing changed. Remove the package from one with RDCUUNI /W:windir first.\n");
        return 1;
    }
    setup_st->ver[0] = RDCU_PKG_V1;
    setup_st->ver[1] = RDCU_PKG_V2;
    setup_st->ver[2] = RDCU_PKG_V3;
    setup_st->ver[3] = RDCU_PKG_V4;
    return 0;
}

#endif

#if !defined(UNINST) && !defined(RDCU_UNINST_MODEL) && !defined(RDCU_RUN_MODEL)
#include "../dos/rdcuikey.h"

static int cd_on;               /* RDCUCD.SYS's line written after the driver's */
static int cfg_wrote;           /* CONFIG.SYS's lines of the driver written by this run */
static int ld_wrote;            /* LASTDRIVE=Z added by this run */

/* 1 where a line of cfg loads the driver */
static int cfg_has_driver(const char *cfg)
{
    char driver[PMAX];
    TEXT *t = t_new();
    int i, r = 0;

    if (!t_load(t, cfg))
        for (i = 0; i < t->n && !r; i++)
            r = driver_line(t->l[i], SYSFILE, driver);
    t_free(t);
    return r;
}

/* 1 where a driver line of cfg names a file that is not there */
static int cfg_driver_gone(const char *cfg)
{
    char driver[PMAX], whole[PMAX];
    TEXT *t = t_new();
    FILE *f;
    int i, r = 0;

    if (!t_load(t, cfg))
        for (i = 0; i < t->n && !r; i++) {
            if (driver_line(t->l[i], SYSFILE, driver)) {
                boot_path(whole, driver, bootdrv);
                if (!whole[0])
                    continue;
                if ((f = fopen(whole, "rb")) != NULL)
                    fclose(f);
                else
                    r = 1;
            }
        }
    t_free(t);
    return r;
}
static int ld_have;             /* the letter of a LASTDRIVE line there, else 0 */
static int reserve_drives;      /* fixed next-boot reservation, or 0 for automatic */

static const struct ini_switch dos_switches[] = {
    { "NOINI", NULL, "0", 0 },
    { "R:", "RdcUsbDosReserveDrives", NULL, 0 },
    { "SPEED:", "RdcUsbDosPointerSpeed", NULL, 0 },
    { "POOL:", "RdcUsbDosPoolKB", NULL, 0 },
    { "XFERPOOL:", "RdcUsbDosXferPoolKB", NULL, 0 },
    { "COM:", "RdcUsbDosComBase", NULL, 0 },
    { "HC:", "RdcUsbDosControllers", NULL, 0 },
    { "NOHC:", "RdcUsbDosSkipControllers", NULL, 0 },
    { "XHCITO:", "RdcUsbXhciCommandTimeoutMs", NULL, 0 },
    { "XPALIGN:", "RdcUsbXhciPacketAlign", NULL, 0 },
    { "XDBREAD:", "RdcUsbXhciDoorbellReadback", NULL, 0 },
    { "RTC", "RdcUsbDosRtc", "1", 0 },
    { "RTC:A", "RdcUsbDosRtc", "1", 0 },
    { "RTC:C", "RdcUsbDosRtc", "2", 0 },
    { "NORTC", "RdcUsbDosRtc", "0", 0 },
    { "WINVXD:", "RdcUsbDosWinVxd", NULL, 0 },
    { "D", "RdcUsbDebugLevel", "3", 0 },
    { "MULTITT", "RdcUsbHubMultiTt", "1", 0 },
    { "IRQ", "RdcUsbUseInterrupts", "1", 0 },
    { "POLL", "RdcUsbUseInterrupts", "0", 0 },
    { "NOUHCI", "RdcUsbDisableControllers", NULL, 1 },
    { "NOOHCI", "RdcUsbDisableControllers", NULL, 2 },
    { "NOEHCI", "RdcUsbDisableControllers", NULL, 4 },
    { "NOXHCI", "RdcUsbDisableControllers", NULL, 8 },
    { "NOHID", "RdcUsbDosNoHid", "1", 0 },
    { "NOKBC", "RdcUsbDosNoKbc", "1", 0 },
    { "NOMSC", "RdcUsbDosNoMsc", "1", 0 },
    { "NOSER", "RdcUsbDosNoSerial", "1", 0 },
    { "NOSND", "RdcUsbDosNoSound", "1", 0 },
    { "NOCAM", "RdcUsbDosNoCamera", "1", 0 },
    { "NOXFER", "RdcUsbDosNoXfer", "1", 0 },
    { "NOBT", "RdcUsbDosNoBt", "1", 0 },
    { "NOROUTE", "RdcUsbDosNoRoute", "1", 0 },
    { "NOTB", "RdcUsbDosNoTb", "1", 0 },
    { "NOTBPCIE", "RdcUsbDosNoTbPcie", "1", 0 },
    { "NOTBUSB", "RdcUsbDosNoTbUsb", "1", 0 },
    { "PCIHP", "RdcUsbDosPciHotplug", "1", 0 },
    { "NORTCCHK", "RdcUsbDosNoRtcCheck", "1", 0 },
    { "NOVXD", "RdcUsbDosNoVxd", "1", 0 },
    { "WIN", "RdcUsbDosWin", "1", 0 },
    { "Q", "RdcUsbDosQuiet", "1", 0 },
    { "V", "RdcUsbDosVerbose", "1", 0 },
    { "COM1", "RdcUsbDosLogCom1", "1", 0 },
    { "S", "RdcUsbDosLogScreen", "1", 0 },
    { NULL, NULL, NULL, 0 }
};

/* n[0] the configurations that load the driver without /NOVXD, n[1] those with it */
static void novxd_count(void *arg, const char *name, const char *opts)
{
    (void)name;
    ((int *)arg)[pkg_has_switch(opts, "NOVXD") != 0]++;
}

static int setup_ini(const char *jn, const char *pkg, const char *dir,
                     const char *opts, const char *cfg, int cd)
{
    static const struct ini_switch skip_noini[] = {
        { "NOINI", NULL, NULL, 0 },
        { NULL, NULL, NULL, 0 }
    };
    static char __far tail[LMAX];
    char from[PMAX], path[PMAX], pairbuf[64];
    const char *pair, *mask = "RdcUsbDisableControllers";
    TEXT *sample = t_new(), *t = t_new(), *pairs = t_new(), *config = NULL;
    int i, had, n, replace_at = 0, duplicates = 0, bad = 1;
    int cfg_change = 0, fresh = 0, letter = 0, written = 0, skipped = 0;
    unsigned long before, units, bits;

    cd_on = ld_have = reserve_drives = cfg_wrote = 0;
    ld_wrote = 0;
    tail[0] = 0;
    if (!path_join(from, pkg, DOSINI) || !path_join(path, dir, DOSINI))
        goto done;
    if (cfg) {
        say("Updating %s\n", cfg);
        config = t_new();
        if (t_load(config, cfg) < 0)
            goto done;
        cfg_cd_carry(NULL);
        if (cfg_fdos) {
            /* an earlier install wrote CONFIG.SYS, which FreeDOS leaves unread:
               the switches of its lines go on */
            TEXT *u = t_new();
            char usual[PMAX];
            int have = cfg_tail(config, tail);
            setup_boot_path(usual, "CONFIG.SYS");
            if (t_load(u, usual) == 0) {
                if (!have)
                    cfg_tail(u, tail);
                cfg_cd_carry(u);
            }
            t_free(u);
        } else
            cfg_tail(config, tail);
        if (!cfg_fdos) {
            /* where the configurations differ in /NOVXD, each line keeps its own and no
               setting takes it to the others */
            static const struct ini_switch skip_novxd[] = {
                { "NOVXD", NULL, NULL, 0 },
                { NULL, NULL, NULL, 0 }
            };
            int n_novxd[2] = { 0, 0 };
            cfg_each(config, novxd_count, n_novxd);
            if (n_novxd[0] && n_novxd[1])
                ini_move_switches(tail, skip_novxd, pairs, 0);
        }
    }
    {
        TEXT *probe = t_new(), *junk = t_new();
        int n_moved = 0;
        if (ini_load(probe, path) != INI_NOT_TEXT)
            n_moved = ini_move_switches(tail, part_switches, junk, 0);
        t_free(probe);
        t_free(junk);
        if (n_moved < 0)
            goto done;
    }
    if (opts) {
        char *comment = strchr(tail, ';');
        if (comment)
            *comment = 0;
        replace_at = strlen(tail) + 1;
        if (replace_at + strlen(opts) >= sizeof(tail))
            goto done;
        strcat(tail, " ");
        strcat(tail, opts);
    }
    had = ini_load(t, path);
    if (had == INI_NOT_TEXT) {
        printf("  " DOSINI " cannot be read as text. Leaving it unchanged.\n");
        snd_ini_unread = 1;
        skipped = set_count != 0;
        if (parts_set || parts_fresh) {
            printf("  The choice of parts was not saved: " DOSINI " cannot be read as text.\n");
            skipped = 1;
        }
        for (i = 0; i < set_count; i++)
            printf("  Skipped /SET:%s\n", set_args[i]);
        if (config) {
            ini_move_switches(tail, skip_noini, pairs, 0);
            printf("  Keeping driver switches on the DEVICE= line.\n");
        }
        goto boot_config;
    }
    if (had < 0 || ini_load(sample, from))
        goto done;
    if (had == 1) {
        if (ini_load(t, from))
            goto done;
    } else if (ini_add_blocks(t, sample))
        goto done;
    if (ini_move_switches(tail, dos_switches, pairs, replace_at) < 0)
        goto done;
    for (i = 0; i < pairs->n; i++) {
        pair = pairs->l[i];
        n = strlen(mask);
        if (!strnicmp(pair, mask, n) && pair[n] == '=') {
            if (ini_number_value(t, mask, &bits) && bits <= RDCU_INI_DISABLECONTROLLERS_MAX) {
                sprintf(pairbuf, "%s=%lu", mask, bits | strtoul(pair + n + 1, NULL, 10));
                if (ini_queue_pair(pairs, pairbuf))
                    goto done;
            }
        }
    }
    for (i = 0; i < set_count; i++)
        if (ini_queue_pair(pairs, set_args[i])) {
            printf("  Invalid setting: %s\n", set_args[i]);
            goto done;
        }
    /* The optional parts before the settings the user gave, which win. An installation
       there is keeps what it has; a new one loads what was chosen, and no part where
       nothing was. */
    if (had != INI_NOT_TEXT) {
        unsigned want = parts_implied(parts_set ? parts_mask : parts_before, std_mode, comm_mode,
                                      parts_wapi);
        if ((parts_fresh || want != parts_present(t)) && parts_write(t, sample, want, &written))
            goto done;
    }
    for (i = 0; i < pairs->n; i++) {
        pair = pairs->l[i];
        n = ini_apply_pair(t, sample, pair, &written);
        if (n < 0) {
            printf("  Invalid setting: %s\n", pair);
            goto done;
        }
        duplicates += n;
    }
boot_config:
    /* what the driver will read: the file as written, less the line's own switches. A file
       that cannot be read as text keeps no choice */
    parts_final = had == INI_NOT_TEXT
                      ? parts_implied(parts_set ? parts_mask : parts_before, std_mode, comm_mode,
                                      parts_wapi)
                      : parts_current(t, tail);
    /* the cameras as the driver takes them, so that no working camera program loses its
       item: out with /NOCAM, or where the file it reads says 1 and nothing else; in a
       file that is not text what it reads is not known, and they count as there */
    {
        unsigned long v;
        int off = had != INI_NOT_TEXT &&
                  (pkg_has_switch(tail, "NOCAM") ||
                   (!pkg_has_switch(tail, "NOINI") &&
                    ini_number_value(t, "RdcUsbDosNoCamera", &v) && v == 1));

        parts_final = off ? parts_final & ~PART_CAM : parts_final | PART_CAM;
    }
    parts_known = 1;
    if (config) {
        before = t_sum(config);
        rtrim(tail);
        n = cfg_add(config, dir, skipws(tail));
        if (n == CFG_NOXMS || n == CFG_NOPLACE || n == CFG_LIMIT) {
            /* no line can be written: the settings are saved all the same */
            say("  %s is as it was\n", cfg);
            t_free(config);
            config = NULL;
            cd = 0;
            if (opts && *skipws(tail))
                warn("no line is written, so these switches are not saved: %s", skipws(tail));
        } else {
            if (n < 0)
                goto done;
            fresh = n == 0;
            if (cd) {
                unsigned long sum;
                n = cfg_cd(config, dir);
                sum = t_sum(config);
                if (n < 0 || (letter = cfg_lastdrive(config)) < 0)
                    goto done;
                ld_wrote = t_sum(config) != sum;
                fresh = fresh && !n;
            }
            cfg_change = t_sum(config) != before;
        }
    }
    if (ini_save_config(jn, path, had == INI_NOT_TEXT ? NULL : t, had == 0,
                        cfg, cfg_change ? config : NULL, fresh))
        goto done;
    if (cfg_change)
        lg("edited %s", cfg);
    cfg_wrote = config != NULL;
    if (ld_wrote)
        st_lastdrive(jn, cfg);
    if (had != INI_NOT_TEXT && (had == 1 || written || duplicates))
        lg("edited %s", path);
    units = opt_units(tail);
    if (!units && had != INI_NOT_TEXT && ini_number_value(t, "RdcUsbDosReserveDrives", &units)) {
        if (units < RDCU_INI_DOSRESERVEDRIVES_MIN)
            units = RDCU_INI_DOSRESERVEDRIVES_MIN;
        if (units > RDCU_INI_DOSRESERVEDRIVES_MAX)
            units = RDCU_INI_DOSRESERVEDRIVES_MAX;
    }
    reserve_drives = (int)units;
    cd_on = cd;
    ld_have = letter;
    if (duplicates)
        say("  %d earlier setting line(s) commented out in " DOSINI "\n", duplicates);
    if (written)
        say("Setup: %d settings were written to " DOSINI "\n", written);
    bad = 0;
done:
    if (bad)
        printf("  Cannot update " DOSINI " and boot configuration.\n");
    if (config)
        t_free(config);
    t_free(t);
    t_free(sample);
    t_free(pairs);
    return bad || skipped;
}

static int setup_comm_prepare(TEXT *t, const char *win, const char *path,
                              const char *const *src, const char *const *dst)
{
    int r = comm_prepare(t, win, src, dst);

    if (r < 0) {
        if (r != COMM_PREP_REPORTED)
            printf("  %s is too long: left as it was\n", path);
        return -1;
    }
    return r;
}

static int setup_cd_letter(int first, int loaded_units, int *last)
{
    int units = reserve_drives ? reserve_drives : loaded_units;
    if (!units)
        units = RDCU_INI_DOSRESERVEDRIVES_DEFAULT;
    *last = 'A' + first + units - 1;
    return first + units < 26 ? 'A' + first + units : 0;
}

#endif

#ifndef RDCU_SETUP_MODEL
#ifndef RDCU_UNINST_MODEL
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <direct.h>
#include <io.h>
#include <process.h>
#include <conio.h>
#include <signal.h>
#include "rdcuedit.h"
#include "rdcuwins.h"
#include "rdcuscan.h"
#include "../include/rdcuapi.h"
#include "rdcupkg.h"
#if !defined(UNINST) && !defined(RDCU_RUN_MODEL)
#include "rdcumem.h"            /* the build's resident sizes (scripts/gen-memfig.py) */
#endif

#define BAKEXT   "RDU"
#define UNINEXE  "RDCUUNI.EXE"
#define MKBEXE   "RDCUMKB.EXE"  /* makes the start floppy or partition (design record 0017, section 9) */

/* package files; 'need' marks the ones the installer cannot do without. Each name must also be
   in tx_name_ok's list (rdcuedit.c), or a journal that names it is refused at recovery;
   tests/installer/insttest.c holds the two lists together */
static const struct { const char *name; int need; } pkgfiles[] = {
    { "RDCUDOS.SYS", 1 }, { "RDCUCORE.BIN", 1 }, { "RDCUCD.SYS", 0 }, { "RDCUMOUS.DRV", 0 },
    { "RDCUWHL.EXE", 0 }, { "RDCUSND.DRV", 0 }, { "RDCUBEEP.DRV", 0 }, { "RDCUMIX.EXE", 0 },
    { "RDCUATST.EXE", 0 }, { "RDCUCAM.EXE", 0 }, { "RDCUSND.VOL", 0 },
    { "RDCUTRDO.EXE", 0 }, { "RDCUBNCH.EXE", 0 }, { "RDCUXFER.EXE", 0 },
    { "RDCUSERP.EXE", 0 }, { GRPEXE, 0 },
    /* the Trees (records 0024 and 0043) and Windows Setup's mouse file (record 0006,
       section 11), task 4.15 */
    { TREE16, 0 }, { "RDCUTR12.EXE", 0 }, { "RDCUTRFS.EXE", 0 }, { "OEMSETUP.INF", 0 },
    { MKBEXE, 0 }, { "RDCUBOOT.BIN", 0 }, { INSTEXE, 0 }, { UNINEXE, 1 },
    { WAPICOM, 0 }, { DOSINI, 1 },
    /* the enhanced mode images, from the download's WIN1-3 or beside Setup (record 0048,
       section 10.4) */
#if PKG_HAS_ENH
    { PKG_IMG_ENH, 0 },
#endif
#if PKG_HAS_W30
    { PKG_IMG_W30, 0 },
#endif
    /* the images with the bridge and its VxD (record 0054), where the download has them */
#if PKG_HAS_ENH
    { "RDCUENHB.386", 0 },
#endif
#if PKG_HAS_W30
    { "RDCUW30B.386", 0 },
#endif
#if PKG_HAS_BT
    { PKG_BT_VXD, 0 },
#endif
    { NULL, 0 }
};
#define NPKG (sizeof(pkgfiles) / sizeof(pkgfiles[0]) - 1)
typedef char pkg_fits_journal[NPKG <= TXMAX ? 1 : -1];

#ifdef UNINST
/* defined below, where the uninstaller's model has them too */
static const char *const *package_names(void);
static int un_log_new;
#endif

#ifdef UNINST
static char bootdrv = 'C';
#endif
static int warnings;
static char journal[16];        /* the run's journal at the boot drive's root, RDCUTX.LOG */

static void strip_slash(char *p)
{
    int n = strlen(p);
    if (n > 3 && p[n - 1] == '\\')
        p[n - 1] = 0;
}

/* dir and name joined into out, a PMAX buffer: 1, or 0 with out left empty where they
   do not fit */
static int join(char *out, const char *dir, const char *name)
{
    return path_join(out, dir, name);
}

void warn(const char *msg, const char *arg)
{
    printf("  WARNING: ");
    printf(msg, arg);
    printf("\n");
    warnings++;
}

/* ---------------------------------------------------------------- DOS */

static int exists(const char *path)
{
    unsigned a;
    return _dos_getfileattr(path, &a) == 0 && !(a & _A_SUBDIR);
}

/* 1 where nothing of the package is in this Windows for Workgroups 3.11, which Setup writes
   into for 386 enhanced mode alone */
static int wfw_clean(const struct winst *w)
{
    char f[PMAX];

    if (!w->wfw || (join(f, w->dir, "SYSTEM\\RDCUMOUS.DRV") && exists(f)))
        return 0;
    if (join(f, w->dir, "RDCUSB.GRP") && exists(f))
        return 0;
    /* the file gone, SYSTEM.INI can still name it, or keep the value Setup saved */
    if (join(f, w->dir, "SYSTEM.INI")) {
        static char val[LMAX];
        TEXT *t = t_new();
        int ours = 0, saved = 0, r;

        if (!t_load(t, f)) {
            saved = ini_find(t, OWNSEC, "RdcUsbOldMouse", val) >= 0 || bt_named(t);
            ours = ini_find(t, "boot", "mouse.drv", val) >= 0 && !stricmp(val, "RDCUMOUS.DRV");
            ours |= snd_ours(t);
        }
        t_free(t);
        t = t_new();
        /* the saved value and WIN.INI's marks count only where the removal can edit WIN.INI:
           one it cannot must not be held for them */
        r = join(f, w->dir, "WIN.INI") ? t_load_marked(t, f) : -1;
        if (r != INI_NOT_TEXT) {
            ours |= saved;
            if (!r) {
                int i;
                /* a request or wheel section of the package still to be taken out */
                for (i = 0; i < t->n; i++)
                    if (!strnicmp(skipws(t->l[i]), "[RdcUsb", 7))
                        ours = 1;
                if (ini_find(t, "windows", "load", val) >= 0)
                    ours |= strstr(strupr(val), "RDCUWHL") != NULL;
                if (ini_find(t, "windows", "run", val) >= 0)
                    ours |= strstr(strupr(val), "RDCUGRP") != NULL;
            }
        }
        t_free(t);
        return !ours;
    }
    return 1;
}

#ifndef UNINST
static int isdir(const char *path)
{
    unsigned a;
    if (strlen(path) == 2 && path[1] == ':')
        return 1;
    if (strlen(path) == 3 && path[2] == '\\')
        return 1;
    return _dos_getfileattr(path, &a) == 0 && (a & _A_SUBDIR);
}
#endif

/* canonical upper-case full path (INT 21h AH=60h); the path need not exist */
static int truename(const char *in, char *out)
{
    union REGS r;
    struct SREGS s;
    char buf[PMAX], room[PMAX + 1], *name = room + 1;
    if (strlen(in) >= PMAX)
        return -1;
    /* FreeDOS reads the byte before a name that begins with ".": where that is a ".",
       it answers for "..". A NUL stands before the name it is given */
    room[0] = 0;
    strcpy(name, in);
    segread(&s);
    r.h.ah = 0x60;
    s.ds = FP_SEG((void __far *)name);
    r.x.si = FP_OFF((void __far *)name);
    s.es = FP_SEG((void __far *)buf);
    r.x.di = FP_OFF((void __far *)buf);
    intdosx(&r, &r, &s);
    if (r.x.cflag)
        return -1;
    strcpy(out, buf);
    strip_slash(out);
    return 0;
}

/* ASSIGN is resident: a drive letter is not the drive it was, and TRUENAME need not say so */
static int assigned(void)
{
    union REGS r;
    r.x.ax = 0x0600;
    int86(0x2F, &r, &r);
    return r.h.al == 0xFF;
}

/* dir, as DOS names it, on its own drive: 1 with dir canonical */
static int dir_here(char *dir)
{
    char full[PMAX];
    if (assigned() || truename(dir, full) || !dir_local(dir, full))
        return 0;
    strcpy(dir, full);
    return 1;
}

/* writes the dirty DOS buffers and the SMARTDRV cache, so that the changes survive a
   reset or power-off right after setup */
static void flush_disks(void)
{
    union REGS r;
    r.x.ax = 0x4A10;
    r.x.bx = 0x0001;
    int86(0x2F, &r, &r);
    r.h.ah = 0x0D;
    int86(0x21, &r, &r);
}

static char boot_drive(void)
{
    union REGS r;
    r.x.ax = 0x3305;
    intdos(&r, &r);
    if (r.h.al == 0xFF || r.h.dl < 1 || r.h.dl > 26)
        return 'C';
    return (char)('A' + r.h.dl - 1);
}

/* Windows (enhanced, standard or real mode, a DOS box of Windows 95, 98 or ME) or a task
   switcher is running */
static int windows_running(void)
{
    union REGS r;
    r.x.ax = 0x1600;
    int86(0x2F, &r, &r);
    if (r.h.al != 0x00 && r.h.al != 0x80)
        return 1;
    r.x.ax = 0x4680;
    int86(0x2F, &r, &r);
    return r.x.ax == 0;
}

/* MS-DOS 7.x: the DOS of Windows 95/98 (Windows ME has no CONFIG.SYS at all) */
static int dos7(void)
{
    union REGS r;
    r.h.ah = 0x30;
    r.h.al = 0;
    int86(0x21, &r, &r);
    return r.h.al >= 7;
}

/* Windows 95/98/ME installed: MS-DOS 7 / 8 whose MSDOS.SYS names a Windows directory with
   SYSTEM\VMM32.VXD in it. Plain MS-DOS 7.x / 8.0 (with or without Windows 3.x) and FreeDOS:
   the DOS drivers go to CONFIG.SYS like on MS-DOS 6. Its Windows directory is kept in w9dir
   (IOS.INI's [SafeList], design record 0009, section 4.2). Both programs. */
static char w9dir[PMAX];

static int win9x_installed(void)
{
    static int known = -1;
    union REGS r;
    char f[16], line[160], vmm[200];
    FILE *fp;
    if (known >= 0) return known;
    known = 0;
    if (!dos7()) return 0;
    r.x.ax = 0x3000;
    int86(0x21, &r, &r);
    if (r.h.bh == 0xFD) return 0;                   /* FreeDOS */
    r.x.ax = 0x3305;
    int86(0x21, &r, &r);
    sprintf(f, "%c:\\MSDOS.SYS", 'A' + r.h.dl - 1);
    fp = fopen(f, "r");
    if (!fp) return 0;
    while (fgets(line, sizeof(line), fp)) {
        char *p = line, *e;
        while (*p == ' ' || *p == '\t') p++;
        if (strnicmp(p, "WinDir", 6)) continue;
        p += 6;
        while (*p == ' ' || *p == '\t') p++;
        if (*p++ != '=') continue;
        while (*p == ' ' || *p == '\t') p++;
        for (e = p; *e && *e != '\r' && *e != '\n' && *e != ' '; e++) ;
        *e = 0;
        if (!*p || strlen(p) > 150) continue;
        sprintf(vmm, "%s%sSYSTEM\\VMM32.VXD", p, p[strlen(p) - 1] == '\\' ? "" : "\\");
        if (exists(vmm)) {
            known = 1;
            /* as DOS's TRUENAME gives it, so that the journal's names of IOS.INI are ones
               name_ok takes back; none where that fails or leaves no room for \IOS.INI */
            if (truename(p, w9dir) || strlen(w9dir) > PMAX - 10)
                w9dir[0] = 0;
        }
        break;
    }
    fclose(fp);
    return known;
}

#if !defined(UNINST)
static int make_dir(const char *d)
{
    char tmp[PMAX];
    char *p;
    strcpy(tmp, d);
    for (p = tmp + 3; *p; p++) {
        if (*p == '\\') {
            *p = 0;
            mkdir(tmp);
            *p = '\\';
        }
    }
    mkdir(tmp);
    return isdir(tmp) ? 0 : -1;
}

#endif
static int copy_file(const char *src, const char *dst)
{
    /* Keep the copy buffer outside the DOS linker's 64 KB DGROUP. */
    static char __far buf[8192];
    FILE *i, *o;
    size_t n;
    unsigned d, t;
    int bad = 0;

    i = fopen(src, "rb");
    if (!i)
        return -1;
    /* dst is a staged name: made new, never over a file already there */
    o = f_create(dst);
    if (!o) {
        fclose(i);
        return -1;
    }
    while ((n = fread(buf, 1, sizeof(buf), i)) > 0)
        if (fwrite(buf, 1, n, o) != n) {
            bad = 1;
            break;
        }
    if (ferror(i))
        bad = 1;
    if (fflush(o))
        bad = 1;
    if (!_dos_getftime(fileno(i), &d, &t))
        _dos_setftime(fileno(o), d, t);
    fclose(i);
    if (fclose(o))
        bad = 1;
    if (bad)
        remove(dst);
    return bad ? -1 : 0;
}

#if defined(UNINST)
/* ExitWindowsExec can leave DOS in the folder of the uninstall item.
   DOS refuses to remove a drive's current directory, even when empty. */
static int remove_package_dir(const char *dir)
{
    char cwd[PMAX], path[PMAX], root[] = "C:\\";
    int drive, n = strlen(dir);

    if (n < 4 || n >= sizeof(path) || dir[1] != ':' ||
        (dir[2] != '\\' && dir[2] != '/'))
        return -1;
    drive = toupper((unsigned char)dir[0]) - 'A' + 1;
    if (drive < 1 || drive > 26)
        return -1;
    strcpy(path, dir);
    while (n > 3 && (path[n - 1] == '\\' || path[n - 1] == '/'))
        path[--n] = 0;
    if (n <= 3 || truename(path, path) || (n = strlen(path)) <= 3)
        return -1;
    drive = path[0] - 'A' + 1;
    if (drive < 1 || drive > 26 || path[1] != ':' || path[2] != '\\')
        return -1;
    if (rmdir(path) == 0)
        return 0;
    if (!_getdcwd(drive, cwd, sizeof(cwd)) || strnicmp(cwd, path, n) ||
        (cwd[n] && cwd[n] != '\\'))
        return -1;
    /* If removal succeeds, the root is the new working directory on this drive. */
    root[0] = path[0];
    if (chdir(root))
        return -1;
    if (rmdir(path) == 0)
        return 0;
    chdir(cwd);
    return -1;
}

#endif

/* ---------------------------------------------------------------- text files */

static void with_ext(char *out, const char *path, const char *ext)
{
    char *dot;
    strcpy(out, path);
    dot = strrchr(out, '.');
    if (!dot || dot < base(out))
        dot = out + strlen(out);
    sprintf(dot, ".%s", ext);
}

#ifndef UNINST
/* path replaced by PATH.$$$, already written and closed, through f_replace (design
   record 0009, section 4.4): its attributes cleared for the renames and given back */
static int replace_with(const char *path)
{
    unsigned attr = _A_NORMAL;
    int had = exists(path), r;

    if (had) {
        _dos_getfileattr(path, &attr);
        _dos_setfileattr(path, _A_NORMAL);
    }
    r = f_replace(journal, path);
    if (had)
        _dos_setfileattr(path, attr & (_A_RDONLY | _A_HIDDEN | _A_SYSTEM | _A_ARCH));
    return r;
}

/* writes path through a staged file, never deleting it first; the original is kept once
   as .RDU, its mark written before it, and never replaced: record 0048, section 10.3,
   replaces record 0009's refresh of a fresh file (fresh is no longer read) */
static int t_save(TEXT *t, const char *path, int fresh)
{
    char tmp[PMAX + 4], bak[PMAX + 4];
    FILE *f;
    int bad = 0, had, take = 0;

    (void)fresh;
    f_stage(tmp, path, "$$$");
    with_ext(bak, path, BAKEXT);
    had = exists(path);
    if (had && (take = st_original(journal, path)) < 0) {
        printf("  Cannot write %s\n", st_curpath);
        return -1;
    }
    if (had && take) {
        /* the first backup is the original file; later runs keep it. Staged under the
           kept original's own staged name, which f_put deletes only where it made it */
        if (f_put(path, bak, copy_file, replace_with)) {
            printf("  Cannot write backup %s\n", bak);
            return -1;
        }
        lg("kept original %s", bak);
    }
    f = f_create(tmp);
    if (!f) {
        printf("  Cannot create %s\n", tmp);
        return -1;
    }
    if (t_write(t, f))
        bad = 1;
    if (fclose(f))
        bad = 1;
    if (bad) {
        remove(tmp);
        printf("  Cannot write %s (disk full?); %s is as it was\n", tmp, path);
        return -1;
    }
    if (replace_with(path)) {
        printf("  Cannot replace %s; it is as it was\n", path);
        return -1;
    }
    lg("edited %s", path);
    /* the written bytes, after the edit and in a transaction of their own (section 10.3) */
    if (st_wrote(journal, path)) {
        printf("  Cannot write %s\n", st_curpath);
        return -1;
    }
    if (had)
        say("  %s updated (original: %s)\n", path, bak);
    else
        say("  %s created\n", path);
    return 0;
}

#endif

static unsigned attr_clear(const char *path)
{
    unsigned attr;
    if (_dos_getfileattr(path, &attr))
        return _A_ARCH;
    _dos_setfileattr(path, _A_NORMAL);
    return attr;
}

static int attr_read(const char *path, unsigned *attr)
{
    return _dos_getfileattr(path, attr) != 0;
}

static int attr_restore(const char *path, unsigned attr)
{
    return _dos_setfileattr(path, attr & (_A_RDONLY | _A_HIDDEN | _A_SYSTEM | _A_ARCH)) != 0;
}

/* 1, with a message, where a staged or rollback name of path is there, or, for a file whose
   original is kept as .RDU (kept), one of that kept original's: it is not this run's (an
   interrupted run's are recovered first), so the run does not start (design record 0009,
   section 4.4). f_derived gives every such name, so that no name this run stages under is
   one that was there before it */
static int stray(const char *path, int kept)
{
    static char n[4][PMAX + 4];
    unsigned attr, rc;
    int i, c, r = 0;
    c = f_derived(n, path, kept);
    for (i = 0; i < c; i++) {
        rc = _dos_getfileattr(n[i], &attr);
        if (!rc) {
            printf("%s is there and is not this program's: rename or delete it, then run again.\n", n[i]);
            r = 1;
        } else if (rc != 2 && rc != 3) {
            printf("Cannot look at %s.\n", n[i]);
            r = 1;
        }
    }
    return r;
}

/* a name the journal records: one this installer writes, and canonical as DOS gives it
   (drive, upper case, 8.3), so that no other file is named by it */
static int name_ok(const char *path)
{
    char full[PMAX];
    return !truename(path, full) && !strcmp(full, path) && tx_name_ok(full);
}

/* put back the files of an interrupted run before starting another transaction */
static int recover(void)
{
    static char fx[8][16];
    static const char *fixed[9];
    sprintf(journal, "%c:\\RDCUTX.LOG", bootdrv);
    sprintf(fx[0], "%c:\\CONFIG.SYS", bootdrv);
    sprintf(fx[1], "%c:\\AUTOEXEC.BAT", bootdrv);
    sprintf(fx[2], "%c:\\CONFIG.RDU", bootdrv);
    sprintf(fx[3], "%c:\\AUTOEXEC.RDU", bootdrv);
    fixed[0] = fx[0];
    fixed[1] = fx[1];
    fixed[2] = fx[2];
    fixed[3] = fx[3];
    sprintf(fx[4], "%c:\\FDCONFIG.SYS", bootdrv);
    sprintf(fx[5], "%c:\\FDCONFIG.RDU", bootdrv);
    fixed[4] = fx[4];
    fixed[5] = fx[5];
    sprintf(fx[6], "%c:\\FDAUTO.BAT", bootdrv);
    sprintf(fx[7], "%c:\\FDAUTO.RDU", bootdrv);
    fixed[6] = fx[6];
    fixed[7] = fx[7];
    fixed[8] = NULL;
    ed_flush = flush_disks;
    ed_copy = copy_file;
    ed_clear = attr_clear;
    ed_attrs = attr_read;
    ed_restore = attr_restore;
    ed_moved = 0;
    if (tx_recover(journal, name_ok, fixed) || un_recover(journal, name_ok)) {
        printf("The files of an interrupted run could not all be put back; see above.\n");
        return -1;
    }
    if (ed_moved) {             /* a file renamed back into place, not a cleared journal alone */
        put_back = 1;
#if defined(RDC_SCREENS) && !defined(UNINST)
        scr_put_back();
#endif
    }
    return 0;
}

/* ---------------------------------------------------------------- CONFIG.SYS */

#if defined(UNINST) || defined(RDCU_RUN_MODEL)
static int cfg_named;           /* a line still names the driver, which dev_line does not read */

/* takes out of one configuration file every line that loads the driver; its
   directory in dir where dir is empty */
static int cfg_strip(const char *cfg, char *dir)
{
    TEXT *t = t_new(), *o;
    char bak[PMAX];
    int n, r;

    printf("%s\n", cfg);
    r = t_load(t, cfg);
    if (r < 0) {                /* no CONFIG.SYS at all (1) is fine */
        printf("  Cannot read %s\n", cfg);
        t_free(t);
        cfg_named = 1;
        return -1;
    }
    n = cfg_del(t, dir, bootdrv);
    if (dir[0] && !dir_here(dir)) {
        cfg_nodir = 1;
        strcpy(cfg_far, dir);
        dir[0] = 0;
    }
    if (!n)
        printf("  %s is not loaded from %s\n", SYSFILE, cfg);
    cfg_named |= t_names(t, SYSFILE) || cfg_nodir;
    /* LASTDRIVE=Z, where the kept original has no LASTDRIVE line (section 4.10) */
    o = t_new();
    with_ext(bak, cfg, BAKEXT);
    n += cfg_lastdrive_del(t, st_lastdrive_ours(cfg) && t_load(o, bak) == 0 ? o : NULL);
    t_free(o);
    r = un_file(journal, t, cfg, n != 0);
    t_free(t);
    return r;
}

/* FreeDOS's FDCONFIG.SYS, where it is there, and CONFIG.SYS: the driver's line is
   taken out of each */
static int cfg_remove(const char *cfg, char *dir)
{
    char fd[16], far_[PMAX];
    int nodir = 0, r = 0;

    cfg_named = 0;
    far_[0] = 0;
    sprintf(fd, "%c:\\FDCONFIG.SYS", bootdrv);
    if (exists(fd)) {
        r = cfg_strip(fd, dir);
        nodir = cfg_nodir;
        strcpy(far_, cfg_far);
    }
    r |= cfg_strip(cfg, dir);
    if (nodir && !cfg_nodir) {
        cfg_nodir = 1;
        strcpy(cfg_far, far_);
    }
    return r ? -1 : 0;
}
#endif

/* ---------------------------------------------------------------- AUTOEXEC.BAT */

#ifndef UNINST
static int find_mscdex(char *out)
{
    char path[512], full[PMAX], *p, *e;
    void (__interrupt __far *previous)();
    int found = 0;
    sprintf(out, "%c:\\DOS\\MSCDEX.EXE", bootdrv);
    if (exists(out)) return 1;
    p = getenv("PATH");
    if (!p) return 0;
    /* an empty drive on PATH fails the look there, with no Abort, Retry, Fail */
    previous = _dos_getvect(0x24);
    _harderr(critical_error);
    strncpy(path, p, sizeof(path) - 1);
    path[sizeof(path) - 1] = 0;
    for (p = path; *p; p = e) {
        e = strchr(p, ';');
        if (e) *e++ = 0;
        else e = p + strlen(p);
        if (!*p) continue;
        /* a full name, as in win_scan */
        if (truename(p, full)) {
            if (*p == '.') continue;
            strcpy(full, p);
        }
        if (join(out, full, "MSCDEX.EXE") && exists(out)) { found = 1; break; }
    }
    _dos_setvect(0x24, previous);
    return found;
}

/* the driver loaded now, found by its interface as RDCUCD.SYS finds it (design record
   0007, sections 3.1 and 3.3): 1 with its first unit's drive and its units, from
   RDCU_FN_INFO */
static int drv_info(unsigned char *first, unsigned char *units)
{
    static struct rdcu_info info;
    static unsigned char req[RDCU_REQ_BYTES];
    union REGS r;
    struct SREGS s;
    unsigned id;

    for (id = RDCU_MX_FIRST; id <= 0xFF; id++) {
        segread(&s);
        memset(&r, 0, sizeof(r));
        r.h.ah = (unsigned char)id;
        int86x(0x2F, &r, &r, &s);
        if (r.h.al == 0xFF && r.x.bx == RDCU_MX_BX && r.x.cx == RDCU_MX_CX && r.h.dh == RDCU_API_MAJOR
            && !_fmemcmp(MK_FP(s.es, r.x.di), "RDCB", 4))
            break;
    }
    if (id > 0xFF)
        return 0;
    memset(req, 0, sizeof(req));
    memset(&info, 0, sizeof(info));
    *(unsigned short *)(req + RDCU_REQ_FN) = RDCU_FN_INFO;
    *(unsigned long *)(req + RDCU_REQ_BUFLEN) = sizeof(info);
    *(void __far **)(req + RDCU_REQ_BUF) = (void __far *)&info;
    segread(&s);
    memset(&r, 0, sizeof(r));
    r.h.ah = (unsigned char)id;
    r.h.al = RDCU_AL_CALL;
    s.es = FP_SEG((void __far *)req);
    r.x.bx = FP_OFF((void __far *)req);
    int86x(0x2F, &r, &r, &s);
    if (r.x.ax != RDCU_E_OK || *(unsigned long *)(req + RDCU_REQ_RETLEN) <= 92)
        return 0;
    *first = info.first_drive;
    *units = info.units;
    return 1;
}

/* the letter past the driver's reserved units, for MSCDEX's /L: (roadmap question 180,
   (b); design record 0009, section 4.10): from the driver's first unit's drive where it is
   loaded now, else the block devices DOS has now (its List of Lists, byte 20h), the
   driver's line going after every other block device driver's. */
static int cd_letter(int *last)
{
    union REGS r;
    struct SREGS s;
    unsigned char f, u = 0;
    int first;

    if (drv_info(&f, &u)) {
        first = f;
    } else {
        segread(&s);
        r.h.ah = 0x52;
        intdosx(&r, &r, &s);
        first = *((unsigned char __far *)MK_FP(s.es, r.x.bx) + 0x20);
    }
    return setup_cd_letter(first, u, last);
}

/* MSCDEX's line for the CD device, with /L: past the reserved letters (cd), and RDCUWAPI.COM's
   line where wapi asks for it or a line runs it already (design record 0007, section 15;
   questions 807 and 810), only where the installation folder holds RDCUWAPI.COM (have), a
   line there then left as it is; AUTOEXEC.BAT left alone, unread or not, where neither is
   to be written */
static int aut_install(const char *dir, int cd, int wapi, int have)
{
    TEXT *t = t_new();
    char aut[PMAX], usual[PMAX], mx[PMAX], l[2] = "?";
    int r = 0, letter = 0, last = 0, lhave = 0, fresh, use;
    unsigned long before;

    if (cd)
        letter = cd_letter(&last);
    boot_target(aut, "AUTOEXEC.BAT", "FDAUTO.BAT");
    /* an earlier install's RDCUWAPI.COM line in the file FreeDOS leaves unread */
    setup_boot_path(usual, "AUTOEXEC.BAT");
    if (stricmp(aut, usual)) {
        TEXT *u = t_new();
        if (have && t_load(u, usual) == 0 && aut_wapi_has(u))
            wapi = 1;
        t_free(u);
    }
    if (t_load(t, aut) < 0) {
        t_free(t);
        if (!cd && !wapi)
            return 0;
        printf("Updating %s\n  Cannot read %s\n", aut, aut);
        return -1;
    }
    wapi = have && (wapi || aut_wapi_has(t));
    if (!cd && !wapi) {
        t_free(t);
        return 0;
    }
    say("Updating %s (%s)\n", aut, cd && wapi ? "CD/DVD drives, " WAPICOM : cd ? "CD/DVD drives" : WAPICOM);
    fresh = !aut_ours(t) && !aut_wapi_has(t);
    before = t_sum(t);
    if (cd)
        r = aut_add(t, find_mscdex(mx) ? mx : NULL, letter, &lhave);
    if (r == AUT_NOPROG) {
        warn("MSCDEX.EXE was not found: for the CD/DVD drives load it with %s and /L: past the letters RDCUDOS.SYS reserves", CDOPT);
        r = 0;
    }
    if (r == 0 && wapi)
        r = aut_wapi(t, dir);
    if (r == 0 && t_sum(t) != before)
        r = t_save(t, aut, fresh);
    else if (r == 0)
        say("  %s is as it was\n", aut);
    t_free(t);
    if (r)
        return -1;
    if (!cd)
        return 0;
    if (!letter)
        warn("the letters RDCUDOS.SYS reserves reach %s: no /L: given to MSCDEX", "Z:");
    if (lhave && lhave <= last) {
        l[0] = (char)lhave;
        warn("MSCDEX's /L:%s is a letter RDCUDOS.SYS reserves: give it a later one", l);
    }
    use = lhave ? lhave : letter;
    if (use && ld_have && (ld_have == '?' || ld_have < use)) {
        char what[32];
        l[0] = (char)use;
        sprintf(what, "%s lies before %s:", cfg_name, l);
        warn("LASTDRIVE in %s, MSCDEX's first letter: raise it", what);
    }
    return 0;
}
#else
/* /D:RDCUCD01 taken out of the MSCDEX line, read against the kept original, and every line
   that runs RDCUWAPI.COM taken out (design record 0007, section 15; question 810) */
static int aut_strip(const char *aut)
{
    TEXT *t = t_new(), *o = t_new();
    char bak[PMAX];
    int n, r;

    with_ext(bak, aut, BAKEXT);
    printf("%s\n", aut);
    r = t_load(t, aut);
    if (r) {
        if (r < 0)
            printf("  Cannot read %s\n", aut);
        t_free(t);
        t_free(o);
        return r < 0 ? -1 : 0;
    }
    n = aut_del(t, t_load(o, bak) == 0 ? o : NULL);
    n += aut_wapi_del(t);
    t_free(o);
    r = un_file(journal, t, aut, n != 0);
    t_free(t);
    return r;
}

/* AUTOEXEC.BAT, and FreeDOS's FDAUTO.BAT where it is there */
static int aut_remove(void)
{
    char aut[PMAX];
    int r;

    sprintf(aut, "%c:\\FDAUTO.BAT", bootdrv);
    r = exists(aut) ? aut_strip(aut) : 0;
    sprintf(aut, "%c:\\AUTOEXEC.BAT", bootdrv);
    r |= aut_strip(aut);
    return r ? -1 : 0;
}
#endif

/* ---------------------------------------------------------------- Windows installations */

#ifdef UNINST
static struct winst wins[MAXWIN];
static int nwins;
static void uni_found(const struct winst *w, int rec);
static int uni_batch;           /* more than this run cleans: Windows and the state only */
/* an installation this run does not clean cannot be looked through: every file of the package
   is then taken as one it may name, and kept */
static int uni_unread, uni_starts;
/* the installations this run does not clean, whose SYSTEM.INI may still name a cleaned one's
   communications files by its path (comm_referenced) */
static char (*others)[PMAX];
static int nothers;
#endif

#ifndef UNINST
static const char *scan_win, *scan_grp;     /* set, the scan looks for the entries that name a */
static int scan_named;                      /* group file, but for scan_win's (setup_grp_kept) */
#endif

static void win_add(const char *dir)
{
    struct winst w;
#ifdef UNINST
    /* each one found probed before it takes a slot (record 0048, section 10.1) */
    if (scan_probe(dir, &w))
        uni_found(&w, 0);
#else
    if (scan_grp) {
        if (scan_probe(dir, &w) && stricmp(w.dir, scan_win) && scan_named <= 0)
            scan_named = grp_named_by(w.dir, scan_grp, scan_named);
        return;
    }
    if (scan_probe(dir, &w) && win_put(wins, &nwins, &w) == WIN_FULL)
        wins_cut = 1;
#endif
}

/* every place an installation is looked for (rdcuscan.c) */
static void win_scan(void)
{
    scan_dirs(getenv("PATH"), win_add);
}

#ifndef UNINST
/* whether a Windows beside win names win's group file: this run's, the state's, or one the scan
   finds, which /W:dir leaves out else */
static int setup_grp_kept(const char *win, const char *file)
{
    void (__interrupt __far *previous)(void);
    int i, r = 0;

    for (i = 0; i < nwins && r <= 0; i++)
        if (stricmp(wins[i].dir, win))
            r = grp_named_by(wins[i].dir, file, r);
    for (i = 0; setup_st && i < setup_st->nwin && r <= 0; i++)
        if (stricmp(setup_st->win[i], win))
            r = grp_named_by(setup_st->win[i], file, r);
    if (r > 0)
        return r;
    scan_win = win;
    scan_grp = file;
    scan_named = r;
    /* the scan looks in PATH's folders: an empty drive fails there with no prompt */
    previous = _dos_getvect(0x24);
    _harderr(critical_error);
    win_scan();
    _dos_setvect(0x24, previous);
    scan_grp = NULL;
    return scan_named;
}

/* /W:dir or the scan: fills wins[] with the installations found; -1 on error */
static int win_select(const char *given, int verbose)
{
    struct winst w;
    int i;
    if (given[0]) {
        if (!scan_probe(given, &w)) {
            printf("No Windows installation in %s\n", given);
            return -1;
        }
        wins[0] = w;
        nwins = 1;
    } else {
        win_scan();
    }
    if (verbose && nwins) {
        say("Windows installations:\n");
        for (i = 0; i < nwins; i++)
            say("  %-24s %s\n", wins[i].dir, win_name(&wins[i]));
        say("\n");
    }
    return 0;
}

/* The Windows installations found, numbered: the user picks the ones to set up ("1",
   "1,3", "A" all, "0" none). wins[] keeps the chosen ones; their count is returned. */
static int win_choose(void)
{
    char line[80];
    unsigned char take[MAXWIN];
    int i;

    if (!handle_console(1))
        return nwins;                   /* nobody would see the question: all of them */
#ifdef RDC_SCREENS
    if (scr_active())
        return ui_win_choose();
#endif
    for (;;) {
        printf("Windows installations found:\n");
        for (i = 0; i < nwins; i++)
            printf("  %d  %-24s %s\n", i + 1, wins[i].dir, win_name(&wins[i]));
        printf("Set up which of them? Numbers (1%s), A = all, 0 = none (DOS driver only): ",
               nwins > 1 ? " or 1,2" : "");
        fflush(stdout);
        if (!fgets(line, sizeof(line), stdin)) {
            printf("\n");
            return nwins;               /* no console input (redirected): all of them */
        }
        if (win_pick(line, nwins, take))
            break;
        printf("Please answer with the numbers of the list.\n\n");
    }
    printf("\n");
    return win_take(wins, &nwins, take);
}

#endif

/* ---------------------------------------------------------------- INI files */

/* fresh: the text holds none of this package's changes when it holds no [sec]; with no sec
   (IOS.INI), when its [SafeList] has no line of the driver */
static int ini_edit(const char *win, const char *file, int (*fn)(TEXT *, const char *), const char *arg,
                    const char *sec)
{
    char path[PMAX];
    TEXT *t = t_new();
    unsigned long before;
    int r = 0, fresh;

    join(path, win, file);
    if ((r = t_load_marked(t, path)) != 0) {
        printf(r == INI_NOT_TEXT ? INI_TAIL_NOTICE : "  Cannot read %s\n", path);
        t_free(t);
        return -1;
    }
    before = t_sum(t);
    /* the program group's request is one of this package's changes too (section 4.11) */
    fresh = sec ? ini_sec(t, sec) < 0 && ini_sec(t, GRPSEC) < 0 &&
                  ini_sec(t, COMMSEC) < 0 : !ios_has(t);
#ifdef UNINST
    if (ini_unedit(t, path, fn, arg)) {
#else
    if (fn(t, arg)) {
#endif
        /* no room: the whole edit abandoned, the file as it was (design record 0009, 4.5) */
        printf("  %s is too long: left as it was\n", path);
        t_free(t);
        return -1;
    }
#ifndef UNINST
    if (t_sum(t) != before)
        r = t_save(t, path, fresh);
    else
        r = 0;
#else
    (void)fresh;
    if (fn == pm_remove)
        r = un_group_file(journal, t, path, t_sum(t) != before);
    else
        r = un_file(journal, t, path, t_sum(t) != before);
#endif
    t_free(t);
    return r;
}

/* IOS.INI of the Windows 95/98 that starts from this CONFIG.SYS (design record 0009,
   section 4.2): the driver's line put into [SafeList] with the driver's line in CONFIG.SYS,
   and taken out by the uninstaller; no IOS.INI there, nothing written */
static int ios_edit(int (*fn)(TEXT *, const char *))
{
    char f[PMAX];
    if (!w9dir[0])
        return -1;
    join(f, w9dir, "IOS.INI");
    if (!exists(f)) {
        printf("%s not found: nothing written there\n", f);
        return 0;
    }
    say("%s\n", f);
    return ini_edit(w9dir, "IOS.INI", fn, NULL, NULL);
}

/* ---------------------------------------------------------------- Windows 1 to 3 */

#ifndef UNINST

/* a package file copied into the staged name beside path, then swapped in, by f_put: no
   staged file is deleted here, so that a staged name that is already there is never
   deleted, nor one the journal keeps for the next run */
static int put_file(const char *src, const char *path)
{
    if (f_put(src, path, copy_file, replace_with))
        return -1;
    lg("copied %s", path);
    return 0;
}


static int comm_stray(const char *win)
{
    char ini[PMAX], drv[PMAX], helper[PMAX];
    int bad;

    if (!join(ini, win, "SYSTEM.INI") || !join(drv, win, "SYSTEM\\" COMMDRV) ||
        !join(helper, win, "SYSTEM\\" COMMHELP)) {
        printf("Communications driver path is too long in %s.\n", win);
        return 1;
    }
    bad = stray(ini, 1);
    bad |= stray(drv, 0);
    return stray(helper, 0) | bad;
}

static int windows_comm_install(const char *win, const char *pkg)
{
    char src_drv[PMAX], src_helper[PMAX], dst_drv[PMAX], dst_helper[PMAX], path[PMAX];
    const char *src[COMM_FILES], *dst[COMM_FILES];
    TEXT *t;
    int r, fresh;

    if (!join(src_drv, pkg, COMMDRV) || !join(dst_drv, win, "SYSTEM\\" COMMDRV) ||
        !join(src_helper, pkg, COMMHELP) || !join(dst_helper, win, "SYSTEM\\" COMMHELP) ||
        !join(path, win, "SYSTEM.INI"))
        return -1;
    t = t_new();
    if ((r = t_load_marked(t, path)) != 0) {
        printf(r == INI_NOT_TEXT ? INI_TAIL_NOTICE : "  Cannot read %s\n", path);
        t_free(t);
        return -1;
    }
    fresh = ini_sec(t, OWNSEC) < 0 && ini_sec(t, COMMSEC) < 0;
    src[COMM_DRIVER] = src_drv;
    src[COMM_HELPER] = src_helper;
    dst[COMM_DRIVER] = dst_drv;
    dst[COMM_HELPER] = dst_helper;
    r = setup_comm_prepare(t, win, path, src, dst);
    if (r > 0) {
        if (comm_stray(win)) {
            r = -1;
        } else if ((r = comm_save(journal, t, path, fresh, src, dst, name_ok)) != 0) {
            printf(comm_swap_notice(r), path);
        } else {
            lg("copied %s", dst_drv);
            lg("copied %s", dst_helper);
            lg("edited %s", path);
            say("  [boot] comm.drv=" COMMDRV "\n");
            printf("%s", comm_mode_notice);
            if (comm_enhanced(win, scan_in_dir))
                printf("  386 enhanced mode is installed. A Windows started in that mode has no\n"
                       "  serial or printer port while this driver is set up. DOS programs there\n"
                       "  can use the USB serial ports.\n");
        }
    }
    t_free(t);
    return r;
}

/* the program group's items, "title|command;...", a NUL, then RDCUGRP.EXE's path (design
   record 0009, section 4.11): the manual in Notepad and the uninstall item, each where its
   files are in dir; 0 where there is no group to make */
static char grp_spec[VMAX + PMAX];

/* an item's command as Program Manager's [AddItem()] reads it: under 128 characters, and
   none of the characters its commands use to part their arguments */
static void grp_item(char *spec, const char *title, const char *command)
{
    if (!grp_cmd_ok(command)) {
        warn("no item %s in the program group: its command does not fit", title);
        return;
    }
    if (strlen(spec) + strlen(title) + strlen(command) + 3 >= VMAX)
        return;
    if (spec[0])
        strcat(spec, ";");
    strcat(spec, title);
    strcat(spec, "|");
    strcat(spec, command);
}

static int grp_make(const char *dir, int mixer, int camera)
{
    char exe[PMAX], f[PMAX], c[2 * PMAX + 16];
    int n;
    grp_spec[0] = 0;
    join(exe, dir, GRPEXE);
    if (!exe[0] || !exists(exe))
        return 0;
    join(f, dir, PKG_MAN_INDEX);
    if (f[0] && exists(f)) {
        sprintf(c, "NOTEPAD.EXE %s", f);
        grp_item(grp_spec, "Read Me", c);
    }
    /* the USB Tree and the mixer (record 0048, section 10.4), where the package has them */
    join(f, dir, TREE16);
    if (f[0] && exists(f))
        grp_item(grp_spec, GRP_TREE, f);
    join(f, dir, "RDCUMIX.EXE");
    if (mixer && f[0] && exists(f))
        grp_item(grp_spec, GRP_MIXER, f);
    /* the camera program (design record 0036, section 6), where the package has it and this
       run loads the camera part: without it no mode has a camera for the program */
    join(f, dir, "RDCUCAM.EXE");
    if (camera && f[0] && exists(f))
        grp_item(grp_spec, "Camera", f);
    join(f, dir, UNINEXE);
    if (f[0] && exists(f)) {
        sprintf(c, "%s /U %s", exe, f);
        grp_item(grp_spec, "Uninstall", c);
    }
    if (!grp_spec[0])
        return 0;
    n = strlen(grp_spec);
    strcpy(grp_spec + n + 1, exe);
    return 1;
}

static const char *wheel_path;      /* RDCUWHL.EXE's, or NULL: no helper written */
static int grp_want;

/* WIN.INI's edits for one Windows: the helper, then the group */
static int win_all(TEXT *t, const char *unused)
{
    (void)unused;
    if (wheel_path && win_install(t, wheel_path))
        return -1;
    if (grp_want && grp_install(t, grp_spec))
        return -1;
    return 0;
}

/* 1 where SYSTEM.INI of w already selects file for key: an earlier run's /STD or /COMM */
static int boot_selects(const struct winst *w, const char *key, const char *file)
{
    char ini[PMAX];
    return (w->ver == WV_30 || w->ver == WV_31) && !w->wfw &&
           join(ini, w->dir, "SYSTEM.INI") && ini_is(ini, "boot", key, file);
}

/* 1 where a key of SYSTEM.INI already names the driver file: without /STD a rerun or an
   upgrade copies that file again and edits no key, so that what the user chose (the mouse
   through Windows' own Setup, a sound card put back) stays as it is */
/* 1 where this run loads the sound part: the choice, less a /SET: or a switch after /O
   that leaves it out, which win */
static int snd_chosen(void)
{
    static const char key[] = "RdcUsbDosNoSound=";
    int i;

    if (snd_opts && pkg_has_switch(snd_opts, "NOSND"))
        return 0;
    for (i = 0; i < set_count; i++)
        if (!strnicmp(set_args[i], key, sizeof(key) - 1) && strtoul(set_args[i] + sizeof(key) - 1, NULL, 0))
            return 0;
    return (parts_implied(parts_set ? parts_mask : parts_before, std_mode, comm_mode, parts_wapi) &
            PART_SND) != 0;
}

/* 1 where the image name, as this run copies it, holds the enhanced mode sound part: it says
   so by these bytes (record 0055, 3.1) */
static int img_sound(const char *name)
{
    static const char mark[] = "RDCUPART:SOUND:1";
    static char buf[2048 + sizeof(mark)];
    char p[PMAX];
    size_t n, i, kept = 0, len = sizeof(mark) - 1;
    FILE *f;
    int found = 0;

    if (!*name || !path_join(p, img_src, name) || (f = fopen(p, "rb")) == NULL)
        return 0;
    while (!found && (n = fread(buf + kept, 1, 2048, f)) > 0) {
        n += kept;
        for (i = 0; !found && i + len <= n; i++)
            found = !memcmp(buf + i, mark, len);
        /* a mark that starts near the end is found with the next piece */
        kept = n < len - 1 ? n : len - 1;
        memmove(buf, buf + n - kept, kept);
    }
    fclose(f);
    return found;
}

/* 1 where this run sets w's sound up for 386 enhanced mode */
static int enh_sound(const struct winst *w)
{
    return enh_for(w) && snd_chosen() &&
           img_sound(w->ver == WV_30 ? PKG_IMG_W30 : PKG_IMG_ENH);
}

static int drv_keyed(const struct winst *w, const char *name)
{
    static const char *const keys[] = { "wave", "midi", "aux" };
    char ini[PMAX];
    int i;

    if (!strcmp(name, "RDCUMOUS.DRV"))
        return boot_selects(w, "mouse.drv", name);
    if (!strcmp(name, "RDCUBEEP.DRV"))
        return w->ver == WV_30 && boot_selects(w, "sound.drv", name);
    if (w->wfw || !(w->ver == WV_31 || (w->ver == WV_30 && w->mme)) ||
        !join(ini, w->dir, "SYSTEM.INI"))
        return 0;
    for (i = 0; i < 3; i++)
        if (ini_is(ini, "drivers", keys[i], name))
            return 1;
    return 0;
}

/* 1 where Windows' standard driver may be serving a serial or bus mouse, which RDCUMOUS.DRV
   does not: type is the DOS mouse driver's (INT 33h AX=0024h: 1 bus, 2 serial, 3 InPort,
   4 PS/2, 5 HP; 0 no answer), ps2 whether the BIOS has a PS/2 pointing device, com whether it
   lists a serial port. The strongest answer first; with none, a serial port may hold the
   mouse, and no mouse that may work is taken away */
static int mouse_serial(int type, int ps2, int com)
{
    if (type >= 1 && type <= 5)
        return type != 4;
    return !ps2 && com;
}

#ifdef __I86__
/* the three facts of this PC, asked of the DOS mouse driver and the BIOS alone: no port is
   written or read, for what hangs on a serial port (a modem, a UPS) may act on it */
static int other_mouse(void)
{
    union REGS r;
    unsigned char first, units;
    int i, type = 0, ps2 = 0, com = 0;

    if (_dos_getvect(0x33)) {
        memset(&r, 0, sizeof(r));
        r.x.ax = 0x24;
        int86(0x33, &r, &r);
        if (r.x.ax != 0xFFFF)
            type = r.h.ch;
    }
    /* RDCUDOS.SYS answers as a PS/2 mouse for a USB one, on INT 33h and on the BIOS's C2h:
       where it is loaded neither says what Windows' own driver reaches */
    if (drv_info(&first, &units)) {
        if (type == 4)
            type = 0;
        for (i = 0; i < 4; i++)
            com |= *(unsigned __far *)MK_FP(0x40, i * 2) != 0;
        return mouse_serial(type, 0, com);
    }
    if (type < 1 || type > 5)
        int86(0x11, &r, &r);
    if ((type < 1 || type > 5) && (r.x.ax & 0x0004)) {
        /* the equipment word names one; C204h reads its identification */
        memset(&r, 0, sizeof(r));
        r.x.ax = 0xC204;
        int86(0x15, &r, &r);
        ps2 = !r.x.cflag;
    }
    for (i = 0; i < 4; i++)
        com |= *(unsigned __far *)MK_FP(0x40, i * 2) != 0;
    return mouse_serial(type, ps2, com);
}
#else
static int model_mouse;         /* the host model's serial or bus mouse */
static int other_mouse(void)
{
    return model_mouse;
}
#endif

/* what SYSTEM.INI alone says: 1, 3, 5 as below, -1 RDCUMOUS.DRV, 0 Windows' own; no hardware
   is looked at */
static int mouse_named(const struct winst *w)
{
    static char val[LMAX], vxd[LMAX];
    char ini[PMAX];
    TEXT *t = t_new();
    int r = 0, maker = 0;

    val[0] = 0;
    if (join(ini, w->dir, "SYSTEM.INI") && !t_load(t, ini)) {
        if (ini_find(t, "boot", "mouse.drv", val) < 0)
            val[0] = 0;
        /* a maker's mouse driver for 386 enhanced mode in place of Windows' own: it goes with
           the [boot] one, and this Setup changes neither */
        if (ini_find(t, "386Enh", "mouse", vxd) >= 0 && stricmp(vxd, "*vmd"))
            maker = 1;
    }
    t_free(t);
    if (!stricmp(val, "RDCUMOUS.DRV"))
        r = -1;
    else if (strpbrk(val, "\\/:"))
        r = 3;
    else if (maker)
        r = 5;
    else if (val[0] && stricmp(val, "mouse.drv"))
        r = 1;
    return r;
}

/* why w keeps the mouse driver it has: 0 it may be replaced; 1 SYSTEM.INI names one that is
   not Windows' own; 2 a serial or bus mouse may be there, which Windows' MOUSE.DRV serves
   under the same name; 3 the value names a path, which removal could not give back; 4 a startup
   line does not load this Windows' enhanced mode driver (/NOVXD, a wrong /WINVXD:, or the other
   version's where the lines name both);
   5 [386Enh] mouse= names a maker's driver */
static int mouse_kept(const struct winst *w)
{
    int r = mouse_named(w);

    if (r)
        return r < 0 ? 0 : r;
    if (other_mouse())
        r = 2;
    else if (enh_novxd || (enh_mask & 3) == 3)
        r = 4;
    return r;
}

/* 1 where this run puts RDCUMOUS.DRV into w for 386 enhanced mode; /STD replaces any driver
   removal can give back */
static int enh_mouse(const struct winst *w)
{
    int kept;

    if (!enh_for(w))
        return 0;
    kept = mouse_kept(w);
    return !kept || (std_mode && kept != 3 && kept != 5);
}

/* where the startup line loads the 3.1x driver, a Windows 3.0 beside it goes without; the
   way out is named only where this Setup carries the 3.0 one */
static void other_version_say(void)
{
    int i;

    for (i = 0; i < nwins; i++)
        if (pkg_gate_31 && (enh_mask & 3) == 1 && wins[i].ver == WV_30)
            warn(pkg_gate_30 ?
                 "Windows 3.0 in %s gets no USB in 386 enhanced mode: the startup line loads the "
                 "driver for Windows 3.1; for Windows 3.0 add a startup configuration with "
                 "/WINVXD:30 (see SETTINGS.TXT)" :
                 "Windows 3.0 in %s gets no USB in 386 enhanced mode: the startup line loads the "
                 "driver for Windows 3.1", wins[i].dir);
}

static void mouse_say(const struct winst *w, int kept)
{
    if (kept == 1)
        warn("SYSTEM.INI in %s names another mouse driver, which is kept: a USB mouse does not "
             "work in 386 enhanced mode there (" INSTEXE " /STD replaces the driver)", w->dir);
    else if (kept == 5)
        warn("SYSTEM.INI in %s names another mouse driver for 386 enhanced mode, which is kept "
             "with the one it goes with: a USB mouse does not work in 386 enhanced mode there",
             w->dir);
    else if (kept == 4)
        warn("not every startup line loads the enhanced mode driver for the Windows in %s, so its "
             "mouse driver is kept: a USB mouse does not work in 386 enhanced mode there ("
             INSTEXE " /STD replaces the driver)", w->dir);
    else if (kept == 2)
        warn("Windows in %s may use a serial or bus mouse, so its mouse driver is kept: a USB "
             "mouse does not work in 386 enhanced mode there (" INSTEXE " /STD replaces the "
             "driver, and a serial or bus mouse then stops working in Windows)", w->dir);
    else
        warn("the mouse driver SYSTEM.INI names in %s is kept: removal could not give its "
             "path back", w->dir);
}

static int drv_refresh(const struct winst *w, const char *dir, const char *name)
{
    char src[PMAX], dst[PMAX], rel[24];

    sprintf(rel, "SYSTEM\\%s", name);
    /* drv_keyed takes no Windows for Workgroups, whose mouse driver can be this package's */
    if (!drv_keyed(w, name) && !(!strcmp(name, "RDCUMOUS.DRV") && mouse_named(w) < 0))
        return 0;
    if (!join(src, dir, name) || !exists(src) || !join(dst, w->dir, rel))
        return 0;
    if (put_file(src, dst)) {
        printf("  Cannot copy %s to %s\n", name, dst);
        return -1;
    }
    say("  %s -> %s\n", name, dst);
    return 0;
}

static int comm_for(const struct winst *w)
{
    return comm_mode || boot_selects(w, "comm.drv", COMMDRV);
}

/* the line of RDCUBTB.386 in w's SYSTEM.INI (record 0054): there where this Windows runs the
   enhanced mode driver, the part is chosen and the files are installed; taken out elsewhere */
static int bt_setup(const struct winst *w, const char *dir)
{
    char vxd[PMAX], img[PMAX];
    int want;

    want = enh_for(w) && bt_chosen() && join(vxd, dir, BTVXD) && exists(vxd) &&
           join(img, dir, w->ver == WV_30 ? "RDCUW30B.386" : "RDCUENHB.386") && exists(img);
    /* nothing to do, and nothing read further, where the file names none of it */
    if (!want && !bt_line_in(w))
        return 0;
    return ini_edit(w->dir, "SYSTEM.INI", want ? bt_install : bt_remove, want ? vxd : w->dir, OWNSEC);
}

static const char *snd_drivers, *snd_win;   /* for the two edits below */

static int ask(const char *q);

/* Windows 3.0's one sound driver is given to RDCUBEEP.DRV only on a yes (record 0055, 3.1) */
static int sound_ask(const char *file)
{
    static char q[PMAX + VMAX + 200];

    if (setup_yes || chosen || !setup_console() || !handle_console(1))
        return 0;
    sprintf(q, "Windows in %s uses the sound driver %s. Replace it with the USB one? Setup puts it "
            "back when you remove the package or leave sound out.", snd_win, file);
    return ask(q);
}

static int sound_edit(TEXT *t, const char *unused)
{
    (void)unused;
    return snd_beside(t, snd_drivers, sound_ask);
}

/* the sound drivers for 386 enhanced mode (design record 0055, 3.1): written where sound is
   chosen and the image holds the sound part, taken back where sound is left out. /STD sets
   them up for real and standard mode by itself */
static int windows_sound(const struct winst *w, const char *dir)
{
    char src[PMAX], dst[PMAX], rel[24];
    const char *name;
    TEXT *t;
    int ours;

    /* what the driver loads is not known where its settings cannot be read: no line of
       SYSTEM.INI is written or taken back on a guess */
    if (std_mode || snd_ini_unread)
        return 0;
    if (!snd_chosen()) {
        if (!join(dst, w->dir, "SYSTEM.INI") || !exists(dst))
            return 0;
        t = t_new();
        ours = !t_load_marked(t, dst) && snd_ours(t);
        t_free(t);
        return ours ? ini_edit(w->dir, "SYSTEM.INI", snd_off, w->dir, OWNSEC) : 0;
    }
    if (!enh_sound(w))
        return 0;
    snd_drivers = w->ver == WV_31 || w->mme ? "w" : "b";
    name = *snd_drivers == 'w' ? "RDCUSND.DRV" : "RDCUBEEP.DRV";
    sprintf(rel, "SYSTEM\\%s", name);
    if (!join(src, dir, name) || !exists(src) || !join(dst, w->dir, rel)) {
        printf("  %s missing: the sound driver is not set up\n", name);
        return 0;
    }
    if (put_file(src, dst)) {
        printf("  Cannot copy %s to %s\n", name, dst);
        return -1;
    }
    say("  %s -> %s\n", name, dst);
    snd_win = w->dir;
    return ini_edit(w->dir, "SYSTEM.INI", sound_edit, NULL, OWNSEC);
}

static int windows_install(const struct winst *w, const char *dir, const char *pkg)
{
    char src[PMAX], dst[PMAX], wheel[PMAX];
    const char *win = w->dir;

    if (IS9X(w)) {
        printf("  Windows 95, 98 or ME: nothing written here\n");
        return 0;
    }
    if (w->ver == WV_386) {
        printf("  Windows/386 is not carried: nothing written\n");
        return 0;
    }
    if (w->ver < WV_30) {
        /* the DOS driver serves the keyboard, the disks and the mouse through INT 33h, with
           no file of Windows 1 or 2 changed (D14); task 5.4 joins here */
        say("  served by %s; no file of Windows changed\n", SYSFILE);
        return 0;
    }
    if (bt_setup(w, dir))
        return -1;
    if (windows_sound(w, dir))
        return -1;
    if (w->wfw && !enh_mouse(w)) {
        if (enh_for(w))
            mouse_say(w, mouse_kept(w));
        /* Windows for Workgroups 3.11 starts in 386 enhanced mode only: nothing is written
           without the enhanced mode driver (question 109), but a mouse driver this package
           set up before is brought up to date */
        if (drv_refresh(w, dir, "RDCUMOUS.DRV"))
            return -1;
        say("  386 enhanced mode: Windows' own mouse driver kept\n");
        if (comm_mode)
            printf("  Windows for Workgroups 3.11 keeps its own communications driver.\n");
        return 0;
    }
    wheel_path = NULL;
    if (enh_for(w) && !enh_mouse(w))
        mouse_say(w, mouse_kept(w));
    if (!std_mode && !enh_mouse(w)) {
        /* RDCUMOUS.DRV moves nothing in 386 enhanced mode: Windows' own mouse driver is kept
           until the enhanced mode driver, and RDCUMOUS.DRV is written only where the user
           asks with /STD, never guessed (roadmap questions 109 and 133; from Phase 7 it is
           written always) */
        if (!drv_keyed(w, "RDCUMOUS.DRV"))
            say("  386 enhanced mode: Windows' own mouse driver kept (" INSTEXE " /STD for WIN /S)\n");
        if (drv_refresh(w, dir, "RDCUMOUS.DRV") || drv_refresh(w, dir, "RDCUSND.DRV") ||
            drv_refresh(w, dir, "RDCUBEEP.DRV"))
            return -1;
    } else {
        char snd[4];
        int ns = 0, mouse;
        /* for enhanced mode the mouse driver alone: the sound drivers are /STD's */
        if (!std_mode && (drv_refresh(w, dir, "RDCUSND.DRV") || drv_refresh(w, dir, "RDCUBEEP.DRV")))
            return -1;
        join(src, dir, "RDCUMOUS.DRV");
        join(wheel, dir, "RDCUWHL.EXE");
        mouse = exists(src) && exists(wheel);
        if (!mouse)
            printf("  RDCUMOUS.DRV or RDCUWHL.EXE missing: the mouse driver is not set up\n");
        /* one set up before is brought up to date without the wheel helper too */
        if (!mouse && drv_refresh(w, dir, "RDCUMOUS.DRV"))
            return -1;
        /* what removal could not give back stays, under /STD too */
        if (mouse && (mouse_named(w) == 3 || mouse_named(w) == 5)) {
            if (!enh_for(w))
                mouse_say(w, mouse_named(w));
            mouse = 0;
        }
        /* the sound drivers (design record 0035, sections 6 and 7): RDCUSND.DRV is the
           MMSYSTEM driver of Windows 3.1 and of Windows 3.0 with the Multimedia
           Extensions; plain Windows 3.0 has no MMSYSTEM and keeps its [drivers] lines.
           RDCUBEEP.DRV is Windows 3.0's sound driver, which Windows 3.1 does not take.
           They are copied and set up whether or not the optional mouse files are there */
        join(src, dir, "RDCUSND.DRV");
        if (!std_mode || !snd_chosen()) {
            /* nothing of the sound drivers: not asked for, or left out by a switch or /SET: */
        } else if (w->ver == WV_31 || w->mme) {
            if (exists(src)) {
                join(dst, win, "SYSTEM\\RDCUSND.DRV");
                if (put_file(src, dst)) {
                    printf("  Cannot copy RDCUSND.DRV to %s\n", dst);
                    return -1;
                }
                say("  RDCUSND.DRV -> %s\n", dst);
                snd[ns++] = 'w';
            } else {
                printf("  RDCUSND.DRV missing: the sound driver is not set up\n");
            }
        }
        if (std_mode && snd_chosen() && w->ver == WV_30) {
            join(src, dir, "RDCUBEEP.DRV");
            if (exists(src)) {
                join(dst, win, "SYSTEM\\RDCUBEEP.DRV");
                if (put_file(src, dst)) {
                    printf("  Cannot copy RDCUBEEP.DRV to %s\n", dst);
                    return -1;
                }
                say("  RDCUBEEP.DRV -> %s\n", dst);
                snd[ns++] = 'b';
            } else {
                printf("  RDCUBEEP.DRV missing: Windows 3.0's sound driver is not set up\n");
            }
        }
        snd[ns] = 0;
        if (mouse) {
            join(src, dir, "RDCUMOUS.DRV");
            join(dst, win, "SYSTEM\\RDCUMOUS.DRV");
            if (put_file(src, dst)) {
                printf("  Cannot copy RDCUMOUS.DRV to %s\n", dst);
                return -1;
            }
            say("  RDCUMOUS.DRV -> %s\n", dst);
            if (ini_edit(win, "SYSTEM.INI", sys_install, snd, OWNSEC))
                return -1;
            wheel_path = wheel;
        } else if (ns) {
            if (ini_edit(win, "SYSTEM.INI", snd_install, snd, OWNSEC))
                return -1;
        }
    }
    /* without /COMM an earlier run's pair is brought up to date only where this package has both:
       Setup run from the installation folder has neither, and leaves them */
    if (!w->wfw && (comm_mode || (comm_for(w) && scan_in_dir(pkg, COMMDRV) && scan_in_dir(pkg, COMMHELP))) &&
        windows_comm_install(win, pkg))
        return -1;
    /* task 6.5: the program group, made by RDCUGRP.EXE at the next start of Windows, for
       every mode (section 4.11) */
    /* the mixer only where there is USB sound for it */
    grp_want = grp_make(dir, snd_chosen() && (std_mode || enh_sound(w) ||
                             drv_keyed(w, "RDCUSND.DRV") || drv_keyed(w, "RDCUBEEP.DRV")),
                        cam_chosen());
    /* what an earlier removal recorded of the group is settled before a new one is asked for;
       where it cannot be, none is */
    if (grp_want) {
        int r;

        ed_grp_kept = setup_grp_kept;
        r = grp_fresh(journal, win);

        if (r < 0)
            return -1;
        grp_want = !r;
    }
    if (!wheel_path && !grp_want)
        return 0;
    if (ini_edit(win, "WIN.INI", win_all, NULL, WHEELSEC))
        return -1;
    if (grp_want)
        say("  Program Manager group \"" GRPNAME "\": made at the next start of Windows\n");
    return 0;
}
#else
static char drv_free[MAXWIN];     /* RDCUMOUS.DRV no longer named by this Windows */
static char snd_free[MAXWIN];     /* RDCUSND.DRV and RDCUBEEP.DRV likewise */
static char beep_free[MAXWIN];
static char comm_free[MAXWIN], comm_refs[MAXWIN];
static void comm_refs_startup(void);
static int comm_goes(int i);

/* the program group's file in each Windows, or "", and a buffer for a group file's first
   bytes: outside DGROUP, in a block of their own */
#define GRPREAD 8192
static char (*grp_file)[PMAX];
static unsigned char *grp_buf;

/* the [Groups] line of PROGMAN.INI whose file is a group of the package's name: 1, with its
   key and the file's full name, 0, or -1 where PROGMAN.INI cannot be read (said) */
static int grp_find(const char *win, char *key, char *file)
{
    unsigned char *b = grp_buf;
    char f[PMAX], val[VMAX];
    TEXT *t;
    FILE *fp;
    unsigned n;
    int i, st, pass, found = 0;

    join(f, win, "PROGMAN.INI");
    if (!f[0] || (i = comm_file_state(f)) == 0)
        return 0;
    t = t_new();
    if (i < 0 || (i = t_load(t, f)) != 0) {
        t_free(t);
        if (i > 0)
            return 0;
        printf("  Cannot read %s\n", f);
        return -1;
    }
    /* one in Windows' own folder, where Program Manager makes them, before any other: an entry
       may name another installation's group */
    for (pass = 0; pass < 2 && !found; pass++)
    for (i = 1; i < 100 && !found; i++) {
        if (grp_key(t, i, key, val) || strlen(val) < 5 || stricmp(val + strlen(val) - 4, ".GRP"))
            continue;
        if (!pm_file(win, val, file)) {
            if (!pass)
                warn("a line of %s names a group file too long to read: it is left", f);
            continue;
        }
        if (pm_in_win(win, file) == pass)
            continue;
        st = comm_file_state(file);
        if (!st)
            continue;
        fp = st > 0 ? fopen(file, "rb") : NULL;
        n = fp ? fread(b, 1, GRPREAD, fp) : 0;
        st = fp && !ferror(fp);
        if (fp)
            fclose(fp);
        if (!st) {
            printf("  Cannot read %s\n", file);
            t_free(t);
            return -1;
        }
        found = grp_named(b, n, GRPNAME);
    }
    t_free(t);
    if (!found)
        file[0] = 0;
    return found;
}

static int system_remove(TEXT *t, const char *win)
{
    int i;

    if (sys_remove(t, win))
        return -1;
    for (i = 0; i < nwins; i++)
        if (win != wins[i].dir && !comm_refs[i] && comm_referenced(t, win, wins[i].dir))
            comm_refs[i] = 1;
    return 0;
}

/* WIN.INI's lines after its edit: one that still names the communications driver or its helper
   keeps the pair in every Windows */
static void winini_lines(TEXT *t, const char *win)
{
    (void)win;
    if (comm_wide(t))
        memset(comm_refs, 1, sizeof(comm_refs));
}

static int windows_remove(const struct winst *w)
{
    char f[PMAX], old[20], key[16];
    const char *win = w->dir, *own = grp_file[w - wins];
    int i, r;

    if (w->ver < WV_30 || IS9X(w) || wfw_clean(w))
        return 0;
    if (ini_edit(win, "SYSTEM.INI", system_remove, win, OWNSEC))
        return -1;
    /* sys_remove gives back only a file name of eight and three characters */
    sprintf(old, "SYSTEM\\%.12s", mouse_old);
    join(f, win, old);
    if (mouse_old[0] && !exists(f))
        warn("%s is missing; choose a mouse in Windows Setup", f);
    if (ini_edit(win, "WIN.INI", win_remove, win, WHEELSEC))
        return -1;
    drv_free[w - wins] = (char)mouse_restored;
    /* the sound drivers (design record 0035, sections 6 and 7): each is deleted where no
       line of the file names it any more; RDCUBEEP.DRV was copied on Windows 3.0 only,
       and is looked for on every Windows alike */
    snd_free[w - wins] = (char)snd_restored;
    beep_free[w - wins] = (char)beep_restored;
    comm_free[w - wins] = (char)comm_restored;
    /* the program group (section 4.11): its line out of PROGMAN.INI, and its file (grp_pick)
       deleted once the files are in. The group file record first (record 0048, section 10.1) */
    r = grp_settle(win, f);
    switch (r) {
    case -1:
        printf("  Cannot read %s\\PROGMAN.INI or its group file\n", win);
        return -1;
    case GS_DONE:
        r = grp_find(win, key, f);
        if (r < 0)
            return -1;
        if (r)
            printf("  %s is left: the group was made after this package's was removed\n", f);
        break;
    case GS_LEFT:
        printf("  %s and its line in PROGMAN.INI are left: the group was changed since\n", f);
        if (!un_plan && grp_unrecord(journal, win, 1))
            return -1;
        break;
    case GS_STAY:
        if (exists(f))
            printf("  %s is left: it was changed since\n", f);
        if (!un_plan && grp_unrecord(journal, win, 1))
            return -1;
        break;
    default:
        if (!own[0])
            break;
        if (un_plan) {
            i = grp_shared(win, own);
            printf(i > 0 ? GRP_SHARED : i ? GRP_UNREAD : "  %s to be deleted\n", own);
            un_changes++;
        } else if (r != GS_GONE && grp_record(journal, win, own)) {
            /* the file recorded before the edit of PROGMAN.INI, in a transaction of its own */
            return -1;
        }
    }
    /* its line, and any other that names a group file this run deletes */
    for (i = r = 0; i < nwins && !r; i++)
        if (grp_file[i][0])
            r = pm_entry(win, grp_file[i], key);
    if (r < 0)
        printf("  Cannot read %s\\PROGMAN.INI\n", win);
    if (r)
        return r < 0 ? r : ini_edit(win, "PROGMAN.INI", pm_remove, win, GRPSEC);
    /* with no edit of it its lines are looked at all the same: what they name is kept */
    if (!join(f, win, "PROGMAN.INI") || un_ref_file(f))
        un_refs_all();
    return 0;
}

/* the group file this run deletes for w into grp_file, or "": the recorded one, whatever others
   have its title, else the group of the package's name. 0, or -1 where it cannot be told (said) */
static int grp_pick(const struct winst *w)
{
    char *f = grp_file[w - wins], key[16], rec[PMAX];
    int r;

    f[0] = 0;
    if (w->ver < WV_30 || IS9X(w) || wfw_clean(w))
        return 0;
    r = grp_settle(w->dir, rec);
    if (r < 0)
        printf("  Cannot read %s\\PROGMAN.INI or its group file\n", w->dir);
    if (r == GS_KEEP || r == GS_GONE)
        strcpy(f, rec);
    else if (r == GS_NONE)
        r = grp_find(w->dir, key, f);
    return r < 0 ? -1 : 0;
}
#endif

/* ---------------------------------------------------------------- main */

/* a folder the user or PATH names, made a full name before any file under it is asked
   for: FreeDOS takes ".\X" for "..\X" where the byte before the name is a "." */
static void full_name(char *path)
{
    char full[PMAX];
    if (*path && !truename(path, full))
        strcpy(path, full);
}

static void own_dir(char *out, const char *argv0)
{
    char full[PMAX];
    if (truename(argv0, full))
        strcpy(full, argv0);
    dir_of(out, full);
}

#ifndef RDCU_RUN_MODEL
/* the PC restarted by the keyboard controller, or from the reset address */
static void restart_now(void)
{
    void (__far *reset)(void) = (void (__far *)(void))MK_FP(0xFFFF, 0);

    flush_disks();
    *(unsigned short __far *)MK_FP(0x40, 0x72) = 0x1234;    /* warm start */
    outp(0x64, 0xFE);                                       /* keyboard controller reset */
    reset();
}
#endif

#if !defined(UNINST) || defined(RDCU_RUN_MODEL)
/* the restart question; mouse: Setup has set up the mouse and sound drivers of real and
   standard mode (/STD), and Windows started so before the restart may have no mouse */
static const char *restart_question(int mouse)
{
    return mouse ? "Until you restart, the mouse may not work in Windows started with\n"
                   "WIN /S or WIN /R.\nRestart the computer now?"
                 : "Restart the computer now?";
}

/* The restart after a run that Windows was left for is asked once, never forced. answered:
   1 restart now or 0 later where the last full screen has asked, -1 where nothing has; then it
   is asked here by two keys, any other key passed over. 1 restart now */
static int restart_ask(int answered, int mouse)
{
    int c;

    if (answered >= 0)
        return answered;
    while (kbhit())             /* a key typed ahead answers nothing */
        getch();
    printf("\n%s\n  1  Restart now\n  2  Restart later\n", restart_question(mouse));
    fflush(stdout);
    for (;;) {
        c = getch();
        if (c == '1')
            return 1;
        if (c == '2')
            return 0;
        if (!c)
            getch();            /* a key of two codes: the second is no answer */
    }
}

static void restart_now(void);

/* the end of such a run: the restart where the user chooses it, else the program ends and
   Windows, where it was left by ExitWindowsExec, starts again */
static void restart_offer(int answered, int mouse)
{
    if (restart_ask(answered, mouse))
        restart_now();
}
#endif

#if defined(UNINST) || defined(RDCU_RUN_MODEL)
static void restart_now(void);

/* after a removal Windows was left for: the computer restarted after a key, with no question */
static void restart_pc(void)
{
    printf("\nPress a key to restart the computer.\n");
    getch();
    restart_now();
}
#endif

/* Y or N from the console; its end (input redirected) is no */
static int ask(const char *q)
{
#if defined(RDC_SCREENS) && !defined(UNINST)
    if (scr_active())
        return ui_ask(q);
#endif
    for (;;) {
        printf("%s (Y/N)? ", q);
        fflush(stdout);
        switch (ans_line(stdin)) {
        case ANS_YES:
            return 1;
        case ANS_NO:
            return 0;
        case ANS_END:
            printf("\n");
            return 0;
        }
        printf("Please answer Y or N.\n");
    }
}

#ifndef UNINST
/* the start floppy or partition (design record 0017, section 9; question 758): offered once
   the package is in place, never made unasked; RDCUMKB.EXE lists its writes and asks again */
static void boot_offer(const char *dir)
{
    char mkb[PMAX], line[16];
    int r;
    join(mkb, dir, MKBEXE);
    if (!exists(mkb))
        return;
    /* nor asked where nobody would see it or can answer */
    if (setup_yes || !setup_console() || !handle_console(1)) {
        say("\nTo make a start floppy or partition, run %s later.\n", mkb);
        return;
    }
    printf("\n" MKBEXE " can make a floppy, or a primary partition, start DOS\n"
           "from a USB disk the BIOS cannot start.\n");
    if (!ask("Make one now"))
        return;
#ifdef RDC_SCREENS
    if (scr_active()) {
        if (!ui_drive(line))
            return;
        scrd_flush_keys();      /* the maker asks before it writes: not of typed-ahead keys */
        scrd_suspend();
        r = spawnl(P_WAIT, mkb, mkb, line, NULL);
        /* past the screens' capture: said on the maker's own screen */
        if (r != 0)
            fputs("Not made.", stdout);
        fputs("\nPress a key to go back to Setup.\n", stdout);
        fflush(stdout);
        getch();
        scrd_resume();
        if (r != 0)
            printf("Not made. To make it later, run %s %s\n", mkb, line);
        return;
    }
#endif
    for (;;) {
        printf("The drive to make it on (for example A:), or nothing to leave it: ");
        fflush(stdout);
        if (!fgets(line, sizeof(line), stdin) || line[0] == '\n' || line[0] == '\r') {
            printf("\n");
            return;
        }
        if (isalpha((unsigned char)line[0]) && line[1] == ':' && (line[2] == '\n' || line[2] == '\r' || !line[2]))
            break;
        printf("Please give a drive letter and a colon.\n");
    }
    line[2] = 0;
    r = spawnl(P_WAIT, mkb, mkb, line, NULL);
    if (r != 0)
        printf("Not made. To make it later, run %s %s\n", mkb, line);
}

/* the other rdc packages the boot configuration loads (record 0048, section 10.5), each named with the
   version its owner file gives: rdc-platform-drivers' PLATOWN.LST beside its PLATDRV.SYS,
   rdc-winhid's RDCHOWN.INI at the boot drive's root. Their lines and keys are not changed */
static void setup_others(FILE *out)
{
    static const char *const drv[2] = { "PLATDRV.SYS", "RDCHDRV.SYS" };
    char cfg[PMAX], driver[PMAX], full[PMAX], dir[PMAX], own[PMAX];
    TEXT *t = t_new();
    int i, k, seen = 0;

    boot_target(cfg, "CONFIG.SYS", "FDCONFIG.SYS");
    if (t_load(t, cfg))
        t->n = 0;
    for (i = 0; i < t->n; i++)
        for (k = 0; k < 2; k++)
            if (!(seen >> k & 1) && dev_line(t->l[i], drv[k], driver, NULL)) {
                if (!seen)
                    fprintf(out, "Other rdc packages:\n");
                seen |= 1 << k;
                own[0] = 0;
                if (k == PKG_HID) {
                    sprintf(own, "%c:\\RDCHOWN.INI", bootdrv);
                } else {
                    boot_path(full, driver, bootdrv);
                    dir_of(dir, full);
                    if (!*full || !join(own, dir, "PLATOWN.LST"))
                        own[0] = 0;
                }
                if (own[0] && !exists(own))
                    own[0] = 0;
                pkg_other(out, k, own);
            }
    t_free(t);
}


/* the release set's sources, before any change (record 0048, section 10.4): what the run
   needs, from the Windows selected and from the selectors the run's plan leaves (each
   configuration's line, else RdcUsbDosWinVxd in the settings file with this run's /SET),
   then pkg_release's checks. 0 go on, 1 refused */
/* the switches /O gave, for the plan; NULL without /O */
static const char *enh_opts;

/* what the settings file says of the enhanced mode image after this run: its selector, and 1
   in *no where it keeps the image out */
static unsigned long enh_settings(const char *src, const char *dir, int *no)
{
    char p[PMAX];
    TEXT *t = t_new(), *sample = t_new();
    unsigned long v = 0, n = 0;
    int i, had;

    join(p, dir, DOSINI);
    had = ini_load(t, p);
    join(p, src, DOSINI);
    if (had == 1)
        had = ini_load(t, p);
    if (!had) {
        if (!ini_load(sample, p))
            for (i = 0; i < set_count; i++)
                ini_apply_pair(t, sample, set_args[i], NULL);
        if (!ini_number_value(t, "RdcUsbDosWinVxd", &v))
            v = 0;
        if (!ini_number_value(t, "RdcUsbDosNoVxd", &n))
            n = 0;
    }
    t_free(t);
    t_free(sample);
    *no = n != 0;
    return v;
}

/* the selector this run writes and the images its lines name. One CONFIG.SYS line names one
   image: where both versions are there the 3.1x one (record 0010, section 19.1) */
static void enh_plan(const char *src, const char *dir, const char *cfg, int nowin)
{
    TEXT *t;
    unsigned long set;
    int i, no, has31 = 0, has30 = 0;

    cfg_sel_add = 0;
    enh_mask = 0;
    enh_novxd = 0;
    if (win9x_installed() && !dosdrv)
        return;
    for (i = 0; !nowin && i < nwins; i++) {
        has31 |= wins[i].ver == WV_31;
        has30 |= wins[i].ver == WV_30;
    }
    set = enh_settings(src, dir, &no);
    /* the user's own setting is left to decide */
    if (!nowin && !set && !no)
        cfg_sel_add = has31 && pkg_gate_31 ? 31 : has30 && pkg_gate_30 ? 30 : 0;
    /* on FreeDOS the selector of an unread CONFIG.SYS's line goes on to the new line */
    if (cfg_fdos) {
        char p[PMAX];
        t = t_new();
        setup_boot_path(p, "CONFIG.SYS");
        cfg_cd_carry(t_load(t, p) ? NULL : t);
        t_free(t);
    } else
        cfg_cd_carry(NULL);
    t = t_new();
    if (!t_load(t, cfg)) {
        enh_mask = cfg_targets(t, dir, enh_opts);
        enh_novxd = cfg_unserved(t, dir, enh_opts, set);
    }
    t_free(t);
    if (enh_mask & 4)
        enh_mask |= set == 31 ? 1 : set == 30 ? 2 : 0;
    if (no)
        enh_mask = 0;
}

static void enh_written(const char *src, const char *dir, const char *cfg)
{
    TEXT *t = t_new();
    unsigned long set;
    int no, mask;

    set = enh_settings(src, dir, &no);
    cfg_sel_add = 0;
    mask = !t_load(t, cfg) ? cfg_targets(t, dir, NULL) : 0;
    t_free(t);
    if (mask & 4)
        mask |= set == 31 ? 1 : set == 30 ? 2 : 0;
    /* no more than the plan, whose Windows files the run checked the staging names of */
    enh_mask = no ? 0 : enh_mask & mask;
}

static int setup_sources(const char *src, const char *dir, const char *cfg, int nowin)
{
    char p[PMAX];
    TEXT *t = t_new(), *sample = t_new();
    int i, r = 0, had, need = 0;
    unsigned long v;

    enh_plan(src, dir, cfg, nowin);
    /* a line that keeps a selector of a closed row, beside an open one: this Setup would leave
       it naming a driver that is not there or not of this build */
    if ((pkg_gate_31 || pkg_gate_30) &&
        (((enh_mask & 1) && !pkg_gate_31) || ((enh_mask & 2) && !pkg_gate_30))) {
        printf("A startup line or setting selects /WINVXD:%d, and this Setup installs no enhanced\n"
               "mode driver for it: nothing changed.\n", (enh_mask & 1) && !pkg_gate_31 ? 31 : 30);
        return 1;
    }
    for (i = 0; !nowin && i < nwins; i++)
        if (wins[i].ver == WV_30 || wins[i].ver == WV_31)
            need |= PKG_NEED_WIN3;
    if (!t_load(t, cfg))
        r = cfg_vxd(t, dir, !win9x_installed() || dosdrv);
    t_free(t);
    t = t_new();
    /* the other file too: on FreeDOS the selector of an unread CONFIG.SYS's line goes on */
    setup_boot_path(p, cfg_fdos ? "CONFIG.SYS" : "FDCONFIG.SYS");
    if (!t_load(t, p))
        r |= cfg_vxd(t, dir, 0);
    if (r & 2) {
        /* a line with no selector of its own: the settings file as the run leaves it */
        t_free(t);
        t = t_new();
        join(p, dir, DOSINI);
        had = ini_load(t, p);
        join(p, src, DOSINI);
        if (had == 1)
            had = ini_load(t, p);
        if (had)
            r |= 1;             /* not read as text: taken as setting one */
        else {
            if (!ini_load(sample, p))
                for (i = 0; i < set_count; i++)
                    ini_apply_pair(t, sample, set_args[i], NULL);
            if (ini_number_value(t, "RdcUsbDosWinVxd", &v) && v)
                r |= 1;
        }
    }
    t_free(t);
    t_free(sample);
    if (r & 1)
        need |= PKG_NEED_SEL;
    r = pkg_release(src, dir, need, img_src, stdout);
    if (r == PKG_WARNED)
        warnings++;
    return r == 1;
}

/* the memory figure (record 0048, section 10.6), for each configuration this run wrote */
/* The index'th xHCI controller (class 0C0330) as INIT counts them for the pool: 1 found,
   0 none by that index, 2 the PCI BIOS does not say */
#ifdef __I86__
static unsigned xhci_there(unsigned index);
#pragma aux xhci_there = \
    ".386" \
    "mov ecx,0C0330h" \
    "mov ax,0B103h" \
    "int 1Ah" \
    "mov al,2" \
    "jc fail" \
    "test ah,ah" \
    "jnz done" \
    "mov al,1" \
    "jmp done" \
    "fail: cmp ah,86h" \
    "jne done" \
    "mov al,0" \
    "done: mov ah,0" \
    parm [si] value [ax] modify [ax bx cx dx];
#else
static unsigned xhci_there(unsigned index)
{
    (void)index;
    return 0;
}
#endif

/* a flag of the settings file as INIT takes it: 1 alone */
static int ini_flag_on(TEXT *ini, const char *key)
{
    unsigned long v;

    return ini && ini_number_value(ini, key, &v) && v == 1;
}

/* the pool INIT takes where neither a switch nor the file names one (record 0055, 5) */
static unsigned long setup_pool_default(TEXT *ini, const char *opts)
{
    static const char *const keys[4] = { "RdcUsbDosNoSound", "RdcUsbDosNoCamera", "RdcUsbDosNoTb",
                                         "RdcUsbDosPciHotplug" };
    static const char *const sw[4] = { "NOSND", "NOCAM", "NOTB", "PCIHP" };
    unsigned n, there = 0;
    int k, on[4];

    for (k = 0; k < 4; k++)
        on[k] = pkg_has_switch(opts, sw[k]) || ini_flag_on(ini, keys[k]);
    for (n = 0; n < 2 && (there = xhci_there(n)) == 1; n++)
        ;
    if (on[3] || there == 2)
        return PKG_POOL_DEF;
    return pkg_pool_default(on[0], on[1], on[2], n);
}

static void setup_mem_line(void *arg, const char *name, const char *opts)
{
    static const char *const keys[3] = { "RdcUsbDosNoSerial", "RdcUsbUseInterrupts", "RdcUsbDosWin" };
    TEXT *ini = (TEXT *)arg;
    unsigned long v, pool = 0;
    int k, f[3], have = 0;

    if (pkg_has_switch(opts, "NOINI"))     /* the driver reads no file */
        ini = NULL;
    for (k = 0; k < 3; k++)
        f[k] = ini && ini_number_value(ini, keys[k], &v) && v;
    /* on unless the file says 0 */
    f[1] = !(ini && ini_number_value(ini, keys[1], &v) && !v);
    if (ini)
        have = ini_number_value(ini, "RdcUsbDosPoolKB", &pool);
    say("  %s%s: %u bytes resident, an XMS pool of %lu KB\n", name[0] ? "configuration " : cfg_name,
        name, pkg_resident(opts, f[0], f[1], f[2], RDCU_RES_DEFAULT, RDCU_RES_NOSER, RDCU_RES_IRQ),
        pkg_pool(opts, have, pool, setup_pool_default(ini, opts)));
}

static void setup_memory(const char *cfg, const char *dir)
{
    char p[PMAX];
    TEXT *t = t_new(), *ini = t_new();
    FILE *f;
    long x = -1;

    join(p, dir, DOSINI);
    if (ini_load(ini, p)) {
        t_free(ini);
        ini = NULL;
    }
    say("\nMemory, as the settings select it:\n");
    if (cfg_wrote && !t_load(t, cfg))
        cfg_each(t, setup_mem_line, ini);
    join(p, dir, "RDCUCORE.BIN");
    f = fopen(p, "rb");
    if (f) {
        x = pkg_core_xms(f);
        fclose(f);
    }
    if (x >= 0)
        say("  RDCUCORE.BIN: %ld KB of XMS\n", x / 1024);
    say("Where DOS loads the driver, and what Windows takes, are known\n"
        "only after the restart.\n");
    t_free(t);
    if (ini)
        t_free(ini);
}

static void setup_usage(void)
{
    printf("Usage: " INSTEXE " [directory] [/W:windir] [/ALL] [/NOWIN] [/STD] [/DOS] [/WAPI] [/COMM] [/SHOW] [/CHOICES] [/Y] [/Q] [/PLAIN] [/PARTS:list] [/SET:Name=value] [/O switches...]\n\n"
           "  directory  where to install (default: %c:\\RDCUSB)\n"
           "  /W:windir  only this Windows (default: setup lists the Windows installations\n"
           "             it finds and asks which ones to set up)\n"
           "  /ALL       every Windows found, without asking\n"
           "  /NOWIN     the DOS driver only: no Windows is looked for or changed, except that\n"
           "             with /DOS a Windows 95/98/ME's IOS.INI still gets the safe-list entry\n"
           "  /STD       Windows 3.0 and 3.1 are started in real or standard mode (WIN /S):\n"
           "             set up RDCUMOUS.DRV and RDCUWHL.EXE for them\n"
           "  /DOS       Windows 95/98/ME: also load " SYSFILE " from CONFIG.SYS (and IOS.INI)\n"
           "  /WAPI      load " WAPICOM " from AUTOEXEC.BAT, for programs written for WINUSB\n"
           "             (a line there already is kept)\n"
           "  /COMM      set up " COMMDRV " and " COMMHELP " for Windows 3.x\n"
           "             in real or standard mode\n"
           "  /SHOW      show the DOS driver lines and settings file\n"
           "  /CHOICES   the choices made in SETUP.EXE, which gives this command; no other\n"
           "             switch beside it\n"
           "  /Y         ask nothing: every Windows found, no start disk offered; stops\n"
           "             with exit code 4, nothing changed, where a question has no answer\n"
           "  /Q         print only questions, warnings, failures and the outcome\n"
           "             (before /O; a /Q after /O is the driver's)\n"
           "  /PLAIN     plain text, without the full screen\n"
           "  /PARTS:list      the optional parts to load: ALL, NONE or SER,SND,CAM,TB,XFER,BT\n"
           "  /SET:Name=value  write a setting to " DOSINI " (repeatable, before /O)\n"
           "  /O ...     switches with keys go into " DOSINI " and the rest stay on the line\n"
           "             (not /WINVXD:, which each configuration's line keeps),\n"
           "             e.g. " INSTEXE " /O /R:3\n"
           "             (without /O the switches of an existing installation are kept)\n",
           bootdrv);
}


static int setup_show(const char *dir)
{
    static const char *const usual[] = { "CONFIG.SYS", "FDCONFIG.SYS" };
    const char *files[2];           /* the one the running DOS reads first */
    static const char *const jstate[] = { "none",
        "an interrupted change, which the next run's recovery settles",
        "an interrupted change, which recovery refuses: run " INSTEXE " to see why",
        "none, but an uninstall is not finished" };
    static char fx[8][16];
    static const char *fixed[9];
    static const char *found[MAXWIN];
    char cfg[PMAX], driver[PMAX], full[PMAX], folder[PMAX], path[PMAX];
    TEXT *t;
    int r = 0, i, k, pass, found_line = 0;

    /* the folder: the one named, else the one the driver's first line loads from */
    boot_target(cfg, usual[0], usual[1]);
    k = !stricmp(cfg + 3, usual[1]);
    files[0] = usual[k];
    files[1] = usual[!k];
    sprintf(folder, "%c:\\RDCUSB", bootdrv);
    for (pass = 0; pass < 2; pass++) {
        if (pass)
            printf("\nDOS driver lines:\n");
        for (k = 0; k < 2; k++) {
            sprintf(cfg, "%c:\\%s", bootdrv, files[k]);
            t = t_new();
            i = t_load(t, cfg);
            if (i < 0 && pass) {
                printf("Cannot read %s\n", cfg);
                r = -1;
            }
            for (i = 0; i < t->n; i++) {
                if (!dev_line(t->l[i], SYSFILE, driver, NULL))
                    continue;
                if (pass)
                    printf("  %s: %s\n", files[k], t->l[i]);
                else if (!found_line) {
                    boot_path(full, driver, bootdrv);
                    if (*full)
                        dir_of(folder, full);
                }
                found_line = 1;
            }
            t_free(t);
        }
        if (pass)
            setup_others(stdout);
        if (!pass) {
            if (*dir && (truename(dir, folder) || strlen(folder) >= PMAX - 16))
                strcpy(folder, dir);
            win_scan();
            for (i = 0; i < nwins; i++)
                found[i] = wins[i].dir;
            st_show(stdout, folder, bootdrv, win9x_installed() ? w9dir : "", found, nwins);
        }
    }
    t = t_new();
    if (!join(path, folder, DOSINI)) {
        r = -1;
    } else if ((i = ini_load(t, path)) < 0) {
        printf("Cannot read %s\n", path);
        r = -1;
    } else if (i) {
        printf("\n%s not found\n", path);
    } else {
        printf("\n%s\n", path);
        for (i = 0; i < t->n; i++)
            printf("%s\n", t->l[i]);
    }
    t_free(t);
    /* the journal, by recovery's own checks, with nothing acted on */
    sprintf(journal, "%c:\\RDCUTX.LOG", bootdrv);
    for (k = 0; k < 8; k++) {
        static const char *const fn[] = { "CONFIG.SYS", "AUTOEXEC.BAT", "CONFIG.RDU",
                                          "AUTOEXEC.RDU", "FDCONFIG.SYS", "FDCONFIG.RDU",
                                          "FDAUTO.BAT", "FDAUTO.RDU" };
        sprintf(fx[k], "%c:\\%s", bootdrv, fn[k]);
        fixed[k] = fx[k];
    }
    fixed[8] = NULL;
    k = tx_state(journal, name_ok, fixed);
    /* the uninstaller's notes of a removal it has not finished (un_package_read) */
    for (i = 0; !k && i < 3; i++) {
        static const char *const ext[] = { "PKG", "FIN", "KEP" };
        f_aside(path, journal, ext[i]);
        if (comm_file_state(path))
            k = 3;
    }
    printf("\nJournal: %s\n", jstate[k]);
    return r < 0;
}

static char setup_start(void)
{
    return boot_drive();
}

/* 1 where a standard handle is a device a user sits at: not a file, and not NUL, which isatty
   takes for one (INT 21h AX=4400h: bit 7 a device, bit 2 NUL) */
static int handle_console(int handle)
{
    union REGS r;
    r.x.ax = 0x4400;
    r.x.bx = handle;
    intdos(&r, &r);
    return !r.x.cflag && (r.x.dx & 0x84) == 0x80;
}

static int setup_console(void)
{
    return handle_console(0);
}

/* INT 21h AX=3000h: FreeDOS answers BH=FDh */
static int setup_freedos(void)
{
    union REGS r;
    r.x.ax = 0x3000;
    intdos(&r, &r);
    return r.h.bh == 0xFD;
}

static void setup_boot_path(char *path, const char *name)
{
    sprintf(path, "%c:\\%s", bootdrv, name);
}

static int package_pending(char *dir);

#ifndef RDCU_RUN_MODEL
/* 1 where the installation is found where the choices saw it */
static int found_there(const char *now, const char *seen)
{
    return !stricmp(now, seen);
}
#endif

/* the choices the user made in SETUP.EXE (record 0053, section 3): read, held to what is on this
   PC now, and taken as this run's arguments. 0, or 1 refused (said) with nothing changed */
static int setup_take(const char *argv0, char *dir)
{
    static const char again[] = "Start Windows and run SETUP.EXE again.\n";
    char p[PMAX], own[PMAX], at[PMAX], have[24], *buf = malloc(CHS_BYTES + 2);
    STATE *s;
    struct winst w;
    FILE *f;
    unsigned n;
    int i, bad;

    sprintf(p, "%c:\\" CHS_FILE, bootdrv);
    f = buf ? fopen(p, "rb") : NULL;
    if (!f) {
        printf("Cannot read the choices in %s. Nothing changed.\n%s", p, again);
        free(buf);
        return 1;
    }
    n = fread(buf, 1, CHS_BYTES + 1, f);
    bad = ferror(f);
    fclose(f);
    bad = bad || chs_parse(buf, n, chosen);
    free(buf);
    if (bad) {
        printf("The choices in %s are damaged. Nothing changed.\n%s", p, again);
        return 1;
    }
    own_dir(own, argv0);
    if (strcmp(chosen->ver, RDCU_PKG_VERSION) || truename(chosen->source, at) || stricmp(at, own)) {
        printf("The choices in %s were made with another download. Nothing changed.\n%s", p, again);
        return 1;
    }
    s = st_new();
    i = scan_installed(bootdrv, freedos, at, have, s);
    st_free(s);
    bad = i < 0 || strcmp(have, chosen->inst) || !found_there(at, chosen->at);
    for (i = 0; i < chosen->n && !bad; i++) {
        bad = !scan_probe(chosen->win[i].dir, &w) || !chs_same_kind(&w, &chosen->win[i]);
        if (!bad)
            win_put(wins, &nwins, &w);
    }
    if (bad) {
        printf("This PC has changed since the choices were made. Nothing changed.\n%s", again);
        return 1;
    }
    strcpy(dir, chosen->dir);
    std_mode = chosen->std;
    comm_mode = chosen->comm;
    dosdrv = chosen->dos;
    setup_yes = 1;
    return 0;
}

/* the last step before the first change: what this run will do and the user's agreement, or the
   file of choices taken away, so that it is used once (record 0053, sections 3 and 6). 0 go on */
static int setup_confirm(const char *src, const char *dir, const char *cfg, int nowin, int wapi)
{
    char p[PMAX], cd[PMAX];
    int i;

    if (chosen) {
        sprintf(p, "%c:\\" CHS_FILE, bootdrv);
        if (remove(p)) {
            printf("Cannot delete %s. Nothing changed.\n", p);
            return 1;
        }
        return 0;
    }
    /* nobody would see the question where the output goes to a file or to NUL */
    if (setup_yes || !setup_console() || !handle_console(1))
        return 0;
    printf("\nSetup will:\n  copy the driver and its programs to %s\n", dir);
    if (!win9x_installed() || dosdrv)
        printf("  add the driver to %s\n", cfg);
    join(cd, src, CDSYS);
    boot_target(p, "AUTOEXEC.BAT", "FDAUTO.BAT");
    if (!win9x_installed() && (wapi || exists(cd)))
        printf("  add its lines to %s, where they are needed\n", p);
    if (win9x_installed() && dosdrv && join(p, w9dir, "IOS.INI") && exists(p))
        printf("  add the driver to the safe list in %s\n", p);
    for (i = 0; i < nwins && !nowin; i++)
        if (setup_records(&wins[i]))
            printf("  set up %s in %s%s%s\n", win_name(&wins[i]), wins[i].dir,
                   std_mode ? ", with new mouse and sound drivers" :
                   enh_mouse(&wins[i]) ? ", with a new mouse driver" : "",
                   comm_mode ? ", with the serial and printer port driver" : "");
    printf("It keeps a copy of each file it edits. Restart the computer afterwards.\n\n");
    if (ask("Continue"))
        return 0;
    printf(put_back ? "Nothing else changed.\n" : "Nothing changed.\n");
    return 1;
}

/* What the installation there is has, before the first change, and whether there is one at
   all (design record 0055). Its settings file is the one in dir, else the one beside the
   driver a line names, which this run moves; a switch on that line leaves its part out.
   Run from the installation folder (same), the files there say nothing. */
static void parts_look(const char *cfg, const char *dir, int same)
{
    static char __far tail[LMAX];
    char p[PMAX], named[PMAX], driver[PMAX];
    TEXT *t = t_new();
    int i, k, have = 0, line = 0, ini = 0;

    driver[0] = 0;

    tail[0] = 0;
    /* the line whose switches setup_ini carries, chosen as it chooses it: the boot file's,
       else on FreeDOS the one an earlier install wrote into CONFIG.SYS, which is left unread
       there. That other file's line tells of an installation only while its driver is there. */
    for (k = 0; k < 2 && !have && (!k || cfg_fdos); k++) {
        if (k)
            setup_boot_path(p, "CONFIG.SYS");
        else
            strcpy(p, cfg);
        t_free(t);
        t = t_new();
        if (t_load(t, p))
            continue;
        have = cfg_tail(t, tail);
        /* the boot file's first line counts whatever it names; of the other file's, the
           first whose driver is there and is not the one of the package this Setup runs
           from (same), which tells of nothing */
        for (i = 0; i < t->n && !line; i++)
            if (driver_line(t->l[i], SYSFILE, named)) {
                boot_path(p, named, bootdrv);
                if (*p) {
                    int there = exists(p);
                    dir_of(named, p);
                    if (!k || (there && !(same && !stricmp(named, dir)))) {
                        line = 1;
                        strcpy(driver, named);
                    }
                } else if (!k)
                    line = 1;
            }
    }
    /* the default folder's installation, whose line was taken out by hand: setup_moved
       joins its record too */
    join(p, dir, STFILE);
    if (!line && !exists(p)) {
        sprintf(named, "%c:\\RDCUSB", bootdrv);
        join(p, named, STFILE);
        if (stricmp(named, dir) && exists(p)) {
            line = 1;
            strcpy(driver, named);
        }
        join(p, dir, STFILE);
    }
    parts_fresh = !line && !setup_legacy && !exists(p) && !setup_st->nwin;
    join(p, dir, SYSFILE);
    parts_fresh = parts_fresh && (same || !exists(p));
    join(p, dir, DOSINI);
    parts_fresh = parts_fresh && (same || !exists(p));
    t_free(t);
    t = t_new();
    if (!parts_fresh) {
        ini = exists(p) && !ini_load(t, p);
        if (!ini && line && driver[0] && path_join(p, driver, DOSINI))
            ini = exists(p) && !ini_load(t, p);
    }
    parts_before = parts_fresh ? 0 : parts_current(ini ? t : NULL, tail);
    t_free(t);
}

/* The question for the optional parts, asked where Setup asks "Continue": Enter keeps the
   marked ones, which in a new installation are none. */
static void setup_parts(void)
{
    static const char *const name[PART_COUNT] = {
        "Serial ports", "Sound and MIDI", "Cameras", "Thunderbolt and USB4",
        "USB transfers by other programs", "Bluetooth for Windows"
    };
    char line[64];
    unsigned m;
    int i;

    if (parts_set || chosen || setup_yes || !setup_console() || !handle_console(1))
        return;
#ifdef RDC_SCREENS
    if (scr_active()) {
        ui_parts(name);
        return;
    }
#endif
    printf("\nKeyboards, mice, disks and CD drives are always loaded. Optional parts:\n");
    for (i = 0; i < PART_COUNT; i++)
        printf("  %d [%c] %s\n", i + 1, parts_before & (1u << i) ? 'x' : ' ', name[i]);
    for (;;) {
        printf("Numbers to load, 0 for none, A for all, Enter for the marked ones: ");
        fflush(stdout);
        if (!fgets(line, sizeof(line), stdin))
            return;
        if (!parts_answer(line, parts_before, &m))
            break;
    }
    parts_mask = m;
    parts_set = 1;
}

/* the text manual's pages into <dir>\MANUALS, and the one file of an earlier version taken
   out. A page that cannot be copied is said and the install goes on */
static void manuals_install(const char *src, const char *dir)
{
    char man[PKG_PATH], from[PMAX], to[PMAX], sub[PMAX];
    int i, n = 0;

    if (join(to, dir, MANUAL) && exists(to)) {
        _dos_setfileattr(to, _A_NORMAL);
        if (!remove(to))
            lg("deleted %s", to);
    }
    pkg_manuals_dir(man, src);
    if (!man[0] || !join(sub, dir, PKG_MANDIR) || !stricmp(man, sub))
        return;
    if (make_dir(sub)) {
        warn("cannot create %s: the manuals are not installed", sub);
        return;
    }
    for (i = 0; i < PKG_MANUALS; i++) {
        if (!join(from, man, pkg_manual(i)) || !exists(from) || !join(to, sub, pkg_manual(i)))
            continue;
        _dos_setfileattr(to, _A_NORMAL);
        if (put_file(from, to))
            warn("cannot copy %s", to);
        else
            n++;
    }
    say("  %d manual files copied to %s\n", n, sub);
}

static int setup_install(const char *src, char *cfg, char *dir,
                         const char *opts, int nowin, int wapi)
{
    char from[PMAX], to[PMAX], stf[PMAX];
    struct winst w9;
    static char stg[NPKG][PMAX], dst[NPKG][PMAX];
    static char __far src_of[NPKG][PMAX];
    const char *dp[NPKG];
    int i, same, copied = 0, bad, wapi_have;

    if (package_pending(from)) {
        printf("Uninstall is incomplete. Run " UNINEXE " again.\n");
        return 1;
    }
    for (i = 0; pkgfiles[i].name; i++) {
        join(from, src, pkgfiles[i].name);
        if (pkgfiles[i].need && !exists(from)) {
            printf("%s not found. Run " INSTEXE " from the package directory.\n", from);
            return 1;
        }
    }
    same = !stricmp(src, dir);
    bad = stray(cfg, 1);
    boot_target(to, "AUTOEXEC.BAT", "FDAUTO.BAT");
    bad |= stray(to, 1);
    join(to, dir, DOSINI);
    bad |= stray(to, 1);
    join(to, dir, DOSINILOG);
    bad |= stray(to, 0);
    join(to, dir, STFILE);
    bad |= stray(to, 0);
    join(to, dir, STLOG);
    bad |= stray(to, 0);
    for (i = 0; pkgfiles[i].name; i++) {
        if (!stricmp(pkgfiles[i].name, DOSINI) || (same && !pkg_image(pkgfiles[i].name)))
            continue;
        join(to, dir, pkgfiles[i].name);
        bad |= stray(to, 0);
    }
    if (win9x_installed() && dosdrv) {
        if (!w9dir[0]) {
            printf("The Windows directory MSDOS.SYS names cannot be read: nothing changed\n");
            return 1;
        }
        join(to, w9dir, "IOS.INI");
        bad |= stray(to, 1);
    }
    cfg_name = strrchr(cfg, '\\') ? strrchr(cfg, '\\') + 1 : "CONFIG.SYS";
    cfg_fdos = !stricmp(cfg_name, "FDCONFIG.SYS");
    enh_opts = opts;
    snd_opts = opts;
    if (bad || setup_sources(src, dir, cfg, nowin))
        return 1;
    /* the Windows files the plan has this run edit */
    for (i = 0; !nowin && i < nwins; i++) {
        if (!setup_records(&wins[i]))
            continue;
        join(to, wins[i].dir, "WIN.INI");
        bad |= stray(to, 1);
        if (comm_for(&wins[i]))
            bad |= comm_stray(wins[i].dir);
        /* enh_for and bt_line_in too: the bridge's line may be written or taken out there
           (bt_setup) */
        if ((std_mode || enh_mouse(&wins[i]) || enh_sound(&wins[i]) || enh_for(&wins[i]) ||
             bt_line_in(&wins[i])) && !comm_for(&wins[i])) {
            join(to, wins[i].dir, "SYSTEM.INI");
            bad |= stray(to, 1);
        }
        /* the driver destinations, as windows_install copies them: their staged and
           rollback names must be this run's too (the sound ones: design record 0035,
           section 6) */
        if (std_mode || enh_mouse(&wins[i]) || mouse_named(&wins[i]) < 0 ||
            drv_keyed(&wins[i], "RDCUMOUS.DRV")) {
            join(to, wins[i].dir, "SYSTEM\\RDCUMOUS.DRV");
            bad |= stray(to, 0);
        }
        if (std_mode ? wins[i].ver == WV_31 || wins[i].mme : drv_keyed(&wins[i], "RDCUSND.DRV") ||
            (enh_sound(&wins[i]) && (wins[i].ver == WV_31 || wins[i].mme))) {
            join(to, wins[i].dir, "SYSTEM\\RDCUSND.DRV");
            bad |= stray(to, 0);
        }
        if (std_mode ? wins[i].ver == WV_30 : drv_keyed(&wins[i], "RDCUBEEP.DRV") ||
            (enh_sound(&wins[i]) && wins[i].ver == WV_30 && !wins[i].mme)) {
            join(to, wins[i].dir, "SYSTEM\\RDCUBEEP.DRV");
            bad |= stray(to, 0);
        }
    }
    if (bad)
        return 1;
    if (!ed_quiet)
        setup_others(stdout);
    parts_look(cfg, dir, same);
    parts_wapi = wapi;
    setup_parts();
#ifdef RDC_SCREENS
    if (ui_quit) {
        printf(put_back ? "Nothing else changed.\n" : "Nothing changed.\n");
        return 1;
    }
#endif
    if (setup_confirm(src, dir, cfg, nowin, wapi))
        return 1;
#ifdef RDC_SCREENS
    ui_writing = 1;
    ui_run = scr_mark();
#endif
    if (make_dir(dir)) {
        printf("Cannot create %s\n", dir);
        return 1;
    }
    say("Installing to %s\n", dir);
    /* from here to the end Ctrl+C and Ctrl+Break stop nothing */
    signal(SIGINT, SIG_IGN);
    signal(SIGBREAK, SIG_IGN);
    /* the log, from the start of the changes; then the version raised, with the pruned
       Windows list, in a transaction of its own before the package swap (section 10.1) */
    join(to, dir, STLOG);
    lg_open(to);
    lg("RDCUINS " RDCU_PKG_VERSION ": installing to %s%s", dir,
       setup_legacy ? ", over an installation from before versions were recorded" : "");
    join(stf, dir, STFILE);
    if (st_save(journal, stf, setup_st))
        return 1;
    /* from here each original's mark and each written record is saved as it is made */
    st_cur = setup_st;
    strcpy(st_curpath, stf);
    /* every file staged beside its place first, then all swapped in together, so that a
       full disk leaves the files of an earlier installation, and the CONFIG.SYS line that
       loads them, as they were (design record 0009, section 4.1) */
    for (i = 0; pkgfiles[i].name; i++) {
        /* Setup run from the installation folder still brings the images from WIN1-3 */
        if (!pkg_copied(pkgfiles[i].name, src, img_src, dir))
            continue;
        join(from, pkg_image(pkgfiles[i].name) ? img_src : src, pkgfiles[i].name);
        if (!stricmp(pkgfiles[i].name, DOSINI) || !exists(from))
            continue;
        join(dst[copied], dir, pkgfiles[i].name);
        if (pkg_keep(pkgfiles[i].name, exists(dst[copied]))) {
            say("  %s kept: it holds the mixer settings\n", dst[copied]);
            continue;
        }
        f_stage(stg[copied], dst[copied], "$$$");
        strcpy(src_of[copied], from);
        dp[copied] = dst[copied];
        copied++;
    }
    /* every copy named before the first is made: a run cut short leaves names that the
       next run knows as its own */
    if (pk_note(journal, copied, dp))
        return 1;
#ifdef RDC_SCREENS
    /* each copy, the swap, the startup files, each Windows, the end */
    ui_total = copied + (copied ? 1 : 0) + 1 + (nowin ? 0 : nwins) + 1;
#endif
    for (i = 0; i < copied; i++) {
        UI_NEXT();
        if (copy_file(src_of[i], stg[i])) {
            printf("  Cannot copy %s to %s\n", src_of[i], stg[i]);
            /* the failed copy deleted what it made, and made nothing over a name that was
               there: only the earlier files' staged copies, this run's, are deleted */
            while (i)
                remove(stg[--i]);
            pk_note_gone(journal);
            return 1;
        }
    }
    if (copied) {
        for (i = 0; i < copied; i++)
            _dos_setfileattr(dst[i], _A_NORMAL);
        UI_NEXT();
        if (f_replace_all(journal, copied, dp)) {
            printf("  Cannot replace the files in %s; they are as they were\n", dir);
            /* a journal kept for the next run keeps the note with it */
            if (!exists(journal))
                pk_note_gone(journal);
            return 1;
        }
        pk_note_gone(journal);
        for (i = 0; i < copied; i++)
            lg("copied %s", dst[i]);
        say("  %d files copied\n", copied);
    }
    manuals_install(src, dir);
    join(to, dir, UNINEXE);
    if (exists(to) && st_wrote(journal, to))
        warn("cannot write %s", stf);
    join(to, dir, WAPICOM);
    wapi_have = exists(to);
    if (wapi && !wapi_have) {
        warn("%s is not in the package: its line is not written", WAPICOM);
        wapi = 0;
    }
    /* RDCUWAPI.COM from AUTOEXEC.BAT would stay resident under Windows 95/98/ME, which
       takes the controllers (D13), for nothing (question 809) */
    if (wapi && win9x_installed())
        printf("Windows 95/98/ME: " WAPICOM " not added to AUTOEXEC.BAT (load it by hand for MS-DOS mode)\n");
    UI_NEXT();
    /* the DOS of Windows 95/98: Windows' own start is not changed unless asked (/DOS); the
       driver hands the controllers over before Windows starts (D13) */
    if (win9x_installed() && !dosdrv) {
        if (setup_ini(journal, src, dir, opts, NULL, 0))
            return 1;
        if (!cfg_has_driver(cfg))
            printf("Windows 95/98/ME: " SYSFILE " not added to %s (/DOS adds it for DOS)\n", cfg_name);
    } else {
        join(to, dir, CDSYS);
        if (setup_ini(journal, src, dir, opts, cfg, exists(to)))
            return 1;
        /* Windows Me's own start does not load the line (record 0048, section 10.5) */
        if (win9x_installed() && w9dir[0] && scan_probe(w9dir, &w9) == WV_ME)
            printf("Windows Me: its own start does not load the " SYSFILE " line. The driver\n"
                   "serves MS-DOS 8.0 started from a start disk.\n");
        /* Windows 95's I/O supervisor told the driver is safe, so that it keeps its own
           32-bit disk access and shows no warning at its start */
        if (win9x_installed() && ios_edit(ios_install))
            return 1;
        /* MSCDEX in AUTOEXEC.BAT: on a machine with Windows 95/98/ME it would load before
           Windows, which takes the controllers (D13) */
        if (cd_on && win9x_installed())
            printf("Windows 95/98/ME: MSCDEX not added to AUTOEXEC.BAT (load it with " CDOPT " for MS-DOS mode)\n");
        else if (!win9x_installed() && aut_install(dir, cd_on, wapi, wapi_have))
            return 1;
    }
    /* without a line the mouse and sound drivers that need it would leave Windows without
       a pointer */
    /* the images the lines name as written, FreeDOS's carried selector included */
    if (!nowin && !(win9x_installed() && !dosdrv))
        enh_written(src, dir, cfg);
    if ((std_mode || enh_mask) && !nowin && (!cfg_has_driver(cfg) || cfg_driver_gone(cfg))) {
        warn("no startup line loads %s, so Windows' mouse and sound drivers are not replaced", SYSFILE);
        std_mode = 0;
        enh_mask = 0;
    }
    if (!nowin)
        other_version_say();
    for (i = 0; !nowin && i < nwins; i++) {
        say("%s (%s)\n", wins[i].dir, win_name(&wins[i]));
        UI_NEXT();
        /* recorded before its first edit, in a transaction of its own (section 10.1) */
        if (setup_records(&wins[i]) && st_add_win(setup_st, wins[i].dir) > 0 &&
            st_save(journal, stf, setup_st))
            return 1;
        if (windows_install(&wins[i], dir, src))
            return 1;
        if (setup_records(&wins[i]))
            lg("set up Windows %s", wins[i].dir);
    }
    UI_NEXT();
    flush_disks();
    setup_memory(cfg, dir);
    boot_offer(dir);
#ifdef RDC_SCREENS
    if (scr_active())
        ui_restart_ok = cfg_has_driver(cfg);
#endif
    printf("\n" PKG " is installed%s. %s\n"
           "To remove it, run %s\\" UNINEXE ".\n",
           warnings ? " (see the warnings above)" : "",
           cfg_has_driver(cfg) ? "Restart the computer to load it." : "",
           dir);
    return 0;
}

#if !defined(RDCU_RUN_MODEL) && defined(RDC_SCREENS)
/* the last screen and the run's lines once more in plain text: 1 restart now or 0 later as
   the screen's question was answered, -1 where it asked none. A run for SETUP.EXE is asked
   also where no line loads the driver */
static int ui_end(int status)
{
    const char *heading = !status ? "Setup is complete." : ui_quit ? "You quit Setup." : "Setup stopped.";
    unsigned long from = ui_writing ? ui_run : SCR_TAIL;
    int now = -1;

    scrd_flush_keys();
    if (!status && (ui_restart_ok || chosen)) {
        scrd_wait_quiet();
        now = !scr_finish(heading, from, restart_question(std_mode), "Restart now", "Restart later", 0);
    } else
        scr_notice(heading, from);
    scrd_stop();
    scr_replay_end(stdout);
    fflush(stdout);
    return now;
}
#endif

#ifndef RDCU_RUN_MODEL
/* /CHOICES: Windows closed for this run; where it succeeded, the restart that loads the new
   driver is offered; where it failed, the reason stays until a key, since Windows starts as
   soon as this program ends. A run started by hand restarts only where its last screen's
   question was answered so */
int main(int argc, char **argv)
{
    int r, now = -1;

    scan_full = truename;
    scan_rolled = 1;
    r = setup_main(argc, argv);
#ifdef RDC_SCREENS
    if (scr_active())
        now = ui_end(r);
#endif
    if (!chosen || r == 2) {
        if (now == 1)
            restart_now();
        return r;
    }
    if (!r) {
        restart_offer(now, std_mode);
        return r;
    }
    if (!chosen->ver[0] || chosen->to_win) {
        printf("\nPress a key to return to Windows.\n");
        getch();
    }
    return r;
}
#endif

#else /* UNINST */

static void usage(void)
{
    printf("Usage: " UNINEXE " [/K] [/W:windir] [/Y] [/REBOOT]\n\n"
           "  /K         keep the package's files; the startup files and Windows' are changed\n"
           "             all the same\n"
           "  /W:windir  clean only this Windows (default: every Windows found); the rest of\n"
           "             the package goes too where no other Windows needs it\n"
           "  /Y         no questions: changes what it lists without asking\n"
           "  /REBOOT    restart the computer when done (the Uninstall item of Windows 3.x);\n"
           "             it waits for a key first, also with /Y\n\n"
           "It lists what it will change and asks before it changes anything. The files of the\n"
           "folder it was started from are kept, unless CONFIG.SYS loads the driver from there.\n");
}

static int reboot_after;

/* the start partitions RDCUMKB.EXE made, by its RDCUBOOT.SAV at a local fixed drive's root:
   named, not touched (design record 0017, section 9) */
static void boot_named(void)
{
    union REGS r;
    char p[16];
    int d;
    for (d = 2; d < 26; d++) {
        r.x.ax = 0x4409;                        /* remote or SUBST: not looked at */
        r.h.bl = (unsigned char)(d + 1);
        intdos(&r, &r);
        if (r.x.cflag || (r.x.dx & 0x9000))
            continue;
        r.x.ax = 0x4408;                        /* removable: not looked at */
        r.h.bl = (unsigned char)(d + 1);
        intdos(&r, &r);
        if (r.x.cflag || r.x.ax == 0)
            continue;
        sprintf(p, "%c:\\RDCUBOOT.SAV", 'A' + d);
        if (exists(p))
            printf("%c: starts RDCUBOOT, made by " MKBEXE ", and is kept. To undo it, answer N\n"
                   "  and run " MKBEXE " %c: /U first.\n", 'A' + d, 'A' + d);
    }
}

/* Windows and AUTOEXEC edits, said or staged. CONFIG.SYS is handled separately. */
static int edit_all(void)
{
    int i, k, r;

    ed_win_lines = winini_lines;
    memset(comm_refs, uni_unread || uni_starts, sizeof(comm_refs));
    /* a communications file an installation this run does not clean still names is kept, and
       every one where such an installation cannot be read */
    for (k = 0; k < nothers; k++)
        for (i = 0; i < nwins; i++)
            if (!comm_refs[i] && comm_names_in(others[k], NULL, wins[i].dir, 1))
                comm_refs[i] = 1;
    /* the cleaned ones' SYSTEM.INI and WIN.INI are looked at after their edits */
    for (k = 0; k < nwins; k++)
        for (i = 0; i < nwins; i++)
            if (!comm_refs[i] && (comm_names_in(wins[k].dir, "PROGMAN.INI", wins[i].dir, 1) ||
                                  comm_names_in(wins[k].dir, "IOS.INI", wins[i].dir, 1)))
                comm_refs[i] = 1;
    /* every group file this run deletes, known before the first PROGMAN.INI is edited */
    pm_files = grp_file;
    pm_nfiles = nwins;
    for (i = 0; i < nwins; i++)
        if (grp_pick(&wins[i]))
            return -1;
    for (i = 0; i < nwins; i++) {
        if (wins[i].ver < WV_30 || IS9X(&wins[i]) || wfw_clean(&wins[i]))
            continue;
        say("%s (%s)\n", wins[i].dir, win_name(&wins[i]));
        if (windows_remove(&wins[i]))
            return -1;
    }
    /* a batch leaves the DOS lines (record 0048, section 10.1) */
    r = 0;
    if (!uni_batch) {
        if (win9x_installed() && ios_edit(ios_remove))
            return -1;
        r = aut_remove();
    }
    comm_refs_startup();
    return r;
}

/* Do not retire the undo record until the owned files are confirmed gone. Reuse
   the INI transaction so that even a cut in this last edit can be recovered. */
static int comm_cleanup(void)
{
    char drv[PMAX], helper[PMAX];
    const char *dst[COMM_FILES];
    int i, bad = 0;

    dst[COMM_DRIVER] = drv;
    dst[COMM_HELPER] = helper;
    un_plan = 1;
    for (i = 0; i < nwins; i++) {
        if (!comm_goes(i)) {
            comm_free[i] = 0;
            continue;
        }
        if (!join(drv, wins[i].dir, "SYSTEM\\" COMMDRV) ||
            !join(helper, wins[i].dir, "SYSTEM\\" COMMHELP) ||
            comm_delete_files(dst, comm_free[i])) {
            comm_free[i] = 0;
            bad = 1;
        } else if (ini_edit(wins[i].dir, "SYSTEM.INI", comm_finish, wins[i].dir, COMMSEC)) {
            return -1;
        }
    }
    un_plan = 0;
    if (un_begin(journal))
        goto incomplete;
    for (i = 0; i < nwins; i++)
        if (comm_free[i] && ini_edit(wins[i].dir, "SYSTEM.INI", comm_finish, wins[i].dir, COMMSEC))
            goto incomplete;
    if (un_swap(journal))
        goto incomplete;
    return bad ? -1 : 0;

incomplete:
    un_undo(journal);
    return -1;
}

static int edit_config(const char *cfg)
{
    char dir[PMAX] = "";
    return uni_batch ? 0 : cfg_remove(cfg, dir);
}

static int remove_package(const char *dir)
{
    char path[PMAX];
    int n;

    printf("Removing files from %s\n", dir);
    n = un_package_remove(journal, dir, package_names(), UNINEXE, un_log_new);
    if (join(path, dir, PKG_MANDIR))
        rmdir(path);                /* one holding other files stays */
    return n;
}

static int remove_uninstaller(const char *dir, int n)
{
    int i, bad;

    bad = un_file_remove(dir, UNINEXE, &n);
    printf("  %d files deleted\n", n);
    if (bad)
        return bad;
    for (i = 0; i < nwins; i++)
        if (!stricmp(dir, wins[i].dir))
            return 0;
    if (remove_package_dir(dir) == 0)
        printf("  %s removed\n", dir);
    return 0;
}

/* one of the package's drivers deleted from each Windows it is free in, unless a line still
   names it */
static void remove_driver(const char *is_free, const char *name)
{
    int i;

    for (i = 0; i < nwins; i++)
        if (is_free[i] && !drv_named(name))
            drv_remove(wins[i].dir, name);
}

static void remove_windows_files(void)
{
    int i;

    remove_driver(drv_free, "RDCUMOUS.DRV");
    remove_driver(snd_free, "RDCUSND.DRV");
    remove_driver(beep_free, "RDCUBEEP.DRV");
    for (i = 0; i < nwins; i++) {
        if (!grp_file[i][0])
            continue;
        /* gone already, as where two installations have the one file, or deleted, or kept: the
           record becomes a done mark after it, and stays where the file cannot be deleted */
        if ((comm_file_state(grp_file[i]) ? grp_gone(journal, wins[i].dir, grp_file[i]) :
                                            grp_unrecord(journal, wins[i].dir, 1)) < 0)
            warn("cannot write %s", st_curpath);
    }
}

static const char *watch[NPKG + 4];   /* the package's file names, the COMM helper's, the state's and
                                         the log's, watched by un_watch */
typedef char watch_fits[NPKG + 3 <= 64 ? 1 : -1];   /* a bit for each (un_refs) */

#endif /* UNINST */
#endif /* RDCU_UNINST_MODEL */

static int package_finished(const char *dir, int state)
{
    char path[PMAX];

    /* Other package files can remain because a configuration names them. */
    return state == UN_PACKAGE_FINAL && join(path, dir, UNINEXE) &&
           comm_file_state(path) == 0;
}

#ifndef keep_ini_path
#define keep_ini_path(path, dir) join(path, dir, DOSINI)
#endif
#if defined(UNINST) || defined(RDCU_UNINST_MODEL)
/* pkgfiles' names, as un_package_count and un_package_remove take them */
static const char *const *package_names(void)
{
    static const char *names[NPKG + 1];
    int i;

    for (i = 0; pkgfiles[i].name; i++)
        names[i] = pkgfiles[i].name;
    return names;
}
/* the run's log was not there when the files were counted */
static int un_log_new;
#endif

#if !defined(UNINST) || defined(RDCU_UNINST_MODEL)
static int package_pending(char *dir)
{
    char path[PMAX];
    int state = un_package_read(journal, dir);

    if (state > 0 && dir_here(dir)) {
        if (state == UN_PACKAGE_KEEP && keep_ini_path(path, dir) &&
            ini_restore_pending(path) == 0)
            return un_package_finish(journal, 1);
        if (package_finished(dir, state))
            return un_package_finish(journal, 0);
    }
    return state;
}
#endif

#if defined(UNINST) || defined(RDCU_UNINST_MODEL)
#include "rdcuver.h"

/* Setup's state (record 0048, section 10.1): read from the folder the driver is loaded
   from, its recorded Windows installations cleaned first, and each one with nothing
   left taken off its list once the edits are made; kept with /K or by a batch, deleted
   with the files */
static int uni_cleaned;         /* a batch that did all it was to do */
static STATE *uni_st;
static char uni_stdir[PMAX];
static int uni_keep;
#ifdef RDCU_UNINST_MODEL
static int uni_batch, uni_unread, uni_starts;
#endif

/* the installations with cleanup pending, recorded and found, before the choice: in a block
   of their own, outside DGROUP */
#define UNCAND 48
struct uncand {
    struct winst w;
    int state;
    unsigned char rec;
};
static struct uncand *cand;
static int ncand, cand_more;
static int uni_stuck;           /* the installations with something pending that no run can clean yet */
#ifdef RDCU_UNINST_MODEL
static char (*others)[PMAX];
static int nothers;
#endif

/* an installation this run does not clean, once, for the communications driver's references;
   one more than the list holds counts as one that cannot be read */
static void uni_other(const char *dir)
{
    int i;

    for (i = 0; i < nothers; i++)
        if (!stricmp(others[i], dir))
            return;
    if (others && nothers < UNCAND) {
        strcpy(others[nothers++], dir);
    } else {
        uni_unread = 1;
        un_refs_all();
    }
}

static void uni_unreadable(const char *dir)
{
    if (!uni_unread)
        printf("%s cannot be read: the package's files it may name are kept.\n", dir);
    uni_unread = 1;
    un_refs_all();
}

/* an installation's references read, so that a file it still names is kept */
static void uni_scan(const char *dir)
{
    if (un_refs_in(dir))
        uni_unreadable(dir);
}

static void uni_refs(const char *dir)
{
    uni_other(dir);
    uni_scan(dir);
}

/* an installation with nothing for this run to clean, by win_pending's answer; ours, one Setup
   edits the files of */
static void uni_left(const char *dir, int p, int ours)
{
    if (p == WIN_KEPT)
        printf("%s is retained: %s, still named by its lines, %s kept there.\n", dir,
               win_kept_files(), strchr(win_kept_files(), ' ') ? "are" : "is");
    if (p < 0 && ours) {
        /* its cleanup waits for a later run, which finds it by the state kept for it */
        printf("%s is not cleaned: one of its files cannot be read or edited.\n"
               "  The package's files it may name are kept.\n", dir);
        uni_stuck++;
        uni_unread = 1;
        un_refs_all();
    } else if (p < 0) {
        uni_unreadable(dir);
    }
    uni_refs(dir);
}

/* a recorded installation in whose folder no Windows is found. One with an INI file left is
   not gone: its cleanup waits for a later run, which finds it by the state kept for it */
static void uni_absent(const char *dir)
{
    char f[PMAX];

    if ((join(f, dir, "WIN.INI") && comm_file_state(f)) ||
        (join(f, dir, "SYSTEM.INI") && comm_file_state(f)) ||
        (join(f, dir, "PROGMAN.INI") && comm_file_state(f))) {
        printf("%s is not cleaned: Windows is not found there, but some of its files are.\n", dir);
        uni_stuck++;
        uni_unread = 1;
        un_refs_all();
    } else {
        printf("%s is recorded as set up, and holds no Windows installation now.\n", dir);
    }
    uni_refs(dir);
}

/* with /W:dir, the one installation it cleans (record 0048, section 10.1); NULL without */
static const char *uni_only;

/* one installation recorded (rec) or found: probed, once, and kept for the choice where it
   has cleanup pending; one that has none has its references read (section 10.1) */
static void uni_found(const struct winst *w, int rec)
{
    int i, p, ours;

    if (uni_only && !stricmp(uni_only, w->dir))
        return;
    for (i = 0; i < ncand; i++)
        if (!stricmp(cand[i].w.dir, w->dir))
            return;
    for (i = 0; i < nothers; i++)
        if (!stricmp(others[i], w->dir))
            return;
    p = win_pending(w->dir);
    ours = w->ver >= WV_30 && !IS9X(w) && !wfw_clean(w);
    if (!WIN_TODO(p) || !ours) {
        uni_left(w->dir, p, ours);
    } else if (ncand < UNCAND) {
        cand[ncand].w = *w;
        cand[ncand].state = p;
        cand[ncand++].rec = (unsigned char)rec;
    } else {
        cand_more++;
        uni_refs(w->dir);
    }
}

/* whether an installation beside win keeps win's communications pair: one this run does not
   clean, or another candidate, whose lines but for the package's own stay either way */
static int uni_comm_kept(const char *win)
{
    int i;

    if (uni_unread || uni_starts)
        return 1;
    if (uni_only && stricmp(uni_only, win) && comm_names_in(uni_only, NULL, win, 0))
        return 1;
    for (i = 0; i < nothers; i++)
        if (stricmp(others[i], win) && comm_names_in(others[i], NULL, win, 1))
            return 1;
    for (i = 0; i < ncand; i++)
        if (stricmp(cand[i].w.dir, win) && comm_names_in(cand[i].w.dir, NULL, win, 0))
            return 1;
    return 0;
}

/* whether an installation beside win still names win's group file: by its PROGMAN.INI as it
   is now, so after this run's edits those it cleans count too; in the plan, before the edits,
   they are passed over. GRP_LATER for one a later run cleans, else 1, 0, or -1 where one cannot
   be read, and so may name it */
static int uni_grp_kept(const char *win, const char *file)
{
    int i, k, r = uni_unread ? -1 : 0;

    for (i = 0; i < nothers && r <= 0; i++)
        if (stricmp(others[i], win))
            r = grp_named_by(others[i], file, r);
    for (i = 0; i < ncand; i++) {
        for (k = 0; un_plan && k < nwins && stricmp(wins[k].dir, cand[i].w.dir); k++)
            ;
        if (un_plan && k < nwins)
            continue;
        if (stricmp(cand[i].w.dir, win)) {
            k = grp_named_by(cand[i].w.dir, file, 0);
            if (k > 0)
                return GRP_LATER;
            if (k < 0 && !r)
                r = -1;
        }
    }
    return r;
}

/* the candidates with only files left probed again, once the references that deletion honours
   are read (section 10.1): a driver that a line of another installation names is kept wherever
   it is, so one whose only remains are such drivers has nothing pending. Those a choice took
   (took, NULL before it) are passed over. Returns how many went */
static int uni_again(unsigned char *took)
{
    int i, k, p;

    for (i = k = 0; i < ncand; i++) {
        if (cand[i].state == WIN_FILES && !(took && took[i]) &&
            (p = win_pending(cand[i].w.dir)) != WIN_FILES) {
            uni_left(cand[i].w.dir, p, 1);
            continue;
        }
        if (took)
            took[k] = took[i];
        cand[k++] = cand[i];
    }
    i = ncand - k;
    ncand = k;
    return i;
}

/* the choice of what this run cleans, made once every installation is known, so that the
   order they were found in does not matter (section 10.1): with /W:dir that one, else at most
   16, those that fewer batches left pending first, then those with entries left, and of each
   kind the recorded ones first; where more have cleanup pending, a batch: the rest named */
static void uni_choose(void)
{
    int st[UNCAND], tries[UNCAND], ord[MAXWIN], i, k, m = 0, todo;
    unsigned char rec[UNCAND], took[UNCAND];

    memset(took, 0, sizeof(took));
    /* the lines of one with only files left stay as they are, cleaned or not; beside /W:dir
       every other one's do */
    for (i = 0; i < ncand; i++)
        if (uni_only || cand[i].state == WIN_FILES)
            uni_scan(cand[i].w.dir);
        else
            un_refs_left(cand[i].w.dir);
    uni_again(NULL);
    todo = ncand;
    nwins = 1;
    if (!uni_only) {
        for (i = 0; i < ncand; i++) {
            st[i] = cand[i].state;
            rec[i] = cand[i].rec;
            tries[i] = st_tries(uni_st, cand[i].w.dir);
        }
        m = un_choose(st, rec, tries, ncand, MAXWIN, ord, &todo);
        nwins = 0;
        for (k = 0; k < m; k++) {
            wins[nwins++] = cand[ord[k]].w;
            took[ord[k]] = 1;
        }
    }
    /* one that cannot be cleaned yet makes a batch too, named before this */
    uni_batch = uni_stuck > 0;
    if (todo + cand_more <= m)
        return;
    for (i = 0; i < ncand; i++)
        if (!took[i])
            uni_refs(cand[i].w.dir);
    todo -= uni_again(took);
    uni_batch = uni_stuck > 0;
    if (todo + cand_more <= m)
        return;
    uni_batch = 1;
    if (uni_only)
        printf("These Windows installations also have this package's changes,\n"
               "and are cleaned by a run without /W:\n");
    else
        printf("%d Windows installations have this package's changes. This run cleans %d of them,\n"
               "and these after a run again:\n", todo + cand_more, m);
    for (i = 0; i < ncand; i++)
        if (!took[i])
            printf("  %s\n", cand[i].w.dir);
    if (cand_more)
        printf("  and %d more\n", cand_more);
    printf("\n");
}

/* a batch's installations that are still pending counted, so that the next batch takes every
   other one before them (section 10.1) */
static void uni_tried(void)
{
    int i;

    if (uni_batch && !uni_only && uni_st)
        for (i = 0; i < nwins; i++)
            st_tried(uni_st, wins[i].dir, WIN_TODO(win_pending(wins[i].dir)));
}

/* a batch that ends before its edits, stopped by one of its installations or with nothing to
   change, is counted all the same, so that the next takes others */
static void uni_stopped(void)
{
    uni_tried();
    if (uni_batch && !uni_only && st_keep(journal))
        printf("  Cannot write %s\n", st_curpath);
}

static int uni_state_done(void)
{
    int i;

    /* an installation whose cleanup did not finish is named, and a later batch takes it
       after the others (section 10.1) */
    for (i = 0; i < nwins; i++)
        if (win_pending(wins[i].dir) == WIN_FILES)
            printf("%s is incomplete: a file of the package is left there.\n",
                   wins[i].dir);
    if (!uni_st || !st_curpath[0] || (!uni_keep && !uni_batch))
        return 0;
    uni_tried();
    st_prune(uni_st, win_pending);
    return st_save(journal, st_curpath, uni_st);
}

/* the owner files of the other rdc packages (section 10.5), for the validity of a saved
   value: rdc-winhid's RDCHOWN.INI at the boot drive's root, the platform's PLATOWN.LST in the
   folder its PLATDRV.SYS line names */
static void uni_owners(TEXT *t)
{
    char driver[PMAX], full[PMAX], dir[PMAX];
    int i;

    sprintf(ed_hidown, "%c:\\RDCHOWN.INI", bootdrv);
    if (!exists(ed_hidown))
        ed_hidown[0] = 0;
    for (i = 0; i < t->n && !ed_platown[0]; i++)
        if (dev_line(t->l[i], "PLATDRV.SYS", driver, NULL)) {
            boot_path(full, driver, bootdrv);
            if (*full) {
                dir_of(dir, full);
                if (!join(ed_platown, dir, "PLATOWN.LST") || !exists(ed_platown))
                    ed_platown[0] = 0;
            }
        }
}

/* the folder the state is read from: the pending removal's, else the one the first line of
   the driver names, in FreeDOS's FDCONFIG.SYS where it is there and then in CONFIG.SYS, else this program's own where the state is there, else the
   default where the driver is there */
static void uni_state_read(const char *pending, const char *own, const char *def, const char *only)
{
    static const char *const files[] = { "FDCONFIG.SYS", "CONFIG.SYS" };
    char cfg[PMAX], driver[PMAX], full[PMAX], path[PMAX];
    struct winst w;
    TEXT *t;
    int i, k, r;

    uni_stdir[0] = ed_platown[0] = 0;
    uni_only = only;
    ed_comm_kept = uni_comm_kept;
    ed_grp_kept = uni_grp_kept;
    if (uni_st)
        st_free(uni_st);
    if (pending)
        strcpy(uni_stdir, pending);
    for (k = 0; k < 2; k++) {
        sprintf(cfg, "%c:\\%s", bootdrv, files[k]);
        t = t_new();
        if (t_load(t, cfg))
            t->n = 0;
        uni_owners(t);
        for (i = 0; i < t->n && !uni_stdir[0]; i++)
            if (dev_line(t->l[i], SYSFILE, driver, NULL)) {
                boot_path(full, driver, bootdrv);
                if (*full)
                    dir_of(uni_stdir, full);
            }
        t_free(t);
    }
    if (!pending) {
        if (uni_stdir[0] && !dir_here(uni_stdir))
            uni_stdir[0] = 0;
        /* the folder this program is in, where Setup's state is there: with the driver's line
           taken out by hand nothing else names it */
        if (!uni_stdir[0] && join(path, own, STFILE) && exists(path))
            strcpy(uni_stdir, own);
        if (!uni_stdir[0] && join(path, def, SYSFILE) && exists(path))
            strcpy(uni_stdir, def);
    }
    /* with no state of its own the run keeps one in memory, so that nothing is given
       back whole without a record (section 10.3) */
    uni_st = st_new();
    st_cur = uni_st;
    st_curpath[0] = 0;
    if (!uni_stdir[0] || !join(path, uni_stdir, STFILE))
        return;
    r = st_read(path, uni_st);
    if (r) {
        if (r != 1)
            printf("%s %s: its list of Windows installations is not used.\n", path,
                   r == ST_DAMAGED ? "is damaged" : "cannot be read");
        memset(uni_st, 0, sizeof(*uni_st));
        return;
    }
    strcpy(st_curpath, path);
    for (i = 0; i < uni_st->nwin; i++) {
        if (!scan_probe(uni_st->win[i], &w)) {
            uni_absent(uni_st->win[i]);
        } else {
            /* the scan after this adds the others, a directory found twice once */
            uni_found(&w, 1);
        }
    }
}

/* the installations that a state in this program's own folder, or the default one, records beside
   the state this run goes by, with their records: found like the scan's, which may not reach
   them */
static void uni_state_beside(const char *own, const char *def)
{
    const char *dirs[2];
    char path[PMAX];
    struct winst w;
    STATE *s;
    int i, k;

    dirs[0] = own;
    dirs[1] = def;
    for (k = 0; k < 2; k++) {
        if (!stricmp(dirs[k], uni_stdir) || (k && !stricmp(own, def)) ||
            !join(path, dirs[k], STFILE) || !exists(path))
            continue;
        s = st_new();
        if (!st_read(path, s)) {
            /* their records first, for a whole original; with no room the removal goes by keys */
            st_merge(uni_st, s);
            for (i = 0; i < s->nwin; i++)
                if (scan_probe(s->win[i], &w))
                    uni_found(&w, 1);
        }
        st_free(s);
    }
}

/* the folder of the log: the one whose files the run removes, or the one whose state a batch
   keeps; "" for none */
static const char *uni_logdir(const char *dir)
{
    return dir[0] || !uni_batch || !st_curpath[0] ? dir : uni_stdir;
}

static int keep_ini(const char *dir)
{
    char path[PMAX];
    return !keep_ini_path(path, dir) || ini_restore(journal, path, 1);
}

/* The helper is a program: a line of a file that was read may start it, by
   any path, and no line of setup's own names it. Its driver stays with it. */
static void comm_refs_startup(void)
{
    if (drv_named(COMMHELP))
        memset(comm_refs, 1, sizeof(comm_refs));
}

/* Whether the communications files of this Windows are deleted. */
static int comm_goes(int i)
{
    return comm_free[i] && !comm_refs[i];
}

/* whether the edits left something for another run (said): a failed step, or a file in a
   Windows folder that could not be deleted, which with /K no step of the package's files says */
static int uni_incomplete(int bad, int keep)
{
    if (!bad && !un_left)
        return 0;
    printf(bad == -2 ? "Nothing changed.\n" :
           keep ? "Uninstall is incomplete. Run " UNINEXE " /K again to keep the package.\n" :
           "Uninstall is incomplete. Run " UNINEXE " again.\n");
    return 1;
}

static int uninstall(int argc, char **argv)
{
    char dir[PMAX] = "", own[PMAX], win[PMAX] = "", f[PMAX], cfg[PMAX];
    char def[PMAX], pending[PMAX], ownsys[PMAX];
    int i, keep = 0, n = 0, bad, yes = 0, defer_cfg = 0, retry;

    bootdrv = boot_drive();
    _harderr(critical_error);
    printf(PKG " uninstall\n\n");
    grp_file = calloc(MAXWIN, PMAX);
    grp_buf = malloc(GRPREAD);
    cand = calloc(UNCAND, sizeof(*cand));
    others = calloc(UNCAND, PMAX);
    ncand = cand_more = nothers = uni_batch = un_left = uni_unread = uni_stuck = 0;
    if (!grp_file || !grp_buf || !cand || !others) {
        printf("Not enough memory.\n");
        return 1;
    }
    for (i = 1; i < argc; i++) {
        char *a = argv[i];
        if ((a[0] == '/' || a[0] == '-') && !stricmp(a + 1, "K"))
            keep = 1;
        else if ((a[0] == '/' || a[0] == '-') && !stricmp(a + 1, "REBOOT"))
            reboot_after = 1;
        else if ((a[0] == '/' || a[0] == '-') && !stricmp(a + 1, "Y"))
            yes = 1;
        else if ((a[0] == '/' || a[0] == '-') && !strnicmp(a + 1, "W:", 2) && a[3] && strlen(a + 3) < PMAX) {
            strcpy(win, a + 3);
            strip_slash(win);
        }
        else {
            usage();
            return (a[1] == '?') ? 0 : 1;
        }
    }
    if (windows_running()) {
        printf("Please exit Windows (or the task switcher) and run " UNINEXE " from DOS.\n");
        return 2;
    }
    comm_fullpath = truename;
    if (recover())
        return 1;
    retry = un_package_read(journal, pending);
    if (retry < 0 || (retry && (!dir_here(pending) || !join(f, pending, SYSFILE)))) {
        printf("Uninstall is incomplete. Run " UNINEXE " again.\n");
        return 1;
    }
    if (package_finished(pending, retry)) {
        if (!un_package_finish(journal, 0))
            return 0;
        printf("Uninstall is incomplete. Run " UNINEXE " again.\n");
        return 1;
    }
    if (retry == UN_PACKAGE_KEEP)
        keep = 1;
    sprintf(def, "%c:\\RDCUSB", bootdrv);
    /* the package's files watched from the start: the references of every installation this
       run does not clean are read as each is found (record 0048, section 10.1) */
    for (i = 0; pkgfiles[i].name; i++)
        watch[i] = pkgfiles[i].name;
    watch[i++] = COMMHELP;
    watch[i++] = STFILE;
    watch[i++] = STLOG;
    watch[i] = NULL;
    un_watch(watch);
    full_name(win);
    if (win[0] && !scan_probe(win, &wins[0])) {
        printf("No Windows installation in %s\n", win);
        return 1;
    }
    /* the startup files are read before anything is chosen, for a batch edits none of them: a
       line that names a Windows driver of the package keeps it, and one that names the
       communications driver or its helper keeps the pair in every Windows */
    sprintf(f, "%c:\\", bootdrv);
    uni_starts = un_refs_startup(f, win9x_installed() ? w9dir : "");
    /* what the installation of /W: goes on naming is kept in the others too */
    if (win[0]) {
        if (wins[0].ver < WV_30 || IS9X(&wins[0]) || wfw_clean(&wins[0]))
            uni_refs(wins[0].dir);      /* none of its files is edited: all it names is kept */
        else
            un_refs_left(wins[0].dir);
    }
    own_dir(own, argv[0]);
    uni_state_read(retry ? pending : NULL, own, def, win[0] ? wins[0].dir : NULL);
    /* with /W:dir the scan too: an installation set up by an earlier build has no key, and
       its references and its cleanup count all the same (record 0048, section 10.1) */
    uni_state_beside(own, def);
    win_scan();
    uni_choose();
    sprintf(cfg, "%c:\\CONFIG.SYS", bootdrv);
    bad = stray(cfg, 1);
    sprintf(f, "%c:\\AUTOEXEC.BAT", bootdrv);
    bad |= stray(f, 1);
    sprintf(f, "%c:\\FDCONFIG.SYS", bootdrv);
    bad |= stray(f, 1);
    sprintf(f, "%c:\\FDAUTO.BAT", bootdrv);
    bad |= stray(f, 1);
    for (i = 0; i < nwins; i++) {
        if (wins[i].ver < WV_30 || IS9X(&wins[i]) || wfw_clean(&wins[i]))
            continue;
        join(f, wins[i].dir, "SYSTEM.INI");
        bad |= stray(f, 1);
        join(f, wins[i].dir, "WIN.INI");
        bad |= stray(f, 1);
        join(f, wins[i].dir, "PROGMAN.INI");
        bad |= stray(f, 1);
    }
    if (win9x_installed()) {
        if (!w9dir[0]) {
            printf("The Windows directory MSDOS.SYS names cannot be read: nothing changed\n");
            return 1;
        }
        join(f, w9dir, "IOS.INI");
        bad |= stray(f, 1);
    }
    if (bad) {
        uni_stopped();
        return 1;
    }
    /* the first pass reads every file and says what will change; nothing is written */
    printf("What will be changed:\n\n");
    un_plan = 1;
    if (edit_all() || (!uni_batch && cfg_remove(cfg, dir))) {
        printf("Nothing changed.\n");
        uni_stopped();
        return 1;
    }
    /* the drivers in each Windows' SYSTEM directory, said once every file has been read, so
       that a driver a later file still names is said kept (drv_named) */
    for (i = 0; i < nwins; i++) {
        static const char *const dn[] = { "RDCUMOUS.DRV", "RDCUSND.DRV", "RDCUBEEP.DRV",
                                          COMMDRV, COMMHELP };
        char installed[sizeof("SYSTEM\\12345678.123")];
        typedef char system_driver_path_fits[
            sizeof(installed) >= sizeof("SYSTEM\\RDCUMOUS.DRV") &&
            sizeof(installed) >= sizeof("SYSTEM\\RDCUSND.DRV") &&
            sizeof(installed) >= sizeof("SYSTEM\\RDCUBEEP.DRV") &&
            sizeof(installed) >= sizeof("SYSTEM\\" COMMDRV) &&
            sizeof(installed) >= sizeof("SYSTEM\\" COMMHELP) ? 1 : -1];
        const char *fl[sizeof(dn) / sizeof(dn[0])];
        unsigned d;
        fl[0] = drv_free;
        fl[1] = snd_free;
        fl[2] = beep_free;
        fl[3] = comm_free;
        fl[4] = comm_free;
        for (d = 0; d < sizeof(dn) / sizeof(dn[0]); d++) {
            int comm = d >= 3;

            sprintf(installed, "SYSTEM\\%s", dn[d]);
            if (!join(f, wins[i].dir, installed))
                continue;
            if (comm ? !(fl[d][i] & (1 << (d - 3))) : !fl[d][i] || !exists(f))
                continue;
            if (comm ? !comm_goes(i) : drv_named(dn[d])) {
                printf("%s is kept: a line still names it\n", f);
                continue;
            }
            if (comm) {
                defer_cfg = 1;
                printf("%s to be removed if present\n", f);
            } else
                printf("%s to be deleted\n", f);
            un_changes++;
        }
    }
    /* the folder this program was started from may be the installation source or a backup:
       its files are deleted only where CONFIG.SYS loads the driver from it */
    sprintf(def, "%c:\\RDCUSB", bootdrv);
    join(f, def, SYSFILE);
    if (uni_batch) {
        /* a batch changes only Windows installations and the state (section 10.1); where an
           earlier run's removal of the package's files is not finished, its note stays for
           the run that is not a batch */
        dir[0] = 0;
        printf("The package's files and its DOS lines are kept until every Windows\n"
               "installation is cleaned.\n");
    } else if (retry) {
        if (cfg_nodir || (dir[0] && stricmp(dir, pending))) {
            printf("Uninstall is incomplete. Run " UNINEXE " again.\n");
            return 1;
        }
        strcpy(dir, pending);
        un_changes++;
    } else if (!dir[0] && !cfg_named && !stricmp(own, uni_stdir) && dir_here(own) &&
               st_installed(own) && join(ownsys, own, SYSFILE) && exists(ownsys))
        /* no line names a folder, and Setup's state says it installed into this one, not
           into a folder this one was copied from */
        strcpy(dir, own);
    else
        uni_dir(dir, own, def, dir_here(def) && exists(f), cfg_named);
    /* the state is the folder's whose files this run removes, or, where it removes none, the
       one it read, which stays: one of another folder rules the edits, and is not written */
    if (!uni_batch && dir[0] && stricmp(dir, uni_stdir))
        st_curpath[0] = 0;
    if (!keep && dir[0]) {
        for (i = 0; pkgfiles[i].name; i++) {
            join(f, dir, pkgfiles[i].name);
            if (!exists(f))
                continue;
            if (drv_named(pkgfiles[i].name))
                printf("%s is kept: a line still names it\n", f);
            else
                n++;
        }
        un_changes += n;
        /* said: every file the removal deletes, as counted after it.  The manual, the state
           and the log start no removal by themselves */
        if (un_changes)
            n = un_package_count(dir, package_names(), &un_log_new);
        printf("%s\n  %d files to be deleted\n", dir, n);
    }
    if (keep && dir[0]) {
        int pending_ini;
        if (!keep_ini_path(f, dir) || (pending_ini = ini_restore_pending(f)) < 0) {
            printf("Uninstall is incomplete. Run " UNINEXE " /K again to keep the package.\n");
            return 1;
        }
        if (pending_ini) {
            printf("%s to be restored\n", f);
            un_changes++;
        }
        printf("The files in %s are kept.\n", dir);
    }
    if (cfg_nodir && stricmp(cfg_far, own))
        printf("The files in %s are kept.\n", cfg_far);
    if (stricmp(dir, own))
        printf("The files in %s are kept.\n", own);
    boot_named();
    if (!un_changes) {
        /* what is left beyond this run is said: not done, so not 0 */
        if (uni_batch) {
            printf("\nNothing can be removed by this run: the Windows installations named above\n"
                   "still have this package's changes.\n");
            uni_stopped();
            return 1;
        }
        printf("\nNothing to remove.\n");
        return 0;
    }
    if (!yes && !ask("\nContinue")) {
        printf(put_back ? "Nothing else changed.\n" : "Nothing changed.\n");
        return 1;
    }
    printf("\n");
    warnings = 0;
    /* the log: this run's lines after Setup's, deleted with the files (section 10.3); a
       batch's go to the folder whose state it keeps */
    if (uni_logdir(dir)[0] && join(f, uni_logdir(dir), STLOG)) {
        lg_open(f);
        lg("RDCUUNI " RDCU_PKG_VERSION ": removing from %s%s", uni_logdir(dir),
           uni_batch ? ", Windows installations only" : keep ? ", the files kept" : "");
    }
    uni_keep = keep || !dir[0];
    un_state = uni_state_done;
    /* from here to the end Ctrl+C and Ctrl+Break stop nothing */
    signal(SIGINT, SIG_IGN);
    signal(SIGBREAK, SIG_IGN);
    bad = un_apply(journal, cfg, dir, keep, defer_cfg,
                   edit_all, edit_config, remove_windows_files, comm_cleanup,
                   remove_package, remove_uninstaller, keep_ini);
    flush_disks();
    if (uni_incomplete(bad, keep))
        return 1;
    if (uni_batch) {
        printf("\nThe Windows installations above are cleaned. Run " UNINEXE " again for the\n"
               "rest; the package is removed by the run that cleans the last of them.\n");
        uni_cleaned = 1;
        return 1;
    }
    printf("\n" PKG " is uninstalled%s.\n"
           "It stays in memory until the computer is restarted.\n",
           warnings ? " (see the warnings above)" : "");
    return 0;
}

#ifndef RDCU_UNINST_MODEL
/* /REBOOT: Windows 3.x closed for the uninstaller and would start again with the driver
   still in memory; the computer restarts instead */
int main(int argc, char **argv)
{
    int r;

    scan_full = truename;
    r = uninstall(argc, argv);
    if (!reboot_after)
        return r;
    if (r && !uni_cleaned) {
        printf("\nPress a key to leave the uninstaller.\n");
        getch();
        return r;
    }
    restart_pc();
    return 0;
}
#endif
#endif /* UNINST or RDCU_UNINST_MODEL */
#endif /* RDCU_SETUP_MODEL */
