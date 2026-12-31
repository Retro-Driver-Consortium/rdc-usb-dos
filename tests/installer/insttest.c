/* insttest.c - the host test of the installer's editing (src/installer/rdcuedit.c,
   design record 0009, sections 4 and 5), on the fixture files of tests/installer/fixtures.

   Written new in rdc-usb-dos; test code, not a driver of this project.

   Built for the build host by Open Watcom 2's wcl386 (-bt=nt on Windows, -bt=linux on
   Linux) with rdcuedit.c. Each case loads a fixture, makes the installer's edit and
   compares the text with the fixture of the result; makes the edit again, which must
   leave the text as it was (a second run); makes the uninstaller's edit and compares
   the text with the first fixture, or with the fixture of the uninstalled result where
   the uninstall cannot give the original back. The warnings each edit gives are
   counted. Then the cases of the review's findings: the configurations of a
   multi-configuration CONFIG.SYS ([COMMON], INCLUDE=, a file no one place serves), CR
   alone as a line end and a read error, a SYSTEM.INI with no room, a saved mouse driver
   that is no file name or a device's; the configurations the installer cannot read
   whole (17 menu items, 6,000 commands, INCLUDE= cycles, a block name of 71
   characters) and a configuration with no XMS driver, each left as it was;
   the Setup refusal for other DOS USB drivers and active WINUSB Windows parts;
   and the replacement of files under the journal: a rename failing at each step and
   never more than one live file missing at a rename, a power loss at each rename and
   the next run's recovery, a failed restore, a failing write of the journal, a failing
   delete in the recovery and its retry, the journal cut at every byte of its last
   record, a stale journal whose names were used again, a journal naming another file,
   a staged name appearing as it is made, a rollback name already there; a journal damaged
   after its renames, from which only a file that is gone is put back, and the rollback
   copies of the fixed names with no journal; journals not in their form (a NUL, an empty,
   a suffixed, an overflowing or a lower-case number, a count past 32 bits, one name twice,
   two names sharing a staged name), each changing nothing; an error looking for a file;
   and the names the journal may record; the staged and rollback names each run checks before
   it starts, a kept original's included, and a staged or rollback name there before a copy
   (a kept original's, a sound driver's) left as it was; a journal or note of each version
   settled in its own version's names, the other scheme's left. And the CD device (design record 0009, section
   4.10): RDCUCD.SYS after the driver in a plain and a multi-configuration file and moved
   there from an earlier line with its switch kept, LASTDRIVE=Z written before the first
   block or a LASTDRIVE line kept, MSCDEX's line in AUTOEXEC.BAT written or given
   /D:RDCUCD01 and /L: (LH's own /L: passed over, an /L: there kept), each made twice and
   undone with the kept original and without, no room for each, /R:n read as the driver
   reads it. And the sound drivers (design record 0035, sections 6 and 7): the wave, MIDI
   and aux keys of SYSTEM.INI given to RDCUSND.DRV, Windows 3.0's [boot] sound.drv to
   RDCUBEEP.DRV, only where the installer copied that driver, each driver replaced kept in
   [RdcUsb] for the uninstaller, the keys taken out again where the file had none and the
   [drivers] section with them, and no room for the saved keys. And the uninstaller
   (design record 0009, sections 5.1 and 5.2): the folder
   whose files it deletes, a path of a CONFIG.SYS line with no drive or no folder, a line
   that names the driver in a way the edit does not read, a network's or a substituted
   drive's path, and the answers to its question; and its files replaced all or none
   (section 5.3), each step stopped at or failing in turn and the next run settling it.
   Usage: insttest FIXTURES [OUTDIR] [--map FILE] [--only NAME[,NAME...]]
   With OUTDIR every result is also written there, and the files of the
   replacement are made there (else in the current directory) and deleted.
   --map writes every check with its section. --only selects sections.
   Exit 0 when every check passes, 1 on failure, 2 for invalid usage. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#ifdef __LINUX__
#include <unistd.h>
#ifndef S_IREAD
#define S_IREAD S_IRUSR
#define S_IWRITE S_IWUSR
#endif
#define MKDIR(p) mkdir(p, 0777)
#else
#include <io.h>
#include <direct.h>
#define MKDIR(p) mkdir(p)
#endif
#include "rdcuedit.h"
#include "rdcuwins.h"

static int warnings, fails, checks;
static const char *fix, *outdir, *section;
static const char *map_path;
static char *map_buffer;
static size_t map_used, map_capacity;
static int map_error;

void warn(const char *msg, const char *arg)
{
    printf("  WARNING: ");
    printf(msg, arg);
    printf("\n");
    warnings++;
}

static TEXT *load(const char *name)
{
    char p[260];
    TEXT *t = t_new();
    sprintf(p, "%s/%s", fix, name);
    if (t_load(t, p)) {
        printf("FAIL: cannot read %s\n", p);
        exit(1);
    }
    return t;
}

static void put(TEXT *t, const char *name)
{
    char p[260];
    FILE *f;
    if (!outdir)
        return;
    sprintf(p, "%s/%s", outdir, name);
    f = fopen(p, "wb");
    if (f) {
        t_write(t, f);
        fclose(f);
    }
}

/* what the runs print by the thousand sent to a file; a failed check prints again */
static int loud = -1;
static char qp[260];

static void quiet(int on)
{
    int h;
    fflush(stdout);
    if (on && loud < 0) {
        sprintf(qp, "%s/QUIET.TMP", outdir ? outdir : ".");
        h = open(qp, O_WRONLY | O_CREAT | O_TRUNC, 0600);
        if (h < 0)
            return;
        loud = dup(1);
        dup2(h, 1);
        close(h);
    } else if (!on && loud >= 0) {
        dup2(loud, 1);
        close(loud);
        loud = -1;
        remove(qp);
    }
}

static void map_append(const char *what, const char *name)
{
    size_t len = strlen(section) + strlen(name) + strlen(what) + 4;
    size_t capacity;
    char *buffer;

    if (len >= map_capacity - map_used) {
        capacity = map_capacity ? map_capacity : 4096;
        while (len >= capacity - map_used) {
            if (capacity > (size_t)-1 / 2) {
                map_error = 1;
                return;
            }
            capacity *= 2;
        }
        buffer = realloc(map_buffer, capacity);
        if (!buffer) {
            map_error = 1;
            return;
        }
        map_buffer = buffer;
        map_capacity = capacity;
    }
    sprintf(map_buffer + map_used, "%s\t%s: %s\n", section, name, what);
    map_used += len;
}

static void check(int ok, const char *what, const char *name)
{
    checks++;
    if (map_path && !map_error)
        map_append(what, name);
    if (!ok) {
        fails++;
        quiet(0);
        printf("FAIL: %s: %s\n", name, what);
    }
}

static void same(TEXT *t, const char *want, const char *what, const char *name)
{
    char p[260];
    TEXT *w = t_new();
    int i;
    sprintf(p, "%s/%s", fix, want);
    if (t_load(w, p)) {
        check(0, "no fixture of the result", name);
        t_free(w);
        return;
    }
    check(t_same(t, w), what, name);
    if (!t_same(t, w))
        for (i = 0; i < t->n || i < w->n; i++)
            if (i >= t->n || i >= w->n || strcmp(t->l[i], w->l[i])) {
                printf("  line %d: have \"%s\", want \"%s\"\n", i + 1,
                       i < t->n ? t->l[i] : "(none)", i < w->n ? w->l[i] : "(none)");
                break;
            }
    t_free(w);
}

static void add(TEXT *t, const char *s)
{
    t_room(t, t->n + 1);
    t->l[t->n] = malloc(strlen(s) + 1);
    strcpy(t->l[t->n++], s);
}

static TEXT *copy(TEXT *t)
{
    TEXT *c = t_new();
    int i;
    for (i = 0; i < t->n; i++)
        add(c, t->l[i]);
    return c;
}

/* ---------------------------------------------------------------- CONFIG.SYS */

struct cfgcase {
    const char *in, *out, *unin;    /* out: NULL when nothing is written; unin: NULL when the
                                       uninstall gives in back */
    const char *opts;               /* /O's switches, or NULL */
    int ret, warns, removed;
};

static const struct cfgcase cfgs[] = {
    { "cfgplain.cfg", "cfgplain.out", NULL, NULL, 0, 0, 1 },
    { "cfgmenu.cfg", "cfgmenu.out", NULL, NULL, 0, 0, 2 },
    { "cfgold.cfg", "cfgold.out", "cfgold.unn", NULL, 2, 0, 1 },
    { "cfgold.cfg", "cfgoldo.out", "cfgold.unn", "/R:4 /SPEED:150", 2, 0, 1 },
    { "cfgq.cfg", "cfgq.out", NULL, NULL, 0, 0, 1 },
    /* The physical-line fixtures are also used to check ordering across blocks. */
    { "cfgcomm.cfg", "cfgcomm.out", NULL, NULL, 0, 0, 2 },
    { "cfginc.cfg", "cfginc.out", NULL, NULL, 0, 0, 2 },
    { "cfgbad.cfg", NULL, NULL, NULL, CFG_NOPLACE, 1, 0 },
    /* question 137, "Warn only": no XMS driver, nothing written, no HIMEM.SYS line */
    { "cfgnoxms.cfg", NULL, NULL, NULL, CFG_NOXMS, 1, 0 },
};

static void cfg_case(const struct cfgcase *c, int k)
{
    char name[64], dir[PMAX];
    TEXT *orig = load(c->in), *t = load(c->in), *t2;
    int r;

    sprintf(name, "CONFIG.SYS case %d (%s)", k, c->in);
    warnings = 0;
    r = cfg_add(t, "C:\\RDCUSB", c->opts);
    check(r == c->ret, "the result", name);
    check(warnings == c->warns, "warnings", name);
    if (!c->out) {
        check(t_same(t, orig), "nothing written", name);
        t_free(t);
        t_free(orig);
        return;
    }
    same(t, c->out, "the installed text", name);
    check(cfg_check(t) == 0, "every configuration loads the driver once, in its place", name);
    put(t, c->out);

    t2 = copy(t);
    r = cfg_add(t2, "C:\\RDCUSB", NULL);
    check(r == c->removed, "a second run finds the lines of the first", name);
    check(t_same(t, t2), "a second run leaves the text as it was", name);
    t_free(t2);

    dir[0] = 0;
    r = cfg_del(t, dir, 'C');
    check(r == c->removed, "the lines taken out", name);
    check(!strcmp(dir, "C:\\RDCUSB"), "the directory read from the line", name);
    if (c->unin) {
        same(t, c->unin, "the uninstalled text", name);
        put(t, c->unin);
    } else
        check(t_same(t, orig), "the uninstall gives the original back", name);
    t_free(t);
    t_free(orig);
}

/* ---------------------------------------------------------------- INI files */

struct inicase {
    const char *in, *out, *unin;
    int (*inst)(TEXT *, const char *);
    int (*rem)(TEXT *, const char *);
    int restored;                   /* SYSTEM.INI: mouse_restored after the uninstall */
    const char *old;                /* SYSTEM.INI: the mouse driver put back */
    const char *arg;                /* what the edit is given: "" mouse only, "w" and "b"
                                       the sound drivers of design record 0035, NULL the
                                       WIN.INI's helper path */
};

static const struct inicase inis[] = {
    { "sys31.ini", "sys31.out", NULL, sys_install, sys_remove, 1, "mouse.drv", "" },
    { "sys30.ini", "sys30.out", NULL, sys_install, sys_remove, 1, "lmouse.drv", "" },
    { "sysnodsc.ini", "sysnodsc.out", NULL, sys_install, sys_remove, 1, "mouse.drv", "" },
    { "sysrdcu.ini", "sysrdcu.out", "sysrdcu.unn", sys_install, sys_remove, 1, DEFMOUSE, "" },
    /* the sound drivers (design record 0035, sections 6 and 7): Windows 3.0's source
       driver is kept, wave, midi and aux are given to RDCUSND.DRV and their old drivers
       kept for the uninstall; Windows 3.1 keeps its [boot] sound.drv */
    { "sys30snd.ini", "sys30snd.out", NULL, sys_install, sys_remove, 1, "mouse.drv", "wb" },
    { "sys30snd.ini", "sys30beep.out", NULL, sys_install, sys_remove, 1, "mouse.drv", "b" },
    { "sys31snd.ini", "sys31snd.out", NULL, sys_install, sys_remove, 1, "mouse.drv", "w" },
    { "sysnosnd.ini", "sysnosnd.out", NULL, sys_install, sys_remove, 1, "mouse.drv", "w" },
    { "win31.ini", "win31.out", NULL, win_install, win_remove, 0, NULL, NULL },
    { "winold.ini", "winold.out", "winold.unn", win_install, win_remove, 0, NULL, NULL },
    { "winnold.ini", "winnold.out", "winnold.unn", win_install, win_remove, 0, NULL, NULL },
    /* IOS.INI's [SafeList] (design record 0009, section 4.2): the line first in the section; a
       file with no [SafeList] given one first, which the uninstall leaves; a line put there by
       hand kept by the install and taken out by the uninstall, a longer name and a line of
       another section left alone */
    { "ios95.ini", "ios95.out", NULL, ios_install, ios_remove, 0, NULL, NULL },
    { "iosnone.ini", "iosnone.out", "iosnone.unn", ios_install, ios_remove, 0, NULL, NULL },
    { "iosrdcu.ini", "iosrdcu.out", "iosrdcu.unn", ios_install, ios_remove, 0, NULL, NULL },
};

static void ini_case(const struct inicase *c, int k)
{
    char name[64];
    const char *wheel = "C:\\RDCUSB\\RDCUWHL.EXE";
    const char *arg = c->arg ? c->arg : wheel;
    TEXT *orig = load(c->in), *t = load(c->in), *t2;
    unsigned long s;

    sprintf(name, "INI case %d (%s)", k, c->out);
    warnings = 0;
    check(c->inst(t, arg) == 0, "the edit made", name);
    check(warnings == 0, "warnings", name);
    same(t, c->out, "the installed text", name);
    put(t, c->out);

    t2 = copy(t);
    s = t_sum(t2);
    c->inst(t2, arg);
    check(t_sum(t2) == s && t_same(t, t2), "a second run leaves the text as it was", name);
    t_free(t2);

    check(c->rem(t, NULL) == 0, "the uninstall's edit made", name);
    if (c->old) {
        check(mouse_restored == c->restored, "the mouse driver put back", name);
        check(!strcmp(mouse_old, c->old), "the mouse driver's name", name);
    }
    /* the flags the uninstaller deletes Windows' SYSTEM files by (design record 0035,
       section 7): after its edit no line names either sound driver */
    if (c->inst == sys_install)
        check(snd_restored && beep_restored, "no line names a sound driver afterwards", name);
    if (c->unin) {
        same(t, c->unin, "the uninstalled text", name);
        put(t, c->unin);
    } else
        check(t_same(t, orig), "the uninstall gives the original back", name);

    /* an uninstall of what was never installed changes nothing */
    if (!c->unin) {
        t2 = copy(orig);
        c->rem(t2, NULL);
        check(t_same(t2, orig), "an uninstall with nothing installed changes nothing", name);
        t_free(t2);
    }
    t_free(t);
    t_free(orig);
}

/* ---------------------------------------------------------------- the review's findings */

/* the three files of the replacement cases, with names this installer writes */
static const char *const fn[3] = { "RDCUDOS.SYS", "RDCUCORE.BIN", "RDCUSERP.EXE" };
static const char *const fs[3] = { "RDCUDOSS.$$$", "RDCUCORE.$$$", "RDCUSERP.$$$" };
static const char *const fr[3] = { "RDCUDOSS.RD$", "RDCUCORE.RD$", "RDCUSERP.RD$" };
static char lp[3][260], jn[260];
static const char *live[3];

static unsigned long fail_mask;    /* bit k: the (k + 1)th rename fails */
static int ops, read_fail, most_missing, crash_at, crash_op, writes, write_fail, removes, remove_fail, stat_fail, stats, stat_fail_at;
static int creates, steps;          /* the files made new, the journals' and notes' publications */
static const char *watch[3];        /* the live files of a replacement watched */
static int nwatch;
static jmp_buf crash;               /* a power loss: the hook leaves the replacement there */
static const char *plant;           /* a file made just before a staged file is made */

static int f_there(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    fclose(f);
    return 1;
}

static void wfile_path(const char *p, const char *text)
{
    FILE *f = fopen(p, "wb");
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}

/* the test's failures; at each rename the number of live files then missing */
static int fault_fn(int op)
{
    int i, miss = 0;
    if (op == ED_READ)
        return read_fail;
    if (op == ED_CREATE) {
        if (plant)
            wfile_path(plant, "PLANTED");
        creates++;
        if (crash_op == ED_CREATE && creates == crash_at)
            longjmp(crash, 1);
        return 0;
    }
    if (op == ED_WRITE) {
        writes++;
        if (crash_op == ED_WRITE && writes == crash_at)
            longjmp(crash, 1);
        return writes == write_fail;
    }
    if (op == ED_STAT) {
        stats++;
        return stat_fail || stats == stat_fail_at;
    }
    if (op == ED_STEP) {
        steps++;
        if (crash_op == ED_STEP && steps == crash_at)
            longjmp(crash, 1);
        return 0;
    }
    if (op == ED_REMOVE) {
        removes++;
        return removes == remove_fail;
    }
    for (i = 0; i < nwatch; i++)
        if (!f_there(watch[i]))
            miss++;
    if (miss > most_missing)
        most_missing = miss;
    ops++;
    if (crash_op == ED_RENAME && ops == crash_at)
        longjmp(crash, 1);
    return ops <= 32 && (fail_mask >> (ops - 1)) & 1;
}

static unsigned long tcrc(unsigned long c, const char *p)
{
    int k;
    while (*p) {
        c ^= (unsigned char)*p++;
        for (k = 0; k < 8; k++)
            c = (c >> 1) ^ (0xEDB88320UL & (0UL - (c & 1)));
    }
    return c;
}

/* a journal of the given body lines, with the installer's header and a valid trailer
   unless trailer is given */
static int jver = 2;                /* the version of the journal journal_of writes */

static void journal_of(const char *const *lines, int n, const char *trailer)
{
    static char t[2048], b[64];
    unsigned long c = 0xFFFFFFFFUL;
    FILE *f;
    int i;
    sprintf(t, "RDCUTX %d 0000ABCD\n", jver);
    for (i = 0; i < n; i++)
        strcat(t, lines[i]);
    c = tcrc(c, t);
    sprintf(b, "END\t%d\t%08lX\n", n, c ^ 0xFFFFFFFFUL);
    strcat(t, trailer ? trailer : b);
    f = fopen(jn, "wb");
    fputs(t, f);
    fclose(f);
}

static void reset_faults(void)
{
    fail_mask = 0;
    ops = read_fail = most_missing = crash_at = crash_op = writes = write_fail = removes = remove_fail = stat_fail = stats = stat_fail_at = 0;
    creates = steps = 0;
    plant = NULL;
}

static char wd[200];

static void wpath(char *out, const char *name)
{
    sprintf(out, "%s/%s", wd, name);
}

static void wfile(const char *name, const char *text)
{
    char p[260];
    wpath(p, name);
    wfile_path(p, text);
}

/* the file's text, "" when there is none */
static const char *rfile(const char *name)
{
    static char b[8192];         /* the whole of a captured run's output */
    char p[260];
    FILE *f;
    size_t n = 0;
    wpath(p, name);
    f = fopen(p, "rb");
    if (f) {
        n = fread(b, 1, sizeof(b) - 1, f);
        fclose(f);
    }
    b[n] = 0;
    return b;
}

static void wremove(const char *name)
{
    char p[260];
    wpath(p, name);
    remove(p);
}

/* Exercise the Setup entry's gate with a recovery that would write if reached. */
static char setup_journal[PMAX];
static int setup_recover_calls, setup_recover_silent;

static int setup_critical_action, setup_prompt_count;
static int (*setup_critical_handler)(unsigned, unsigned, unsigned *);

static void setup_dos_prompt(void)
{
    setup_prompt_count++;
}

static void setup_dos_critical(void)
{
    setup_critical_handler(0, 21, NULL);
}

static void (*setup_int24)(void) = setup_dos_prompt;

static void (*setup_getvect(unsigned vector))(void)
{
    return vector == 0x24 ? setup_int24 : NULL;
}

static void setup_setvect(unsigned vector, void (*handler)(void))
{
    if (vector == 0x24)
        setup_int24 = handler;
}

static void setup_harderr(int (*handler)(unsigned, unsigned, unsigned *))
{
    setup_critical_handler = handler;
    setup_int24 = setup_dos_critical;
}

static const char *setup_entry_live;

static int setup_entry_name(const char *path)
{
    return !strcmp(path, setup_entry_live);
}

static int test_setup_recover(void)
{
    setup_recover_calls++;
    setup_recover_silent = setup_int24 == setup_dos_critical;
    if (setup_entry_live)
        return tx_recover(setup_journal, setup_entry_name, NULL);
    wfile_path(setup_journal, "recovery ran");
    return 0;
}

#define RDCU_SETUP_MODEL
#define SETUP_DIRMAX (PMAX - 20)
#define __far
#define __interrupt
#define _dos_getvect setup_getvect
#define _dos_setvect setup_setvect
#define _harderr setup_harderr
#define _HARDERR_FAIL 3
#define _hardresume(action) (setup_critical_action = (action))
#define setup_main test_setup_main
#define recover test_setup_recover
#define wins setup_wins
#define nwins setup_nwins
#define bootdrv setup_bootdrv
#define windows_running setup_windows_running
#define strip_slash setup_strip_slash
#define win_select setup_win_select
#define win_choose setup_win_choose
#define truename setup_truename
#define own_dir setup_own_dir
#include "rdcusetu.c"
#undef own_dir
#undef truename
#undef win_choose
#undef win_select
#undef strip_slash
#undef windows_running
#undef bootdrv
#undef nwins
#undef wins
#undef recover
#undef setup_main
#undef _hardresume
#undef _HARDERR_FAIL
#undef _harderr
#undef _dos_setvect
#undef _dos_getvect
#undef __interrupt
#undef __far
#undef RDCU_SETUP_MODEL
/* Setup's full_name is outside both models: a folder given to them is taken as it is */
static void full_name(char *path) { (void)path; }

static int setup_prepare(const char *cfg, const char *fd,
                         const struct winst *selected, int count, FILE *out)
{
    void (*previous)(void) = setup_getvect(0x24);
    int r;

    setup_harderr(critical_error);
    r = setup_check(cfg, fd, selected, count, out);
    setup_setvect(0x24, previous);
    return r ? r : test_setup_recover();
}

static int setup_takes, setup_take_bad, setup_take_wins, setup_selects;
static int setup_got_nowin, setup_got_wapi;
static int setup_tty, setup_choices, setup_installs, setup_discovery_error;
static char setup_cfg[PMAX];      /* the configuration file main chose */
static int setup_cut, setup_in_windows;

static char setup_start(void) { return 'C'; }
static int setup_fdos;
static int setup_freedos(void) { return setup_fdos; }
static int setup_show(const char *dir) { (void)dir; return 0; }
static int setup_console(void) { return setup_tty; }
static int setup_take(const char *argv0, char *dir)
{
    (void)argv0;
    setup_takes++;
    if (setup_take_bad)
        return 1;
    strcpy(dir, "chosen");
    chosen->wapi = 1;
    setup_nwins = setup_take_wins;
    setup_yes = 1;
    return 0;
}
static void setup_usage(void) {}
static int setup_windows_running(void) { return setup_in_windows; }
static void setup_strip_slash(char *p) { (void)p; }
static int setup_truename(const char *in, char *out) { strcpy(out, in); return 0; }
static void setup_own_dir(char *out, const char *program) { dir_of(out, program); }
static void setup_boot_path(char *path, const char *name) { wpath(path, name); }

static int setup_win_select(const char *given, int verbose)
{
    (void)given;
    (void)verbose;
    setup_selects++;
    setup_int24();  /* PATH on an empty floppy. */
    if (setup_discovery_error)
        return 1;
    if (setup_cut)
        wins_cut = 1;       /* a 17th distinct installation found */
    memset(setup_wins, 0, sizeof(setup_wins));
    wpath(setup_wins[0].dir, "clean");
    wpath(setup_wins[1].dir, "windows");
    setup_wins[0].ver = WV_30;
    setup_wins[1].ver = WV_31;
    setup_nwins = 2;
    return 0;
}

static int setup_win_choose(void)
{
    setup_choices++;
    setup_nwins = 1;
    return 1;
}

static int setup_install(const char *program, char *cfg, char *dir,
                         const char *opts, int nowin, int wapi)
{
    (void)program; (void)dir; (void)opts;
    setup_got_nowin = nowin;
    setup_got_wapi = wapi;
    strcpy(setup_cfg, cfg);
    setup_installs++;
    return 0;
}

static int file_bytes_are(const char *path, const char *expected)
{
    FILE *f = fopen(path, "rb");
    int same;

    if (!f)
        return 0;
    for (; *expected; expected++)
        if (getc(f) != (unsigned char)*expected)
            break;
    same = !*expected && getc(f) == EOF && !ferror(f);
    fclose(f);
    return same;
}

#define HIMEM_LINE "DEVICE=C:\\DOS\\HIMEM.SYS\r\n"
#define MENU_LINES "[menu]\r\nmenuitem=clean\r\nmenuitem=usb\r\n" \
                   "[common]\r\n" HIMEM_LINE "[clean]\r\n[usb]\r\n"

static void setup_cases(void)
{
    static const struct {
        const char *what, *cfg, *sys, *win, *part;
        int selected, rollback;
    } cases[] = {
        { "plain WINUSB", HIMEM_LINE "DEVICE=C:\\USB\\WinUsb.Sys\r\n",
          "", "", "WINUSB.SYS", 2, 0 },
        { "attached switch", HIMEM_LINE "DEVICE=WINUSB.SYS/NOXHCI\r\n",
          "", "", "WINUSB.SYS", 2, 0 },
        { "attached switch with equals", HIMEM_LINE "DEVICE=WINUSB.SYS/R=2\r\n",
          "", "", "WINUSB.SYS", 2, 0 },
        { "INCLUDE block", MENU_LINES "INCLUDE=extra\r\n[extra]\r\nDEVICE=WINUSB.SYS\r\n",
          "", "", "WINUSB.SYS", 2, 0 },
        { "only one menu configuration", MENU_LINES "DEVICE=WINUSB.SYS\r\n",
          "", "", "WINUSB.SYS", 2, 0 },
        { "DEVICEHIGH", HIMEM_LINE "DeViCeHiGh /L:1,9072 = C:\\USB\\WINUSB.SYS\r\n",
          "", "", "WINUSB.SYS", 2, 0 },
        { "DEVICEHIGH SIZE", HIMEM_LINE "DEVICEHIGH SIZE=4000 C:\\USB\\WINUSB.SYS\r\n",
          "", "", "WINUSB.SYS", 2, 0 },
        { "DEVICEHIGH options", HIMEM_LINE "DEVICEHIGH=/L:1,9072 /S SIZE=4a00 C:\\USB\\WINUSB.SYS\r\n",
          "", "", "WINUSB.SYS", 2, 0 },
        { "DEVICEHIGH slash without equals", HIMEM_LINE "DEVICEHIGH /L:1,9072 /S C:\\USB\\WINUSB.SYS\r\n",
          "", "", "WINUSB.SYS", 2, 0 },
        { "FreeDOS menu prefix", HIMEM_LINE "12?DEVICE C:\\USB\\WINUSB.SYS\r\n",
          "", "", "WINUSB.SYS", 2, 0 },
        { "FreeDOS no prompt prefix", HIMEM_LINE "! DEVICE=WINUSB.SYS\r\n",
          "", "", "WINUSB.SYS", 2, 0 },
        { "FreeDOS confirmation prefix", HIMEM_LINE "? DEVICE=WINUSB.SYS\r\n",
          "", "", "WINUSB.SYS", 2, 0 },
        { "INSTALLHIGH", HIMEM_LINE "INSTALLHIGH C:USBASPI.SYS\r\n",
          "", "", "USBASPI.SYS", 2, 0 },
        { "INSTALL", HIMEM_LINE "INSTALL=C:USBASPI.SYS\r\n", "", "", "USBASPI.SYS", 2, 0 },
        { "forward slash path", HIMEM_LINE "DEVICE=C:/USB/WINUSB.SYS\r\n",
          "", "", "WINUSB.SYS", 2, 0 },
        { "root-relative slash path", HIMEM_LINE "DEVICE=/USB/USBASPI.SYS\r\n",
          "", "", "USBASPI.SYS", 2, 0 },
        { "slash path with dotted directory", HIMEM_LINE "DEVICE=C:/DRV.USB/USBASPI.SYS\r\n",
          "", "", "USBASPI.SYS", 2, 0 },
        { "bare quoted driver", HIMEM_LINE "DEVICE=\"USBASPI.SYS\"\r\n",
          "", "", "USBASPI.SYS", 2, 0 },
        { "forward slash path with attached switches",
          HIMEM_LINE "DEVICEHIGH /L:1 = C:/USB/winusb.sys/NOXHCI/NOEHCI\r\n",
          "", "", "WINUSB.SYS", 2, 0 },
        { "trailing quote", HIMEM_LINE "DEVICE=C:\\USB\\WINUSB.SYS\" /NOXHCI\r\n",
          "", "", "WINUSB.SYS", 2, 0 },
        { "trailing quote before attached switch", HIMEM_LINE "DEVICE=WINUSB.SYS\"/NOXHCI\r\n",
          "", "", "WINUSB.SYS", 2, 0 },
        { "DI1000DD", HIMEM_LINE "DEVICE=DI1000DD.SYS\r\n", "", "", "DI1000DD.SYS", 2, 0 },
        { "ASPIUHCI", HIMEM_LINE "DEVICE=ASPIUHCI.SYS\r\n", "", "", "ASPIUHCI.SYS", 2, 0 },
        { "ASPIOHCI", HIMEM_LINE "DEVICE=ASPIOHCI.SYS\r\n", "", "", "ASPIOHCI.SYS", 2, 0 },
        { "ASPIEHCI", HIMEM_LINE "DEVICE=ASPIEHCI.SYS\r\n", "", "", "ASPIEHCI.SYS", 2, 0 },
        { "USBCD", HIMEM_LINE "DEVICE=USBCD.SYS\r\n", "", "", "USBCD.SYS", 2, 0 },
        { "USBDRV", HIMEM_LINE "DEVICE=USBDRV.SYS\r\n", "", "", "USBDRV.SYS", 2, 0 },
        { "USBWIN", HIMEM_LINE "DEVICEHIGH=C:\\USBWIN\\USBWIN.SYS /V\r\n", "", "", "USBWIN.SYS", 2, 0 },
        { "USBWIN CD device", HIMEM_LINE "DEVICE=C:\\USBWIN\\usbwcd.sys\r\n", "", "", "USBWCD.SYS", 2, 0 },
        { "mouse part", HIMEM_LINE, "[BoOt]\r\n MoUsE.DrV = C:\\USB\\WinMouse.Drv \r\n",
          "", "WINMOUSE.DRV", 2, 0 },
        { "WINAUDIO's beep line", HIMEM_LINE, "[boot]\r\nsound.drv=WINBEEP.DRV\r\n", "", NULL, 2, 0 },
        { "WINAUDIO's sound lines", HIMEM_LINE, "[drivers]\r\nwave=other.drv\r\nwave1=D:USB/Winsound.Drv\r\n",
          "", NULL, 2, 0 },
        { "VxD part", HIMEM_LINE, "[386Enh]\r\ndevice=*vxd\r\n DeViCe = C:\\USB\\WinUSB.386\r\n",
          "", "WINUSB.386", 2, 0 },
        { "wheel in load", HIMEM_LINE, "", "[windows]\r\nload=clock.exe,C:\\USB\\WinWheel.Exe other.exe\r\n",
          "WINWHEEL.EXE", 2, 0 },
        { "wheel in run", HIMEM_LINE, "", "[WINDOWS]\r\nrun=clock.exe\t\"C:\\USB TOOLS\\WINWHEEL.EXE\"\r\n",
          "WINWHEEL.EXE", 2, 0 },
        { "multiple conflicts", HIMEM_LINE "DEVICE=WINUSB.SYS\r\nDEVICE=USBASPI.SYS\r\n",
          "[386Enh]\r\ndevice=WINUSB.386\r\n", "", "WINUSB.SYS", 2, 0 },
        { "rollback CONFIG.SYS", HIMEM_LINE "DEVICE=WINUSB.SYS\r\n",
          "", "", "WINUSB.SYS", 2, 1 },
        { "unselected Windows", HIMEM_LINE, "[boot]\r\nmouse.drv=WINMOUSE.DRV\r\n",
          "", NULL, 1, 0 },
        { "WINAUDIO installed", HIMEM_LINE "DEVICE=C:\\WINAUDIO\\WINAUDIO.SYS\r\n",
          "[boot]\r\nsound.drv=winbeep.drv\r\n[drivers]\r\nwave=winsound.drv\r\n"
          "midi=winsound.drv\r\naux=winsound.drv\r\n", "", NULL, 2, 0 },
        { "no active part", HIMEM_LINE "REM DEVICE=WINUSB.SYS\r\nDEVICE=NOTWINUSB.SYS\r\n"
          "DEVICE=OTHER.SYS /WINUSB.SYS\r\nDEVICE=OTHER.SYS/WINUSB.SYS\r\n"
          "DEVICE=WINUSB.SYS\"\"\r\n",
          ";mouse.drv=WINMOUSE.DRV\r\n[boot.description]\r\nmouse.drv=WINMOUSE.DRV\r\n"
          "[drivers]\r\nwave=NOTWINSOUND.DRV\r\n[386Enh]\r\nother=WINUSB.386\r\n",
          "[windows]\r\nload=C:\\USB\\WINWHEEL.EXE.BAK\r\n[other]\r\nrun=WINWHEEL.EXE\r\n", NULL, 2, 0 }
    };
    struct winst wins[2];
    char cfg[PMAX], fd[PMAX], roll[PMAX + 4], sys[2][PMAX], win[2][PMAX], cfg_live[PMAX];
    char autoexec[PMAX], pkg[PMAX], copy_path[PMAX], note[PMAX], stage[PMAX + 4];
    char output[PMAX], message[400], expected[400];
    const char *found;
    FILE *fp;
    TEXT *t;
    unsigned i;
    size_t n;
    int rc;

    memset(wins, 0, sizeof(wins));
    wpath(wins[0].dir, "clean");
    wpath(wins[1].dir, "windows");
#ifndef __LINUX__
    MKDIR(wins[0].dir);
    MKDIR(wins[1].dir);
#endif
    wins[0].ver = WV_30;
    wins[1].ver = WV_31;
    wins[1].wfw = 1;             /* selected Windows 3.x includes Workgroups */
    for (i = 0; i < 2; i++) {
        path_join(sys[i], wins[i].dir, "SYSTEM.INI");
        path_join(win[i], wins[i].dir, "WIN.INI");
    }
    wpath(cfg, "CONFIG.SYS");
    wpath(fd, "FDCONFIG.SYS");
    f_stage(roll, cfg, "RD$");
    f_stage(stage, cfg, "$$$");
    wpath(autoexec, "AUTOEXEC.BAT");
    wpath(pkg, "RDCUDOS.SYS");
    wpath(copy_path, "RDCUCORE.BIN");
    wpath(note, "RDCUTX.STG");
    wpath(setup_journal, "RDCUTX.LOG");
    wpath(output, "setup.out");

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        remove(cfg);
        remove(roll);
        strcpy(cfg_live, cases[i].rollback ? roll : cfg);
        wfile_path(cfg_live, cases[i].cfg);
        wfile_path(sys[0], "[boot]\r\n");
        wfile_path(win[0], "[windows]\r\n");
        wfile_path(sys[1], cases[i].sys);
        wfile_path(win[1], cases[i].win);
        wfile_path(autoexec, "@ECHO OFF\r\n");
        wfile_path(pkg, "original driver");
        wfile_path(setup_journal, "original journal");
        setup_recover_calls = 0;
        fp = fopen(output, "w+");
        if (!fp) {
            check(0, "can capture Setup output", cases[i].what);
            break;
        }
        rc = setup_prepare(cfg, fd, wins, cases[i].selected, fp);
        rewind(fp);
        n = fread(message, 1, sizeof(message) - 1, fp);
        message[n] = 0;
        fclose(fp);
        if (cases[i].part) {
            found = strstr(cases[i].part, ".SYS") ? cfg_live : (*cases[i].win ? win[1] : sys[1]);
            sprintf(expected, "Found %s in %s%s, then run Setup again.\n", cases[i].part, found,
                    !strncmp(cases[i].part, "USBW", 4) ?
                    ", from another USB driver. Remove that driver with its own uninstaller or as its instructions say" :
                    !strcmp(cases[i].part, "WINUSB.SYS") || found != cfg_live ?
                    ". Use WINUSB's UNINUSB.EXE to remove it and its Windows parts" :
                    ". Remove that line");
            check(rc == 5, "Setup exits with code 5", cases[i].what);
            check(!strcmp(message, expected), "one message identifies the part and file", cases[i].what);
            check(setup_recover_calls == 0 && file_bytes_are(setup_journal, "original journal"),
                  "Setup stops before recovery", cases[i].what);
        } else {
            check(rc == 0 && !*message && setup_recover_calls == 1,
                  "Setup continues to normal recovery", cases[i].what);
            t = t_new();
            check(t_load(t, cfg) == 0 && cfg_add(t, "C:\\RDCUSB", NULL) == 0 && cfg_check(t) == 0,
                  "normal CONFIG.SYS editing works", cases[i].what);
            t_free(t);
        }
        check(file_bytes_are(cfg_live, cases[i].cfg) && (!cases[i].rollback || !f_there(cfg)) &&
              file_bytes_are(sys[0], "[boot]\r\n") && file_bytes_are(win[0], "[windows]\r\n") &&
              file_bytes_are(sys[1], cases[i].sys) && file_bytes_are(win[1], cases[i].win) &&
              file_bytes_are(autoexec, "@ECHO OFF\r\n") && file_bytes_are(pkg, "original driver") &&
              !f_there(copy_path) && !f_there(stage) && !f_there(note),
              "all input files byte-identical and no staging or copy", cases[i].what);
    }
    remove(cfg);
    remove(roll);
    remove(autoexec);
    remove(pkg);
    remove(setup_journal);
    remove(output);
    for (i = 0; i < 2; i++) {
        remove(sys[i]);
        remove(win[i]);
#ifndef __LINUX__
        rmdir(wins[i].dir);
#endif
    }
}

static void setup_scan_case(const char *cfg, const char *fd, const struct winst *selected,
                            int count, int want, const char *hit, const char *what)
{
    char output[PMAX], message[400], expected[400];
    FILE *f;
    size_t n;
    int r;

    wpath(output, "setup.out");
    f = fopen(output, "w+");
    if (!f) {
        check(0, "can capture Setup output", what);
        return;
    }
    setup_recover_calls = 0;
    setup_recover_silent = 0;
    setup_int24 = setup_dos_prompt;
    r = setup_prepare(cfg, fd, selected, count, f);
    rewind(f);
    n = fread(message, 1, sizeof(message) - 1, f);
    message[n] = 0;
    fclose(f);
    remove(output);
    check(r == want, "correct Setup exit code", what);
    check(setup_int24 == setup_dos_prompt, "restores the original INT 24h vector", what);
    setup_int24 = setup_dos_prompt;
    if (want == 0) {
        check(setup_recover_calls == 1, "continues to recovery", what);
        check(!setup_recover_silent, "restores INT 24h before recovery", what);
    }
    if (want == 1) {
        sprintf(expected, "Cannot read %s. Setup stopped.\n", hit);
        check(!strcmp(message, expected), "read error names only the unreadable file", what);
        check(!setup_recover_calls, "read error stops before recovery", what);
    } else if (hit)
        check(strstr(message, hit) != NULL, "diagnostic names the source file", what);
}

static int setup_reads_before_fault;

static int setup_read_fault(int op)
{
    return op == ED_READ && setup_reads_before_fault-- == 0;
}

static int setup_opens_before_fault, setup_open_error, setup_open_critical;

static int setup_open_fault(int op)
{
    if (op != ED_SCAN_OPEN || setup_opens_before_fault-- != 0)
        return 0;
    if (setup_open_critical)
        setup_int24();
    return setup_open_error;
}

static void setup_file_cases(void)
{
    static char long_text[4200];
    struct winst selected;
    char cfg[PMAX], fd[PMAX], chain[PMAX], child[PMAX], sys[PMAX], truncated[PMAX + 4];
    static const char conflict[] = "DEVICE=WINUSB.SYS\r\n";
    static const char win_conflict[] = "device=WINUSB.386\r\n";

    wpath(cfg, "CONFIG.SYS");
    wpath(fd, "FDCONFIG.SYS");
    wpath(chain, "CHAIN.CFG");
    wpath(child, "CHILD.CFG");
    wpath(setup_journal, "RDCUTX.LOG");
    memset(&selected, 0, sizeof(selected));
    wpath(selected.dir, "windows");
    selected.ver = WV_31;
    path_join(sys, selected.dir, "SYSTEM.INI");
#ifndef __LINUX__
    MKDIR(selected.dir);
#endif
    wfile_path(cfg, HIMEM_LINE);
    wfile_path(fd, "12? ! INSTALLHIGH USBASPI.SYS\r\n");
    setup_scan_case(cfg, fd, NULL, 0, 5, fd, "FDCONFIG.SYS conflict");
    wfile_path(cfg, conflict);
    wfile_path(fd, HIMEM_LINE);
    setup_scan_case(cfg, fd, NULL, 0, 5, cfg, "CONFIG.SYS conflict with clean FDCONFIG.SYS");

    wfile_path(cfg, "CHAIN=CHAIN.CFG\r\n");
    wfile_path(chain, "CHAIN CHILD.CFG\r\n");
    wfile_path(child, conflict);
    setup_scan_case(cfg, fd, NULL, 0, 0, NULL, "nested CHAIN is ignored");
    wfile_path(chain, "CHAIN=CHAIN.CFG\r\n");
    setup_scan_case(cfg, fd, NULL, 0, 0, NULL, "CHAIN cycle is bounded");
    wfile_path(chain, "? DEVICE WINUSB.SYS\r\n");
    setup_scan_case(cfg, fd, NULL, 0, 5, chain, "CONFIG.SYS CHAIN conflict");
    wfile_path(cfg, HIMEM_LINE);
    wfile_path(fd, "12? CHAIN \"CHAIN.CFG\"\r\n");
    setup_scan_case(cfg, fd, NULL, 0, 5, chain, "FDCONFIG.SYS CHAIN conflict");

    memset(long_text, 'x', sizeof(long_text));
    strcpy(long_text + 4100, "\r\n" "DEVICE=WINUSB.SYS\r\n");
    wfile_path(cfg, long_text);
    remove(fd);
    setup_scan_case(cfg, fd, NULL, 0, 5, cfg, "conflict after a long line");
    strcpy(long_text + 4100, "\r\n");
    memcpy(long_text + 2044, "wInUsB.SyS", sizeof("wInUsB.SyS") - 1);
    wfile_path(cfg, long_text);
    setup_scan_case(cfg, fd, NULL, 0, 5, cfg, "long line contains a name across chunks");
    memset(long_text + 2044, 'x', sizeof("wInUsB.SyS") - 1);
    memcpy(long_text + 4000, "USBASPI.SYS", sizeof("USBASPI.SYS") - 1);
    wfile_path(cfg, long_text);
    setup_scan_case(cfg, fd, NULL, 0, 5, cfg, "long line contains a name far beyond the buffer");
    memset(long_text + 4000, 'x', sizeof("USBASPI.SYS") - 1);
    wfile_path(cfg, long_text);
    setup_scan_case(cfg, fd, NULL, 0, 0, NULL, "long line alone permits recovery");
    strcpy(long_text + 4100, "\r\n");
    memcpy(long_text, "[386Enh]\r\n", sizeof("[386Enh]\r\n") - 1);
    strcat(long_text, win_conflict);
    wfile_path(sys, long_text);
    setup_scan_case(cfg, fd, &selected, 1, 5, sys, "active Windows part after a long line");
    long_text[4100] = 0;
    memcpy(long_text + 4000, "winusb.386", sizeof("winusb.386") - 1);
    wfile_path(sys, long_text);
    setup_scan_case(cfg, fd, &selected, 1, 5, sys, "long Windows line contains a name");

    wfile_path(cfg, HIMEM_LINE);
    remove(fd);
    MKDIR(fd);
    setup_scan_case(cfg, fd, NULL, 0, 1, fd, "unreadable FDCONFIG.SYS with clean CONFIG.SYS");
    rmdir(fd);
    remove(cfg);
    MKDIR(cfg);
    wfile_path(fd, HIMEM_LINE);
    setup_scan_case(cfg, fd, NULL, 0, 1, cfg, "unreadable CONFIG.SYS with clean FDCONFIG.SYS");
    rmdir(cfg);

    wfile_path(cfg, "CHAIN=CHAIN.CFG\r\n");
    remove(chain);
    setup_scan_case(cfg, fd, NULL, 0, 0, NULL, "missing CHAIN target");
    wfile_path(cfg, "CHAIN=CHAIN.CFG\r\n" "DEVICE=USBASPI.SYS\r\n");
    setup_scan_case(cfg, fd, NULL, 0, 5, cfg, "conflict after missing CHAIN target");

    wfile_path(cfg, "CHAIN=CHAIN.CFG\r\n");
    ed_fault = setup_open_fault;
    setup_opens_before_fault = 1;
    setup_open_error = EACCES;
    setup_scan_case(cfg, fd, NULL, 0, 1, chain, "unreadable CHAIN target");
    wfile_path(cfg, HIMEM_LINE);
    wfile_path(fd, "CHAIN=A:\\CHAIN.CFG\r\n");
    setup_opens_before_fault = 2;
    setup_open_error = ENOENT;
    setup_open_critical = 1;
    setup_prompt_count = setup_critical_action = 0;
    setup_scan_case(cfg, fd, NULL, 0, 1, "A:\\CHAIN.CFG", "CHAIN drive not ready");
    check(!setup_prompt_count && setup_critical_action == 3,
          "DOS critical error fails without a prompt", "CHAIN drive not ready");
    {
        const char *part = NULL;
        char found[PMAX + 4];
        int r;

        setup_opens_before_fault = 0;
        setup_harderr(critical_error);
        r = setup_scan("A:\\CHAIN.CFG", -1, &part, found);
        setup_setvect(0x24, setup_dos_prompt);
        check(r == -1 && !part && !strcmp(found, "A:\\CHAIN.CFG"),
              "classifies ENOENT as a read error", "direct critical-error probe");
    }
    strcpy(long_text, "CHAIN=A:\\CHAIN.CFG ;");
    memset(long_text + strlen(long_text), 'x', 4100 - strlen(long_text));
    strcpy(long_text + 4100, "\r\n");
    wfile_path(fd, long_text);
    setup_opens_before_fault = 2;
    setup_scan_case(cfg, fd, NULL, 0, 1, "A:\\CHAIN.CFG", "long line with unreadable CHAIN target");
    setup_open_critical = 0;
    ed_fault = NULL;
    wfile_path(fd, HIMEM_LINE);

    strcpy(long_text, "CHAIN=CHAIN.CFG ;");
    memset(long_text + strlen(long_text), 'x', 4100 - strlen(long_text));
    strcpy(long_text + 4100, "\r\n");
    wfile_path(cfg, long_text);
    setup_scan_case(cfg, fd, NULL, 0, 0, NULL, "long line with missing CHAIN target");

    strcpy(long_text, "CHAIN=\"TARGET");
    memset(long_text + strlen(long_text), 'x', PMAX + 8);
    strcpy(long_text + sizeof("CHAIN=\"TARGET") - 1 + PMAX + 8, "\" ; comment\r\n");
    memcpy(truncated, long_text + sizeof("CHAIN=\"") - 1, sizeof(truncated) - 1);
    truncated[sizeof(truncated) - 1] = 0;
    wfile_path(cfg, long_text);
    setup_scan_case(cfg, fd, NULL, 0, 1, truncated, "CHAIN target path too long");
    memset(long_text + sizeof("CHAIN=\"TARGET") - 1, 'x', 4100 - (sizeof("CHAIN=\"TARGET") - 1));
    strcpy(long_text + 4100, "\" ; comment\r\n");
    wfile_path(cfg, long_text);
    setup_scan_case(cfg, fd, NULL, 0, 1, truncated, "long line with overlong quoted CHAIN target");
    strcpy(long_text + 4100, "\r\n");
    wfile_path(cfg, long_text);
    setup_scan_case(cfg, fd, NULL, 0, 0, NULL, "long line with unclosed quoted CHAIN target");
    strcpy(long_text + 4100, "\"x\r\n");
    wfile_path(cfg, long_text);
    setup_scan_case(cfg, fd, NULL, 0, 0, NULL, "long line with invalid quoted CHAIN suffix");
    strcpy(long_text + 2047, "\"x\r\n");
    wfile_path(cfg, long_text);
    setup_scan_case(cfg, fd, NULL, 0, 0, NULL, "quoted CHAIN suffix across the chunk boundary");

    wfile_path(cfg, HIMEM_LINE "REM interrupted line");
    ed_fault = setup_read_fault;
    setup_reads_before_fault = 0;
    setup_scan_case(cfg, fd, NULL, 0, 1, cfg, "read error after partial CONFIG.SYS");
    setup_reads_before_fault = 1;
    wfile_path(fd, HIMEM_LINE "REM interrupted line");
    setup_scan_case(cfg, fd, NULL, 0, 1, fd, "read error after partial FDCONFIG.SYS");
    setup_reads_before_fault = 0;
    wfile_path(cfg, "CHAIN=CHAIN.CFG\r\n");
    wfile_path(chain, "REM interrupted line");
    setup_scan_case(cfg, fd, NULL, 0, 1, chain, "read error after partial CHAIN target");
    ed_fault = NULL;

    remove(cfg);
    remove(fd);
    remove(chain);
    remove(child);
    remove(sys);
    remove(setup_journal);
#ifndef __LINUX__
    rmdir(selected.dir);
#endif
}

static void setup_main_cases(void)
{
    static const struct {
        const char *what;
        int tty, all, conflict, want, choices;
    } cases[] = {
        { "/ALL at a console", 1, 1, 1, 5, 0 },
        { "redirected input", 0, 0, 1, 5, 0 },
        { "interactive selection without conflict", 1, 0, 1, 0, 1 },
        { "clean /ALL", 1, 1, 0, 0, 0 }
    };
    char cfg[PMAX], clean[PMAX], windows[PMAX], sys[PMAX];
    char program_path[PMAX];
    char program[] = "RDCUINS.EXE", all[] = "/ALL", help[] = "/?";
    char *argv[3];
    unsigned i;
    int rc;

    wpath(cfg, "CONFIG.SYS");
    wpath(clean, "clean");
    wpath(windows, "windows");
#ifndef __LINUX__
    MKDIR(clean);
    MKDIR(windows);
#endif
    path_join(sys, windows, "SYSTEM.INI");
    wpath(setup_journal, "RDCUTX.LOG");
    wfile_path(cfg, HIMEM_LINE);

    argv[0] = program;
    argv[2] = NULL;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        setup_choices = setup_installs = setup_recover_calls = 0;
        setup_prompt_count = setup_critical_action = setup_recover_silent = 0;
        setup_int24 = setup_dos_prompt;
        setup_tty = cases[i].tty;
        if (!cases[i].conflict)
            remove(cfg);
        wfile_path(setup_journal, "original journal");
        wfile_path(sys, cases[i].conflict ? "[386Enh]\r\ndevice=WINUSB.386\r\n" : "[386Enh]\r\n");
        argv[1] = cases[i].all ? all : NULL;
        rc = test_setup_main(cases[i].all ? 2 : 1, argv);
        check(rc == cases[i].want, "main returns the expected exit code", cases[i].what);
        check(!setup_prompt_count && setup_critical_action == 3,
              "Windows discovery fails silently on a critical error", cases[i].what);
        check(setup_int24 == setup_dos_prompt, "main restores the original INT 24h vector", cases[i].what);
        check(!setup_recover_silent, "main restores INT 24h before recovery", cases[i].what);
        check(setup_choices == cases[i].choices, "main prompts only for interactive selection", cases[i].what);
        if (cases[i].want == 5)
            check(!setup_recover_calls && !setup_installs &&
                  file_bytes_are(setup_journal, "original journal") && file_bytes_are(cfg, HIMEM_LINE) &&
                  file_bytes_are(sys, "[386Enh]\r\ndevice=WINUSB.386\r\n"),
                  "main refuses before any write", cases[i].what);
        else
            check(setup_recover_calls == 1 && setup_installs == 1,
                  "main continues through recovery and installation", cases[i].what);
    }

    setup_recover_calls = setup_installs = 0;
    setup_int24 = setup_dos_prompt;
    argv[1] = help;
    rc = test_setup_main(2, argv);
    check(rc == 0 && !setup_recover_calls && !setup_installs, "help returns before recovery", "early Setup exit");
    check(setup_int24 == setup_dos_prompt, "help restores INT 24h", "early Setup exit");
    setup_int24 = setup_dos_prompt;
    setup_discovery_error = 1;
    argv[1] = all;
    rc = test_setup_main(2, argv);
    setup_discovery_error = 0;
    check(rc == 1 && !setup_recover_calls && !setup_installs,
          "discovery failure returns before recovery", "early Setup exit");
    check(setup_int24 == setup_dos_prompt, "discovery failure restores INT 24h", "early Setup exit");
    setup_int24 = setup_dos_prompt;

    {
        static const char complete[] = "RDCUPKG 1\nC:\\RDCUSB\n";
        static const char replacement[] = HIMEM_LINE "REM replacement\r\n";
        const char *scenario = "Communications entry";
        char comm[] = "/COMM", source[PMAX], helper[PMAX], pending[PMAX], retired[PMAX];
        char staged[PMAX + 4], rollback[PMAX + 4], saved[PMAX + 128];
        const char *package_dir = wd;
#ifdef __LINUX__
        char package[PMAX];

        /* Keep the DOS separator in the fixture's file name on this host. */
        wpath(package, "package");
        package_dir = package;
#endif
        check(path_join(source, package_dir, COMMDRV) && path_join(helper, package_dir, COMMHELP) &&
              path_join(program_path, package_dir, INSTEXE), "source paths fit", scenario);
        check(!strcmp(comm_mode_notice,
              "  Use WIN /S, or WIN /R on Windows 3.0, for PC serial and printer ports.\n"
              "  USB serial is available in Windows 3.0 real mode (WIN /R) and\n"
              "  Windows 3.1 standard mode (WIN /S).\n"
              "  USB serial is unavailable in Windows 3.0 standard mode (WIN /S).\n"),
              "the mode notice offers real-mode USB and identifies the standard-mode limit", scenario);
        wfile_path(source, "driver");
        f_aside(pending, setup_journal, "FIN");
        wfile_path(pending, complete);
        check(un_package_read(setup_journal, retired) == UN_PACKAGE_FINAL,
              "fixture has a completed uninstall record", scenario);

        remove(setup_journal);
        f_stage(staged, cfg, "$$$");
        f_stage(rollback, cfg, "RD$");
        wfile_path(cfg, HIMEM_LINE);
        wfile_path(staged, replacement);
        reset_faults();
        ed_fault = fault_fn;
        crash_op = ED_RENAME;
        crash_at = 2;
        if (!setjmp(crash)) {
            f_replace(setup_journal, cfg);
            check(0, "interrupt a live swap after moving its original", scenario);
        }
        ed_fault = NULL;
        check(f_there(setup_journal) && !f_there(cfg) && file_bytes_are(rollback, HIMEM_LINE),
              "fixture has a pending journal with an original to restore", scenario);
        strcpy(saved, rfile("RDCUTX.LOG"));
        setup_entry_live = cfg;
        argv[0] = program_path;
        argv[1] = comm;
        setup_tty = 0;
        rc = test_setup_main(2, argv);
        check(rc == 1 && !setup_recover_calls && !setup_installs &&
              file_bytes_are(setup_journal, saved) && file_bytes_are(pending, complete) &&
              !f_there(cfg) && file_bytes_are(rollback, HIMEM_LINE) && file_bytes_are(staged, replacement),
              "entry refuses a missing helper before recovery or package retirement", scenario);
        wfile_path(helper, "helper");
        setup_recover_calls = setup_installs = 0;
        rc = test_setup_main(2, argv);
        check(rc == 0 && setup_recover_calls == 1 && setup_installs == 1 &&
              file_bytes_are(cfg, HIMEM_LINE) && !f_there(staged) && !f_there(rollback),
              "entry reaches recovery and restores the original when both sources exist", scenario);
        setup_entry_live = NULL;
        comm_mode = 0;
        remove(pending);
        remove(source);
        remove(helper);
    }
    remove(sys);
    remove(cfg);
    remove(setup_journal);
#ifndef __LINUX__
    rmdir(clean);
    rmdir(windows);
#endif
}


/* the recovery's rule for the test: a name in the test's folder that this installer
   writes */
static int test_ok(const char *p)
{
    static const char *const any[] = { "RDCUDOS.SYS", "RDCUCORE.BIN", "RDCUSERP.EXE", "SYSTEM.INI", "SYSTEM.RDU",
        "AUTOEXEC.BAT", "AUTOEXEC.RDU", NULL };
    int i;
    if (strncmp(p, wd, strlen(wd)) || p[strlen(wd)] != '/')
        return 0;
    for (i = 0; any[i]; i++)
        if (!strcmp(p + strlen(wd) + 1, any[i]))
            return 1;
    return 0;
}

static void fresh3(int n)
{
    int i;
    for (i = 0; i < 3; i++) {
        wremove(fn[i]);
        wremove(fs[i]);
        wremove(fr[i]);
    }
    remove(jn);
    for (i = 0; i < n; i++) {
        wfile(fn[i], "OLD");
        wfile(fs[i], "NEW");
    }
}

/* each of the n files wholly old or wholly new, nothing beside them, no journal */
static int settled(int n, const char **state)
{
    int i, ok = !f_there(jn);
    static char st[8];
    for (i = 0; i < n; i++) {
        const char *t = rfile(fn[i]);
        st[i] = !strcmp(t, "NEW") ? 'N' : !strcmp(t, "OLD") ? 'O' : '?';
        ok = ok && st[i] != '?' && !*rfile(fs[i]) && !*rfile(fr[i]);
    }
    st[n] = 0;
    if (state)
        *state = st;
    return ok;
}

/* Setup's output of one run of main into buf; the run's exit code */
static int setup_run_captured(int argc, char **argv, char *buf, size_t size)
{
    char path[PMAX];
    FILE *f;
    size_t n;
    int h, saved, rc;

    wpath(path, "setupq.out");
    fflush(stdout);
    h = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (h < 0)
        return -100;
    saved = dup(1);
    dup2(h, 1);
    close(h);
    rc = test_setup_main(argc, argv);
    fflush(stdout);
    dup2(saved, 1);
    close(saved);
    buf[0] = 0;
    f = fopen(path, "rb");
    if (f) {
        n = fread(buf, 1, size - 1, f);
        buf[n] = 0;
        fclose(f);
    }
    remove(path);
    return rc;
}

/* /Y, /Q, the order of a run and the exit codes (design record 0048, section 10.2) */
static void setup_unattended_cases(void)
{
    static char out[4096];
    char cfg[PMAX], program[] = "RDCUINS.EXE", all[] = "/ALL", yes[] = "/Y", choices[] = "/CHOICES", q[] = "/Q";
    char badset[] = "/SET:RdcUsbNoSuchKey=1", odd[] = "/YES";
    char *argv[5];
    const char *what = "unattended";
    int rc;

    wpath(cfg, "CONFIG.SYS");
    wpath(setup_journal, "RDCUTX.LOG");
    remove(cfg);
    argv[0] = program;
    check(SETUP_STOPPED == 4 && SETUP_CONFLICT == 5 && SETUP_DOWNGRADE == 6,
          "the exit codes 4, 5 and 6 are named", what);

    /* /Y at a console: every installation found, no question */
    setup_choices = setup_installs = setup_recover_calls = 0;
    setup_tty = 1;
    argv[1] = yes;
    argv[2] = NULL;
    rc = test_setup_main(2, argv);
    check(rc == 0 && !setup_choices && setup_installs == 1 && setup_nwins == 2,
          "/Y takes every installation found without asking", what);
    setup_yes = 0;

    /* /CHOICES: the choices of SETUP.EXE instead of the search and the questions, alone on the
       command line, refused with nothing recovered or changed */
    argv[1] = choices;
    setup_choices = setup_installs = setup_recover_calls = setup_takes = setup_selects = 0;
    setup_take_wins = 1;
    rc = test_setup_main(2, argv);
    check(rc == 0 && setup_takes == 1 && !setup_selects && !setup_choices && setup_installs == 1 &&
          setup_nwins == 1 && !setup_got_nowin && setup_got_wapi && chosen,
          "/CHOICES takes the choices, looks for no Windows and asks nothing", what);
    setup_take_wins = 0;
    rc = test_setup_main(2, argv);
    check(rc == 0 && setup_got_nowin, "/CHOICES with no Windows is the DOS driver only", what);
    setup_take_bad = 1;
    setup_installs = setup_recover_calls = 0;
    rc = test_setup_main(2, argv);
    check(rc == 1 && !setup_installs && !setup_recover_calls,
          "choices that are refused stop the run before recovery", what);
    setup_take_bad = setup_takes = 0;
    argv[2] = yes;
    argv[3] = NULL;
    rc = test_setup_main(3, argv);
    check(rc == 1 && !setup_takes && !setup_installs, "/CHOICES takes no other switch", what);
    argv[1] = yes;
    argv[2] = NULL;
    chosen = NULL;
    setup_yes = 0;

    /* a 17th distinct installation: /Y stops with 4 before recovery or any change */
    wfile_path(setup_journal, "original journal");
    setup_choices = setup_installs = setup_recover_calls = 0;
    setup_cut = 1;
    rc = test_setup_main(2, argv);
    check(rc == SETUP_STOPPED && !setup_recover_calls && !setup_installs && !setup_choices &&
          file_bytes_are(setup_journal, "original journal"),
          "/Y stops with exit code 4 on an incomplete Windows list, nothing changed", what);
    setup_yes = 0;
    wins_cut = 0;
    argv[1] = NULL;
    setup_choices = setup_installs = setup_recover_calls = 0;
    rc = setup_run_captured(1, argv, out, sizeof(out));
    check(rc == 0 && setup_choices == 1 && setup_installs == 1 &&
          strstr(out, "only the first 16 are listed") != NULL,
          "without /Y the cut list is offered with a line saying it was cut", what);
    setup_cut = 0;
    wins_cut = 0;
    remove(setup_journal);

    /* /Q: the routine banner is not printed, a refusal still is */
    argv[1] = all;
    argv[2] = NULL;
    rc = setup_run_captured(2, argv, out, sizeof(out));
    check(rc == 0 && strstr(out, "RDCUSB setup") != NULL, "without /Q the routine lines print", what);
    argv[2] = q;
    argv[3] = NULL;
    rc = setup_run_captured(3, argv, out, sizeof(out));
    check(rc == 0 && strstr(out, "RDCUSB setup") == NULL, "/Q leaves out Setup's routine lines", what);
    ed_quiet = 0;
    argv[1] = q;
    argv[2] = badset;
    argv[3] = NULL;
    rc = setup_run_captured(3, argv, out, sizeof(out));
    check(rc == 1 && strstr(out, "Invalid setting: RdcUsbNoSuchKey=1") != NULL,
          "/Q still prints a failure", what);
    ed_quiet = 0;

    /* the order of a run: a bad argument before the Windows test */
    setup_in_windows = 1;
    argv[1] = badset;
    argv[2] = NULL;
    rc = test_setup_main(2, argv);
    check(rc == 1, "a bad setting ends the run with 1 before the Windows test", what);
    argv[1] = odd;
    rc = setup_run_captured(2, argv, out, sizeof(out));
    check(rc == 1, "an unknown switch ends the run with 1 before the Windows test", what);
    argv[1] = NULL;
    setup_recover_calls = setup_installs = 0;
    rc = test_setup_main(1, argv);
    check(rc == 2 && !setup_recover_calls && !setup_installs,
          "inside Windows the run ends with 2 before recovery", what);
    setup_in_windows = 0;
    ed_quiet = 0;
    setup_yes = 0;
}

static void name_rule_cases(void)
{
    static const char *const good[] = { "C:\\CONFIG.SYS", "C:\\AUTOEXEC.BAT", "C:\\CONFIG.RDU",
        "C:\\AUTOEXEC.RDU", "C:\\RDCUSB\\RDCUCD.SYS",
        "C:\\WINDOWS\\SYSTEM.INI", "D:\\WIN31\\WIN.RDU", "C:\\RDCUSB\\RDCUDOS.SYS",
        "C:\\WINDOWS\\SYSTEM\\RDCUMOUS.DRV", "C:\\RDCUSB\\RDCUTRDO.EXE", "C:\\RDCUSB\\RDCUBNCH.EXE",
        "C:\\RDCUSB\\RDCUXFER.EXE", "C:\\RDCUSB\\RDCUSERP.EXE", "C:\\WINDOWS\\IOS.INI", "C:\\WINDOWS\\IOS.RDU",
        "C:\\RDCUSB\\RDCUMKB.EXE", "C:\\RDCUSB\\RDCUBOOT.BIN",
        "C:\\WINDOWS\\SYSTEM\\RDCUSND.DRV", "C:\\WINDOWS\\SYSTEM\\RDCUBEEP.DRV", "C:\\RDCUSB\\RDCUMIX.EXE",
        "C:\\RDCUSB\\RDCUATST.EXE", "C:\\RDCUSB\\RDCUCAM.EXE", "C:\\RDCUSB\\RDCUSND.VOL",
        /* every file of Setup's package list (rdcusetu.c, pkgfiles) and the enhanced mode images */
        "C:\\RDCUSB\\RDCUTR16.EXE", "C:\\RDCUSB\\RDCUTR12.EXE", "C:\\RDCUSB\\RDCUTRFS.EXE", "C:\\RDCUSB\\OEMSETUP.INF", "C:\\RDCUSB\\RDCUWAPI.COM", "C:\\RDCUSB\\RDCUWHL.EXE", "C:\\RDCUSB\\RDCUGRP.EXE", "C:\\RDCUSB\\RDCUSB.TXT", "C:\\RDCUSB\\RDCUINS.EXE", "C:\\RDCUSB\\RDCUUNI.EXE", "C:\\RDCUSB\\RDCUSBD.INI", "C:\\RDCUSB\\RDCUCORE.BIN", "C:\\RDCUSB\\RDCUENH.386", "C:\\RDCUSB\\RDCUW30.386",
        "C:\\RDCUSB\\PLAT.386", "C:\\RDCUSB\\RDCULAP.386", NULL };
    static const char *const bad[] = { "C:\\DOS\\CONFIG.SYS", "c:\\config.sys", "C:\\X\\USER.TXT",
        "C:\\LONGNAME12\\WIN.INI", "C:\\RDCUSB\\RDCUDOS.SYS\\X", "CONFIG.SYS", "C:\\A..B\\WIN.INI",
        "C:\\RDCUSB\\RDCUDOS.RD$", "C:\\X\\AUTOEXEC.RDU", "C:\\RDCUSB\\RDCUTRDO.$$$", "C:\\RDCUSB\\RDCUTRDO.EXE\\X",
        "C:\\RDCUSB\\RDCUINF.EXE", "C:\\WINDOWS\\IOS.$$$", "C:\\WINDOWS\\IOS.RD$", "C:\\RDCUSB\\RDCUBOOT.SAV", NULL };
    int i;
    for (i = 0; good[i]; i++)
        check(tx_name_ok(good[i]), good[i], "a name the journal may record");
    for (i = 0; bad[i]; i++)
        check(!tx_name_ok(bad[i]), bad[i], "a name the journal may not record");
}

static void replace_cases(void)
{
    static char jb[4096];
    static char n[120];
    const char *st;
    FILE *f;
    long jl;
    int i, k, at, ok, cut, last;

    for (i = 0; i < 3; i++) {
        wpath(lp[i], fn[i]);
        live[i] = lp[i];
        watch[i] = lp[i];
    }
    wpath(jn, "RDCUTX.LOG");
    ed_fault = fault_fn;

    /* three files: no failure, then a failure at each of the six renames; every file
       replaced or every file as it was, never more than one live file missing */
    nwatch = 3;
    for (at = 0; at <= 6; at++) {
        fresh3(3);
        reset_faults();
        fail_mask = at ? 1UL << (at - 1) : 0;
        i = f_replace_all(jn, 3, live);
        ok = (at == 0 ? i == 0 : i == -1) && settled(3, &st) && !strcmp(st, at == 0 ? "NNN" : "OOO");
        sprintf(n, "three files, a rename failing at %d", at);
        check(ok, "every file replaced, or every file as it was, the journal gone", n);
        check(most_missing <= 1, "at no rename more than one live file missing", n);
    }
    nwatch = 0;

    /* a power loss at each rename: the next run's recovery leaves each file wholly old or
       wholly new, nothing beside it */
    for (at = 1; at <= 6; at++) {
        fresh3(3);
        reset_faults();
        crash_op = ED_RENAME;
        crash_at = at;
        if (!setjmp(crash))
            f_replace_all(jn, 3, live);
        reset_faults();
        i = tx_recover(jn, test_ok, NULL);
        sprintf(n, "a power loss at rename %d", at);
        check(i == 0 && settled(3, NULL), "recovered: each file old or new, the journal gone", n);
    }

    /* the restore of a replaced file fails: the replacement and the original both kept,
       and the journal; the next run's recovery settles them */
    fresh3(2);
    reset_faults();
    fail_mask = (1UL << 2) | (1UL << 4);   /* file 1's first rename, then file 0's restore */
    i = f_replace_all(jn, 2, live);
    check(i == -1 && !strcmp(rfile(fn[0]), "NEW") && !strcmp(rfile(fr[0]), "OLD") &&
          !strcmp(rfile(fn[1]), "OLD") && f_there(jn),
          "a restore that fails keeps the replacement, the original and the journal", "replace");
    reset_faults();
    check(tx_recover(jn, test_ok, NULL) == 0 && settled(2, NULL), "recovered after it", "replace");

    /* a write of the journal that fails: nothing renamed, no journal, the staged files gone */
    fresh3(3);
    reset_faults();
    write_fail = 2;
    i = f_replace_all(jn, 3, live);
    check(i == -1 && settled(3, &st) && !strcmp(st, "OOO"), "a failing write of the journal: nothing replaced", "replace");

    /* a delete that fails during recovery: the journal kept, and the next try settles */
    fresh3(3);
    reset_faults();
    crash_op = ED_RENAME;
    crash_at = 6;
    if (!setjmp(crash))
        f_replace_all(jn, 3, live);
    reset_faults();
    remove_fail = 1;
    i = tx_recover(jn, test_ok, NULL);
    check(i == -1 && f_there(jn), "a delete failing in the recovery keeps the journal", "replace");
    reset_faults();
    check(tx_recover(jn, test_ok, NULL) == 0 && settled(3, NULL), "the next recovery settles", "replace");

    /* the journal of a run stopped before its first rename, complete: cut at every byte of
       its last record and of its trailer, it is not whole; nothing is renamed or deleted,
       the live and staged files stay, the journal is kept */
    fresh3(3);
    reset_faults();
    crash_op = ED_RENAME;
    crash_at = 1;
    if (!setjmp(crash))
        f_replace_all(jn, 3, live);
    reset_faults();
    f = fopen(jn, "rb");
    jl = (long)fread(jb, 1, sizeof(jb), f);
    fclose(f);
    for (last = (int)jl - 2; last > 0 && jb[last] != '\n'; last--)
        ;
    for (i = last - 1; i > 0 && jb[i] != '\n'; i--)
        ;
    ok = 1;
    for (cut = i + 1; cut < jl; cut++) {
        fresh3(3);
        wfile("USER.TXT", "USER");
        f = fopen(jn, "wb");
        fwrite(jb, 1, cut, f);
        fclose(f);
        tx_recover(jn, test_ok, NULL);
        for (at = 0; at < 3; at++)
            ok = ok && !strcmp(rfile(fn[at]), "OLD") && !*rfile(fr[at]);
        ok = ok && !strcmp(rfile("USER.TXT"), "USER");
        for (at = 0; at < 3; at++)
            ok = ok && !strcmp(rfile(fs[at]), "NEW");
        ok = ok && f_there(jn);
    }
    check(ok, "a journal cut at every byte of its last record: nothing renamed or deleted, the journal kept", "replace");
    remove(jn);

    /* a journal damaged after its renames (its trailer's CRC changed): file 0 swapped in,
       file 1 left under its rollback name; only file 1, whose live file is gone, is put
       back; nothing is deleted; the journal is kept */
    fresh3(3);
    reset_faults();
    crash_op = ED_RENAME;
    crash_at = 4;
    if (!setjmp(crash))
        f_replace_all(jn, 3, live);
    reset_faults();
    f = fopen(jn, "rb");
    jl = (long)fread(jb, 1, sizeof(jb), f);
    fclose(f);
    jb[jl - 2] = (char)(jb[jl - 2] == '0' ? '1' : '0');
    f = fopen(jn, "wb");
    fwrite(jb, 1, jl, f);
    fclose(f);
    i = tx_recover(jn, test_ok, NULL);
    check(i == -1 && f_there(jn) && !strcmp(rfile(fn[1]), "OLD") && !*rfile(fr[1]) &&
          !strcmp(rfile(fn[0]), "NEW") && !strcmp(rfile(fr[0]), "OLD") && !strcmp(rfile(fs[2]), "NEW") &&
          !strcmp(rfile(fn[2]), "OLD"),
          "a journal damaged after its renames: the file that is gone put back, nothing deleted, the journal kept", "replace");
    remove(jn);

    /* no journal: a rollback copy of a fixed name is put back where its live file is gone,
       and left where it is there */
    {
        const char *fx[2];
        fresh3(0);
        wfile(fr[0], "OLD");
        fx[0] = live[0];
        fx[1] = NULL;
        check(tx_recover(jn, test_ok, fx) == 0 && !strcmp(rfile(fn[0]), "OLD") && !*rfile(fr[0]),
              "no journal: a fixed name's rollback copy put back where the file is gone", "replace");
        wfile(fr[0], "OTHER");
        check(tx_recover(jn, test_ok, fx) == -1 && !strcmp(rfile(fn[0]), "OLD") && !strcmp(rfile(fr[0]), "OTHER"),
              "no journal: a fixed name's rollback copy left beside its file", "replace");
    }

    /* journals not in their form: nothing changes, not even a file that is gone, and the
       journal is kept */
    {
        static char l1[300], l2[300], l3[300], l4[300], l5[300], l6[300], l7[300], l8[300];
        static const char *one[1];
        static const char *two[2];
        char autbat[260], autrdu[260];
        struct { const char *what; const char *const *lines; int n; const char *trailer; int nul; } bc[10];
        int nb = 0;
        sprintf(l1, "F\t%s\t\t00000000\t3\t00000000\n", lp[0]);                   /* an empty size */
        sprintf(l2, "F\t%s\t3x\t00000000\t3\t00000000\n", lp[0]);                 /* a suffix */
        sprintf(l3, "F\t%s\t99999999999\t00000000\t3\t00000000\n", lp[0]);        /* an overflow */
        sprintf(l4, "F\t%s\t3\t0000abcd\t3\t00000000\n", lp[0]);                  /* lower case */
        sprintf(l5, "F\t%s\t3\t00000000\t3\t00000000\n", lp[0]);
        wpath(autbat, "AUTOEXEC.BAT");
        wpath(autrdu, "AUTOEXEC.RDU");
        sprintf(l6, "F\t%s\t3\t00000000\t3\t00000000\n", autbat);
        sprintf(l7, "F\t%s\t3\t00000000\t3\t00000000\n", autrdu);
        sprintf(l8, "F\t%s\t3\t00000000\t3\t000000000\n", lp[0]);                 /* nine digits */
        one[0] = l1; bc[nb].what = "an empty size"; bc[nb].lines = one; bc[nb].n = 1; bc[nb].trailer = NULL; bc[nb++].nul = 0;
        bc[nb].what = "a size with a suffix"; bc[nb].lines = NULL; bc[nb].n = 1; bc[nb].trailer = l2; bc[nb++].nul = 0;
        bc[nb].what = "an overflowing size"; bc[nb].lines = NULL; bc[nb].n = 1; bc[nb].trailer = l3; bc[nb++].nul = 0;
        bc[nb].what = "a lower-case CRC"; bc[nb].lines = NULL; bc[nb].n = 1; bc[nb].trailer = l4; bc[nb++].nul = 0;
        bc[nb].what = "a CRC of nine digits"; bc[nb].lines = NULL; bc[nb].n = 1; bc[nb].trailer = l8; bc[nb++].nul = 0;
        bc[nb].what = "a NUL in a line"; bc[nb].lines = NULL; bc[nb].n = 1; bc[nb].trailer = l5; bc[nb++].nul = 1;
        bc[nb].what = "one name twice"; bc[nb].lines = NULL; bc[nb].n = 2; bc[nb].trailer = l5; bc[nb++].nul = 0;
        bc[nb].what = "two names sharing a staged name"; bc[nb].lines = NULL; bc[nb].n = 2; bc[nb].trailer = l6; bc[nb++].nul = 0;
        for (k = 0; k < nb; k++) {
            const char *body[2];
            body[0] = bc[k].trailer;
            body[1] = bc[k].trailer;
            if (k == 0)
                body[0] = l1;
            if (k == 7) {
                body[0] = l6;
                body[1] = l7;
            }
            fresh3(0);
            wfile(fr[0], "OLD");
            wfile("SYSTEM.RD$", "OLD");
            journal_of(body, bc[k].n, NULL);
            if (bc[k].nul) {
                /* a NUL put in place of a tab */
                f = fopen(jn, "r+b");
                fseek(f, 20, SEEK_SET);
                fputc(0, f);
                fclose(f);
            }
            i = tx_recover(jn, test_ok, NULL);
            check(i == -1 && f_there(jn) && !*rfile(fn[0]) && !strcmp(rfile(fr[0]), "OLD") &&
                  !strcmp(rfile("SYSTEM.RD$"), "OLD"), bc[k].what, "a journal not in its form: nothing changed");
            remove(jn);
            wremove("SYSTEM.RD$");
        }
        (void)two;
        /* a trailer whose count is past 32 bits: not whole, only a file that is gone put back */
        fresh3(0);
        wfile(fr[0], "OLD");
        two[0] = l5;
        journal_of(two, 1, "END\t4294967297\t00000000\n");
        i = tx_recover(jn, test_ok, NULL);
        check(i == -1 && f_there(jn) && !strcmp(rfile(fn[0]), "OLD"),
              "a trailer count past 32 bits: not whole, the journal kept", "replace");
        remove(jn);
        wremove(fn[0]);
    }

    /* an error looking for a file in the recovery: nothing is taken for absent, the journal
       kept; the next try settles */
    fresh3(3);
    reset_faults();
    crash_op = ED_RENAME;
    crash_at = 4;
    if (!setjmp(crash))
        f_replace_all(jn, 3, live);
    reset_faults();
    stat_fail = 1;
    i = tx_recover(jn, test_ok, NULL);
    stat_fail = 0;
    check(i == -1 && f_there(jn) && !*rfile(fn[1]) && !strcmp(rfile(fr[1]), "OLD"),
          "an error looking for a file: nothing taken for absent, the journal kept", "replace");
    check(tx_recover(jn, test_ok, NULL) == 0 && settled(3, NULL), "the next recovery settles", "replace");

    /* a stale journal whose names were used again since: its fingerprints do not match the
       files there now, which are left as they are, the journal kept */
    fresh3(3);
    reset_faults();
    crash_op = ED_RENAME;
    crash_at = 1;
    if (!setjmp(crash))
        f_replace_all(jn, 3, live);
    reset_faults();
    for (i = 0; i < 3; i++) {
        wremove(fs[i]);
        wremove(fn[i]);
    }
    wfile(fr[0], "USER0");                 /* where a live file was taken away */
    wfile(fn[1], "USER1");
    wfile(fs[1], "USER1S");                /* a staged name used again */
    i = tx_recover(jn, test_ok, NULL);
    check(i == -1 && f_there(jn) && !strcmp(rfile(fr[0]), "USER0") && !*rfile(fn[0]) &&
          !strcmp(rfile(fn[1]), "USER1") && !strcmp(rfile(fs[1]), "USER1S"),
          "a stale journal: the user's files left as they are, the journal kept", "replace");
    remove(jn);

    /* a name in the journal this installer does not write: nothing done */
    fresh3(1);
    f = fopen(jn, "wb");
    fprintf(f, "RDCUTX 1 0\nF\t%s/USER.TXT\t3\t0\t3\t0\n", wd);
    fclose(f);
    wfile("USER.RD$", "USER");
    check(tx_recover(jn, test_ok, NULL) == -1 && f_there(jn) && !strcmp(rfile("USER.RD$"), "USER"),
          "a journal naming another file: nothing done, the journal kept", "replace");
    remove(jn);

    /* a staged file that appears just before it is made: never made over */
    fresh3(0);
    plant = fs[0];
    {
        char p[260];
        FILE *g;
        wpath(p, fs[0]);
        plant = p;
        g = f_create(p);
        check(g == NULL && !strcmp(rfile(fs[0]), "PLANTED"), "a staged name that appears is not made over", "replace");
        if (g)
            fclose(g);
    }
    reset_faults();
    /* a rollback name already there refuses the replacement and is left */
    fresh3(1);
    wfile(fr[0], "OTHER");
    check(f_replace(jn, live[0]) == -1 && !strcmp(rfile(fr[0]), "OTHER") && !strcmp(rfile(fn[0]), "OLD") &&
          !f_there(jn), "a rollback name already there is refused, not deleted", "replace");
    fresh3(0);
    wremove("USER.TXT");
    wremove("USER.RD$");
    ed_fault = NULL;
}

/* finding: RDCUSND.DRV and RDCUSND.VOL share a base name; their staged and rollback
   names are distinct (f_stage), so an installation with both files present succeeds */
static void collision_cases(void)
{
    char drv[260], vol[260], sd[260], sv[260], rd[260], rv[260], j[260];
    const char *live[2];
    int r;

    wpath(drv, "RDCUSND.DRV");
    wpath(vol, "RDCUSND.VOL");
    f_stage(sd, drv, "$$$");
    f_stage(sv, vol, "$$$");
    f_stage(rd, drv, "RD$");
    f_stage(rv, vol, "RD$");
    check(strcmp(sd, sv) != 0 && strcmp(rd, rv) != 0,
          "distinct staged and rollback names for files sharing a base name", "staging");
    wpath(j, "RDCUTX.LOG");
    wfile("RDCUSND.DRV", "OLDDRV");
    wfile("RDCUSND.VOL", "OLDVOL");
    wfile_path(sd, "NEWDRV");
    wfile_path(sv, "NEWVOL");
    live[0] = drv;
    live[1] = vol;
    r = f_replace_all(j, 2, live);
    check(r == 0 && !strcmp(rfile("RDCUSND.DRV"), "NEWDRV") && !strcmp(rfile("RDCUSND.VOL"), "NEWVOL") &&
          !f_there(j),
          "both files replaced under distinct staged names", "staging");
    remove(j);
    wremove("RDCUSND.DRV");
    wremove("RDCUSND.VOL");
}

/* finding: an older installer wrote its journal (version 1) and renamed a file to the
   earlier beside rollback name; the recovery of this version finds that name and puts the
   file back, and does so with no journal for a fixed name */
static void upgrade_cases(void)
{
    char sys[260], line[300];
    const char *one[1], *fx[2];
    unsigned long crc;

    wpath(jn, "RDCUTX.LOG");
    wpath(sys, "SYSTEM.INI");
    /* a version-1 journal: the live file renamed to SYSTEM.RD$, its original there; the
       staged name is this version's, so the older name must still be looked for */
    wremove("SYSTEM.INI");
    wremove("SYSTEMI.RD$");
    wremove("SYSTEM.RD$");
    wfile("SYSTEM.RD$", "OLD");
    crc = tcrc(0xFFFFFFFFUL, "OLD") ^ 0xFFFFFFFFUL;
    sprintf(line, "F\t%s\t3\t00000000\t3\t%08lX\n", sys, crc);
    one[0] = line;
    jver = 1;
    /* this version's name of the same file there too: not the older journal's, left */
    wfile("SYSTEMI.RD$", "OLD");
    journal_of(one, 1, NULL);
    check(tx_recover(jn, test_ok, NULL) == 0 && !strcmp(rfile("SYSTEM.INI"), "OLD") &&
          !*rfile("SYSTEM.RD$") && !f_there(jn) && !strcmp(rfile("SYSTEMI.RD$"), "OLD"),
          "an older installer's journal: SYSTEM.RD$ put back as SYSTEM.INI, SYSTEMI.RD$ left", "upgrade");
    jver = 2;
    wremove("SYSTEMI.RD$");
    wremove("SYSTEM.INI");
    wremove("SYSTEM.RD$");
    /* a journal of this version, its swap done: its own rollback copy SYSTEMI.RD$ deleted;
       the earlier scheme's SYSTEM.RD$ and SYSTEM.$$$, there before the run, even with the
       journal's sizes and CRC-32s, are not its own and left as they were */
    wfile("SYSTEM.INI", "NEW");
    wfile("SYSTEMI.RD$", "OLD");
    wfile("SYSTEM.RD$", "OLD");
    wfile("SYSTEM.$$$", "NEW");
    sprintf(line, "F\t%s\t3\t%08lX\t3\t%08lX\n", sys, tcrc(0xFFFFFFFFUL, "NEW") ^ 0xFFFFFFFFUL, crc);
    one[0] = line;
    journal_of(one, 1, NULL);
    check(tx_recover(jn, test_ok, NULL) == 0 && !strcmp(rfile("SYSTEM.INI"), "NEW") && !*rfile("SYSTEMI.RD$") &&
          !strcmp(rfile("SYSTEM.RD$"), "OLD") && !strcmp(rfile("SYSTEM.$$$"), "NEW") && !f_there(jn),
          "this version's journal: its own copy deleted, the earlier scheme's names left", "upgrade");
    wremove("SYSTEM.INI");
    wremove("SYSTEM.RD$");
    wremove("SYSTEM.$$$");
    /* no journal: a fixed name's rollback copy under the older beside name is put back */
    wfile("SYSTEM.RD$", "OLD");
    fx[0] = sys;
    fx[1] = NULL;
    check(tx_recover(jn, test_ok, fx) == 0 && !strcmp(rfile("SYSTEM.INI"), "OLD") &&
          !*rfile("SYSTEM.RD$"),
          "no journal: an older installer's rollback name put back", "upgrade");
    wremove("SYSTEM.INI");
    wremove("SYSTEM.RD$");
}

/* ---------------------------------------------------------------- staged names a run owns */

/* the installer's copy into a staged name: made new, never over a file there, and what it
   made deleted where it fails */
static int scopy(const char *src, const char *dst)
{
    FILE *i, *o;
    int c;
    i = fopen(src, "rb");
    if (!i)
        return -1;
    o = f_create(dst);
    if (!o) {
        fclose(i);
        return -1;
    }
    while ((c = getc(i)) != EOF)
        putc(c, o);
    fclose(i);
    fclose(o);
    return 0;
}

static int sswap(const char *path)
{
    return f_replace(jn, path);
}

/* the names every run checks before it starts, and the installer's copy of a file and of a
   kept original through a staged name: a staged or rollback name that was there before the
   run is never deleted, and stays as it was */
static void own_cases(void)
{
    static const struct { const char *path; int kept, n; const char *name[4]; } dv[] = {
        { "C:\\CONFIG.SYS", 1, 4, { "C:\\CONFIGS.$$$", "C:\\CONFIGS.RD$", "C:\\CONFIGR.$$$", "C:\\CONFIGR.RD$" } },
        { "C:\\AUTOEXEC.BAT", 1, 2, { "C:\\AUTOEXEC.$$$", "C:\\AUTOEXEC.RD$", NULL, NULL } },
        { "C:\\WINDOWS\\SYSTEM.INI", 1, 4, { "C:\\WINDOWS\\SYSTEMI.$$$", "C:\\WINDOWS\\SYSTEMI.RD$",
                                             "C:\\WINDOWS\\SYSTEMR.$$$", "C:\\WINDOWS\\SYSTEMR.RD$" } },
        { "C:\\WINDOWS\\WIN.INI", 1, 4, { "C:\\WINDOWS\\WINI.$$$", "C:\\WINDOWS\\WINI.RD$",
                                          "C:\\WINDOWS\\WINR.$$$", "C:\\WINDOWS\\WINR.RD$" } },
        { "C:\\WINDOWS\\PROGMAN.INI", 1, 4, { "C:\\WINDOWS\\PROGMANI.$$$", "C:\\WINDOWS\\PROGMANI.RD$",
                                              "C:\\WINDOWS\\PROGMANR.$$$", "C:\\WINDOWS\\PROGMANR.RD$" } },
        { "C:\\WINDOWS\\SYSTEM\\RDCUSND.DRV", 0, 2, { "C:\\WINDOWS\\SYSTEM\\RDCUSNDD.$$$",
                                                      "C:\\WINDOWS\\SYSTEM\\RDCUSNDD.RD$", NULL, NULL } },
    };
    static const char *const kept[] = { "CONFIG", "SYSTEM", NULL };
    char n[4][PMAX + 4], live[260], bak[260], what[160], ln[16], bn[16], sn[16], rn[16];
    unsigned i;
    int k, c, ok;

    for (i = 0; i < sizeof(dv) / sizeof(dv[0]); i++) {
        c = f_derived(n, dv[i].path, dv[i].kept);
        ok = c == dv[i].n;
        for (k = 0; ok && k < c; k++)
            ok = !strcmp(n[k], dv[i].name[k]);
        sprintf(what, "the names checked before a run for %s", dv[i].path);
        check(ok, what, "own");
    }
    reset_faults();
    wpath(jn, "RDCUTX.LOG");
    for (k = 0; kept[k]; k++) {
        sprintf(ln, "%s.%s", kept[k], k ? "INI" : "SYS");
        sprintf(bn, "%s.RDU", kept[k]);
        sprintf(sn, "%sR.$$$", kept[k]);
        sprintf(rn, "%sR.RD$", kept[k]);
        wpath(live, ln);
        wpath(bak, bn);
        wremove(bn);
        wremove(sn);
        wremove(rn);
        wremove("RDCUTX.LOG");
        /* the kept original's staged name there before the run, no kept original yet */
        wfile(ln, "LIVE");
        wfile(sn, "SOMEONE'S");
        sprintf(what, "%s there before the run: the backup refused, %s as it was", sn, sn);
        check(f_put(live, bak, scopy, sswap) == -1 && !strcmp(rfile(sn), "SOMEONE'S") &&
              !strcmp(rfile(ln), "LIVE") && !f_there(bak) && !f_there(jn), what, "own");
        wremove(sn);
        /* the kept original's rollback name there before the run, a kept original there:
           the run's own staged copy goes, the rollback name stays as it was */
        wfile(bn, "KEPT");
        wfile(rn, "SOMEONE'S");
        sprintf(what, "%s there before the run: the backup refused, %s as it was", rn, rn);
        check(f_put(live, bak, scopy, sswap) == -1 && !strcmp(rfile(rn), "SOMEONE'S") &&
              !strcmp(rfile(bn), "KEPT") && !*rfile(sn) && !f_there(jn), what, "own");
        wremove(rn);
        wremove(bn);
        /* nothing there: the kept original made, no staged name left */
        sprintf(what, "%s kept as %s through %s, nothing left beside it", ln, bn, sn);
        check(f_put(live, bak, scopy, sswap) == 0 && !strcmp(rfile(bn), "LIVE") &&
              !strcmp(rfile(ln), "LIVE") && !*rfile(sn) && !*rfile(rn) && !f_there(jn), what, "own");
        wremove(bn);
        wremove(ln);
    }
    /* a package file whose staged name is there before the run: refused, left as it was */
    wfile("RDCUSND.DRV", "OLD");
    wfile("NEW.DRV", "NEW");
    wfile("RDCUSNDD.$$$", "SOMEONE'S");
    wpath(live, "RDCUSND.DRV");
    wpath(bak, "NEW.DRV");
    check(f_put(bak, live, scopy, sswap) == -1 && !strcmp(rfile("RDCUSNDD.$$$"), "SOMEONE'S") &&
          !strcmp(rfile("RDCUSND.DRV"), "OLD"), "a sound driver's staged name there before the run: left as it was",
          "own");
    wremove("RDCUSNDD.$$$");
    check(f_put(bak, live, scopy, sswap) == 0 && !strcmp(rfile("RDCUSND.DRV"), "NEW") &&
          !*rfile("RDCUSNDD.$$$") && !*rfile("RDCUSNDD.RD$"), "the sound driver copied in, nothing left beside it",
          "own");
    wremove("RDCUSND.DRV");
    wremove("NEW.DRV");
}

/* ---------------------------------------------------------------- the CD device */

/* a text of the lines given, up to a NULL */
static TEXT *text_of(const char *const *l)
{
    TEXT *t = t_new();
    while (*l)
        add(t, *l++);
    return t;
}

static int lines_are(TEXT *t, const char *const *l, const char *name);

/* record 0054, section 4.1: the line of RDCUBTB.386 in SYSTEM.INI */
static void test_bt_line(void)
{
    static const char vxd[] = "C:\\RDCUSB\\RDCUBTB.386";
    const char *plain[] = { "[boot]", "[386Enh]", "device=*vpicd", "", "[drivers]", NULL };
    const char *with[] = { "[boot]", "[386Enh]", "device=*vpicd", "device=C:\\RDCUSB\\RDCUBTB.386", "",
                           "[drivers]", "", "[RdcUsb]", "RdcUsbBtVxd=RDCUBTB.386", NULL };
    const char *stack[] = { "[386Enh]", "device=C:\\BT\\BTWUSB.386", NULL };
    const char *usbwin[] = { "[386Enh]", "device=C:\\USBWIN\\USBWIN.386",
                             "device=C:\\OLD\\RDCUBTB.386", NULL };
    TEXT *t = text_of(plain);

    check(!bt_named(t), "no line of the bridge", "bt");
    check(!bt_remove(t, "C:\\WINDOWS") && lines_are(t, plain, "bt"), "nothing to take out", "bt");
    check(!bt_install(t, vxd) && lines_are(t, with, "bt") && bt_named(t), "the line put at the section's end",
          "bt");
    check(!bt_install(t, vxd) && lines_are(t, with, "bt"), "a second run changes nothing", "bt");
    check(!bt_remove(t, "C:\\WINDOWS") && !bt_named(t), "the line and the mark taken out", "bt");
    t_free(t);
    t = text_of(stack);
    check(!bt_install(t, vxd), "the line beside a stack's", "bt");
    check(!bt_remove(t, "C:\\WINDOWS") && bt_named(t), "kept while the stack's line is there", "bt");
    t_free(t);
    {
        const char *other[] = { "[386Enh]", "device=*vpd ; RDCUBTB.386 USBWIN.386", NULL };
        t = text_of(other);
        check(!bt_named(t) && !bt_remove(t, "C:\\WINDOWS") && lines_are(t, other, "bt"),
              "a name in a comment is not a line that loads it", "bt");
        check(!bt_install(t, vxd) && bt_named(t), "nor is another program's named there", "bt");
        t_free(t);
    }
    t = text_of(usbwin);
    check(!bt_install(t, vxd) && !bt_named(t) && t->n == 2, "none beside USBWIN.386, an old one taken out",
          "bt");
    t_free(t);
    {
        /* DOS memory: Setup holds several texts at once (record 0009) */
        TEXT *m = t_new(), *c;
        int k;
        for (k = 0; k < 70; k++)
            add(m, "x=1");
        check(m->n == 70 && m->cap >= 70 && m->cap <= 134 && sizeof(*m) <= 32,
              "a small text takes room for its own lines only", "memory");
        check(m->eol[0] == 0 && m->eol[69] == 0, "a line set in place ends as a new text's does",
              "memory");
        c = copy(m);
        check(c->n == 70 && t_same(c, m), "a copy holds every line", "memory");
        t_free(c);
        t_free(m);
    }
}

/* record 0055, 3.1: the sound drivers for enhanced mode */
static int yes_calls, yes_answer;

static int say_yes(const char *file)
{
    (void)file;
    yes_calls++;
    return yes_answer;
}

static int key_is(TEXT *t, const char *sec, const char *key, const char *want)
{
    char v[VMAX];
    return ini_find(t, sec, key, v) < 0 ? !want : want && !strcmp(v, want);
}

/* the lines, without the section Setup keeps its own values in */
static int back_as(TEXT *t, const char *const *l)
{
    TEXT *o = text_of(l);
    int r = t_same(t, o);
    t_free(o);
    return r;
}

static void test_sound_enh(void)
{
    static const char *const plain[] = { "[boot]", "sound.drv=mmsound.drv", "[drivers]", "timer=timer.drv", NULL };
    static const char *const blaster[] = { "[boot]", "[drivers]", "wave=sndblst.drv", "midi=msadlib.drv",
                                           "aux=", "wave1=other.drv", NULL };
    static const char *const audio[] = { "[boot]", "sound.drv=winbeep.drv", "[drivers]", "wave=winsound.drv",
                                         "midi=winsound.drv", "aux=winsound.drv", NULL };
    static const char *const beeper[] = { "[boot]", "sound.drv=sound.drv", NULL };
    static const char *const nodrv[] = { "[boot]", "shell=progman.exe", NULL };
    TEXT *t;
    int i, r;

    quiet(1);
    t = text_of(plain);
    r = !snd_ours(t) && !snd_beside(t, "w", NULL) && snd_ours(t) && key_is(t, "drivers", "wave", SNDDRV) &&
        key_is(t, "drivers", "midi", SNDDRV) && key_is(t, "drivers", "aux", SNDDRV) &&
        key_is(t, "drivers", "wave1", NULL) && key_is(t, "boot", "sound.drv", "mmsound.drv");
    r = r && !snd_beside(t, "w", NULL) && key_is(t, "drivers", "wave1", NULL);
    r = r && !snd_off(t, "C:\\WINDOWS") && !snd_ours(t) && back_as(t, plain);
    check(r, "plain: the three keys, once, and taken out again", "sound");
    t_free(t);

    t = text_of(blaster);
    r = !snd_beside(t, "w", NULL) && key_is(t, "drivers", "wave", "sndblst.drv") &&
        key_is(t, "drivers", "wave1", "other.drv") && key_is(t, "drivers", "wave2", SNDDRV) &&
        key_is(t, "drivers", "midi", "msadlib.drv") && key_is(t, "drivers", "midi1", SNDDRV) &&
        key_is(t, "drivers", "aux", SNDDRV) && snd_ours(t);
    r = r && !snd_beside(t, "w", NULL) && key_is(t, "drivers", "wave3", NULL) && key_is(t, "drivers", "midi2", NULL);
    check(r, "a Sound Blaster stays, ours beside it on the first free number, once", "sound");
    r = !snd_off(t, "C:\\WINDOWS") && !snd_ours(t) && key_is(t, "drivers", "wave2", NULL) &&
        key_is(t, "drivers", "midi1", NULL) && key_is(t, "drivers", "wave", "sndblst.drv") &&
        key_is(t, "drivers", "wave1", "other.drv") && key_is(t, "drivers", "aux", NULL) && ini_sec(t, "RdcUsb") < 0;
    check(r, "sound left out again: the Sound Blaster's lines as they were", "sound");
    t_free(t);

    t = text_of(blaster);
    r = !snd_beside(t, "w", NULL);
    r = r && sys_remove(t, "C:\\WINDOWS") == 0 && key_is(t, "drivers", "wave2", NULL) &&
        key_is(t, "drivers", "midi1", NULL) && key_is(t, "drivers", "wave", "sndblst.drv");
    check(r, "removal takes the added keys out", "sound");
    t_free(t);

    t = text_of(audio);
    yes_calls = 0;
    r = !snd_beside(t, "w", say_yes) && !snd_beside(t, "b", say_yes) && !yes_calls &&
        key_is(t, "drivers", "wave", "winsound.drv") && key_is(t, "drivers", "wave1", SNDDRV) &&
        key_is(t, "drivers", "midi1", SNDDRV) && key_is(t, "drivers", "aux1", SNDDRV) &&
        key_is(t, "boot", "sound.drv", "winbeep.drv");
    r = r && !snd_off(t, "C:\\WINDOWS") && back_as(t, audio);
    check(r, "WINAUDIO's drivers stay: ours beside, its beeper kept, all back", "sound");
    t_free(t);

    {
        static const char *const empty1[] = { "[boot]", "[drivers]", "wave=other.drv", "wave1=", NULL };
        static const char *const nine[] = { "[boot]", "[drivers]", "wave=other.drv", "wave1=a.drv", "wave2=b.drv",
                                            "wave3=c.drv", "wave4=d.drv", "wave5=e.drv", "wave6=f.drv",
                                            "wave7=g.drv", "wave8=h.drv", "wave9=i.drv", NULL };
        static char big[VMAX + 16];
        const char *over[] = { "[boot]", "[drivers]", "wave=other.drv", "wave1=", NULL, NULL };

        t = text_of(empty1);
        r = !snd_beside(t, "w", NULL) && key_is(t, "drivers", "wave1", "") && key_is(t, "drivers", "wave2", SNDDRV);
        r = r && !snd_off(t, "C:\\WINDOWS") && key_is(t, "drivers", "wave1", "") && key_is(t, "drivers", "wave2", NULL);
        check(r, "an empty wave1= is kept through sound in and out", "sound");
        t_free(t);

        t = text_of(nine);
        r = !snd_beside(t, "w", NULL) && key_is(t, "drivers", "wave", "other.drv") &&
            key_is(t, "drivers", "wave9", "i.drv") && key_is(t, "drivers", "wave10", NULL);
        r = r && !snd_off(t, "C:\\WINDOWS") && back_as(t, nine);
        check(r, "wave and all nine numbered keys taken: that group is left alone", "sound");
        t_free(t);

        strcpy(big, "wave2=");
        memset(big + 6, 'x', VMAX);
        over[4] = big;
        t = text_of(over);
        r = !snd_beside(t, "w", NULL) && key_is(t, "drivers", "wave3", SNDDRV);
        r = r && !snd_off(t, "C:\\WINDOWS") && key_is(t, "drivers", "wave3", NULL) && back_as(t, over);
        check(r, "a numbered key too long to read is not taken for a free one", "sound");
        t_free(t);
    }

    /* changed by hand after us */
    t = text_of(blaster);
    r = !snd_beside(t, "w", NULL);
    for (i = 0; i < t->n; i++) {
        if (!strcmp(t->l[i], "wave2=" SNDDRV))
            strcpy(t->l[i], "wave2=mine.drv");
        else if (!strcmp(t->l[i], "aux=" SNDDRV))
            strcpy(t->l[i], "aux=aux.drv");
    }
    r = r && !snd_off(t, "C:\\WINDOWS") && key_is(t, "drivers", "wave2", "mine.drv") &&
        key_is(t, "drivers", "aux", "aux.drv") && key_is(t, "drivers", "midi1", NULL);
    check(r, "a key changed by hand is left as it is", "sound");
    t_free(t);

    t = text_of(beeper);
    yes_calls = 0;
    yes_answer = 0;
    r = !snd_beside(t, "b", say_yes) && yes_calls == 1 && !snd_ours(t) && key_is(t, "boot", "sound.drv", "sound.drv");
    r = r && !snd_beside(t, "b", NULL) && !snd_ours(t);
    check(r, "Windows 3.0's own sound driver is not replaced without a yes", "sound");
    yes_answer = 1;
    r = !snd_beside(t, "b", say_yes) && key_is(t, "boot", "sound.drv", BEEPDRV) && snd_ours(t) &&
        !snd_off(t, "C:\\WINDOWS") && back_as(t, beeper);
    check(r, "with a yes it is, and put back", "sound");
    t_free(t);

    {
        static const char *const paths[] = { "[boot]", "sound.drv=C:\\CARD\\CARD.DRV", "[drivers]",
                                             "wave=C:\\OLD\\RDCUSND.DRV", NULL };
        t = text_of(paths);
        yes_calls = 0;
        yes_answer = 1;
        r = !snd_beside(t, "b", say_yes) && !yes_calls && key_is(t, "boot", "sound.drv", "C:\\CARD\\CARD.DRV");
        check(r, "a sound driver named by a path is not replaced", "sound");
        r = !snd_beside(t, "w", NULL) && key_is(t, "drivers", "wave", "C:\\OLD\\RDCUSND.DRV") &&
            key_is(t, "drivers", "wave1", SNDDRV);
        check(r, "a line naming a driver elsewhere is another's: ours is added by its own name", "sound");
        t_free(t);
    }

    t = text_of(nodrv);
    yes_calls = 0;
    r = !snd_beside(t, "b", say_yes) && !yes_calls && key_is(t, "boot", "sound.drv", BEEPDRV) &&
        !snd_off(t, "C:\\WINDOWS") && back_as(t, nodrv);
    check(r, "with no sound driver there nothing is asked", "sound");
    t_free(t);
    quiet(0);
}

/* record 0055: the optional parts, as Setup takes and writes the choice */
/* design record 0058, section 8: the built-in part's lines */
static void test_lap(void)
{
    const char *cfg[] = { "DEVICE=C:\\DOS\\HIMEM.SYS", "[a]", "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS /NOCAM",
                          "[b]", "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS", NULL };
    const char *fd[] = { "12?DEVICE=C:\\RDCUSB\\RDCUDOS.SYS", NULL };
    const char *other[] = { "DEVICE=C:\\X\\PLATDRV.SYS /M:THEIRS", "DEVICE=C:\\RDCHWIN\\RDCHDRV.SYS",
                            NULL };
    char opts[256];
    TEXT *t = text_of(cfg);

    check(cfg_lap_look(t) == 0, "no built-in line at first", "lap");
    check(!cfg_lap_put(t, "C:\\RDCUSB", "/NOTP", 0, NULL) && t->n == 7 &&
          !strcmp(t->l[2], "DEVICE=C:\\RDCUSB\\RDCULAP.SYS /NOTP") &&
          !strcmp(t->l[5], "DEVICE=C:\\RDCUSB\\RDCULAP.SYS /NOTP"),
          "our line stands before each line of the driver", "lap");
    check(cfg_lap_look(t) == LAP_LINE, "and is found", "lap");
    check(cfg_lap_take(t, opts, 0) == 2 && t->n == 5 && !strcmp(opts, "/NOTP"),
          "taken out, with its switches", "lap");
    check(!cfg_lap_put(t, "C:\\RDCUSB", "", 1, NULL) && t->n == 9 &&
          !strcmp(t->l[2], "DEVICE=C:\\RDCUSB\\PLATDRV.SYS /NOPS2 /NOTP /NOKBC /NOSMB /NORELOC /M:RDCULAPI") &&
          !strcmp(t->l[3], "DEVICE=C:\\RDCUSB\\RDCULAP.SYS"),
          "the platform's line before ours", "lap");
    check(cfg_lap_look(t) == (LAP_LINE | LAP_I2C) && cfg_lap_take(t, NULL, 0) == 4 && t->n == 5,
          "both taken out", "lap");
    t_free(t);
    t = text_of(fd);
    check(!cfg_lap_put(t, "C:\\RDCUSB", "", 0, NULL) &&
          !strcmp(t->l[0], "12?DEVICE=C:\\RDCUSB\\RDCULAP.SYS"),
          "FreeDOS's menu numbers go in front of ours", "lap");
    t_free(t);
    t = text_of(other);
    check(cfg_lap_look(t) == (LAP_PLAT_OTHER | LAP_WINHID) && !cfg_lap_take(t, NULL, 0) && t->n == 2,
          "another's lines are named and left", "lap");
    t_free(t);
}

/* cfg_add and the part's lines together, as Setup's run makes them on an update */
static int lap_update(TEXT *t, const char *serial, int i2c)
{
    cfg_add(t, "C:\\RDCUSB", NULL);
    return cfg_lap_put(t, "C:\\RDCUSB", "", i2c, serial);
}

/* the line of t that holds s, -1 where none does */
static int lap_at(const TEXT *t, const char *s)
{
    int i;

    for (i = 0; i < t->n; i++)
        if (strstr(t->l[i], s))
            return i;
    return -1;
}

/* lines that are there stay, each with its own switches */
static void test_lap_more(void)
{
    const char *cfg[] = {
        "DEVICE=C:\\DOS\\HIMEM.SYS",
        "[menu]", "menuitem=a", "menuitem=b", "menuitem=c",
        "[a]", "DEVICE=C:\\OLD\\PLATDRV.SYS /M:RDCULAPI /NOVXD",
        "DEVICE=C:\\OLD\\RDCULAP.SYS", "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS",
        "[b]", "DEVICE=C:\\RDCUSB\\RDCULAP.SYS /SERIAL:COM2,elo", "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS",
        "[c]", "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS", NULL };
    /* one driver line would serve both: ours cannot stand before it for one of them alone */
    const char *shared[] = {
        "[menu]", "menuitem=a", "menuitem=b",
        "[common]", "DEVICE=C:\\DOS\\HIMEM.SYS",
        "[a]", "DEVICE=C:\\RDCUSB\\RDCULAP.SYS", "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS",
        "[b]", "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS", NULL };
    const char *after[] = { "DEVICE=C:\\DOS\\HIMEM.SYS", "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS",
                            "DEVICE=C:\\RDCUSB\\RDCULAP.SYS", NULL };
    const char *menu[] = { "1?DEVICE=C:\\RDCUSB\\PLATDRV.SYS /M:RDCULAPI",
                           "1?DEVICE=C:\\RDCUSB\\RDCULAP.SYS -SERIAL:COM2,elo",
                           "1?DEVICE=C:\\RDCUSB\\RDCUDOS.SYS", NULL };
    char opts[256];
    TEXT *t = text_of(cfg), *x;
    int n, r;

    n = t->n;
    r = lap_update(t, NULL, 0);
    check(!r && lap_at(t, "OLD") < 0 && lap_at(t, "/NOVXD") >= 0 &&
          lap_at(t, "/M:RDCULAPI") >= 0 && lap_at(t, "/NORELOC") >= 0 &&
          lap_at(t, "RDCULAP.SYS /SERIAL:COM2,elo") >= 0,
          "the lines stay, in the new folder, with their switches", "lap");
    {
        int i, ours = 0;
        for (i = 0; i < t->n; i++)
            ours += strstr(t->l[i], "RDCULAP.SYS") != NULL;
        check(ours == 2, "none is added to a configuration without one", "lap");
    }
    x = copy(t);
    check(!lap_update(x, "COM3,mtouch", 0) && lap_at(x, "/SERIAL:COM3,mtouch") >= 0 &&
          lap_at(x, "COM2") < 0, "a screen named takes the place of the line's", "lap");
    check(!lap_update(x, "", -1) && lap_at(x, "SERIAL") < 0 && lap_at(x, "PLATDRV") < 0,
          "one dropped leaves none, and the platform's line goes where it may not be", "lap");
    t_free(x);
    t_free(t);
    t = text_of(shared);
    x = copy(t);
    r = cfg_lap_put(x, "C:\\RDCUSB", "", 0, NULL);
    check(!r, "as it is, the order holds", "lap");
    cfg_add(t, "C:\\RDCUSB", NULL);
    n = lap_at(t, "RDCUDOS");
    r = cfg_lap_put(t, "C:\\RDCUSB", "", 0, NULL);
    check(r == CFG_NOPLACE || (!r && lap_at(t, "RDCULAP.SYS") < lap_at(t, "RDCUDOS")),
          "a driver line moved in front of ours is told, or ours goes first", "lap");
    t_free(x);
    t_free(t);
    t = text_of(after);
    check(!cfg_lap_put(t, "C:\\RDCUSB", "", 0, NULL) &&
          lap_at(t, "RDCULAP.SYS") < lap_at(t, "RDCUDOS"),
          "a line after the driver's in one block goes before it", "lap");
    t_free(t);
    {
        const char *forms[] = { "DEVICEHIGH=/L:1,100 C:\\OLD\\RDCULAP.SYS /SERIAL:COM2,elo",
                                "DEVICE=C:\\OLD\\PLATDRV.SYS /M:RDCULAPI",
                                "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS", NULL };
        const char *left[] = { "DEVICE=C:\\OLD\\PLATDRV.SYS /M:RDCULAPI",
                               "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS", NULL };
        t = text_of(forms);
        check(!cfg_lap_put(t, "C:\\RDCUSB", "", 0, NULL) &&
              !strncmp(t->l[0], "DEVICEHIGH=/L:1,100 C:\\RDCUSB\\RDCULAP.SYS /SERIAL:COM2,elo", 58) &&
              !cfg_lap_missing(t), "a line's command and switches stay, the folder changes", "lap");
        t_free(t);
        t = text_of(left);
        check(cfg_lap_missing(t) != NULL, "a configuration without our line is found", "lap");
        check(!cfg_lap_put(t, "C:\\RDCUSB", "", 1, NULL) && t->n == 3 && lap_at(t, "OLD") < 0,
              "a platform line left alone is not doubled", "lap");
        t_free(t);
    }
    t = text_of(menu);
    check(cfg_lap_look(t) == (LAP_LINE | LAP_I2C | LAP_SERIAL), "menu lines of ours are ours", "lap");
    check(!cfg_lap_put(t, "C:\\RDCUSB", "", 0, NULL) && t->n == 3 &&
          !strncmp(t->l[1], "1?DEVICE=", 9) && strstr(t->l[1], "-SERIAL:COM2,elo"),
          "a menu line stays one", "lap");
    check(cfg_lap_take(t, opts, 0) == 2 && t->n == 1 && !strcmp(opts, "-SERIAL:COM2,elo"),
          "and their switches are read", "lap");
    t_free(t);
}

/* Setup's record of the answer */
static void test_lap_record(void)
{
    struct lapans a, b;
    char dir[PMAX];

    strcpy(dir, outdir);
    memset(&a, 0, sizeof(a));
    a.part = 1;
    strcpy(a.screen, "none");
    strcpy(a.opts, "/SERIAL:COM2,elo /NOTP");
    check(!lap_ans_write(dir, &a) && lap_ans_read(dir, &b) && b.part && !b.done &&
          !strcmp(b.opts, a.opts) && !strcmp(b.screen, "none"), "written and read back", "lap");
    a.part = 0;
    a.done = 1;
    a.opts[0] = 0;
    check(!lap_ans_write(dir, &a) && lap_ans_read(dir, &b) && !b.part && b.done && !b.opts[0],
          "a cleared answer", "lap");
    check(!lap_recorded(NULL, 0) && !lap_recorded(&b, 1) && lap_recorded(&b, 0),
          "a finished answer decides only where no line loads the driver", "lap");
    b.done = 0;
    check(lap_recorded(&b, 1), "an unfinished one decides over the lines", "lap");
    check(!b.keys, "no answer about the keyboard is none", "lap");
    a.keys = LAP_KEYS_OFF;
    a.mark = 0xBEEF;
    check(!lap_ans_write(dir, &a) && lap_ans_read(dir, &b) && b.keys == LAP_KEYS_OFF &&
          b.mark == 0xBEEF, "the keyboard's answer is kept, with the BIOS's mark", "lap");
    a.keys = LAP_KEYS_ON;
    check(!lap_ans_write(dir, &a) && lap_ans_read(dir, &b) && b.keys == LAP_KEYS_ON,
          "either way", "lap");
}

/* /I2CKBD on the lines (record 0061) */
static void test_lap_keys_lines(void)
{
    static const char *const in[] = { "/I2CKBD:1A2B /NOTP", "/NOTP -i2ckbd", "/I2CKBD/NOTP",
                                      "/NOTP /I2CKBD:ffff" };
    static const char *const digits[] = { "1A2B", "", "", "ffff" };
    const char *cfg[] = { "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS", NULL };
    char o[64], was[5];
    TEXT *t;
    int i;

    for (i = 0; i < 4; i++) {
        strcpy(o, in[i]);
        check(lap_keys_take(o, was) && !strcmp(was, digits[i]) && strstr(o, "/NOTP") &&
              !strstr(o, "KBD") && !strstr(o, "kbd"), in[i], "lap");
    }
    strcpy(o, "/I2CKBDX /NOTP");
    check(!lap_keys_take(o, was), "another switch is left", "lap");
    check(lap_keys_word("on") == KEYS_ON && lap_keys_word("OFF") == KEYS_OFF &&
          lap_keys_word("Ask") == KEYS_ASK && !lap_keys_word("") && !lap_keys_word("once"),
          "the values of Setup's /I2CKBD:", "lap");
    t = text_of(cfg);
    cfg_lap_keys = "/I2CKBD:1A2B";
    check(!lap_update(t, NULL, 1) && lap_at(t, "RDCULAP.SYS /I2CKBD:1A2B") >= 0 &&
          lap_at(t, "PLATDRV.SYS /I2CKBD") < 0 && (cfg_lap_look(t) & LAP_KEYS),
          "a new line has the switch, the platform's none", "lap");
    cfg_lap_keys = NULL;
    check(!lap_update(t, NULL, 1) && lap_at(t, "RDCULAP.SYS /I2CKBD:1A2B") >= 0,
          "an update keeps it", "lap");
    cfg_lap_keys = "/I2CKBD:00FF";
    check(!lap_update(t, NULL, 1) && lap_at(t, "RDCULAP.SYS /I2CKBD:00FF") >= 0 &&
          lap_at(t, "1A2B") < 0, "a new mark takes its place", "lap");
    cfg_lap_keys = "";
    check(!lap_update(t, NULL, 1) && lap_at(t, "I2CKBD") < 0 && !(cfg_lap_look(t) & LAP_KEYS),
          "and OFF takes it out", "lap");
    cfg_lap_keys = NULL;
    t_free(t);
}

/* the ticks, and the forms of line DOS takes */
static void test_lap_forms(void)
{
    static const char *const forms[] = {
        "DEVICE=C:/OLD/RDCULAP.SYS /SERIAL:COM2,elo",
        "DEVICE=C:\\OLD\\RDCULAP.SYS/SERIAL:COM2,elo",
        "DEVICE=\"C:\\OLD\\RDCULAP.SYS\" /SERIAL:COM2,elo",
        "DEVICE=C:\\OLD\\RDCULAP.SYS;pad",
        "1?DEVICE=\"C:\\MY DIR\\RDCULAP.SYS\" /SERIAL:COM2,elo"
    };
    const char *two[] = { "[a]", "DEVICE=C:\\RDCUSB\\RDCULAP.SYS /NOTP",
                          "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS", "[b]",
                          "DEVICE=C:\\RDCUSB\\RDCULAP.SYS /SERIAL:COM2,elo",
                          "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS", NULL };
    const char *plat[] = { "DEVICE=C:\\DOS\\HIMEM.SYS",
                           "DEVICE=C:\\RDCUSB\\PLATDRV.SYS /M:RDCULAPI /NOVXD",
                           "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS", NULL };
    char opts[256], path[PMAX];
    struct lapans a;
    TEXT *t;
    int i;

    for (i = 0; i < 5; i++) {
        const char *one[3];

        one[0] = forms[i];
        one[1] = "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS";
        one[2] = NULL;
        t = text_of(one);
        check(cfg_lap_look(t) & LAP_LINE, "the line is ours", forms[i]);
        check(!cfg_lap_put(t, "C:\\RDCUSB", "", 0, NULL) && t->n == 2 && lap_at(t, "OLD") < 0 &&
              lap_at(t, "MY DIR") < 0 && lap_at(t, "RDCUSB\\RDCULAP.SYS") >= 0,
              "it is edited, not doubled", forms[i]);
        t_free(t);
    }
    check(driver_line("DEVICE=C:/OLD/RDCUDOS.SYS/NOCAM", "RDCUDOS.SYS", path) &&
          !strcmp(path, "C:\\OLD\\RDCUDOS.SYS"), "the driver's own line too", "lap");
    t = text_of(two);
    check(cfg_lap_take(t, opts, 0) == 2 && cfg_lap_differ && !strcmp(opts, "/SERIAL:COM2,elo"),
          "of lines that differ the serial screen's stands", "lap");
    t_free(t);
    t = text_of(plat);
    check(!cfg_lap_put(t, "C:\\RDCUSB", "", 0, NULL) && t->n == 4 && lap_at(t, "/NOVXD") >= 0 &&
          lap_at(t, "PLATDRV") < lap_at(t, "RDCULAP.SYS"),
          "a platform line that was there is written again, with its switches", "lap");
    t_free(t);
    /* ticked by hand where nothing was found, a mouse driver loaded: it stays */
    memset(&a, 0, sizeof(a));
    a.part = a.done = 1;
    check(lap_box(NULL, 1, 1, 0) && lap_unasked(NULL, 1, 1, 0, 0) && lap_box(&a, 1, 1, 0) &&
          lap_unasked(&a, 1, 1, 0, 0) && lap_box(&a, 0, 0, 0) && lap_unasked(&a, 0, 0, 0, 0),
          "a part ticked by hand stays ticked and installed", "lap");
    check(!lap_box(&a, 0, 1, 1) && !lap_unasked(NULL, 0, 1, 1, 0) && lap_box(NULL, 0, 1, 1) &&
          lap_unasked(NULL, 0, 0, 1, 1),
          "a line taken out stays out; an update with no question adds none", "lap");
}

/* another maker's mouse driver is named; what /SERIAL: takes, as rdculapu.c parses it */
static void test_lap_other(void)
{
    const char *no[] = { "REM C:\\CTMOUSE.EXE", "C:\\MOUSEKEYS.COM", "DEVICE=C:\\DOS\\HIMEM.SYS",
                         "SET MOUSE=C:\\MOUSE", "C:\\MOUSE\\EDIT.EXE", "MOUSE.TXT", NULL };
    /* loaded before ours it takes the device; after ours it serves the pad */
    const char *yes[][4] = {
        { "DEVICE=C:\\DOS\\HIMEM.SYS", "DEVICE=C:\\DOS\\MOUSE.SYS /Y",
          "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS", NULL },
        { "DEVICE=C:\\DOS\\HIMEM.SYS", "DEVICEHIGH=C:\\CTMOUSE.EXE", NULL }
    };
    /* the last: cfg_add places the driver above that line */
    const char *after[][4] = {
        { "DEVICE=C:\\DOS\\HIMEM.SYS", "INSTALL=C:\\GMOUSE.EXE", NULL },
        { "LH /L:1 C:\\DOS\\CTMOUSE /3", "@loadhigh c:\\mouse.com", "MOUSE/S", NULL },
        { "DEVICE=C:\\DOS\\HIMEM.SYS", "12?DEVICEHIGH=C:\\CTMOUSE.EXE",
          "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS", NULL }
    };
    static const char *const good[] = {
        "COM2,elo", "com1,PenMount6000", "COM2,penmount6000,19200,IRQ10", "COM2,elo,IRQ5",
        "COM2,IRQ10,19200,elo", "COM2,9600,elo", "COM4,egalax,38400", "COM1,elo,300"
    };
    static const char *const bad[] = {
        "", "COM2", "COM5,elo", "COM2,elox", "COM2,elo,", "COM2,elo,57600", "COM2,elo,10000",
        "COM2,elo,200", "COM2,elo,IRQ6", "COM2,elo,IRQ2", "COM2,elo,elo", "COM2,elo,9600,4800",
        "COM2,elo /NOTP"
    };
    TEXT *t = text_of(no);
    int i;

    check(!lap_mouse(t), "no line loads a mouse driver", "lap");
    t_free(t);
    for (i = 0; i < 2; i++) {
        t = text_of(yes[i]);
        check(lap_mouse(t) != NULL, "a mouse driver's DEVICE line above ours", yes[i][1]);
        t_free(t);
    }
    {
        /* the driver's line in one block is not before a mouse line of another's */
        const char *menu[] = { "[menu]", "menuitem=a", "menuitem=b", "[common]",
                               "DEVICE=C:\\DOS\\HIMEM.SYS", "[a]", "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS",
                               "[b]", "DEVICE=C:\\MOUSE.SYS", NULL };
        const char *stuck[] = { "DEVICE=C:\\DOS\\HIMEM.SYS", "DEVICE=C:\\MOUSE.SYS/Y", NULL };

        t = text_of(menu);
        check(lap_mouse(t) != NULL, "a mouse driver in another configuration's block", "lap");
        t_free(t);
        t = text_of(stuck);
        check(lap_mouse(t) != NULL, "one with its switch attached", "lap");
        t_free(t);
    }
    for (i = 0; i < 3; i++) {
        t = text_of(after[i]);
        check(!lap_mouse(t), "one that loads after ours is left be", after[i][0]);
        t_free(t);
    }
    for (i = 0; i < (int)(sizeof(good) / sizeof(good[0])); i++)
        check(lap_serial_ok(good[i]), good[i], "lap");
    for (i = 0; i < (int)(sizeof(bad) / sizeof(bad[0])); i++)
        check(!lap_serial_ok(bad[i]), "a serial screen the driver refuses", bad[i]);
    {
        char o[64] = "/NOTP /serial:COM2,elo /NOVXD", v[LAP_SERMAX];
        check(lap_serial_take(o, v) && !strcmp(v, "COM2,elo") && !strcmp(o, "/NOTP /NOVXD") &&
              !lap_serial_take(o, v), "the serial switch taken out of a line's", "lap");
    }
}

static void test_parts(void)
{
    unsigned m;
    TEXT *t, *sample;
    const char *one[] = { "[RdcUsb]", ";RdcUsbDosNoSerial=0", ";RdcUsbDosNoSound=0", ";RdcUsbDosNoCamera=0",
                          ";RdcUsbDosNoTb=0", ";RdcUsbDosNoXfer=0", ";RdcUsbDosNoBt=0", NULL };
    int i, written = 0;

    check(!parts_list("ALL", &m) && m == PART_ALL, "ALL is every part", "parts");
    check(!parts_list("none", &m) && m == 0, "NONE is no part", "parts");
    check(!parts_list("SER,cam", &m) && m == (PART_SER | PART_CAM), "a list", "parts");
    check(!parts_list("SND,TB,XFER,BT", &m) && m == (PART_SND | PART_TB | PART_XFER | PART_BT), "the rest", "parts");
    check(parts_list("", &m) && parts_list("SER,", &m) && parts_list("USB", &m) && parts_list("SERX", &m),
          "a bad list is refused", "parts");
    check(!parts_answer("\n", PART_SND, &m) && m == PART_SND, "Enter keeps the choice", "parts");
    check(!parts_answer("0\n", PART_ALL, &m) && m == 0, "0 is none", "parts");
    check(!parts_answer("1, 3\n", PART_ALL, &m) && m == (PART_SER | PART_CAM), "numbers set the choice", "parts");
    check(!parts_answer("a\n", 0, &m) && m == (PART_ALL | PART_LAP), "A is all", "parts");
    check(!parts_answer("7\n", 0, &m) && m == PART_LAP, "7 is the built-in part", "parts");
    check(!parts_list("ALL,LAP", &m) && m == (PART_ALL | PART_LAP) && !parts_list("lap", &m) &&
          m == PART_LAP && !parts_list("LAP,SER", &m) && m == (PART_LAP | PART_SER) &&
          !parts_list("NONE,LAP", &m) && m == PART_LAP, "the built-in part in a list", "parts");
    check(parts_answer("8\n", 0, &m) && parts_answer("1x\n", 0, &m) && parts_answer("0,1\n", 0, &m),
          "a bad answer is asked again", "parts");
    {
        char w[28];
        unsigned i;
        for (i = 0; i <= (PART_ALL | PART_LAP); i++) {
            parts_text(i, w);
            if (strlen(w) >= sizeof(w) || parts_list(w, &m) || m != i)
                break;
        }
        check(i == (PART_ALL | PART_LAP) + 1, "every choice is written as /PARTS: takes it", "parts");
        parts_text(PART_SER | PART_CAM, w);
        check(!strcmp(w, "SER,CAM"), "the names in Setup's order", "parts");
    }
    check(parts_implied(0, 0, 0, 0) == 0 && parts_implied(0, 1, 0, 0) == PART_SND &&
          parts_implied(0, 0, 1, 0) == PART_SER && parts_implied(0, 0, 0, 1) == PART_XFER,
          "/STD, /COMM and /WAPI take their part", "parts");
    t = text_of(one);
    sample = text_of(one);
    check(parts_present(t) == PART_ALL, "no setting is every part", "parts");
    check(!parts_write(t, sample, PART_SND, &written) && written == 5 && parts_present(t) == PART_SND,
          "the choice is written", "parts");
    written = 0;
    check(!parts_write(t, sample, PART_ALL, &written) && parts_present(t) == PART_ALL,
          "a part taken again", "parts");
    for (i = 1; i < t->n; i++)
        check(t->l[i][0] == ';', "a part that is loaded leaves no line in force", "parts");
    check(parts_current(NULL, "") == PART_ALL, "an installation with no settings file has every part", "parts");
    check(parts_current(NULL, "/NOSER /V /NOTB") == (PART_ALL & ~(PART_SER | PART_TB)),
          "a switch on the driver's line leaves its part out", "parts");
    check(parts_current(t, "/nosnd ; /NOCAM") == (PART_ALL & ~PART_SND),
          "a switch in the comment does not count", "parts");
    /* a new installation (record 0055, section 9) */
    check(parts_new_install(3072, 0) == (PART_SER | PART_BT),
          "a small computer: serial ports and the Bluetooth bridge", "parts");
    check(parts_new_install(PARTS_BIG_KB - 1, 0) == (PART_SER | PART_BT) &&
          parts_new_install(PARTS_BIG_KB, 0) == (PART_SER | PART_SND | PART_CAM | PART_BT),
          "sound and cameras from the memory line on", "parts");
    check(parts_new_install(65535U, 1) == (PART_ALL & ~PART_XFER),
          "every part the computer can use, the programs' own transfers clear", "parts");
    check(parts_new_install(3072, 1) == (PART_SER | PART_TB | PART_BT),
          "Thunderbolt and USB4 where there is one", "parts");
    check(parts_small_pc(3072) && parts_small_pc(5119) && !parts_small_pc(5120),
          "a PC below 6 MB is a small one", "parts");
    check(parts_no_load(5120, PART_SND) && parts_no_load(7167, PART_CAM) &&
          !parts_no_load(7168, PART_SND | PART_CAM) && !parts_no_load(3072, PART_SER | PART_BT),
          "sound or cameras below 8 MB and the driver does not load", "parts");
    t_free(t);
    t_free(sample);
    test_bt_line();
}


/* 1 where t's lines are the lines given; the first difference printed */
static int lines_are(TEXT *t, const char *const *l, const char *name)
{
    int i;
    for (i = 0; l[i] && i < t->n; i++)
        if (strcmp(t->l[i], l[i]))
            break;
    if (!l[i] && i == t->n)
        return 1;
    printf("  %s: line %d: have \"%s\", want \"%s\"\n", name, i + 1, i < t->n ? t->l[i] : "(none)",
           l[i] ? l[i] : "(none)");
    return 0;
}

/* the installer's CONFIG.SYS edits with the CD device, as cfg_install makes them; the
   result of cfg_lastdrive into *ld */
static int cd_install_cfg(TEXT *t, int *ld)
{
    int r = cfg_add(t, "C:\\RDCUSB", NULL), c;
    if (r < 0)
        return r;
    c = cfg_cd(t, "C:\\RDCUSB");
    if (c < 0)
        return c;
    *ld = cfg_lastdrive(t);
    return *ld < 0 ? *ld : r + c;
}

struct cdcfg {
    const char *name;
    const char *const *in, *const *out;
    int ret, ld;                    /* cd_install_cfg's result; cfg_lastdrive's */
};

static const char *const cdc_plain[] = {
    "DEVICE=C:\\DOS\\HIMEM.SYS", "DEVICE=C:\\DOS\\EMM386.EXE NOEMS", "FILES=40",
    "DEVICEHIGH /L:1,9072 =C:\\CDROM\\OAKCDROM.SYS /D:MSCD001", "LASTDRIVE=M", NULL
};
static const char *const cdc_plain_out[] = {
    "DEVICE=C:\\DOS\\HIMEM.SYS", "DEVICE=C:\\DOS\\EMM386.EXE NOEMS", "FILES=40",
    "DEVICEHIGH /L:1,9072 =C:\\CDROM\\OAKCDROM.SYS /D:MSCD001",
    "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS", "DEVICE=C:\\RDCUSB\\RDCUCD.SYS", "LASTDRIVE=M", NULL
};
static const char *const cdc_menu[] = {
    "[menu]", "menuitem=USB, With USB", "menuitem=PLAIN, Plain", "", "[common]", "FILES=30", "",
    "[USB]", "DEVICE=C:\\DOS\\HIMEM.SYS", "DEVICE=C:\\DOS\\EMM386.EXE NOEMS", "DOS=HIGH,UMB", "",
    "[PLAIN]", "DEVICE=C:\\DOS\\HIMEM.SYS", "DEVICEHIGH=C:\\DOS\\RAMDRIVE.SYS 1024 /E", NULL
};
static const char *const cdc_menu_out[] = {
    "LASTDRIVE=Z", "[menu]", "menuitem=USB, With USB", "menuitem=PLAIN, Plain", "", "[common]",
    "FILES=30", "", "[USB]", "DEVICE=C:\\DOS\\HIMEM.SYS", "DEVICE=C:\\DOS\\EMM386.EXE NOEMS",
    "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS", "DEVICE=C:\\RDCUSB\\RDCUCD.SYS", "DOS=HIGH,UMB", "",
    "[PLAIN]", "DEVICE=C:\\DOS\\HIMEM.SYS", "DEVICEHIGH=C:\\DOS\\RAMDRIVE.SYS 1024 /E",
    "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS", "DEVICE=C:\\RDCUSB\\RDCUCD.SYS", NULL
};
/* an earlier installation by hand: RDCUCD.SYS before the driver, with its switch */
static const char *const cdc_old[] = {
    "DEVICE=C:\\DOS\\HIMEM.SYS", "DEVICEHIGH=D:\\X\\RDCUCD.SYS /N:3", "DEVICE=C:\\OLD\\RDCUDOS.SYS /R:4",
    "FILES=40", NULL
};
static const char *const cdc_old_out[] = {
    "DEVICE=C:\\DOS\\HIMEM.SYS", "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS /R:4",
    "DEVICE=C:\\RDCUSB\\RDCUCD.SYS /N:3", "FILES=40", "LASTDRIVE=Z", NULL
};
static const char *const cdc_old_unn[] = {
    "DEVICE=C:\\DOS\\HIMEM.SYS", "FILES=40", NULL
};

static const struct cdcfg cdcfgs[] = {
    { "a LASTDRIVE line kept, a CD driver of another device before the line", cdc_plain, cdc_plain_out, 0, 'M' },
    { "a multi-configuration file: the CD device in each, LASTDRIVE=Z before the first block", cdc_menu, cdc_menu_out, 0, 0 },
    { "an earlier line of the CD device moved after the driver, its switch kept", cdc_old, cdc_old_out, 2, 0 },
};

static void cd_cfg_case(const struct cdcfg *c)
{
    TEXT *orig = text_of(c->in), *t = text_of(c->in), *t2;
    char dir[PMAX];
    int ld, r;

    warnings = 0;
    r = cd_install_cfg(t, &ld);
    check(r == c->ret && ld == c->ld && warnings == 0, "the result", c->name);
    check(lines_are(t, c->out, c->name), "the installed text", c->name);
    check(cfg_check(t) == 0, "every configuration loads the driver once, RDCUCD.SYS after it", c->name);
    t2 = copy(t);
    r = cd_install_cfg(t2, &ld);
    check(t_same(t, t2), "a second run leaves the text as it was", c->name);
    t_free(t2);
    dir[0] = 0;
    cfg_del(t, dir, 'C');
    cfg_lastdrive_del(t, orig);
    check(!strcmp(dir, "C:\\RDCUSB"), "the directory read from the driver's line", c->name);
    if (c->in == cdc_old)
        check(lines_are(t, cdc_old_unn, c->name), "the uninstalled text", c->name);
    else
        check(t_same(t, orig), "the uninstall gives the original back", c->name);
    t_free(t);
    t_free(orig);
}

struct cdaut {
    const char *name;
    const char *const *in, *const *out;
    const char *mscdex;
    int letter, ret, lhave;
    const char *const *unn;         /* the uninstall with the original kept: NULL, the original */
    const char *const *unn0;        /* the uninstall with no original kept: NULL, as unn */
};

static const char *const ca_none[] = {
    "@ECHO OFF", "PROMPT $P$G", "C:\\DOS\\SMARTDRV.EXE", "WIN", NULL
};
static const char *const ca_none_out[] = {
    "@ECHO OFF", "PROMPT $P$G", "C:\\DOS\\MSCDEX.EXE /D:RDCUCD01 /L:F", "C:\\DOS\\SMARTDRV.EXE", "WIN", NULL
};
static const char *const ca_end[] = { "@ECHO OFF", "PATH C:\\DOS", NULL };
static const char *const ca_end_out[] = { "@ECHO OFF", "PATH C:\\DOS", "C:\\DOS\\MSCDEX.EXE /D:RDCUCD01", NULL };
static const char *const ca_lh[] = {
    "@ECHO OFF", "LH /L:0;1,45456 /S C:\\DOS\\MSCDEX.EXE /D:MSCD001 /M:10  ", "C:\\DOS\\SMARTDRV.EXE", NULL
};
static const char *const ca_lh_out[] = {
    "@ECHO OFF", "LH /L:0;1,45456 /S C:\\DOS\\MSCDEX.EXE /D:MSCD001 /M:10 /D:RDCUCD01 /L:H",
    "C:\\DOS\\SMARTDRV.EXE", NULL
};
static const char *const ca_lh_unn[] = {
    "@ECHO OFF", "LH /L:0;1,45456 /S C:\\DOS\\MSCDEX.EXE /D:MSCD001 /M:10", "C:\\DOS\\SMARTDRV.EXE", NULL
};
static const char *const ca_lh_unn0[] = {
    "@ECHO OFF", "LH /L:0;1,45456 /S C:\\DOS\\MSCDEX.EXE /D:MSCD001 /M:10 /L:H", "C:\\DOS\\SMARTDRV.EXE", NULL
};
static const char *const ca_l[] = { "mscdex /d:mscd001 /l:d", NULL };
static const char *const ca_l_out[] = { "mscdex /d:mscd001 /l:d /D:RDCUCD01", NULL };
static const char *const ca_at[] = { "@ECHO OFF", "@MSCDEX /D:MSCD001", "C:\\DOS\\SMARTDRV.EXE", NULL };
static const char *const ca_at_out[] = {
    "@ECHO OFF", "@MSCDEX /D:MSCD001 /D:RDCUCD01 /L:F", "C:\\DOS\\SMARTDRV.EXE", NULL
};
static const char *const ca_at_unn0[] = { "@ECHO OFF", "@MSCDEX /D:MSCD001 /L:F", "C:\\DOS\\SMARTDRV.EXE", NULL };
static const char *const ca_atlh[] = { "@ECHO OFF", "@ LH C:\\DOS\\MSCDEX.EXE /D:MSCD001 /M:10", "WIN", NULL };
static const char *const ca_atlh_out[] = {
    "@ECHO OFF", "@ LH C:\\DOS\\MSCDEX.EXE /D:MSCD001 /M:10 /D:RDCUCD01 /L:F", "WIN", NULL
};
static const char *const ca_atlh_unn0[] = {
    "@ECHO OFF", "@ LH C:\\DOS\\MSCDEX.EXE /D:MSCD001 /M:10 /L:F", "WIN", NULL
};
static const char *const ca_ours[] = { "LOADHIGH C:\\DOS\\MSCDEX.EXE /D:RDCUCD01 /L:G", NULL };
static const char *const ca_shsu[] = { "C:\\FDOS\\BIN\\SHSUCDX.COM /D:MSCD001", NULL };

static const struct cdaut cdauts[] = {
    { "no MSCDEX line: one before SMARTDRV", ca_none, ca_none_out, "C:\\DOS\\MSCDEX.EXE", 'F', 0, 0, NULL, NULL },
    { "no MSCDEX line and no SMARTDRV or WIN: at the end, no letter past Z", ca_end, ca_end_out, "C:\\DOS\\MSCDEX.EXE", 0, 0, 0, NULL, NULL },
    { "an MSCDEX line loaded high with another device", ca_lh, ca_lh_out, NULL, 'H', 0, 0, ca_lh_unn, ca_lh_unn0 },
    { "an MSCDEX line behind @: no second line", ca_at, ca_at_out, NULL, 'F', 0, 0, NULL, ca_at_unn0 },
    { "an MSCDEX line behind @ and LH: no second line", ca_atlh, ca_atlh_out, NULL, 'F', 0, 0, NULL, ca_atlh_unn0 },
    { "an MSCDEX line with its own /L: kept", ca_l, ca_l_out, NULL, 'F', 0, 'D', NULL, NULL },
    { "an MSCDEX line naming the device already", ca_ours, ca_ours, NULL, 'F', 0, 'G', NULL, NULL },
    { "no MSCDEX line and no MSCDEX.EXE: nothing written, SHSUCDX not read", ca_shsu, ca_shsu, NULL, 'F', AUT_NOPROG, 0, NULL, NULL },
};

static void cd_aut_case(const struct cdaut *c)
{
    TEXT *orig = text_of(c->in), *t = text_of(c->in), *t2;
    int lh = -1, r, ours = c->in == ca_ours;

    r = aut_add(t, c->mscdex, c->letter, &lh);
    check(r == c->ret && lh == c->lhave, "the result", c->name);
    check(lines_are(t, c->out, c->name), "the installed text", c->name);
    check(aut_ours(t) == (c->ret == 0) && aut_ours(orig) == ours, "the device named", c->name);
    t2 = copy(t);
    aut_add(t2, c->mscdex, c->letter, &lh);
    check(t_same(t, t2), "a second run leaves the text as it was", c->name);
    t_free(t2);
    if (ours || c->ret) {
        t_free(t);
        t_free(orig);
        return;
    }
    t2 = copy(t);
    check(aut_del(t2, orig) == 1, "one line changed by the uninstall", c->name);
    check(c->unn ? lines_are(t2, c->unn, c->name) : t_same(t2, orig), "the uninstall, the original kept", c->name);
    t_free(t2);
    aut_del(t, NULL);
    check(c->unn0 ? lines_are(t, c->unn0, c->name) : t_same(t, orig), "the uninstall, no original kept", c->name);
    t_free(t);
    t_free(orig);
}

static void cd_cases(void)
{
    static const char *const ld_lines[] = { "lastdrive = m", "LASTDRIVEHIGH=Q", "LASTDRIVE=5", NULL };
    static const int ld_want[] = { 'M', 'Q', '?' };
    static const char *const units[] = { "/R:4 /SPEED:150", "", "/R:0", "/R:99", "/r:3 /R:5", "/RTC /R:7",
        "/R:123", "/R:", "/Q /R:16", NULL };
    static const int units_want[] = { 4, 0, 0, 16, 5, 7, 12, 0, 16 };
    const char *name = "the CD device";
    TEXT *t, *o;
    unsigned i;
    int lh;

    for (i = 0; i < sizeof(cdcfgs) / sizeof(cdcfgs[0]); i++)
        cd_cfg_case(&cdcfgs[i]);
    for (i = 0; i < sizeof(cdauts) / sizeof(cdauts[0]); i++)
        cd_aut_case(&cdauts[i]);

    /* a directory joined to a name: the separator added once, and what does not fit in a path
       buffer refused with the buffer left empty, as a long PATH component is */
    {
        char out[PMAX], dir[PMAX + 40];
        memset(dir, 'A', sizeof(dir));
        dir[PMAX + 39] = 0;
        check(path_join(out, "C:\\DOS", "MSCDEX.EXE") == 1 && !strcmp(out, "C:\\DOS\\MSCDEX.EXE"), "no slash", "a path join");
        check(path_join(out, "C:\\", "MSCDEX.EXE") == 1 && !strcmp(out, "C:\\MSCDEX.EXE"), "a slash", "a path join");
        dir[PMAX - 12] = 0;     /* 116 characters, a separator and a 10-character name: 127 */
        check(path_join(out, dir, "MSCDEX.EXE") == 1 && strlen(out) == PMAX - 1, "fits", "a path join");
        dir[PMAX - 12] = 'A';
        dir[PMAX - 11] = 0;     /* 117 + 1 + 10 = 128 does not fit */
        check(path_join(out, dir, "MSCDEX.EXE") == 0 && out[0] == 0, "one over", "a path join");
        dir[PMAX - 11] = 'A';
        dir[120] = 0;
        check(path_join(out, dir, "MSCDEX.EXE") == 0 && out[0] == 0, "a 120-character component", "a path join");
    }

    /* an existing LASTDRIVE line's letter, each form; LASTDRIVE=Z kept by the uninstaller
       where the original has a LASTDRIVE line of its own */
    for (i = 0; ld_lines[i]; i++) {
        t = t_new();
        add(t, ld_lines[i]);
        check(cfg_lastdrive(t) == ld_want[i] && t->n == 1, ld_lines[i], "a LASTDRIVE line's letter");
        t_free(t);
    }
    t = t_new();
    add(t, "LASTDRIVE=Z");
    o = t_new();
    add(o, "LASTDRIVE=Q");
    check(cfg_lastdrive_del(t, o) == 0 && t->n == 1, "LASTDRIVE=Z kept where the original has its own", name);
    check(cfg_lastdrive_del(t, NULL) == 0 && t->n == 1, "LASTDRIVE=Z kept where no original is kept", name);
    t_free(o);
    o = t_new();
    add(o, "FILES=40");
    check(cfg_lastdrive_del(t, o) == 1 && t->n == 0, "LASTDRIVE=Z taken out where the original has none", name);
    t_free(o);
    t_free(t);

    /* /R:n read as the driver reads it */
    for (i = 0; units[i]; i++)
        check(opt_units(units[i]) == units_want[i], units[i], "the units of /R:n");

    /* no room: each edit refused, the text as it was */
    t = t_new();
    add(t, "DEVICE=C:\\DOS\\HIMEM.SYS");
    add(t, "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS");
    while (t->n < MAXL)
        add(t, "REM");
    o = copy(t);
    check(cfg_cd(t, "C:\\RDCUSB") == CFG_NOROOM && t_same(t, o), "no room for RDCUCD.SYS: refused", name);
    check(cfg_lastdrive(t) == CFG_NOROOM && t_same(t, o), "no room for LASTDRIVE=Z: refused", name);
    check(aut_add(t, "C:\\DOS\\MSCDEX.EXE", 'F', &lh) == CFG_NOROOM && t_same(t, o),
          "no room for MSCDEX's line: refused", name);
    t_free(o);
    t_free(t);
}

/* ---------------------------------------------------------------- RDCUWAPI.COM */

/* RDCUWAPI.COM's line in AUTOEXEC.BAT (design record 0007, section 15; questions 807 to
   810): written after the leading ECHO, REM and empty lines, a line there given the
   installation folder's program, every line that runs it taken out by the uninstaller */
struct wapicase {
    const char *name;
    const char *const *in, *const *out;
    int has;                        /* in runs it */
    int dels;                       /* the lines aut_wapi_del takes out of out */
    const char *const *unn;         /* the uninstalled text: NULL, the original */
};

static const char *const wa_none[] = { "@ECHO OFF", "PROMPT $P$G", "C:\\DOS\\SMARTDRV.EXE", "WIN", NULL };
static const char *const wa_none_out[] = {
    "@ECHO OFF", "C:\\RDCUSB\\RDCUWAPI.COM", "PROMPT $P$G", "C:\\DOS\\SMARTDRV.EXE", "WIN", NULL
};
static const char *const wa_lead[] = { "", "REM the machine's start", "echo off", "  ", "@ rem more", "GOTO %CONFIG%",
    ":USB", "WIN", NULL };
static const char *const wa_lead_out[] = { "", "REM the machine's start", "echo off", "  ", "@ rem more",
    "C:\\RDCUSB\\RDCUWAPI.COM", "GOTO %CONFIG%", ":USB", "WIN", NULL };
static const char *const wa_empty[] = { NULL };
static const char *const wa_empty_out[] = { "C:\\RDCUSB\\RDCUWAPI.COM", NULL };
static const char *const wa_only[] = { "@ECHO OFF", "REM nothing else", NULL };
static const char *const wa_only_out[] = { "@ECHO OFF", "REM nothing else", "C:\\RDCUSB\\RDCUWAPI.COM", NULL };
static const char *const wa_old[] = { "@ECHO OFF", "PATH C:\\DOS", "LH /L:1 C:\\OLD\\RDCUWAPI.COM >NUL", "WIN", NULL };
static const char *const wa_old_out[] = { "@ECHO OFF", "PATH C:\\DOS", "LH /L:1 C:\\RDCUSB\\RDCUWAPI.COM >NUL", "WIN", NULL };
static const char *const wa_old_unn[] = { "@ECHO OFF", "PATH C:\\DOS", "WIN", NULL };
static const char *const wa_same[] = { "@ECHO OFF", "@c:\\rdcusb\\rdcuwapi", "WIN", NULL };
static const char *const wa_same_unn[] = { "@ECHO OFF", "WIN", NULL };
static const char *const wa_full[] = { "C:\\RDCUSB\\RDCUWAPI.COM", "WIN", NULL };
static const char *const wa_bare[] = { "PATH C:\\RDCUSB;C:\\DOS", "rdcuwapi", NULL };
static const char *const wa_bare_out[] = { "PATH C:\\RDCUSB;C:\\DOS", "C:\\RDCUSB\\RDCUWAPI.COM", NULL };
static const char *const wa_bare_unn[] = { "PATH C:\\RDCUSB;C:\\DOS", NULL };
static const char *const wa_rem[] = { "REM C:\\RDCUSB\\RDCUWAPI.COM", "ECHO RDCUWAPI", "WIN", NULL };
static const char *const wa_rem_out[] = {
    "REM C:\\RDCUSB\\RDCUWAPI.COM", "ECHO RDCUWAPI", "C:\\RDCUSB\\RDCUWAPI.COM", "WIN", NULL
};
static const char *const wa_two[] = { "D:\\X\\RDCUWAPI", "PROMPT $P$G", "RDCUWAPI.COM", NULL };
static const char *const wa_two_out[] = { "C:\\RDCUSB\\RDCUWAPI.COM", "PROMPT $P$G", "RDCUWAPI.COM", NULL };
static const char *const wa_two_unn[] = { "PROMPT $P$G", NULL };
static const char *const wa_other[] = { "C:\\RDCUSB\\RDCUWAPIX.COM", "C:\\TOOLS\\WAPI.COM", NULL };
static const char *const wa_other_out[] = {
    "C:\\RDCUSB\\RDCUWAPI.COM", "C:\\RDCUSB\\RDCUWAPIX.COM", "C:\\TOOLS\\WAPI.COM", NULL
};

static const char *const wa_redir[] = { "C:\\OLD\\RDCUWAPI.COM>NUL", NULL };
static const char *const wa_redir_out[] = { "C:\\RDCUSB\\RDCUWAPI.COM>NUL", NULL };
static const char *const wa_redir2[] = { "@ECHO OFF", "RDCUWAPI>NUL", "WIN", NULL };
static const char *const wa_redir2_out[] = { "@ECHO OFF", "C:\\RDCUSB\\RDCUWAPI.COM>NUL", "WIN", NULL };
static const char *const wa_redir3[] = { "c:\\rdcusb\\rdcuwapi|more", NULL };

static const struct wapicase wapis[] = {
    { "a redirection after the program's word kept", wa_redir, wa_redir_out, 1, 1, wa_empty },
    { "a redirection after the name alone: found, kept", wa_redir2, wa_redir2_out, 1, 1, wa_same_unn },
    { "this folder's file with a pipe after it: kept", wa_redir3, wa_redir3, 1, 1, wa_empty },
    { "a plain AUTOEXEC.BAT: after @ECHO OFF, before WIN", wa_none, wa_none_out, 0, 1, NULL },
    { "empty, REM and ECHO lines passed, before GOTO", wa_lead, wa_lead_out, 0, 1, NULL },
    { "an empty AUTOEXEC.BAT", wa_empty, wa_empty_out, 0, 1, NULL },
    { "only ECHO and REM lines: at the end", wa_only, wa_only_out, 0, 1, NULL },
    { "a line of another folder: its program made this folder's, LH and the rest kept", wa_old, wa_old_out, 1, 1, wa_old_unn },
    { "a line naming this folder's file without its extension: kept", wa_same, wa_same, 1, 1, wa_same_unn },
    { "a line naming this folder's file: kept", wa_full, wa_full, 1, 1, wa_full + 1 },
    { "a line by the program's name alone: given the folder's", wa_bare, wa_bare_out, 1, 1, wa_bare_unn },
    { "REM and ECHO lines naming it are not lines that run it", wa_rem, wa_rem_out, 0, 1, NULL },
    { "two lines: the first given the folder's, both taken out", wa_two, wa_two_out, 1, 2, wa_two_unn },
    { "other programs' lines are not its", wa_other, wa_other_out, 0, 1, NULL },
};

static void wapi_case(const struct wapicase *c)
{
    TEXT *orig = text_of(c->in), *t = text_of(c->in), *t2;
    int r;

    check(aut_wapi_has(orig) == c->has, "a line that runs it found, and only such a line", c->name);
    r = aut_wapi(t, "C:\\RDCUSB");
    check(r == 0, "the result", c->name);
    check(lines_are(t, c->out, c->name), "the installed text", c->name);
    check(aut_wapi_has(t) == 1, "the installed text runs it", c->name);
    t2 = copy(t);
    aut_wapi(t2, "C:\\RDCUSB");
    check(t_same(t, t2), "a second run leaves the text as it was", c->name);
    t_free(t2);
    check(aut_wapi_del(t) == c->dels, "the lines the uninstall takes out", c->name);
    check(c->unn ? lines_are(t, c->unn, c->name) : t_same(t, orig), "the uninstalled text", c->name);
    check(aut_wapi_has(t) == 0 && aut_wapi_del(t) == 0, "no line left, a second uninstall changes nothing", c->name);
    t_free(t);
    t_free(orig);
}

static void wapi_cases(void)
{
    static const char *const both_out[] = {
        "@ECHO OFF", "C:\\RDCUSB\\RDCUWAPI.COM", "PROMPT $P$G", "C:\\DOS\\MSCDEX.EXE /D:RDCUCD01 /L:F",
        "C:\\DOS\\SMARTDRV.EXE", "WIN", NULL
    };
    const char *name = "RDCUWAPI.COM";
    char dir[PMAX + 8], line[LMAX + 8];
    TEXT *t, *o;
    unsigned i;
    int lh;

    for (i = 0; i < sizeof(wapis) / sizeof(wapis[0]); i++)
        wapi_case(&wapis[i]);

    /* with MSCDEX's line, as aut_install makes them: both written, both undone */
    t = text_of(wa_none);
    o = copy(t);
    check(aut_add(t, "C:\\DOS\\MSCDEX.EXE", 'F', &lh) == 0 && aut_wapi(t, "C:\\RDCUSB") == 0, "both written", name);
    check(lines_are(t, both_out, name), "MSCDEX's line and RDCUWAPI.COM's", name);
    check(aut_ours(t) && aut_wapi_has(t), "each found", name);
    check(aut_del(t, o) == 1 && aut_wapi_del(t) == 1 && t_same(t, o), "both undone: the original", name);
    t_free(o);
    t_free(t);

    /* the folder elsewhere: its own program written; the folder's root */
    t = text_of(wa_none);
    check(aut_wapi(t, "D:\\USB\\RDC") == 0 && t->n == 5 && !strcmp(t->l[1], "D:\\USB\\RDC\\RDCUWAPI.COM"),
          "another folder's program", name);
    check(aut_wapi(t, "C:\\") == 0 && t->n == 5 && !strcmp(t->l[1], "C:\\RDCUWAPI.COM"),
          "moved to the root's: its line given that program", name);
    t_free(t);

    /* no room: each refused, the text as it was */
    t = text_of(wa_none);
    while (t->n < MAXL)
        add(t, "REM");
    o = copy(t);
    check(aut_wapi(t, "C:\\RDCUSB") == CFG_NOROOM && t_same(t, o), "no room for its line: refused", name);
    t_free(o);
    t_free(t);
    memset(dir, 'A', sizeof(dir));
    dir[0] = 'C';
    dir[1] = ':';
    dir[2] = '\\';
    dir[PMAX - 13] = 0;                 /* 115 characters, a separator and 12: 128 */
    t = text_of(wa_none);
    o = copy(t);
    check(aut_wapi(t, dir) == CFG_NOROOM && t_same(t, o), "a folder whose program's path does not fit: refused", name);
    dir[PMAX - 13] = 'A';
    dir[PMAX - 14] = 0;                 /* 114 + 1 + 12 = 127 fits */
    check(aut_wapi(t, dir) == 0 && t->n == o->n + 1 && strlen(t->l[1]) == PMAX - 1, "one less: written", name);
    t_free(o);
    t_free(t);
    memset(line, ' ', sizeof(line));
    memcpy(line, "RDCUWAPI", 8);
    line[LMAX - 10] = 'X';
    line[LMAX - 9] = 0;                 /* the program's word given 14 more characters: past LMAX */
    t = t_new();
    add(t, line);
    o = copy(t);
    check(aut_wapi(t, "C:\\RDCUSB") == CFG_NOROOM && t_same(t, o), "a line too long for the folder's program: refused", name);
    t_free(o);
    t_free(t);
}

/* a CONFIG.SYS made by the test, cfg_add's result and whether the text stayed */
static int gen_cfg(TEXT *t, int want, const char *what)
{
    TEXT *o = copy(t);
    int r = cfg_add(t, "C:\\RDCUSB", NULL);
    check(r == want && (want >= 0 || t_same(t, o)), what, "CONFIG.SYS made by the test");
    t_free(o);
    return r;
}

static void cfg_limit_cases(void)
{
    static char ln[200];
    TEXT *t;
    int i;

    /* 17 menu items, the seventeenth loading EMM386.EXE: refused, nothing written */
    t = t_new();
    add(t, "[menu]");
    for (i = 1; i <= 17; i++) {
        sprintf(ln, "menuitem=C%d", i);
        add(t, ln);
    }
    for (i = 1; i <= 17; i++) {
        sprintf(ln, "[C%d]", i);
        add(t, ln);
        add(t, "DEVICE=C:\\DOS\\HIMEM.SYS");
        if (i == 17)
            add(t, "DEVICE=C:\\DOS\\EMM386.EXE");
    }
    gen_cfg(t, CFG_LIMIT, "17 menu items: refused");
    t_free(t);

    /* more commands than are read: a block of 3,000 lines included twice */
    t = t_new();
    add(t, "[menu]");
    add(t, "menuitem=A");
    add(t, "[BASE]");
    add(t, "DEVICE=C:\\DOS\\HIMEM.SYS");
    for (i = 0; i < 3000; i++)
        add(t, "REM");
    add(t, "[A]");
    add(t, "INCLUDE=BASE");
    add(t, "INCLUDE=BASE");
    gen_cfg(t, CFG_LIMIT, "6,000 commands in one configuration: refused");
    t_free(t);

    /* INCLUDE= in a cycle, and a block that includes itself */
    t = t_new();
    add(t, "[menu]");
    add(t, "menuitem=A");
    add(t, "[A]");
    add(t, "DEVICE=C:\\DOS\\HIMEM.SYS");
    add(t, "INCLUDE=B");
    add(t, "[B]");
    add(t, "INCLUDE=A");
    gen_cfg(t, CFG_LIMIT, "INCLUDE= in a cycle: refused");
    t_free(t);
    t = t_new();
    add(t, "[menu]");
    add(t, "menuitem=A");
    add(t, "[A]");
    add(t, "DEVICE=C:\\DOS\\HIMEM.SYS");
    add(t, "INCLUDE=A");
    gen_cfg(t, CFG_LIMIT, "a block that includes itself: refused");
    t_free(t);

    /* a block name of 70 characters is read; one of 71 refused */
    for (i = 70; i <= 71; i++) {
        char name[80];
        memset(name, 'N', i);
        name[i] = 0;
        t = t_new();
        add(t, "[menu]");
        sprintf(ln, "menuitem=%s", name);
        add(t, ln);
        sprintf(ln, "[%s]", name);
        add(t, ln);
        add(t, "DEVICE=C:\\DOS\\HIMEM.SYS");
        gen_cfg(t, i == 70 ? 0 : CFG_LIMIT, i == 70 ? "a block name of 70 characters: the line written" :
                "a block name of 71 characters: refused");
        if (i == 70)
            check(t->n == 5 && dev_line(t->l[4], SYSFILE, NULL, NULL), "the line in that block",
                  "CONFIG.SYS made by the test");
        t_free(t);
    }

    /* A memory manager that needs XMS does not supply it. */
    t = t_new();
    add(t, "DEVICE=C:\\DOS\\EMM386.EXE");
    add(t, "FILES=30");
    gen_cfg(t, CFG_NOXMS, "EMM386.EXE with no XMS driver: nothing written");
    t_free(t);
}

static void name_cases(void)
{
    static const char *const bad[] = { ".", ".DRV", "CON.DRV", "CON", "lpt1.x", "clock$", "Com4.drv", NULL };
    char ln[64];
    TEXT *t;
    int i;
    for (i = 0; bad[i]; i++) {
        t = t_new();
        add(t, "[boot]");
        add(t, "mouse.drv=rdcumous.drv");
        add(t, "[RdcUsb]");
        sprintf(ln, "RdcUsbOldMouse=%s", bad[i]);
        add(t, ln);
        warnings = 0;
        check(sys_remove(t, NULL) == 0 && warnings == 1 && !strcmp(mouse_old, DEFMOUSE), bad[i],
              "a saved name that names no driver's file refused");
        t_free(t);
    }
    t = t_new();
    add(t, "[boot]");
    add(t, "mouse.drv=rdcumous.drv");
    add(t, "[RdcUsb]");
    add(t, "RdcUsbOldMouse=a.drv");
    warnings = 0;
    check(sys_remove(t, NULL) == 0 && warnings == 0 && !strcmp(mouse_old, "a.drv"), "a.drv",
          "a saved file name put back");
    t_free(t);
}

static void finding_cases(void)
{
    static char big[300];
    char p[260];
    const char *name = "the review's findings";
    TEXT *t;
    int i;

    /* finding 5: CR alone ends a line; a read error refuses the file */
    wfile("insttcr.cfg", "DEVICE=C:\\DOS\\HIMEM.SYS\rSHELL=C:\\COMMAND.COM\r");
    wpath(p, "insttcr.cfg");
    t = t_new();
    check(t_load(t, p) == 0 && t->n == 2, "CR alone ends a line", name);
    check(cfg_add(t, "C:\\RDCUSB", NULL) == 0 && t->n == 3 && dev_line(t->l[1], SYSFILE, NULL, NULL),
          "the driver after HIMEM.SYS in a file of CR line ends", name);
    t_free(t);
    ed_fault = fault_fn;
    read_fail = 1;
    t = t_new();
    check(t_load(t, p) == -1, "a read error is an error, not the end of the file", name);
    t_free(t);
    read_fail = 0;
    ed_fault = NULL;
    remove(p);

    /* finding 6: a SYSTEM.INI with no room: the edit refused */
    t = t_new();
    add(t, "[boot]");
    add(t, "mouse.drv=mouse.drv");
    while (t->n < MAXL - 1)
        add(t, "x=1");
    check(sys_install(t, NULL) == -1, "no room for [RdcUsb]: the edit refused", name);
    t_free(t);

    /* the sound drivers' keys of [RdcUsb]: the same, with the mouse driver's already
       written (design record 0035, section 7) */
    t = t_new();
    add(t, "[boot]");
    add(t, "mouse.drv=" MOUSEDRV);
    add(t, "[boot.description]");
    add(t, "mouse.drv=" MOUSEDESC);
    while (t->n < MAXL - 1)
        add(t, "x=1");
    check(sys_install(t, "w") == -1, "no room for the sound drivers' keys: the edit refused", name);
    t_free(t);

    /* an IOS.INI with no room for the driver's line, and one with no room for [SafeList]:
       each edit refused */
    t = t_new();
    add(t, "[SafeList]");
    while (t->n < MAXL)
        add(t, "x.sys");
    check(ios_install(t, NULL) == -1 && !ios_has(t), "no room in IOS.INI: the edit refused", name);
    t_free(t);
    t = t_new();
    while (t->n < MAXL - 1)
        add(t, "x=1");
    check(ios_install(t, NULL) == -1, "no room for [SafeList]: the edit refused", name);
    t_free(t);

    /* finding 3: a saved mouse driver of 200 characters */
    t = t_new();
    add(t, "[boot]");
    add(t, "mouse.drv=rdcumous.drv");
    add(t, "[RdcUsb]");
    strcpy(big, "RdcUsbOldMouse=");
    for (i = 0; i < 200; i++)
        strcat(big, "x");
    add(t, big);
    warnings = 0;
    check(sys_remove(t, NULL) == 0 && warnings == 1 && !strcmp(mouse_old, DEFMOUSE) &&
          !strcmp(t->l[1], "mouse.drv=" DEFMOUSE),
          "a saved name that is no file name: Windows' own put back", name);
    t_free(t);

    /* a numbered alias such as wave1 that still names RDCUSND.DRV keeps its file: the
       uninstaller leaves snd_restored 0 (design record 0035, section 7) */
    t = t_new();
    add(t, "[boot]");
    add(t, "mouse.drv=" MOUSEDRV);
    add(t, "[drivers]");
    add(t, "wave=" SNDDRV);
    add(t, "midi=" SNDDRV);
    add(t, "aux=" SNDDRV);
    add(t, "wave1=" SNDDRV);
    warnings = 0;
    check(sys_remove(t, NULL) == 0 && warnings == 0 && !snd_restored,
          "a numbered alias that names the driver keeps its file", name);
    t_free(t);

    /* a driver named by its path, in any section, or without its extension, keeps its
       file too: each of the three drivers */
    {
        static const struct { const char *line; int which; } pq[] = {
            { "wave1=C:\\WINDOWS\\SYSTEM\\RDCUSND.DRV", 0 },
            { "midi2=c:/windows/system/rdcusnd.drv", 0 },
            { "wave3=RDCUSND", 0 },
            { "sound.drv=C:\\WINDOWS\\SYSTEM\\RDCUBEEP.DRV", 1 },
            { "mouse.drv=C:\\WINDOWS\\SYSTEM\\rdcumous.drv", 2 },
            { "wave4=\"rdcusnd.drv\"", 0 },
            { "midi5=\"C:\\WINDOWS\\SYSTEM\\RDCUSND.DRV\"", 0 },
            { "aux6='c:\\windows\\system\\rdcusnd'", 0 },
            { "wave7 = rdcusnd.drv ; a comment", 0 },
            { "sound.drv=\"rdcubeep.drv\"", 1 },
            { "sound.drv='C:\\WINDOWS\\SYSTEM\\RDCUBEEP'", 1 },
            { "mouse.drv=\"rdcumous.drv\"", 2 },
            { "mouse.drv='rdcumous'", 2 },
        };
        unsigned k;
        for (k = 0; k < sizeof(pq) / sizeof(pq[0]); k++) {
            t = t_new();
            add(t, "[boot]");
            add(t, "mouse.drv=mouse.drv");
            if (pq[k].which)
                add(t, pq[k].line);
            add(t, "[drivers]");
            add(t, "wave=oldwave.drv");
            if (!pq[k].which)
                add(t, pq[k].line);
            warnings = 0;
            check(sys_remove(t, NULL) == 0 &&
                  (pq[k].which == 0 ? !snd_restored : pq[k].which == 1 ? !beep_restored : !mouse_restored),
                  pq[k].line, name);
            t_free(t);
        }
        /* a name that only begins like the driver's names another file */
        t = t_new();
        add(t, "[drivers]");
        add(t, "wave1=C:\\WINDOWS\\SYSTEM\\RDCUSNDX.DRV");
        check(sys_remove(t, NULL) == 0 && snd_restored, "another file's name: the driver's file may go", name);
        t_free(t);
        t = t_new();
        add(t, "[drivers]");
        add(t, "wave1=\"C:\\RDCUSB\\RDCUSND.VOL\"");
        add(t, "midi1=XRDCUSND.DRV");
        check(sys_remove(t, NULL) == 0 && snd_restored, "another extension, a longer name: the driver's file may go", name);
        t_free(t);
        /* a driver named in the installation folder by one Windows' SYSTEM.INI is kept by
           the uninstaller everywhere, whatever another Windows' SYSTEM.INI says, until
           un_reset */
        un_reset();
        t = t_new();
        add(t, "[drivers]");
        add(t, "wave1=C:\\RDCUSB\\RDCUSND.DRV");
        check(sys_remove(t, NULL) == 0 && drv_named("RDCUSND.DRV") && drv_named("rdcusnd.drv") &&
              !drv_named("RDCUBEEP.DRV") && !drv_named("RDCUMOUS.DRV") && !drv_named("RDCUDOS.SYS"),
              "a driver named in the installation folder: kept", name);
        t_free(t);
        t = t_new();
        add(t, "[boot]");
        add(t, "sound.drv=C:\\RDCUSB\\RDCUBEEP.DRV");
        add(t, "mouse.drv=C:\\RDCUSB\\RDCUMOUS.DRV");
        check(sys_remove(t, NULL) == 0 && drv_named("RDCUSND.DRV") && drv_named("RDCUBEEP.DRV") &&
              drv_named("RDCUMOUS.DRV"), "a second Windows: what the first named still kept, its own too", name);
        t_free(t);
        un_reset();
        check(!drv_named("RDCUSND.DRV") && !drv_named("RDCUBEEP.DRV") && !drv_named("RDCUMOUS.DRV"),
              "a new run: none named", name);
        /* every package file a line the uninstaller leaves still names is kept: WIN.INI's
           run= and load=, AUTOEXEC.BAT's lines, comments included, as un_file sees them */
        {
            static const char *const pk[] = { "RDCUMIX.EXE", "RDCUATST.EXE", "RDCUCAM.EXE", "RDCUSND.VOL",
                                              "RDCUWHL.EXE", NULL };
            char wp[260];
            un_reset();
            un_watch(pk);
            un_plan = 1;
            t = t_new();
            add(t, "[windows]");
            add(t, "run=C:\\RDCUSB\\RDCUMIX.EXE");
            add(t, "load=clock.exe");
            wpath(wp, "UWIN.INI");
            un_file(jn, t, wp, 0);
            t_free(t);
            t = t_new();
            add(t, "@ECHO OFF");
            add(t, "C:\\RDCUSB\\RDCUATST.EXE MIX");
            add(t, "REM RDCUWHL.EXE was here");
            wpath(wp, "UAUTO.BAT");
            un_file(jn, t, wp, 0);
            t_free(t);
            un_plan = 0;
            check(un_ref("RDCUMIX.EXE") && drv_named("RDCUMIX.EXE") && un_ref("rdcuatst.exe") && un_ref("RDCUWHL.EXE") &&
                  !un_ref("RDCUCAM.EXE") && !un_ref("RDCUSND.VOL") && !un_ref("RDCUDOS.SYS"),
                  "programs a surviving line names kept, the others not", name);
            check(!drv_named("RDCUCORE.BIN"), "no core image kept without the driver", name);
            {
                static const char *const drv[] = { "RDCUDOS.SYS", NULL };
                un_reset();
                un_watch(drv);
                t = t_new();
                add(t, "9?DEVICE=C:\\RDCUSB\\RDCUDOS.SYS");
                wpath(wp, "UCFG.SYS");
                un_file(jn, t, wp, 0);
                t_free(t);
                un_plan = 0;
                check(drv_named("RDCUCORE.BIN"), "the core image of a driver still named is kept", name);
            }
            un_reset();
            check(!un_ref("RDCUMIX.EXE"), "a new run: none named", name);
            un_watch(NULL);
        }
    }

    /* the sound drivers set up with no mouse files (snd_install alone): the [drivers]
       keys written, mouse.drv left as it was, and the uninstall undoes it */
    t = t_new();
    add(t, "[boot]");
    add(t, "mouse.drv=mouse.drv");
    add(t, "[drivers]");
    add(t, "wave=oldwave.drv");
    warnings = 0;
    check(snd_install(t, "w") == 0 && warnings == 0 &&
          t_names(t, "mouse.drv=mouse.drv") && !t_names(t, "mouse.drv=" MOUSEDRV) &&
          t_names(t, "wave=" SNDDRV) && t_names(t, "midi=" SNDDRV) && t_names(t, "aux=" SNDDRV),
          "the sound drivers set up with no mouse driver", name);
    check(sys_remove(t, NULL) == 0 && snd_restored && beep_restored &&
          t_names(t, "mouse.drv=mouse.drv") && !t_names(t, SNDDRV) &&
          t_names(t, "wave=oldwave.drv"),
          "the uninstall undoes the sound-only setup", name);
    t_free(t);
}

/* the answers a file of the bytes gives, one character each, up to the end */
static int answers(const char *bytes, int n, const char *want)
{
    char p[260], got[40];
    FILE *f;
    int k = 0, r;
    sprintf(p, "%s/ANSWER.TMP", wd);
    f = fopen(p, "wb");
    if (!f)
        return 0;
    fwrite(bytes, 1, n, f);
    fclose(f);
    f = fopen(p, "r");
    if (!f)
        return 0;
    do {
        r = ans_line(f);
        got[k++] = r == ANS_YES ? 'y' : r == ANS_NO ? 'n' : r == ANS_END ? '.' : 'o';
    } while (r != ANS_END && k < 38);
    got[k] = 0;
    fclose(f);
    remove(p);
    if (strcmp(got, want))
        printf("  answers: have \"%s\", want \"%s\"\n", got, want);
    return !strcmp(got, want);
}

/* the uninstaller's folder and its question (design record 0009, sections 5.1 and 5.2) */
static void uni_cases(void)
{
    static const struct { const char *dir, *own, *def; int there, named; const char *want, *what; } u[] = {
        { "C:\\MY", "A:\\PKG", "C:\\RDCUSB", 1, 0, "C:\\MY", "the folder CONFIG.SYS names" },
        { "A:\\PKG", "A:\\PKG", "C:\\RDCUSB", 1, 0, "A:\\PKG", "the folder CONFIG.SYS names, the program's own" },
        { "C:\\MY", "A:\\PKG", "C:\\RDCUSB", 0, 1, "C:\\MY", "the folder CONFIG.SYS names, no other there" },
        { "", "A:\\PKG", "C:\\RDCUSB", 1, 0, "C:\\RDCUSB", "no line: the installer's folder" },
        { "", "A:\\PKG", "C:\\RDCUSB", 0, 0, "", "no line, no driver in the installer's folder: none" },
        { "", "C:\\RDCUSB", "C:\\RDCUSB", 1, 0, "", "no line, started from the installer's folder: none" },
        { "", "c:\\rdcusb", "C:\\RDCUSB", 1, 0, "", "the same in lower case" },
        { "", "A:\\PKG", "C:\\RDCUSB", 1, 1, "", "a line the edit does not read names the driver: none" },
    };
    static const struct { const char *path, *want; } b[] = {
        { "C:\\RDCUSB\\RDCUDOS.SYS", "C:\\RDCUSB\\RDCUDOS.SYS" },
        { "\\RDCUSB\\RDCUDOS.SYS", "C:\\RDCUSB\\RDCUDOS.SYS" },
        { "/RDCUSB/RDCUDOS.SYS", "C:\\RDCUSB/RDCUDOS.SYS" },
        { "\\\\SERVER\\SHARE\\RDCUDOS.SYS", "" },
        { "//SERVER/SHARE/RDCUDOS.SYS", "" },
        { "\\/SERVER\\RDCUDOS.SYS", "" },
        { "C:\\\\SERVER\\RDCUDOS.SYS", "" },
        { "1:\\X\\RDCUDOS.SYS", "" },
        { "RDCUSB\\RDCUDOS.SYS", "C:\\RDCUSB\\RDCUDOS.SYS" },
        { "RDCUDOS.SYS", "C:\\RDCUDOS.SYS" },
        { "d:RDCUDOS.SYS", "D:\\RDCUDOS.SYS" },
        { "", "C:\\" },
    };
    static const struct { const char *line; int want; const char *what; } n[] = {
        { "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS", 1, "the driver's line" },
        { "1?DEVICE=C:\\RDCUSB\\rdcudos.sys /Q", 1, "FreeDOS's menu form, lower case" },
        { "REM DEVICE=C:\\RDCUSB\\RDCUDOS.SYS", 1, "a remark" },
        { "DEVICE=C:\\RDCUSB\\RDCUCD.SYS", 0, "another driver's line" },
        { "DEVICE=C:\\X\\RDCUDOS.SY", 0, "a name cut short at the end" },
        { "", 0, "an empty line" },
    };
    static const struct { const char *line; int want; const char *what; } f[] = {
        { "DEVICE=C:\\OLD\\RDCUDOS.SYS /Q", 1, "the file a driver line names" },
        { "1?DEVICE=C:\\OLD\\RDCUDOS.SYS", 1, "the file a numbered line names" },
        { "12?DEVICE C:\\OLD\\RDCUDOS.SYS", 1, "the file a numbered line with no = names" },
        { "!DEVICEHIGH C:\\OLD\\RDCUDOS.SYS /Q", 1, "the file a marked line with no = names" },
        { "1?DEVICE C:\\OLD\\RDCUCD.SYS", 0, "a numbered line of another driver" },
    };
    static const struct { const char *dir, *full; int want; const char *what; } l[] = {
        { "C:\\MY", "C:\\MY", 1, "TRUENAME on the same drive" },
        { "c:\\my", "C:\\MY", 1, "the same in lower case" },
        { "D:\\MY", "C:\\SRC\\MY", 0, "a substituted drive" },
        { "C:\\J\\MY", "D:\\MY", 0, "a joined drive" },
        { "D:\\MY", "\\\\SERVER\\SHARE\\MY", 0, "a network's drive" },
        { "D:\\MY", "D:MY", 0, "a name that is not whole" },
        { "\\\\SERVER\\MY", "\\\\SERVER\\MY", 0, "a network's path" },
        { "D:\\MY", "", 0, "no name" },
    };
    const char *name = "the uninstaller";
    char dir[PMAX], big[PMAX + 8];
    TEXT *t;
    unsigned i;

    for (i = 0; i < sizeof(u) / sizeof(u[0]); i++) {
        strcpy(dir, u[i].dir);
        uni_dir(dir, u[i].own, u[i].def, u[i].there, u[i].named);
        check(!strcmp(dir, u[i].want), u[i].what, name);
    }
    for (i = 0; i < sizeof(b) / sizeof(b[0]); i++) {
        boot_path(dir, b[i].path, 'C');
        check(!strcmp(dir, b[i].want), b[i].path[0] ? b[i].path : "an empty path", name);
    }
    memset(big, 'x', sizeof(big));
    big[PMAX - 4] = 0;
    boot_path(dir, big, 'C');
    check(strlen(dir) == PMAX - 1, "the longest path that fits", name);
    big[PMAX - 4] = 'x';
    big[PMAX - 3] = 0;
    boot_path(dir, big, 'C');
    check(!dir[0], "a path one longer: none", name);
    for (i = 0; i < sizeof(n) / sizeof(n[0]); i++) {
        t = t_new();
        add(t, "FILES=30");
        add(t, n[i].line);
        check(t_names(t, SYSFILE) == n[i].want, n[i].what, name);
        t_free(t);
    }
    for (i = 0; i < sizeof(f) / sizeof(f[0]); i++) {
        int got;

        dir[0] = 0;
        got = driver_line(f[i].line, SYSFILE, dir);
        check(got == f[i].want && (!got || !strcmp(dir, "C:\\OLD\\RDCUDOS.SYS")), f[i].what, name);
    }
    for (i = 0; i < 2; i++) {
        t = t_new();
        add(t, i ? "FILES=30" : n[0].line);
        add(t, "BUFFERS=20");
        add(t, i ? n[0].line : "FILES=30");
        check(t_names(t, SYSFILE) == 1, i ? "on the last of three lines" : "on the first of three lines", name);
        t_free(t);
    }
    t = t_new();
    add(t, "DEVICE=\\USB\\RDCUDOS.SYS");
    dir[0] = 0;
    check(cfg_del(t, dir, 'D') == 1 && !strcmp(dir, "D:\\USB"), "a line with no drive: the boot drive's folder", name);
    t_free(t);
    t = t_new();
    add(t, "DEVICE=\\\\SERVER\\SHARE\\RDCUDOS.SYS /Q");
    add(t, "DEVICE=C:\\MY\\RDCUDOS.SYS");
    dir[0] = 0;
    check(cfg_del(t, dir, 'C') == 2 && !dir[0] && cfg_nodir && !strcmp(cfg_far, "\\\\SERVER\\SHARE"),
          "a network's path on the first line: no folder, no other line's either", name);
    uni_dir(dir, "A:\\PKG", "C:\\RDCUSB", 1, cfg_nodir);
    check(!dir[0], "and not the installer's own", name);
    t_free(t);
    t = t_new();
    add(t, "DEVICE=C:\\MY\\RDCUDOS.SYS");
    add(t, "DEVICE=\\\\SERVER\\SHARE\\RDCUDOS.SYS");
    dir[0] = 0;
    check(cfg_del(t, dir, 'C') == 2 && !strcmp(dir, "C:\\MY") && !cfg_nodir, "a network's path on a later line", name);
    t_free(t);
    for (i = 0; i < sizeof(l) / sizeof(l[0]); i++)
        check(dir_local(l[i].dir, l[i].full) == l[i].want, l[i].what, name);
    t = t_new();
    add(t, "DEVICE=RDCUDOS.SYS");
    dir[0] = 0;
    check(cfg_del(t, dir, 'C') == 1 && !strcmp(dir, "C:\\"), "a line with no folder: the root", name);
    t_free(t);
    check(answers("", 0, "."), "no input is the end", name);
    check(answers("\n\r\n", 3, "oo."), "an empty line is no answer", name);
    check(answers("Y\r\n", 3, "y."), "Y", name);
    check(answers("y", 1, "y."), "y with no line end", name);
    check(answers("  yes \t\r\n no\r\nN\nNo\n", 19, "ynnn."), "YES, NO and N, with blanks", name);
    check(answers("yikes\nyy\nnope\nyes please\n", 25, "oooo."), "words that only begin so", name);
    check(answers("Y          \n", 12, "y."), "Y and more blanks than the buffer", name);
    check(answers("yes    please\n", 14, "o."), "a word past the buffer is no answer", name);
    check(answers("not this long line but y\ny\n", 27, "oy."), "a long line read whole, its tail no answer", name);
    check(answers("Y\0n\n", 4, "o."), "a NUL is no part of an answer", name);
    check(answers("         y\n", 11, "y."), "blanks before", name);
    check(answers("aaaaaaa", 7, "o."), "seven characters with no line end: no answer, then the end", name);
}

/* ---- the uninstaller's files, all replaced or none (design record 0009, section 5.3): the
   same calls the program makes, over onf files of four kinds: 0 put back from its kept
   original, 1 edited and the kept original left, 2 edited and a kept original made, 3 as it
   is. Every step is stopped at (a power loss), or failed, in turn */
static int onf, steps, step_at, step_fail;
static char oj[260];

static char olong[PMAX];         /* "" or "/" and a folder's long name: the files in it */

static void opath(char *out, int k, const char *ext)
{
    sprintf(out, "%s%s/W%02d.%s", wd, olong, k, ext);
}

/* the staged (.$$$) or rollback (.RD$) name of the k-th file (kind "SYS", its live name, or
   "RDU", its kept original), as f_stage derives it from the file's own name */
static void odv(char *out, int k, const char *kind, const char *ext)
{
    char p[260];
    opath(p, k, kind);
    f_stage(out, p, ext);
}

/* the aside name f_keep gives a leftover staged name of the k-th file (kind "SYS" or "RDU"):
   the staged name's extension replaced, as f_aside does */
static void oaside(char *out, int k, const char *kind, const char *ext)
{
    char q[260];
    odv(q, k, kind, "$$$");
    f_aside(out, q, ext);
}

static const char *oread(const char *p)
{
    static char b[128];
    size_t n = 0;
    FILE *f = fopen(p, "rb");
    if (!f)
        return "(none)";
    n = fread(b, 1, sizeof(b) - 1, f);
    fclose(f);
    b[n] = 0;
    return b;
}

static void owant(int k, int now, char *live, char *bak)
{
    int kind = k & 3;
    char old[64];
    sprintf(old, kind == 3 ? "KEEP%d\r\n" : "KEEP%d\r\nDROP\r\n", k);
    sprintf(live, kind == 0 ? "KEEP%d" : "KEEP%d\r\n", k);
    if (!now || kind == 3)
        strcpy(live, old);
    sprintf(bak, kind == 0 && !now ? "KEEP%d" : "(none)", k);
    if (kind == 1)
        strcpy(bak, "OTHER\r\n");
    if (kind == 2 && now)
        strcpy(bak, old);
}

static void ofresh(void)
{
    static const char *const ext[] = { "SYS", "RDU", "U$0", "U$1", NULL };
    static const char *const dv[] = { "$$$", "RD$", NULL };
    static const char *const ax[] = { "U$0", "U$1", NULL };
    char p[260], live[64], bak[64];
    int k, i;
    for (k = 0; k < onf; k++) {
        for (i = 0; ext[i]; i++) {
            opath(p, k, ext[i]);
            remove(p);
        }
        for (i = 0; dv[i]; i++) {
            odv(p, k, "SYS", dv[i]);
            remove(p);
            odv(p, k, "RDU", dv[i]);
            remove(p);
        }
        for (i = 0; ax[i]; i++) {
            oaside(p, k, "SYS", ax[i]);
            remove(p);
            oaside(p, k, "RDU", ax[i]);
            remove(p);
        }
        owant(k, 0, live, bak);
        opath(p, k, "SYS");
        wfile_path(p, live);
        if (strcmp(bak, "(none)")) {
            opath(p, k, "RDU");
            wfile_path(p, bak);
        }
    }
    for (i = 0; i < 6; i++) {
        static const char *const n[] = { "LOG", "$$$", "STG", "ST$", "U$0", "U$1" };
        sprintf(p, "%s/OTX.%s", wd, n[i]);
        remove(p);
    }
}

static int ook(const char *p)
{
    const char *b = p + strlen(wd) + strlen(olong) + 1;
    return !strncmp(p, wd, strlen(wd)) && b[0] == 'W' && strlen(b) == 7 &&
           (!strcmp(b + 3, ".SYS") || !strcmp(b + 3, ".RDU"));
}

static int ocopy(const char *src, const char *dst)
{
    FILE *i, *o = f_create(dst);   /* first: a power loss here leaves no file open */
    int c;
    if (!o)
        return -1;
    i = fopen(src, "rb");
    if (!i) {
        fclose(o);
        remove(dst);
        return -1;
    }
    while ((c = getc(i)) != EOF)
        putc(c, o);
    fclose(i);
    fclose(o);
    return 0;
}

static int orecover(void)
{
    return tx_recover(oj, ook, NULL) || un_recover(oj, ook) ? -1 : 0;
}

static int oedit(void)
{
    TEXT *t;
    char p[260];
    int k, i, r = 0, ch;
    for (k = onf - 1; k >= 0 && !r; k--) {
        t = t_new();
        opath(p, k, "SYS");
        r = t_load(t, p);
        ch = 0;
        for (i = 0; !r && i < t->n; i++)
            if (!strcmp(t->l[i], "DROP")) {
                t->n = i;
                ch = 1;
            }
        if (!r)
            r = un_file(oj, t, p, ch);
        t_free(t);
    }
    return r;
}

/* one run of the uninstaller: 0 done, 1 failed and nothing changed, 2 failed with something
   for the next run, 3 refused for a staged or rollback name that is not its own */
static int orun(void)
{
    static const char *const ext[] = { "$$$", "RD$", NULL };
    char p[260];
    int k, i;
    un_reset();
    ed_copy = ocopy;
    if (orecover())
        return 2;
    for (k = 0; k < onf; k++)
        for (i = 0; ext[i]; i++) {
            odv(p, k, "SYS", ext[i]);
            if (f_there(p))
                return 3;
            odv(p, k, "RDU", ext[i]);
            if (f_there(p))
                return 3;
        }
    un_plan = 1;
    if (oedit())
        return 1;
    un_plan = 0;
    if (un_begin(oj) || oedit() || un_swap(oj))
        return un_undo(oj) ? 2 : 1;
    return 0;
}

/* every file as it was (now 0) or as it is to be (1), and nothing else left; aside: files
   put aside may be there. The kept original a stopped run made of kind 2 may stay */
static int ostate(int now, int made)
{
    static const char *const ext[] = { "$$$", "RD$", NULL };
    static const char *const jx[] = { "LOG", "$$$", "STG", "ST$", NULL };
    char p[260], live[64], bak[64];
    int k, i, ok = 1;
    for (k = 0; k < onf; k++) {
        owant(k, now, live, bak);
        opath(p, k, "SYS");
        if (strcmp(oread(p), live))
            ok = 0;
        opath(p, k, "RDU");
        if (strcmp(oread(p), bak)) {
            owant(k, 1, live, bak);
            if (!made || (k & 3) != 2 || strcmp(oread(p), bak))
                ok = 0;
        }
        for (i = 0; ext[i]; i++) {
            odv(p, k, "SYS", ext[i]);
            if (f_there(p))
                ok = 0;
            odv(p, k, "RDU", ext[i]);
            if (f_there(p))
                ok = 0;
        }
        oaside(p, k, "SYS", "U$0");
        if (f_there(p))
            ok = 0;
        oaside(p, k, "RDU", "U$0");
        if (f_there(p))
            ok = 0;
    }
    for (i = 0; jx[i]; i++) {
        sprintf(p, "%s/OTX.%s", wd, jx[i]);
        if (f_there(p))
            ok = 0;
    }
    return ok;
}

/* after a recovery alone: every file there, as it was or as it is to be, none beside it */
static int osettled(void)
{
    char p[260], a[64], b[64], bak[64];
    int k;
    for (k = 0; k < onf; k++) {
        owant(k, 0, a, bak);
        owant(k, 1, b, bak);
        opath(p, k, "SYS");
        if (strcmp(oread(p), a) && strcmp(oread(p), b))
            return 0;
        odv(p, k, "SYS", "$$$");
        if (f_there(p))
            return 0;
        odv(p, k, "SYS", "RD$");
        if (f_there(p))
            return 0;
        odv(p, k, "RDU", "$$$");
        if (f_there(p))
            return 0;
        odv(p, k, "RDU", "RD$");
        if (f_there(p))
            return 0;
    }
    return 1;
}

static int early;           /* a journal or note written under its own name */

static int ofault(int op)
{
    if (op == ED_WRITE) {
        char lg[260], a[260], b[260];
        f_aside(lg, oj, "LOG");
        f_aside(a, oj, "$$$");
        f_aside(b, oj, "ST$");
        if (f_there(lg) || (!f_there(a) && !f_there(b)))
            early++;
        return 0;
    }
    if (op != ED_RENAME && op != ED_REMOVE && op != ED_CREATE && op != ED_STEP)
        return 0;
    steps++;
    if (steps == step_at)
        longjmp(crash, 1);
    return steps == step_fail;
}

/* fn run with a power loss at its at-th step: 1 where it was reached, *r fn's own result
   where it was not */
static int ocut(int (*fn)(void), int at, int *r)
{
    steps = 0;
    step_at = at;
    step_fail = 0;
    if (setjmp(crash)) {
        step_at = 0;
        return 1;
    }
    *r = fn();
    step_at = 0;
    return 0;
}

static void orch_cases(void)
{
    static const char *const notes[] = { "R", "RDCUST 1 personal notes", "RDCUTX 1 ", "RDCUST 1 0000ABCD\n", "", "END\t0\t00000000\n", "my notes\n", NULL };
    static const char *const part[] = { "", "KEEP", "SOMEONE'S\r\n", NULL };
    char what[192], p[260], q[260], b[4096];
    static char b2[4096], jt[TXMAX * (PMAX + 48) + 64];
    static const char nl[] = { 10, 0 };
    const char *name = "all or none";
    int s, s2, r, bad = 0, bad2 = 0, k, i, n, full;
    FILE *f;

    sprintf(oj, "%s/OTX.LOG", wd);
    quiet(1);
    ed_fault = ofault;
    step_at = step_fail = 0;
    /* TXMAX files (53), all but those of kind 3 changed, as many as one journal may hold
       and more than 34 */
    onf = TXMAX;
    ofresh();
    sprintf(what, "%d files, %d of them changed", onf, onf - onf / 4);
    check(orun() == 0 && ostate(1, 0), what, name);
    check(orun() == 0, "a run after it", name);
    ofresh();
    for (k = 0; k < onf; k++) {
        opath(p, k, "SYS");
        wfile_path(p, "X\r\nDROP\r\n");
    }
    un_reset();
    un_plan = 1;
    sprintf(what, "%d files changed", onf);
    check(oedit() == 0 && un_changes == TXMAX, what, name);
    onf = TXMAX + 1;
    opath(p, TXMAX, "SYS");
    wfile_path(p, "X\r\nDROP\r\n");
    un_reset();
    un_plan = 1;
    check(oedit() != 0, "one more than TXMAX: refused before anything is written", name);
    remove(p);
    onf = TXMAX;
    ofresh();
    for (s = 1; ; s++) {
        ofresh();
        if (!ocut(orun, s, &r))
            break;
        r = orecover();
        if (r || !osettled() || orun() || !ostate(1, 1))
            bad++;
    }
    full = s - 1;
    sprintf(what, "%d files: a power loss at each of %d steps, recovered and run again (%d bad)", TXMAX, full, bad);
    check(!bad && full > 200, what, name);
    /* the same with every file's path as long as the installer takes, PMAX - 1 characters,
       so that the journal and the note are the longest they can be: TXMAX records */
    k = PMAX - 1 - (int)strlen(wd) - (int)strlen("/W00.SYS") - 1;
    if (k > 0) {
        olong[0] = '/';
        memset(olong + 1, 'L', k);
        olong[k + 1] = 0;
        sprintf(p, "%s%s", wd, olong);
        MKDIR(p);
        onf = TXMAX;
        bad = 0;
        for (s = 1; ; s++) {
            ofresh();
            if (!ocut(orun, s, &r))
                break;
            r = orecover();
            if (r || !osettled() || orun() || !ostate(1, 1))
                bad++;
        }
        opath(q, 0, "SYS");
        sprintf(what, "%d files of %d-character paths: a power loss at each of %d steps, recovered and run again (%d bad)",
                TXMAX, (int)strlen(q), s - 1, bad);
        check(!bad && s > 200 && strlen(q) == PMAX - 1, what, name);
        /* the uninstaller's journal above holds the files it changes, not all TXMAX: a
           journal of TXMAX records of such paths, written here, each file already in its
           place, is read whole and settled */
        ofresh();
        jt[0] = 0;
        strcpy(jt, "RDCUTX 1 0000ABCD\n");
        for (k = 0; k < TXMAX; k++) {
            char live[64], bak[64];
            unsigned long fc;
            owant(k, 0, live, bak);
            fc = tcrc(0xFFFFFFFFUL, live) ^ 0xFFFFFFFFUL;
            opath(q, k, "SYS");
            sprintf(jt + strlen(jt), "F\t%s\t%d\t%08lX\t%d\t%08lX\n", q, (int)strlen(live), fc,
                    (int)strlen(live), fc);
        }
        sprintf(jt + strlen(jt), "END\t%d\t%08lX\n", TXMAX, tcrc(0xFFFFFFFFUL, jt) ^ 0xFFFFFFFFUL);
        f = fopen(oj, "wb");
        fputs(jt, f);
        fclose(f);
        sprintf(what, "a journal of %d records of %d-character paths, %d bytes: read whole and settled",
                TXMAX, PMAX - 1, (int)strlen(jt));
        check(strlen(jt) > 6144 && tx_recover(oj, ook, NULL) == 0 && !f_there(oj) && ostate(0, 0), what, name);
        for (k = 0; k < onf; k++)
            for (i = 0; i < 2; i++) {
                opath(q, k, i ? "RDU" : "SYS");
                remove(q);
            }
        rmdir(p);
        olong[0] = 0;
    } else {
        check(0, "a test folder short enough for paths of PMAX - 1 characters", name);
    }
    /* four files: a power loss at each step, and in the next run at each of its steps */
    onf = TXMAX;
    ofresh();
    for (k = 0; k < onf; k++)
        for (i = 0; i < 2; i++) {
            opath(p, k, i ? "RDU" : "SYS");
            remove(p);
        }
    onf = 4;
    bad = 0;
    n = 0;
    for (s = 1; ; s++) {
        ofresh();
        if (!ocut(orun, s, &r))
            break;
        for (s2 = 1; ; s2++) {
            ofresh();
            ocut(orun, s, &r);
            if (!ocut(orun, s2, &r))
                break;
            n++;
            if (orecover() || !osettled() || orun() || !ostate(1, 1))
                bad++;
        }
        if (r || !ostate(1, 1))
            bad2++;
    }
    sprintf(what, "four files: two power losses, %d pairs (%d bad, %d)", n, bad, bad2);
    check(!bad && !bad2 && n > 500, what, name);
    /* each step failing: nothing changed and said so, or the next run settles it */
    bad = bad2 = 0;
    for (s = 1; ; s++) {
        ofresh();
        steps = 0;
        step_fail = s;
        r = orun();
        step_fail = 0;
        if (steps < s)
            break;
        if (r == 1 && !ostate(0, 0))
            bad++;
        if (r == 3 || orun() || !ostate(1, 1)) {
            printf("  step %d failing: result %d\n", s, r);
            bad2++;
        }
    }
    sprintf(what, "each of %d steps failing (%d bad, %d)", s - 1, bad, bad2);
    check(!bad && !bad2 && s > 20, what, name);
    onf = TXMAX;
    bad = bad2 = 0;
    for (s = 1; s < 1000; s += 3) {
        ofresh();
        steps = 0;
        step_fail = s;
        r = orun();
        step_fail = 0;
        if (steps < s)
            break;
        if (r == 1 && !ostate(0, 0))
            bad++;
        if (r == 3 || orun() || !ostate(1, 1))
            bad2++;
    }
    ofresh();
    for (k = 4; k < onf; k++)
        for (i = 0; i < 2; i++) {
            opath(p, k, i ? "RDU" : "SYS");
            remove(p);
        }
    onf = 4;
    sprintf(what, "%d files, every third of %d steps failing (%d bad, %d)", TXMAX, s, bad, bad2);
    check(!bad && !bad2 && s > 200, what, name);
    check(!early, "the note and the journal are written under another name", name);
    /* a file not as it was read for the list: nothing changed */
    ofresh();
    un_reset();
    un_plan = 1;
    oedit();
    un_plan = 0;
    opath(p, 1, "RDU");
    wfile_path(p, "KEEP1");
    check(un_begin(oj) == 0 && oedit() != 0 && un_undo(oj) == 0, "a kept original changed since the list", name);
    wfile_path(p, "OTHER\r\n");
    check(ostate(0, 0), "every file as it was", name);
    /* what a staged file holds where the run was stopped: nothing, a part, another's */
    for (i = 0; part[i]; i++) {
        ofresh();
        un_reset();
        un_plan = 1;
        oedit();
        un_plan = 0;
        check(un_begin(oj) == 0, "the note", name);
        odv(p, 1, "SYS", "$$$");
        wfile_path(p, part[i]);
        check(orun() == 0, "a run after it", name);
        oaside(q, 1, "SYS", "U$0");
        check(!strcmp(oread(q), *part[i] ? part[i] : "(none)"),
              *part[i] ? "a staged file not whole put aside, nothing of it lost" : "an empty staged file deleted", name);
        remove(q);
        check(ostate(1, 0), "every file in its place", name);
    }
    /* a kept original's staged name there before the staging, for a file whose kept original
       is there already: the run undone deletes only the staged names it made */
    ofresh();
    un_reset();
    un_plan = 1;
    oedit();
    un_plan = 0;
    check(un_begin(oj) == 0, "the note", name);
    odv(p, 1, "RDU", "$$$");
    wfile_path(p, "SOMEONE'S");
    check(oedit() == 0 && un_undo(oj) == 0 && !strcmp(oread(p), "SOMEONE'S"),
          "a kept original's staged name not the run's: left as it was when the run is undone", name);
    remove(p);
    check(ostate(0, 0), "every file as it was", name);
    /* a note of this version settled in its own names alone: the earlier scheme's staged
       name of the same file (W01.$$$), there before the run and empty, is not its own and
       is left, though an empty staged copy of its own would be deleted */
    ofresh();
    un_reset();
    un_plan = 1;
    oedit();
    un_plan = 0;
    check(un_begin(oj) == 0, "the note", name);
    opath(p, 1, "$$$");
    wfile_path(p, "");
    check(orun() == 0 && f_there(p) && !strcmp(oread(p), ""),
          "a note of this version: the earlier scheme's staged name left as it was", name);
    remove(p);
    check(ostate(1, 0), "every file in its place", name);
    /* a staged file with neither note nor journal is not its own */
    ofresh();
    odv(p, 1, "SYS", "$$$");
    wfile_path(p, "SOMEONE'S");
    check(orun() == 3 && !strcmp(oread(p), "SOMEONE'S"), "a staged name with no note: refused, left", name);
    remove(p);
    check(ostate(0, 0), "every file as it was", name);
    /* the journal's and the note's other names, cut at every byte; the note damaged */
    ofresh();
    un_reset();
    un_plan = 1;
    oedit();
    un_plan = 0;
    un_begin(oj);
    sprintf(p, "%s/OTX.STG", wd);
    f = fopen(p, "rb");
    n = f ? fread(b, 1, sizeof(b), f) : 0;
    if (f)
        fclose(f);
    remove(p);
    check(n > 60, "the note's length", name);
    bad = bad2 = 0;
    for (k = 0; k < n; k++) {
        ofresh();
        for (i = 0; i < 2; i++) {
            sprintf(q, "%s/OTX.%s", wd, i ? "$$$" : "ST$");
            f = fopen(q, "wb");
            fwrite(b, 1, k, f);
            fclose(f);
        }
        if (orun() || !ostate(1, 0))
            bad++;
        for (i = 0; i < 2; i++) {       /* both put aside, every byte of them */
            sprintf(q, "%s/OTX.U$%d", wd, i);
            f = fopen(q, "rb");
            full = f ? (int)fread(b2, 1, sizeof(b2), f) : -1;
            if (f)
                fclose(f);
            if (full != k || memcmp(b, b2, k))
                bad++;
        }
        /* the note itself cut short, or one byte of it changed: kept, nothing done */
        ofresh();
        f = fopen(p, "wb");
        fwrite(b, 1, k, f);
        fclose(f);
        if (orun() != 2 || !f_there(p))
            bad2++;
        f = fopen(p, "wb");
        fwrite(b, 1, n, f);
        fseek(f, k, SEEK_SET);
        putc(b[k] ^ 1, f);
        fclose(f);
        if (orun() != 2 || !f_there(p))
            bad2++;
        remove(p);
    }
    sprintf(what, "the names they are written by, cut at each byte (%d bad)", bad);
    check(!bad, what, name);
    sprintf(what, "the note cut or damaged at each of %d bytes: kept, nothing done (%d bad)", n, bad2);
    check(!bad2, what, name);
    check(ostate(0, 0), "every file as it was", name);
    /* a whole one is its own: deleted; by one byte it is not */
    for (i = 0; i < 2; i++)
        for (k = -1; k < n; k++) {
            ofresh();
            sprintf(q, "%s/OTX.%s", wd, i ? "$$$" : "ST$");
            f = fopen(q, "wb");
            fwrite(b, 1, n, f);
            if (k >= 0) {
                fseek(f, k, SEEK_SET);
                putc(b[k] ^ 1, f);
            }
            fclose(f);
            r = orun();
            sprintf(q, "%s/OTX.U$0", wd);
            if (r || !ostate(1, 0) || f_there(q) != (k >= 0))
                bad++;
        }
    for (i = 0; notes[i]; i++) {
        ofresh();
        sprintf(q, "%s/OTX.%s", wd, i & 1 ? "ST$" : "$$$");
        wfile_path(q, notes[i]);
        sprintf(q, "%s/OTX.U$0", wd);
        if (orun() || !ostate(1, 0) || strcmp(oread(q), notes[i]))
            bad++;
    }
    /* whole by its trailer, but with another header */
    ofresh();
    sprintf(q, "%s/OTX.ST$", wd);
    f = fopen(q, "wb");
    fprintf(f, "NOTES1 1 0000ABCD%cEND\t0\t%08lX%c", 10, tcrc(tcrc(0xFFFFFFFFUL, "NOTES1 1 0000ABCD"), nl) ^ 0xFFFFFFFFUL, 10);
    fclose(f);
    sprintf(q, "%s/OTX.U$0", wd);
    if (orun() || !ostate(1, 0) || !f_there(q))
        bad++;
    sprintf(what, "under those names only a whole one is deleted (%d bad)", bad);
    check(!bad, what, name);
    /* nothing to stage: no note; one of no files, left by an earlier run, is no bar */
    onf = 4;
    for (i = 0; i < 2; i++) {
        ofresh();
        for (k = 0; k < onf; k++) {
            opath(q, k, "SYS");
            wfile_path(q, "KEEP\r\n");
            opath(q, k, "RDU");
            remove(q);
        }
        if (i) {
            char h[40];
            strcpy(h, "RDCUST 1 0000ABCD\n");
            sprintf(b2, "%sEND\t0\t%08lX\n", h, tcrc(0xFFFFFFFFUL, h) ^ 0xFFFFFFFFUL);
            wfile_path(p, b2);
            check(orecover() == 0 && !f_there(p), "a note of no files: settled", name);
        }
        bad = 0;
        for (s = 1; ocut(orun, s, &r); s++)
            if (orun())
                bad++;
        check(!bad && !r && !f_there(p), "nothing to stage: a power loss at each step, the next run done", name);
        un_reset();
        check(un_begin(oj) == 0 && !f_there(p), "and no note is written", name);
    }
    wfile_path(p, "END\t0\t00000000\n");
    check(orecover() == -1 && f_there(p), "a note of a trailer alone: kept", name);
    remove(p);
    ofresh();
    sprintf(q, "%s/OTX.ST$", wd);
    wfile_path(q, "my notes");
    check(orun() == 0, "a file of another's under the note's name", name);
    remove(q);
    sprintf(q, "%s/OTX.U$0", wd);
    check(!strcmp(oread(q), "my notes"), "put aside, nothing of it lost", name);
    remove(q);
    /* a note that names another file */
    ofresh();
    onf = 4;
    un_reset();
    un_plan = 1;
    oedit();
    un_plan = 0;
    un_begin(oj);
    check(un_recover(oj, test_ok) == -1 && f_there(p), "a note naming what the rule refuses: kept", name);
    check(un_recover(oj, ook) == 0 && !f_there(p) && ostate(0, 0), "the same note by its own rule", name);
    ofresh();
    for (k = 0; k < onf; k++)
        for (i = 0; i < 2; i++) {
            opath(q, k, i ? "RDU" : "SYS");
            remove(q);
        }
    ed_fault = NULL;
    quiet(0);
}


/* ---------------------------------------------------------------- the program group
   (design record 0009, section 4.11): WIN.INI's request and run= line, their removal,
   PROGMAN.INI's [Groups] line and [Settings] Order, and a group file's name */

static const char gspec[] = "Read Me|NOTEPAD.EXE C:\\RDCUSB\\RDCUSB.TXT;"
                            "Uninstall|C:\\RDCUSB\\RDCUGRP.EXE /U C:\\RDCUSB\\RDCUUNI.EXE\0"
                            "C:\\RDCUSB\\RDCUGRP.EXE";
#define GITEMS "RdcUsbGroupItems=Read Me|NOTEPAD.EXE C:\\RDCUSB\\RDCUSB.TXT;" \
               "Uninstall|C:\\RDCUSB\\RDCUGRP.EXE /U C:\\RDCUSB\\RDCUUNI.EXE"

static const char *const gw_empty[] = { "[windows]", "load=", "run=", "Beep=yes", NULL };
static const char *const gw_empty_out[] = {
    "[windows]", "load=", "run=C:\\RDCUSB\\RDCUGRP.EXE", "Beep=yes", "[RdcUsbGroup]", GITEMS, NULL };
static const char *const gw_other[] = {
    "[windows]", "run=C:\\APPS\\CLOCK.EXE c:\\old\\rdcugrp.exe,CALC", "", "[Ports]", "COM1:=9600,n,8,1", NULL };
static const char *const gw_other_out[] = {
    "[windows]", "run=C:\\APPS\\CLOCK.EXE CALC C:\\RDCUSB\\RDCUGRP.EXE", "", "[Ports]", "COM1:=9600,n,8,1",
    "[RdcUsbGroup]", GITEMS, NULL };
static const char *const gw_other_unn[] = {
    "[windows]", "run=C:\\APPS\\CLOCK.EXE CALC", "", "[Ports]", "COM1:=9600,n,8,1", NULL };
static const char *const gw_none[] = { "[windows]", "Beep=yes", NULL };
static const char *const gw_none_out[] = {
    "[windows]", "Beep=yes", "run=C:\\RDCUSB\\RDCUGRP.EXE", "[RdcUsbGroup]", GITEMS, NULL };
static const char *const gw_none_unn[] = { "[windows]", "Beep=yes", "run=", NULL };
/* RDCUGRP has run: the request gone, run= as RDCUGRP left it */
static const char *const gw_ran[] = { "[windows]", "load=", "run=", "Beep=yes", "", "[RdcUsbGroup]", NULL };

static const char *const pm_in[] = {
    "[Settings]", "Window=60 28 565 388 1", "Order= 1 15 5 2 3", "", "[Groups]",
    "Group1=C:\\WINDOWS\\MAIN.GRP", "Group5=C:\\WINDOWS\\RDCUSB.GRP", "Group15=C:\\WINDOWS\\GAMES.GRP", NULL };
static const char *const pm_out[] = {
    "[Settings]", "Window=60 28 565 388 1", "Order= 1 15 2 3", "", "[Groups]",
    "Group1=C:\\WINDOWS\\MAIN.GRP", "Group15=C:\\WINDOWS\\GAMES.GRP", NULL };
static const char *const pm_noord[] = { "[Groups]", "Group2=RDCUSB.GRP", NULL };
static const char *const pm_noord_out[] = { "[Groups]", NULL };

/* a group file's first bytes: "PMCC", the name's offset at 22, the name */
static unsigned grp_bytes(unsigned char *b, unsigned at, const char *name, int nul)
{
    unsigned n = strlen(name);
    memset(b, 0, at + n + 1);
    memcpy(b, "PMCC", 4);
    b[22] = (unsigned char)at;
    b[23] = (unsigned char)(at >> 8);
    memcpy(b + at, name, n);
    return at + n + (nul ? 1 : 0);
}

static void win_empty_cases(void)
{
    static const char *const plain[] = { "[windows]", "Beep=yes", NULL };
    static const char *const empty[] = { "[windows]", "Beep=yes", "run=", NULL };
    static const char *const edited[] = { "[windows]", "Beep=yes", "run=CLOCK.EXE", NULL };
    static const char *const no_windows[] = { "[Ports]", "COM1:=9600,n,8,1", NULL };
    static const char *const duplicates[] = {
        "[windows]", "Beep=yes", "load=C:\\RDCUSB\\RDCUWHL.EXE", " LOAD = ", "run=", "run=CLOCK.EXE", " RUN = ", NULL };
    static const char *const kept_and_blank[] = {
        "[Ports]", "COM1:=9600,n,8,1", "", "[windows]", "load=C:\\RDCUSB\\RDCUWHL.EXE", "", " ", NULL };
    static const char *const user_load[] = {
        "[windows]", "Beep=yes", "load=", "run=C:\\RDCUSB\\RDCUGRP.EXE", NULL };
    static const char *const user_load_out[] = { "[windows]", "Beep=yes", "load=", NULL };
    static const char *const kept_and_comment[] = {
        "[Ports]", "COM1:=9600,n,8,1", "", "[windows]", "run=", "; user comment", NULL };
    static const char *const comment[] = {
        "[Ports]", "COM1:=9600,n,8,1", "", "[windows]", "; user comment", NULL };
    static const char *const empty_windows[] = { "[windows]", "", NULL };
    char path[260], bak[260];
    TEXT *orig, *t;
    FILE *fp;
    int i;
    struct {
        const char *const *before, *const *after;
        int group_ran;
        const char *what;
    } cases[] = {
        { plain, plain, 0, "no load or run keys before setup" },
        { plain, plain, 1, "the group helper left an empty run key" },
        { empty, empty, 0, "an original empty run key is kept" },
        { plain, edited, 2, "a program added after setup is kept" },
        { no_windows, no_windows, 0, "the installer made the windows section" }
    };

    wpath(path, "WIN.INI");
    wpath(bak, "WIN.RDU");
    for (i = 0; i < (int)(sizeof(cases) / sizeof(cases[0])); i++) {
        orig = text_of(cases[i].before);
        fp = fopen(bak, "wb");
        check(fp != NULL, "open the saved WIN.INI", cases[i].what);
        if (!fp) {
            t_free(orig);
            continue;
        }
        check(t_write(orig, fp) == 0, "write the saved WIN.INI", cases[i].what);
        check(fclose(fp) == 0, "close the saved WIN.INI", cases[i].what);
        t = text_of(cases[i].before);
        check(win_install(t, "C:\\RDCUSB\\RDCUWHL.EXE") == 0, "the helper's settings written", cases[i].what);
        if (!cases[i].group_ran)
            check(grp_install(t, gspec) == 0, "the group request written", cases[i].what);
        else {
            /* The fixture's [windows] section ends before the helper's section. */
            TEXT *live = text_of(cases[i].group_ran == 1 ? empty : edited);
            t_free(t);
            t = live;
            check(win_install(t, "C:\\RDCUSB\\RDCUWHL.EXE") == 0, "the helper's settings still present", cases[i].what);
        }
        check(ini_unedit(t, path, win_remove, NULL) == 0, "the removal edit made", cases[i].what);
        check(lines_are(t, cases[i].after, cases[i].what), "the original keys and user edits kept", cases[i].what);
        t_free(t);
        t_free(orig);
    }

    wremove("WIN.RDU");
    t = text_of(empty);
    check(ini_unedit(t, path, win_remove, NULL) == 0 && lines_are(t, empty, "missing WIN.RDU"),
          "the empty key is kept without a saved original", "missing WIN.RDU");
    t_free(t);

    t = text_of(empty_windows);
    check(ini_unedit(t, path, win_remove, NULL) == 0 && lines_are(t, empty_windows, "missing WIN.RDU"),
          "the blank windows section is kept without a saved original", "missing WIN.RDU");
    t_free(t);

    wfile("WIN.RDU", "[windows]\r\n");
    ed_fault = fault_fn;
    read_fail = 1;
    t = text_of(empty);
    check(ini_unedit(t, path, win_remove, NULL) == 0 && lines_are(t, empty, "unreadable WIN.RDU"),
          "the empty key is kept when the saved original was only read in part", "unreadable WIN.RDU");
    t_free(t);
    read_fail = 0;
    ed_fault = NULL;

    wfile("WIN.RDU", "[windows]\r\nBeep=yes\r\n");
    t = text_of(duplicates);
    check(ini_unedit(t, path, win_remove, NULL) == 0 && lines_are(t, edited, "duplicate keys"),
          "every empty load or run is removed and the user entry is kept", "duplicate keys");
    t_free(t);
    t = text_of(user_load);
    check(ini_unedit(t, path, win_remove, NULL) == 0 && lines_are(t, user_load_out, "a load= the user added"),
          "the original keys and user edits kept", "a load= the user added");
    t_free(t);

    wfile("WIN.RDU", "[Ports]\r\nCOM1:=9600,n,8,1\r\n");
    t = text_of(kept_and_blank);
    check(ini_unedit(t, path, win_remove, NULL) == 0 && lines_are(t, no_windows, "blank section"),
          "a setup section with only blank lines left is removed", "blank section");
    t_free(t);

    t = text_of(kept_and_comment);
    check(ini_unedit(t, path, win_remove, NULL) == 0 && lines_are(t, comment, "section with a comment"),
          "a user comment keeps the section", "section with a comment");
    t_free(t);
    wremove("WIN.RDU");
}

static char pm_one[2][PMAX];

/* DOS's answer for a path with a \.\ in it */
static int grp_dos_path(const char *path, char *out)
{
    const char *dot = strstr(path, "\\.\\");

    strcpy(out, path);
    if (dot)
        strcpy(out + (dot - path), dot + 2);
    return 0;
}

static void grp_cases(void)
{
    static unsigned char b[600];
    const char *name = "the program group";
    TEXT *t, *t2;
    unsigned long s;
    unsigned n;
    int i;
    struct { const char *const *in, *const *out, *const *unn; const char *what; } wc[] = {
        { gw_empty, gw_empty_out, NULL, "WIN.INI with an empty run=" },
        { gw_other, gw_other_out, gw_other_unn, "run= naming other programs and an earlier RDCUGRP" },
        { gw_none, gw_none_out, gw_none_unn, "WIN.INI with no run=" },
    };

    for (i = 0; i < (int)(sizeof(wc) / sizeof(wc[0])); i++) {
        t = text_of(wc[i].in);
        warnings = 0;
        check(grp_install(t, gspec) == 0 && warnings == 0, "the request written", wc[i].what);
        check(lines_are(t, wc[i].out, wc[i].what), "the request and RDCUGRP in run=", wc[i].what);
        t2 = copy(t);
        s = t_sum(t2);
        grp_install(t2, gspec);
        check(t_sum(t2) == s && t_same(t, t2), "a second run leaves the text as it was", wc[i].what);
        t_free(t2);
        check(win_remove(t, NULL) == 0, "the uninstall's edit made", wc[i].what);
        check(lines_are(t, wc[i].unn ? wc[i].unn : wc[i].in, wc[i].what), "the uninstall's text", wc[i].what);
        t_free(t);
    }
    /* a request left after failed starts of RDCUGRP: written again, its count is gone */
    t = text_of(gw_empty);
    check(grp_install(t, gspec) == 0, "the request written", name);
    add(t, GRPSTARTS "=2");             /* the request's section is the last */
    check(grp_install(t, gspec) == 0 && ini_find(t, GRPSEC, GRPSTARTS, NULL) < 0,
          "a new request starts its count again", name);
    check(lines_are(t, gw_empty_out, name), "the request with no count", name);
    t_free(t);
    /* RDCUGRP has run: its empty section is taken out, nothing else */
    t = text_of(gw_ran);
    check(win_remove(t, NULL) == 0 && lines_are(t, gw_empty, name), "after RDCUGRP ran: the empty section out", name);
    t_free(t);
    t = text_of(gw_empty);
    check(win_remove(t, NULL) == 0 && lines_are(t, gw_empty, name), "nothing installed: nothing changed", name);
    t_free(t);
    /* a WIN.INI with no room: the edit fails, for the whole edit to be abandoned */
    t = t_new();
    add(t, "[windows]");
    add(t, "run=");
    while (t->n < MAXL - 1)
        add(t, "; a comment");
    check(grp_install(t, gspec) != 0, "a WIN.INI of 3,999 lines: no room, the edit fails", name);
    t_free(t);
    /* run= too long for the program's buffer: a warning, run= left alone */
    t = t_new();
    add(t, "[windows]");
    {
        static char longrun[VMAX + 8];
        memset(longrun, 'A', sizeof(longrun) - 1);
        memcpy(longrun, "run=", 4);
        longrun[sizeof(longrun) - 1] = 0;
        add(t, longrun);
    }
    warnings = 0;
    check(grp_install(t, gspec) == 0 && warnings == 1, "a run= too long: a warning", name);
    t_free(t);

    /* an entry of run= of 200 characters: kept whole by the installation and the uninstall */
    {
        static char tok[201], ln[VMAX];
        int k;
        memcpy(tok, "C:\\", 3);
        memset(tok + 3, 'D', 196 - 3);
        strcpy(tok + 196, ".EXE");
        t = t_new();
        add(t, "[windows]");
        sprintf(ln, "run=%s", tok);
        add(t, ln);
        warnings = 0;
        check(grp_install(t, gspec) == 0 && warnings == 0, "run= with an entry of 200 characters: the request written", name);
        sprintf(ln, "run=%s C:\\RDCUSB\\RDCUGRP.EXE", tok);
        for (k = 0; k < t->n && strncmp(t->l[k], "run=", 4); k++)
            ;
        check(k < t->n && !strcmp(t->l[k], ln), "the entry of 200 characters kept whole beside RDCUGRP", name);
        check(win_remove(t, NULL) == 0, "the uninstall's edit made", name);
        sprintf(ln, "run=%s", tok);
        for (k = 0; k < t->n && strncmp(t->l[k], "run=", 4); k++)
            ;
        check(k < t->n && !strcmp(t->l[k], ln), "the uninstall: the entry of 200 characters whole", name);
        t_free(t);
    }

    /* an item's command: what [AddItem()] and the request can carry */
    check(grp_cmd_ok("NOTEPAD.EXE C:\\RDCUSB\\RDCUSB.TXT"), "a command of the group: taken", name);
    check(!grp_cmd_ok("NOTEPAD.EXE C:\\USB;DOS\\RDCUSB.TXT"), "a folder with ; : refused (the request's item mark)", name);
    check(!grp_cmd_ok("C:\\A|B\\RDCUGRP.EXE"), "a | : refused (the request's field mark)", name);
    check(!grp_cmd_ok("C:\\A,B\\RDCUGRP.EXE") && !grp_cmd_ok("C:\\A(B)\\X.EXE") && !grp_cmd_ok("C:\\A[B]\\X.EXE"),
          ", ( ) [ ]: refused (AddItem's marks)", name);
    {
        static char c[130];
        memset(c, 'A', 127);
        c[127] = 0;
        check(grp_cmd_ok(c), "a command of 127 characters: taken", name);
        c[127] = 'A';
        c[128] = 0;
        check(!grp_cmd_ok(c), "a command of 128 characters: refused", name);
    }

    /* PROGMAN.INI */
    t = text_of(pm_in);
    {
        static const char *const two[] = { "[Groups]", "Group1=MAIN.GRP", "Group2=RDCUSB.GRP",
            "Group3=.\\RDCUSB.GRP", "Group4=D:\\OLD\\RDCUSB.GRP", "[Settings]", "Order= 3 1 2 4", NULL };
        static const char *const one[] = { "[Groups]", "Group1=MAIN.GRP", "Group4=D:\\OLD\\RDCUSB.GRP",
            "[Settings]", "Order= 1 4", NULL };
        static const char *const both[] = { "[Groups]", "Group1=MAIN.GRP", "[Settings]", "Order= 1", NULL };
        TEXT *d = t_new();
        int q;

        for (q = 0; two[q]; q++)
            add(d, two[q]);
        strcpy(pm_one[0], "C:\\WINDOWS\\RDCUSB.GRP");
        pm_one[1][0] = 0;
        pm_files = pm_one;
        pm_nfiles = 2;
        comm_fullpath = grp_dos_path;
        check(pm_remove(d, "C:\\WINDOWS") == 0 && lines_are(d, one, name),
              "every key that names the same group file goes, another folder's stays", name);
        /* another cleaned installation's file, which goes in the same run */
        strcpy(pm_one[1], "D:\\OLD\\RDCUSB.GRP");
        check(pm_remove(d, "C:\\WINDOWS") == 0 && lines_are(d, both, name),
              "an entry that names another cleaned installation's group file goes too", name);
        pm_one[1][0] = 0;
        comm_fullpath = NULL;
        t_free(d);
    }
    check(pm_remove(t, "C:\\WINDOWS") == 0 && lines_are(t, pm_out, name), "Group5 out of [Groups] and Order, Group15 kept",
          name);
    t_free(t);
    t = text_of(pm_noord);
    check(pm_remove(t, "C:\\WINDOWS") == 0 && lines_are(t, pm_noord_out, name), "no [Settings] Order", name);
    t_free(t);
    t = text_of(pm_in);
    t2 = copy(t);
    strcpy(pm_one[0], "C:\\WINDOWS\\OTHER.GRP");
    check(pm_remove(t, "C:\\WINDOWS") == 0 && t_same(t, t2), "a file no key names: nothing changed", name);
    t_free(t2);
    t_free(t);
    t = text_of(pm_in);
    {
        char key[16], val[VMAX];
        check(grp_key(t, 5, key, val) == 0 && !strcmp(key, "Group5") && !strcmp(val, "C:\\WINDOWS\\RDCUSB.GRP"),
              "Group5 read", name);
        check(grp_key(t, 6, key, val) != 0, "Group6: none", name);
    }
    t_free(t);

    /* a group file's name */
    n = grp_bytes(b, 34, GRPNAME, 1);
    check(grp_named(b, n, GRPNAME), "a group of the package's name", name);
    n = grp_bytes(b, 34, "rdc usb", 1);
    check(grp_named(b, n, GRPNAME), "the name in other case", name);
    n = grp_bytes(b, 300, GRPNAME, 1);
    check(grp_named(b, n, GRPNAME), "the name further on", name);
    check(!grp_named(b, n - 1, GRPNAME), "the name's NUL past the bytes read", name);
    n = grp_bytes(b, 34, "Main", 1);
    check(!grp_named(b, n, GRPNAME), "another group", name);
    n = grp_bytes(b, 34, "RDC USB 2", 1);
    check(!grp_named(b, n, GRPNAME), "a longer name", name);
    n = grp_bytes(b, 34, GRPNAME, 1);
    b[0] = 'X';
    check(!grp_named(b, n, GRPNAME), "not a group file", name);
    n = grp_bytes(b, 34, GRPNAME, 1);
    b[22] = 20;
    check(!grp_named(b, n, GRPNAME), "a name's offset inside the header", name);
    check(!grp_named(b, 10, GRPNAME), "a file shorter than the header", name);

    /* the names the journal may record */
    check(tx_name_ok("C:\\WINDOWS\\PROGMAN.INI") && tx_name_ok("C:\\WINDOWS\\PROGMAN.RDU") &&
          tx_name_ok("C:\\RDCUSB\\RDCUGRP.EXE") && tx_name_ok("C:\\RDCUSB\\RDCUSB.TXT") &&
          tx_name_ok("C:\\RDCUSB\\MANUALS\\INDEX.TXT") && !tx_name_ok("C:\\RDCUSB\\INDEX.TXT"),
          "PROGMAN.INI, its kept copy, RDCUGRP.EXE and the manual are names the journal takes", name);
}

static void progman_backup_cases(void)
{
    static const char name[] = "Program Manager uninstall transaction";
    static const char original[] = "[Groups]\r\nGroup1=MAIN.GRP\r\nGroup2=RDCUSB.GRP\r\n";
    static const char edited[] = "[Groups]\r\nGroup1=MAIN.GRP\r\n";
    static const char backup[] = "[Settings]\r\nWindow=1\r\n";
    char live[260], bak[260], journal[260], note[260], rollback[264], other[260];
    const char *file, *kept;
    int (*stage)(const char *, TEXT *, const char *, int);
    TEXT *t;
    int i, done;

    wpath(journal, "RDCUTX.LOG");
    wpath(note, "RDCUTX.STG");
    wpath(other, "OTHER");
    MKDIR(other);
    strcpy(pm_one[0], "C:\\WINDOWS\\RDCUSB.GRP");
    pm_files = pm_one;
    pm_nfiles = 1;
    for (i = 0; i < 5; i++) {
        file = i == 4 ? "OTHER/PROGMAN.INI" : "PROGMAN.INI";
        kept = i == 4 ? "OTHER/PROGMAN.RDU" : "PROGMAN.RDU";
        stage = i == 4 ? un_file : un_group_file;
        wpath(live, file);
        wpath(bak, kept);
        f_stage(rollback, live, "RD$");
        wfile(file, original);
        if (i == 1 || i == 2)
            wfile(kept, i == 1 ? backup : edited);
        t = t_new();
        un_reset();
        ed_copy = ocopy;
        check(!f_there(journal) && !f_there(note) && !f_there(rollback),
              "standalone uninstall starts without an open transaction", name);
        un_plan = 1;
        done = t_load(t, live) == 0 && pm_remove(t, "C:\\WINDOWS") == 0 &&
               stage(journal, t, live, 1) == 0;
        un_plan = 0;
        done = done && un_begin(journal) == 0 && stage(journal, t, live, 1) == 0;
        check(done && !strcmp(rfile(file), original) && !f_there(rollback),
              "planning and staging leave the live file in place", name);
        if (i == 3) {
            reset_faults();
            fail_mask = 2;    /* the staged file fails to move into the live name */
            ed_fault = fault_fn;
            done = done && un_swap(journal) == -1;
            ed_fault = NULL;
            reset_faults();
            check(done && un_undo(journal) == 0 && !strcmp(rfile(file), original),
                  "a failed replacement puts the live PROGMAN.INI back", name);
        } else {
            done = done && un_swap(journal) == 0;
            check(done && !strcmp(rfile(file), edited),
                  "the group line is removed under the journal", name);
        }
        check(!f_there(journal) && !f_there(note) && !f_there(rollback),
              "the journal, staging note and rollback copy are cleared", name);
        if (i == 4)
            check(!strcmp(rfile(kept), original), "the same name outside Windows gets a backup", name);
        else
            check(i == 1 ? !strcmp(rfile(kept), backup) : !f_there(bak),
                  i == 0 ? "no new PROGMAN.RDU" : i == 1 ? "a different backup is kept" :
                  i == 2 ? "a matching backup is restored and consumed" :
                  "a failed replacement creates no PROGMAN.RDU", name);
        t_free(t);
        wremove(file);
        wremove(kept);
    }
    rmdir(other);
}


static TEXT *comm_text(const char *const *lines)
{
    TEXT *t = t_new();
    for (; *lines; lines++) {
        t_room(t, t->n + 1);
        t->l[t->n] = malloc(strlen(*lines) + 1);
        if (!t->l[t->n])
            exit(2);
        strcpy(t->l[t->n++], *lines);
    }
    return t;
}

static const char comm_win[] = "C:\\WINDOWS";
static const char comm_case[] = "Windows communications driver";
static char comm_ini[260], comm_drv[260], comm_journal[260], comm_pkg[260];
static char comm_csv[260], comm_csv_pkg[260];
static const char *const comm_sources[] = { comm_pkg, comm_csv_pkg };
static const char *const comm_targets[] = { comm_drv, comm_csv };

/* Model the DOS spellings used by these fixtures. The alias represents
   a short directory name that the DOS resolver maps to the same directory. */
static int comm_dos_path(const char *path, char *out)
{
    static const char alias[] = "C:\\WINST~1\\";
    size_t i, n;

    if (!strnicmp(path, "Z:\\", 3))
        return -1;
    if (!strnicmp(path, alias, sizeof(alias) - 1)) {
        strcpy(out, comm_win);
        strcat(out, path + sizeof(alias) - 2);
    } else
        strcpy(out, path);
    n = strlen(out);
    while (n && out[n - 1] == '.')
        out[--n] = 0;
    for (i = 0; i < n; i++)
        out[i] = (char)toupper((unsigned char)out[i]);
    return 0;
}

static int comm_test_ok(const char *path)
{
    char backup[PMAX + 4];

    f_aside(backup, comm_ini, "RDU");
    return !strcmp(path, comm_ini) || !strcmp(path, comm_drv) ||
           !strcmp(path, comm_csv) || !strcmp(path, backup);
}

static int comm_has_file(const char *dir, const char *name)
{
    char path[260], *p;

    sprintf(path, "%s/%s", dir, name);
    for (p = path; *p; p++)
        if (*p == '\\')
            *p = '/';
    return f_there(path);
}

static int comm_attrs_rw(const char *path, unsigned *attr)
{
    struct stat st;

    if (stat(path, &st))
        return -1;
    *attr = st.st_mode & (S_IREAD | S_IWRITE);
    return 0;
}

static unsigned comm_clear_rw(const char *path)
{
    unsigned mode;
    if (comm_attrs_rw(path, &mode))
        return 0;
    chmod(path, S_IREAD | S_IWRITE);
    return mode;
}

static int comm_restore_blocked;
static const char *blocked_config, *blocked_helper;
static const char *retry_config;

static int comm_restore_rw(const char *path, unsigned mode)
{
    if (mode && ((comm_restore_blocked && !strcmp(path, comm_ini)) ||
                 (blocked_config && !strcmp(path, blocked_config)) ||
                 (blocked_helper && !strcmp(path, blocked_helper))))
        return -1;
    return chmod(path, mode ? mode : S_IREAD | S_IWRITE);
}

static int comm_is_readonly(const char *path)
{
    struct stat st;

    return !stat(path, &st) && !(st.st_mode & S_IWRITE);
}

static int comm_setup(void)
{
    TEXT *t = t_new();
    int fresh, r = -1;

    if (!t_load_marked(t, comm_ini)) {
        fresh = ini_sec(t, OWNSEC) < 0 && ini_sec(t, COMMSEC) < 0;
        r = setup_comm_prepare(t, comm_win, comm_ini, comm_sources, comm_targets);
        if (r > 0)
            r = comm_save(comm_journal, t, comm_ini, fresh, comm_sources, comm_targets, comm_test_ok);
        else if (!r)
            r = 2;
    }
    t_free(t);
    return r;
}

static int st_captured(int (*fn)(void), char *buf, size_t size);
static int comm_unpass(int finish)
{
    TEXT *t = t_new();
    int r = -1;
    unsigned long before;

    if (!t_load_marked(t, comm_ini)) {
        before = t_sum(t);
        if (!(finish ? comm_finish(t, comm_win) : sys_remove(t, comm_win)))
            r = un_file(comm_journal, t, comm_ini, t_sum(t) != before);
    }
    t_free(t);
    return r;
}

static int comm_unstage(int finish)
{
    int r;

    un_plan = 1;
    r = comm_unpass(finish);
    un_plan = 0;
    if (r || un_begin(comm_journal) || comm_unpass(finish) || un_swap(comm_journal))
        return -1;
    return 0;
}

enum { RETRY_COMM, RETRY_ATTR, RETRY_KEEP, RETRY_NOTE, RETRY_EXE };
static int retry_fail_delete, retry_fail_note, retry_fail_config, retry_fail_exe;
static int retry_retired_flushed, retry_flush_before_exe;
static int retry_fail_final, retry_keep_flushed;

static int retry_cleanup(void)
{
    if (retry_fail_delete) {
        ed_fault = fault_fn;
        remove_fail = removes + 1;
    }
    return comm_delete_files(comm_targets, comm_restored) || comm_unstage(1) ? -1 : 0;
}

static int retry_ok(const char *path)
{
    return !strcmp(path, retry_config) || comm_test_ok(path);
}

static const char *const retry_watch[] = { "RDCUMOUS.DRV", "RDCUSND.DRV", "RDCUBEEP.DRV", NULL };
static int retry_kept_drivers;

static int retry_windows_pass(void)
{
    return comm_unpass(0);
}

static int retry_config_pass(const char *cfg)
{
    TEXT *t = t_new();
    char dir[PMAX] = "";
    int r = -1, n;

    if ((un_plan || !retry_fail_config) && !t_load(t, cfg)) {
        n = cfg_del(t, dir, 'C');
        r = un_file(comm_journal, t, cfg, n != 0);
    }
    t_free(t);
    return r;
}

static void retry_remove_windows(void)
{
    const char *const *name;
    retry_kept_drivers = 0;
    for (name = retry_watch; *name; name++)
        retry_kept_drivers += drv_named(*name) != 0;
}

static void wpath(char *out, const char *name);

static int retry_package_count(const char *dir, const char *const *names, int *log_new)
{
    char folder[260];

    if (strcmp(dir, "C:\\CUSTOM"))
        return un_package_count(dir, names, log_new);
    wpath(folder, "CUSTOM");
    return un_package_count(folder, names, log_new);
}

static int retry_remove_package(const char *dir)
{
    char path[260];

    if (strcmp(dir, "C:\\CUSTOM"))
        return -1;
    wpath(path, "CUSTOM/" SYSFILE);
    if (comm_delete(path))
        return -1;
    if (retry_fail_note) {
        ed_fault = fault_fn;
        remove_fail = removes + 1;
    }
    return 1;
}

static void retry_flush(void)
{
    char note[260], final[260], exe[260], kept[260];

    wpath(note, "RDCUTX.PKG");
    wpath(final, "RDCUTX.FIN");
    wpath(exe, "CUSTOM/RDCUUNI.EXE");
    wpath(kept, "RDCUTX.KEP");
    if (f_there(kept) && f_there(note) && f_there(final))
        retry_keep_flushed = 1;
    if (!f_there(note) && f_there(final) && f_there(exe)) {
        retry_retired_flushed = 1;
        if (retry_fail_final) {
            ed_fault = fault_fn;
            remove_fail = removes + 1;
        }
    }
}

static int retry_remove_last(const char *dir, int n)
{
    char folder[260], path[260];
    int (*saved_fault)(int) = ed_fault;
    int r;

    if (strcmp(dir, "C:\\CUSTOM") || n != 1)
        return -1;
    retry_flush_before_exe = retry_retired_flushed;
    wpath(path, "CUSTOM/RDCUUNI.EXE");
    /* Keep the record and executable faults on their own deletions. */
    if (retry_fail_note)
        ed_fault = NULL;
    if (retry_fail_exe) {
        ed_fault = fault_fn;
        remove_fail = removes + 1;
    }
    r = comm_delete(path);
    ed_fault = saved_fault;
    if (r)
        return -1;
    wpath(folder, "CUSTOM");
    return rmdir(folder);
}

/* The pending-record-only cases run the real uninstall entry with DOS I/O
   replaced by this fixture. No Windows installation is selected on retry. */
#define PKG "RDCUSB"
#define UNINEXE "RDCUUNI.EXE"
#define GRPREAD 8192
static const struct { const char *name; } pkgfiles[] = {
    { SYSFILE }, { UNINEXE }, { NULL }
};
#define NPKG (sizeof(pkgfiles) / sizeof(pkgfiles[0]) - 1)
static char bootdrv, w9dir[PMAX];
static int cfg_named, reboot_after, nwins;
static struct winst wins[MAXWIN];
static char drv_free[MAXWIN], snd_free[MAXWIN], beep_free[MAXWIN], comm_free[MAXWIN], comm_refs[MAXWIN];
static char (*grp_file)[PMAX];
static unsigned char *grp_buf;

static char boot_drive(void) { return 'C'; }
static void usage(void) {}
/* the model's Windows: the one its probe finds (model_win, else none) and what its scan
   finds (model_scan, else nothing) */
static const char *model_win;
static void (*model_scan)(void);
static void win_scan(void) { if (model_scan) model_scan(); }
static void boot_named(void) {}
static void flush_disks(void) { retry_flush(); }
static int windows_running(void) { return 0; }
static int win9x_installed(void) { return 0; }
static int scan_probe(const char *dir, struct winst *w)
{
    if (!model_win || stricmp(dir, model_win))
        return 0;
    memset(w, 0, sizeof(*w));
    strcpy(w->dir, dir);
    w->ver = WV_31;
    return w->ver;
}
static int ask(const char *prompt) { (void)prompt; return 0; }
static int stray(const char *path, int undo) { (void)path; (void)undo; return 0; }
static int dir_here(char *dir) { return dir_local(dir, dir); }
static void strip_slash(char *dir) { (void)dir; }
/* the folder the uninstaller is started from */
static const char *model_own = "C:\\SOURCE";
static void own_dir(char *dir, const char *program) { (void)program; strcpy(dir, model_own); }
/* C:\CUSTOM's state file is the one in the work folder's CUSTOM */
static int model_st_read(const char *path, STATE *s)
{
    char file[260];

    if (strnicmp(path, "C:\\CUSTOM\\", 10))
        return st_read(path, s);
    wpath(file, "CUSTOM/");
    strcat(file, path + 10);
    return st_read(file, s);
}
static int retry_file_state(const char *path)
{
    char file[260];

    if (strnicmp(path, "C:\\CUSTOM\\", 10))
        return 0;
    wpath(file, "CUSTOM");
    strcat(file, "/");
    strcat(file, path + 10);
    return comm_file_state(file);
}

static int exists(const char *path) { return retry_file_state(path) == 1; }

static int retry_entry_recover(void)
{
    un_reset();
    return 0;
}

static int retry_find_custom;

static int retry_entry_config(const char *cfg, char *dir)
{
    (void)cfg;
    strcpy(dir, retry_find_custom ? "C:\\CUSTOM" : "");
    return retry_config_pass(retry_config);
}

/* Operations already settled before reaching this retry. */
static int retry_edits;
static int retry_entry_edit(void) { return 0; }
static int retry_entry_cleanup(void) { retry_edits++; return 0; }
static void retry_entry_remove_windows(void) {}

static int retry_entry_config_apply(const char *cfg)
{
    (void)cfg;
    return retry_config_pass(retry_config);
}

static const char *entry_watch[NPKG + 4];

static int retry_ini_path(char *out, const char *dir)
{
    if (strcmp(dir, "C:\\CUSTOM"))
        return 0;
    wpath(out, "CUSTOM/" DOSINI);
    return 1;
}

#define RDCU_UNINST_MODEL
#define keep_ini_path retry_ini_path
#define watch entry_watch
#define _harderr(handler) ((void)0)
#define SIGINT 0
#define SIGBREAK 0
#define SIG_IGN 0
#define signal(sig, action) ((void)0)
#define journal comm_journal
#define truename comm_dos_path
#define join path_join
#define comm_file_state retry_file_state
#define recover retry_entry_recover
#define cfg_remove retry_entry_config
#define edit_all retry_entry_edit
#define edit_config retry_entry_config_apply
#define remove_windows_files retry_entry_remove_windows
#define comm_cleanup retry_entry_cleanup
#define remove_package retry_remove_package
#define remove_uninstaller retry_remove_last
#define st_read model_st_read
#define un_package_count retry_package_count
#define package_names retry_package_names
#include "rdcusetu.c"
#undef package_names
#undef un_package_count
#undef st_read
#undef remove_uninstaller
#undef remove_package
#undef comm_cleanup
#undef remove_windows_files
#undef edit_config
#undef edit_all
#undef cfg_remove
#undef recover
#undef comm_file_state
#undef join
#undef truename
#undef journal
#undef signal
#undef SIG_IGN
#undef SIGBREAK
#undef SIGINT
#undef _harderr
#undef watch
#undef RDCU_UNINST_MODEL
#undef keep_ini_path

/* A line that starts the helper keeps the communications files of every Windows. */
static void comm_startup_line(void)
{
    static const char *const helper[] = { COMMHELP, NULL };
    char path[260];
    TEXT *t = t_new();

    comm_free[0] = 3;
    comm_refs[0] = 0;
    un_reset();
    un_watch(helper);
    comm_refs_startup();
    check(comm_goes(0) && !comm_goes(1), "the driver of a Windows that has one goes", comm_case);
    add(t, "run=C:\\TOOLS\\" COMMHELP);
    un_plan = 1;
    wpath(path, "UWIN.INI");
    un_file(comm_journal, t, path, 0);
    un_plan = 0;
    comm_refs_startup();
    check(!comm_goes(0), "a startup line that names the helper keeps the driver", comm_case);
    un_watch(NULL);
    un_reset();
    comm_free[0] = comm_refs[0] = 0;
    memset(comm_refs, 0, sizeof(comm_refs));
    t_free(t);
}

static int retry_entry(int keep)
{
    char *args[] = { UNINEXE, "/Y", "/K", NULL };
    int r = uninstall(keep ? 3 : 2, args);

    free(grp_file);
    free(grp_buf);
    comm_fullpath = comm_dos_path;
    return r;
}

static int retry_preview(const char *cfg)
{
    un_reset();
    un_watch(retry_watch);
    un_plan = 1;
    return retry_windows_pass() || retry_config_pass(cfg);
}

static void comm_package_retry(int mode)
{
    static const char device[] = "DEVICE=C:\\CUSTOM\\" SYSFILE "\r\n";
    static const char refs[] = "REM RDCUMOUS.DRV RDCUSND.DRV RDCUBEEP.DRV\r\n";
    static const char stock[] = "[boot]\r\ncomm.drv=COMM.DRV\r\n";
    char cfg[260], folder[260], exe[260], dosdrv[260], config[150], pending[PMAX];
    struct stat st;
    int r, saved, attr_error = mode == RETRY_ATTR || mode == RETRY_KEEP;
    int keep = mode == RETRY_KEEP;

    sprintf(config, "%s%s", device, refs);
    wpath(cfg, "CONFIG.SYS");
    retry_config = cfg;
    wpath(folder, "CUSTOM");
    wpath(exe, "CUSTOM/RDCUUNI.EXE");
    wpath(dosdrv, "CUSTOM/" SYSFILE);
    MKDIR(folder);
    wfile("CUSTOM/RDCUUNI.EXE", "UNINSTALLER");
    wfile("CUSTOM/" SYSFILE, "DOS DRIVER");
    wfile("CONFIG.SYS", config);
    wfile("SYSTEM.INI", stock);
    check(comm_setup() == 0 && retry_preview(cfg) == 0 && comm_restored,
          "preview COMM removal before package cleanup", comm_case);
    reset_faults();
    if (attr_error) {
        chmod(cfg, S_IREAD);
        blocked_config = cfg;
    }
    retry_fail_delete = mode == RETRY_COMM;
    retry_fail_note = mode == RETRY_NOTE;
    retry_fail_exe = mode == RETRY_EXE;
    retry_retired_flushed = retry_flush_before_exe = 0;
    ed_flush = retry_flush;
    r = un_apply(comm_journal, cfg, "C:\\CUSTOM", 0, 1, retry_windows_pass, retry_config_pass,
                 retry_remove_windows, retry_cleanup, retry_remove_package, retry_remove_last, NULL);
    ed_fault = NULL;
    retry_fail_delete = retry_fail_note = retry_fail_exe = 0;
    blocked_config = NULL;
    check(retry_kept_drivers == 3,
          "deferred Windows deletion honors all CONFIG.SYS references", comm_case);
    if (attr_error) {
        check(r < 0 && !f_there(comm_drv) && f_there(exe) && !stat(folder, &st) &&
              f_there(comm_journal) && !strcmp(rfile("CONFIG.SYS"), refs),
              "committed config with pending attributes leaves the package for retry", comm_case);
        check(!tx_recover(comm_journal, retry_ok, NULL) &&
              !un_recover(comm_journal, retry_ok) && comm_is_readonly(cfg) &&
              !strcmp(rfile("CONFIG.SYS"), refs),
              "recovery keeps the detached config and restores its attributes", comm_case);
    } else if (mode == RETRY_NOTE) {
        check(r < 0 && !f_there(comm_drv) && !f_there(dosdrv) && f_there(exe) &&
              !strcmp(rfile("CONFIG.SYS"), refs) &&
              un_package_read(comm_journal, pending) == 1,
              "record deletion failure keeps the installed uninstaller", comm_case);
    } else if (mode == RETRY_EXE) {
        check(r < 0 && !f_there(dosdrv) && f_there(exe) &&
              !strcmp(rfile("CONFIG.SYS"), refs) &&
              un_package_read(comm_journal, pending) == UN_PACKAGE_FINAL &&
              !strcmp(pending, "C:\\CUSTOM"),
              "executable deletion failure leaves the final cleanup path", comm_case);
        check(retry_flush_before_exe,
              "pending record deletion is flushed before executable deletion", comm_case);
    } else {
        check(r < 0 && f_there(comm_drv) && f_there(exe) && !stat(folder, &st) &&
              !strcmp(rfile("CONFIG.SYS"), config),
              "failed cleanup keeps the uninstaller and custom package path", comm_case);
    }
    saved = un_package_read(comm_journal, pending);
    if (attr_error)
        check(saved == 1 && !strcmp(pending, "C:\\CUSTOM"),
              "detached custom path survives journal recovery", comm_case);
    else if (mode == RETRY_NOTE)
        check(saved == 1 && !strcmp(pending, "C:\\CUSTOM"),
              "failed record deletion leaves the custom path available", comm_case);
    else if (mode == RETRY_COMM)
        check(saved == 0, "failed COMM deletion does not start package detach", comm_case);
    if (mode == RETRY_COMM && saved == 0)
        strcpy(pending, "C:\\CUSTOM");
    if (keep) {
        retry_fail_config = 1;
        r = retry_entry(1);
        retry_fail_config = 0;
        check(r == 1 && un_package_read(comm_journal, pending) == 1 &&
              f_there(dosdrv) && f_there(exe),
              "/K leaves the record and files when the config edit fails", comm_case);
    }
    if (keep || mode == RETRY_EXE)
        r = retry_entry(keep);
    else
        r = retry_preview(cfg) ||
            un_apply(comm_journal, cfg, pending, 0, mode == RETRY_COMM, retry_windows_pass,
                     retry_config_pass, retry_remove_windows, retry_cleanup, retry_remove_package,
                     retry_remove_last, NULL);
    ed_flush = NULL;
    check(r == 0 && !f_there(comm_drv) && !strcmp(rfile("CONFIG.SYS"), refs) &&
          !strcmp(rfile("SYSTEM.INI"), stock) && un_package_read(comm_journal, pending) == 0 &&
          (keep ? (f_there(exe) && f_there(dosdrv)) :
           (!f_there(exe) && !f_there(dosdrv) && stat(folder, &st))),
          keep ? "/K retires the pending record and keeps the custom package" :
          mode == RETRY_EXE ? "entry retry removes the executable from the final cleanup path" :
          "retry removes the last files and custom package directory", comm_case);
    chmod(cfg, S_IREAD | S_IWRITE);
    wremove("CONFIG.SYS");
    wremove("CONFIG.RDU");
    wremove("SYSTEM.INI");
    wremove("SYSTEM.RDU");
    wremove("RDCUTX.PKG");
    wremove("RDCUTX.FIN");
    wremove("CUSTOM/RDCUUNI.EXE");
    wremove("CUSTOM/" SYSFILE);
    rmdir(folder);
    un_watch(NULL);
}

static void comm_package_records(void)
{
    static const char note[] = "RDCUPKG 1\nC:\\CUSTOM\n";
    char folder[260], exe[260], driver[260], cfg[260], pkg[260], kep[260], pending[PMAX];
    int r;

    wpath(folder, "CUSTOM");
    wpath(exe, "CUSTOM/" UNINEXE);
    wpath(driver, "CUSTOM/" SYSFILE);
    wpath(cfg, "CONFIG.SYS");
    wpath(pkg, "RDCUTX.PKG");
    retry_config = cfg;
    MKDIR(folder);
    wfile("CONFIG.SYS", "REM already detached\r\n");
    wfile("CUSTOM/" SYSFILE, "RETAINED DRIVER");
    wfile("CUSTOM/" UNINEXE, "UNINSTALLER");
    wfile("RDCUTX.FIN", note);
    check(package_pending(pending) == UN_PACKAGE_FINAL,
          "setup leaves a final cleanup record while the uninstaller exists", comm_case);
    wremove("CUSTOM/" UNINEXE);
    MKDIR(exe);
    check(package_pending(pending) == UN_PACKAGE_FINAL,
          "setup cannot confirm executable absence when its path is a directory", comm_case);
    rmdir(exe);
    wfile("RDCUTX.PKG", "RDCUPKG 1\nC:\\OTHER\n");
    check(package_pending(pending) < 0,
          "setup refuses to retire mismatched package records", comm_case);
    wremove("RDCUTX.PKG");
    check(!package_pending(pending) && f_there(driver) && un_package_read(comm_journal, pending) == 0,
          "setup retires a final record after executable deletion with a driver retained", comm_case);
    wfile("RDCUTX.FIN", note);
    check(!retry_entry(0) && f_there(driver) && un_package_read(comm_journal, pending) == 0,
          "uninstall retires a final record after executable deletion with a driver retained", comm_case);

    wfile("CUSTOM/" UNINEXE, "UNINSTALLER");
    wfile("RDCUTX.PKG", note);
    wfile("RDCUTX.FIN", note);
    reset_faults();
    retry_keep_flushed = 0;
    retry_fail_final = 1;
    ed_flush = retry_flush;
    r = retry_entry(1);
    retry_fail_final = 0;
    ed_flush = NULL;
    reset_faults();
    check(r == 1 && !f_there(pkg) &&
          un_package_read(comm_journal, pending) == UN_PACKAGE_KEEP && f_there(exe) && f_there(driver),
          "failed final record deletion leaves the keep decision and package", comm_case);
    check(retry_keep_flushed,
          "keep decision is flushed before retiring either removal record", comm_case);
    check(!retry_entry(0) && f_there(exe) && f_there(driver) && un_package_read(comm_journal, pending) == 0,
          "retry without /K honors the saved keep decision", comm_case);

    /* a /K retry whose keep record cannot be written does nothing, and no run without
       /K deletes the package on the strength of it */
    wfile("RDCUTX.PKG", note);
    wfile("RDCUTX.FIN", note);
    reset_faults();
    ed_fault = fault_fn;
    write_fail = 1;
    retry_edits = 0;
    r = retry_entry(1);
    ed_fault = NULL;
    reset_faults();
    wpath(kep, "RDCUTX.KEP");
    check(r != 0 && !retry_edits && !f_there(kep) && f_there(pkg) && f_there(exe) && f_there(driver),
          "failed keep record write leaves the package and its uninstaller alone", comm_case);
    wremove("RDCUTX.PKG");
    wremove("RDCUTX.FIN");
    wremove("RDCUTX.KEP");

    wfile("RDCUTX.PKG", note);
    wfile("RDCUTX.FIN", note);
    wfile("RDCUTX.KEP", note);
    check(!package_pending(pending) && f_there(exe) && f_there(driver) &&
          un_package_read(comm_journal, pending) == 0,
          "setup retires a completed keep transaction with its package intact", comm_case);
    wremove("RDCUTX.PKG");
    wremove("RDCUTX.FIN");
    wremove("RDCUTX.KEP");
    wremove("CONFIG.SYS");
    wremove("CUSTOM/" UNINEXE);
    wremove("CUSTOM/" SYSFILE);
    rmdir(folder);
}

static void comm_paths(char *sysdir)
{
    wpath(comm_ini, "SYSTEM.INI");
    wpath(comm_drv, "SYSTEM/" COMMDRV);
    wpath(comm_csv, "SYSTEM/" COMMHELP);
    wpath(comm_pkg, "PACKAGE.DRV");
    wpath(comm_csv_pkg, "PACKAGE.EXE");
    wpath(comm_journal, "RDCUTX.LOG");
    wpath(sysdir, "SYSTEM");
    MKDIR(sysdir);
}

static int comm_journal_names(const char *path)
{
    char line[sizeof(comm_csv) + 80], entry[sizeof(comm_csv) + 4];
    size_t len;
    FILE *f = fopen(comm_journal, "rb");
    int found = 0;

    if (!f)
        return 0;
    len = sprintf(entry, "F\t%s\t", path);
    while (fgets(line, sizeof(line), f)) {
        if (!strncmp(line, entry, len)) {
            found = 1;
            break;
        }
    }
    fclose(f);
    return found;
}

static const char *failed_comm_source;
static int stage_cut, stage_steps;

static int comm_cut_journal(int op)
{
    if (op == ED_STEP && ++stage_steps == stage_cut)
        longjmp(crash, 1);
    return 0;
}

static int comm_partial_copy(const char *src, const char *dst)
{
    if (strcmp(src, comm_pkg))
        return ocopy(src, dst);
    wfile_path(dst, "PART");
    longjmp(crash, 1);
    return -1;
}

static int comm_recover(void)
{
    return tx_recover(comm_journal, comm_test_ok, NULL) ||
           un_recover(comm_journal, comm_test_ok) ? -1 : 0;
}


static int comm_copy_fault(const char *src, const char *dst)
{
    if (failed_comm_source && !strcmp(src, failed_comm_source))
        return -1;
    return ocopy(src, dst);
}

static int comm_boot_ok(const char *path)
{
    static const char *const names[] = {
        "CONFIG.SYS", "CONFIG.RDU", DOSINI, "RDCUSBD.RDU", "RDCUSBD.CRC"
    };
    char candidate[PMAX];
    unsigned i;

    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        wpath(candidate, names[i]);
        if (!strcmp(path, candidate))
            return 1;
    }
    return 0;
}

static void comm_boot_recovery(const char *scenario)
{
    static const char before[] = "[Options]\r\n; original\r\n";
    static const char after[] = "[Options]\r\n; edited\r\n";
    char settings[PMAX], config[PMAX], input[PMAX];
    TEXT *t = t_new(), *cfg = t_new();

    wpath(settings, DOSINI);
    wpath(config, "CONFIG.SYS");
    wfile(DOSINI, before);
    wfile("CONFIG.SYS", HIMEM_LINE);
    wpath(input, "NEW.TXT");
    wfile_path(input, after);
    check(!t_load(t, input), "read the edited settings", scenario);
    wfile_path(input, "REM new configuration\r\n");
    check(!t_load(cfg, input), "read the edited configuration", scenario);
    remove(input);
    reset_faults();
    ed_fault = fault_fn;
    crash_op = ED_RENAME;
    crash_at = 3;
    if (!setjmp(crash)) {
        ini_save_config(comm_journal, settings, t, 1, config, cfg, 1);
        check(0, "interrupt the settings transaction after publishing its first file", scenario);
    }
    ed_fault = NULL;
    check(!strncmp(rfile("RDCUTX.LOG"), "RDCUTX 4 ", 9) &&
          file_bytes_are(settings, after) && file_bytes_are(config, HIMEM_LINE),
          "the interrupted settings transaction uses journal version 4", scenario);
    check(!tx_recover(comm_journal, comm_boot_ok, NULL) && !f_there(comm_journal) &&
          file_bytes_are(settings, before) && file_bytes_are(config, HIMEM_LINE) &&
          file_bytes_are(comm_drv, "DRIVER") && file_bytes_are(comm_csv, "HELPER"),
          "settings rollback preserves the installed communications pair", scenario);
    t_free(cfg);
    t_free(t);
    wremove(DOSINI);
    wremove("CONFIG.SYS");
}

static void comm_helper_cases(void)
{
    static const char stock[] = "[boot]\r\ncomm.drv=COMM.DRV\r\n";
    static const char legacy[] = "[boot]\r\ncomm.drv=" COMMDRV "\r\n"
                                 "[" COMMSEC "]\r\nRdcUsbOldComm=+0comm.drv=COMM.DRV\r\n";
    char sysdir[260], stage[260], rollback[260], drv_stage[260], ini_stage[260];
    char backup[260], backup_stage[260], note[260], partial[260];
    char note_tmp[260], journal_tmp[260];
    const char *cut_file[6];
    const char *scenario = "Communications helper";
    int result, i, named, had, noted = 0;
    static const char key[] = "[boot]\r\ncomm.drv=";
    static const char value[] = "COMM.DRV\r\n";
    char full[sizeof(stock) + (MAXL - 4) * 3], notice[PMAX + 40];
    char long_comm[sizeof("[boot]\r\n") - 1 + VMAX + 1];

    comm_paths(sysdir);
    wfile("SYSTEM.INI", stock);
    wfile("PACKAGE.DRV", "DRIVER");
    ed_copy = ocopy;
    ed_clear = comm_clear_rw;
    ed_attrs = comm_attrs_rw;
    ed_restore = comm_restore_rw;
    quiet(1);
    result = comm_setup();
    fflush(stdout);
    named = strstr(rfile("QUIET.TMP"), "/COMM requires " COMMHELP) != NULL &&
            !strstr(rfile("QUIET.TMP"), "is too long");
    quiet(0);
    check(result == -1 && !f_there(comm_drv) && !f_there(comm_csv) &&
          !strcmp(rfile("SYSTEM.INI"), stock), "missing helper source refuses the pair", scenario);
    check(named, "missing helper has only its source notice", scenario);
    wfile("PACKAGE.EXE", "HELPER");

    /* The parsed value is stock, but saving the line needs VMAX + 1 bytes. */
    memcpy(long_comm, key, sizeof(key) - 1);
    memset(long_comm + sizeof(key) - 1, ' ', sizeof(long_comm) - sizeof(value) - sizeof(key) + 1);
    memcpy(long_comm + sizeof(long_comm) - sizeof(value), value, sizeof(value));
    wfile("SYSTEM.INI", long_comm);
    quiet(1);
    result = comm_setup();
    fflush(stdout);
    named = strstr(rfile("QUIET.TMP"), "the [boot] comm.drv line in SYSTEM.INI is too long to save") != NULL &&
            !strstr(rfile("QUIET.TMP"), "is too long: left as it was");
    quiet(0);
    check(result == -1 && file_bytes_are(comm_ini, long_comm) &&
          !f_there(comm_drv) && !f_there(comm_csv) && !f_there(comm_journal),
          "overlong comm.drv line leaves the files untouched", scenario);
    check(named, "overlong comm.drv line has only its line-specific notice", scenario);

    /* Room to save the original selection, but none to record helper ownership. */
    memcpy(full, stock, sizeof(stock) - 1);
    for (i = 0; i < MAXL - 4; i++)
        memcpy(full + sizeof(stock) - 1 + i * 3, ";\r\n", 3);
    full[sizeof(full) - 1] = 0;
    wfile("SYSTEM.INI", full);
    sprintf(notice, "  %s is too long: left as it was", comm_ini);
    quiet(1);
    result = comm_setup();
    fflush(stdout);
    named = strstr(rfile("QUIET.TMP"), notice) != NULL;
    quiet(0);
    check(result == -1 && file_bytes_are(comm_ini, full) &&
          !f_there(comm_drv) && !f_there(comm_csv) && !f_there(comm_journal),
          "overfull INI leaves the files untouched", scenario);
    check(named, "overfull INI names the file left unchanged", scenario);
    wfile("SYSTEM.INI", stock);
    wfile("SYSTEM/" COMMHELP, "FOREIGN");
    check(comm_setup() == 2 && !f_there(comm_drv) && !strcmp(rfile("SYSTEM/" COMMHELP), "FOREIGN") &&
          !strcmp(rfile("SYSTEM.INI"), stock), "foreign helper is kept", scenario);
    remove(comm_csv);

    f_stage(stage, comm_csv, "$$$");
    f_stage(rollback, comm_csv, "RD$");
    f_stage(drv_stage, comm_drv, "$$$");
    f_stage(ini_stage, comm_ini, "$$$");
    f_aside(backup, comm_ini, "RDU");
    f_stage(backup_stage, backup, "$$$");
    f_aside(note, comm_journal, "STG");
    f_aside(note_tmp, comm_journal, "ST$");
    f_aside(journal_tmp, comm_journal, "$$$");
    cut_file[0] = note_tmp;
    cut_file[1] = backup_stage;
    cut_file[2] = ini_stage;
    cut_file[3] = drv_stage;
    cut_file[4] = stage;
    cut_file[5] = journal_tmp;
    ed_copy = ocopy;
    for (stage_cut = 1; stage_cut <= 6; stage_cut++) {
        stage_steps = 0;
        ed_fault = comm_cut_journal;
        if (!setjmp(crash)) {
            comm_setup();
            check(0, "interrupt before the communications journal is published", scenario);
        } else
            check(f_there(cut_file[stage_cut - 1]), "reach the selected staging boundary", scenario);
        ed_fault = NULL;
        /* a run that was really interrupted says so */
        had = f_there(note);
        noted += had;
        check(!f_there(comm_journal), "no journal before publication", scenario);
        quiet(1);
        result = comm_recover();
        fflush(stdout);
        named = strstr(rfile("QUIET.TMP"), "Recovering the files of an interrupted run") != NULL;
        quiet(0);
        check(named == had, "recovery reports an interrupted run that left a note", scenario);
        check(!result &&
              !f_there(drv_stage) && !f_there(stage) && !f_there(ini_stage) &&
              !f_there(backup_stage) && !f_there(note) && !f_there(backup) &&
              !f_there(note_tmp) && !f_there(journal_tmp) &&
              !f_there(comm_drv) && !f_there(comm_csv) &&
              !strcmp(rfile("SYSTEM.INI"), stock),
              "restart clears pre-publication communication stages", scenario);
    }
    check(noted > 0, "an interrupted run left a note", scenario);

    /* A run that succeeds removes its own note and reports no earlier one. */
    quiet(1);
    result = comm_setup();
    fflush(stdout);
    named = strstr(rfile("QUIET.TMP"), "Recovering the files") != NULL;
    quiet(0);
    check(!result && f_there(comm_drv) && f_there(comm_csv) && !f_there(note),
          "a first communications install succeeds", scenario);
    check(!named, "a first communications install reports no interrupted run", scenario);
    remove(comm_drv);
    remove(comm_csv);
    remove(backup);
    wfile("SYSTEM.INI", stock);
    ed_copy = comm_partial_copy;
    if (!setjmp(crash)) {
        comm_setup();
        check(0, "interrupt a communications copy before it is complete", scenario);
    }
    f_aside(partial, drv_stage, "U$0");
    check(!comm_recover() && !f_there(drv_stage) && file_bytes_are(partial, "PART"),
          "recovery keeps unverified stage bytes aside", scenario);
    remove(partial);

    ed_copy = comm_copy_fault;
    for (result = 0; result < COMM_FILES; result++) {
        failed_comm_source = comm_sources[result];
        quiet(1);
        i = comm_setup();
        fflush(stdout);
        named = strstr(rfile("QUIET.TMP"), "Recovering the files") != NULL;
        quiet(0);
        check(!named, "a failed copy reports no interrupted run", scenario);
        check(i == -1 && !f_there(comm_drv) && !f_there(comm_csv) &&
              !f_there(comm_journal) && !f_there(drv_stage) && !f_there(stage) &&
              !f_there(ini_stage) && !strcmp(rfile("SYSTEM.INI"), stock),
              result == COMM_DRIVER ? "driver copy failure leaves neither file" :
                                      "helper copy failure rolls back the driver stage", scenario);
    }
    reset_faults();
    ed_fault = fault_fn;
    remove_fail = 1;
    check(comm_setup() == -1 && f_there(note) && f_there(drv_stage),
          "failed stage removal leaves the staging note", scenario);
    ed_fault = NULL;
    failed_comm_source = NULL;
    ed_copy = ocopy;
    check(!comm_recover() && !f_there(note) && !f_there(drv_stage) && !f_there(backup_stage),
          "restart retries a failed stage removal", scenario);
    reset_faults();
    ed_fault = fault_fn;
    crash_op = ED_RENAME;
    crash_at = 2;
    if (!setjmp(crash)) {
        comm_setup();
        check(0, "interrupt after the driver goes live", scenario);
    } else {
        check(f_there(comm_drv) && !f_there(comm_csv) && !strcmp(rfile("SYSTEM.INI"), stock),
              "interrupt after the driver goes live", scenario);
    }
    ed_fault = NULL;
    check(comm_journal_names(comm_csv),
          "journal names the helper", scenario);
    check(!strncmp(rfile("RDCUTX.LOG"), "RDCUTX 5 ", 9),
          "the interrupted communications transaction uses journal version 5", scenario);
    check(comm_recover() == 0 && !f_there(comm_drv) &&
          !f_there(comm_csv) && !f_there(stage) && !strcmp(rfile("SYSTEM.INI"), stock),
          "recovery rolls back before publishing SYSTEM.INI", scenario);
    {
        static char said[2048];
        int r = st_captured(comm_setup, said, sizeof(said));

        check(r == 0 && f_there(comm_drv) && f_there(comm_csv) &&
              !strcmp(rfile("SYSTEM/" COMMHELP), "HELPER") &&
              strstr(rfile("SYSTEM.INI"), "RdcUsbCommHelper=1"),
              "fresh setup copies and records the helper", scenario);
        check(!strstr(said, "interrupted run") && !f_there(note),
              "a run that ends well settles its own note without a word of recovery", scenario);
    }
    comm_boot_recovery(scenario);
    {
        TEXT *record = t_new();
        unsigned long sum;

        check(!t_load(record, comm_ini), "read the first installation record", scenario);
        sum = t_sum(record);
        t_free(record);
        record = t_new();
        check(!comm_setup() && !t_load(record, comm_ini) && sum == t_sum(record) &&
              !strcmp(rfile("SYSTEM/" COMMDRV), "DRIVER") &&
              !strcmp(rfile("SYSTEM/" COMMHELP), "HELPER") &&
              !strcmp(rfile("SYSTEM.RDU"), stock) && !f_there(comm_journal),
              "second setup keeps the pair, ownership and original backup", scenario);
        t_free(record);
    }

    chmod(comm_csv, S_IREAD);
    wfile("PACKAGE.EXE", "UPGRADE");
    blocked_helper = comm_csv;
    result = comm_setup();
    blocked_helper = NULL;
    check(result == 1 && f_there(comm_journal) && f_there(rollback) &&
          !strcmp(rfile("SYSTEM/" COMMHELP), "UPGRADE"),
          "attribute error leaves the new helper live", scenario);
    check(comm_recover() == 0 && !f_there(comm_journal) &&
          !f_there(rollback) && comm_is_readonly(comm_csv), "recover live helper attributes", scenario);

    wfile("PACKAGE.DRV", "REPLACEMENT");
    wfile("PACKAGE.EXE", "REPLACEMENT");
    for (result = 1; result <= 6; result++) {
        reset_faults();
        ed_fault = fault_fn;
        crash_op = ED_RENAME;
        crash_at = result;
        if (!setjmp(crash)) {
            comm_setup();
            check(0, "interrupt a repeat setup at each rename", scenario);
        }
        ed_fault = NULL;
        check(comm_recover() == 0 && !f_there(comm_journal) &&
              !strcmp(rfile("SYSTEM/" COMMDRV), "DRIVER") &&
              !strcmp(rfile("SYSTEM/" COMMHELP), "UPGRADE") && comm_is_readonly(comm_csv),
              "recover both old files when a repeat setup is interrupted", scenario);
    }

    reset_faults();
    ed_fault = fault_fn;
    remove_fail = 2;
    result = comm_setup();
    ed_fault = NULL;
    check(result && f_there(comm_journal) && f_there(rollback) &&
          !strcmp(rfile("SYSTEM/" COMMHELP), "REPLACEMENT"),
          "failed cleanup leaves the replacement helper live", scenario);
    check(comm_recover() == 0 && !f_there(comm_journal) &&
          !strcmp(rfile("SYSTEM/" COMMDRV), "REPLACEMENT") &&
          !strcmp(rfile("SYSTEM/" COMMHELP), "REPLACEMENT") && comm_is_readonly(comm_csv),
          "recovery keeps both replacements after partial rollback-file cleanup", scenario);

    un_reset();
    check(comm_unstage(0) == 0, "restore the selection before removal", scenario);
    reset_faults();
    ed_fault = fault_fn;
    remove_fail = 2;
    check(comm_delete_files(comm_targets, comm_restored) < 0 && !f_there(comm_drv) &&
          comm_is_readonly(comm_csv) && strstr(rfile("SYSTEM.INI"), "RdcUsbCommHelper=1"),
          "failed helper removal restores attributes and retains ownership", scenario);
    ed_fault = NULL;
    un_reset();
    check(comm_unstage(0) == 0 && comm_delete_files(comm_targets, comm_restored) == 0 &&
          !f_there(comm_drv) && !f_there(comm_csv) && comm_unstage(1) == 0 &&
          !strcmp(rfile("SYSTEM.INI"), stock), "uninstall removes the pair and its record", scenario);

    wfile("SYSTEM.INI", legacy);
    wfile("SYSTEM/" COMMDRV, "LEGACY");
    wfile("SYSTEM/" COMMHELP, "FOREIGN");
    check(comm_setup() == 2 && !strcmp(rfile("SYSTEM/" COMMHELP), "FOREIGN") &&
          !strcmp(rfile("SYSTEM.INI"), legacy), "a legacy record does not own a foreign helper", scenario);
    remove(comm_csv);
    check(comm_setup() == 0 && f_there(comm_drv) && f_there(comm_csv) &&
          strstr(rfile("SYSTEM.INI"), "RdcUsbCommHelper=1"), "repair a driver-only installation", scenario);
    remove(comm_csv);
    un_reset();
    check(comm_unstage(0) == 0 && comm_delete_files(comm_targets, comm_restored) == 0 &&
          !f_there(comm_drv) && comm_unstage(1) == 0 && !strstr(rfile("SYSTEM.INI"), COMMSEC),
          "uninstall retires the record when the helper is missing", scenario);

    wfile("SYSTEM.INI", legacy);
    wfile("SYSTEM/" COMMDRV, "LEGACY");
    wfile("SYSTEM/" COMMHELP, "FOREIGN");
    un_reset();
    check(comm_unstage(0) == 0 && comm_delete_files(comm_targets, comm_restored) == 0 &&
          !f_there(comm_drv) && comm_unstage(1) == 0 && !strstr(rfile("SYSTEM.INI"), COMMSEC) &&
          !strcmp(rfile("SYSTEM/" COMMHELP), "FOREIGN"), "legacy uninstall keeps a foreign helper", scenario);

    wremove("PACKAGE.EXE");
    wremove("PACKAGE.DRV");
    wremove("SYSTEM/" COMMHELP);
    wremove("SYSTEM.INI");
    wremove("SYSTEM.RDU");
    rmdir(sysdir);
    ed_clear = NULL;
    ed_attrs = NULL;
    ed_restore = NULL;
    un_reset();
}

/* SYSTEM.INI's trailing Ctrl-Z kept by the /COMM install, by the removal that puts the
   kept original back and by the removal edit beside an unrelated edit; a file with bytes
   after its Ctrl-Z left as it was by both. A mark added or dropped since Setup is a
   difference from the kept original: the removal edits the text and keeps the mark as
   the file has it */
static void comm_marker_cases(void)
{
    static const char marked[] = "[boot]\r\ncomm.drv=COMM.DRV\r\n[other]\r\nlast=0\r\n\032";
    static const char unmarked[] = "[boot]\r\ncomm.drv=COMM.DRV\r\n[other]\r\nlast=0\r\n";
    static const char edited[] = "[boot]\r\ncomm.drv=COMM.DRV\r\n[other]\r\nlast=1\r\n\032";
    static const char *const tails[] = {
        "[boot]\r\ncomm.drv=COMM.DRV\r\n\032[other]\r\n",
        "[boot]\r\ncomm.drv=COMM.DRV\r\n\032\032",
        "[boot]\r\ncomm.drv=COMM.DRV\032\r\n"
    };
    char snapshot[256], tailed[256], rdu[260], *pos;
    size_t n;
    unsigned i;
    int pass;
    TEXT *t;

    wpath(rdu, "SYSTEM.RDU");
    for (pass = 0; pass < 2; pass++) {
        un_reset();
        wfile("SYSTEM.INI", marked);
        check(comm_setup() == 0 && !strcmp(rfile("SYSTEM.RDU"), marked),
              "marker: setup keeps the original with its Ctrl-Z", comm_case);
        strcpy(snapshot, rfile("SYSTEM.INI"));
        n = strlen(snapshot);
        check(strstr(snapshot, "\r\ncomm.drv=" COMMDRV "\r\n") != NULL && n &&
              strchr(snapshot, '\032') == snapshot + n - 1,
              "marker: setup keeps the Ctrl-Z at the end of SYSTEM.INI", comm_case);
        sprintf(tailed, "%sX", snapshot);
        wfile("SYSTEM.INI", tailed);
        check(comm_unstage(0) < 0 && !strcmp(rfile("SYSTEM.INI"), tailed),
              "marker: removal leaves a SYSTEM.INI with bytes after its Ctrl-Z as it was", comm_case);
        un_reset();
        if (pass) {
            /* an unrelated edit: the removal edits the text and cannot put the kept original back */
            pos = strstr(snapshot, "last=0");
            if (pos)
                pos[5] = '1';
        }
        wfile("SYSTEM.INI", snapshot);
        check(comm_unstage(0) == 0 && comm_restored, "marker: removal restores the selection", comm_case);
        check(comm_delete_files(comm_targets, comm_restored) == 0 && comm_delete(comm_drv) == 0 &&
              comm_unstage(1) == 0 && !f_there(comm_drv) &&
              !strcmp(rfile("SYSTEM.INI"), pass ? edited : marked),
              pass ? "marker: the removal edit keeps the Ctrl-Z beside an unrelated edit"
                   : "marker: removal puts back the original with its Ctrl-Z", comm_case);
        wremove("SYSTEM.INI");
        wremove("SYSTEM.RDU");
    }
    for (pass = 0; pass < 2; pass++) {
        un_reset();
        wfile("SYSTEM.INI", pass ? unmarked : marked);
        check(comm_setup() == 0 && !strcmp(rfile("SYSTEM.RDU"), pass ? unmarked : marked),
              "marker: setup keeps the original as it was", comm_case);
        strcpy(snapshot, rfile("SYSTEM.INI"));
        n = strlen(snapshot);
        if (pass)
            strcat(snapshot, "\032");
        else if (n && snapshot[n - 1] == '\032')
            snapshot[n - 1] = 0;
        wfile("SYSTEM.INI", snapshot);
        un_reset();
        check(comm_unstage(0) == 0 && comm_restored, "marker: removal restores the selection", comm_case);
        check(comm_delete_files(comm_targets, comm_restored) == 0 && comm_delete(comm_drv) == 0 &&
              comm_unstage(1) == 0 && !f_there(comm_drv) &&
              !strcmp(rfile("SYSTEM.INI"), pass ? marked : unmarked) &&
              !strcmp(rfile("SYSTEM.RDU"), pass ? unmarked : marked),
              pass ? "marker: removal keeps a Ctrl-Z added since Setup and leaves the original"
                   : "marker: removal leaves out a Ctrl-Z dropped since Setup and keeps the original",
              comm_case);
        wremove("SYSTEM.INI");
        wremove("SYSTEM.RDU");
    }
    for (i = 0; i < sizeof(tails) / sizeof(tails[0]); i++) {
        un_reset();
        wfile("SYSTEM.INI", tails[i]);
        t = t_new();
        check(t_load_marked(t, comm_ini) == INI_NOT_TEXT, "marker: bytes after the Ctrl-Z are not text", comm_case);
        t_free(t);
        check(comm_setup() < 0 && !strcmp(rfile("SYSTEM.INI"), tails[i]) && !f_there(rdu) &&
              !f_there(comm_drv) && !f_there(comm_journal),
              "marker: setup leaves a SYSTEM.INI with bytes after its Ctrl-Z as it was", comm_case);
        wremove("SYSTEM.INI");
    }
    un_reset();
}

static void comm_disk_cases(void)
{
    static const char *const stock[] = {
        "[boot]\r\n  CoMm.DrV \t=\tC:\\WINDOWS\\SYSTEM\\CoMm.DrV \t \n"
        "shell=old.exe\r[other]\r\nlast=0",
        "[boot]\n  CoMm.DrV \t=\tCoMm.DrV \t ",
        "[boot]\n  CoMm.DrV \t=\tCoMm.DrV \t \r[other]\nlast=0",
        "[boot]\r\ncomm.drv=COMM.DRV\r\n[other]\r\nlast=0\r\n",
        "[boot]",
        "; unsectioned preamble"
    };
    static const char *const before_edit[] = {
        "shell=old.exe", "comm.drv=" COMMDRV, "last=0", "last=0\r\n", NULL, NULL
    };
    static const char *const after_edit[] = {
        "shell=new.exe", "shell=new.exe\ncomm.drv=" COMMDRV, "last=1", "last=0\n"
    };
    static const char *const restored[] = {
        "[boot]\r\n  CoMm.DrV \t=\tC:\\WINDOWS\\SYSTEM\\CoMm.DrV \t \n"
        "shell=new.exe\r[other]\r\nlast=0",
        "[boot]\nshell=new.exe\n  CoMm.DrV \t=\tCoMm.DrV \t ",
        "[boot]\n  CoMm.DrV \t=\tCoMm.DrV \t \r[other]\nlast=1",
        "[boot]\r\ncomm.drv=COMM.DRV\r\n[other]\r\nlast=0\n",
        "[boot]",
        "; unsectioned preamble"
    };
    char sysdir[260], driver[260], ini[260], rollback[260], snapshot[256], edited[256];
    char *pos;
    unsigned i;
    int result, pending = 0;

    comm_paths(sysdir);
    wfile("PACKAGE.EXE", "PACKAGE HELPER");
    wfile("SYSTEM/WIN386.EXE", "ENHANCED");
    check(comm_enhanced(wd, comm_has_file), "detect stock SYSTEM/WIN386.EXE", comm_case);
    wremove("SYSTEM/WIN386.EXE");
    wfile("WIN386.EXE", "ENHANCED");
    check(comm_enhanced(wd, comm_has_file), "detect root WIN386.EXE", comm_case);
    wremove("WIN386.EXE");
    check(!comm_enhanced(wd, comm_has_file), "no enhanced-mode file", comm_case);

    ed_copy = ocopy;
    ed_clear = comm_clear_rw;
    ed_attrs = comm_attrs_rw;
    ed_restore = comm_restore_rw;
    wfile("PACKAGE.DRV", "PACKAGE DRIVER");
    wfile("SYSTEM.INI", stock[0]);
    f_stage(rollback, comm_drv, "RD$");
    f_stage(driver, comm_drv, "$$$");
    f_stage(ini, comm_ini, "$$$");
    chmod(comm_ini, S_IREAD);
    comm_restore_blocked = 1;
    result = comm_setup();
    comm_restore_blocked = 0;
    check(result && strstr(comm_swap_notice(result), "replacements are live; attribute recovery is pending") &&
          f_there(comm_drv) && f_there(comm_journal) && strstr(rfile("SYSTEM.INI"), COMMDRV),
          "attribute error reports both live replacements and pending recovery", comm_case);
    check(comm_recover() == 0 && !f_there(comm_journal) &&
          comm_is_readonly(comm_ini), "retry restores attributes to the live INI", comm_case);
    chmod(comm_ini, S_IREAD | S_IWRITE);
    remove(comm_drv);
    remove(comm_csv);
    wremove("SYSTEM.RDU");
    /* Each delete of a setup over an installed driver fails in turn, the
       journal's among them. */
    for (i = 1; i < 32; i++) {
        wfile("SYSTEM.INI", stock[0]);
        wfile("PACKAGE.DRV", "PACKAGE DRIVER");
        check(comm_setup() == 0, "install the driver to upgrade", comm_case);
        wfile("PACKAGE.DRV", "UPGRADE DRIVER");
        reset_faults();
        ed_fault = fault_fn;
        remove_fail = i;
        result = comm_setup();
        ed_fault = NULL;
        if (removes < (int)i)
            break;
        check(f_there(comm_journal) ? result != 0 : 1,
              "setup with its journal left reports pending recovery", comm_case);
        if (result && strstr(comm_swap_notice(result), "run setup again to finish recovery")) {
            pending++;
            check(strstr(rfile("SYSTEM.INI"), COMMDRV) != NULL &&
                  !strcmp(rfile("SYSTEM/" COMMDRV), "UPGRADE DRIVER"),
                  "both replacements are live with recovery pending", comm_case);
        }
        check(comm_recover() == 0 && !f_there(comm_journal), "the next run finishes recovery", comm_case);
        remove(comm_drv);
        remove(comm_csv);
        wremove("SYSTEM.INI");
        wremove("SYSTEM.RDU");
    }
    /* The same with each look at a file: success is said only with the journal
       and the staging note gone. */
    f_aside(rollback, comm_journal, "STG");
    remove(comm_drv);
    remove(comm_csv);
    wremove("SYSTEM.RDU");
    for (i = 1; i < 200; i++) {
        wfile("SYSTEM.INI", stock[0]);
        wfile("PACKAGE.DRV", "PACKAGE DRIVER");
        check(comm_setup() == 0, "install the driver to upgrade", comm_case);
        wfile("PACKAGE.DRV", "UPGRADE DRIVER");
        reset_faults();
        ed_fault = fault_fn;
        stat_fail_at = i;
        result = comm_setup();
        ed_fault = NULL;
        if (stats < (int)i)
            break;
        check(result != 0 || (!f_there(comm_journal) && !f_there(rollback)),
              "setup that cannot look at its journal reports pending recovery", comm_case);
        check(comm_recover() == 0 && !f_there(comm_journal) && !f_there(rollback),
              "the next run finishes recovery", comm_case);
        remove(comm_drv);
        remove(comm_csv);
        wremove("SYSTEM.INI");
        wremove("SYSTEM.RDU");
    }
    check(i > 10 && i < 200, "every look at a file failed in turn", comm_case);
    f_stage(rollback, comm_drv, "RD$");
    remove(comm_drv);
    remove(comm_csv);
    wremove("SYSTEM.INI");
    wremove("SYSTEM.RDU");
    check(pending == 5,
          "a kept rollback copy, journal and staging note each leave recovery pending", comm_case);
    wfile("PACKAGE.DRV", "PACKAGE DRIVER");
    remove(comm_drv);
    remove(comm_csv);
    wremove("SYSTEM.RDU");
    wfile("SYSTEM.INI", stock[0]);
    for (i = 4; i <= 5; i++) {
        chmod(comm_ini, S_IREAD);
        reset_faults();
        ed_fault = fault_fn;
        crash_op = ED_RENAME;
        crash_at = i; /* before each INI rename, after the new driver is live */
        if (!setjmp(crash)) {
            comm_setup();
            check(0, "setup stops between the two swaps", comm_case);
        } else {
            check(f_there(comm_drv) && f_there(ini) &&
                  (i == 4 ? !strcmp(rfile("SYSTEM.INI"), stock[0]) : !f_there(comm_ini)),
                  "setup stops between the two swaps", comm_case);
        }
        ed_fault = NULL;
        check(comm_recover() == 0 && !f_there(comm_drv) &&
              !f_there(driver) && !f_there(ini) && !f_there(rollback) &&
              !strcmp(rfile("SYSTEM.INI"), stock[0]),
              "recover both files before repeat setup", comm_case);
        check(comm_is_readonly(comm_ini), "recovery restores the original read-only INI", comm_case);
        if (f_there(comm_drv))
            remove(comm_drv);
    }
    check(comm_setup() == 0 && !strcmp(rfile("SYSTEM.RDU"), stock[0]),
          "setup retries with the kept original after an interruption", comm_case);
    wfile("PACKAGE.DRV", "UPGRADE DRIVER");
    chmod(comm_drv, S_IREAD);
    reset_faults();
    ed_fault = fault_fn;
    crash_op = ED_RENAME;
    crash_at = 2;
    if (!setjmp(crash)) {
        comm_setup();
        check(0, "stop an upgrade with the original driver under its rollback name", comm_case);
    } else {
        check(!f_there(comm_drv) && f_there(rollback),
              "stop an upgrade with the original driver under its rollback name", comm_case);
    }
    ed_fault = NULL;
    check(comm_recover() == 0 && !f_there(comm_journal) &&
          !strcmp(rfile("SYSTEM/" COMMDRV), "PACKAGE DRIVER") && comm_is_readonly(comm_drv),
          "recovery restores the read-only driver during a repeat install", comm_case);
    chmod(comm_drv, S_IREAD | S_IWRITE);
    wfile("PACKAGE.DRV", "PACKAGE DRIVER");
    remove(comm_drv);
    remove(comm_csv);
    wremove("SYSTEM.RDU");
    chmod(comm_ini, S_IREAD | S_IWRITE);
    wfile("SYSTEM.INI", stock[0]);
    chmod(comm_ini, S_IREAD);
    reset_faults();
    ed_fault = fault_fn;
    crash_op = ED_RENAME;
    crash_at = 5;
    if (!setjmp(crash)) {
        comm_setup();
        check(0, "stage a reverse mismatch", comm_case);
    } else {
        check(!rename(comm_drv, driver) && !rename(ini, comm_ini),
              "stage a reverse mismatch", comm_case);
    }
    ed_fault = NULL;
    wfile("SYSTEM/" COMMDRV, "FOREIGN DRIVER");
    check(comm_recover() < 0 && f_there(comm_journal) &&
          !strcmp(rfile("SYSTEM/" COMMDRV), "FOREIGN DRIVER") && f_there(driver),
          "recovery leaves an unrelated live driver and keeps the journal", comm_case);
    remove(comm_drv);
    remove(driver);
    check(!ocopy(comm_ini, driver) && comm_recover() < 0 &&
          !f_there(comm_drv) && f_there(comm_journal),
          "recovery refuses a staged driver with the wrong fingerprint", comm_case);
    remove(driver);
    check(!ocopy(comm_pkg, driver), "put back the verified stage for recovery", comm_case);
    check(comm_recover() == 0 && !f_there(comm_journal) &&
          !f_there(driver) && !strcmp(rfile("SYSTEM/" COMMDRV), "PACKAGE DRIVER") &&
          strstr(rfile("SYSTEM.INI"), COMMDRV) != NULL && comm_is_readonly(comm_ini),
          "recovery publishes the verified staged driver beside the edited INI", comm_case);
    remove(comm_drv);
    remove(comm_csv);
    wremove("SYSTEM.RDU");
    chmod(comm_ini, S_IREAD | S_IWRITE);
    wremove("SYSTEM.INI");

    for (i = 0; i < sizeof(stock) / sizeof(stock[0]); i++) {
        un_reset();
        wfile("SYSTEM.INI", stock[i]);
        chmod(comm_ini, S_IREAD);
        check(comm_setup() == 0 && comm_is_readonly(comm_ini) &&
              !strcmp(rfile("SYSTEM.RDU"), stock[i]), "disk setup keeps original bytes and attributes", comm_case);
        strcpy(snapshot, rfile("SYSTEM.INI"));
        check(comm_setup() == 0 && !strcmp(rfile("SYSTEM.INI"), snapshot) &&
              !strcmp(rfile("SYSTEM.RDU"), stock[i]),
              "disk repeat preserves the saved line and backup", comm_case);
        if (before_edit[i]) {
            pos = strstr(snapshot, before_edit[i]);
            check(pos != NULL, "find the setting for the unrelated edit on disk", comm_case);
            if (pos) {
                sprintf(edited, "%.*s%s%s", (int)(pos - snapshot), snapshot,
                        after_edit[i], pos + strlen(before_edit[i]));
                chmod(comm_ini, S_IREAD | S_IWRITE);
                wfile("SYSTEM.INI", edited);
                chmod(comm_ini, S_IREAD);
            }
        }
        check(comm_unstage(0) == 0 && comm_restored && comm_is_readonly(comm_ini) &&
              strstr(rfile("SYSTEM.INI"), "RdcUsbOldComm") != NULL,
              "retain ownership after restoring the selection", comm_case);
        if (!i) {
            reset_faults();
            ed_fault = fault_fn;
            stat_fail = 1;
            check(comm_delete(comm_drv) < 0 && f_there(comm_drv),
                  "attribute-query error leaves the driver for retry", comm_case);
            reset_faults();
            remove_fail = 1;
            check(comm_delete(comm_drv) < 0 && f_there(comm_drv),
                  "delete error leaves the driver for retry", comm_case);
            ed_fault = NULL;
            un_reset();
            check(comm_unstage(0) == 0 && comm_restored,
                  "next uninstall finds pending cleanup on disk", comm_case);
        }
        check(comm_delete_files(comm_targets, comm_restored) == 0 && comm_delete(comm_drv) == 0 &&
              comm_unstage(1) == 0 && !f_there(comm_drv) && comm_is_readonly(comm_ini) &&
              !strcmp(rfile("SYSTEM.INI"), restored[i]),
              "disk removal restores exact bytes beside unrelated edits", comm_case);
        chmod(comm_ini, S_IREAD | S_IWRITE);
        wremove("SYSTEM.INI");
        wremove("SYSTEM.RDU");
    }
    /* Another Windows' files, read for their references alone. */
    {
        char other[260];

        wpath(other, "OTHERW");
        MKDIR(other);
        check(!comm_names_in(other, NULL, comm_win, 1), "another Windows without its INI files names nothing", comm_case);
        sprintf(edited, "[boot]\r\ncomm.drv=%s\\SYSTEM\\" COMMDRV "\r\n", comm_win);
        wfile("OTHERW/SYSTEM.INI", edited);
        check(comm_names_in(other, NULL, comm_win, 1) && !strcmp(rfile("OTHERW/SYSTEM.INI"), edited),
              "another Windows that names the driver by its path keeps it", comm_case);
        {
            /* a comment is read wide, whole or behind a value */
            static const struct { const char *line, *what; } said[] = {
                { "; keep(%s\\SYSTEM\\" COMMDRV "):required\r\n", "a name straight behind a bracket keeps the driver" },
                { "alias=other.drv ; keep(%s\\SYSTEM\\" COMMDRV ")\r\n", "a comment behind a value keeps the driver" },
                { "; keep (%s\\SYSTEM\\" COMMDRV ").\r\n", "a name in brackets keeps the driver" },
                { "; keep %s\\SYSTEM\\" COMMDRV "\r\n", "another Windows' comment that names the driver keeps it" }
            };

            for (i = 0; i < sizeof(said) / sizeof(said[0]); i++) {
                sprintf(edited, said[i].line, comm_win);
                wfile("OTHERW/SYSTEM.INI", edited);
                check(comm_names_in(other, NULL, comm_win, 1), said[i].what, comm_case);
            }
            wremove("OTHERW/SYSTEM.INI");
            wfile("OTHERW/WIN.INI", "; keep (" COMMHELP ").\r\n");
            check(comm_names_in(other, NULL, comm_win, 1), "a name in brackets keeps the helper", comm_case);
            wfile("OTHERW/WIN.INI", "; keep C:\\WINDOWS\\SYSTEM\\" COMMDRV "\r\n");
            check(comm_names_in(other, NULL, comm_win, 1),
                  "a comment outside SYSTEM.INI that names the driver keeps it", comm_case);
            wfile("OTHERW/IOS.INI", "; keep " COMMDRV "\r\n");
            check(comm_names_in(other, "IOS.INI", comm_win, 1), "a line of IOS.INI keeps it", comm_case);
            wremove("OTHERW/IOS.INI");
            wfile("OTHERW/WIN.INI", "; not X" COMMHELP " nor " COMMHELP ".OLD\r\n");
            check(!comm_names_in(other, NULL, comm_win, 1), "a longer name does not", comm_case);
            wremove("OTHERW/WIN.INI");
        }
        wfile("OTHERW/SYSTEM.INI", "[boot]\r\ncomm.drv=" COMMDRV "\r\n");
        check(!comm_names_in(other, NULL, comm_win, 1), "another Windows' own driver is not this one's", comm_case);
        wremove("OTHERW/SYSTEM.INI");      /* the startup line alone may answer */
        wfile("OTHERW/WIN.INI", "[windows]\r\nrun=clock.exe " COMMHELP "\r\n");
        check(comm_names_in(other, NULL, comm_win, 1),
              "a startup line that names the helper by no path keeps it", comm_case);
        wremove("OTHERW/WIN.INI");
        wremove("OTHERW/SYSTEM.INI");
        wfile("OTHERW/AUTOEXEC.BAT", "@ECHO OFF\r\nWIN C:\\W\\SYSTEM\\" COMMHELP "\r\n");
        sprintf(edited, "%s/AUTOEXEC.BAT", other);
        check(un_ref_startup(edited), "a startup file that starts the helper is seen", comm_case);
        wfile("OTHERW/AUTOEXEC.BAT", "WIN /S %WINSYS%" COMMHELP "\r\n");
        check(un_ref_startup(edited), "a helper started through a variable is seen", comm_case);
        {
            static const char *const drvs[] = { "RDCUSND.DRV", "RDCUBEEP.DRV", NULL };

            un_reset();
            un_watch(drvs);
            wfile("OTHERW/AUTOEXEC.BAT", "REM keep C:\\W\\SYSTEM\\RDCUBEEP.DRV\r\n");
            check(!un_ref_startup(edited) && drv_named("RDCUBEEP.DRV") && !drv_named("RDCUSND.DRV"),
                  "a startup file that names a Windows driver keeps it", comm_case);
            un_watch(NULL);
            un_reset();
            wfile("OTHERW/AUTOEXEC.BAT", "REM keep C:\\W\\SYSTEM\\" COMMDRV "\r\n");
            check(un_ref_startup(edited), "a startup file that names the driver keeps the pair", comm_case);
        }
        wfile("OTHERW/AUTOEXEC.BAT", "WIN C:\\W\\MY" COMMHELP "\r\n");
        check(!un_ref_startup(edited), "a longer name that ends in the helper's is another program", comm_case);
        wfile("OTHERW/AUTOEXEC.BAT", "@ECHO OFF\r\nWIN\r\n");
        check(!un_ref_startup(edited), "one that does not is not", comm_case);
        wremove("OTHERW/AUTOEXEC.BAT");
        {
            static const char *const files[] = { "RDCUTRDO.EXE", "RDCUBNCH.EXE", SYSFILE, NULL };

            un_reset();
            un_watch(files);
            wfile("OTHERW/CONFIG.SYS", "DEVICE=C:\\RDCUSB\\" SYSFILE "\r\n");
            wfile("OTHERW/AUTOEXEC.BAT", "C:\\RDCUSB\\RDCUBNCH.EXE\r\n");
            wfile("OTHERW/FDAUTO.BAT", "C:\\RDCUSB\\RDCUTRDO.EXE /B\r\n");
            wfile("OTHERW/FDCONFIG.SYS", "DEVICE=C:\\RDCUSB\\" SYSFILE "\r\n");
            check(!un_refs_startup(other, "") && !drv_named("RDCUTRDO.EXE") && !drv_named("RDCUBNCH.EXE") &&
                  !drv_named(SYSFILE),
                  "FreeDOS's own files are edited too: a line of theirs keeps nothing before the edit", comm_case);
            {
                TEXT *left = t_new();

                sprintf(edited, "%s/FDAUTO.BAT", other);
                un_plan = 1;
                check(!t_load(left, edited) && !un_file(comm_journal, left, edited, 0) &&
                      drv_named("RDCUTRDO.EXE") && !drv_named(SYSFILE),
                      "a line the edit leaves in FDAUTO.BAT keeps the file it names", comm_case);
                un_plan = 0;
                t_free(left);
                sprintf(edited, "%s/AUTOEXEC.BAT", other);
            }
            un_watch(NULL);
            un_reset();
            wremove("OTHERW/FDAUTO.BAT");
            wremove("OTHERW/FDCONFIG.SYS");
            wremove("OTHERW/CONFIG.SYS");
            wremove("OTHERW/AUTOEXEC.BAT");
        }
        check(!un_ref_startup(edited), "a startup file that is not there starts nothing", comm_case);
        rmdir(other);
    }
    comm_marker_cases();
    comm_startup_line();
    comm_package_retry(RETRY_COMM);
    comm_package_retry(RETRY_ATTR);
    comm_package_retry(RETRY_KEEP);
    comm_package_retry(RETRY_NOTE);
    comm_package_retry(RETRY_EXE);
    comm_package_records();
    wremove("PACKAGE.DRV");
    wremove("PACKAGE.EXE");
    rmdir(sysdir);
    ed_clear = NULL;
    ed_attrs = NULL;
    ed_restore = NULL;
    un_reset();
}

static void comm_cases(void)
{
    static const char *const stock[] = {
        "[boot]", "  CoMm.DrV \t=\tCoMm.DrV \t ", "shell=old.exe", "", NULL
    };
    static const char *const updated[] = {
        "[boot]", "  CoMm.DrV \t=\tCoMm.DrV \t ", "shell=new.exe", "", NULL
    };
    static const char *const absent[] = { "[boot]", "shell=old.exe", "", NULL };
    static const char *const noboot[] = { "; preamble", "outside=1", "[other]", "key=value", "", NULL };
    static const char *const explicit_stock[] = {
        "[boot]", "comm.drv=C:/windows/system/comm.drv", NULL
    };
    static const char *const dotted_stock[] = { "[boot]", "comm.drv=COMM.DRV.", NULL };
    static const char *const aliased_stock[] = {
        "[boot]", "comm.drv=C:\\WINST~1\\SYSTEM\\COMM.DRV", NULL
    };
    static const char *const custom[] = { "[boot]", "comm.drv=OEMCOMM.DRV", NULL };
    static const char *const foreign[] = { "[boot]", "comm.drv=C:\\OTHER\\SYSTEM\\COMM.DRV", NULL };
    static const char *const relative[] = { "[boot]", "comm.drv=C:SYSTEM\\COMM.DRV", NULL };
    static const char *const root_relative[] = { "[boot]", "comm.drv=\\WINDOWS\\SYSTEM\\COMM.DRV", NULL };
    static const char *const duplicate[] = {
        "[boot]", "comm.drv=COMM.DRV", "[boot]", "comm.drv=OEMCOMM.DRV", NULL
    };
    static const char *const duplicate_key[] = {
        "[boot]", "comm.drv=COMM.DRV", "COMM.DRV=OEMCOMM.DRV", NULL
    };
    static const char *const other_section[] = {
        "[boot]", "comm.drv=COMM.DRV", "[drivers]", "comm.drv=OTHER.DRV", NULL
    };
    static const char *const manual[] = {
        "[boot]", "comm.drv=OEMCOMM.DRV", "shell=old.exe", "", NULL
    };
    static const char *const alias[] = {
        "[boot]", "comm.drv=C:/winst~1/system/" COMMDRV ".",
        "[" COMMSEC "]", "RdcUsbOldComm=+comm.drv=COMM.DRV", NULL
    };
    static const char *const named[] = {
        "[boot]", "comm.drv=" COMMDRV,
        "[drivers]", "port=C:\\WINDOWS\\SYSTEM\\" COMMDRV,
        "[" COMMSEC "]", "RdcUsbOldComm=+comm.drv=COMM.DRV", NULL
    };
    static const char *const other_drive[] = {
        "[boot]", "comm.drv=" COMMDRV,
        "[drivers]", "port=\"D:\\WINDOWS\\SYSTEM\\" COMMDRV ".\" /arg",
        "[" COMMSEC "]", "RdcUsbOldComm=+comm.drv=COMM.DRV", NULL
    };
    static const char *const unresolved[] = {
        "[boot]", "comm.drv=" COMMDRV,
        "[drivers]", "port=Z:\\WINDOWS\\SYSTEM\\" COMMDRV ".",
        "[" COMMSEC "]", "RdcUsbOldComm=+comm.drv=COMM.DRV", NULL
    };
    static const char *const unrelated_relative[] = {
        "[boot]", "comm.drv=" COMMDRV,
        "[drivers]", "other=D:OEMCOMM.DRV",
        "[" COMMSEC "]", "RdcUsbOldComm=+comm.drv=COMM.DRV", NULL
    };
    static const char *const kept[] = {
        "[boot]", "comm.drv=COMM.DRV",
        "[drivers]", "port=C:\\WINDOWS\\SYSTEM\\" COMMDRV,
        "[" COMMSEC "]", "RdcUsbOldComm=+comm.drv=COMM.DRV", NULL
    };
    static const char *const *const accepted[] = { absent, noboot, other_section };
    static const char *const *const refused[] = { custom, foreign, relative, root_relative, duplicate, duplicate_key };
    TEXT *t;
    unsigned i;
    int before;

    comm_fullpath = comm_dos_path;
    check(tx_name_ok("C:\\WINDOWS\\SYSTEM\\" COMMDRV), "driver is a journal destination", comm_case);
    check(tx_name_ok("C:\\WINDOWS\\SYSTEM\\" COMMHELP), "helper is a journal destination", comm_case);
    t = comm_text(stock);
    check(comm_install(t, comm_win, 0) == 1, "save the whole line", comm_case);
    strcpy(t->l[4], "shell=new.exe");
    check(sys_remove(t, comm_win) == 0 && comm_restored && comm_finish(t, comm_win) == 0 &&
          lines_are(t, updated, comm_case), "restore the exact line alongside the user's edit", comm_case);
    t_free(t);

    for (i = 0; i < sizeof(accepted) / sizeof(accepted[0]); i++) {
        t = comm_text(accepted[i]);
        check(comm_install(t, comm_win, 0) == 1 && sys_remove(t, comm_win) == 0 &&
              comm_restored && comm_finish(t, comm_win) == 0 && lines_are(t, accepted[i], comm_case),
              i == 2 ? "key in another section is left alone" : "restore absence exactly", comm_case);
        t_free(t);
    }

    for (i = 0; i < sizeof(refused) / sizeof(refused[0]); i++) {
        t = comm_text(refused[i]);
        before = warnings;
        check(comm_install(t, comm_win, 0) == 0 && warnings == before + 1 &&
              lines_are(t, refused[i], comm_case),
              i < 2 ? "foreign driver is reported and kept" : "ambiguous selection is kept", comm_case);
        t_free(t);
    }
    t = comm_text(stock);
    check(comm_install(t, comm_win, 1) == 0 && lines_are(t, stock, comm_case),
          "a pre-existing copy is kept without an installation record", comm_case);
    check(comm_install(t, comm_win, 0) == 1, "setup before a later selection", comm_case);
    strcpy(t->l[3], "comm.drv=OEMCOMM.DRV");
    check(sys_remove(t, comm_win) == 0 && comm_restored && comm_finish(t, comm_win) == 0 &&
          lines_are(t, manual, comm_case), "a later selection is kept", comm_case);
    t_free(t);
    t = comm_text(explicit_stock);
    check(comm_install(t, comm_win, 0) == 1, "stock absolute path is accepted", comm_case);
    t_free(t);
    t = comm_text(dotted_stock);
    check(comm_install(t, comm_win, 0) == 1, "stock name with a trailing dot is accepted", comm_case);
    t_free(t);
    t = comm_text(aliased_stock);
    check(comm_install(t, comm_win, 0) == 1, "stock path with a DOS alias is accepted", comm_case);
    t_free(t);
    t = comm_text(alias);
    check(sys_remove(t, comm_win) == 0 && comm_restored && !strcmp(t->l[1], "comm.drv=COMM.DRV"),
          "an owned explicit RDC path restores the original selection", comm_case);
    t_free(t);
    t = comm_text(named);
    check(sys_remove(t, comm_win) == 0 && !comm_restored &&
          comm_finish(t, comm_win) == 0 && lines_are(t, kept, comm_case),
          "another section's reference keeps the owned driver", comm_case);
    t_free(t);
    un_reset();
    t = comm_text(other_drive);
    check(sys_remove(t, comm_win) == 0 && comm_restored &&
          comm_referenced(t, comm_win, "D:\\WINDOWS") &&
          comm_finish(t, comm_win) == 0 && ini_sec(t, COMMSEC) < 0,
          "another drive's explicit reference leaves this copy free for removal", comm_case);
    t_free(t);
    t = comm_text(unresolved);
    check(sys_remove(t, comm_win) == 0 && !comm_restored &&
          comm_finish(t, comm_win) == 0 && ini_sec(t, COMMSEC) >= 0,
          "an unresolved reference keeps the file and ownership record", comm_case);
    t_free(t);

    t = comm_text(unrelated_relative);
    check(sys_remove(t, comm_win) == 0 && comm_restored &&
          comm_finish(t, comm_win) == 0 && ini_sec(t, COMMSEC) < 0 &&
          !strcmp(t->l[3], "other=D:OEMCOMM.DRV"),
          "an unrelated drive-relative name leaves the owned driver free for removal", comm_case);
    t_free(t);
    comm_disk_cases();
    comm_fullpath = NULL;
}


#define INI_SAMPLE "[RdcUsb]\r\n\r\n; First setting\r\n;First=1\r\n" \
                   "\r\n; Second setting\r\n;Second=2\r\n"

/* FreeDOS 1.4's stock FDCONFIG.SYS, cut to the lines that decide the place. */
#define FD_HEAD "!LASTDRIVE=Z\r\nMENUDEFAULT=2,5\r\nMENU 1 - one\r\nMENU 5 - none\r\n123?DOS=HIGH\r\n" \
    "1?DEVICE=C:\\FreeDOS\\BIN\\JEMMEX.EXE NOEMS\r\n34?DEVICE=C:\\FreeDOS\\BIN\\HIMEMX.EXE\r\n" \
    "3?DEVICE=C:\\FreeDOS\\BIN\\JEMM386.EXE\r\n"
#define FD_TAIL "\r\n345?SHELL=C:\\FreeDOS\\BIN\\COMMAND.COM /P=C:\\FDAUTO.BAT\r\n"
#define FD_LINE "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS /COM:1\r\n"

static TEXT *fd_text(const char *name, const char *data)
{
    char p[260];
    TEXT *t = t_new();
    wfile(name, data);
    wpath(p, name);
    check(!t_load(t, p), "read the fixture", "FreeDOS");
    return t;
}

static void freedos_cases(void)
{
    static const struct {
        const char *what;
        int fdos, config, fdconfig;
        const char *want;
    } picks[] = {
        { "FreeDOS with both files takes FDCONFIG.SYS", 1, 1, 1, "FDCONFIG.SYS" },
        { "FreeDOS with CONFIG.SYS alone takes it", 1, 1, 0, "CONFIG.SYS" },
        { "FreeDOS with FDCONFIG.SYS alone takes it", 1, 0, 1, "FDCONFIG.SYS" },
        { "MS-DOS with both files takes CONFIG.SYS", 0, 1, 1, "CONFIG.SYS" },
        { "MS-DOS with a stray FDCONFIG.SYS takes CONFIG.SYS", 0, 0, 1, "CONFIG.SYS" },
    };
    const char *scenario = "FreeDOS";
    char cfg[PMAX], fd[PMAX], want[PMAX], clean[PMAX], windows[PMAX];
    char program[] = "RDCUINS.EXE", nowin[] = "/NOWIN", tail[LMAX], dir[PMAX];
    char *argv[3];
    TEXT *t, *old;
    unsigned i;
    int r;

    wpath(cfg, "CONFIG.SYS");
    wpath(fd, "FDCONFIG.SYS");
    wpath(clean, "clean");
    wpath(windows, "windows");
    strcpy(clean, setup_journal);       /* later sections use the journal named before */
    for (i = 0; i < sizeof(picks) / sizeof(picks[0]); i++) {
        wremove("CONFIG.SYS");
        wremove("FDCONFIG.SYS");
        if (picks[i].config)
            wfile("CONFIG.SYS", HIMEM_LINE);
        if (picks[i].fdconfig)
            wfile("FDCONFIG.SYS", HIMEM_LINE);
        wpath(setup_journal, "RDCUTX.LOG");
        setup_fdos = picks[i].fdos;
        setup_cfg[0] = 0;
        setup_int24 = setup_dos_prompt;
        argv[0] = program;
        argv[1] = nowin;
        argv[2] = NULL;
        r = test_setup_main(2, argv);
        wpath(want, picks[i].want);
        check(!r && !strcmp(setup_cfg, want), "Setup writes the file DOS reads", picks[i].what);
    }
    setup_fdos = 0;
    wremove("CONFIG.SYS");
    wremove("FDCONFIG.SYS");

    t = fd_text("FD.SYS", "DEVICE=C:\\DOS\\HIMEM.SYS\r\n;EVICE=C:\\RDCUSB\\RDCUDOX.SYS\r\n ;evicehigh = c:\\rdcusb\\rdcucd.sys /D:RDCUCD01\r\n"
                ";EVICE=C:\\OTHER\\RDCUDOX.SYS\r\n;DEVICE=C:\\RDCUSB\\RDCUDOX.SYS\r\n;ASTDRIVE=Z\r\n;ASTDRIVE=Y\r\n");
    check(cfg_add(t, "C:\\RDCUSB", NULL) == 0, "a file whose lines were turned off takes the line", scenario);
    old = fd_text("WANT.SYS", "DEVICE=C:\\DOS\\HIMEM.SYS\r\nDEVICE=C:\\RDCUSB\\RDCUDOS.SYS\r\n;EVICE=C:\\OTHER\\RDCUDOX.SYS\r\n"
                  ";DEVICE=C:\\RDCUSB\\RDCUDOX.SYS\r\n;ASTDRIVE=Y\r\n");
    for (r = 0, i = 0; i < t->n; i++)
        r += dev_line(t->l[i], SYSFILE, NULL, NULL);
    check(t->n == old->n && r == 1, "and the lines turned off are gone, no other", scenario);
    t_free(old);
    t_free(t);

    cfg_name = "FDCONFIG.SYS";
    cfg_fdos = 1;
    t = fd_text("FD.SYS", FD_HEAD FD_TAIL);
    check(cfg_add(t, "C:\\RDCUSB", "/COM:1") == 0, "a stock menu file takes the line", scenario);
    old = fd_text("WANT.SYS", FD_HEAD FD_LINE FD_TAIL);
    check(t_sum(t) == t_sum(old), "the plain line goes after the last XMS or EMM driver", scenario);
    check(cfg_lastdrive(t) == 'Z', "!LASTDRIVE is a LASTDRIVE line", scenario);
    check(cfg_add(t, "C:\\RDCUSB", NULL) == 1 && t_sum(t) == t_sum(old),
          "a second run replaces its own line and keeps its switches", scenario);
    dir[0] = 0;
    check(cfg_del(t, dir, 'C') == 1, "the uninstaller finds one line", scenario);
    t_free(old);
    old = fd_text("WANT.SYS", FD_HEAD FD_TAIL);
    check(t_sum(t) == t_sum(old), "the uninstaller takes out exactly that line", scenario);
    t_free(t);

    t = fd_text("FD.SYS", FD_HEAD "12?DEVICE=C:\\RDCUSB\\RDCUDOS.SYS\r\n" FD_TAIL);
    r = (int)t_sum(t);
    check(cfg_add(t, "C:\\RDCUSB", NULL) == CFG_NOPLACE && r == (int)t_sum(t),
          "a numbered line of the driver is left, and nothing is written", scenario);
    t_free(t);
    t = fd_text("FD.SYS", FD_HEAD "12?DEVICE C:\\RDCUSB\\RDCUDOS.SYS /COM:1\r\n" FD_TAIL);
    r = (int)t_sum(t);
    check(cfg_add(t, "C:\\RDCUSB", NULL) == CFG_NOPLACE && r == (int)t_sum(t),
          "a numbered line without = is read", scenario);
    t_free(t);
    t = fd_text("FD.SYS", FD_LINE "12?DEVICE C:\\RDCUSB\\RDCUCD.SYS/N:2\r\n");
    r = (int)t_sum(t);
    check(cfg_cd(t, "C:\\RDCUSB") == 0 && r == (int)t_sum(t),
          "a numbered CD line without = gets no second one", scenario);
    t_free(t);
    t = fd_text("FD.SYS", FD_LINE "12?INSTALL=C:\\RDCUSB\\RDCUCD.SYS\r\n");
    check(cfg_cd(t, "C:\\RDCUSB") == 0 && t->n == 3,
          "an INSTALL line loads no driver", scenario);
    t_free(t);
    t = fd_text("FD.SYS", "34?DEVICE=C:\\FreeDOS\\BIN\\JEMM386.EXE\r\n" FD_TAIL);
    r = (int)t_sum(t);
    check(cfg_add(t, "C:\\RDCUSB", NULL) == CFG_NOXMS && r == (int)t_sum(t),
          "no XMS driver in any choice writes nothing", scenario);
    t_free(t);
    t = fd_text("FD.SYS", "!DEVICE=C:\\FreeDOS\\BIN\\HIMEMX.EXE\r\nDEVICE?=C:\\X.SYS\r\n");
    check(cfg_add(t, "C:\\RDCUSB", "/COM:1") == 0, "! and ? lines are read", scenario);
    t_free(old);
    old = fd_text("WANT.SYS", "!DEVICE=C:\\FreeDOS\\BIN\\HIMEMX.EXE\r\nDEVICE?=C:\\X.SYS\r\n" FD_LINE);
    check(t_sum(t) == t_sum(old), "the line goes after the later DEVICE? line", scenario);
    t_free(t);

    t = fd_text("FD.SYS", FD_LINE);
    t_free(old);
    old = fd_text("OLD.SYS", "DEVICE=C:\\RDCUSB\\RDCUCD.SYS /N:2\r\n");
    cfg_cd_carry(old);
    check(cfg_cd(t, "C:\\RDCUSB") == 0, "a first CD line in FDCONFIG.SYS", scenario);
    t_free(old);
    old = fd_text("WANT.SYS", FD_LINE "DEVICE=C:\\RDCUSB\\RDCUCD.SYS /N:2\r\n");
    check(t_sum(t) == t_sum(old), "the CD line keeps the switches of CONFIG.SYS's", scenario);
    cfg_cd_carry(NULL);
    t_free(t);
    t = fd_text("FD.SYS", FD_LINE "2?DEVICE=C:\\RDCUSB\\RDCUCD.SYS\r\n");
    r = (int)t_sum(t);
    check(cfg_cd(t, "C:\\RDCUSB") == 0 && r == (int)t_sum(t),
          "a numbered CD line gets no second one", scenario);
    t_free(t);
    t = fd_text("FD.SYS", "1?LASTDRIVE=E\r\n2?LASTDRIVE=Z\r\n");
    check(cfg_lastdrive(t) == 'E', "the smallest LASTDRIVE of the menu counts", scenario);
    t_free(t);

    /* record 0048, section 10.4: each line's own /WINVXD: is kept, none taken from the switches */
    t_free(old);
    old = fd_text("WANT.SYS", HIMEM_LINE "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS /WINVXD:031 /COM:1\r\n");
    t = fd_text("FD.SYS", HIMEM_LINE "DEVICE=C:\\OLD\\RDCUDOS.SYS /WINVXD:031\r\n");
    check(cfg_vxd(t, "C:\\RDCUSB", 1) == 1, "the plan's selector is read", scenario);
    check(cfg_add(t, "C:\\RDCUSB", "/WINVXD:0 /COM:1") == 1 && t_sum(t) == t_sum(old),
          "a second run keeps the line's selector", scenario);
    t_free(t);
    t = fd_text("OLD.SYS", "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS /WINVXD:031 /R:3\r\n");
    cfg_cd_carry(t);
    t_free(t);
    t = fd_text("FD.SYS", HIMEM_LINE);
    check(cfg_add(t, "C:\\RDCUSB", "/COM:1") == 0 && t_sum(t) == t_sum(old),
          "the selector of CONFIG.SYS's line goes on", scenario);
    t_free(t);
    t = fd_text("FD.SYS", HIMEM_LINE "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS\r\n");
    check(cfg_add(t, "C:\\RDCUSB", "/COM:1") == 1 && !strstr(t->l[1], "/WINVXD"),
          "a line of FDCONFIG.SYS with none takes none from CONFIG.SYS", scenario);
    t_free(t);
    cfg_cd_carry(NULL);

    cfg_fdos = 0;
    cfg_name = "CONFIG.SYS";
    t = fd_text("OLD.SYS", "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS /COM:1\r\n");
    tail[0] = 0;
    check(cfg_tail(t, tail) && !strcmp(tail, "/COM:1"),
          "the switches of an earlier install in CONFIG.SYS are read", scenario);
    t_free(t);
    t_free(old);
    check(tx_name_ok("C:\\FDAUTO.BAT") && tx_name_ok("C:\\FDAUTO.RDU") && tx_name_ok("C:\\FDCONFIG.SYS"),
          "the journal takes FreeDOS's files", scenario);
    wremove("FD.SYS");
    wremove("WANT.SYS");
    wremove("OLD.SYS");
    strcpy(setup_journal, clean);
}

static void dos_ini_cases(void)
{
    static const char original[] = "; user\r\n[RdcUsb]\r\n;First=1\r\nThird=8\r\n[Other]\r\nFirst=8\r\n\032";
    char live[260], jn[260], template[260], bak[260], note[260];
    char tail[80] = " /r:7/RTC:C  /future /NOUHCI /NOXHCI";
    char *args[] = { "RDCUINS.EXE", "/NOWIN", "/SET:RdcUsbUsb3Hubs=0", "/SET:rdcusbdospointerspeed=0x96", "/O", "/R:7", NULL };
    TEXT *sample = t_new(), *t = t_new(), *pairs = t_new();
    int r, written = 0;

    wpath(live, DOSINI);
    wpath(bak, "RDCUSBD.RDU");
    wpath(jn, "INISET.LOG");
    wpath(template, "SAMPLE.INI");
    wfile("SAMPLE.INI", INI_SAMPLE);
    check(ini_load(sample, template) == 0, "load template", "DOS INI");
    check(ini_save(jn, live, sample, 0) == 0 && file_bytes_are(live, INI_SAMPLE),
          "create from template", "DOS INI");
    check(f_there(live) && rfile(DOSINILOG)[0], "record the written hash", "DOS INI");
    check(ini_restore(jn, live, 0) == 0 && !f_there(live), "remove unchanged new file", "DOS INI");
    ed_copy = ocopy;
    check(ini_save(jn, live, sample, 0) == 0 && ini_load(t, live) == 0 &&
          ini_set_key(t, sample, "First", "5", NULL) == 0 && ini_save(jn, live, t, 1) == 0 && !f_there(bak),
          "a rewrite of our own unchanged file keeps no original", "DOS INI");
    check(ini_restore(jn, live, 0) == 0 && !f_there(live), "remove the rewritten new file", "DOS INI");
    wpath(note, DOSINILOG);
    check(ini_save(jn, live, sample, 0) == 0, "create again", "DOS INI");
    wremove(DOSINI);
    check(f_there(note) && ini_restore(jn, live, 0) == 0 && !f_there(note),
          "a second try removes the note left alone", "DOS INI");
    t_free(t);
    t = t_new();

    wfile(DOSINI, original);
    check(ini_load(t, live) == 0 && ini_set_key(t, sample, "fIrSt", "5", NULL) == 0,
          "set commented key", "DOS INI");
    ed_copy = ocopy;
    chmod(live, S_IREAD);
    check(ini_save(jn, live, t, 1) < 0 && file_bytes_are(live, original) && !f_there(bak),
          "refuse read-only file", "DOS INI");
    chmod(live, S_IREAD | S_IWRITE);
    check(ini_save(jn, live, t, 1) == 0 &&
          file_bytes_are(live, "; user\r\n[RdcUsb]\r\nFirst=5\r\nThird=8\r\n[Other]\r\nFirst=8\r\n\032"),
          "uncomment in place and retain CR LF and Ctrl+Z", "DOS INI");
    check(ini_set_key(t, sample, "Second", "0x2", NULL) == 0 && ini_save(jn, live, t, 1) == 0 &&
          file_bytes_are(live, "; user\r\n[RdcUsb]\r\nFirst=5\r\n;Second=0x2\r\nThird=8\r\n[Other]\r\nFirst=8\r\n\032"),
          "insert default at template position", "DOS INI");
    check(file_bytes_are(bak, original), "keep first backup once", "DOS INI");
    wfile(DOSINI, "user's newer edit");
    check(ini_restore(jn, live, 0) == 0 && file_bytes_are(live, "user's newer edit") &&
          file_bytes_are(bak, original), "uninstall keeps a changed file", "DOS INI");
    check(ini_save(jn, live, t, 1) == 0 && ini_restore(jn, live, 0) == 0 &&
          file_bytes_are(live, original) && !f_there(bak),
          "uninstall restores exact backup on hash match", "DOS INI");

    t_free(t);
    t = t_new();
    wfile(DOSINI, "; before\n[RdcUsb]\nFirst=4\nfirst = 6 ; keep\n[Other]\nFirst=9\n\032");
    check(ini_load(t, live) == 0 && ini_add_blocks(t, sample) == 0 &&
          ini_save(jn, live, t, 1) == 0 &&
          file_bytes_are(live, "; before\n[RdcUsb]\nFirst=4\nfirst = 6 ; keep\n"
                               "\n; Second setting\n;Second=2\n[Other]\nFirst=9\n\032"),
          "upgrade adds only the missing block with LF", "DOS INI");
    check(ini_move_switches(tail, dos_switches, pairs, 0) == 4 &&
          pairs->n == 3 && !strcmp(pairs->l[2], "RdcUsbDisableControllers=9"),
          "split keyed switches and combine controller masks", "DOS INI");
    rtrim(tail);
    check(!strcmp(skipws(tail), "/future"), "keep unknown DEVICE switch", "DOS INI");
    check(ini_apply_pair(t, sample, "First=7", NULL) == 1 &&
          ini_apply_pair(t, sample, "Second=3", NULL) == 0 && ini_save(jn, live, t, 1) == 0 &&
          file_bytes_are(live, "; before\n[RdcUsb]\n;First=4\nfirst = 7 ; keep\n"
                               "\n; Second setting\nSecond=3\n[Other]\nFirst=9\n\032"),
          "migrate switches and comment earlier duplicate", "DOS INI");
    check(!ini_set_key(t, sample, "First", "1", &written) && written == 1 &&
          !ini_set_key(t, sample, "First", "0x1", &written) && written == 1 &&
          !ini_save(jn, live, t, 1) &&
          file_bytes_are(live, "; before\n[RdcUsb]\n;First=4\n;first = 1 ; keep\n"
                               "\n; Second setting\nSecond=3\n[Other]\nFirst=9\n\032"),
          "comment the active default and keep other bytes", "DOS INI");
    {
        static const struct { const char *line; int replace; const char *irq, *rtc; } order[] = {
            { "/IRQ /POLL", 0, "0", NULL },
            { "/POLL /IRQ", 0, "0", NULL },
            { "/RTC /NORTC", 0, NULL, "1" },
            { "/NORTC /RTC:C", 0, NULL, "2" },
            { "/POLL /NORTC", 0, "0", "0" },
            /* the switches from the sixth byte on are Setup's own, which replace */
            { "/POLL /IRQ", 6, "1", NULL },
            { "/RTC  /NORTC", 6, NULL, "0" },
            { "/NORTC -RTC", 0, NULL, "0" },
            { "/POLL -IRQ", 6, "0", NULL },
        };
        unsigned k;

        for (k = 0; k < sizeof(order) / sizeof(order[0]); k++) {
            TEXT *q = t_new();
            char line[40];
            const char *irq = NULL, *rtc = NULL;
            int j;

            strcpy(line, order[k].line);
            ini_move_switches(line, dos_switches, q, order[k].replace);
            for (j = 0; j < q->n; j++) {
                if (!strncmp(q->l[j], "RdcUsbUseInterrupts=", 20))
                    irq = q->l[j] + 20;
                if (!strncmp(q->l[j], "RdcUsbDosRtc=", 13))
                    rtc = q->l[j] + 13;
            }
            check((order[k].irq ? irq && !strcmp(irq, order[k].irq) : !irq) &&
                  (order[k].rtc ? rtc && !strcmp(rtc, order[k].rtc) : !rtc),
                  order[k].line, "the DOS interrupt and RTC switches");
            t_free(q);
        }
    }
    wremove("CONFIG.SYS");
    wremove("FDCONFIG.SYS");
    wfile("CONFIG.SYS", HIMEM_LINE);
    wpath(setup_journal, "INIMODEL.LOG");
    r = test_setup_main(6, args);
    wremove("INIMODEL.LOG");
    check(r == 0 && set_count == 2 && !strcmp(set_args[0], "RdcUsbUsb3Hubs=0") &&
          !strcmp(set_args[1], "rdcusbdospointerspeed=0x96"),
          "repeated SET includes a key without a switch and preserves its value", "DOS INI");
    {
        static const struct {
            char *argument;
            const char *check_name;
        } invalid[] = {
            { "/SET:RdcUsbDosPointerSped=150", "refuse an unknown SET key" },
            { "/SET:RdcUsbMaxPciBus=2", "refuse an answered SET key" },
            { "/SET:RdcUsbTestEject=1", "refuse a test-only SET key" },
            { "/SET:RdcUsbDosPointerSpeed=401", "refuse an out-of-range SET value" },
            { "/SET:RdcUsbDosControllers=00:20.0", "refuse a bad SET list" },
            { "/SET:RdcUsbDosNoHid=0", "refuse SET flag zero" },
            { "/SET:RdcUsbStorageMaxTransferKB=0x100000000", "refuse a bad SET number" },
            { "/SET:RdcUsbDosWinVxd=29", "refuse an unsupported SET choice" },
            { "/SET:RdcUsbDisableControllers=16", "refuse an unsupported SET mask" }
        };
        unsigned i;
        for (i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
            char *bad_args[] = { "RDCUINS.EXE", "/NOWIN",
                                 "/SET:RdcUsbDosPointerSpeed=150", NULL, NULL };
            bad_args[3] = invalid[i].argument;
            setup_installs = setup_recover_calls = 0;
            r = test_setup_main(4, bad_args);
            check(r != 0 && !setup_installs && !setup_recover_calls &&
                  !f_there(setup_journal), invalid[i].check_name, "DOS INI");
        }
    }
    wremove("CONFIG.SYS");
    wremove("SAMPLE.INI");
    wremove(DOSINI);
    wremove(DOSINILOG);
    wremove("RDCUSBD.RDU");
    t_free(sample);
    t_free(t);
    t_free(pairs);
}

#define LIST8 "0:0.0,0:1.0,0:2.0,0:3.0,0:4.0,0:5.0,0:6.0,0:7.0"
#define LIST16 LIST8 "," LIST8
#define SETUP_BASE "[RdcUsb]\r\n;RdcUsbDosReserveDrives=2\r\n" \
                   ";RdcUsbDosPoolKB=3840\r\n;RdcUsbDosPointerSpeed=100\r\n"

static void setup_ini_input(const char *ini, const char *config)
{
    if (ini)
        wfile("SETDST\\" DOSINI, ini);
    else
        wremove("SETDST\\" DOSINI);
    wfile("CONFIG.SYS", config);
    wremove("CONFIG.RDU");
    wremove("SETDST\\RDCUSBD.RDU");
    wremove("SETDST\\" DOSINILOG);
}

static void setup_ini_snapshot(const char *name)
{
    char src[PMAX], dst[PMAX], file[48];
    wpath(src, "SETDST\\" DOSINI);
    sprintf(file, "setup-%s.ini", name);
    wpath(dst, file);
    wremove(file);
    check(!ocopy(src, dst), "save Setup INI bytes for INIT", name);
    wpath(src, "CONFIG.SYS");
    sprintf(file, "setup-%s.cfg", name);
    wpath(dst, file);
    wremove(file);
    check(!ocopy(src, dst), "save the matching DEVICE switches for INIT", name);
}

static int setup_ini_has(const char *path, const char *line)
{
    TEXT *t = t_new();
    int i, found = 0;
    if (!t_load(t, path))
        for (i = 0; i < t->n; i++)
            if (!strcmp(t->l[i], line))
                found = 1;
    t_free(t);
    return found;
}

static int setup_config_name(const char *path)
{
    const char *file = base(path);
    return !strncmp(path, wd, strlen(wd)) &&
           (!strcmp(file, DOSINI) || !strcmp(file, DOSINILOG) ||
            !strcmp(file, "RDCUSBD.RDU") || !strcmp(file, "CONFIG.RDU") ||
            !strcmp(file, "CONFIG.SYS"));
}

static void setup_dos_cases(void)
{
    static const char oldcfg[] = HIMEM_LINE "DEVICE=C:\\SETDST\\RDCUDOS.SYS /R:6\r\n";
    static const char odd[] = "\357\273\277 [rDcUsB] \t\r\n"
        ";RdcUsbDosReserveDrives=2\r\n[RdcUsb] junk\r\n"
        ";RdcUsbDosPointerSpeed=100\r\n[ RdcUsb ]\r\nRdcUsbDosReserveDrives=15\r\n";
    /* the selector stays the configuration's own: from its earlier line, never from /O */
    static const char legacy[] = "/R:0 /POOL:0x1000 /XFERPOOL:128x /COM:01";
    static const char lists[] = "/HC:" LIST8 " /HC:" LIST8 " /NOHC:" LIST8 " /NOHC:" LIST8;
    static const char over[] = "/HC:00:0.0,0:1.0,0:2.0,0:3.0,0:4.0,0:5.0,0:6.0,0:7.0"
        " /HC:" LIST8 " /NOHC:" LIST8 " /NOHC:" LIST8 ",0:8.0";
    char src[PMAX], dir[PMAX], cfg[PMAX], ini[PMAX], j[PMAX], tmp[PMAX + 4], hash[80];
    char *big;
    const char *tail;
    int i, last, letter, ret, named;
    TEXT *boot;
    TEXT *aut;

    wpath(src, "SETSRC");
    wpath(dir, "SETDST");
    MKDIR(src);
    MKDIR(dir);
    wpath(cfg, "CONFIG.SYS");
    wpath(ini, "SETDST\\" DOSINI);
    wpath(j, "SETUP.LOG");
    wfile("SETSRC\\" DOSINI, SETUP_BASE);
    set_count = 0;
    ed_copy = ocopy;

    setup_ini_input(NULL, HIMEM_LINE);
    ret = setup_ini(j, src, dir, "/R:8 /NOHID", cfg, 1);
    letter = setup_cd_letter(2, 0, &last);
    aut = t_new();
    check(!ret && cd_on && letter == 'K' && last == 'J' &&
          !aut_add(aut, "C:\\DOS\\MSCDEX.EXE", letter, &i) &&
          strstr(aut->l[0], "/L:K") && !strstr(rfile("CONFIG.SYS"), "/R:"),
          "fresh MSCDEX skips eight migrated reserved drives", "Setup DOS");
    t_free(aut);
    setup_ini_snapshot("fresh");

    {
        char *settings[] = { "RdcUsbUsb3Hubs=0", "rdcusbdospointerspeed=0x96",
                             "RdcUsbStorageMaxTransferKB=0xffffffff",
                             "RdcUsbDosRtc=2", "RdcUsbDisableControllers=0xf",
                             "RdcUsbDosControllers=" LIST16, NULL };
        set_args = settings;
        set_count = 6;
        check(!setup_ini(j, src, dir, NULL, cfg, 0) &&
              setup_ini_has(ini, "RdcUsbUsb3Hubs=0") &&
              setup_ini_has(ini, "RdcUsbDosPointerSpeed=0x96") &&
              setup_ini_has(ini, "RdcUsbStorageMaxTransferKB=0xffffffff") &&
              setup_ini_has(ini, "RdcUsbDosRtc=2") &&
              setup_ini_has(ini, "RdcUsbDisableControllers=0xf") &&
              setup_ini_has(ini, "RdcUsbDosControllers=" LIST16),
              "write accepted SET values", "Setup DOS");
        set_count = 0;
    }

    /* what the settings file says once written is what the group and the driver go by: a
       /SET: wins over the choice and over a switch after /O */
    {
        static char on[] = "RdcUsbDosNoCamera=0", *settings[] = { on, NULL };
        char **was = set_args;
        parts_set = 1;
        parts_mask = 0;
        set_args = settings;
        set_count = 1;
        setup_ini_input(SETUP_BASE, HIMEM_LINE);
        check(!setup_ini(j, src, dir, "/NOCAM", cfg, 0) && parts_known && (parts_final & PART_CAM),
              "/SET: brings the cameras back over the choice and /NOCAM", "Setup DOS");
        set_count = 0;
        setup_ini_input(SETUP_BASE, HIMEM_LINE);
        check(!setup_ini(j, src, dir, NULL, cfg, 0) && !(parts_final & PART_CAM),
              "no camera part chosen: the file leaves the cameras out", "Setup DOS");
        /* a file that is not text keeps no choice: the line's own switches still count */
        parts_set = 0;
        {
            unsigned before = parts_before;
            parts_before = PART_CAM | PART_SND;
            setup_ini_input("[RdcUsb]\r\n\032junk\r\n", HIMEM_LINE);
            parts_before = PART_SND;
            check(!setup_ini(j, src, dir, NULL, cfg, 0) && (parts_final & PART_CAM),
                  "a settings file that is not text: the cameras count as there",
                  "Setup DOS");
            parts_before = before;
            snd_ini_unread = 0;
        }
        set_count = 0;
        {
        /* the choice is what the file says already, so Setup leaves its value */
        unsigned before = parts_before;
        parts_before = PART_ALL & ~PART_CAM;
        setup_ini_input("[RdcUsb]\r\nRdcUsbDosNoCamera=2\r\n", HIMEM_LINE);
        check(!setup_ini(j, src, dir, NULL, cfg, 0) && (parts_final & PART_CAM),
              "a value the driver refuses leaves the cameras on", "Setup DOS");
        setup_ini_input("[RdcUsb]\r\nRdcUsbDosNoCamera=1\r\n", HIMEM_LINE);
        check(!setup_ini(j, src, dir, NULL, cfg, 0) && !(parts_final & PART_CAM),
              "the file the driver reads leaves the cameras out", "Setup DOS");
        parts_before = before;
        }
        parts_known = 0;
        set_args = was;
    }

    setup_ini_input(SETUP_BASE, oldcfg);
    ret = setup_ini(j, src, dir, "/R:9", cfg, 1);
    letter = setup_cd_letter(2, 3, &last);
    aut = t_new();
    check(!ret && cd_on && letter == 'L' && last == 'K' &&
          !aut_add(aut, "C:\\DOS\\MSCDEX.EXE", letter, &i) && strstr(aut->l[0], "/L:L"),
          "upgrade MSCDEX uses nine next-boot slots with three loaded", "Setup DOS");
    t_free(aut);
    setup_ini_snapshot("upgrade");

    /* SETUP.EXE in Windows: the loaded driver's nine units are block devices of DOS's already */
    reserve_drives = 0;
    check(setup_cd_from(0, 0, 0, 0, 2, &last) == 'E' && last == 'D',
          "in the window, a new installation: the letters after DOS's block devices", "Setup DOS");
    check(setup_cd_from(1, 2, 3, 0, 5, &last) == 'F' && last == 'E',
          "in the window, an update: the loaded driver's own units are counted once", "Setup DOS");
    check(setup_cd_from(1, 3, 2, 0, 7, &last) == 'H' && last == 'G',
          "an update: the units of a disk driver loaded after the driver are counted", "Setup DOS");
    check(setup_cd_from(1, 3, 2, 0, 5, &last) == 'F' && last == 'E',
          "an update: no driver after it, no unit more", "Setup DOS");
    check(setup_cd_from(1, 3, 2, 0, 2, &last) == 'F', "an update, fewer block devices than the driver's: from its own", "Setup DOS");
    check(!setup_cd_from(1, 3, 2, 0, -1, &last) && last == 'E', "an update, block devices not known: no letter", "Setup DOS");
    reserve_drives = 2;
    check(!setup_cd_from(1, 3, 4, 2, -1, &last) && last == 'G', "... and the units of fixed disks among those taken", "Setup DOS");
    reserve_drives = 0;
    check(setup_cd_from(-1, 0, 0, 0, 5, &last) == 'G' && last == 'F',
          "a driver that is there and does not answer: its units are counted once", "Setup DOS");
    check(!setup_cd_from(-1, 0, 0, 0, -1, &last), "neither known: no letter", "Setup DOS");
    reserve_drives = 4;
    check(setup_cd_from(1, 3, 2, 0, 7, &last) == 'J' && last == 'I',
          "an update that reserves more: those after the driver on top", "Setup DOS");
    check(setup_cd_from(-1, 0, 0, 0, 5, &last) == 'I' && last == 'H',
          "no answer, and a number set: past both, and an /L: before it is told of", "Setup DOS");
    reserve_drives = 2;
    check(setup_cd_from(1, 3, 2, 1, 6, &last) == 'H' && last == 'G',
          "an update that reserves more beside a fixed disk's unit and a later driver's", "Setup DOS");
    check(setup_cd_from(1, 3, 4, 2, 8, &last) == 'I' && last == 'H',
          "an update: the units of disks that are not removable are kept beside the number set", "Setup DOS");
    check(setup_cd_from(1, 3, 4, -1, 8, &last) == 'J' && last == 'I',
          "an update, those units not known: all but one may be", "Setup DOS");
    check(setup_cd_from(1, 3, 0, -1, 3, &last) == 'F' && last == 'E',
          "an update, a driver with no unit now: the number set", "Setup DOS");
    reserve_drives = 10;
    check(setup_cd_from(1, 3, 12, 10, 15, &last) == 'T' && setup_cd_from(1, 3, 12, -1, 15, &last) == 'T' && last == 'S',
          "an update: the driver has sixteen units at most", "Setup DOS");
    reserve_drives = 1;
    check(setup_cd_from(-1, 0, 0, 0, 4, &last) == 'E' && last == 'D',
          "no answer, and one unit set: not a letter that is taken", "Setup DOS");
    reserve_drives = 0;
    check(!setup_cd_from(0, 0, 0, 0, -1, &last), "in the window, block devices not known: no letter", "Setup DOS");
    {
        static const char *const other[] = { "C:\\DOS\\MSCDEX.EXE /D:MSCD001 /L:F", NULL };
        aut = text_of(other);
    }
    setup_cd_from(1, 2, 3, 0, 5, &last);
    check(!aut_add(aut, "C:\\DOS\\MSCDEX.EXE", 'F', &i) && i == 'F' && i > last,
          "in the window, an update with another CD drive's line: its /L:F is no reserved letter", "Setup DOS");
    t_free(aut);
    reserve_drives = 9;

    setup_ini_input(SETUP_BASE, HIMEM_LINE
                    "DEVICE=C:\\SETDST\\RDCUDOS.SYS /WIN /NOVXD /R:7\r\n");
    quiet(1);
    ret = setup_ini(j, src, dir, NULL, cfg, 0);
    fflush(stdout);
    named = strstr(rfile("QUIET.TMP"), "Keeping /WIN") ||
            strstr(rfile("QUIET.TMP"), "Keeping /NOVXD");
    quiet(0);
    check(!ret && !named && setup_ini_has(ini, "RdcUsbDosReserveDrives=7") &&
          strstr(rfile("CONFIG.SYS"), "RDCUDOS.SYS /WIN /NOVXD") &&
          !strstr(rfile("CONFIG.SYS"), "/R:"),
          "keep Windows flags quietly and move the keyed switch", "Setup DOS");

    setup_ini_input(SETUP_BASE, "[menu]\r\nmenuitem=a\r\nmenuitem=b\r\n[common]\r\n" HIMEM_LINE
                    "[a]\r\nDEVICE=C:\\SETDST\\RDCUDOS.SYS /NOVXD\r\n"
                    "[b]\r\nDEVICE=C:\\SETDST\\RDCUDOS.SYS\r\n");
    quiet(1);
    ret = setup_ini(j, src, dir, NULL, cfg, 0);
    quiet(0);
    named = 0;
    {
        const char *p = rfile("CONFIG.SYS");
        while ((p = strstr(p, "/NOVXD")) != NULL) {
            named++;
            p++;
        }
    }
    check(!ret && named == 1 && strstr(rfile("CONFIG.SYS"), "RDCUDOS.SYS\r\n"),
          "one configuration's /NOVXD stays on its own line", "Setup DOS");

    setup_ini_input(SETUP_BASE, HIMEM_LINE
                    "DEVICE=C:\\SETDST\\RDCUDOS.SYS /SPEED:401 /R:7\r\n");
    quiet(1);
    ret = setup_ini(j, src, dir, "/POOL:9999 /NOHID", cfg, 0);
    fflush(stdout);
    named = strstr(rfile("QUIET.TMP"), "Keeping /SPEED:401 on the DEVICE= line (value out of range).") &&
            strstr(rfile("QUIET.TMP"), "Keeping /POOL:9999 on the DEVICE= line (value out of range).");
    quiet(0);
    check(!ret && setup_ini_has(ini, "RdcUsbDosReserveDrives=7") &&
          setup_ini_has(ini, "RdcUsbDosNoHid=1") &&
          !strstr(rfile("SETDST\\" DOSINI), "=401") && !strstr(rfile("SETDST\\" DOSINI), "=9999") &&
          strstr(rfile("CONFIG.SYS"), "/SPEED:401 /POOL:9999") &&
          !strstr(rfile("CONFIG.SYS"), "/R:") && !strstr(rfile("CONFIG.SYS"), "/NOHID"),
          "keep invalid upgrade and O switches while moving valid switches", "Setup DOS");
    check(named, "name both invalid switches", "Setup DOS");

    setup_ini_input(odd, HIMEM_LINE);
    check(!setup_ini(j, src, dir, "/R:2 /SPEED:140", cfg, 0) &&
          strstr(rfile("SETDST\\" DOSINI), "\357\273\277 [rDcUsB] \t\r\nRdcUsbDosReserveDrives=2") &&
          strstr(rfile("SETDST\\" DOSINI), "RdcUsbDosPointerSpeed=140") &&
          strstr(rfile("SETDST\\" DOSINI), "[ RdcUsb ]\r\nRdcUsbDosReserveDrives=15"),
          "preserve BOM and recognize the same section as INIT", "Setup DOS");
    setup_ini_snapshot("bom");

    /* rdc-usb-core record 0121: the xHCI rule switches move into the file as given,
       a value above 2 included; Setup writes neither key by itself. */
    setup_ini_input(SETUP_BASE, HIMEM_LINE);
    check(!setup_ini(j, src, dir, "/XPALIGN:2 /XDBREAD:7", cfg, 0) &&
          setup_ini_has(ini, "RdcUsbXhciPacketAlign=2") &&
          setup_ini_has(ini, "RdcUsbXhciDoorbellReadback=7") &&
          !strstr(rfile("CONFIG.SYS"), "/XPALIGN") && !strstr(rfile("CONFIG.SYS"), "/XDBREAD"),
          "move the xHCI rule switches into the file unchanged", "Setup DOS");
    setup_ini_input(SETUP_BASE, HIMEM_LINE);
    check(!setup_ini(j, src, dir, "/R:2", cfg, 0) &&
          !setup_ini_has(ini, "RdcUsbXhciPacketAlign=1") &&
          !setup_ini_has(ini, "RdcUsbXhciDoorbellReadback=1"),
          "leave both xHCI rule keys to the core's default", "Setup DOS");
    /* /POLL and /NORTC say what is not the default, so both stay written; a commented
       line of an earlier file says nothing */
    setup_ini_input("[RdcUsb]\r\n;RdcUsbUseInterrupts=0\r\n;RdcUsbDosRtc=0\r\n", HIMEM_LINE);
    check(!setup_ini(j, src, dir, NULL, cfg, 0) &&
          setup_ini_has(ini, ";RdcUsbUseInterrupts=0") &&
          !setup_ini_has(ini, "RdcUsbUseInterrupts=0") &&
          !setup_ini_has(ini, "RdcUsbDosRtc=0"),
          "a commented 0 stays a comment on an update", "Setup DOS");
    check(!setup_ini(j, src, dir, "/POLL /NORTC", cfg, 0) &&
          setup_ini_has(ini, "RdcUsbUseInterrupts=0") &&
          setup_ini_has(ini, "RdcUsbDosRtc=0") &&
          !strstr(rfile("CONFIG.SYS"), "/POLL") && !strstr(rfile("CONFIG.SYS"), "/NORTC"),
          "move /POLL and /NORTC into the file", "Setup DOS");

    setup_ini_input(SETUP_BASE, HIMEM_LINE "DEVICE=C:\\SETDST\\RDCUDOS.SYS /WINVXD:031\r\n");
    check(!setup_ini(j, src, dir, legacy, cfg, 0) && !reserve_drives &&
          strstr(rfile("CONFIG.SYS"), "RDCUDOS.SYS /WINVXD:031 /R:0 /POOL:0x1000 /XFERPOOL:128x /COM:01\r\n") &&
          file_bytes_are(ini, SETUP_BASE),
          "keep ambiguous numeric spellings and automatic reservation", "Setup DOS");
    setup_ini_snapshot("legacy");

    /* no line can be written: the settings are saved all the same */
    {
        char *settings[] = { "RdcUsbDosPointerSpeed=150", NULL };

        setup_ini_input(NULL, "FILES=30\r\n");
        set_args = settings;
        set_count = 1;
        quiet(1);
        ret = setup_ini(j, src, dir, "/R:3", cfg, 1);
        quiet(0);
        set_count = 0;
        check(!ret && !cd_on && setup_ini_has(ini, "RdcUsbDosPointerSpeed=150") &&
              setup_ini_has(ini, "RdcUsbDosReserveDrives=3") && file_bytes_are(cfg, "FILES=30\r\n"),
              "with no XMS driver /SET and /O still reach the settings file", "Setup DOS");
        setup_ini_input(NULL, "FILES=30\r\n");
        quiet(1);
        ret = setup_ini(j, src, dir, "/WIN /R:3", cfg, 0);
        fflush(stdout);
        named = strstr(rfile("QUIET.TMP"), "not saved: /WIN") != NULL;
        quiet(0);
        check(!ret && named && setup_ini_has(ini, "RdcUsbDosReserveDrives=3") &&
              file_bytes_are(cfg, "FILES=30\r\n"),
              "with no line written, a switch of /O that no setting takes is said", "Setup DOS");
        setup_ini_input(NULL, "FILES=30\r\n");
        quiet(1);
        ret = setup_ini(j, src, dir, "/R:3", cfg, 0);
        fflush(stdout);
        named = strstr(rfile("QUIET.TMP"), "not saved") != NULL;
        quiet(0);
        check(!ret && !named, "with no line written, switches that are all saved are not", "Setup DOS");
    }

    /* FreeDOS: a first line in FDCONFIG.SYS takes the switches and the selector of the unread
       CONFIG.SYS's line, which stays */
    {
        char fdos[PMAX];

        setup_ini_input(SETUP_BASE, "DEVICE=C:\\SETDST\\RDCUDOS.SYS /WINVXD:031 /COM:01\r\n");
        wfile("FDCONFIG.SYS", HIMEM_LINE);
        wpath(fdos, "FDCONFIG.SYS");
        cfg_name = "FDCONFIG.SYS";
        cfg_fdos = 1;
        check(!setup_ini(j, src, dir, NULL, fdos, 0) &&
              strstr(rfile("FDCONFIG.SYS"), "RDCUDOS.SYS /WINVXD:031 /COM:01\r\n") &&
              file_bytes_are(cfg, "DEVICE=C:\\SETDST\\RDCUDOS.SYS /WINVXD:031 /COM:01\r\n"),
              "FDCONFIG.SYS takes the switches and the selector of the unread CONFIG.SYS", "Setup DOS");
        cfg_fdos = 0;
        cfg_name = "CONFIG.SYS";
        cfg_cd_carry(NULL);
        wremove("FDCONFIG.SYS");
        wremove("FDCONFIG.RDU");
    }

    setup_ini_input(SETUP_BASE, HIMEM_LINE);
    check(!setup_ini(j, src, dir, lists, cfg, 0) &&
          setup_ini_has(ini, "RdcUsbDosControllers=" LIST16) &&
          setup_ini_has(ini, "RdcUsbDosSkipControllers=" LIST16) &&
          !strstr(rfile("CONFIG.SYS"), "/HC:") && !strstr(rfile("CONFIG.SYS"), "/NOHC:"),
          "migrate both repeated PCI lists at the 95-byte limit", "Setup DOS");
    setup_ini_snapshot("lists");

    setup_ini_input(SETUP_BASE, HIMEM_LINE);
    ret = setup_ini(j, src, dir, over, cfg, 0);
    boot = t_new();
    tail = NULL;
    if (!t_load(boot, cfg))
        for (i = 0; i < boot->n && !tail; i++)
            tail = dev_tail(boot->l[i], SYSFILE, NULL);
    check(!ret && tail && !strcmp(tail, over) && file_bytes_are(ini, SETUP_BASE),
          "keep an overlong PCI list and a seventeen-location list", "Setup DOS");
    t_free(boot);
    setup_ini_snapshot("over");

    setup_ini_input(SETUP_BASE, oldcfg);
    check(!setup_ini(j, src, dir, "/R:2", cfg, 0) && ini_restore_pending(ini) == 1,
          "seed a live INI and matching hash", "Setup DOS");
    strcpy(hash, rfile("SETDST\\" DOSINILOG));
    wfile("CONFIG.SYS", oldcfg);
    f_stage(tmp, cfg, "$$$");
    wfile_path(tmp, "occupied");
    check(setup_ini(j, src, dir, "/R:8", cfg, 1) != 0 && file_bytes_are(cfg, oldcfg) &&
          strstr(rfile("SETDST\\" DOSINI), "RdcUsbDosReserveDrives=2") &&
          !strcmp(hash, rfile("SETDST\\" DOSINILOG)) && ini_restore_pending(ini) == 1 &&
          file_bytes_are(tmp, "occupied"),
          "CONFIG staging failure leaves both live files and the old hash", "Setup DOS");
    remove(tmp);

    ed_fault = fault_fn;
    reset_faults();
    fail_mask = 1UL << 5;  /* publish CONFIG.SYS after the INI and its hash */
    check(setup_ini(j, src, dir, "/R:8", cfg, 1) != 0 && file_bytes_are(cfg, oldcfg) &&
          strstr(rfile("SETDST\\" DOSINI), "RdcUsbDosReserveDrives=2") &&
          !strcmp(hash, rfile("SETDST\\" DOSINILOG)) && ini_restore_pending(ini) == 1,
          "CONFIG publication failure rolls back both live files and the hash", "Setup DOS");
    ed_fault = NULL;
    reset_faults();
    ed_fault = fault_fn;
    crash_op = ED_RENAME;
    crash_at = 6;   /* CONFIG.SYS is under its rollback name, INI and hash are live. */
    if (setjmp(crash) == 0) {
        setup_ini(j, src, dir, "/R:8", cfg, 1);
        check(0, "interrupt CONFIG publication after the INI swap", "Setup DOS");
    } else {
        ed_fault = NULL;
        check(f_there(j) && !f_there(cfg) && strstr(rfile("SETDST\\" DOSINI), "RdcUsbDosReserveDrives=8") &&
              !tx_recover(j, setup_config_name, NULL) && file_bytes_are(cfg, oldcfg) &&
              strstr(rfile("SETDST\\" DOSINI), "RdcUsbDosReserveDrives=2") &&
              !strcmp(hash, rfile("SETDST\\" DOSINILOG)) && ini_restore_pending(ini) == 1,
              "recover the whole group after interruption during CONFIG publication", "Setup DOS");
    }
    ed_fault = NULL;
    reset_faults();
    check(!setup_ini(j, src, dir, "/R:8", cfg, 1) &&
          strstr(rfile("SETDST\\" DOSINI), "RdcUsbDosReserveDrives=8") &&
          !strstr(rfile("CONFIG.SYS"), "/R:") && strcmp(hash, rfile("SETDST\\" DOSINILOG)) &&
          ini_restore_pending(ini) == 1,
          "retry publishes both edits and records the new hash", "Setup DOS");

    big = malloc(65538UL);
    if (!big) {
        check(0, "allocate file boundary fixture", "Setup DOS");
        return;
    }
    strcpy(big, SETUP_BASE);
    memset(big + strlen(big), 'x', 256);
    big[strlen(SETUP_BASE) + 256] = 0;
    setup_ini_input(big, oldcfg);
    check(setup_ini(j, src, dir, NULL, cfg, 0) != 0 && file_bytes_are(ini, big) &&
          file_bytes_are(cfg, oldcfg), "refuse a rendered line of 256 bytes", "Setup DOS");
    for (i = 0; i < 256; i++) {
        memset(big + i * 256, ';', 255);
        big[i * 256 + 255] = '\n';
    }
    big[65536] = 0;
    setup_ini_input(big, oldcfg);
    check(setup_ini(j, src, dir, NULL, cfg, 0) != 0 && file_bytes_are(ini, big) &&
          file_bytes_are(cfg, oldcfg), "refuse an edit beyond the 64 KB file bound", "Setup DOS");
    strcpy(big, SETUP_BASE);
    memset(big + strlen(SETUP_BASE), 'x', LMAX);
    big[strlen(SETUP_BASE) + LMAX] = 0;
    setup_ini_input(big, oldcfg);
    check(!setup_ini(j, src, dir, "/R:8 /NOHID", cfg, 0) && file_bytes_are(ini, big) &&
          strstr(rfile("CONFIG.SYS"), "/R:8 /NOHID") && ini_restore_pending(ini) == 0,
          "keep switches on DEVICE for an unreadable long line", "Setup DOS");
    strcpy(big, SETUP_BASE "\001\r\n");
    setup_ini_input(big, oldcfg);
    check(!setup_ini(j, dir, dir, "/R:8 /NOINI /NOHID", cfg, 0) && file_bytes_are(ini, big) &&
          strstr(rfile("CONFIG.SYS"), "/R:8 /NOHID") && !strstr(rfile("CONFIG.SYS"), "/NOINI") &&
          ini_restore_pending(ini) == 0,
          "keep switches on DEVICE for an unreadable control byte", "Setup DOS");
    setup_ini_snapshot("unreadable");
    {
        char *settings[] = { "RdcUsbUsb3Hubs=0", "RdcUsbDosPointerSpeed=150", NULL };

        setup_ini_input(big, oldcfg);
        set_args = settings;
        set_count = 2;
        quiet(1);
        ret = setup_ini(j, src, dir, "/R:8 /NOHID", cfg, 0);
        fflush(stdout);
        named = strstr(rfile("QUIET.TMP"), "Skipped /SET:RdcUsbUsb3Hubs=0") &&
                strstr(rfile("QUIET.TMP"), "Skipped /SET:RdcUsbDosPointerSpeed=150");
        quiet(0);
        set_count = 0;
        check(ret == 1 && file_bytes_are(ini, big) &&
              strstr(rfile("CONFIG.SYS"), "/R:8 /NOHID") && ini_restore_pending(ini) == 0,
              "unreadable INI fails skipped SET and keeps O switches", "Setup DOS");
        check(named, "name both skipped SET values", "Setup DOS");
    }
    setup_ini_input("[RdcUsb]\r\nRdcUsbDosPointerSpeed=150\r\n; keep\n", HIMEM_LINE);
    check(!setup_ini(j, dir, dir, "/SPEED:100", cfg, 0) &&
          file_bytes_are(ini, "[RdcUsb]\r\n;RdcUsbDosPointerSpeed=100\r\n; keep\n"),
          "use the generated default without a separate template", "Setup DOS");
    /* Activating the default removes one byte, leaving exactly 64 KB. */
    strcpy(big, SETUP_BASE);
    for (i = strlen(big); i + 256 < 65537; i += 256) {
        memset(big + i, ';', 255);
        big[i + 255] = '\n';
    }
    memset(big + i, ';', 65537 - i);
    big[65537] = 0;
    setup_ini_input(big, oldcfg);
    check(!setup_ini(j, src, dir, "/R:2", cfg, 0) && ini_restore_pending(ini) == 1,
          "accept 255-byte lines and a rendered 64 KB file", "Setup DOS");
    setup_ini_snapshot("boundary");
    free(big);
    /* record 0048, section 10.4: the move into the settings file leaves each configuration's
       selector on its own line; the memory figure's mark of a CONFIG.SYS written */
    setup_ini_input(SETUP_BASE, HIMEM_LINE "DEVICE=C:\\SETDST\\RDCUDOS.SYS /WINVXD:31 /R:7\r\n");
    quiet(1);
    ret = setup_ini(j, src, dir, NULL, cfg, 0);
    fflush(stdout);
    named = strstr(rfile("QUIET.TMP"), "Keeping /WINVXD") != NULL;
    quiet(0);
    check(!ret && !named && cfg_wrote && setup_ini_has(ini, "RdcUsbDosReserveDrives=7") &&
          !setup_ini_has(ini, "RdcUsbDosWinVxd=31") &&
          strstr(rfile("CONFIG.SYS"), "RDCUDOS.SYS /WINVXD:31\r\n"),
          "the move into the settings file leaves the selector on the line, quietly", "Setup DOS");
    setup_ini_input(SETUP_BASE, "DEVICE=C:\\SETDST\\RDCUDOS.SYS\r\n");
    quiet(1);
    ret = setup_ini(j, src, dir, NULL, cfg, 0);
    quiet(0);
    check(!ret && !cfg_wrote, "a CONFIG.SYS left as it was is not counted as written", "Setup DOS");
    setup_ini_input(NULL, HIMEM_LINE);
    wremove("CONFIG.SYS");
    wremove("SETSRC\\" DOSINI);
    rmdir(dir);
    rmdir(src);
}

static int keep_restore_copy(const char *src, const char *dst)
{
    return !stricmp(base(src), "RDCUSBD.RDU") ? -1 : ocopy(src, dst);
}

static void keep_ini_cases(void)
{
    static const char old[] = "[RdcUsb]\r\nRdcUsbDosReserveDrives=5\r\n";
    char folder[PMAX], ini[PMAX], path[PMAX], pending[PMAX], cfg[PMAX];
    TEXT *t = t_new();

    wpath(folder, "CUSTOM");
    MKDIR(folder);
    wpath(ini, "CUSTOM/" DOSINI);
    wpath(comm_journal, "RDCUTX.LOG");
    wpath(cfg, "CONFIG.SYS");
    retry_config = cfg;
    wfile("CONFIG.SYS", HIMEM_LINE "DEVICE=C:\\CUSTOM\\RDCUDOS.SYS\r\n");
    wfile("CUSTOM/" DOSINI, old);
    ed_copy = ocopy;
    check(!ini_load(t, ini) && ini_set_key(t, t, "RdcUsbDosReserveDrives", "7", NULL) == 0 &&
          !ini_save(comm_journal, ini, t, 1), "seed a backup and hash", "Keep DOS INI");
    t_free(t);
    retry_find_custom = 1;
    ed_copy = keep_restore_copy;
    check(retry_entry(1) != 0 && file_bytes_are(retry_config, HIMEM_LINE) &&
          ini_restore_pending(ini) == 1 &&
          un_package_read(comm_journal, pending) == UN_PACKAGE_KEEP &&
          !strcmp(pending, "C:\\CUSTOM"),
          "failed restore leaves the package path after DEVICE removal", "Keep DOS INI");
    retry_find_custom = 0;
    ed_copy = ocopy;
    check(!retry_entry(1) && file_bytes_are(ini, old) &&
          un_package_read(comm_journal, pending) == 0,
          "retry restores the backup with the DEVICE line already gone", "Keep DOS INI");
    wpath(path, "CUSTOM/" DOSINILOG);
    check(!f_there(path), "retire the hash after restoring the backup", "Keep DOS INI");
    wremove("CONFIG.SYS");
    wremove("CONFIG.RDU");
    wremove("CUSTOM/" DOSINI);
    rmdir(folder);
}

/* line added with the sound driver's folder and file under name */
static void add_named(TEXT *t, const char *line, const char *name)
{
    char buf[128];
    const char *at = strstr(line, "WINAUDIO\\WINAUDIO.SYS");

    if (!at) {
        add(t, line);
        return;
    }
    sprintf(buf, "%.*s%s\\%s.SYS%s", (int)(at - line), line, name, name,
            at + strlen("WINAUDIO\\WINAUDIO.SYS"));
    add(t, buf);
}

/* the driver stands before WINAUDIO.SYS, after the memory manager, and removal gives the
   file back */
static void winaudio_named(const char *name)
{
    static const char what[] = "CONFIG.SYS beside WINAUDIO";
    static const char *const plain[] = {
        "DEVICE=C:\\DOS\\HIMEM.SYS", "DEVICE=C:\\WINAUDIO\\WINAUDIO.SYS", "FILES=30", NULL };
    static const char *const managed[] = {
        "DEVICE=C:\\DOS\\HIMEM.SYS", "DEVICE=C:\\DOS\\EMM386.EXE NOEMS",
        "DEVICEHIGH=C:\\WINAUDIO\\WINAUDIO.SYS", "DEVICE=C:\\DOS\\ANSI.SYS", NULL };
    static const char *const menu[] = {
        "[menu]", "menuitem=a", "menuitem=b", "[common]", "DEVICE=C:\\DOS\\HIMEM.SYS",
        "[a]", "DEVICE=C:\\WINAUDIO\\WINAUDIO.SYS", "[b]", "FILES=30", NULL };
    static const char *const *const in[] = { plain, managed, menu };
    static const int before[] = { 1, 2, 0 };    /* lines in front of ours, where no menu */
    char dir[PMAX];
    TEXT *t, *was;
    int i, k;

    for (i = 0; i < 3; i++) {
        t = t_new();
        for (k = 0; in[i][k]; k++)
            add_named(t, in[i][k], name);
        was = copy(t);
        cfg_sel_add = 0;
        check(cfg_add(t, "C:\\RDCUSB", NULL) == 0 && cfg_check(t) == 0, "the line goes in", what);
        if (before[i])
            check(dev_line(t->l[before[i]], SYSFILE, NULL, NULL), "directly before WINAUDIO.SYS", what);
        for (k = 0; k + 1 < t->n && !dev_line(t->l[k], SYSFILE, NULL, NULL); k++)
            ;
        check(dev_line(t->l[k], SYSFILE, NULL, NULL) &&
              (i != 2 || k == 5), "in front of the configuration's WINAUDIO.SYS", what);
        dir[0] = 0;
        cfg_del(t, dir, 'C');
        check(t_same(t, was), "removal gives the file back", what);
        t_free(t);
        t_free(was);
    }
    /* another rdc package's bus driver behind WINAUDIO.SYS: ours still follows it */
    t = t_new();
    add_named(t, "DEVICE=C:\\DOS\\HIMEM.SYS", name);
    add_named(t, "DEVICE=C:\\WINAUDIO\\WINAUDIO.SYS", name);
    add_named(t, "DEVICE=C:\\RDCPLAT\\PLATDRV.SYS", name);
    check(cfg_add(t, "C:\\RDCUSB", NULL) == 0 && t->n == 4 && dev_line(t->l[3], SYSFILE, NULL, NULL) &&
          cfg_check(t) == 0, "ours stays behind PLATDRV.SYS", what);
    t_free(t);
    /* a disk driver behind WINAUDIO.SYS keeps its drive letters: ours stays behind it */
    t = t_new();
    add_named(t, "DEVICE=C:\\DOS\\HIMEM.SYS", name);
    add_named(t, "DEVICE=C:\\WINAUDIO\\WINAUDIO.SYS", name);
    add_named(t, "DEVICE=C:\\DOS\\RAMDRIVE.SYS 1024", name);
    check(cfg_add(t, "C:\\RDCUSB", NULL) == 0 && t->n == 4 && dev_line(t->l[3], SYSFILE, NULL, NULL) &&
          cfg_check(t) == 0, "ours stays behind a disk driver", what);
    t_free(t);
    /* and behind a RAM disk driver named RAMDISK.SYS */
    t = t_new();
    add_named(t, "DEVICE=C:\\DOS\\HIMEM.SYS", name);
    add_named(t, "DEVICE=C:\\WINAUDIO\\WINAUDIO.SYS", name);
    add_named(t, "DEVICE=C:\\DOS\\RAMDISK.SYS 1024", name);
    check(cfg_add(t, "C:\\RDCUSB", NULL) == 0 && t->n == 4 && dev_line(t->l[3], SYSFILE, NULL, NULL) &&
          cfg_check(t) == 0, "ours stays behind RAMDISK.SYS", what);
    t_free(t);
    /* an XMS driver DOS asks about is no promise */
    t = t_new();
    add_named(t, "DEVICE=C:\\DOS\\HIMEMX.EXE", name);
    add_named(t, "DEVICE?=C:\\DOS\\HIMEM.SYS", name);
    cfg_sel_add = 31;
    check(cfg_unserved(t, "C:\\RDCUSB", NULL, 0) == 1, "DEVICE?= for HIMEM leaves a start without the driver", what);
    t_free(t);
    cfg_sel_add = 0;
    /* ours already in front stays there, a disk driver behind WINAUDIO.SYS or not */
    t = t_new();
    add_named(t, "DEVICE=C:\\DOS\\HIMEM.SYS", name);
    add_named(t, "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS", name);
    add_named(t, "DEVICE=C:\\WINAUDIO\\WINAUDIO.SYS", name);
    add_named(t, "DEVICE=C:\\DOS\\RAMDRIVE.SYS 1024", name);
    was = copy(t);
    check(cfg_add(t, "C:\\RDCUSB", NULL) == 1 && cfg_check(t) == 0 && t_same(t, was),
          "a working order is left alone", what);
    t_free(t);
    t_free(was);
    /* and with a menu: each configuration's own order stands */
    t = t_new();
    add_named(t, "[MENU]", name);
    add_named(t, "MENUITEM=A", name);
    add_named(t, "MENUITEM=B", name);
    add_named(t, "[COMMON]", name);
    add_named(t, "DEVICE=C:\\DOS\\HIMEM.SYS", name);
    add_named(t, "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS", name);
    add_named(t, "DEVICE=C:\\WINAUDIO\\WINAUDIO.SYS", name);
    add_named(t, "DEVICE=C:\\DOS\\RAMDISK.SYS 1024", name);
    add_named(t, "[A]", name);
    add_named(t, "[B]", name);
    was = copy(t);
    check(cfg_check(t) == 0, "a menu's working order is no unsafe layout", what);
    check(cfg_add(t, "C:\\RDCUSB", NULL) == 1 && cfg_check(t) == 0 && t_same(t, was),
          "a menu's working order is left alone", what);
    t_free(t);
    t_free(was);
    /* a configuration whose order it is not keeps the disk driver's letters */
    t = t_new();
    add_named(t, "[MENU]", name);
    add_named(t, "MENUITEM=A", name);
    add_named(t, "[COMMON]", name);
    add_named(t, "DEVICE=C:\\DOS\\HIMEM.SYS", name);
    add_named(t, "DEVICE=C:\\WINAUDIO\\WINAUDIO.SYS", name);
    add_named(t, "DEVICE=C:\\DOS\\RAMDISK.SYS 1024", name);
    add_named(t, "[A]", name);
    check(cfg_add(t, "C:\\RDCUSB", NULL) == 0 && cfg_check(t) == 0, "the line goes in", what);
    for (i = 0, k = -1; i < t->n; i++) {
        if (dev_line(t->l[i], "RAMDISK.SYS", NULL, NULL))
            k = i;
        if (dev_line(t->l[i], SYSFILE, NULL, NULL))
            check(k >= 0, "with a menu ours goes behind the disk driver", what);
    }
    t_free(t);
    /* an earlier line of ours behind WINAUDIO.SYS moves in front of it */
    t = t_new();
    add_named(t, "DEVICE=C:\\DOS\\HIMEM.SYS", name);
    add_named(t, "DEVICE=C:\\WINAUDIO\\WINAUDIO.SYS", name);
    add_named(t, "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS", name);
    check(cfg_check(t) == 0, "a line behind WINAUDIO.SYS is a layout that loads", what);
    check(cfg_add(t, "C:\\RDCUSB", NULL) == 1 && t->n == 3 && dev_line(t->l[1], SYSFILE, NULL, NULL),
          "an upgrade moves ours in front of WINAUDIO.SYS", what);
    t_free(t);
}

/* every case under either name the sound driver may have */
static void winaudio_cases(void)
{
    winaudio_named("WINAUDIO");
    winaudio_named("AUDIOWIN");
}

static void cfg_cases(void)
{
    unsigned i;

    for (i = 0; i < sizeof(cfgs) / sizeof(cfgs[0]); i++)
        cfg_case(&cfgs[i], i);
}

/* ---------------------------------------------------------------- Setup's state
   (design record 0048, sections 10.1 and 10.3): the version and its compare, RDCUINS.INI
   read strictly and written through the journal with a reset at each step, the Windows
   list and its limit, the probe of what is left, the preflight's refusals before any
   change, RDCUSND.VOL, the log, the journal's state for /SHOW and /SHOW's report */

static char st_dir[260], st_ini[260];

/* a name the state's transactions may record: the state file and the log in st_dir */
static int st_ok(const char *p)
{
    return !strncmp(p, st_dir, strlen(st_dir)) &&
           (!strcmp(base(p), STFILE) || !strcmp(base(p), STLOG));
}

static void st_put(const char *name, const char *text)
{
    char p[260];
    sprintf(p, "%s/%s", st_dir, name);
    wfile_path(p, text);
}

/* the text of a file in st_dir, "" when there is none */
static const char *st_get(const char *name)
{
    static char b[4096];
    char p[260];
    FILE *f;
    size_t n = 0;
    sprintf(p, "%s/%s", st_dir, name);
    f = fopen(p, "rb");
    if (f) {
        n = fread(b, 1, sizeof(b) - 1, f);
        fclose(f);
    }
    b[n] = 0;
    return b;
}

static void st_gone(const char *name)
{
    char p[260];
    sprintf(p, "%s/%s", st_dir, name);
    remove(p);
}

/* stdout of fn into buf */
static int st_captured(int (*fn)(void), char *buf, size_t size)
{
    char path[PMAX];
    FILE *f;
    size_t n;
    int h, saved, rc;

    wpath(path, "stcap.out");
    fflush(stdout);
    h = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (h < 0)
        return -100;
    saved = dup(1);
    dup2(h, 1);
    close(h);
    rc = fn();
    fflush(stdout);
    dup2(saved, 1);
    close(saved);
    buf[0] = 0;
    f = fopen(path, "rb");
    if (f) {
        n = fread(buf, 1, size - 1, f);
        buf[n] = 0;
        fclose(f);
    }
    remove(path);
    return rc;
}

static STATE *st_s;
static int st_legacy;
static int st_check_run(void) { return st_check(st_dir, st_s, &st_legacy); }

static void st_version_cases(void)
{
    static const char *const bad[] = { "0.1.0", "0.1.0.0.0", "00.1.0.0", "0.01.0.0", "+1.0.0.0",
        "1.0.0.0 ", " 1.0.0.0", "1..0.0", "1.0.0.a", "4294967296.0.0.0", "1.0.0.", "", NULL };
    unsigned long a[4], b[4];
    char t[48];
    int i;
    const char *what = "state: the version";

    check(!st_vparse("0.1.0.0", a) && a[0] == 0 && a[1] == 1 && a[2] == 0 && a[3] == 0,
          "0.1.0.0 is four numbers", what);
    check(!st_vparse("4294967295.10.200.3000", a) && a[0] == 4294967295UL && a[3] == 3000,
          "each number is unsigned, to 4294967295", what);
    for (i = 0; bad[i]; i++) {
        sprintf(t, "\"%s\" is not a version", bad[i]);
        check(st_vparse(bad[i], a) != 0, t, what);
    }
    check(st_vparse("00.1.0.0", a) != 0, "a version with a leading zero is not a version", what);
    st_vparse("0.1.0.1", a);
    st_vparse("0.1.0.0", b);
    check(st_vcmp(a, b) > 0 && st_vcmp(b, a) < 0, "0.1.0.1 is newer than 0.1.0.0", what);
    st_vparse("1.0.0.0", a);
    st_vparse("0.9.9.9", b);
    check(st_vcmp(a, b) > 0, "1.0.0.0 is newer than 0.9.9.9: most significant first", what);
    st_vparse("0.10.0.0", a);
    st_vparse("0.9.0.0", b);
    check(st_vcmp(a, b) > 0, "0.10.0.0 is newer than 0.9.0.0: numbers, not text", what);
    check(st_vcmp(b, b) == 0, "a version is the same as itself", what);
    st_vtext(t, a);
    check(!strcmp(t, "0.10.0.0"), "a version written as it is read", what);
    check(!strcmp(RDCU_PKG_VERSION, "0.1.2.0") && !st_vparse(RDCU_PKG_VERSION, a) &&
          a[0] == RDCU_PKG_V1 && a[1] == RDCU_PKG_V2 && a[2] == RDCU_PKG_V3 && a[3] == RDCU_PKG_V4,
          "the package version's text and its four numbers agree", what);
    st_vparse("0.1.0.0", b);
    check(st_vcmp(a, b) > 0 && st_vcmp(b, a) < 0, "this version is newer than 0.1.0.0", what);
}

#define ST_GOOD "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.0.9.0\r\n" \
                "RdcUsbSetupWindows1=C:\\WINDOWS\r\nRdcUsbSetupWindows2=D:\\WIN31\r\n" \
                "\r\n[RdcUsbWritten]\r\nC:\\CONFIG.SYS=120 0A1B2C3D\r\n" \
                "\r\n[RdcUsbOriginals]\r\nC:\\CONFIG.SYS=taken\r\nC:\\WINDOWS\\SYSTEM.INI=kept\r\n" \
                "\r\n[RdcUsbGroupFiles]\r\nC:\\WINDOWS=C:\\WINDOWS\\RDCUSB.GRP 900 11223344\r\n"

static void st_read_cases(void)
{
    static const struct { const char *text, *why; } damaged[] = {
        { "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.1.0\r\n", "a version of three numbers" },
        { "[RdcUsbSetup]\r\nRdcUsbSetupVersion=00.1.0.0\r\n", "a version with a leading zero" },
        { "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.1.0.0\r\nRdcUsbSetupVersion=0.1.0.0\r\n",
          "a repeated key" },
        { "[RdcUsbSetup]\r\nRdcUsbSetupWindows1=C:\\WINDOWS\r\n", "no version" },
        { "", "an empty file" },
        { "RdcUsbSetupVersion=0.1.0.0\r\n", "a key outside a section" },
        { "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.1.0.0\r\n[RdcUsbSetup]\r\n", "a section twice" },
        { "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.1.0.0\r\n[Other]\r\n", "a section of no one's" },
        { "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.1.0.0\r\nRdcUsbSetupWindows2=C:\\WINDOWS\r\n",
          "Windows keys not numbered 1 to n" },
        { "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.1.0.0\r\nRdcUsbSetupWindows01=C:\\WINDOWS\r\n",
          "a Windows key with a leading zero" },
        { "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.1.0.0\r\nRdcUsbSetupWindows17=C:\\WINDOWS\r\n",
          "a 17th Windows key" },
        { "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.1.0.0\r\nRdcUsbSetupWindows1=WINDOWS\r\n",
          "a Windows path that is not absolute" },
        { "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.1.0.0\r\nRdcUsbSetupWindows1=C:\\W\r\n"
          "RdcUsbSetupWindows2=c:\\w\r\n", "one Windows installation twice" },
        { "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.1.0.0\r\nRdcUsbSetupExtra=1\r\n", "a key of no one's" },
        { "[RdcUsbSetup]\r\nRdcUsbSetupVersion = 0.1.0.0\r\n", "blanks around the equals sign" },
        { "[RdcUsbSetup]\r\nRdcUsbSetupVersion\r\n", "a line that is not a key" },
        { "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.1.0.0\r\n[RdcUsbOriginals]\r\nCONFIG.SYS=taken\r\n",
          "an original's path that is not absolute" },
        { "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.1.0.0\r\n[RdcUsbOriginals]\r\nC:\\CONFIG.SYS=taken\r\n"
          "C:\\config.sys=kept\r\n", "an original's key repeated" },
        { "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.1.0.0\r\n\x01\r\n", "a control character" },
        { NULL, NULL }
    };
    STATE *s = st_new();
    TEXT *t = t_new();
    char p[260], why[160];
    FILE *f;
    int i, r;
    const char *what = "state: the file";

    sprintf(p, "%s/NONE.INI", st_dir);
    check(st_read(p, s) == 1, "no state file is told apart", what);
    st_put(STFILE, ST_GOOD);
    r = st_read(st_ini, s);
    check(r == 0 && s->ver[1] == 0 && s->ver[2] == 9 && s->nwin == 2 &&
          !strcmp(s->win[0], "C:\\WINDOWS") && !strcmp(s->win[1], "D:\\WIN31") && s->n == 4 &&
          s->e[1].sec == STS_ORIGINALS && !strcmp(s->e[1].key, "C:\\CONFIG.SYS") &&
          !strcmp(s->e[1].val, "taken") && s->e[3].sec == STS_GROUPS,
          "a whole state is read, the other sections held", what);
    check(r == 0 && !st_text(s, t), "a state read has a text", what);
    sprintf(p, "%s/TEXT.OUT", st_dir);
    f = fopen(p, "wb");
    if (f) {
        t_write(t, f);
        fclose(f);
    }
    st_gone("TEXT.OUT");
    check(t->n == 14 && !strcmp(t->l[0], "[RdcUsbSetup]") && !strcmp(t->l[3], "RdcUsbSetupWindows2=D:\\WIN31") &&
          !strcmp(t->l[13], "C:\\WINDOWS=C:\\WINDOWS\\RDCUSB.GRP 900 11223344"),
          "the state written back as it was read, the other sections with it", what);
    for (i = 0; damaged[i].text; i++) {
        st_put(STFILE, damaged[i].text);
        sprintf(why, "%s makes the file damaged", damaged[i].why);
        check(st_read(st_ini, s) == ST_DAMAGED && s->nwin == 0, why, what);
    }
    st_put(STFILE, "; Setup's state\r\n[RdcUsbSetup]\r\nRdcUsbSetupWindows1=C:\\WINDOWS\r\n"
                   "RdcUsbSetupVersion=0.1.0.0\r\n");
    check(st_read(st_ini, s) == 0 && s->nwin == 1, "a comment and the keys in any order are read", what);
    st_gone(STFILE);
    t_free(t);
    st_free(s);
}

static void st_list_cases(void)
{
    static const char *const dirs[] = { "C:\\A", "C:\\B", "c:\\a", "C:\\C" };
    STATE *s = st_new();
    char d[32];
    int i, r = 0;
    const char *what = "Windows list";

    for (i = 0; i < ST_MAXWIN; i++) {
        sprintf(d, "C:\\W%d", i);
        r |= st_add_win(s, d) != 1;
    }
    check(!r && s->nwin == ST_MAXWIN, "16 installations recorded", what);
    check(st_add_win(s, "C:\\W3") == 0 && st_add_win(s, "c:\\w3") == 0,
          "an installation recorded already is not added again", what);
    check(st_add_win(s, "C:\\W99") == -1 && s->nwin == ST_MAXWIN, "a 17th is refused", what);
    check(st_del_win(s, "C:\\W0") == 1 && s->nwin == 15 && !strcmp(s->win[0], "C:\\W1") &&
          st_del_win(s, "C:\\W0") == 0, "an installation taken off, the others kept in order", what);
    s->nwin = 1;
    check(st_new_count(s, dirs, 4) == 3, "the directories new to the list, one found twice once", what);
    strcpy(s->win[0], "C:\\A");
    check(st_new_count(s, dirs, 4) == 2, "a recorded directory is not new", what);
    check(st_add_win(s, "WINDOWS") == -1, "a relative path is not recorded", what);
    st_free(s);
}

static int st_fake_pending(const char *dir)
{
    return dir[3] == 'C' ? WIN_CLEAN : dir[3] == 'G' ? WIN_GONE : dir[3] == 'E' ? -1 : WIN_LEFT;
}

static void st_prune_cases(void)
{
    STATE *s = st_new();
    const char *what = "Windows list";

    st_add_win(s, "C:\\CLEAN1");
    st_add_win(s, "C:\\LEFT");
    st_add_win(s, "C:\\CLEAN2");
    st_add_win(s, "C:\\GONE");
    st_add_win(s, "C:\\ERR");
    check(st_prune(s, st_fake_pending) == 2 && s->nwin == 3 && !strcmp(s->win[0], "C:\\LEFT") &&
          !strcmp(s->win[1], "C:\\GONE") && !strcmp(s->win[2], "C:\\ERR"),
          "pruning takes off only the installations with nothing left", what);
    st_free(s);
}

/* a Windows folder for the probe: WIN.INI, SYSTEM.INI and its SYSTEM folder */
static void st_win_fresh(const char *win)
{
    char p[260];

    MKDIR(win);
    sprintf(p, "%s/SYSTEM", win);
    MKDIR(p);
    sprintf(p, "%s/WIN.INI", win);
    wfile_path(p, "[windows]\r\nload=\r\n");
    sprintf(p, "%s/SYSTEM.INI", win);
    wfile_path(p, "[boot]\r\nmouse.drv=mouse.drv\r\n");
    sprintf(p, "%s/PROGMAN.INI", win);
    remove(p);
    sprintf(p, "%s/SYSTEM/RDCUSND.DRV", win);
    remove(p);
    sprintf(p, "%s/RDCUSB.GRP", win);
    remove(p);
}

/* a group file of name with one item of this command, and PROGMAN.INI's line for it */
static void st_group_of(const char *win, const char *name, const char *command)
{
    unsigned char b[160];
    char p[260];
    FILE *f;

    memset(b, 0, sizeof(b));
    memcpy(b, "PMCC", 4);
    b[22] = 40;                     /* the name */
    strcpy((char *)b + 40, name);
    b[32] = 1;                      /* one item, at 56: its command at 80 */
    b[34] = 56;
    b[56 + 20] = 80;
    strcpy((char *)b + 80, command);
    sprintf(p, "%s/RDCUSB.GRP", win);
    f = fopen(p, "wb");
    if (f) {
        fwrite(b, 1, sizeof(b), f);
        fclose(f);
    }
    sprintf(p, "%s/PROGMAN.INI", win);
    wfile_path(p, "[Groups]\r\nGroup1=RDCUSB.GRP\r\n");
}

/* Setup's own group: the uninstall item */
static void st_group(const char *win, const char *name)
{
    st_group_of(win, name, "C:\\RDCUSB\\RDCUGRP.EXE /U C:\\RDCUSB\\RDCUUNI.EXE");
}

static void st_append2(const char *win, const char *name, const char *text)
{
    char p[260];
    FILE *f;

    sprintf(p, "%s/%s", win, name);
    f = fopen(p, "ab");
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}

static int probe_kept(const char *win) { (void)win; return 1; }

static void st_probe_cases(void)
{
    char win[260], p[VMAX];
    int r;
    const char *what = "probe";

    sprintf(win, "%s/W1", st_dir);
    st_win_fresh(win);
    check(win_pending(win) == WIN_CLEAN, "a Windows with nothing of the package is clean", what);
    sprintf(p, "%s/SYSTEM.INI", win);
    wfile_path(p, "[boot]\r\nmouse.drv=mouse.drv\r\n[RdcUsb]\r\nmouse.drv=mouse.drv\r\n");
    check(win_pending(win) == WIN_LEFT, "the package's section in SYSTEM.INI is left", what);
    /* a section or value in the other file, which no removal takes out, is nothing to clean */
    wfile_path(p, "[" WHEELSEC "]\r\nx=1\r\n[" GRPSEC "]\r\nx=1\r\n[windows]\r\nload=" WHEELNAME "\r\n");
    check(win_pending(win) == WIN_CLEAN, "WIN.INI's sections in SYSTEM.INI are not the package's", what);
    /* a file with more than its end mark, which the uninstaller does not edit */
    wfile_path(p, "[RdcUsb]\r\nx=1\r\n\032more\r\n");
    check(win_pending(win) == -1, "an INI file the uninstaller cannot edit is not taken for cleaning", what);
    sprintf(p, "%s/WIN.INI", win);
    wfile_path(p, "[" WHEELSEC "]\r\nx=1\r\n");
    check(win_pending(win) == -1, "nor where another file has something to clean", what);
    wfile_path(p, "[windows]\r\n");
    sprintf(p, "%s/SYSTEM.INI", win);
    wfile_path(p, "[boot]\r\n\032more\r\n");
    check(win_pending(win) == WIN_CLEAN, "such a file with nothing of the package is clean", what);
    /* PROGMAN.INI is edited only for the package's group */
    st_win_fresh(win);
    sprintf(p, "%s/PROGMAN.INI", win);
    wfile_path(p, "[Groups]\r\n\032more\r\n");
    sprintf(p, "%s/WIN.INI", win);
    wfile_path(p, "[" WHEELSEC "]\r\nx=1\r\n");
    check(win_pending(win) == WIN_LEFT, "a PROGMAN.INI that needs no edit stops nothing", what);
    st_group(win, GRPNAME);
    st_append2(win, "PROGMAN.INI", "\032more\r\n");
    check(win_pending(win) == -1, "one with the package's group that cannot be edited does", what);
    /* an empty key that Setup added and the group helper left */
    st_win_fresh(win);
    sprintf(p, "%s/WIN.RDU", win);
    wfile_path(p, "[windows]\r\nx=1\r\n");
    sprintf(p, "%s/WIN.INI", win);
    wfile_path(p, "[windows]\r\nrun=\r\nx=1\r\n");
    check(win_pending(win) == WIN_LEFT, "an empty key that Setup added is left", what);
    sprintf(p, "%s/WIN.RDU", win);
    wfile_path(p, "[windows]\r\nrun=\r\nx=1\r\n");
    check(win_pending(win) == WIN_CLEAN, "an empty key that was there before Setup is not", what);
    remove(p);
    /* a communications section in WIN.INI is no record */
    sprintf(p, "%s/SYSTEM/RDCUCOMM.DRV", win);
    wfile_path(p, "driver");
    sprintf(p, "%s/WIN.INI", win);
    wfile_path(p, "[" COMMSEC "]\r\nx=1\r\n");
    check(win_pending(win) == WIN_CLEAN, "a communications section in WIN.INI is no record", what);
    sprintf(p, "%s/SYSTEM/RDCUCOMM.DRV", win);
    remove(p);
    st_win_fresh(win);
    sprintf(p, "%s/WIN.INI", win);
    wfile_path(p, "[RdcUsb]\r\nx=1\r\n[boot]\r\nmouse.drv=rdcumous.drv\r\n");
    check(win_pending(win) == WIN_CLEAN, "SYSTEM.INI's section and values in WIN.INI are not the package's", what);
    st_win_fresh(win);
    sprintf(p, "%s/SYSTEM.INI", win);
    wfile_path(p, "[boot]\r\nmouse.drv=C:\\ELSE\\RDCUMOUS.DRV\r\n");
    check(win_pending(win) == WIN_CLEAN,
          "a driver selected by a path, which no removal takes out, is nothing to clean", what);
    st_win_fresh(win);
    sprintf(p, "%s/WIN.INI", win);
    wfile_path(p, "[windows]\r\nload=C:\\RDCUSB\\RDCUWHL.EXE\r\n");
    check(win_pending(win) == WIN_LEFT, "a line of WIN.INI naming the package's file is left", what);
    wfile_path(p, "[windows]\r\n;load=C:\\RDCUSB\\RDCUWHL.EXE\r\n");
    check(win_pending(win) == WIN_CLEAN, "a comment naming the package's file is not", what);
    st_win_fresh(win);
    sprintf(p, "%s/SYSTEM/RDCUSND.DRV", win);
    wfile_path(p, "driver");
    check(win_pending(win) == WIN_FILES, "a package driver in SYSTEM that no line names is incomplete", what);
    /* [drivers], empty once Setup's key is out, goes only where Setup made it */
    {
        TEXT *t = t_new();

        st_win_fresh(win);
        sprintf(p, "%s/SYSTEM.INI", win);
        wfile_path(p, "[boot]\r\n");
        t_load(t, p);
        quiet(1);
        r = snd_install(t, "w") == 0 && sys_remove(t, win) == 0 && ini_sec(t, "drivers") < 0;
        wfile_path(p, "[boot]\r\n[drivers]\r\n");
        t_free(t);
        t = t_new();
        t_load(t, p);
        r = r && snd_install(t, "w") == 0 && sys_remove(t, win) == 0 && ini_sec(t, "drivers") >= 0 && t->n == 2;
        quiet(0);
        check(r, "an empty [drivers] goes only where Setup made it", what);
        /* Setup's section taken out by hand and an empty one put in its place */
        wfile_path(p, "[boot]\r\n[RdcUsb]\r\nRdcUsbMadeDrivers=1\r\n[drivers]\r\n");
        t_free(t);
        t = t_new();
        t_load(t, p);
        quiet(1);
        r = sys_remove(t, win) == 0 && ini_sec(t, "drivers") >= 0;
        quiet(0);
        check(r, "an empty [drivers] that none of Setup's keys was in stays", what);
        t_free(t);
    }
    /* the communications record: its driver selected, then only its files, then nothing of them */
    st_win_fresh(win);
    sprintf(p, "%s/SYSTEM/RDCUCOMM.DRV", win);
    wfile_path(p, "driver");
    sprintf(p, "%s/SYSTEM.INI", win);
    wfile_path(p, "[boot]\r\ncomm.drv=rdcucomm.drv\r\n[" COMMSEC "]\r\nRdcUsbOldComm=+0comm.drv=comm.drv\r\n");
    check(win_pending(win) == WIN_LEFT, "the communications driver selected is left", what);
    wfile_path(p, "[boot]\r\ncomm.drv=comm.drv\r\n[" COMMSEC "]\r\nRdcUsbOldComm=+0comm.drv=comm.drv\r\n");
    check(win_pending(win) == WIN_FILES, "a communications file and its record alone are incomplete", what);
    sprintf(p, "%s/WIN.INI", win);
    wfile_path(p, "[windows]\r\nx=rdcucomm.drv\r\n");
    check(win_pending(win) == WIN_KEPT && !strcmp(win_kept_files(), "RDCUCOMM.DRV"),
          "a communications file that a line still names is retained", what);
    /* the pair is kept or deleted as one, by the path the line names */
    sprintf(p, "%s/SYSTEM/RDCUCSV.EXE", win);
    wfile_path(p, "helper");
    sprintf(p, "%s/SYSTEM.INI", win);
    wfile_path(p, "[boot]\r\ncomm.drv=comm.drv\r\n[" COMMSEC "]\r\nRdcUsbOldComm=+0comm.drv=comm.drv\r\n"
                  "RdcUsbCommHelper=1\r\n");
    sprintf(p, "%s/WIN.INI", win);
    wfile_path(p, "[windows]\r\nload=rdcucsv.exe\r\n");
    check(win_pending(win) == WIN_KEPT && !strcmp(win_kept_files(), "RDCUCOMM.DRV RDCUCSV.EXE"),
          "a line naming one communications file retains the pair", what);
    wfile_path(p, "[windows]\r\nload=C:\\ELSE\\SYSTEM\\RDCUCSV.EXE\r\n");
    check(win_pending(win) == WIN_KEPT, "a line naming the helper by any path retains the pair", what);
    wfile_path(p, "[windows]\r\nload=C:\\ELSE\\SYSTEM\\RDCUCOMM.DRV\r\n");
    check(win_pending(win) == WIN_KEPT, "a line of WIN.INI naming the driver by any path retains the pair", what);
    wfile_path(p, "[windows]\r\n");
    sprintf(p, "%s/SYSTEM.INI", win);
    st_append2(win, "SYSTEM.INI", "[x]\r\ny=C:\\ELSE\\SYSTEM\\RDCUCOMM.DRV\r\n");
    check(win_pending(win) == WIN_FILES, "a line of SYSTEM.INI naming another folder's copy retains nothing here", what);
    sprintf(p, "%s/WIN.INI", win);
    ed_comm_kept = probe_kept;
    check(win_pending(win) == WIN_KEPT, "another installation that keeps the pair retains it", what);
    ed_comm_kept = NULL;
    sprintf(p, "%s/SYSTEM/RDCUCSV.EXE", win);
    remove(p);
    sprintf(p, "%s/SYSTEM/RDCUCOMM.DRV", win);
    remove(p);
    check(win_pending(win) == WIN_FILES, "the communications record with its files gone is left", what);
    {
        FILE *f;
        int q;

        sprintf(p, "%s/SYSTEM.INI", win);
        f = fopen(p, "wb");
        fprintf(f, "[boot]\r\ncomm.drv=comm.drv\r\n[" COMMSEC "]\r\nRdcUsbOldComm=+0comm.drv=comm.drv");
        for (q = 0; q < VMAX; q++)
            fputc(' ', f);
        fprintf(f, ";\r\n");
        fclose(f);
        check(win_pending(win) == WIN_CLEAN, "a record too long to be Setup's is nothing to clean", what);
    }
    st_win_fresh(win);
    st_group(win, GRPNAME);
    check(win_pending(win) == WIN_LEFT, "the package's group is left", what);
    st_group(win, "Main");
    check(win_pending(win) == WIN_CLEAN, "another group is not the package's", what);
    st_group_of(win, GRPNAME, "C:\\GAMES\\DOOM.EXE");
    check(win_pending(win) == WIN_CLEAN, "a group of the name with the user's item is not pending", what);
    st_win_fresh(win);
    sprintf(p, "%s/WIN.INI", win);
    remove(p);
    check(win_pending(win) == WIN_GONE, "a folder with no WIN.INI holds no Windows", what);
}

static void st_check_cases(void)
{
    static char out[4096];
    int rc;
    const char *what = "state check";

    st_s = st_new();
    st_gone(STFILE);
    st_gone(SYSFILE);
    rc = st_captured(st_check_run, out, sizeof(out));
    check(rc == 0 && !st_legacy && !out[0], "a new folder goes ahead", what);
    st_put(SYSFILE, "driver");
    rc = st_captured(st_check_run, out, sizeof(out));
    check(rc == 0 && st_legacy && strstr(out, "before versions were recorded") != NULL,
          "an installation from before versions is upgraded and said so", what);
    st_put(STFILE, "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.0.9.0\r\n");
    rc = st_captured(st_check_run, out, sizeof(out));
    check(rc == 0 && !st_legacy && strstr(out, "Upgrading version 0.0.9.0") != NULL,
          "an older version goes ahead", what);
    st_put(STFILE, "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.1.0.0\r\n");
    rc = st_captured(st_check_run, out, sizeof(out));
    check(rc == 0 && !st_legacy && strstr(out, "Upgrading version 0.1.0.0") != NULL,
          "0.1.0.0 is upgraded", what);
    st_put(STFILE, "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.1.1.0\r\n");
    rc = st_captured(st_check_run, out, sizeof(out));
    check(rc == 0 && !st_legacy && strstr(out, "Upgrading version 0.1.1.0") != NULL,
          "0.1.1.0 is upgraded", what);
    st_put(STFILE, "[RdcUsbSetup]\r\nRdcUsbSetupVersion=" RDCU_PKG_VERSION "\r\n");
    rc = st_captured(st_check_run, out, sizeof(out));
    check(rc == 0, "the same version goes ahead: a rerun completes an upgrade cut short", what);
    st_put(STFILE, "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.1.2.1\r\n");
    rc = st_captured(st_check_run, out, sizeof(out));
    check(rc == SETUP_DOWNGRADE && ST_REFUSE_NEWER == SETUP_DOWNGRADE &&
          strstr(out, "Version 0.1.2.1 is installed") != NULL && strstr(out, "nothing changed") != NULL,
          "a newer version refuses with 6", what);
    st_put(STFILE, "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.1\r\n");
    rc = st_captured(st_check_run, out, sizeof(out));
    check(rc == 1 && strstr(out, STFILE) != NULL && strstr(out, "RDCUINS /SHOW") != NULL &&
          strstr(out, "RDCUUNI") != NULL,
          "a damaged state refuses with 1, naming the file and the ways on", what);
    check(!strcmp(st_get(STFILE), "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.1\r\n") && !st_get(STLOG)[0],
          "a refusal writes nothing, not even the log", what);
    st_gone(STFILE);
    st_gone(SYSFILE);
    st_free(st_s);
}

static void st_save_cases(void)
{
    STATE *s = st_new();
    int at, r, k;
    const char *what = "state transaction";
    char n[96];

    wpath(jn, "RDCUTX.LOG");
    remove(jn);                         /* a section before it may have left one, as freedos does */
    ed_fault = fault_fn;
    reset_faults();
    st_gone(STFILE);
    st_vparse("0.0.9.0", s->ver);
    check(st_save(jn, st_ini, s) == 0 && !strcmp(st_get(STFILE),
          "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.0.9.0\r\n") && !f_there(jn) && ops == 1,
          "the state written through the journal, the journal gone", what);
    reset_faults();
    check(st_save(jn, st_ini, s) == 0 && ops == 0, "a save of the same text makes no transaction", what);
    write_fail = 1;
    st_vparse("0.1.0.0", s->ver);
    r = st_save(jn, st_ini, s);
    check(r == -1 && strstr(st_get(STFILE), "0.0.9.0") != NULL && !f_there(jn) &&
          !st_get("RDCUINSI.$$$")[0], "a failing journal write leaves the state as it was", what);
    /* a reset at each rename of the version's transaction, then the Windows one's: the
       next run's recovery leaves the old state, the version raised, or both changes,
       never a Windows recorded before the version is raised */
    for (at = 1; at <= 4; at++) {
        STATE *o = st_new();
        reset_faults();
        st_gone(STFILE);
        st_vparse("0.0.9.0", s->ver);
        s->nwin = 0;
        st_save(jn, st_ini, s);
        reset_faults();
        crash_op = ED_RENAME;
        crash_at = at;
        if (!setjmp(crash)) {
            st_vparse("0.1.0.0", s->ver);
            st_save(jn, st_ini, s);
            st_add_win(s, "C:\\WINDOWS");
            st_save(jn, st_ini, s);
        }
        reset_faults();
        r = tx_recover(jn, st_ok, NULL) || un_recover(jn, st_ok);
        k = st_read(st_ini, o);
        sprintf(n, "a reset at rename %d", at);
        check(r == 0 && k == 0 && !f_there(jn) &&
              ((o->ver[1] == 0 && o->nwin == 0) || (o->ver[1] == 1 && o->nwin <= 1)) &&
              !st_get("RDCUINSI.$$$")[0] && !st_get("RDCUINSI.RD$")[0],
              "recovered: a whole state, the version raised before a Windows is recorded", n);
        st_free(o);
    }
    /* a reset before the journal names the stage (record 0048, section 10.1): at each file
       made new (the note, the stage, the journal), at each publication (the note's, the
       journal's), and at each line written, which leaves the note, the stage or the journal in
       part. The next run's recovery, in the programs' order, settles the stage by its note or
       puts a part of one aside, and the next save is not refused */
    for (k = 0; k < 3; k++) {
        static const char *const at_what[3] = { "creation", "publication", "written line" };
        int cut = 0;
        for (at = 1; at <= (k == 2 ? 9 : 4); at++) {
            STATE *o = st_new();
            char tn[260], nt[260];
            reset_faults();
            remove(jn);
            st_gone(STFILE);
            st_vparse("0.0.9.0", s->ver);
            s->nwin = 0;
            st_save(jn, st_ini, s);
            reset_faults();
            crash_op = k == 0 ? ED_CREATE : k == 1 ? ED_STEP : ED_WRITE;
            crash_at = at;
            if (!setjmp(crash)) {
                st_vparse("0.1.0.0", s->ver);
                st_save(jn, st_ini, s);
            } else {
                fcloseall();    /* what was written before the cut */
                cut++;
            }
            reset_faults();
            quiet(1);
            r = tx_recover(jn, st_ok, NULL) || un_recover(jn, st_ok);
            quiet(0);
            r = r || st_read(st_ini, o);
            f_aside(tn, jn, "$$$");
            f_aside(nt, jn, "SSG");
            sprintf(n, "a reset at %s %d", at_what[k], at);
            check(r == 0 && (o->ver[1] == 0 || o->ver[1] == 1) && !st_get("RDCUINSI.$$$")[0] &&
                  !f_there(tn) && !f_there(nt) && !f_there(jn),
                  "recovered before the journal: the stage settled by its note, the state whole", n);
            st_vparse("0.1.0.0", s->ver);
            check(st_save(jn, st_ini, s) == 0 && strstr(st_get(STFILE), "0.1.0.0") != NULL,
                  "the next save after a reset before the journal is not refused", n);
            wpath(tn, "RDCUTX.U$0");
            remove(tn);
            st_gone("RDCUINSI.U$0");
            st_free(o);
        }
        check(cut >= (k == 2 ? 6 : 2), "the save was cut before its journal", at_what[k]);
    }
    reset_faults();
    ed_fault = NULL;
    st_gone(STFILE);
    st_free(s);
}

static void st_preflight_cases(void)
{
    static char out[4096];
    char program[] = "RDCUINS.EXE", all[] = "/ALL", nowin[] = "/NOWIN", dirarg[260];
    char *argv[5];
    STATE *s = st_new();
    char d[32];
    int i, rc;
    const char *what = "preflight";

    wpath(setup_journal, "RDCUTX.LOG");
    remove(setup_journal);
    wpath(dirarg, "CONFIG.SYS");
    remove(dirarg);
    wpath(dirarg, "FDCONFIG.SYS");
    remove(dirarg);
    strcpy(dirarg, st_dir);
    argv[0] = program;
    argv[1] = dirarg;
    argv[2] = all;
    argv[3] = NULL;
    st_gone(STLOG);
    st_put(STFILE, "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.2.0.0\r\n");
    setup_installs = setup_recover_calls = 0;
    rc = setup_run_captured(3, argv, out, sizeof(out));
    check(rc == SETUP_DOWNGRADE && setup_recover_calls == 1 && !setup_installs,
          "a newer state refuses with 6 after recovery, before any change", what);
    check(!st_get(STLOG)[0] && !strcmp(st_get(STFILE), "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.2.0.0\r\n"),
          "the refusal writes nothing, not even the log", what);
    remove(setup_journal);
    st_put(STFILE, "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.2\r\n");
    setup_installs = 0;
    rc = setup_run_captured(3, argv, out, sizeof(out));
    check(rc == 1 && !setup_installs && strstr(out, "damaged") != NULL,
          "a damaged state refuses with 1", what);
    remove(setup_journal);
    /* 16 recorded elsewhere and two to set up: the 17th refuses with 1, naming them */
    st_vparse("0.0.9.0", s->ver);
    for (i = 0; i < ST_MAXWIN; i++) {
        sprintf(d, "Q:\\W%d", i + 1);
        st_add_win(s, d);
    }
    wpath(jn, "RDCUTX.LOG");
    st_gone(STFILE);
    st_save(jn, st_ini, s);
    setup_installs = 0;
    rc = setup_run_captured(3, argv, out, sizeof(out));
    check(rc == 1 && !setup_installs && strstr(out, "Q:\\W16") != NULL && !st_get(STLOG)[0],
          "a 17th recorded Windows refuses with 1, naming the recorded ones", what);
    remove(setup_journal);
    argv[2] = nowin;
    setup_installs = 0;
    rc = test_setup_main(3, argv);
    check(rc == 0 && setup_installs == 1 && setup_st && setup_st->nwin == ST_MAXWIN &&
          setup_st->ver[1] == RDCU_PKG_V2, "/NOWIN adds none, and goes ahead with the version set", what);
    remove(setup_journal);
    s->nwin = 14;
    st_save(jn, st_ini, s);
    argv[2] = all;
    setup_installs = 0;
    rc = test_setup_main(3, argv);
    check(rc == 0 && setup_installs == 1, "two set up beside 14 recorded go ahead", what);
    remove(setup_journal);
    /* another folder than the one the driver's line names: the installation moves with its state */
    {
        char other[260], cfgp[260], line[300];

        sprintf(other, "%s/MOVED", st_dir);
        MKDIR(other);
        wpath(cfgp, "CONFIG.SYS");
        sprintf(line, "DEVICE=%s\\RDCUDOS.SYS\r\n", st_dir);
        wfile_path(cfgp, line);
        s->nwin = 2;
        st_set(s, STS_ORIGINALS, "C:\\CONFIG.SYS", "taken");
        st_save(jn, st_ini, s);
        argv[1] = other;
        argv[2] = nowin;
        sprintf(line, "%s/" STFILE, other);
        wfile_path(line, "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.1.0.0\r\n[RdcUsbGroupFiles]\r\nQ:\\W1=Q:\\W1\\RDCUSB.GRP 5 0000000A\r\n");
        setup_installs = 0;
        quiet(1);
        rc = test_setup_main(3, argv);
        quiet(0);
        check(setup_st && st_find(setup_st, STS_GROUPS, "Q:\\W1") < 0,
              "a move back takes out the folder's older group record", what);
        remove(line);
        check(rc == 0 && setup_installs == 1 && setup_st && setup_st->nwin == 2 &&
              !strcmp(setup_st->win[0], "Q:\\W1") && st_find(setup_st, STS_ORIGINALS, "C:\\CONFIG.SYS") >= 0,
              "a move to another folder takes the recorded installations and keys along", what);
        remove(setup_journal);
        /* a full list there, one of it cleaned since, and another recorded here */
        {
            char clean[260];
            STATE *f = st_new();

            sprintf(clean, "%s/W22", st_dir);
            st_win_fresh(clean);
            st_vparse("0.0.9.0", f->ver);
            for (i = 0; i < ST_MAXWIN - 1; i++) {
                sprintf(d, "Q:\\W%d", i + 1);
                st_add_win(f, d);
            }
            st_add_win(f, clean);
            st_save(jn, st_ini, f);
            st_free(f);
            sprintf(line, "%s/" STFILE, other);
            wfile_path(line, "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.1.0.0\r\nRdcUsbSetupWindows1=Q:\\NEW\r\n");
            setup_installs = 0;
            quiet(1);
            rc = test_setup_main(3, argv);
            quiet(0);
            check(rc == 0 && setup_installs == 1 && setup_st && setup_st->nwin == ST_MAXWIN && st_win(setup_st, "Q:\\NEW") >= 0,
                  "a move does not count an installation cleaned since", what);
            remove(line);
            remove(setup_journal);
        }
        st_put(STFILE, "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.2.0.0\r\n");
        setup_installs = 0;
        rc = setup_run_captured(3, argv, out, sizeof(out));
        check(rc == SETUP_DOWNGRADE && !setup_installs, "a newer version there refuses the move", what);
        remove(setup_journal);
        remove(cfgp);
        rmdir(other);
    }
    {
        STATE *a = st_new(), *b = st_new();
        char f[40];

        /* the table filled by Windows cleaned since: their records make room, a listed one's stay */
        st_add_win(b, "S:\\HERE");
        st_set(b, STS_WRITTEN, "S:\\HERE\\WIN.INI", "1 00000001");
        for (i = 1; i < ST_MAXE; i++) {
            sprintf(f, i % 3 == 1 ? "S:\\W%d" : "S:\\W%d\\WIN.INI", i);
            st_set(b, i % 3 == 1 ? STS_GROUPS : i % 3 == 2 ? STS_WRITTEN : STS_ORIGINALS, f,
                   i % 3 == 1 ? "done" : i % 3 == 2 ? "2 00000002" : "kept");
        }
        i = b->n == ST_MAXE;
        st_add_win(b, "S:\\NEW");
        i = i && !st_set(b, STS_WRITTEN, "S:\\NEW\\WIN.INI", "3 00000003") && b->n == ST_MAXE &&
            !st_set(b, STS_ORIGINALS, "S:\\NEW\\WIN.INI", "taken") &&
            !st_set(b, STS_ORIGINALS, "S:\\NEW\\SYSTEM.INI", "taken") &&
            st_find(b, STS_ORIGINALS, "S:\\W3\\WIN.INI") < 0 &&
            st_find(b, STS_WRITTEN, "S:\\HERE\\WIN.INI") >= 0 && st_find(b, STS_WRITTEN, "S:\\NEW\\WIN.INI") >= 0 &&
            st_find(b, STS_GROUPS, "S:\\W1") < 0 && st_find(b, STS_WRITTEN, "S:\\W2\\WIN.INI") < 0;
        check(i, "a full table gives up the records of a Windows cleaned since, never a listed one's", what);
        st_free(b);
        b = st_new();
        for (i = 0; i < ST_MAXWIN; i++) {
            sprintf(d, "R:\\W%d", i + 1);
            st_add_win(a, d);
        }
        st_add_win(b, "R:\\W3");
        st_set(b, STS_GROUPS, "R:\\W3", "done");
        i = st_merge(a, b) == 0 && a->nwin == ST_MAXWIN && st_find(a, STS_GROUPS, "R:\\W3") < 0;
        {
            char live[260], v[24];
            unsigned long crc = pkg_crc(0xFFFFFFFFUL, (const unsigned char *)"x=1\r\n", 5) ^ 0xFFFFFFFFUL;

            wpath(live, "MERGE.INI");
            wfile_path(live, "x=1\r\n");
            sprintf(v, "5 %08lX", crc);
            st_set(a, STS_WRITTEN, live, "1 00000001");
            st_set(b, STS_WRITTEN, live, v);
            i = i && st_merge(a, b) == 0 && !strcmp(a->e[st_find(a, STS_WRITTEN, live)].val, v);
            st_set(b, STS_WRITTEN, live, "2 00000002");
            i = i && st_merge(a, b) == 0 && !strcmp(a->e[st_find(a, STS_WRITTEN, live)].val, v);
            remove(live);
            check(i, "of two records of a file's written bytes the one it matches stays", what);
        }
        st_set(a, STS_GROUPS, "R:\\W3", "done");
        st_set(a, STS_ORIGINALS, "R:\\X.INI", "kept");
        st_set(b, STS_ORIGINALS, "R:\\X.INI", "taken");
        st_set(b, STS_ORIGINALS, "R:\\Y.INI", "taken");
        st_add_win(b, "R:\\NEW");
        i = i && st_merge(a, b) == -1 && st_find(a, STS_GROUPS, "R:\\W3") < 0 &&
            st_find(a, STS_ORIGINALS, "R:\\Y.INI") >= 0 &&
            !strcmp(a->e[st_find(a, STS_ORIGINALS, "R:\\X.INI")].val, "taken");
        check(i, "two states of one installation joined, and too many refused", what);
        st_free(a);
        st_free(b);
    }
    st_gone(STFILE);
    st_free(s);
}

static void st_misc_cases(void)
{
    char p[260];
    const char *what = "state";

    check(pkg_keep("RDCUSND.VOL", 1) && !pkg_keep("RDCUSND.VOL", 0) && !pkg_keep("RDCUDOS.SYS", 1),
          "RDCUSND.VOL is never replaced", what);
    check(tx_name_ok("C:\\RDCUSB\\" STFILE) && tx_name_ok("C:\\RDCUSB\\" STLOG),
          "the journal may record the state file and the log", what);
    /* the log */
    st_gone(STLOG);
    sprintf(p, "%s/%s", st_dir, STLOG);
    lg_open(p);
    lg("RDCUINS %s: installing", RDCU_PKG_VERSION);
    lg("copied %s", "C:\\RDCUSB\\RDCUDOS.SYS");
    lg_open(p);
    lg("edited C:\\CONFIG.SYS");
    lg_open(NULL);
    lg("never");
    check(!strcmp(st_get(STLOG), "RDCUINS " RDCU_PKG_VERSION ": installing\r\ncopied C:\\RDCUSB\\RDCUDOS.SYS\r\n"
                                 "edited C:\\CONFIG.SYS\r\n"),
          "log: one line per call, ended by CR LF, added after the earlier lines", what);
    st_gone(STLOG);
}

static void st_journal_cases(void)
{
    static char out[2048];
    STATE *s = st_new();
    char rd[260];
    FILE *f;
    int r;
    const char *what = "journal state";

    wpath(jn, "RDCUTX.LOG");
    remove(jn);
    ed_fault = fault_fn;
    reset_faults();
    check(tx_state(jn, st_ok, NULL) == TXS_NONE, "no journal: none", what);
    st_gone(STFILE);
    st_vparse("0.0.9.0", s->ver);
    st_save(jn, st_ini, s);
    reset_faults();
    crash_op = ED_RENAME;
    crash_at = 2;
    if (!setjmp(crash)) {
        st_vparse("0.1.0.0", s->ver);
        st_save(jn, st_ini, s);
    }
    reset_faults();
    sprintf(rd, "%s/RDCUINSI.RD$", st_dir);
    quiet(1);
    r = tx_state(jn, st_ok, NULL);
    quiet(0);
    check(r == TXS_SETTLE, "a run cut short that recovery settles", what);
    check(f_there(jn) && f_there(rd) && !st_get(STFILE)[0], "nothing acted on", what);
    f = fopen(rd, "ab");
    if (f) {
        fputs("changed", f);
        fclose(f);
    }
    check(tx_state(jn, st_ok, NULL) == TXS_REFUSE && f_there(rd) && f_there(jn),
          "a rollback copy that is not the journal's is refused, nothing acted on", what);
    remove(rd);
    remove(jn);
    wfile_path(jn, "RDCUTX 2 0000ABCD\nX\tnot\n");
    check(tx_state(jn, st_ok, NULL) == TXS_REFUSE && f_there(jn),
          "a journal not in its form is refused", what);
    remove(jn);
    (void)out;
    st_gone(STFILE);
    /* the save cut short left its stage and the note that names it */
    st_gone("RDCUINSI.$$$");
    wpath(rd, "RDCUTX.SSG");
    check(f_there(rd), "a save cut short after its journal keeps its note for recovery", what);
    remove(rd);
    ed_fault = NULL;
    st_free(s);
}

static int st_hook_calls, st_hook_result;
static int st_hook(void) { st_hook_calls++; return st_hook_result; }
static int st_edit(void) { return 0; }
static int st_edit_cfg(const char *cfg) { (void)cfg; return 0; }
static void st_remove_windows(void) {}

static void st_hook_cases(void)
{
    int r;
    const char *what = "uninstaller";

    wpath(jn, "RDCUTX.LOG");
    remove(jn);
    un_reset();
    un_state = st_hook;
    st_hook_calls = st_hook_result = 0;
    r = un_apply(jn, "", "", 0, 0, st_edit, st_edit_cfg, st_remove_windows, st_edit, NULL, NULL, NULL);
    check(r == 0 && st_hook_calls == 1, "the state hook runs after the edits", what);
    st_hook_result = -1;
    un_reset();
    r = un_apply(jn, "", "", 0, 0, st_edit, st_edit_cfg, st_remove_windows, st_edit, NULL, NULL, NULL);
    check(r == -1 && st_hook_calls == 2, "a failing state hook leaves the removal incomplete", what);
    un_state = NULL;
    /* /K with a file left in a Windows folder: the note stays, so that the next run finds the
       state with the driver's line gone; and goes once nothing is left */
    {
        char kep[260];

        wpath(kep, "RDCUTX.KEP");
        un_reset();
        un_left = 1;
        r = un_apply(jn, "", "C:\\CUSTOM", 1, 0, st_edit, st_edit_cfg, st_remove_windows, st_edit, NULL, NULL, NULL);
        check(r == -1 && f_there(kep), "/K with a file left keeps its note for the next run", what);
        un_left = 0;
        un_reset();
        r = un_apply(jn, "", "C:\\CUSTOM", 1, 0, st_edit, st_edit_cfg, st_remove_windows, st_edit, NULL, NULL, NULL);
        check(r == 0 && !f_there(kep), "/K with nothing left takes its note away", what);
    }
    un_reset();
}

static void st_show_cases(void)
{
    static char out[4096];
    char w1[260], w2[260], w3[260], p[1024];
    const char *found[3];
    FILE *f;
    size_t n;
    const char *what = "/SHOW";

    sprintf(w1, "%s/W1", st_dir);
    sprintf(w2, "%s/W2", st_dir);
    sprintf(w3, "%s/W3", st_dir);
    st_win_fresh(w1);
    st_win_fresh(w2);
    st_win_fresh(w3);
    sprintf(p, "%s/SYSTEM.INI", w1);
    wfile_path(p, "[boot]\r\nmouse.drv=mouse.drv\r\n[RdcUsb]\r\nRdcUsbOldMouse=mouse.drv\r\n");
    sprintf(p, "%s/SYSTEM/RDCUSND.DRV", w3);
    wfile_path(p, "driver");
    sprintf(p, "%s/SYSTEM.RDU", w1);
    wfile_path(p, "[boot]\r\n");
    sprintf(p, "%s/WIN.RDU", w1);
    wfile_path(p, "[windows]\r\n");
    sprintf(p, "%s/SYSTEM.RDU", w2);
    wfile_path(p, "[boot]\r\n");
    sprintf(p, "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.0.9.0\r\nRdcUsbSetupWindows1=%s\r\n"
               "RdcUsbSetupWindows2=%s\r\n\r\n[RdcUsbOriginals]\r\n%s\\SYSTEM.INI=taken\r\n"
               "%s\\SYSTEM.INI=kept\r\n", w1, w2, w1, w2);
    st_put(STFILE, p);
    found[0] = w1;
    found[1] = w2;
    found[2] = w3;
    sprintf(p, "%s/SHOW.OUT", st_dir);
    f = fopen(p, "wb");
    if (f) {
        st_show(f, st_dir, 'Q', "", found, 3);
        fclose(f);
    }
    f = fopen(p, "rb");
    n = f ? fread(out, 1, sizeof(out) - 1, f) : 0;
    if (f)
        fclose(f);
    out[n] = 0;
    remove(p);
    sprintf(p, "  %s: set up", w1);
    check(strstr(out, "This Setup: version " RDCU_PKG_VERSION) != NULL &&
          strstr(out, "Installed: version 0.0.9.0") != NULL, "both versions", what);
    check(strstr(out, p) != NULL, "a recorded installation with the package's files is set up", what);
    sprintf(p, "  %s: nothing of the package is left there", w2);
    check(strstr(out, p) != NULL, "a recorded installation with nothing left is said so", what);
    sprintf(p, "Windows found set up and not recorded:\n  %s\n", w3);
    check(strstr(out, p) != NULL, "an installation found set up and not recorded", what);
    sprintf(p, "  %s\\SYSTEM.RDU (made by Setup)", w1);
    check(strstr(out, p) != NULL, "a kept original with its mark", what);
    sprintf(p, "  %s\\SYSTEM.RDU (was already there)", w2);
    check(strstr(out, p) != NULL, "a kept original that Setup found", what);
    sprintf(p, "  %s\\WIN.RDU (Setup has no record of it)", w1);
    check(strstr(out, p) != NULL, "a kept original with no mark", what);
    /* a driver named by a line of another recorded installation, which no scan found */
    sprintf(p, "%s/SYSTEM/RDCUBEEP.DRV", w2);
    wfile_path(p, "driver");
    sprintf(p, "%s/WIN.INI", w1);
    wfile_path(p, "[windows]\r\n; keep C:\\WIN30\\SYSTEM\\RDCUBEEP.DRV\r\n");
    sprintf(p, "%s/SHOW.OUT", st_dir);
    f = fopen(p, "wb");
    if (f) {
        st_show(f, st_dir, 'Q', "", found, 0);
        fclose(f);
    }
    f = fopen(p, "rb");
    n = f ? fread(out, 1, sizeof(out) - 1, f) : 0;
    if (f)
        fclose(f);
    out[n] = 0;
    remove(p);
    sprintf(p, "  %s: retained", w2);
    check(strstr(out, p) != NULL, "a driver that another recorded installation names is retained", what);
    /* and one that another, which cannot be edited, may name */
    sprintf(p, "%s/WIN.INI", w1);
    wfile_path(p, "[windows]\r\n\032; more\r\n");
    sprintf(p, "%s/SHOW.OUT", st_dir);
    f = fopen(p, "wb");
    if (f) {
        st_show(f, st_dir, 'Q', "", found, 0);
        fclose(f);
    }
    f = fopen(p, "rb");
    n = f ? fread(out, 1, sizeof(out) - 1, f) : 0;
    if (f)
        fclose(f);
    out[n] = 0;
    remove(p);
    sprintf(p, "  %s: retained", w2);
    check(strstr(out, p) != NULL, "a driver that one which cannot be edited may name is retained", what);
    /* the same where its WIN.INI is not there and its SYSTEM.INI is */
    sprintf(p, "%s/WIN.INI", w1);
    remove(p);
    sprintf(p, "%s/SHOW.OUT", st_dir);
    f = fopen(p, "wb");
    if (f) {
        st_show(f, st_dir, 'Q', "", found, 0);
        fclose(f);
    }
    f = fopen(p, "rb");
    n = f ? fread(out, 1, sizeof(out) - 1, f) : 0;
    if (f)
        fclose(f);
    out[n] = 0;
    remove(p);
    sprintf(p, "  %s: retained", w2);
    check(strstr(out, p) != NULL, "a driver that one without its WIN.INI may name is retained", what);
    sprintf(p, "%s/SYSTEM/RDCUBEEP.DRV", w2);
    remove(p);
    st_put(STFILE, "[RdcUsbSetup]\r\n");
    sprintf(p, "%s/SHOW.OUT", st_dir);
    f = fopen(p, "wb");
    if (f) {
        st_show(f, st_dir, 'Q', "", found, 0);
        fclose(f);
    }
    f = fopen(p, "rb");
    n = f ? fread(out, 1, sizeof(out) - 1, f) : 0;
    if (f)
        fclose(f);
    out[n] = 0;
    remove(p);
    check(strstr(out, "is damaged") != NULL, "a damaged state is said so", what);
    st_gone(STFILE);
}

/* ---------------------------------------------------------------- the written bytes, the
   originals, pending cleanup and the group file (design record 0048, sections 10.1, 10.3) */

static int st_any_ok(const char *p)
{
    return !strncmp(p, st_dir, strlen(st_dir));
}

static int st_swap(const char *p)
{
    return f_replace(jn, p);
}

/* the text of a file by its full path, "" where there is none */
static const char *st_file(const char *p)
{
    static char b[4096];
    FILE *f = fopen(p, "rb");
    size_t n = 0;

    if (f) {
        n = fread(b, 1, sizeof(b) - 1, f);
        fclose(f);
    }
    b[n] = 0;
    return b;
}

#define ST_ORIG "[boot]\r\nmouse.drv=mouse.drv\r\n\r\n[boot.description]\r\nmouse.drv=Microsoft, or IBM PS/2\r\n"

/* Setup's save of SYSTEM.INI as t_save makes it: the original's mark, the .RDU taken where
   the mark says so, the edited text through its staged file, the written record after it */
static int st_setup_save(const char *path)
{
    char bak[260], tmp[260];
    TEXT *t = t_new();
    FILE *f;
    int take, r = -1;

    if (t_load_marked(t, path) || sys_install(t, ""))
        goto done;
    take = st_original(jn, path);
    f_aside(bak, path, "RDU");
    if (take < 0 || (take && f_put(path, bak, ocopy, st_swap)))
        goto done;
    f_stage(tmp, path, "$$$");
    f = f_create(tmp);
    if (!f)
        goto done;
    t_write(t, f);
    fclose(f);
    if (f_replace(jn, path) || st_wrote(jn, path))
        goto done;
    r = 0;
done:
    t_free(t);
    return r;
}

/* the uninstaller's two passes over SYSTEM.INI, as ini_edit makes them: 0, or -1 */
static int st_loud;
static int (*st_unfn)(TEXT *, const char *) = sys_remove;
static int st_unsave(const char *win, const char *path)
{
    TEXT *t;
    int pass, r = 0;

    un_reset();
    if (!st_loud)
        quiet(1);
    for (pass = 0; pass < 2 && !r; pass++) {
        un_plan = !pass;
        if (pass && un_begin(jn)) {
            r = -1;
            break;
        }
        t = t_new();
        r = t_load_marked(t, path) || ini_unedit(t, path, st_unfn, win) ||
            un_file(jn, t, path, 1) ? -1 : 0;
        t_free(t);
    }
    if (!r && un_swap(jn))
        r = -1;
    un_plan = 0;
    if (!st_loud)
        quiet(0);
    return r;
}

/* st_unsave's output, for the reasons it gives */
static const char *st_uwin, *st_usys;
static int st_unsave_run(void)
{
    int r;

    st_loud = 1;
    r = st_unsave(st_uwin, st_usys);
    st_loud = 0;
    return r;
}

static void st_values_cases(void)
{
    static const struct { const char *text, *why; } damaged[] = {
        { "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.1.0.0\r\n[RdcUsbWritten]\r\nC:\\CONFIG.SYS=120\r\n",
          "a written record with no CRC-32" },
        { "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.1.0.0\r\n[RdcUsbWritten]\r\nC:\\CONFIG.SYS=012 0A1B2C3D\r\n",
          "a written size with a leading zero" },
        { "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.1.0.0\r\n[RdcUsbWritten]\r\nC:\\CONFIG.SYS=12 0a1b2c3d\r\n",
          "a written CRC-32 not in capitals" },
        { "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.1.0.0\r\n[RdcUsbOriginals]\r\nC:\\CONFIG.SYS=mine\r\n",
          "a mark other than taken or kept" },
        { "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.1.0.0\r\n[RdcUsbGroupFiles]\r\nC:\\WINDOWS=RDCUSB.GRP 9 11223344\r\n",
          "a group file record whose path is not absolute" },
        { "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.1.0.0\r\n[RdcUsbGroupFiles]\r\nC:\\WINDOWS=finished\r\n",
          "a group file record that is neither a file nor done" },
        { NULL, NULL }
    };
    STATE *s = st_new();
    char why[160];
    long size;
    unsigned long crc;
    int i;
    const char *what = "state: the values";

    for (i = 0; damaged[i].text; i++) {
        st_put(STFILE, damaged[i].text);
        sprintf(why, "%s makes the file damaged", damaged[i].why);
        check(st_read(st_ini, s) == ST_DAMAGED, why, what);
    }
    st_put(STFILE, "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.1.0.0\r\n[RdcUsbGroupFiles]\r\nC:\\WINDOWS=done\r\n");
    check(st_read(st_ini, s) == 0 && s->n == 1, "a done mark is read", what);
    check(!st_sizecrc("0 00000000", &size, &crc) && size == 0 && !st_sizecrc("4096 FFFFFFFF", &size, &crc) &&
          size == 4096 && crc == 0xFFFFFFFFUL, "a size and CRC-32 read", what);
    check(st_set(s, STS_WRITTEN, "C:\\AUTOEXEC.BAT", "7 0000000A") == 0 &&
          st_find(s, STS_WRITTEN, "c:\\autoexec.bat") == 1 &&
          st_set(s, STS_WRITTEN, "C:\\AUTOEXEC.BAT", "8 0000000B") == 0 && s->n == 2 &&
          !strcmp(s->e[1].val, "8 0000000B"), "a key set, found in any case, set again in place", what);
    check(st_set(s, STS_ORIGINALS, "C:\\AUTOEXEC.BAT", "maybe") == -1 &&
          st_set(s, STS_ORIGINALS, "AUTOEXEC.BAT", "kept") == -1, "a value or key out of its form not set", what);
    check(st_unset(s, STS_WRITTEN, "C:\\AUTOEXEC.BAT") == 1 && s->n == 1 &&
          st_unset(s, STS_WRITTEN, "C:\\AUTOEXEC.BAT") == 0, "a key taken out", what);
    st_gone(STFILE);
    st_free(s);
}

/* a Windows folder for the restore: SYSTEM.INI holding text, its SYSTEM folder, no .RDU */
static void st_restore_fresh(const char *win, const char *text)
{
    char p[260];

    st_win_fresh(win);
    sprintf(p, "%s/SYSTEM.INI", win);
    wfile_path(p, text);
    sprintf(p, "%s/SYSTEM.RDU", win);
    remove(p);
}

/* the removal of /COMM edits SYSTEM.INI twice: the driver's line, then the record once the
   files are gone. The original goes back whole after the second, unless the file was changed
   between Setup and the first */
static void st_comm_original_cases(void)
{
    static const char orig[] = "[boot]\r\ncomm.drv=comm.drv\r\nshell=progman.exe\r\n";
    static const char set[] = "[boot]\r\ncomm.drv=RDCUCOMM.DRV\r\nshell=progman.exe\r\n"
                              "[RdcUsbComm]\r\nRdcUsbOldComm=+0comm.drv=comm.drv\r\nRdcUsbCommHelper=1\r\n";
    char win[260], sys[260], bak[260], text[400];
    int pass, k;
    const char *what = "originals";

    ed_fault = NULL;
    wpath(jn, "RDCUTX.LOG");
    remove(jn);
    sprintf(win, "%s\\W20", st_dir);
    sprintf(sys, "%s\\SYSTEM.INI", win);
    sprintf(bak, "%s\\SYSTEM.RDU", win);
    ed_copy = ocopy;
    for (pass = 0; pass < 2; pass++) {
        STATE *s = st_new();

        st_restore_fresh(win, orig);
        st_gone(STFILE);
        st_vparse("0.1.0.0", s->ver);
        st_cur = s;
        strcpy(st_curpath, st_ini);
        check(st_original(jn, sys) == 1 && !ocopy(sys, bak), "the original of /COMM taken", what);
        wfile_path(sys, set);
        check(st_wrote(jn, sys) == 0, "/COMM's edit recorded", what);
        if (pass) {
            /* a section the removal takes out whole: the text is the original's again */
            sprintf(text, "%s[RdcUsb]\r\nRdcUsbAddedAux=\r\n", set);
            wfile_path(sys, text);
        }
        st_unfn = sys_remove;
        k = st_unsave(win, sys);
        check(k == 0 && f_there(bak) && strstr(st_file(sys), "RdcUsbOldComm") != NULL,
              "the first edit leaves the record and the original", what);
        st_unfn = comm_finish;
        k = st_unsave(win, sys);
        st_unfn = sys_remove;
        if (!pass)
            check(k == 0 && !strcmp(st_file(sys), orig) && !f_there(bak) && st_find(s, STS_ORIGINALS, sys) < 0,
                  "the second gives the original back whole", what);
        else
            check(k == 0 && f_there(bak) && !strcmp(st_file(sys), orig) && st_find(s, STS_ORIGINALS, sys) >= 0,
                  "a file changed since Setup keeps the original beside it", what);
        remove(bak);
        st_cur = NULL;
        st_curpath[0] = 0;
        st_free(s);
    }
    st_gone(STFILE);
}

static void st_original_cases(void)
{
    char win[260], sys[260], bak[260];
    STATE *s = st_new(), *o = st_new();
    int r;
    const char *what = "originals";

    ed_fault = NULL;
    wpath(jn, "RDCUTX.LOG");
    remove(jn);
    sprintf(win, "%s\\W5", st_dir);
    sprintf(sys, "%s\\SYSTEM.INI", win);
    sprintf(bak, "%s\\SYSTEM.RDU", win);
    st_restore_fresh(win, ST_ORIG);
    st_gone(STFILE);
    st_vparse("0.1.0.0", s->ver);
    st_cur = s;
    strcpy(st_curpath, st_ini);
    ed_copy = ocopy;
    /* a first original: the mark taken written before the .RDU */
    r = st_original(jn, sys);
    check(r == 1 && !f_there(bak) && st_read(st_ini, o) == 0 &&
          st_find(o, STS_ORIGINALS, sys) >= 0 && !strcmp(o->e[st_find(o, STS_ORIGINALS, sys)].val, "taken"),
          "a first original: the mark taken saved before the copy", what);
    /* a mark whose .RDU is missing counts as none */
    check(st_original(jn, sys) == 1, "a mark whose .RDU is missing counts as none", what);
    check(st_setup_save(sys) == 0 && !strcmp(st_file(bak), ST_ORIG) &&
          st_find(s, STS_WRITTEN, sys) >= 0, "Setup's edit: the original taken, the written bytes recorded", what);
    /* a rerun keeps the original and its mark, the record after its own edit */
    check(st_original(jn, sys) == 0 && !strcmp(st_file(bak), ST_ORIG), "a kept original is never replaced", what);
    /* an .RDU found with no key is marked kept */
    st_unset(s, STS_ORIGINALS, sys);
    check(st_original(jn, sys) == 0 && !strcmp(s->e[st_find(s, STS_ORIGINALS, sys)].val, "kept") &&
          st_read(st_ini, o) == 0 && st_find(o, STS_ORIGINALS, sys) >= 0,
          "an .RDU found with no mark is marked kept, and saved", what);
    /* CONFIG.SYS through the boot edits' transaction: never replaced, recorded after */
    {
        char cfg[260], cbak[260];
        TEXT *c = t_new();
        sprintf(cfg, "%s\\CONFIG.SYS", st_dir);
        sprintf(cbak, "%s\\CONFIG.RDU", st_dir);
        wfile_path(cfg, "FILES=30\r\nDEVICE=C:\\RDCUSB\\RDCUDOS.SYS\r\n");
        t_load(c, cfg);
        wfile_path(cfg, "FILES=30\r\n");
        wfile_path(cbak, "FILES=10\r\n");
        check(ini_save_config(jn, NULL, NULL, 0, cfg, c, 1) == 0 && !strcmp(st_file(cbak), "FILES=10\r\n") &&
              st_find(s, STS_ORIGINALS, cfg) >= 0 && !strcmp(s->e[st_find(s, STS_ORIGINALS, cfg)].val, "kept"),
              "CONFIG.SYS's kept original is never replaced by Setup's edit", what);
        check(st_find(s, STS_WRITTEN, cfg) >= 0 && strstr(st_get(STFILE), "CONFIG.SYS=") != NULL,
              "CONFIG.SYS's edit recorded after it", what);
        remove(cbak);
        st_unset(s, STS_ORIGINALS, cfg);
        check(ini_save_config(jn, NULL, NULL, 0, cfg, c, 1) == 0 && f_there(cbak) &&
              !strcmp(s->e[st_find(s, STS_ORIGINALS, cfg)].val, "taken"),
              "CONFIG.SYS's first original taken with its mark", what);
        t_free(c);
        remove(cfg);
        remove(cbak);
    }
    st_cur = NULL;
    check(st_original(jn, sys) == 0, "with no state an .RDU is never taken again", what);
    remove(bak);
    check(st_original(jn, sys) == 1, "with no state a first original is taken", what);
    st_cur = NULL;
    st_curpath[0] = 0;
    st_gone(STFILE);
    st_free(o);
    st_free(s);
}

/* a SYSTEM.INI set up as Setup makes it, from text; the state in memory and in st_ini */
static STATE *st_restore_setup(const char *win, const char *sys, const char *text)
{
    STATE *s = st_new();

    st_restore_fresh(win, text);
    st_gone(STFILE);
    st_vparse("0.1.0.0", s->ver);
    st_cur = s;
    strcpy(st_curpath, st_ini);
    if (st_setup_save(sys))
        printf("FAIL: setup of %s\n", sys);
    return s;
}

static void st_append(const char *path, const char *text)
{
    FILE *f = fopen(path, "ab");
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}

static void st_restore_cases(void)
{
    char win[260], sys[260], bak[260], p[260], own[260], was[4096];
    STATE *s;
    const char *what = "whole original";

    wpath(jn, "RDCUTX.LOG");
    remove(jn);
    ed_copy = ocopy;
    ed_fault = NULL;
    sprintf(win, "%s\\W6", st_dir);
    sprintf(sys, "%s\\SYSTEM.INI", win);
    sprintf(bak, "%s\\SYSTEM.RDU", win);
    /* all three tests hold: given back whole, the .RDU and its keys gone */
    s = st_restore_setup(win, sys, ST_ORIG);
    check(st_unsave(win, sys) == 0 && !strcmp(st_file(sys), ST_ORIG) && !f_there(bak) &&
          st_find(s, STS_ORIGINALS, sys) < 0 && st_find(s, STS_WRITTEN, sys) < 0 &&
          strstr(st_get(STFILE), "SYSTEM.INI") == NULL,
          "all three tests hold: the original back whole, its .RDU and keys deleted", what);
    /* a rerun after its predecessor's removal takes a fresh original */
    st_restore_fresh(win, ST_ORIG "[386Enh]\r\nx=1\r\n");
    check(st_setup_save(sys) == 0 && !strcmp(st_file(bak), ST_ORIG "[386Enh]\r\nx=1\r\n") &&
          st_unsave(win, sys) == 0 && !strcmp(st_file(sys), ST_ORIG "[386Enh]\r\nx=1\r\n") && !f_there(bak),
          "a rerun after a predecessor's removal takes a fresh original and gives it back", what);
    st_free(s);
    /* another package's edit after this one's, removed first: the bytes are this package's
       again, and the original comes back whole */
    s = st_restore_setup(win, sys, ST_ORIG);
    strcpy(was, st_file(sys));
    st_append(sys, "[Other]\r\nkey=1\r\n");
    wfile_path(sys, was);
    check(st_unsave(win, sys) == 0 && !strcmp(st_file(sys), ST_ORIG) && !f_there(bak),
          "another package's edit removed before this one's: the original back whole", what);
    st_free(s);
    /* the other package's edit still there: line by line, the original kept */
    s = st_restore_setup(win, sys, ST_ORIG);
    st_append(sys, "[Other]\r\nkey=1\r\n");
    check(st_unsave(win, sys) == 0 && strstr(st_file(sys), "[Other]\r\nkey=1") != NULL &&
          strstr(st_file(sys), "RdcUsb") == NULL && strstr(st_file(sys), "mouse.drv=mouse.drv") != NULL &&
          !strcmp(st_file(bak), ST_ORIG),
          "another package's edit after this one's: key by key, the original kept", what);
    st_free(s);
    /* a key of the user's inside this package's own section, which the reversal leaves: the
       written test refuses the whole original */
    s = st_restore_setup(win, sys, ST_ORIG);
    st_append(sys, "RdcUsbExtra=1\r\n");
    st_uwin = win;
    st_usys = sys;
    check(st_captured(st_unsave_run, was, sizeof(was)) == 0 && strstr(st_file(sys), "RdcUsbExtra=1") != NULL &&
          strstr(st_file(sys), "RdcUsbOld") == NULL && f_there(bak) &&
          strstr(was, "changed since this package wrote it") != NULL,
          "a change since this package's edit: the written test refuses the whole original", what);
    st_free(s);
    /* an uninstall that keeps a copy of a file with later changes drops a stale mark first */
    s = st_restore_setup(win, sys, ST_ORIG);
    remove(bak);
    check(st_unsave(win, sys) == 0 && f_there(bak) && st_find(s, STS_ORIGINALS, sys) < 0 &&
          strstr(st_get(STFILE), "SYSTEM.INI=taken") == NULL,
          "the uninstaller's copy of a changed file: a stale mark taken out first", what);
    st_free(s);
    /* no written record: line by line */
    s = st_restore_setup(win, sys, ST_ORIG);
    st_unset(s, STS_WRITTEN, sys);
    check(st_unsave(win, sys) == 0 && !strcmp(st_file(sys), ST_ORIG) && f_there(bak),
          "no written record: key by key, the original kept", what);
    st_free(s);
    /* a kept original is never used for a whole restore */
    s = st_restore_setup(win, sys, ST_ORIG);
    st_set(s, STS_ORIGINALS, sys, "kept");
    check(st_unsave(win, sys) == 0 && f_there(bak) && st_find(s, STS_ORIGINALS, sys) >= 0,
          "an original marked kept: key by key, the original kept", what);
    st_free(s);
    /* another rdc package's mouse driver saved: valid while its owner file lists it */
    sprintf(own, "%s/PLATOWN.LST", st_dir);
    sprintf(p, "3 %s\r\n", win);
    wfile_path(own, p);
    strcpy(ed_platown, own);
    s = st_restore_setup(win, sys, "[boot]\r\nmouse.drv=platmou.drv\r\n");
    sprintf(p, "%s/SYSTEM/PLATMOU.DRV", win);
    wfile_path(p, "driver");
    check(st_unsave(win, sys) == 0 && !strcmp(st_file(sys), "[boot]\r\nmouse.drv=platmou.drv\r\n") &&
          !f_there(bak), "a saved driver of another rdc package that its owner lists: put back whole", what);
    st_free(s);
    s = st_restore_setup(win, sys, "[boot]\r\nmouse.drv=platmou.drv\r\n");
    remove(own);
    check(st_captured(st_unsave_run, was, sizeof(was)) == 0 && strstr(st_file(sys), "mouse.drv=mouse.drv") != NULL &&
          strstr(st_file(sys), "platmou") == NULL && f_there(bak) && strstr(was, "a saved value is not valid") &&
          strstr(was, "mouse.drv=mouse.drv written: the saved platmou.drv is not valid"),
          "its owner file gone, its driver left in SYSTEM: mouse.drv written, the original kept", what);
    st_free(s);
    ed_platown[0] = 0;
    sprintf(p, "%s/SYSTEM/PLATMOU.DRV", win);
    remove(p);
    st_cur = NULL;
    st_curpath[0] = 0;
    st_gone(STFILE);
}

static int st_line(TEXT *t, const char *line)
{
    int i;

    for (i = 0; i < t->n; i++)
        if (!strcmp(t->l[i], line))
            return 1;
    return 0;
}

static void st_table_cases(void)
{
    static const char sys0[] = "[boot]\r\nmouse.drv=rdcumous.drv\r\nsound.drv=rdcubeep.drv\r\n"
        "[boot.description]\r\nmouse.drv=" MOUSEDESC "\r\n[drivers]\r\nwave=rdcusnd.drv\r\nmidi=rdcusnd.drv\r\n"
        "aux=rdcusnd.drv\r\n[RdcUsb]\r\nRdcUsbOldMouse=gone.drv\r\nRdcUsbOldMouseDesc=Gone\r\n"
        "RdcUsbOldSound=gone.drv\r\nRdcUsbOldWave=here.drv\r\nRdcUsbOldMidi=gone.drv\r\nRdcUsbOldAux=\r\n";
    char win[260], p[260];
    TEXT *t = t_new();
    STATE *s = st_new();
    const char *what = "key by key";

    sprintf(win, "%s\\W7", st_dir);
    st_restore_fresh(win, "");
    sprintf(p, "%s/SYSTEM/HERE.DRV", win);
    wfile_path(p, "driver");
    sprintf(p, "%s/SYSTEM.INI", win);
    wfile_path(p, sys0);
    t_load(t, p);
    st_cur = s;
    quiet(1);
    sys_remove(t, win);
    quiet(0);
    check(st_line(t, "mouse.drv=mouse.drv"), "a saved mouse driver that is gone: mouse.drv written", what);
    check(st_line(t, "sound.drv=sound.drv"), "a saved sound driver that is gone: sound.drv written", what);
    check(st_line(t, "wave=here.drv"), "a saved driver that is there: put back", what);
    check(!st_line(t, "midi=gone.drv") && !st_line(t, "midi=rdcusnd.drv"),
          "a saved [drivers] driver that is gone: the key removed", what);
    check(!st_line(t, "aux=rdcusnd.drv") && !st_line(t, "aux="), "a key saved as absent: removed", what);
    check(st_line(t, "mouse.drv=" DEFDESC), "this package's description: Windows' own written with mouse.drv", what);
    t_free(t);
    /* a description changed since is left */
    t = t_new();
    wfile_path(p, "[boot]\r\nmouse.drv=rdcumous.drv\r\n[boot.description]\r\nmouse.drv=Mine\r\n"
               "[RdcUsb]\r\nRdcUsbOldMouse=mouse.drv\r\nRdcUsbOldMouseDesc=Theirs\r\n");
    t_load(t, p);
    quiet(1);
    sys_remove(t, win);
    quiet(0);
    check(st_line(t, "mouse.drv=Mine") && !st_line(t, "mouse.drv=Theirs"),
          "a description changed since is left", what);
    t_free(t);
    /* [boot] mouse.drv alone changed since: this package's description does not stay behind */
    t = t_new();
    wfile_path(p, "[boot]\r\nmouse.drv=other.drv\r\n[boot.description]\r\nx=1\r\nmouse.drv=" MOUSEDESC "\r\n"
               "[RdcUsb]\r\nRdcUsbOldMouse=mouse.drv\r\nRdcUsbOldMouseDesc=Theirs\r\n");
    t_load(t, p);
    quiet(1);
    sys_remove(t, win);
    quiet(0);
    check(st_line(t, "mouse.drv=other.drv") && !st_line(t, "mouse.drv=" MOUSEDESC) &&
          !st_line(t, "mouse.drv=Theirs") && st_line(t, "x=1"),
          "another mouse driver chosen since: the package's description goes", what);
    t_free(t);
    t = t_new();
    wfile_path(p, "[boot]\r\nmouse.drv=mouse.drv\r\n[boot.description]\r\nmouse.drv=" MOUSEDESC "\r\n"
               "[RdcUsb]\r\nRdcUsbOldMouse=mouse.drv\r\nRdcUsbOldMouseDesc=Theirs\r\n");
    t_load(t, p);
    quiet(1);
    sys_remove(t, win);
    quiet(0);
    check(st_line(t, "mouse.drv=Theirs"), "the saved driver chosen again: its description put back", what);
    t_free(t);
    /* the communications driver's saved line */
    t = t_new();
    wfile_path(p, "[boot]\r\ncomm.drv=RDCUCOMM.DRV\r\n[RdcUsbComm]\r\nRdcUsbOldComm=+comm.drv=gone.drv\r\n");
    t_load(t, p);
    quiet(1);
    sys_remove(t, win);
    quiet(0);
    check(st_line(t, "comm.drv=comm.drv"), "a saved communications driver that is gone: comm.drv written", what);
    t_free(t);
    t = t_new();
    wfile_path(p, "[boot]\r\ncomm.drv=RDCUCOMM.DRV\r\n[RdcUsbComm]\r\nRdcUsbOldComm=+comm.drv=COMM.DRV ; own\r\n");
    t_load(t, p);
    quiet(1);
    sys_remove(t, win);
    quiet(0);
    check(st_line(t, "comm.drv=COMM.DRV ; own"), "Windows' own communications driver: its saved line put back", what);
    t_free(t);
    st_cur = NULL;
    st_free(s);
    sprintf(p, "%s/SYSTEM/HERE.DRV", win);
    remove(p);
}

static void st_valid_cases(void)
{
    char win[260], p[260], own[260];
    const char *what = "saved value";

    sprintf(win, "%s\\W8", st_dir);
    st_win_fresh(win);
    sprintf(p, "%s/SYSTEM/LOGIMOUS.DRV", win);
    wfile_path(p, "driver");
    sprintf(p, "%s/SYSTEM/RDCFOO.DRV", win);
    wfile_path(p, "driver");
    sprintf(p, "%s/SYSTEM/RDCMOU.DRV", win);
    wfile_path(p, "driver");
    check(sav_valid(win, 'm', "MOUSE.DRV") && sav_valid(win, 's', "sound.drv") && sav_valid(win, 'c', "comm.drv") &&
          !sav_valid(win, 'd', "mouse.drv"), "Windows' own driver for its slot", what);
    check(sav_valid(win, 'm', "logimous.drv") && !sav_valid(win, 'm', "nothere.drv"),
          "a driver of no rdc package: valid only where it is in SYSTEM", what);
    check(!sav_valid(win, 'm', "rdcfoo.drv"), "an rdc package's other file is not valid", what);
    sprintf(p, "%s\\SYSTEM\\LOGIMOUS.DRV", win);
    check(sav_valid(win, 'm', p) && !sav_valid(win, 'm', "C:\\ELSE\\LOGIMOUS.DRV"),
          "a path is valid only where it names the SYSTEM folder's driver", what);
    check(sav_valid(win, 'd', ""), "a key saved as absent is always valid", what);
    sprintf(own, "%s/RDCHOWN.INI", st_dir);
    ed_hidown[0] = 0;
    check(!sav_valid(win, 'm', "RDCMOU.DRV"), "rdc-winhid's driver with no owner file is not valid", what);
    wfile_path(own, "[RDCMOU]\r\nOwner=rdchid\r\nPath=WINDOWS\\SYSTEM\\RDCMOU.DRV\r\n");
    strcpy(ed_hidown, own);
    check(sav_valid(win, 'm', "rdcmou.drv"), "rdc-winhid's driver that its owner file lists is valid", what);
    wfile_path(own, "[RDCHID]\r\nOwner=rdchid\r\nPath=RDCHDRV.SYS\r\n");
    check(!sav_valid(win, 'm', "rdcmou.drv"), "an owner file that no longer lists it: not valid", what);
    remove(own);
    ed_hidown[0] = 0;
}

static void st_pending_cases(void)
{
    char win[260], p[260];
    STATE *s = st_new();
    int state[20], tries[20], order[16], todo, i, m, first, second;
    unsigned char rec[20];
    const char *what = "pending cleanup";

    sprintf(win, "%s/W9", st_dir);
    st_win_fresh(win);
    sprintf(p, "%s/SYSTEM/RDCUSND.DRV", win);
    wfile_path(p, "driver");
    sprintf(p, "%s/SYSTEM.INI", win);
    wfile_path(p, "[mci]\r\nWaveAudio=rdcusnd.drv\r\n");
    check(win_pending(win) == WIN_KEPT && !strcmp(win_kept_files(), "RDCUSND.DRV"),
          "a driver that a line still names: retained, the file named", what);
    wfile_path(p, "[drivers]\r\nwave=rdcusnd.drv\r\n");
    check(win_pending(win) == WIN_LEFT, "the package's [drivers] value is left", what);
    wfile_path(p, "[boot]\r\nmouse.drv=mouse.drv\r\n");
    check(win_pending(win) == WIN_FILES, "a driver that no line names: incomplete", what);
    wfile_path(p, "[mci]\r\nWaveAudio=rdcusnd.drv\r\n");
    sprintf(p, "%s/SYSTEM/RDCUMOUS.DRV", win);
    wfile_path(p, "driver");
    check(win_pending(win) == WIN_FILES, "one driver named and one not: incomplete, not retained", what);
    remove(p);
    sprintf(p, "%s/SYSTEM.INI", win);
    /* the choice: entries left first, recorded first, then the incomplete ones */
    for (i = 0; i < 20; i++) {
        state[i] = i < 3 ? WIN_FILES : i < 6 ? WIN_KEPT : WIN_LEFT;
        rec[i] = (unsigned char)(i % 2);
    }
    memset(tries, 0, sizeof(tries));
    m = un_choose(state, rec, tries, 20, 16, order, &todo);
    check(m == 16 && todo == 17 && order[0] == 7 && rec[order[6]] && !rec[order[7]] &&
          state[order[13]] == WIN_LEFT && order[14] == 1 && order[15] == 0,
          "more than 16: 16 taken, entries first and recorded first, the incomplete last", what);
    /* one that a batch left pending comes after every one that none did */
    tries[order[0]] = 2;
    tries[order[1]] = 1;
    first = order[0];
    second = order[1];
    m = un_choose(state, rec, tries, 20, 16, order, &todo);
    for (i = 0; i < 16 && order[i] != first; i++)
        ;
    check(m == 16 && i == 16 && order[15] == second && state[order[14]] == WIN_FILES,
          "those a batch left pending wait for every other one", what);
    memset(tries, 0, sizeof(tries));
    m = un_choose(state, rec, tries, 6, 16, order, &todo);
    check(m == 3 && todo == 3 && order[0] == 1, "the retained are not taken nor counted", what);
    /* the references of an installation this run does not clean */
    {
        static const char *const names[] = { "RDCUSND.DRV", "RDCUWHL.EXE", NULL };
        un_watch(names);
        wfile_path(p, "[mci]\r\n; RDCUSND.DRV\r\n");
        un_refs_in(win);
        check(un_ref("RDCUSND.DRV") && !un_ref("RDCUWHL.EXE") && drv_named("RDCUSND.DRV"),
              "the references of an installation not cleaned keep its files", what);
        un_watch(NULL);
    }
    st_win_fresh(win);
    st_free(s);
}

static int grp_kept_all(const char *win, const char *file) { (void)win; (void)file; return 1; }
static int grp_kept_later(const char *win, const char *file) { (void)win; (void)file; return GRP_LATER; }
static int grp_kept_unread(const char *win, const char *file) { (void)win; (void)file; return -1; }
static int grp_cur_path(const char *path, char *out)
{
    sprintf(out, "%.2s\\CUR\\%s", path, path + 2);
    return 0;
}

static void st_group_cases(void)
{
    char win[260], grp[260], file[260], p[260], key[16];
    STATE *s = st_new();
    int k;
    const char *what = "group file record";

    wpath(jn, "RDCUTX.LOG");
    remove(jn);
    sprintf(win, "%s\\W10", st_dir);
    st_win_fresh(win);
    st_group(win, GRPNAME);
    path_join(grp, win, "RDCUSB.GRP");
    st_gone(STFILE);
    st_vparse("0.1.0.0", s->ver);
    st_cur = s;
    strcpy(st_curpath, st_ini);
    check(grp_settle(win, file) == GS_NONE, "no record: the group cleanup as built", what);
    check(grp_record(jn, win, grp) == 0 && strstr(st_get(STFILE), "RDCUSB.GRP") != NULL,
          "the record written before the edit, in its own transaction", what);
    check(grp_settle(win, file) == GS_KEEP && !stricmp(file, grp),
          "the entry and the file as recorded: the cleanup as built, the record kept", what);
    st_append(grp, "x");
    check(grp_settle(win, file) == GS_LEFT, "an entry naming a changed file: left", what);
    sprintf(p, "%s/PROGMAN.INI", win);
    wfile_path(p, "[Groups]\r\n");
    check(grp_settle(win, file) == GS_STAY, "no entry, the file changed: left", what);
    check(win_pending(win) == WIN_CLEAN, "a recorded file that was changed since is nothing to clean", what);
    st_group(win, GRPNAME);
    grp_record(jn, win, grp);
    wfile_path(p, "[Groups]\r\n");
    check(grp_settle(win, file) == GS_GONE, "no entry, the file unchanged: deleted", what);
    check(win_pending(win) == WIN_FILES,
          "a recorded file with no entry left is incomplete, chosen after those with entries", what);
    /* the recorded group by its own entry, whatever other group has its title */
    wfile_path(p, "[Groups]\r\nGroup1=OTHER.GRP\r\nGroup2=RDCUSB.GRP\r\n");
    check(grp_settle(win, file) == GS_KEEP && win_pending(win) == WIN_LEFT && pm_entry(win, file, key) &&
          !strcmp(key, "Group2"), "the recorded group is cleaned by its own entry", what);
    wfile_path(p, "[Groups]\r\n");
    check(!pm_entry(win, file, key), "no entry names the recorded file", what);
    /* a deletion that fails keeps the record for the next run, and the state with it */
    un_left = 0;
    ed_fault = fault_fn;
    reset_faults();
    remove_fail = 1;
    quiet(1);
    k = grp_gone(jn, win, grp);
    quiet(0);
    reset_faults();
    ed_fault = NULL;
    check(k == 1 && f_there(grp) && grp_settle(win, file) == GS_GONE && un_left &&
          strstr(st_get(STFILE), "=done") == NULL,
          "a group file that cannot be deleted keeps its record, never a done mark", what);
    quiet(1);
    k = uni_incomplete(0, 1) == 1 && uni_incomplete(0, 0) == 1 && uni_incomplete(-1, 0) == 1;
    un_left = 0;
    k = k && uni_incomplete(0, 1) == 0 && uni_incomplete(-1, 1) == 1;
    quiet(0);
    check(k, "a group file that cannot be deleted leaves the removal incomplete, with /K too", what);
    quiet(1);
    k = grp_gone(jn, win, grp);
    quiet(0);
    check(k == 0 && !f_there(grp) && grp_settle(win, file) == GS_DONE && !un_left,
          "a group file deleted: the record replaced by a done mark", what);
    st_group(win, GRPNAME);
    grp_record(jn, win, grp);
    wfile_path(p, "[Groups]\r\n");
    remove(grp);
    check(grp_settle(win, file) == GS_STAY && win_pending(win) == WIN_CLEAN,
          "no entry and no file: nothing left", what);
    check(grp_unrecord(jn, win, 1) == 0 && grp_settle(win, file) == GS_DONE &&
          strstr(st_get(STFILE), "=done") != NULL, "the record replaced by a done mark", what);
    st_group(win, GRPNAME);
    check(win_pending(win) == WIN_CLEAN, "after a done mark a group of that name is the user's", what);
    /* Setup, before it asks for a new group: the mark goes, and with a removal that did not
       finish its file too, so that the new group is the package's */
    check(grp_fresh(jn, win) == 0 && grp_settle(win, file) == GS_NONE && win_pending(win) == WIN_LEFT &&
          strstr(st_get(STFILE), "=done") == NULL, "Setup's new group takes the done mark out", what);
    grp_record(jn, win, grp);
    wfile_path(p, "[Groups]\r\n");
    quiet(1);
    k = grp_fresh(jn, win);
    quiet(0);
    check(k == 0 && !f_there(grp) && grp_settle(win, file) == GS_NONE,
          "Setup's new group deletes the file of a removal that did not finish", what);
    /* a group file that cannot be looked at is not one that was changed */
    st_group(win, GRPNAME);
    grp_record(jn, win, grp);
    wfile_path(p, "[Groups]\r\n");
    remove(grp);
    MKDIR(grp);
    quiet(1);
    k = grp_settle(win, file) == -1 && grp_fresh(jn, win) == 1 && strstr(st_get(STFILE), "RDCUSB.GRP") != NULL;
    quiet(0);
    rmdir(grp);
    check(k, "a group file that cannot be read keeps its record, and Setup asks for no group", what);
    grp_unrecord(jn, win, 0);
    /* where that file cannot be deleted no group is asked for, and the record stays */
    st_group(win, GRPNAME);
    grp_record(jn, win, grp);
    wfile_path(p, "[Groups]\r\n");
    ed_fault = fault_fn;
    reset_faults();
    remove_fail = 1;
    quiet(1);
    k = grp_fresh(jn, win);
    quiet(0);
    reset_faults();
    ed_fault = NULL;
    check(k == 1 && f_there(grp) && grp_settle(win, file) == GS_GONE,
          "a removal that cannot be finished: Setup asks for no group, the record kept", what);
    st_group(win, GRPNAME);
    grp_unrecord(jn, win, 1);
    check(grp_unrecord(jn, win, 0) == 0 && grp_settle(win, file) == GS_NONE, "the record taken out", what);
    /* another installation's entry keeps the file: its own removal deletes it */
    st_group(win, GRPNAME);
    grp_record(jn, win, grp);
    wfile_path(p, "[Groups]\r\n");
    ed_grp_kept = grp_kept_all;
    quiet(1);
    k = grp_gone(jn, win, grp);
    quiet(0);
    check(k == 0 && f_there(grp) && grp_settle(win, file) == GS_DONE,
          "a group file that another installation names is kept, the record a done mark", what);
    /* one a later run cleans: the record stays, so that the run deletes the file */
    grp_record(jn, win, grp);
    ed_grp_kept = grp_kept_later;
    un_left = 0;
    quiet(1);
    k = grp_gone(jn, win, grp) == 1 && !un_left && f_there(grp) && grp_settle(win, file) == GS_GONE &&
        win_pending(win) == WIN_FILES;
    quiet(0);
    check(k, "a group file that a later run's installation names keeps its record for that run", what);
    /* one that cannot be read may name it: the record stays with the file, for a later run */
    grp_record(jn, win, grp);
    ed_grp_kept = grp_kept_unread;
    un_left = 0;
    quiet(1);
    k = grp_gone(jn, win, grp) == 1 && un_left && f_there(grp) && grp_settle(win, file) == GS_GONE;
    un_left = 0;
    k = k && grp_fresh(jn, win) == 1 && f_there(grp) && grp_settle(win, file) == GS_GONE;
    quiet(0);
    check(k, "a group file that an unreadable installation may name keeps its record too", what);
    ed_grp_kept = grp_kept_all;
    quiet(1);
    k = grp_fresh(jn, win);
    quiet(0);
    ed_grp_kept = NULL;
    check(k == 1 && f_there(grp) && grp_settle(win, file) == GS_GONE,
          "Setup keeps a group file that another installation names, with its record, and asks for no group", what);
    grp_unrecord(jn, win, 0);
    check(pm_in_win("C:\\WINDOWS", "c:\\windows\\X.GRP") && pm_in_win("C:\\", "C:\\X.GRP") &&
          !pm_in_win("C:\\WINDOWS", "C:\\WINDOWS\\SUB\\X.GRP") && !pm_in_win("C:\\WINDOWS", "C:\\WINDOWS2\\X.GRP") &&
          !pm_in_win("C:\\WINDOWS", "D:\\WINDOWS\\X.GRP"), "a group file in Windows' own folder told from another", what);
    /* a [Groups] value from the drive's root, which has no drive letter */
    check(pm_file("D:\\WIN", "\\WIN\\RDCUSB.GRP", file) && !strcmp(file, "D:\\WIN\\RDCUSB.GRP") &&
          pm_file("D:\\WIN", "\\\\SRV\\W\\X.GRP", file) && !strcmp(file, "\\\\SRV\\W\\X.GRP") &&
          pm_file("D:\\WIN", "X.GRP", file) && path_join(p, "D:\\WIN", "X.GRP") && !stricmp(file, p),
          "a group file named from the drive's root is on Windows' drive", what);
    {
        int (*was)(const char *, char *) = comm_fullpath;

        comm_fullpath = grp_cur_path;
        k = pm_file("D:\\WIN", "D:X.GRP", file) && !strcmp(file, "D:\\CUR\\X.GRP");
        comm_fullpath = was;
        check(k, "a group file named from a drive's current folder is found there", what);
    }
    check(grp_record(jn, win, "\\\\SRV\\W\\X.GRP") == 0 && grp_settle(win, file) == GS_NONE,
          "a group file the state cannot name gets no record, and stops nothing", what);
    sprintf(p, "%s/PROGMAN.INI", win);
    if (win[1] == ':') {
        char line[300];

        sprintf(line, "[Groups]\r\nGroup1=%s\\RDCUSB.GRP\r\n", win + 2);
        wfile_path(p, line);
        check(win_pending(win) == WIN_LEFT && pm_entry(win, grp, key) == 1 &&
              pm_file(win, line + 17, file), "an entry from the drive's root is the package's", what);
    }
    remove(p);
    MKDIR(p);
    check(pm_entry(win, grp, key) == -1, "a PROGMAN.INI that cannot be read may name the file", what);
    rmdir(p);
    /* with no state file (an installation from before versions were recorded) nothing is
       recorded in memory, to linger past the group's cleanup */
    st_curpath[0] = 0;
    check(grp_record(jn, win, grp) == 0 && grp_settle(win, file) == GS_NONE && st_find(s, STS_GROUPS, win) < 0,
          "a state kept in memory only gets no group file record", what);
    st_cur = NULL;
    st_curpath[0] = 0;
    st_gone(STFILE);
    st_win_fresh(win);
    st_free(s);
}

static void st_reset_cases(void)
{
    char win[260], sys[260], bak[260], n[64];
    STATE *s, *o;
    int at, k, i, crashed = 1, ok;
    const char *what = "originals reset";

    wpath(jn, "RDCUTX.LOG");
    ed_copy = ocopy;
    sprintf(win, "%s\\W11", st_dir);
    sprintf(sys, "%s\\SYSTEM.INI", win);
    sprintf(bak, "%s\\SYSTEM.RDU", win);
    /* a reset at each rename of Setup's save (the mark, the copy, the edit, the record) and of
       the uninstaller's whole restore (the copy back, the .RDU deleted, its keys taken out) */
    for (at = 1; crashed && at <= 40; at++) {
        remove(jn);
        st_restore_fresh(win, ST_ORIG);
        st_gone(STFILE);
        s = st_new();
        st_vparse("0.1.0.0", s->ver);
        st_cur = s;
        strcpy(st_curpath, st_ini);
        ed_fault = fault_fn;
        reset_faults();
        crash_op = ED_RENAME;
        crash_at = at;
        crashed = 1;
        if (!setjmp(crash)) {
            st_setup_save(sys);
            st_unsave(win, sys);
            crashed = 0;
        }
        quiet(0);
        reset_faults();
        ed_fault = NULL;
        un_plan = 0;
        quiet(1);
        k = tx_recover(jn, st_any_ok, NULL) || un_recover(jn, st_any_ok);
        quiet(0);
        o = st_new();
        k |= st_read(st_ini, o) < 0 ? 1 : 0;
        i = st_find(o, STS_ORIGINALS, sys);
        ok = !k && !(i >= 0 && !strcmp(o->e[i].val, "taken") && f_there(bak) && strcmp(st_file(bak), ST_ORIG));
        sprintf(n, "a reset at rename %d", at);
        check(ok, "recovered: a whole state, and an .RDU marked taken is the original", n);
        /* the next run finishes: Setup's rerun keeps or takes the original, a removal gives it back */
        st_cur = o;
        if (o->ver[1] != 1)
            st_vparse("0.1.0.0", o->ver);
        check(st_setup_save(sys) == 0 && !strcmp(st_file(bak), ST_ORIG) && st_unsave(win, sys) == 0 &&
              !strcmp(st_file(sys), ST_ORIG) && !f_there(bak),
              "a rerun and a removal after it give the original back whole", n);
        st_free(o);
        st_free(s);
    }
    check(!crashed, "every rename of the save and the restore was cut", what);
    st_cur = NULL;
    st_curpath[0] = 0;
    st_gone(STFILE);
    remove(jn);
}

static int st_done_run(void) { return uni_state_done(); }

static struct winst model_found;
static void model_scan_one(void) { uni_found(&model_found, 0); }

static int model_w_run(void)
{
    static char wa[] = "/W:C:\\TGT";
    char *args[] = { UNINEXE, "/Y", wa, NULL };
    struct uncand *was = cand;
    int r = uninstall(3, args);

    free(grp_file);
    free(grp_buf);
    free(cand);
    free(others);
    cand = was;
    others = NULL;
    nothers = 0;
    comm_fullpath = comm_dos_path;
    return r;
}

/* the references deletion honours, in the probe (record 0048, section 10.1), and /W:dir
   beside the installations its scan finds */
static int batch_lines;
static void batch_win_lines(TEXT *t, const char *win) { (void)win; batch_lines += t->n > 0; }

static int model_own_run(void)
{
    char *args[] = { UNINEXE, NULL };
    struct uncand *was = cand;
    int r = uninstall(1, args);

    free(grp_file);
    free(grp_buf);
    free(cand);
    free(others);
    cand = was;
    others = NULL;
    nothers = 0;
    comm_fullpath = comm_dos_path;
    return r;
}

/* the number said before the removal and the number of files it deletes, the uninstaller
   last, are one: the manual, the state, a log that was there, and a settings file only where
   it is deleted */
static void un_count_cases(void)
{
    static const char *const names[] = { SYSFILE, "RDCUUNI.EXE", DOSINI, NULL };
    static const struct {
        const char *what;
        int log, ini, want;     /* ini: 0 none, 1 Setup's own, 2 with an original saved */
    } rows[] = {
        { "count: no log, no settings file", 0, 0, 5 },
        { "count: a log from Setup", 1, 0, 6 },
        { "count: Setup's own settings file is deleted", 1, 1, 7 },
        { "count: a settings file that gets its original back stays", 1, 2, 6 },
    };
    static const char *const files[] = { SYSFILE, "RDCUUNI.EXE", STFILE, MANUAL, STLOG, DOSINI };
    char cust[260], settings[PMAX], jn[260], input[260], page[64], path[PMAX];
    TEXT *t;
    int i, k, n, said, log_new, there, left;

    wpath(cust, "CUSTOM");
    path_join(settings, cust, DOSINI);
    wpath(jn, "RDCUTX.LOG");
    wpath(input, "NEW.TXT");
    sprintf(page, PKG_MANDIR "\\%s", pkg_manual(0));
    un_reset();
    for (i = 0; i < (int)(sizeof(rows) / sizeof(rows[0])); i++) {
        MKDIR(cust);
        sprintf(path, "%s/" PKG_MANDIR, cust);
        MKDIR(path);
        for (k = 0; k < 4; k++) {
            path_join(path, cust, files[k]);
            wfile_path(path, "FILE");
        }
        path_join(path, cust, page);
        wfile_path(path, "PAGE");
        path_join(path, cust, STLOG);
        if (rows[i].log)
            wfile_path(path, "SETUP\r\n");
        if (rows[i].ini) {
            if (rows[i].ini == 2)
                wfile_path(settings, "[Options]\r\n; mine\r\n");
            wfile_path(input, "[Options]\r\n; written\r\n");
            t = t_new();
            check(!t_load(t, input) && !ini_save(jn, settings, t, rows[i].ini == 2),
                  "the settings file is written as Setup writes it", rows[i].what);
            t_free(t);
            remove(input);
        }
        for (there = k = 0; k < 6; k++) {
            path_join(path, cust, files[k]);
            there += f_there(path);
        }
        path_join(path, cust, page);
        there += f_there(path);
        said = un_package_count(cust, names, &log_new);
        path_join(path, cust, STLOG);
        if (log_new)
            wfile_path(path, "RUN\r\n");
        n = un_package_remove(jn, cust, names, "RDCUUNI.EXE", log_new);
        check(n >= 0 && !un_file_remove(cust, "RDCUUNI.EXE", &n), "the files are removed",
              rows[i].what);
        for (left = k = 0; k < 6; k++) {
            path_join(path, cust, files[k]);
            left += f_there(path);
        }
        path_join(path, cust, page);
        left += f_there(path);
        check(said == rows[i].want, "the count said before", rows[i].what);
        check(n == rows[i].want && there - left == rows[i].want, "the count after it",
              rows[i].what);
        remove(settings);
        path_join(path, cust, "RDCUSBD.RDU");
        remove(path);
        path_join(path, cust, "RDCUSBD.CRC");
        remove(path);
    }
}

/* the platform's files stay together where a line for another product's module still loads its
   driver, and go together where none does */
static void un_platform_cases(void)
{
    static const char *const names[] = { "PLATDRV.SYS", "PLATCORE.BIN", "PLAT.386", "RDCULAP.386", NULL };
    char cust[260], path[PMAX], jn[260];
    TEXT *t;
    int k, i, n, left;

    wpath(cust, "PLATKEEP");
    wpath(jn, "RDCUTX.LOG");
    for (k = 0; k < 2; k++) {
        MKDIR(cust);
        for (i = 0; names[i]; i++) {
            path_join(path, cust, names[i]);
            wfile_path(path, "FILE");
        }
        un_reset();
        un_watch(names);
        wfile("PLAT.CFG", k ? "DEVICE=C:\\DOS\\HIMEM.SYS\r\n" : "DEVICE=C:\\RDCUSB\\PLATDRV.SYS /M:THEIRS\r\n");
        wpath(path, "PLAT.CFG");
        t = t_new();
        un_plan = 1;
        check(!t_load(t, path) && !un_file(jn, t, path, 0), "the startup file is read", "uninstall");
        un_plan = 0;
        t_free(t);
        for (n = left = i = 0; names[i]; i++) {
            check(!un_file_remove(cust, names[i], &n), "the file is looked at", names[i]);
            path_join(path, cust, names[i]);
            left += f_there(path) << i;
        }
        check(left == (k ? 0 : 7) && n == (k ? 4 : 1),
              k ? "the platform's files go where no line names its driver" :
                  "the platform's three files stay where a line still names its driver", "uninstall");
    }
    un_watch(NULL);
    un_reset();
    wremove("PLAT.CFG");
}

/* no line of the driver anywhere, and RDCUUNI run from the folder of the package */
#ifdef __LINUX__
#define COUNTED_3 " files to be deleted"    /* the model's C:\CUSTOM is not one the count can join */
#else
#define COUNTED_3 "  3 files to be deleted"
#endif
static void st_own_folder_cases(void)
{
    static char out[4096];
    static const char state[] = "[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.1.0.0\r\n\r\n[RdcUsbWritten]\r\n"
                                "C:\\%s\\RDCUUNI.EXE=11 01234567\r\n";
    static const char *const from[] = { "CUSTOM", "OTHER" };
    static char cfgp[260];
    char cust[260], text[200];
    STATE *was = uni_st;
    int i, r;

    wpath(cust, "CUSTOM");
    MKDIR(cust);
    wfile("CUSTOM/" SYSFILE, "DOS DRIVER");
    wfile("CUSTOM/" UNINEXE, "UNINSTALLER");
    wremove("RDCUTX.PKG");
    wremove("RDCUTX.FIN");
    wremove("RDCUTX.KEP");
    wpath(cfgp, "NOCFG.SYS");
    wfile("NOCFG.SYS", "FILES=30\r\n");
    retry_config = cfgp;
    cfg_nodir = nwins = retry_find_custom = 0;
    uni_st = NULL;
    model_own = "C:\\CUSTOM";
    for (i = 0; i < 2; i++) {
        sprintf(text, state, from[i]);
        wfile("CUSTOM/" STFILE, text);
        r = st_captured(model_own_run, out, sizeof(out));
        if (!i)
            check(r == 1 && strstr(out, "C:\\CUSTOM") && strstr(out, COUNTED_3) && !strstr(out, "Nothing to remove"),
                  "no line of the driver: run from the folder Setup installed into, its files go", "uninstaller");
        else
            check(r == 0 && strstr(out, "Nothing to remove") != NULL,
                  "no line of the driver: a copy of another folder's installation stays", "uninstaller");
    }
    model_own = "C:\\SOURCE";
    st_free(uni_st);
    uni_st = was;
    uni_stdir[0] = 0;
    st_cur = NULL;
    st_curpath[0] = 0;
    un_watch(NULL);
    un_reset();
    wremove("NOCFG.SYS");
    wremove("CUSTOM/" STFILE);
    wremove("CUSTOM/" SYSFILE);
    wremove("CUSTOM/" UNINEXE);
    rmdir(cust);
}

static void st_batch_refs_cases(void)
{
    static const char *const drvs[] = { "RDCUSND.DRV", "RDCUBEEP.DRV", NULL };
    char a[260], b[260], c[260], p[260];
    struct winst wa, wb, wc;
    int k;
    const char *what = "batch";

    sprintf(a, "%s/W13", st_dir);
    sprintf(b, "%s/W14", st_dir);
    sprintf(c, "%s/W15", st_dir);
    st_win_fresh(a);
    st_win_fresh(b);
    st_win_fresh(c);
    memset(&wa, 0, sizeof(wa));
    wb = wc = wa;
    strcpy(wa.dir, a);
    strcpy(wb.dir, b);
    strcpy(wc.dir, c);
    wa.ver = wb.ver = wc.ver = WV_31;
    /* a: only RDCUSND.DRV, which none of its lines names; b: RDCUBEEP.DRV, unnamed, and a
       line naming RDCUSND.DRV; c, not cleaned: clean, a line naming RDCUBEEP.DRV */
    sprintf(p, "%s/SYSTEM/RDCUSND.DRV", a);
    wfile_path(p, "driver");
    sprintf(p, "%s/SYSTEM/RDCUBEEP.DRV", b);
    wfile_path(p, "driver");
    sprintf(p, "%s/SYSTEM.INI", b);
    wfile_path(p, "[boot]\r\n[mci]\r\nx=c:\\rdcusnd.drv\r\n");
    un_reset();
    un_watch(drvs);
    check(win_pending(a) == WIN_FILES, "a driver that no line names: incomplete", what);
    un_refs_in(b);
    check(win_pending(a) == WIN_KEPT && !strcmp(win_kept_files(), "RDCUSND.DRV"),
          "a driver another installation's line names is retained, as deletion keeps it", what);
    /* in the choice, the order they were found in does not matter: a candidate's lines that
       stay are read before it */
    un_reset();
    un_watch(drvs);
    ncand = cand_more = uni_batch = 0;
    others = calloc(UNCAND, PMAX);
    nothers = 0;
    uni_only = NULL;
    quiet(1);
    uni_found(&wa, 0);
    uni_found(&wb, 0);
    quiet(0);
    check(ncand == 2, "both found incomplete before the choice", what);
    quiet(1);
    uni_choose();
    quiet(0);
    check(nwins == 1 && !strcmp(wins[0].dir, b) && !uni_batch && nothers == 1 && !strcmp(others[0], a),
          "one whose drivers another installation names takes no slot, and is not cleaned", what);
    /* so does one whose driver is named by a line that the cleanup of another leaves */
    un_reset();
    un_watch(drvs);
    ncand = cand_more = uni_batch = uni_unread = nothers = nwins = 0;
    sprintf(p, "%s/SYSTEM.INI", b);
    wfile_path(p, "[RdcUsb]\r\nRdcUsbOldMouse=mouse.drv\r\n");
    sprintf(p, "%s/WIN.INI", b);
    wfile_path(p, "[windows]\r\n; keep C:\\WIN30\\SYSTEM\\RDCUSND.DRV\r\n");
    quiet(1);
    uni_found(&wa, 0);
    k = ncand;
    uni_found(&wb, 0);
    uni_choose();
    quiet(0);
    check(k == 1 && nwins == 1 && !strcmp(wins[0].dir, b) && !uni_batch,
          "one whose driver a cleaned installation goes on naming takes no slot", what);
    wfile_path(p, "[windows]\r\n");
    /* /W:dir: the scan's installations count, recorded or not */
    un_reset();
    un_watch(drvs);
    ncand = cand_more = uni_batch = uni_unread = nothers = nwins = 0;
    sprintf(p, "%s/SYSTEM.INI", c);
    wfile_path(p, "[boot]\r\n[mci]\r\nx=rdcubeep.drv\r\n");
    sprintf(p, "%s/SYSTEM.INI", b);
    wfile_path(p, "[RdcUsb]\r\nRdcUsbOldMouse=mouse.drv\r\n");
    uni_only = a;
    quiet(1);
    uni_found(&wa, 0);
    uni_found(&wc, 0);
    uni_choose();
    quiet(0);
    check(!uni_batch && nwins == 1 && ncand == 0 && nothers == 1 && !strcmp(others[0], c) &&
          drv_named("RDCUBEEP.DRV"), "/W: reads the references of an installation its scan finds", what);
    quiet(1);
    uni_found(&wb, 0);
    uni_found(&wb, 1);
    uni_choose();
    quiet(0);
    check(uni_batch && nwins == 1 && ncand == 1 && nothers == 2,
          "/W: with another found installation pending is a batch, that one counted once", what);
    /* the order they are found in does not matter: b, with only files left, before the one that
       names them */
    un_reset();
    un_watch(drvs);
    ncand = cand_more = uni_batch = nothers = nwins = 0;
    sprintf(p, "%s/SYSTEM.INI", b);
    wfile_path(p, "[boot]\r\n");
    quiet(1);
    uni_found(&wb, 0);
    k = ncand;
    uni_found(&wc, 0);
    uni_choose();
    quiet(0);
    check(k == 1 && !uni_batch && nwins == 1 && ncand == 0 && nothers == 2,
          "/W: files another installation names, found before it, make no batch", what);
    /* with /W:dir the lines that dir keeps count for the others' pairs, and a startup file's do */
    sprintf(p, "%s/WIN.INI", a);
    wfile_path(p, "[windows]\r\nload=RDCUCSV.EXE\r\n");
    uni_unread = nothers = ncand = 0;
    uni_only = a;
    k = uni_comm_kept(b) && !uni_comm_kept(a);
    wfile_path(p, "[windows]\r\n");
    k = k && !uni_comm_kept(b);
    uni_starts = 1;
    k = k && uni_comm_kept(b);
    uni_starts = 0;
    uni_only = NULL;
    check(k, "the installation of /W: and a startup file keep another's pair in the probe too", what);
    /* the communications pair in any file of another installation */
    {
        int (*was)(const char *, char *) = comm_fullpath;

        comm_fullpath = comm_dos_path;
        sprintf(p, "%s/WIN.INI", c);
        wfile_path(p, "[windows]\r\nload=C:\\TGT\\SYSTEM\\RDCUCOMM.DRV\r\n");
        k = comm_names_in(c, NULL, "C:\\TGT", 1) && comm_names_in(c, NULL, "C:\\ELSE", 1);
        wfile_path(p, "[windows]\r\n");
        ed_fault = fault_fn;
        reset_faults();
        read_fail = 1;
        k = k && comm_names_in(c, NULL, "C:\\ELSE", 1);
        reset_faults();
        ed_fault = NULL;
        check(k, "another installation's WIN.INI that names a communications file keeps every pair", what);
        wfile_path(p, "[" WHEELSEC "]\r\nx=C:\\TGT\\SYSTEM\\RDCUCOMM.DRV\r\n");
        check(!comm_names_in(c, NULL, "C:\\TGT", 0) && comm_names_in(c, NULL, "C:\\TGT", 1),
              "a line of the package's own section counts only where it stays", what);
        wfile_path(p, "[windows]\r\n");
        sprintf(p, "%s/SYSTEM.INI", c);
        wfile_path(p, "[" WHEELSEC "]\r\nx=C:\\TGT\\SYSTEM\\RDCUCOMM.DRV\r\n");
        k = comm_names_in(c, NULL, "C:\\TGT", 0);
        wfile_path(p, "[RdcUsb]\r\nx=C:\\TGT\\SYSTEM\\RDCUCOMM.DRV\r\n");
        check(k && comm_names_in(c, NULL, "C:\\TGT", 0),
              "SYSTEM.INI's sections count all, for a cleanup puts the saved values back", what);
        wfile_path(p, "[boot]\r\n[mci]\r\nx=rdcubeep.drv\r\n");
        sprintf(p, "%s/WIN.INI", c);
        wfile_path(p, "[windows]\r\n");
        sprintf(p, "%s/PROGMAN.INI", c);
        wfile_path(p, "[Settings]\r\nx=C:\\TGT\\SYSTEM\\RDCUCOMM.DRV\r\n");
        check(comm_names_in(c, NULL, "C:\\TGT", 1) && !comm_names_in(c, "WIN.INI", "C:\\TGT", 1),
              "another installation's PROGMAN.INI names a communications file by its path", what);
        remove(p);
        sprintf(p, "%s/WIN.INI", c);
        wfile_path(p, "[windows]\r\n");
        comm_fullpath = was;
    }
    /* WIN.INI's lines after the uninstaller's edit are looked at, and the edit still takes out
       the empty keys Setup added */
    {
        TEXT *t = t_new();

        sprintf(p, "%s/WIN.RDU", a);
        wfile_path(p, "[windows]\r\nx=1\r\n");
        sprintf(p, "%s/WIN.INI", a);
        wfile_path(p, "[windows]\r\nload=C:\\RDCUSB\\RDCUWHL.EXE\r\nx=1\r\n");
        t_load(t, p);
        batch_lines = 0;
        ed_win_lines = batch_win_lines;
        quiet(1);
        k = ini_unedit(t, p, win_remove, a);
        quiet(0);
        ed_win_lines = NULL;
        check(k == 0 && batch_lines == 1 && t->n == 2 && !strcmp(t->l[1], "x=1"),
              "WIN.INI's lines looked at after the edit, and Setup's empty key out", what);
        t_free(t);
        wfile_path(p, "[windows]\r\n");
        sprintf(p, "%s/WIN.RDU", a);
        remove(p);
    }
    /* a group file that another installation's PROGMAN.INI names: one not cleaned, or another
       candidate; one this run cleans too counts only after its edits */
    {
        char g[260];
        int was = nwins, others_was = nothers, cand_was = ncand;

        path_join(g, a, "RDCUSB.GRP");
        sprintf(p, "[Groups]\r\nGroup3=%s\r\n", g);
        {
            char q[260];

            sprintf(q, "%s/PROGMAN.INI", c);
            wfile_path(q, p);
        }
        uni_unread = nothers = ncand = nwins = 0;
        k = !uni_grp_kept(a, g);
        strcpy(others[nothers++], c);
        k = k && uni_grp_kept(a, g) == 1 && !uni_grp_kept(c, g);
        uni_unread = 1;
        k = k && uni_grp_kept(a, g) == 1;
        uni_unread = 0;
        nothers = 0;
        cand[ncand++].w = wc;
        uni_unread = 1;
        k = k && uni_grp_kept(a, g) == GRP_LATER;
        uni_unread = 0;
        k = k && uni_grp_kept(a, g) == GRP_LATER;
        check(k, "a group file that another installation's PROGMAN.INI names is kept", what);
        wins[nwins++] = wc;
        un_plan = 1;
        k = !uni_grp_kept(a, g);
        un_plan = 0;
        check(k && uni_grp_kept(a, g), "one this run cleans keeps it only where its entry stays", what);
        ncand = nwins = 0;
        uni_unread = 1;
        k = uni_grp_kept(a, g) == -1;
        uni_unread = 0;
        check(k, "an installation that cannot be read may name the group file", what);
        nwins = was;
        nothers = others_was;
        ncand = cand_was;
        sprintf(p, "%s/PROGMAN.INI", c);
        wfile_path(p, "[Groups]\r\n");
    }
    /* IOS.INI of another installation: a Windows driver it names is kept, RDCUDOS.SYS on Setup's
       own line there is not */
    {
        static const char *const names[] = { "RDCUBEEP.DRV", SYSFILE, "RDCUTRDO.EXE", "RDCUMOUS.DRV", NULL };

        un_reset();
        un_watch(names);
        sprintf(p, "%s/IOS.INI", c);
        wfile_path(p, "[SafeList]\r\n" IOSLINE " ; and C:\\RDCUSB\\RDCUTRDO.EXE\r\n"
                      "; keep C:\\WIN30\\SYSTEM\\RDCUBEEP.DRV\r\n");
        k = un_refs_in(c) == 0 && drv_named("RDCUBEEP.DRV") && drv_named("RDCUTRDO.EXE") && !drv_named(SYSFILE);
        remove(p);
        check(k, "another installation's IOS.INI keeps what it names, Setup's own line nothing", what);
        /* what a cleanup of one leaves in its files: a user's line, never Setup's values */
        un_reset();
        un_watch(names);
        sprintf(p, "%s/SYSTEM.INI", c);
        wfile_path(p, "[boot]\r\nmouse.drv=rdcumous.drv\r\n[RdcUsb]\r\nRdcUsbOldMouse=mouse.drv\r\n");
        sprintf(p, "%s/WIN.INI", c);
        wfile_path(p, "[windows]\r\n; keep C:\\WIN30\\SYSTEM\\RDCUBEEP.DRV\r\n");
        un_refs_left(c);
        check(drv_named("RDCUBEEP.DRV") && !drv_named("RDCUMOUS.DRV"),
              "the installation of /W: keeps the driver a line of the user's names, not Setup's", what);
        un_reset();
        un_watch(names);
        wfile_path(p, "[windows]\r\n");
        sprintf(p, "%s/SYSTEM.INI", c);
        wfile_path(p, "[RdcUsb]\r\nRdcUsbOldMouseDesc=Mouse ; keep C:\\WIN30\\SYSTEM\\RDCUBEEP.DRV\r\n");
        un_refs_left(c);
        check(drv_named("RDCUBEEP.DRV"), "a saved value that the cleanup puts back counts", what);
        un_reset();
        un_watch(names);
        wfile_path(p, "[boot]\r\n");
        sprintf(p, "%s/IOS.INI", c);
        wfile_path(p, "[SafeList]\r\n; keep C:\\WIN30\\SYSTEM\\RDCUBEEP.DRV\r\n");
        un_refs_left(c);
        remove(p);
        check(drv_named("RDCUBEEP.DRV"), "and so does a line of its IOS.INI", what);
        sprintf(p, "%s/WIN.INI", c);
        wfile_path(p, "[windows]\r\n");
        sprintf(p, "%s/SYSTEM.INI", c);
        wfile_path(p, "[boot]\r\n");
        un_reset();
        un_watch(drvs);
    }
    /* PROGMAN.INI not readable: the references are not whole */
    sprintf(p, "%s/PROGMAN.INI", c);
    remove(p);
    MKDIR(p);
    k = un_refs_in(c);
    rmdir(p);
    check(k == -1 && drv_named("RDCUSND.DRV"), "a PROGMAN.INI that cannot be read: every file is kept", what);
    un_reset();
    un_watch(drvs);
    /* one that cannot be read, or more than the list holds: every file is kept */
    un_reset();
    un_watch(drvs);
    ncand = nothers = 0;
    ed_fault = fault_fn;
    reset_faults();
    read_fail = 1;
    quiet(1);
    uni_found(&wc, 0);
    quiet(0);
    reset_faults();
    ed_fault = NULL;
    check(uni_unread && drv_named("RDCUSND.DRV") && drv_named("RDCUBEEP.DRV"),
          "an installation that cannot be read: every file it may name is kept", what);
    un_reset();
    un_watch(drvs);
    uni_unread = nothers = 0;
    for (k = 0; k < UNCAND; k++) {
        sprintf(p, "C:\\N%d", k);
        uni_other(p);
        uni_other(p);
    }
    k = nothers == UNCAND && !uni_unread;
    uni_other("C:\\ONEMORE");
    check(k && uni_unread && drv_named("RDCUSND.DRV"),
          "more installations than the list holds: every file one may name is kept", what);
    uni_unread = 0;
    un_reset();
    un_watch(drvs);
    /* a driver that cannot be deleted leaves the removal incomplete, and the state with it */
    ed_fault = fault_fn;
    reset_faults();
    remove_fail = 1;
    un_left = 0;
    quiet(1);
    k = drv_remove(b, "RDCUBEEP.DRV") == 1 && un_left && uni_incomplete(0, 0) == 1;
    quiet(0);
    reset_faults();
    ed_fault = NULL;
    check(k, "a driver that cannot be deleted leaves the removal incomplete", what);
    un_left = 0;
    quiet(1);
    k = drv_remove(b, "RDCUBEEP.DRV") == 0 && drv_remove(b, "RDCUBEEP.DRV") == 0 && !un_left;
    quiet(0);
    sprintf(p, "%s/SYSTEM/RDCUBEEP.DRV", b);
    check(k && !f_there(p), "a driver deleted, or not there, leaves nothing", what);
    wfile_path(p, "driver");
    sprintf(p, "%s/SYSTEM.INI", b);
    wfile_path(p, "[RdcUsb]\r\nRdcUsbOldMouse=mouse.drv\r\n");
    uni_only = NULL;
    uni_batch = ncand = nwins = 0;
    free(others);
    others = NULL;
    nothers = 0;
    un_watch(NULL);
    un_reset();
    /* the uninstaller's entry with /W:dir: the scan runs, and a batch that can change
       nothing says so and is not done (exit 1, never "Nothing to remove") */
    {
        static char out[4096];
        char cfgp[260];

        wpath(cfgp, "WCFG.SYS");
        wfile_path(cfgp, "REM\r\n");
        retry_config = cfgp;
        if (!comm_journal[0])
            wpath(comm_journal, "RDCUTX.LOG");
        remove(comm_journal);
        model_found = wb;
        model_win = "C:\\TGT";
        model_scan = model_scan_one;
        k = st_captured(model_w_run, out, sizeof(out));
        model_win = NULL;
        model_scan = NULL;
        check(k == 1 && strstr(out, "cleaned by a run without /W:") && strstr(out, b) &&
              strstr(out, "Nothing can be removed by this run") && !strstr(out, "Nothing to remove"),
              "/W: with a found installation pending: a batch, named, and not done", what);
        /* one with something of the package in a file the uninstaller cannot edit: named, the
           removal not done, and its state kept for a later run */
        {
            char q[260];

            sprintf(q, "%s/WIN.INI", b);
            wfile_path(q, "[windows]\r\nrun=C:\\RDCUSB\\RDCUGRP.EXE\r\n\032; more\r\n");
            model_found = wb;
            model_win = "C:\\TGT";
            model_scan = model_scan_one;
            k = st_captured(model_w_run, out, sizeof(out));
            model_win = NULL;
            model_scan = NULL;
            check(k == 1 && strstr(out, b) && strstr(out, "is not cleaned") && !strstr(out, "Nothing to remove") &&
                  !strstr(out, "is uninstalled") && uni_batch && uni_unread &&
                  strstr(out, "are kept until every Windows") && strstr(out, "Nothing can be removed"),
                  "an installation that cannot be edited is named, and the removal is not done", what);
            model_found.wfw = 1;
            model_win = "C:\\TGT";
            model_scan = model_scan_one;
            k = st_captured(model_w_run, out, sizeof(out));
            model_win = NULL;
            model_scan = NULL;
            check(!strstr(out, "is not cleaned") && !uni_stuck && !uni_batch,
                  "one that Setup never edits does not hold the removal", what);
            un_left = 0;
            wfile_path(q, "[windows]\r\n");
        }
        /* a recorded installation with no Windows found in its folder: gone where no INI file is
           left there, else one a later run cleans */
        {
            char d[260], q[260];

            wpath(d, "CUSTOM");
            MKDIR(d);
            uni_unread = nothers = uni_stuck = 0;
            others = calloc(UNCAND, PMAX);
            quiet(1);
            uni_absent("C:\\CUSTOM");
            k = !uni_stuck && nothers == 1;
            sprintf(q, "%s/PROGMAN.INI", d);
            wfile_path(q, "[Groups]\r\n");
            uni_absent("C:\\CUSTOM");
            quiet(0);
            ncand = uni_batch = 0;
            cand = calloc(UNCAND, sizeof(*cand));
            uni_choose();
            free(cand);
            cand = NULL;
            check(k && uni_unread && uni_batch,
                  "a recorded installation without WIN.INI holds the removal while its files are there", what);
            uni_stuck = uni_batch = 0;
            remove(q);
            rmdir(d);
            free(others);
            others = NULL;
            nothers = 0;
        }
        /* the same while an earlier run's removal of the package's files is not finished: a
           batch still, and that run's note stays */
        {
            char dir[PMAX], cust[260], sysf[260];

            wpath(cust, "CUSTOM");
            MKDIR(cust);
            wfile("CUSTOM/" SYSFILE, "DOS DRIVER");
            wfile("CUSTOM/" UNINEXE, "UNINSTALLER");
            wfile("RDCUTX.PKG", "RDCUPKG 1\nC:\\CUSTOM\n");
            model_found = wb;
            model_win = "C:\\TGT";
            model_scan = model_scan_one;
            k = st_captured(model_w_run, out, sizeof(out));
            model_win = NULL;
            model_scan = NULL;
            wpath(sysf, "CUSTOM/" SYSFILE);
            check(k == 1 && strstr(out, b) && !strstr(out, "is uninstalled") && f_there(sysf) &&
                  un_package_read(comm_journal, dir) == 1 && !strcmp(dir, "C:\\CUSTOM"),
                  "/W: with a removal to finish and another pending: a batch, the package and its note kept", what);
            wremove("RDCUTX.PKG");
            wremove("RDCUTX.FIN");
            wremove("CUSTOM/" SYSFILE);
            wremove("CUSTOM/" UNINEXE);
            rmdir(cust);
        }
        strcpy(uni_stdir, "C:\\STATE");
        strcpy(st_curpath, "C:\\STATE\\RDCUINS.INI");
        uni_batch = 1;
        check(!strcmp(uni_logdir(""), "C:\\STATE") && !strcmp(uni_logdir("C:\\D"), "C:\\D"),
              "a batch's log goes to the folder whose state it keeps", what);
        uni_batch = 0;
        check(!uni_logdir("")[0], "no folder and no batch: no log", what);
        uni_stdir[0] = 0;
        remove(cfgp);
        st_cur = NULL;
        st_curpath[0] = 0;
        un_watch(NULL);
        un_reset();
    }
    sprintf(p, "%s/SYSTEM/RDCUBEEP.DRV", b);
    remove(p);
    st_win_fresh(a);
    st_win_fresh(b);
    st_win_fresh(c);
}

static void st_batch_cases(void)
{
    static char out[4096];
    char win[260], p[260];
    int i;
    const char *what = "batch";

    cand = calloc(UNCAND, sizeof(*cand));
    if (!cand)
        return;
    for (i = 0; i < 20; i++) {
        sprintf(cand[i].w.dir, "C:\\B%02d", i);
        cand[i].w.ver = WV_31;
        cand[i].state = WIN_LEFT;
        cand[i].rec = (unsigned char)(i >= 15);
    }
    ncand = 20;
    cand_more = uni_batch = uni_unread = 0;
    others = calloc(UNCAND, PMAX);
    nothers = 0;
    quiet(1);
    uni_choose();
    quiet(0);
    check(nwins == 16 && uni_batch && !strcmp(wins[0].dir, "C:\\B15") && !strcmp(wins[4].dir, "C:\\B19") &&
          !strcmp(wins[5].dir, "C:\\B00"), "more than 16 recorded and found: 16 cleaned, the recorded first, a batch", what);
    free(others);
    others = NULL;
    nothers = 0;
    ncand = 10;
    uni_batch = 0;
    quiet(1);
    uni_choose();
    quiet(0);
    check(nwins == 10 && !uni_batch, "16 or fewer: all cleaned, no batch", what);
    /* the probe before a slot: retained and clean ones take none */
    ncand = cand_more = 0;
    sprintf(win, "%s/W12", st_dir);
    st_win_fresh(win);
    sprintf(p, "%s/SYSTEM.INI", win);
    wfile_path(p, "[RdcUsb]\r\nRdcUsbOldMouse=mouse.drv\r\n");
    strcpy(cand[40].w.dir, win);
    cand[40].w.ver = WV_31;
    uni_found(&cand[40].w, 0);
    uni_found(&cand[40].w, 1);
    check(ncand == 1 && cand[0].state == WIN_LEFT && !cand[0].rec, "one with cleanup pending takes a slot, once", what);
    wfile_path(p, "[mci]\r\nx=rdcusnd.drv\r\n");
    sprintf(p, "%s/SYSTEM/RDCUSND.DRV", win);
    wfile_path(p, "driver");
    ncand = 0;
    others = calloc(UNCAND, PMAX);
    nothers = 0;
    quiet(1);
    uni_found(&cand[40].w, 1);
    quiet(0);
    check(ncand == 0, "a retained installation takes no slot", what);
    check(nothers == 1 && others && !strcmp(others[0], win),
          "an installation not cleaned is kept for its communications references", what);
    free(others);
    others = NULL;
    nothers = 0;
    /* a batch counts one it leaves pending, and takes the count out of one it cleaned */
    {
        STATE *s = st_new();

        sprintf(p, "%s/SYSTEM.INI", win);
        wfile_path(p, "[RdcUsb]\r\nx=1\r\n");
        wins[0] = cand[40].w;
        nwins = 1;
        uni_st = s;
        uni_batch = 1;
        uni_tried();
        uni_tried();
        i = st_tries(s, win);
        wfile_path(p, "[boot]\r\n");
        sprintf(p, "%s/SYSTEM/RDCUSND.DRV", win);
        remove(p);
        uni_tried();
        check(i == 2 && st_tries(s, win) == 0, "a batch counts what it leaves pending", what);
        st_tried(s, win, 1);
        st_tries_out(s);
        check(s->n == 0, "Setup takes the counts out", what);
        wfile_path(p, "driver");
        uni_batch = 0;
        uni_st = NULL;
        st_free(s);
    }
    /* an incomplete one is named after the run */
    sprintf(p, "%s/SYSTEM.INI", win);
    wfile_path(p, "[boot]\r\n");
    wins[0] = cand[40].w;
    nwins = 1;
    uni_st = NULL;
    st_captured(st_done_run, out, sizeof(out));
    check(strstr(out, "is incomplete") != NULL, "an installation whose driver could not be deleted is named incomplete", what);
    st_win_fresh(win);
    nwins = 0;
    st_batch_refs_cases();
    free(cand);
    cand = NULL;
}

static void state_cases(void)
{
    char cwd[200];

    /* the state holds absolute paths only */
    if (wd[0] && wd[1] == ':')
        wpath(st_dir, "st");
    else if (getcwd(cwd, sizeof(cwd)))
        sprintf(st_dir, "%s/%s/st", cwd, wd);
    MKDIR(st_dir);
    sprintf(st_ini, "%s\\%s", st_dir, STFILE);
    st_version_cases();
    st_read_cases();
    st_list_cases();
    st_prune_cases();
    st_probe_cases();
    st_check_cases();
    st_save_cases();
    st_preflight_cases();
    st_misc_cases();
    st_journal_cases();
    st_hook_cases();
    st_show_cases();
    st_values_cases();
    st_original_cases();
    st_comm_original_cases();
    st_restore_cases();
    st_table_cases();
    st_valid_cases();
    st_pending_cases();
    st_group_cases();
    st_reset_cases();
    st_batch_cases();
    st_own_folder_cases();
    un_count_cases();
    un_platform_cases();
}

#ifndef __LINUX__
/* ---------------------------------------------------------------- the rest of Setup, on a
   folder of the host: the machine is one with Windows 95, its boot drive the folder RUN, which
   is the current one. sprintf leaves the boot drive out of a name it writes, since some of the
   names go into buffers of DOS's own length */
#include <process.h>
#include <conio.h>
#include <signal.h>
#include <stdarg.h>

#define RDCU_RES_DEFAULT 32u
#define RDCU_RES_NOSER   16u
#define RDCU_RES_IRQ     48u
#undef _A_NORMAL
#undef _A_RDONLY
#undef _A_HIDDEN
#undef _A_SYSTEM
#undef _A_SUBDIR
#undef _A_ARCH
#define _A_NORMAL 0x00
#define _A_RDONLY 0x01
#define _A_HIDDEN 0x02
#define _A_SYSTEM 0x04
#define _A_SUBDIR 0x10
#define _A_ARCH   0x20

union run_regs {
    struct { unsigned ax, bx, cx, dx, si, di, cflag; } x;
    struct { unsigned char al, ah, a2, a3, bl, bh, b2, b3, cl, ch, c2, c3, dl, dh, d2, d3; } h;
};
struct run_sregs { unsigned ds, es; };
struct run_find { char attrib, name[14]; };

static const char *run_path;            /* PATH */
static unsigned run_handle[2];          /* DOS's device words of the input and the output */
static int run_answer, run_asked;       /* the answer to a question, and how many were asked */
static int run_ans_line(FILE *f) { (void)f; run_asked++; return run_answer; }
static unsigned run_ints;               /* the signals ignored: 1 Ctrl+C, 2 Ctrl+Break */
static int run_ints_at;                 /* the files made before the second was */
static unsigned char run_lists[0x21];   /* DOS's List of Lists */

static char *run_getenv(const char *name) { (void)name; return (char *)run_path; }
static int run_tx_name_ok(const char *path) { (void)path; return 1; }
static unsigned run_dos_findfirst(const char *path, unsigned attr, struct run_find *f)
{
    (void)path; (void)attr; (void)f;
    return 2;
}
static unsigned run_dos_findnext(struct run_find *f) { (void)f; return 18; }
static unsigned run_dos_setfileattr(const char *path, unsigned attr) { (void)path; (void)attr; return 0; }
static unsigned run_dos_getftime(int h, unsigned *d, unsigned *t) { (void)h; (void)d; (void)t; return 1; }
static unsigned run_dos_setftime(int h, unsigned d, unsigned t) { (void)h; (void)d; (void)t; return 1; }

/* A: is a drive with no disk: DOS's critical error handler is called */
static unsigned run_dos_getfileattr(const char *path, unsigned *attr)
{
    struct stat st;

    if ((path[0] == 'A' || path[0] == 'a') && path[1] == ':') {
        setup_int24();
        return 0x15;
    }
    if (!strncmp(path, "C:\\W2X\\", 7)) {     /* a Windows 2.x, by its files' names */
        *attr = _A_ARCH;
        return !strcmp(path + 7, "WIN.INI") || !strcmp(path + 7, "WIN200.BIN") ? 0 : 2;
    }
    if (stat(path, &st))
        return 2;
    *attr = S_ISDIR(st.st_mode) ? _A_SUBDIR : _A_ARCH;
    return 0;
}

static void run_signal(int sig)
{
    run_ints |= sig == SIGINT ? 1 : sig == SIGBREAK ? 2 : 0;
    run_ints_at = creates;
}

static void run_segread(struct run_sregs *s) { s->ds = s->es = 0; }

static int run_no_windows;      /* INT 2Fh 4680h answers that nothing switches tasks */

static int run_int86(int n, union run_regs *in, union run_regs *out)
{
    unsigned char ah = in->h.ah, al = in->h.al;
    unsigned bx = in->x.bx;             /* in and out may be one */

    (void)n;
    memset(out, 0, sizeof(*out));
    if (ah == 0x46 && al == 0x80 && run_no_windows)
        out->x.ax = 0x4680;
    if (ah == 0x30)
        out->h.al = 7;                  /* MS-DOS 7 */
    if (ah == 0x33 && al == 5)
        out->h.dl = (unsigned char)('!' - 'A' + 1);
    if (ah == 0x44 && !al && bx < 2)
        out->x.dx = run_handle[bx];
    else if (ah == 0x44)
        out->x.cflag = 1;               /* no drive to scan */
    return 0;
}

static int run_intdos(union run_regs *in, union run_regs *out) { return run_int86(0x21, in, out); }
static int run_int86x(int n, union run_regs *in, union run_regs *out, struct run_sregs *s)
{
    (void)s;
    return run_int86(n, in, out);
}

static int run_intdosx(union run_regs *in, union run_regs *out, struct run_sregs *s)
{
    (void)s;
    if (in->h.ah == 0x60)               /* TRUENAME: each name is its own */
        strcpy((char *)in->x.di, (char *)in->x.si);
    memset(out, 0, sizeof(*out));
    out->x.bx = (unsigned)run_lists;
    return 0;
}

static int run_sprintf(char *out, const char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    vsprintf(out, fmt, ap);
    va_end(ap);
    if (!strncmp(out, "!:\\", 3))
        memmove(out, out + 3, strlen(out + 3) + 1);
    return (int)strlen(out);
}

/* the model's boot drive is '!', which no file of choices can name: C: stands for it */
static int found_there(const char *now, const char *seen)
{
    /* the model's sprintf has taken "!:\\" away */
    return now[1] == ':' ? !stricmp(now, seen) : !strnicmp(seen, "C:\\", 3) && !stricmp(now, seen + 3);
}

/* Setup's own entry and its Windows list are run by the models above, not here */
#pragma disable_message(202)
#define RDCU_RUN_MODEL
/* the keys of the restart question and the restart itself, counted and not made */
static const int *run_key_list;
static int run_key_n, run_key_at, run_ahead, run_restarts;

int run_getch(void)
{
    if (run_ahead) {
        run_ahead = 0;
        return '1';             /* typed before the question */
    }
    /* past the listed keys, "later": a question that needs more of them ends too */
    return run_key_at++ < run_key_n ? run_key_list[run_key_at - 1] : '2';
}

int run_kbhit(void)
{
    return run_ahead;
}

static void run_restart_now(void)
{
    run_restarts++;
}

#define getch run_getch
#define kbhit run_kbhit
#define restart_now run_restart_now
/* called above its definition, where the product's own prototype is left out */
static void run_setup_boot_path(char *path, const char *name);
static int run_setup_console(void);
#define __far
#define __interrupt
#define _fmemcmp memcmp
#define FP_SEG(p) 0
#define FP_OFF(p) ((unsigned)(p))
#define MK_FP(s, o) ((void *)(o))
#define signal(sig, action) run_signal(sig)
#define ask run_ask
#define ans_line run_ans_line
#define boot_drive run_boot_drive
#define cfg_named run_cfg_named
#define dir_here run_dir_here
#define exists run_exists
#define flush_disks run_flush_disks
#define full_name run_full_name
#define join run_join
#define journal run_journal
#define own_dir run_own_dir
#define package_finished run_package_finished
#define package_pending run_package_pending
#define pkgfiles run_pkgfiles
#define recover run_recover
#define setup_boot_path run_setup_boot_path
#define setup_console run_setup_console
#define setup_freedos run_setup_freedos
#define setup_install run_setup_install
#define setup_show run_setup_show
#define setup_start run_setup_start
#define setup_usage run_setup_usage
#define stray run_stray
#define strip_slash run_strip_slash
#define truename run_truename
#define w9dir run_w9dir
#define warn run_warn
#define warnings run_warnings
#define win9x_installed run_win9x_installed
#define win_choose run_win_choose
#define file_there run_file_there
#define scan_dirs run_scan_dirs
#define scan_full run_scan_full
#define scan_in_dir run_scan_in_dir
#define scan_installed run_scan_installed
#define scan_probe run_scan_probe
#define scan_rolled run_scan_rolled
#define setup_take run_setup_take
#define win_scan run_win_scan
#define win_select run_win_select
#define windows_running run_windows_running
#define _dos_findfirst run_dos_findfirst
#define _dos_findnext run_dos_findnext
#define _dos_getfileattr run_dos_getfileattr
#define _dos_getftime run_dos_getftime
#define _dos_setfileattr run_dos_setfileattr
#define _dos_setftime run_dos_setftime
#define getenv run_getenv
#define int86 run_int86
#define int86x run_int86x
#define intdos run_intdos
#define intdosx run_intdosx
#define segread run_segread
#define sprintf run_sprintf
#define tx_name_ok run_tx_name_ok
#define REGS run_regs
#define SREGS run_sregs
#define find_t run_find
#define wins setup_wins
#define nwins setup_nwins
#define bootdrv setup_bootdrv
#define _dos_getvect setup_getvect
#define _dos_setvect setup_setvect
#define _harderr setup_harderr
#include "rdcuscan.c"
#undef strip_slash
#define strip_slash run_setup_strip_slash
#include "rdcusetu.c"
#undef getch
#undef kbhit
#undef restart_now
#undef RDCU_RUN_MODEL
#undef __far
#undef __interrupt
#undef _fmemcmp
#undef FP_SEG
#undef FP_OFF
#undef MK_FP
#undef signal
#undef keep_ini_path
#undef ask
#undef ans_line
#undef boot_drive
#undef cfg_named
#undef dir_here
#undef exists
#undef flush_disks
#undef full_name
#undef join
#undef journal
#undef own_dir
#undef package_finished
#undef package_pending
#undef pkgfiles
#undef recover
#undef setup_boot_path
#undef setup_console
#undef setup_freedos
#undef setup_install
#undef setup_show
#undef setup_start
#undef setup_usage
#undef stray
#undef strip_slash
#undef truename
#undef w9dir
#undef warn
#undef warnings
#undef win9x_installed
#undef win_choose
#undef file_there
#undef scan_dirs
#undef scan_full
#undef scan_in_dir
#undef scan_installed
#undef scan_probe
#undef scan_rolled
#undef setup_take
#undef win_scan
#undef win_select
#undef windows_running
#undef _dos_findfirst
#undef _dos_findnext
#undef _dos_getfileattr
#undef _dos_getftime
#undef _dos_setfileattr
#undef _dos_setftime
#undef getenv
#undef int86
#undef int86x
#undef intdos
#undef intdosx
#undef segread
#undef sprintf
#undef tx_name_ok
#undef REGS
#undef SREGS
#undef find_t
#undef wins
#undef nwins
#undef bootdrv
#undef _dos_getvect
#undef _dos_setvect
#undef _harderr

static void test_lap_named(void)
{
    lap_say_serial("COM2,elo");
    lap_serial_switch = 1;
    check(lap_screen_ticks(1) && !lap_screen_ticks(0), "a screen named on the line ticks the part",
          "lap");
    lap_say_serial("NONE");
    check(!lap_screen_ticks(1), "a dropped one does not", "lap");
    lap_serial_switch = 0;
    lap_drop_serial = 0;
}

/* Setup's question for the built-in I2C keyboard (record 0061) */
static void keys_reset(void)
{
    lap_want = 1;
    lap_no_i2c = 0;
    lap_found = SCAN_I2C;
    lap_has_keys = lap_have_a = lap_keys_switch = lap_keys_answer = 0;
    lap_keys_end = NULL;
    cfg_lap_keys = NULL;
    lap_old_opts[0] = 0;
    memset(&lap_a, 0, sizeof(lap_a));
    chosen = NULL;
    setup_yes = 0;
    scan_model_mark = 0x1A2B;
    run_no_windows = 1;
    run_handle[0] = 0x81;
    run_handle[1] = 0x82;
    lap_line = lap_i2c = 0;
    lap_keys_mark = 0;
    lap_no_line = 0;
    scan_model_typed = 0;
    scan_model_letter = scan_model_asked = scan_model_nokbc = 0;
}

/* /K where configurations have different lines: the switch one of them has is kept */
static void test_lap_keys_kept(void)
{
    char dir[PMAX], cfg[PMAX];
    struct lapans a, b;
    char o[256], digits[5];
    FILE *f;
    int i;

    sprintf(dir, "%s\\kk", outdir);
    MKDIR(dir);
    sprintf(cfg, "%s\\config.sys", dir);
    for (i = 0; i < 2; i++) {
        if ((f = fopen(cfg, "wb")) == NULL) {
            check(0, "a startup file for the case", "lapkeys");
            return;
        }
        fprintf(f, "DEVICE=C:\\RDCUSB\\RDCULAP.SYS /NOTP\r\n"
                   "DEVICE=C:\\RDCUSB\\RDCULAP.SYS%s\r\n"
                   "DEVICE=C:\\RDCUSB\\" SYSFILE "\r\n", i ? "" : " /I2CKBD:1A2B");
        fclose(f);
        memset(&a, 0, sizeof(a));
        a.part = a.done = 1;
        a.keys = LAP_KEYS_ON;
        lap_ans_write(dir, &a);
        lap_record_kept(cfg, dir);
        check(lap_ans_read(dir, &b), "a record is there", "lapkeys");
        strcpy(o, b.opts);
        if (!i)
            check(b.keys == LAP_KEYS_ON && lap_keys_take(o, digits) && !strcmp(digits, "1A2B"),
                  "/K keeps the switch of a later line", "lapkeys");
        else
            check(b.keys == LAP_KEYS_OFF && !lap_keys_take(o, digits),
                  "with the switch on no line it was taken out by hand", "lapkeys");
    }
}

/* a change asked for in the window (Done=2): made once a program sees its lines, kept while
   they do not show it */
static void test_lap_asked(void)
{
    char dir[PMAX];
    struct lapans b;
    int line;

    sprintf(dir, "%s\\kk", outdir);
    MKDIR(dir);
    for (line = 0; line < 2; line++) {
        memset(&lap_a, 0, sizeof(lap_a));
        lap_a.part = 1;
        lap_a.done = 2;
        lap_ans_write(dir, &lap_a);
        lap_have_a = 1;
        lap_line = line;
        lap_want = -1;
        lap_keep_answer(dir);
        check(lap_ans_read(dir, &b) && b.done == (line ? 1 : 2),
              line ? "asked, then seen in the lines: done" : "asked, not shown: as it was", "lapasked");
    }
    b.done = 2;
    check(lap_box(&b, 0, 1, 0) && lap_unasked(&b, 0, 1, 0, 0),
          "asked and then taken back: the tick stays", "lapasked");
    b.done = 1;
    check(!lap_box(&b, 0, 1, 0) && !lap_unasked(&b, 0, 1, 1, 0),
          "a line taken out by hand after it was done is not put back", "lapasked");
    b.done = 2;
    b.part = 0;
    check(lap_box(&b, 1, 1, 0), "where a line shows the part, the line says", "lapasked");
    lap_have_a = lap_line = 0;
    lap_want = -1;
}

/* a switch far along a line stands in front of what is kept, where a record does not cut it */
static void test_lap_keys_far(void)
{
    char line[300], o[256];
    const char *cfg[2];
    TEXT *t;

    sprintf(line, "DEVICE=C:\\RDCUSB\\RDCULAP.SYS /NOTP%130s/I2CKBD:1A2B", " ");
    cfg[0] = line;
    cfg[1] = NULL;
    t = text_of(cfg);
    cfg_lap_take(t, o, 0);
    check(!strncmp(o, "/I2CKBD:1A2B", 12) && strstr(o, "/NOTP"), "the switch is first", "lapkeys");
    t_free(t);
}

/* a run's answer put into the record on a stack that holds rubbish */
static void lap_fill_stack(void)
{
    volatile char b[6000];
    int i;

    for (i = 0; i < 6000; i++)
        b[i] = 'Z';
}

static void test_lap_record_switches(void)
{
    static const char *const had[] = { "", "/NOTP", "/I2CKBD:1111" };
    static const char *const want[] = { "/I2CKBD:1A2B", "/I2CKBD:1A2B /NOTP", "/I2CKBD:1A2B" };
    char dir[PMAX], line[300], o[256];
    const char *cfg[2];
    struct lapans b;
    unsigned kept[2];
    TEXT *t;
    int i;

    memcpy(kept, run_handle, sizeof(kept));
    sprintf(dir, "%s\\kk", outdir);
    MKDIR(dir);
    for (i = 0; i < 3; i++) {
        keys_reset();
        lap_have_a = lap_recording = 0;
        parts_set = 1;
        strcpy(lap_old_opts, had[i]);
        lap_say_keys(1);
        lap_fill_stack();
        lap_keep_answer(dir);
        check(lap_ans_read(dir, &b) && !strcmp(b.opts, want[i]), "the record holds the switch and no more",
              "lapkeys");
    }
    parts_set = 0;
    keys_reset();
    cfg_lap_keys = NULL;
    lap_want = -1;
    run_no_windows = 0;
    memcpy(run_handle, kept, sizeof(kept));

    sprintf(line, "DEVICE=C:\\RDCUSB\\RDCULAP.SYS /NOTP%88s/SERIAL:COM2,elo6b,9600,IRQ5 /I2CKBD:1A2B", " ");
    cfg[0] = line;
    cfg[1] = NULL;
    t = text_of(cfg);
    cfg_lap_take(t, o, 0);
    t_free(t);
    lap_opts_keep(b.opts, sizeof(b.opts), o);
    check(!strcmp(b.opts, "/I2CKBD:1A2B /SERIAL:COM2,elo6b,9600,IRQ5 /NOTP"),
          "switches far along are all kept", "lapkeys");
    lap_opts_keep(o, 30, "/AAAAAAAAAA /BBBBBBBBBBBBBBBBBBBB/I2CKBD /CC");
    check(!strcmp(o, "/I2CKBD /AAAAAAAAAA /CC"), "no switch is cut in two", "lapkeys");
}

/* what a change for the next start may leave in place: the part's lines as they are */
static void test_lap_lines(void)
{
    static const char *const forms[] = {
        "DEVICE=C:\\RDCUSB\\RDCULAP.SYS", "DEVICEHIGH /L:1,2000 =C:\\RDCUSB\\RDCULAP.SYS",
        "DEVICE=\"C:\\RDCUSB\\RDCULAP.SYS\" /NOTP", "1?DEVICE=C:\\RDCUSB\\RDCULAP.SYS",
        "1?DEVICE C:\\RDCUSB\\RDCULAP.SYS", "DEVICE=C:\\RDCUSB\\PLATDRV.SYS /M:RDCULAPI"
    };
    const char *with[3], *none[] = { "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS", NULL };
    TEXT *a, *b = text_of(none);
    int i;

    for (i = 0; i < (int)(sizeof(forms) / sizeof(forms[0])); i++) {
        with[0] = forms[i];
        with[1] = none[0];
        with[2] = NULL;
        a = text_of(with);
        check(!lap_lines_same(a, b) && !lap_lines_same(b, a), forms[i], "laplines");
        check(lap_lines_same(a, a), "a line that stays", "laplines");
        t_free(a);
    }
    with[0] = "DEVICE=C:\\RDCUSB\\RDCULAP.SYS /SERIAL:COM1,elo";
    a = text_of(with);
    with[0] = "DEVICE=C:\\RDCUSB\\RDCULAP.SYS /SERIAL:COM2,elo";
    t_free(b);
    b = text_of(with);
    check(!lap_lines_same(a, b), "a switch changed", "laplines");
    t_free(a);
    t_free(b);
}

/* the lines of t's that a start reads: none that begins with a ';' */
static void active_of(const TEXT *t, char *out)
{
    int i;

    out[0] = 0;
    for (i = 0; i < t->n; i++)
        if (t->l[i][strspn(t->l[i], " \t")] != ';') {
            strcat(out, t->l[i]);
            strcat(out, "\n");
        }
}

/* One change of the built-in part's lines, as a change for the next start makes it: the start
   finds was's lines until the flips are made, the offs first, and want's once they are. */
static void pending(const char *what, const char *const *was, const char *const *want, int flips)
{
    TEXT *w = text_of(was), *is = text_of(want), *goal = text_of(want);
    struct lapflip f[8];
    static char a[4096], b[4096];
    int n = lap_pending(is, w, f, 8, "C:\\RDCUSB"), pass, i, j, on;

    check(n == flips, what, "pending, how many");
    if (n > 0) {
        for (j = 0; j < n; j++) {
            on = 0;
            for (i = 0; i < is->n; i++) {
                int h = (int)strspn(is->l[i], " \t");

                on += (is->l[i][h] == ';' || is->l[i][h] == f[j].first) && !strcmp(is->l[i] + h + 1, f[j].rest);
            }
            check(on == f[j].lines, what, "pending, how many lines have the text");
        }
        active_of(is, a);
        active_of(w, b);
        check(!strcmp(a, b), what, "pending, the old until the switch");
        for (pass = 0; pass < 2; pass++)
            for (j = 0; j < n; j++) {
                if (f[j].on != pass)
                    continue;
                on = 0;
                for (i = 0; i < is->n; i++) {
                    int h = (int)strspn(is->l[i], " \t");

                    if (is->l[i][h] == (pass ? ';' : f[j].first) && !strcmp(is->l[i] + h + 1, f[j].rest)) {
                        is->l[i][h] = pass ? f[j].first : ';';  /* one byte, as the start does */
                        on++;
                        break;
                    }
                }
                check(on == 1, what, "pending, the line to switch");
                active_of(is, a);
                if (!pass) {
                    static const char *both = "RDCULAP.SYS";

                    check(!strstr(a, both) || !strstr(strstr(a, both) + 1, both), what, "pending, never two");
                }
            }
        active_of(is, a);
        active_of(goal, b);
        check(!strcmp(a, b), what, "pending, the new once switched");
    }
    t_free(w);
    t_free(is);
    t_free(goal);
}

static void test_lap_pending(void)
{
#define LAP "DEVICE=C:\\RDCUSB\\RDCULAP.SYS"
#define DOSD "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS"
    static const char *const none[] = { "FILES=30", DOSD, NULL };
    static const char *const one[] = { "FILES=30", LAP, DOSD, NULL };
    static const char *const two[] = { "FILES=30", LAP " /SERIAL:COM2,elo", DOSD, NULL };
    static const char *const plat[] = { "FILES=30", "DEVICE=C:\\RDCUSB\\PLATDRV.SYS /M:RDCULAPI", LAP,
                                        DOSD, NULL };
    static const char *const high[] = { "FILES=30", " DEVICEHIGH /L:1,2000 =C:\\RDCUSB\\RDCULAP.SYS /NOTP",
                                        DOSD, NULL };
    static const char *const menu[] = { "[menu]", "[a]", LAP, DOSD, "[b]", LAP, DOSD, NULL };
    static const char *const menu2[] = { "[menu]", "[a]", LAP " /NOTP", DOSD, "[b]", LAP " /NOTP", DOSD, NULL };
    static const char *const fdos[] = { "MENU 1) a", "1?" LAP, "23?" LAP, "12?" DOSD, NULL };
    static const char *const fdos2[] = { "MENU 1) a", "1?" LAP " /NOTP", "23?" LAP " /NOTP", "12?" DOSD, NULL };
    static const char *const twin[] = { "MENU 1) a", "1?" LAP, "2?" LAP, "12?" DOSD, NULL };
    static const char *const untwin[] = { "MENU 1) a", "12?" DOSD, NULL };
    static const char *const bang[] = { "MENU 1) a", "!" LAP, "12?" DOSD, NULL };
    static const char *const bang2[] = { "MENU 1) a", "!" LAP " /NOTP", "12?" DOSD, NULL };
    static const char *const ask[] = { "?" LAP, DOSD, NULL };
    static const char *const blank[] = { "[a]", "  " LAP, DOSD, "[b]", "  " LAP, DOSD, NULL };
    static const char *const blank2[] = { "[a]", "  " LAP " /NOTP", DOSD, "[b]", "  " LAP " /NOTP", DOSD, NULL };
    static const char *const own[] = { ";DEVICE=C:\\RDCUSB\\RDCULAP.SYS /SERIAL:COM1,elo",
                                       ";DEVICE=C:\\MYPLAT\\PLATDRV.SYS /M:RDCULAPI /MINE",
                                       ";EVICE=C:\\MYPLAT\\PLATDRV.SYS /M:RDCULAPI", LAP, DOSD, NULL };
    static const char *const own2[] = { ";DEVICE=C:\\RDCUSB\\RDCULAP.SYS /SERIAL:COM1,elo",
                                        ";DEVICE=C:\\MYPLAT\\PLATDRV.SYS /M:RDCULAPI /MINE",
                                        ";EVICE=C:\\MYPLAT\\PLATDRV.SYS /M:RDCULAPI", LAP " /NOTP", DOSD, NULL };
    static const char *const fstale[] = { ";?DEVICE=C:\\RDCUSB\\RDCULAP.SYS", ";2?DEVICE=C:\\RDCUSB\\RDCULAP.SYS",
                                          "FILES=30", LAP, DOSD, NULL };
    static const char *const last[] = { "FILES=30", LAP, NULL };
    static const char *const lastn[] = { "FILES=30", NULL };
    static const char *const stale[] = { ";EVICE=C:\\RDCUSB\\RDCULAP.SYS", "FILES=30",
                                         LAP " /SERIAL:COM2,elo", DOSD, NULL };
    static const char *const stale2[] = { ";EVICE=C:\\RDCUSB\\RDCULAP.SYS", "FILES=30", LAP, DOSD, NULL };
    static const char *const users[] = { "; the user's own", ";DEVICE=C:\\OTHER.SYS", LAP, DOSD, NULL };
    static const char *const users2[] = { "; the user's own", ";DEVICE=C:\\OTHER.SYS", LAP " /NOTP", DOSD,
                                          NULL };
    static const char *const lower[] = { "FILES=30", "dEVICE=C:\\RDCUSB\\RDCULAP.SYS", DOSD, NULL };
    static char big[2040 + 1], bigger[2040 + 1];
    const char *wl[] = { big, NULL }, *nl[] = { bigger, NULL };
    int i;

    pending("nothing changed", one, one, 0);
    pending("a line that comes", none, one, 1);
    pending("a line that goes", one, none, 1);
    pending("a line changed", one, two, 2);
    pending("changed back", two, one, 2);
    pending("the platform's beside", one, plat, 1);
    pending("the platform's away", plat, one, 1);
    pending("loaded high", one, high, 2);
    pending("two menu blocks", menu, menu2, 4);
    pending("FreeDOS menu numbers", fdos, fdos2, 4);
    pending("the last line", last, lastn, 1);
    pending("onto the last line", lastn, last, 1);
    pending("an earlier change's line", stale, stale2, 2);
    pending("the user's comments", users, users2, 2);
    pending("two menu numbers with one text", lastn, twin, -1);
    pending("the same going", twin, untwin, 2);
    pending("a line with '!' changed", bang, bang2, -1);
    pending("a line with '!' that comes", lastn, bang, -1);
    pending("a line with '?' that goes", ask, lastn, -1);
    pending("leading blanks, two blocks", blank, blank2, 4);
    pending("the user's lines that look like ours", own, own2, 2);
    pending("FreeDOS lines of an earlier change", fstale, one, 0);
    {
        static const char *const *const sets[] = { own, fstale, stale };
        int k, mine, theirs;

        for (k = 0; k < 3; k++) {
            TEXT *t = text_of(sets[k]);
            char d[PMAX] = "";

            cfg_del(t, d, 'C');
            for (i = mine = theirs = 0; i < t->n; i++) {
                theirs += strstr(t->l[i], "MYPLAT") != NULL || !strncmp(t->l[i], ";DEVICE", 7);
                mine += strstr(t->l[i], ";EVICE=C:\\RDCUSB") != NULL || strstr(t->l[i], "?DEVICE=C:\\RDCUSB") != NULL;
            }
            if (mine)
                for (i = 0; i < t->n; i++)
                    printf("set %d: %s\n", k, t->l[i]);
            check(!mine, "a removal takes the switched-off lines of ours out", "lappending");
            check(theirs == (k ? 0 : 3), "and leaves the user's", "lappending");
            t_free(t);
        }
    }
    /* one that differs in its first character alone could not be told apart */
    pending("only the first character", one, lower, -1);
    memset(big, ' ', sizeof(big) - 1);
    memcpy(big, LAP " /A", strlen(LAP " /A"));
    strcpy(bigger, big);
    bigger[strlen(LAP " /")] = 'B';
    pending("a long line", wl, nl, 2);
    {
        static const char *many[20];

        for (i = 0; i < 9; i++)
            many[i] = LAP;
        many[9] = NULL;
        pending("more lines than the plan holds", many, none, -1);
    }
#undef LAP
#undef DOSD
}

static void sh_file(const char *dir, const char *name, const char *text)
{
    char p[PMAX];
    FILE *f;

    sprintf(p, "%s\\%s", dir, name);
    if (!text) {
        remove(p);
        return;
    }
    f = fopen(p, "wb");
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}

/* a start without the startup file must run the command processor SHELL= named */
static void test_shell_same(void)
{
    static const struct { const char *line; int same; } rows[] = {
        { "FILES=30", 1 },
        { "SHELL=C:\\DOS\\COMMAND.COM C:\\DOS\\ /p", 1 },
        { "shell = c:\\dos\\command.com /P /E:1024", 1 },
        { "SHELL=\\COMMAND.COM/P", 1 },
        { "1?SHELLHIGH=C:\\DOS\\COMMAND.COM /P", 1 },
        { "!SHELL C:\\DOS\\COMMAND.COM", 1 },
        { "REM SHELL=C:\\4DOS\\4DOS.COM", 1 },
        { ";SHELL=C:\\4DOS\\4DOS.COM", 1 },
        { "SHELL=C:\\4DOS\\4DOS.COM", 0 },
        { "SHELL=C:\\DOS\\OTHER.COM /P", 0 },     /* of the same size */
        { "SHELL=C:\\DOS\\LONGER.COM /P", 0 },
        { "SHELL=C:\\DOS\\NOTTHERE.COM", 0 },
        { "SHELL=D:\\DOS\\COMMAND.COM /P", 0 },
        { "SHELL=DOS\\COMMAND.COM", 0 },
        { "SHELL=C:COMMAND.COM", 0 },
        { "SHELL=C:\\DOS\\COMMAND /P", 0 },
        { "SHELL=\"C:\\DOS\\COMMAND.COM\"", 0 },
        { "SHELL=C:\\DOS\\COMMAND.COM,x", 0 },
        { "SHELLX=C:\\COMMAND.COM", 0 },
        { "SHELL=", 0 }
    };
    char root[PMAX], sub[PMAX];
    const char *cfg[3];
    int i;

    sprintf(root, "%s\\sh", outdir);
    MKDIR(root);
    sprintf(sub, "%s\\DOS", root);
    MKDIR(sub);
    sh_file(root, "COMMAND.COM", "the command processor");
    sh_file(sub, "COMMAND.COM", "the command processor");
    sh_file(sub, "OTHER.COM", "the command processoR");
    sh_file(sub, "LONGER.COM", "the command processor.");
    for (i = 0; i < (int)(sizeof(rows) / sizeof(rows[0])); i++) {
        TEXT *t;

        cfg[0] = rows[i].line;
        cfg[1] = NULL;
        t = text_of(cfg);
        check(shell_same(t, 'C', root) == rows[i].same, rows[i].line, "shell");
        t_free(t);
    }
    {
        TEXT *t;

        cfg[0] = "SHELL=C:\\DOS\\COMMAND.COM";
        cfg[1] = "SHELL=C:\\DOS\\OTHER.COM";
        cfg[2] = NULL;
        t = text_of(cfg);
        check(!shell_same(t, 'C', root), "every SHELL= line, not the first alone", "shell");
        t_free(t);
        cfg[1] = NULL;
        t = text_of(cfg);
        sh_file(root, "COMMAND.COM", NULL);
        check(!shell_same(t, 'C', root), "none in the root", "shell");
        t_free(t);
        cfg[0] = "FILES=30";
        t = text_of(cfg);
        check(!shell_same(t, 'C', root), "none in the root, and no SHELL= line", "shell");
        t_free(t);
    }
}

/* a removal takes only what Setup wrote */
static void test_removal_own(void)
{
    static const char *const cfg[] = { "lastdrive=z", "[a]", "LASTDRIVE=Z", NULL };
    static const char *const off[] = { ";astdrive=z", ";EVICE=C:\\RDCUSB\\RDCULAP.SYS",
                                       ";EVICE=C:\\RDCUSB\\PLATDRV.SYS /M:OTHER",
                                       "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS", "[a]", ";ASTDRIVE=Z", NULL };
    static const char *const bare[] = { ";EVICE=\\RDCUSB\\RDCULAP.SYS", "DEVICE=C:\\RDCUSB\\RDCUDOS.SYS", NULL };
    static const char *const none[] = { "FILES=30", NULL };
    TEXT *t = text_of(cfg), *o = text_of(none);
    char d[PMAX];

    check(cfg_lastdrive_del(t, o) == 1 && t->n == 2 && !strcmp(t->l[1], "LASTDRIVE=Z"),
          "one LASTDRIVE=Z, before any block", "own");
    t_free(t);
    t_free(o);
    t = text_of(off);
    d[0] = 0;
    cfg_del(t, d, 'C');
    check(t->n == 3 && strstr(t->l[0], "/M:OTHER") != NULL && !strcmp(t->l[2], ";ASTDRIVE=Z"),
          "the user's platform line and comment in a block stay", "own");
    t_free(t);
    t = text_of(bare);
    d[0] = 0;
    cfg_del(t, d, 'C');
    check(t->n == 0, "a switched-off line without its drive letter", "own");
    t_free(t);
    check(lap_screen_is("/NOTP /SERIAL:COM2,elo", "com2,elo") && !lap_screen_is("/SERIAL:COM1,elo", "COM2,elo") &&
          !lap_screen_is("/NOTP", "COM2,elo") && lap_screen_is("/NOTP", "none") &&
          !lap_screen_is("/SERIAL:COM2,elo", "none"), "whether the lines show the screen asked for", "own");
}

static void test_lap_keys_asked(void)
{
    unsigned kept[2];
    static const struct { const char *what; int *flag, value; } none[] = {
        { "no question with /Y", &setup_yes, 1 },
        { "nor in Windows or a task switcher", &run_no_windows, 0 },
        { "nor without an I2C device in the tables", (int *)&lap_found, 0 },
        { "nor without the module", &lap_no_i2c, 1 },
        { "nor without a keyboard controller", &scan_model_nokbc, 1 },
        { "nor where the part is not chosen", &lap_want, 0 },
        { "nor where the line has the switch", &lap_has_keys, 1 },
        { "nor where the driver in memory types", &scan_model_typed, 1 },
        { "nor where the line has no platform's", &lap_line, 1 },
        { "nor in Windows 95 without /DOS, where no line is written", &lap_no_line, 1 },
        { "nor to a printer", (int *)&run_handle[1], 0x80 }
    };
    int i;

    memcpy(kept, run_handle, sizeof(kept));
    for (i = 0; i < (int)(sizeof(none) / sizeof(none[0])); i++) {
        keys_reset();
        *none[i].flag = none[i].value;
        lap_ask_keys();
        check(!scan_model_asked && !lap_keys_answer && !cfg_lap_keys, none[i].what, "lapkeys");
    }
    keys_reset();
    lap_ask_keys();
    check(scan_model_asked == 1 && lap_keys_answer == LAP_KEYS_ON &&
          !strcmp(cfg_lap_keys, "/I2CKBD:1A2B") && lap_keys_end,
          "no key: the switch with the BIOS's mark", "lapkeys");
    keys_reset();
    scan_model_letter = 1;
    lap_ask_keys();
    check(scan_model_asked == 1 && lap_keys_answer == LAP_KEYS_OFF && !*cfg_lap_keys,
          "the key arrives: no switch", "lapkeys");
    keys_reset();
    lap_have_a = 1;
    lap_a.keys = LAP_KEYS_OFF;
    lap_ask_keys();
    check(!scan_model_asked && !cfg_lap_keys, "an answer on record stands", "lapkeys");
    lap_keys_switch = KEYS_ASK;
    lap_ask_keys();
    check(scan_model_asked == 1, "/I2CKBD:ASK asks again", "lapkeys");
    keys_reset();
    lap_has_keys = 1;
    lap_keys_switch = KEYS_ASK;
    scan_model_typed = 1;
    strcpy(lap_old_opts, "/I2CKBD:1A2B");
    lap_ask_keys();
    check(!scan_model_asked && !cfg_lap_keys, "/I2CKBD:ASK tests nothing while the driver types",
          "lapkeys");
    scan_model_typed = 0;
    scan_model_letter = 1;
    lap_ask_keys();
    check(scan_model_asked == 1 && !*cfg_lap_keys,
          "a switch the driver in memory does not have yet is tested", "lapkeys");
    keys_reset();
    lap_have_a = 1;
    lap_a.keys = LAP_KEYS_OFF;
    lap_a.mark = 0x1111;
    lap_ask_keys();
    check(scan_model_asked == 1, "no switch answered under another BIOS is asked again",
          "lapkeys");
    keys_reset();
    lap_have_a = 1;
    lap_a.keys = LAP_KEYS_OFF;
    lap_keys_switch = KEYS_ASK;
    setup_yes = 1;
    lap_ask_keys();
    check(!lap_keys_answer && lap_a.keys == LAP_KEYS_OFF,
          "an ASK that cannot ask keeps the record's answer", "lapkeys");
    keys_reset();
    lap_a.keys = LAP_KEYS_OFF;
    strcpy(lap_a.opts, "/NOTP /I2CKBD");
    lap_keys_agree(&lap_a);
    check(lap_a.keys == LAP_KEYS_ON, "a record with the switch says so", "lapkeys");
    keys_reset();
    strcpy(lap_old_opts, "/NOKBC");
    lap_ask_keys();
    check(!scan_model_asked, "nor with the line's /NOKBC", "lapkeys");
    keys_reset();
    lap_keys_switch = KEYS_ON;
    lap_has_keys = 1;
    lap_ask_keys();
    check(!scan_model_asked && !strcmp(cfg_lap_keys, "/I2CKBD:1A2B"),
          "/I2CKBD:ON writes today's mark", "lapkeys");
    keys_reset();
    lap_keys_switch = KEYS_ON;
    lap_no_line = 1;
    lap_ask_keys();
    check(lap_keys_answer == LAP_KEYS_ON, "a switch named where no line is written is an answer",
          "lapkeys");
    keys_reset();
    lap_keys_switch = KEYS_OFF;
    lap_has_keys = 1;
    lap_ask_keys();
    check(!scan_model_asked && !*cfg_lap_keys && lap_keys_answer == LAP_KEYS_OFF,
          "/I2CKBD:OFF takes it off", "lapkeys");
    keys_reset();
    cfg_lap_keys = NULL;
    lap_want = -1;
    run_no_windows = 0;
    memcpy(run_handle, kept, sizeof(kept));
}

#define scan_full_here run_scan_full
static char run_tmp[PMAX];
static char run_root[200], run_cwd[200], run_wd[200];
static char run_src[PMAX], run_dst[PMAX], run_cfg[PMAX], run_out[8192];

static void run_name(char *out, const char *name)
{
    sprintf(out, "%s\\%s", run_root, name);
}

static void run_drop(const char *path, int kept)
{
    char n[4][PMAX + 4];
    int i, c = f_derived(n, path, kept);

    remove(path);
    for (i = 0; i < c; i++)
        remove(n[i]);
}

/* the staged and rollback names left in the installation folder */
static int run_left(void)
{
    char n[4][PMAX + 4], p[PMAX];
    int i, k, c, r = 0;

    for (i = 0; run_pkgfiles[i].name; i++) {
        path_join(p, run_dst, run_pkgfiles[i].name);
        c = f_derived(n, p, 0);
        for (k = 0; k < c; k++)
            r += f_there(n[k]);
    }
    return r;
}

/* the package, an older installation of it, and CONFIG.SYS */
static void run_fresh(const char *config)
{
    static const char *const files[] = { SYSFILE, "RDCUCORE.BIN", "RDCUCD.SYS", "RDCUTRDO.EXE", UNINEXE, NULL };
    static const char *const own[] = { DOSINI, DOSINILOG, STFILE, STLOG, NULL };
    static const char *const notes[] = { "LOG", "STG", "SSG", "PSG", "PKG", "FIN", "KEP", "$$$", "ST$", "SS$", "PS$", NULL };
    char p[PMAX], n[20];
    int i;

    for (i = 0; run_pkgfiles[i].name; i++) {
        path_join(p, run_dst, run_pkgfiles[i].name);
        run_drop(p, 0);
    }
    for (i = 0; own[i]; i++) {
        path_join(p, run_dst, own[i]);
        run_drop(p, 1);
        f_aside(p, p, "RDU");
        remove(p);
    }
    for (i = 0; notes[i]; i++) {
        sprintf(n, "RDCUTX.%s", notes[i]);
        remove(n);
    }
    for (i = 0; files[i]; i++) {
        path_join(p, run_src, files[i]);
        wfile_path(p, "NEW");
        path_join(p, run_dst, files[i]);
        wfile_path(p, "OLD");
    }
    path_join(p, run_src, DOSINI);
    wfile_path(p, SETUP_BASE);
    run_drop(run_cfg, 1);
    remove("CONFIG.RDU");
    wfile_path(run_cfg, config);
    st_free(setup_st);
    setup_st = st_new();
    st_vparse("0.1.0.0", setup_st->ver);
    strcpy(run_journal, "RDCUTX.LOG");
    ed_copy = copy_file;
    run_warnings = 0;
    run_ints = 0;
    set_count = 0;
}

static int run_dos(void)
{
    char cfg[PMAX], dir[PMAX];

    strcpy(cfg, run_cfg);
    strcpy(dir, run_dst);
    return run_setup_install(run_src, cfg, dir, NULL, 1, 0);
}

/* every name is the run's own: the host's names are longer than DOS's */
static int run_ok(const char *path) { (void)path; return 1; }

/* a run cut at each package file it copies, and the next run after it */
static void run_cut_cases(void)
{
    volatile int at, cuts = 0, bad = 0, crashed = 1;
    char p[PMAX];
    int r;

    for (at = 1; crashed && at <= 60; at++) {
        run_fresh(HIMEM_LINE);
        reset_faults();
        ed_fault = fault_fn;
        crash_op = ED_CREATE;
        crash_at = at;
        quiet(1);
        if (!setjmp(crash)) {
            run_dos();
            crashed = 0;
        }
        quiet(0);
        reset_faults();
        ed_fault = NULL;
        lg_open(NULL);
        /* the package in its place: the edits after it are not looked at here */
        if (!strcmp(rfile("RUNDST/" SYSFILE), "NEW"))
            break;
        path_join(p, run_dst, "RDCUDOSS.$$$");
        if (f_there(p)) {
            wfile_path(p, "N");         /* the copy cut short itself */
            cuts++;
        }
        quiet(1);
        r = tx_recover(run_journal, run_ok, NULL) || un_recover(run_journal, run_ok) ? 1 : run_left() ? 2 : 0;
        if (!r) {
            st_free(setup_st);
            setup_st = st_new();
            st_vparse("0.1.0.0", setup_st->ver);
            r = run_dos() ? 3 : strcmp(rfile("RUNDST/" SYSFILE), "NEW") ? 4 :
                run_left() || f_there("RDCUTX.PSG") ? 5 : 0;
            lg_open(NULL);
        }
        quiet(0);
        if (r)
            printf("  cut at file %d: step %d of the next run\n", at, r);
        bad += r != 0;
    }
    check(cuts >= 4 && !bad, "cut at each copy of the package: the next run takes the copies away and installs", "Setup's run");
}

static void run_message_cases(void)
{
    static const char what[] = "Setup's run";
    char line[PMAX + 80];
    int r;

    run_fresh(HIMEM_LINE);
    reset_faults();
    ed_fault = fault_fn;
    r = st_captured(run_dos, run_out, sizeof(run_out));
    ed_fault = NULL;
    lg_open(NULL);
    check(!r && strstr(run_out, "not added to CONFIG.SYS") && strstr(run_out, "RDCUSB is installed"),
          "Windows 95 without /DOS: installed, the line not added", what);
    check(!r && !strstr(run_out, "Restart the computer to load it"),
          "no restart asked for where no line loads the driver", what);
    check(!r && run_ints == 3 && !run_ints_at, "Ctrl+C and Ctrl+Break stop nothing from before the first change", what);
    sprintf(line, "%sDEVICE=%s\\%s\r\n", HIMEM_LINE, run_dst, SYSFILE);
    run_fresh(line);
    r = st_captured(run_dos, run_out, sizeof(run_out));
    lg_open(NULL);
    check(!r && strstr(run_out, "Restart the computer to load it"), "a line that loads it: the restart asked for", what);
    check(!r && !strstr(run_out, "not added to CONFIG.SYS"),
          "a rerun without /DOS does not say that the line there was not added", what);
}

/* the question before the first change, and the file of choices used once (record 0053) */
static void run_confirm_cases(void)
{
    static const char what[] = "Setup's run";
    static const struct { unsigned in, out; int yes, asked; const char *what; } ways[] = {
        { 0x80D3, 0x80D3, 0, 1, "at the console Setup asks before its first change" },
        { 0x80D3, 0x80D3, 1, 0, "with /Y it does not" },
        { 0x0002, 0x80D3, 0, 0, "nor with input from a file" },
        { 0x8084, 0x80D3, 0, 0, "nor with input from NUL" },
        { 0x80D3, 0x0002, 0, 0, "nor with output to a file" },
        { 0x80D3, 0x8084, 0, 0, "nor with output to NUL" },
    };
    static struct choices c;
    unsigned i;
    int r;

    for (i = 0; i < sizeof(ways) / sizeof(ways[0]); i++) {
        run_fresh(HIMEM_LINE);
        run_handle[0] = ways[i].in;
        run_handle[1] = ways[i].out;
        setup_yes = ways[i].yes;
        run_answer = ANS_YES;
        run_asked = 0;
        r = st_captured(run_dos, run_out, sizeof(run_out));
        lg_open(NULL);
        check(!r && run_asked == ways[i].asked && !strcmp(rfile("RUNDST/" SYSFILE), "NEW"), ways[i].what, what);
    }
    setup_yes = 0;
    run_handle[0] = run_handle[1] = 0x80D3;
    run_fresh(HIMEM_LINE);
    run_answer = ANS_NO;
    r = st_captured(run_dos, run_out, sizeof(run_out));
    check(r == 1 && strstr(run_out, "Nothing changed.") && !strcmp(rfile("RUNDST/" SYSFILE), "OLD") &&
          !strcmp(rfile("CONFIG.SYS"), HIMEM_LINE) && !f_there("RDCUTX.PSG") && !run_ints,
          "N: nothing changed", what);
    path_join(run_tmp, run_dst, STLOG);
    check(!f_there(run_tmp), "N: no log either", what);

    /* /CHOICES: no question; the file goes before the first change, or nothing is changed */
    chosen = &c;
    run_fresh(HIMEM_LINE);
    wfile(CHS_FILE, "the choices");
    run_asked = 0;
    r = st_captured(run_dos, run_out, sizeof(run_out));
    lg_open(NULL);
    check(!r && !run_asked && !f_there(CHS_FILE), "/CHOICES: not asked, and the file of choices is used once", what);
    run_fresh(HIMEM_LINE);
    MKDIR(CHS_FILE);
    r = st_captured(run_dos, run_out, sizeof(run_out));
    check(r == 1 && strstr(run_out, "Cannot delete") && !strcmp(rfile("RUNDST/" SYSFILE), "OLD"),
          "/CHOICES: a file of choices that cannot be deleted: nothing changed", what);
    rmdir(CHS_FILE);
    chosen = NULL;
    run_handle[0] = run_handle[1] = 0;
}

static int run_answered, run_mouse;

static int run_offer(void)
{
    restart_offer(run_answered, run_mouse);
    return 0;
}

static int run_removal(void)
{
    restart_pc();
    return 0;
}

/* the restart after a run Windows was left for: offered, never forced, and asked once */
static void run_restart_cases(void)
{
    static const int one[] = { '1' }, two[] = { '2' };
    static const int others[] = { 13, 'x', 27, 0, '1', '2' };
    static const struct {
        int answered;           /* the full screen's: -1 none, 0 later, 1 now */
        const int *keys;
        int n, ahead, restarts, read;
        const char *what;
    } c[] = {
        { 1, two, 1, 0, 1, 0, "restart: the last screen chose now: not asked again" },
        { 0, one, 1, 0, 0, 0, "restart: the last screen chose later: not asked again, none made" },
        { -1, one, 1, 0, 1, 1, "restart: key 1 restarts now" },
        { -1, two, 1, 0, 0, 1, "restart: key 2 leaves it for later" },
        { -1, others, 6, 0, 0, 6, "restart: Enter, Esc, another key and a two-code key answer nothing" },
        { -1, two, 1, 1, 0, 1, "restart: a key typed ahead answers nothing" },
    };
    static const char note[] = "Until you restart, the mouse may not work in Windows started with\n"
                               "WIN /S or WIN /R.";
    const char *p;
    int i, asked;

    /* the last full screen's question, with and without the mouse and sound drivers */
    check(!strcmp(restart_question(0), "Restart the computer now?"),
          "restart: the question alone without /STD", "restart");
    check(!strncmp(restart_question(1), note, sizeof(note) - 1) &&
          !strcmp(restart_question(1) + sizeof(note) - 1, "\nRestart the computer now?"),
          "restart: with /STD the mouse is warned of before the question", "restart");
    /* and in plain text */
    for (i = 0; i < 2; i++) {
        run_answered = -1;
        run_key_list = two;
        run_key_n = 1;
        run_key_at = run_restarts = 0;
        run_ahead = 0;
        run_mouse = i;
        st_captured(run_offer, run_out, sizeof(run_out));
        check((strstr(run_out, "Until you restart, the mouse may not work") != NULL) == i &&
              strstr(run_out, "Restart the computer now?") != NULL,
              i ? "restart: plain text warns with /STD" : "restart: plain text without the warning",
              "restart");
    }
    run_mouse = 0;

    /* after a removal: a key and the restart, never "later"; the key that says later at an
       install restarts here as any other */
    run_key_list = two;
    run_key_n = 1;
    run_key_at = run_restarts = 0;
    run_ahead = 0;
    st_captured(run_removal, run_out, sizeof(run_out));
    check(run_restarts == 1 && run_key_at == 1 && strstr(run_out, "Press a key to restart the computer.") &&
          !strstr(run_out, "later") && !strstr(run_out, "Restart the computer now?"),
          "restart: a removal restarts after one key and offers no later", "restart");

    for (i = 0; i < (int)(sizeof(c) / sizeof(c[0])); i++) {
        run_answered = c[i].answered;
        run_key_list = c[i].keys;
        run_key_n = c[i].n;
        run_key_at = run_restarts = 0;
        run_ahead = c[i].ahead;
        st_captured(run_offer, run_out, sizeof(run_out));
        for (asked = 0, p = run_out; (p = strstr(p, "Restart the computer now?")) != NULL; p++)
            asked++;
        check(run_restarts == c[i].restarts && run_key_at == c[i].read &&
              asked == (c[i].answered < 0), c[i].what, "restart");
    }
}

static int run_take(void)
{
    char dir[PMAX];
    int r;

    setup_nwins = 0;
    setup_yes = std_mode = comm_mode = dosdrv = 0;
    r = run_setup_take("C:\\RDC\\DOS\\RDCUINS.EXE", dir);
    strcpy(run_tmp, r ? "" : dir);
    return r;
}

/* the choices of SETUP.EXE as RDCUINS takes them: what they were made for is still so */
static void run_take_cases(void)
{
    static const char what[] = "Setup's run";
    static struct choices c, got;
    static char buf[CHS_BYTES + 2];
    static const struct { int k; const char *say, *what; } bad[] = {
        { 0, "Cannot read the choices", "no file of choices" },
        { 1, "are damaged", "a damaged file of choices" },
        { 2, "another download", "the choices of another version" },
        { 3, "another download", "the choices of another download" },
        { 4, "has changed", "choices made when another version was installed" },
        { 5, "has changed", "a chosen Windows that is not there" },
        { 6, "has changed", "a chosen Windows that is of another kind now" },
        { 7, "has changed", "a damaged record of what is installed" },
        { 8, "has changed", "the installation found in another folder now" },
    };
    unsigned i, n;
    int r;

    remove("CONFIG.SYS");
    chosen = &got;
    scan_full_here = run_truename;
    for (i = 0; i <= sizeof(bad) / sizeof(bad[0]); i++) {
        int k = i < sizeof(bad) / sizeof(bad[0]) ? bad[i].k : 9;
        memset(&c, 0, sizeof(c));
        strcpy(c.ver, k == 2 ? "0.0.0.1" : RDCU_PKG_VERSION);
        strcpy(c.source, k == 3 ? "C:\\OTHER\\DOS" : "C:\\RDC\\DOS");
        strcpy(c.dir, "C:\\USB");
        strcpy(c.inst, k == 4 ? "0.0.0.1" : CHS_NONE);
        strcpy(c.at, k == 8 ? "C:\\OLD" : "C:\\RDCUSB");
        c.std = c.dos = 1;
        if (k == 5 || k == 6 || k == 9) {
            c.n = 1;
            c.win[0].ver = k == 9 ? WV_2X : WV_31;
            strcpy(c.win[0].dir, k == 5 ? "C:\\NOSUCHWN" : "C:\\W2X");
        }
        if (k == 7) {
            MKDIR("RDCUSB");
            wfile("RDCUSB/" STFILE, "no record\r\n");
        }
        n = chs_text(&c, buf, CHS_BYTES);
        if (k == 1)
            buf[n / 2] ^= 1;
        remove(CHS_FILE);
        if (k)
            wfile(CHS_FILE, buf);
        r = st_captured(run_take, run_out, sizeof(run_out));
        if (k == 9)
            check(!r && !strcmp(run_tmp, "C:\\USB") && std_mode && dosdrv && !comm_mode && setup_yes && setup_nwins == 1,
                  "choices that fit are taken as the run's arguments", what);
        else
            check(r == 1 && strstr(run_out, bad[i].say) && strstr(run_out, "Nothing changed") && !setup_yes,
                  bad[i].what, what);
        if (k == 7) {
            remove("RDCUSB/" STFILE);
            rmdir("RDCUSB");
        }
    }
    remove(CHS_FILE);
    chosen = NULL;
    setup_yes = std_mode = comm_mode = dosdrv = 0;
}

static void run_mscdex_case(void)
{
    static char path[2 * PMAX];
    char out[PMAX], dir[PMAX], p[PMAX];
    int r;

    run_name(dir, "RUNBIN");
    MKDIR(dir);
    sprintf(path, "A:\\;%s", dir);
    path_join(p, dir, "MSCDEX.EXE");
    wfile_path(p, "MSCDEX");
    run_path = path;
    setup_int24 = setup_dos_prompt;
    setup_prompt_count = 0;
    r = find_mscdex(out);
    run_path = NULL;
    check(r && !stricmp(out, p) && !setup_prompt_count && setup_int24 == setup_dos_prompt,
          "an empty A: in PATH: MSCDEX.EXE found with no prompt, DOS's handler given back", "Setup's run");
    remove(p);
    rmdir("RUNBIN");
}

/* the look for another Windows that names a group file goes through PATH too */
static void run_group_case(void)
{
    static const char what[] = "Setup's run";
    int r;

    run_fresh(HIMEM_LINE);
    MKDIR("RUNOTH");
    wfile("RUNOTH/WIN.INI", "[windows]\r\n");
    wfile("RUNOTH/WIN200.BIN", "WIN");
    wfile("RUNOTH/PROGMAN.INI", "[Groups]\r\nGroup1=C:\\WINDOWS\\RDCUSB.GRP\r\n");
    run_path = "A:\\;RUNOTH";
    setup_int24 = setup_dos_prompt;
    setup_prompt_count = 0;
    r = setup_grp_kept("C:\\WINDOWS", "C:\\WINDOWS\\RDCUSB.GRP");
    run_path = NULL;
    check(r > 0, "a Windows on PATH that names the group file is found", what);
    check(!setup_prompt_count && setup_int24 == setup_dos_prompt,
          "an empty A: in PATH: the look for a group file asks nothing, DOS's handler given back", what);
    setup_int24 = setup_dos_prompt;
    remove("RUNOTH/WIN.INI");
    remove("RUNOTH/WIN200.BIN");
    remove("RUNOTH/PROGMAN.INI");
    rmdir("RUNOTH");
}

static struct winst run_win;
static int run_windows(void) { return windows_install(&run_win, run_dst, run_src); }

/* the camera program's item is in the group only where the run loads the camera part, and a
   later run with another choice asks for the group anew */
static void run_group_camera(void)
{
    static const char win[] = "[windows]\r\nload=\r\n";
    static const struct {
        unsigned mask;          /* chosen */
        unsigned final;         /* as the settings file leaves it, once written; 0: not yet */
        int item;
        const char *what;
    } c[] = {
        { PART_CAM, 0, 1, "the camera part chosen: the group has Camera" },
        { PART_SND, 0, 0, "run again without the camera part: the group has no Camera" },
        { PART_CAM, 0, 1, "run again with it: Camera is back" },
        { PART_SND, PART_CAM, 1, "the settings file as written has cameras: Camera" },
        { PART_CAM, PART_SND, 0, "the settings file as written leaves them out: no Camera" },
    };
    unsigned i;
    int r;

    wfile("RUNDST/" GRPEXE, "GRP");
    wfile("RUNDST/RDCUCAM.EXE", "CAM");
    /* the Tree stands for the other items: few, since the work folder's name may be long */
    wfile("RUNDST/" TREE16, "TREE");
    wfile("RUNWIN/SYSTEM.INI", "[boot]\r\nmouse.drv=mouse.drv\r\n");
    wfile("RUNWIN/WIN.INI", win);
    run_win.ver = WV_31;
    parts_set = 1;
    for (i = 0; i < sizeof(c) / sizeof(c[0]); i++) {
        remove("RUNWIN/SYSTEM.RDU");
        remove("RUNWIN/WIN.RDU");
        parts_mask = c[i].mask;
        parts_known = c[i].final != 0;
        parts_final = c[i].final;
        r = st_captured(run_windows, run_out, sizeof(run_out));
        check(!r && strstr(rfile("RUNWIN/WIN.INI"), GRP_TREE "|") &&
              strstr(rfile("RUNWIN/WIN.INI"), GRPEXE) != NULL &&
              !strstr(rfile("RUNWIN/WIN.INI"), "Camera|") == !c[i].item, c[i].what, "Setup's run");
    }
    parts_known = 0;
    parts_set = 0;
    remove("RUNDST/" GRPEXE);
    remove("RUNDST/RDCUCAM.EXE");
    remove("RUNDST/" TREE16);
}

/* a rerun without /STD, Windows' files as they are: each driver file that a key names is
   copied again, no other one, and no key is edited */
static void run_refresh_cases(void)
{
    static const struct {
        int ver;
        const char *ini;
        int snd, beep;              /* RDCUSND.DRV and RDCUBEEP.DRV are brought up to date */
        const char *what;
    } cases[] = {
        { WV_31, "[boot]\r\nmouse.drv=rdcumous.drv\r\n\r\n[drivers]\r\nwave=sndblst.drv\r\nmidi=msadlib.drv\r\n", 0, 0,
          "the mouse chosen in Windows Setup, never /STD: a rerun copies the mouse driver alone and edits no key" },
        { WV_31, "[boot]\r\nmouse.drv=rdcumous.drv\r\n\r\n[drivers]\r\nwave=sndblst.drv\r\n\r\n"
          "[RdcUsb]\r\nRdcUsbOldMouse=mouse.drv\r\nRdcUsbOldWave=sndblst.drv\r\n", 0, 0,
          "a sound card put back by hand after /STD: a rerun leaves it" },
        { WV_30, "[boot]\r\nmouse.drv=rdcumous.drv\r\nsound.drv=sound.drv\r\n", 0, 0,
          "Windows 3.0 with its own sound driver: a rerun leaves it" },
        { WV_31, "[boot]\r\nmouse.drv=rdcumous.drv\r\n\r\n[drivers]\r\naux=rdcusnd.drv\r\n", 1, 0,
          "a sound driver that one key still names is brought up to date, the other keys left" },
        { WV_30, "[boot]\r\nmouse.drv=rdcumous.drv\r\nsound.drv=rdcubeep.drv\r\n", 0, 1,
          "Windows 3.0's sound driver that its key names is brought up to date" },
    };
    static const char win[] = "[windows]\r\nload=\r\nrun=\r\n";
    unsigned i;
    int r;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        remove("RUNWIN/SYSTEM.RDU");
        remove("RUNWIN/WIN.RDU");
        wfile("RUNWIN/SYSTEM.INI", cases[i].ini);
        wfile("RUNWIN/WIN.INI", win);
        wfile("RUNDST/RDCUSND.DRV", "NEW");
        wfile("RUNDST/RDCUBEEP.DRV", "NEW");
        wfile("RUNWIN/SYSTEM/RDCUMOUS.DRV", "OLD");
        wfile("RUNWIN/SYSTEM/RDCUSND.DRV", "OLD");
        wfile("RUNWIN/SYSTEM/RDCUBEEP.DRV", "OLD");
        run_win.ver = cases[i].ver;
        r = st_captured(run_windows, run_out, sizeof(run_out));
        check(!r && !strcmp(rfile("RUNWIN/SYSTEM/RDCUMOUS.DRV"), "NEW") &&
              !strcmp(rfile("RUNWIN/SYSTEM/RDCUSND.DRV"), cases[i].snd ? "NEW" : "OLD") &&
              !strcmp(rfile("RUNWIN/SYSTEM/RDCUBEEP.DRV"), cases[i].beep ? "NEW" : "OLD") &&
              !strcmp(rfile("RUNWIN/SYSTEM.INI"), cases[i].ini) && !strcmp(rfile("RUNWIN/WIN.INI"), win),
              cases[i].what, "Setup's run");
    }
    /* sound left out: its lines go, but not on a guess where the settings file cannot be read */
    run_win.ver = WV_31;
    parts_set = 1;
    parts_mask = 0;
    for (i = 0; i < 2; i++) {
        static const char ini[] = "[boot]\r\nmouse.drv=mouse.drv\r\n\r\n[drivers]\r\nwave=rdcusnd.drv\r\n";

        remove("RUNWIN/SYSTEM.RDU");
        remove("RUNWIN/WIN.RDU");
        wfile("RUNWIN/SYSTEM.INI", ini);
        wfile("RUNWIN/WIN.INI", win);
        snd_ini_unread = !i;
        r = st_captured(run_windows, run_out, sizeof(run_out));
        check(!r && !!strstr(rfile("RUNWIN/SYSTEM.INI"), "wave=rdcusnd.drv") == !i,
              i ? "sound left out: its lines are taken back" :
              "a settings file that cannot be read: no sound line is taken out", "Setup's run");
    }
    snd_ini_unread = parts_set = 0;
    run_group_camera();
    remove("RUNDST/RDCUSND.DRV");
    remove("RUNDST/RDCUBEEP.DRV");
    remove("RUNWIN/SYSTEM/RDCUSND.DRV");
    remove("RUNWIN/SYSTEM/RDCUBEEP.DRV");
}

/* 386 enhanced mode's step (roadmap task 4.17) without /STD: the mouse driver goes in where
   the image's row is open and it takes away no mouse that worked */
/* what is known of the mouse without touching a port */
static void mouse_serial_cases(void)
{
    static const char what[] = "mouse without a port touched";
    static const struct { int type, ps2, com, serial; const char *name; } c[] = {
        { 1, 1, 1, 1, "the DOS driver's bus mouse is believed" },
        { 2, 1, 1, 1, "the DOS driver's serial mouse is believed" },
        { 3, 0, 0, 1, "the DOS driver's InPort mouse is believed" },
        { 5, 0, 0, 1, "the DOS driver's HP mouse is believed" },
        { 4, 0, 1, 0, "the DOS driver's PS/2 mouse is believed" },
        { 0, 1, 1, 0, "a PS/2 device of the BIOS: no serial mouse assumed" },
        { 0, 0, 1, 1, "nothing known and a serial port: the mouse may be there" },
        { 0, 0, 0, 0, "nothing known and no serial port: no serial mouse" },
    };
    unsigned i;

    for (i = 0; i < sizeof(c) / sizeof(c[0]); i++)
        check(mouse_serial(c[i].type, c[i].ps2, c[i].com) == c[i].serial, c[i].name, what);
}

/* another program's sound drivers keep their lines */
static void other_sound_cases(void)
{
    static const char what[] = "/STD beside another sound program";
    TEXT *t = t_new();
    static char val[LMAX];

    add(t, "[boot]");
    add(t, "sound.drv=winbeep.drv");
    add(t, "[drivers]");
    add(t, "wave=winsound.drv");
    add(t, "midi=winsound.drv");
    add(t, "aux=winsound.drv");
    check(!snd_install(t, "wb") && ini_find(t, "drivers", "wave", val) >= 0 && !strcmp(val, "winsound.drv") &&
          ini_find(t, "boot", "sound.drv", val) >= 0 && !strcmp(val, "winbeep.drv"),
          "WINSOUND.DRV and WINBEEP.DRV are kept", what);
    t_free(t);

    /* a key that names no other program's driver is set up beside them */
    t = t_new();
    add(t, "[drivers]");
    add(t, "wave=winsound.drv");
    check(!snd_install(t, "w") && ini_find(t, "drivers", "midi", val) >= 0 && !stricmp(val, "RDCUSND.DRV"),
          "a key without one is set up", what);
    check(!sys_remove(t, "C:\\WINDOWS") && ini_find(t, "drivers", "wave", val) >= 0 && !strcmp(val, "winsound.drv") &&
          ini_find(t, "drivers", "midi", val) < 0, "removal keeps the other program's line", what);
    t_free(t);

    /* WINAUDIO's lines: kept by /STD and by removal */
    t = t_new();
    add(t, "[boot]");
    add(t, "sound.drv=winbeep.drv");
    add(t, "[drivers]");
    add(t, "wave=winsound.drv");
    add(t, "midi=winsound.drv");
    add(t, "aux=winsound.drv");
    check(!snd_install(t, "wb") && !sys_remove(t, "C:\\WINDOWS") &&
          ini_find(t, "drivers", "wave", val) >= 0 && !strcmp(val, "winsound.drv") &&
          ini_find(t, "drivers", "midi", val) >= 0 && !strcmp(val, "winsound.drv") &&
          ini_find(t, "drivers", "aux", val) >= 0 && !strcmp(val, "winsound.drv") &&
          ini_find(t, "boot", "sound.drv", val) >= 0 && !strcmp(val, "winbeep.drv"),
          "WINAUDIO's lines survive /STD and removal", what);
    t_free(t);
}

static int run_other_version(void)
{
    other_version_say();
    return 0;
}

/* Windows 3.0 beside 3.1: the warning, with the way out only where the 3.0 row is open */
static void other_version_cases(void)
{
    static const char what[] = "Windows 3.0 beside 3.1";
    int was31 = pkg_gate_31, was30 = pkg_gate_30, was = setup_nwins;
    struct winst first = setup_wins[0];

    memset(&setup_wins[0], 0, sizeof(setup_wins[0]));
    strcpy(setup_wins[0].dir, "C:\\WIN30");
    setup_wins[0].ver = WV_30;
    setup_nwins = 1;
    enh_mask = 1;
    pkg_gate_31 = 1;
    pkg_gate_30 = 0;
    st_captured(run_other_version, run_out, sizeof(run_out));
    check(strstr(run_out, "loads the driver for Windows 3.1") && !strstr(run_out, "/WINVXD:30"),
          "the 3.0 row closed: no way named", what);
    pkg_gate_30 = 1;
    st_captured(run_other_version, run_out, sizeof(run_out));
    check(strstr(run_out, "for Windows 3.1; for Windows 3.0 add a startup configuration with /WINVXD:30 "
                          "(see SETTINGS.TXT)") != NULL,
          "the 3.0 row open: the second startup configuration named", what);
    setup_wins[0] = first;
    setup_nwins = was;
    enh_mask = 0;
    pkg_gate_31 = was31;
    pkg_gate_30 = was30;
}

static void run_enhanced_cases(void)
{
    static const char what[] = "Setup's run";
    static const struct { const char *drv; int wfw, gate, mouse, put; const char *name; int std, novxd; } c[] = {
        { "mouse.drv", 0, 1, 0, 1, "enhanced mode: Windows' own mouse driver gives way" },
        { "mouse.drv", 1, 1, 0, 1, "enhanced mode: Windows for Workgroups 3.11 gets it too" },
        { "mouse.drv", 0, 0, 0, 0, "a closed row: Windows keeps its mouse driver" },
        { "mouse.drv", 1, 0, 0, 0, "a closed row: nothing in Windows for Workgroups 3.11" },
        { "msmouse.drv", 0, 1, 0, 0, "enhanced mode: a maker's mouse driver is kept" },
        { "mouse.drv\r\n[386Enh]\r\nmouse=lvmd.386", 0, 1, 0, 0,
          "enhanced mode: a maker's mouse line in [386Enh] keeps the driver" },
        { "mouse.drv\r\n[386Enh]\r\nmouse=*vmd", 1, 1, 0, 1,
          "enhanced mode: Windows' own [386Enh] mouse line does not" },
        { "mouse.drv\r\n[386Enh]\r\nmouse=lvmd.386", 0, 1, 0, 0,
          "enhanced mode: a maker's [386Enh] mouse line keeps the driver under /STD too", 1 },
        { "mouse.drv", 0, 1, 1, 0, "enhanced mode: a serial mouse keeps its driver" },
        { "C:\\MS\\MOUSE.DRV", 0, 1, 0, 0, "enhanced mode: a driver named with a path is kept" },
        { "C:\\MS\\MOUSE.DRV", 0, 1, 0, 0, "enhanced mode: a path is kept under /STD too", 1 },
        { "mouse.drv", 0, 1, 0, 0, "enhanced mode: a startup line with /NOVXD keeps the mouse driver", 0, 1 },
    };
    char ini[80];
    unsigned i;
    int r, put, was = pkg_gate_31;

    std_mode = comm_mode = 0;
    for (i = 0; i < sizeof(c) / sizeof(c[0]); i++) {
        run_win.wfw = c[i].wfw;
        std_mode = c[i].std;
        pkg_gate_31 = c[i].gate;
        enh_mask = 1;
        model_mouse = c[i].mouse;
        enh_novxd = c[i].novxd;
        remove("RUNWIN/SYSTEM/RDCUMOUS.DRV");
        remove("RUNWIN/SYSTEM.RDU");
        sprintf(ini, "[boot]\r\nmouse.drv=%s\r\n", c[i].drv);
        wfile("RUNWIN/SYSTEM.INI", ini);
        wfile("RUNDST/RDCUMOUS.DRV", "NEW");
        wfile("RUNDST/RDCUWHL.EXE", "NEW");
        r = st_captured(run_windows, run_out, sizeof(run_out));
        put = strstr(rfile("RUNWIN/SYSTEM.INI"), "mouse.drv=RDCUMOUS.DRV") != NULL ||
              strstr(rfile("RUNWIN/SYSTEM.INI"), "mouse.drv=rdcumous.drv") != NULL;
        check(!r && put == c[i].put && (put || strstr(rfile("RUNWIN/SYSTEM.INI"), c[i].drv)), c[i].name, what);
    }
    std_mode = 0;
    remove("RUNWIN/SYSTEM/RDCUMOUS.DRV");
    run_win.wfw = 1;
    wfile("RUNWIN/SYSTEM.INI", "[boot]\r\nmouse.drv=other.drv\r\n");
    wfile("RUNWIN/WIN.INI", "[windows]\r\nload=\r\nrun=\r\n");
    remove("RUNWIN/RDCUSB.GRP");
    r = wfw_clean(&run_win);
    wfile("RUNWIN/SYSTEM.INI", "[boot]\r\nmouse.drv=rdcumous.drv\r\n");
    remove("RUNWIN/SYSTEM/RDCUMOUS.DRV");
    wfile("RUNDST/RDCUMOUS.DRV", "NEW");
    check(!drv_refresh(&run_win, "RUNDST", "RDCUMOUS.DRV") && !strcmp(rfile("RUNWIN/SYSTEM/RDCUMOUS.DRV"), "NEW"),
          "enhanced mode: this package's mouse driver is brought up to date in Windows for Workgroups", what);
    remove("RUNWIN/SYSTEM/RDCUMOUS.DRV");
    wfile("RUNWIN/SYSTEM.INI", "[boot]\r\nmouse.drv=other.drv\r\n[RdcUsb]\r\nRdcUsbOldMouse=mouse.drv\r\n");
    check(r && !wfw_clean(&run_win), "enhanced mode: a saved mouse driver marks Windows for Workgroups as this package's", what);
    wfile("RUNWIN/SYSTEM.INI", "[boot]\r\nmouse.drv=other.drv\r\n");
    wfile("RUNWIN/WIN.INI", "[windows]\r\nload=C:\\RDCUSB\\rdcuwhl.exe\r\n");
    check(!wfw_clean(&run_win), "enhanced mode: the wheel helper marks Windows for Workgroups as this package's", what);
    wfile("RUNWIN/WIN.INI", "[windows]\r\nload=\r\nrun=\r\n");
    pkg_gate_31 = was;
    enh_mask = 0;
    model_mouse = 0;
    enh_novxd = 0;
    run_win.wfw = 0;
}

static void run_windows_cases(void)
{
    static const char what[] = "Setup's run";
    int r;

    run_fresh(HIMEM_LINE);
    st_cur = NULL;
    MKDIR("RUNWIN");
    MKDIR("RUNWIN\\SYSTEM");
    memset(&run_win, 0, sizeof(run_win));
    run_name(run_win.dir, "RUNWIN");
    run_win.ver = WV_31;
    std_mode = comm_mode = 0;
    remove("RUNWIN/SYSTEM.RDU");
    remove("RUNWIN/WIN.RDU");
    wfile("RUNWIN/WIN.INI", "[windows]\r\nload=\r\nrun=\r\n");
    wfile("RUNDST/RDCUMOUS.DRV", "NEW");
    wfile("RUNDST/RDCUWHL.EXE", "NEW");
    wfile("RUNWIN/SYSTEM/RDCUMOUS.DRV", "OLD");
    wfile("RUNWIN/SYSTEM.INI", "[boot]\r\nmouse.drv=mouse.drv\r\n");
    r = st_captured(run_windows, run_out, sizeof(run_out));
    check(!r && !strcmp(rfile("RUNWIN/SYSTEM/RDCUMOUS.DRV"), "OLD") && strstr(run_out, "own mouse driver kept"),
          "without /STD a Windows with its own mouse driver keeps it", what);
    wfile("RUNWIN/SYSTEM.INI", "[boot]\r\nmouse.drv=rdcumous.drv\r\n\r\n[RdcUsb]\r\nRdcUsbOldMouse=mouse.drv\r\n");
    r = st_captured(run_windows, run_out, sizeof(run_out));
    check(!r && !strcmp(rfile("RUNWIN/SYSTEM/RDCUMOUS.DRV"), "NEW") && !strstr(run_out, "own mouse driver kept"),
          "a rerun without /STD brings the drivers of an earlier /STD up to date", what);

    run_refresh_cases();

    /* the communications pair: set up with /COMM, then brought up to date without it */
    wfile("RUNWIN/SYSTEM.INI", "[boot]\r\ncomm.drv=comm.drv\r\n");
    remove("RUNWIN/SYSTEM.RDU");
    wfile("RUNSRC/" COMMDRV, "ONE");
    wfile("RUNSRC/" COMMHELP, "ONE");
    comm_mode = 1;
    r = st_captured(run_windows, run_out, sizeof(run_out));
    comm_mode = 0;
    check(!r && !strcmp(rfile("RUNWIN/SYSTEM/" COMMDRV), "ONE"), "/COMM sets the pair up", what);
    wfile("RUNSRC/" COMMDRV, "TWO");
    wfile("RUNSRC/" COMMHELP, "TWO");
    r = st_captured(run_windows, run_out, sizeof(run_out));
    check(!r && !strcmp(rfile("RUNWIN/SYSTEM/" COMMDRV), "TWO") && !strcmp(rfile("RUNWIN/SYSTEM/" COMMHELP), "TWO"),
          "a rerun without /COMM brings the communications pair up to date", what);
    wremove("RUNSRC/" COMMDRV);
    wremove("RUNSRC/" COMMHELP);
    r = st_captured(run_windows, run_out, sizeof(run_out));
    check(!r && !strcmp(rfile("RUNWIN/SYSTEM/" COMMDRV), "TWO"),
          "a rerun from a folder without the pair leaves it, and goes on", what);
    remove("RUNWIN/SYSTEM/" COMMDRV);
    remove("RUNWIN/SYSTEM/" COMMHELP);
    mouse_serial_cases();
    other_sound_cases();
    other_version_cases();
    run_enhanced_cases();
    remove("RUNWIN/SYSTEM/RDCUMOUS.DRV");
    remove("RUNWIN/SYSTEM.INI");
    remove("RUNWIN/SYSTEM.RDU");
    remove("RUNWIN/WIN.INI");
    remove("RUNWIN/WIN.RDU");
    rmdir("RUNWIN/SYSTEM");
    rmdir("RUNWIN");
}

static char run_dir[PMAX];
static int run_strip(void)
{
    int r;

    un_reset();
    un_plan = 1;
    run_dir[0] = 0;
    r = cfg_strip(run_cfg, run_dir);
    un_plan = 0;
    return r;
}

/* LASTDRIVE=Z beside a CONFIG.RDU that an earlier installation left */
static void run_lastdrive_cases(void)
{
    static const char what[] = "Setup's run";
    char state[PMAX];
    STATE *s, *o;
    int r, w;

    run_fresh("FILES=30\r\nLASTDRIVE=Z\r\n");
    wfile("CONFIG.RDU", "FILES=30\r\n");
    s = st_new();
    st_vparse("0.1.0.0", s->ver);
    st_cur = s;
    st_curpath[0] = 0;
    st_set(s, STS_ORIGINALS, run_cfg, "kept");
    r = st_captured(run_strip, run_out, sizeof(run_out));
    check(!r && !un_changes && !strstr(run_out, "removing: LASTDRIVE=Z"),
          "a LASTDRIVE=Z the user added beside an older CONFIG.RDU stays", what);
    st_free(s);

    run_fresh(HIMEM_LINE);
    wfile("CONFIG.RDU", "FILES=30\r\n");
    s = st_new();
    st_vparse("0.1.0.0", s->ver);
    st_cur = s;
    path_join(state, run_dst, STFILE);
    strcpy(st_curpath, state);
    w = warnings;
    quiet(1);
    r = setup_ini(run_journal, run_src, run_dst, NULL, run_cfg, 1);
    quiet(0);
    o = st_new();
    check(!r && warnings == w && strstr(rfile("CONFIG.SYS"), "LASTDRIVE=Z") && !st_read(state, o),
          "Setup's own LASTDRIVE=Z recorded in a state file that reads back", what);
    st_cur = o;
    st_curpath[0] = 0;
    r = st_captured(run_strip, run_out, sizeof(run_out));
    check(!r && un_changes && strstr(run_out, "removing: LASTDRIVE=Z"),
          "Setup's own LASTDRIVE=Z beside an older CONFIG.RDU goes", what);
    st_cur = NULL;
    st_free(o);
    st_free(s);
    un_reset();
    remove("CONFIG.RDU");
}

static void run_cases(void)
{
    STATE *was = setup_st;
    char drv = setup_bootdrv, vmm[PMAX + 30];
    int i, n = setup_nwins, quiet_was = ed_quiet;

    if (!getcwd(run_cwd, sizeof(run_cwd)) || chdir(wd) || !getcwd(run_root, sizeof(run_root)))
        return;
    strcpy(run_wd, wd);
    strcpy(wd, run_root);
    setup_bootdrv = '!';
    setup_nwins = 0;
    ed_quiet = 0;
    dosdrv = 0;
    setup_st = NULL;
    ed_flush = NULL;
    ed_attrs = NULL;
    ed_restore = NULL;
    ed_clear = NULL;
    run_lists[0x20] = 4;
    run_name(run_src, "RUNSRC");
    run_name(run_dst, "RUNDST");
    run_name(run_cfg, "CONFIG.SYS");
    MKDIR(run_src);
    MKDIR(run_dst);
    MKDIR("RUNW95");
    MKDIR("RUNW95\\SYSTEM");
    sprintf(vmm, "WinDir=%s\\RUNW95\r\n", run_root);
    wfile("MSDOS.SYS", vmm);
    wfile("RUNW95/SYSTEM/VMM32.VXD", "VMM32");
    check(run_win9x_installed(), "the model's machine has Windows 95", "Setup's run");
    run_cut_cases();
    run_message_cases();
    run_confirm_cases();
    run_take_cases();
    run_restart_cases();
    run_mscdex_case();
    run_group_case();
    run_windows_cases();
    run_lastdrive_cases();

    run_fresh("");
    remove(run_cfg);
    for (i = 0; run_pkgfiles[i].name; i++) {
        path_join(vmm, run_dst, run_pkgfiles[i].name);
        remove(vmm);
        path_join(vmm, run_src, run_pkgfiles[i].name);
        remove(vmm);
    }
    rmdir(run_src);
    rmdir(run_dst);
    remove("MSDOS.SYS");
    remove("RUNW95/SYSTEM/VMM32.VXD");
    rmdir("RUNW95/SYSTEM");
    rmdir("RUNW95");
    st_free(setup_st);
    setup_st = was;
    st_cur = NULL;
    st_curpath[0] = 0;
    setup_bootdrv = drv;
    setup_nwins = n;
    ed_quiet = quiet_was;
    chdir(run_cwd);
    strcpy(wd, run_wd);
}
#endif

static void review_cases(void)
{
    static const char *const files[] = { "RDCUSB.TXT", SYSFILE, NULL };
    static const char nul[] = "[a]\r\nk=12\0 34\r\n", pad[] = "[a]\r\nk=12\r\n\032\0\0";
    const char *what = "review";
    STATE *was = setup_st;
    char dir[PMAX] = "C:\\", p[260];
    TEXT *t = t_new();
    FILE *f;
    int r;

    setup_st = NULL;
    quiet(1);
    r = setup_preflight(dir, 1);
    quiet(0);
    check(r == 1, "the root of a drive is refused as the folder", what);
    st_free(setup_st);
    setup_st = was;
    st_cur = NULL;
    st_curpath[0] = 0;

    add(t, "PATH C:\\DOS;C:\\RDCUSB");
    wpath(p, "REVIEW.BAT");
    un_reset();
    un_watch(files);
    un_plan = 1;
    quiet(1);
    un_file(jn, t, p, 0);
    quiet(0);
    check(!drv_named("RDCUSB.TXT"), "a PATH with the default folder does not name the manual", what);
    add(t, "TYPE C:\\RDCUSB\\RDCUSB.TXT");
    quiet(1);
    un_file(jn, t, p, 0);
    quiet(0);
    check(drv_named("RDCUSB.TXT") && !drv_named(SYSFILE), "a line with the manual's whole name does", what);
    un_plan = 0;
    un_watch(NULL);
    un_reset();
    t_free(t);

    f = fopen(p, "wb");
    fwrite(nul, 1, sizeof(nul) - 1, f);
    fclose(f);
    t = t_new();
    check(t_load_marked(t, p) < 0, "a file with a NUL in a line is not read for an edit", what);
    t_free(t);
    t = t_new();
    check(t_load(t, p) < 0, "nor a startup file with one", what);
    t_free(t);
    f = fopen(p, "wb");
    fwrite(pad, 1, sizeof(pad) - 1, f);
    fclose(f);
    t = t_new();
    check(!t_load(t, p) && t->n >= 2 && !strcmp(t->l[1], "k=12"), "NULs after a Ctrl+Z are read past", what);
    t_free(t);
    remove(p);
}

static void ini_cases(void)
{
    unsigned i;

    for (i = 0; i < sizeof(inis) / sizeof(inis[0]); i++)
        ini_case(&inis[i], i);
}

static void setup_folder_cases(void);

static void enhanced_cases(void);

static const struct {
    const char *name;
    void (*run)(void);
} sections[] = {
    {"cfg", cfg_cases},
    {"winaudio", winaudio_cases},
    {"ini", ini_cases},
    {"lap", test_lap},
    {"lapmore", test_lap_more},
    {"laprecord", test_lap_record},
    {"lapforms", test_lap_forms},
    {"lapkeylines", test_lap_keys_lines},
    {"lapnamed", test_lap_named},
    {"lapkeys", test_lap_keys_asked},
    {"lapkept", test_lap_keys_kept},
    {"lapasked", test_lap_asked},
    {"lapswitches", test_lap_record_switches},
    {"laplines", test_lap_lines},
    {"lappending", test_lap_pending},
    {"shell", test_shell_same},
    {"own", test_removal_own},
    {"lapfar", test_lap_keys_far},
    {"lapother", test_lap_other},
    {"parts", test_parts},
    {"sound_enh", test_sound_enh},
    {"dos_ini", dos_ini_cases},
    {"setup_dos", setup_dos_cases},
    {"keep_ini", keep_ini_cases},
    {"finding", finding_cases},
    {"cfg_limit", cfg_limit_cases},
    {"setup", setup_cases},
    {"setup_file", setup_file_cases},
    {"setup_main", setup_main_cases},
    {"setup_unattended", setup_unattended_cases},
    {"setup_folders", setup_folder_cases},
    {"name", name_cases},
    {"cd", cd_cases},
    {"wapi", wapi_cases},
    {"name_rule", name_rule_cases},
    {"replace", replace_cases},
    {"collision", collision_cases},
    {"upgrade", upgrade_cases},
    {"own", own_cases},
    {"uni", uni_cases},
    {"orch", orch_cases},
    {"grp", grp_cases},
    {"progman_backup", progman_backup_cases},
    {"win_empty", win_empty_cases},
    {"comm", comm_cases},
    {"comm_helper", comm_helper_cases},
    {"freedos", freedos_cases},
    {"state", state_cases},
    {"enhanced", enhanced_cases},
#ifndef __LINUX__
    {"setup_run", run_cases},
#endif
    {"review", review_cases}
};

#define SECTION_COUNT (sizeof(sections) / sizeof(sections[0]))

static int select_sections(const char *only, int *selected)
{
    size_t len;
    unsigned i;

    for (;;) {
        len = strcspn(only, ",");
        for (i = 0; i < SECTION_COUNT; i++) {
            if (strlen(sections[i].name) == len && !strncmp(only, sections[i].name, len))
                break;
        }
        if (i == SECTION_COUNT)
            return 0;
        selected[i] = 1;
        if (!only[len])
            return 1;
        only += len + 1;
    }
}

/* Open the map only after the sections finish using their working files. */
static int write_map(int complete)
{
    FILE *file;

    if (!map_error) {
        file = fopen(map_path, "wb");
        if (!file) {
            printf("FAIL: cannot open check map %s\n", map_path);
            return 1;
        }
        if (map_used && fwrite(map_buffer, 1, map_used, file) != map_used)
            map_error = 1;
        if (!map_error && complete && fprintf(file, "#\tcomplete: %d\n", checks) < 0)
            map_error = 1;
        if (fclose(file))
            map_error = 1;
    }
    if (map_error)
        printf("FAIL: cannot write check map %s\n", map_path);
    return map_error;
}

/* ---------------------------------------------------------------- record 0048, sections
   10.4 to 10.6: each configuration's selector carried, the plan's selectors, the other
   packages' lines before the driver's, the configurations the memory figure names, and /O's
   refusal of a selector */

#define SEL_DIR "C:\\RDCUSB"
#define SEL_HIMEM "DEVICE=C:\\DOS\\HIMEM.SYS"
#define SEL_LINE "DEVICE=" SEL_DIR "\\" SYSFILE

/* a startup choice that can bring Windows up without the enhanced mode driver */
static void unserved_cases(void)
{
    static const char what[] = "enhanced mode step";
    static const struct { const char *a, *b; int unserved; const char *name; } u[] = {
        { SEL_LINE " /WINVXD:31", SEL_LINE " /WINVXD:31", 0, "every choice has the driver" },
        { SEL_LINE " /WINVXD:31", SEL_LINE " /NOVXD", 1, "a /NOVXD choice leaves Windows without it" },
        { SEL_LINE " /WINVXD:31", SEL_LINE " /NOINI", 1, "a /NOINI choice with no selector is without it" },
        { SEL_LINE " /WINVXD:31", SEL_LINE " /WINVXD:9", 1, "a wrong selector leaves Windows without it" },
        { SEL_LINE " /WINVXD:31", SEL_LINE " -WINVXD:31", 1, "no selector and no setting leaves Windows without it" },
    };
    unsigned j;
    TEXT *t;

    for (j = 0; j < sizeof(u) / sizeof(u[0]); j++) {
        t = t_new();
        add(t, "[menu]");
        add(t, "menuitem=a");
        add(t, "menuitem=b");
        add(t, "[common]");
        add(t, "DEVICE=C:\\DOS\\HIMEM.SYS");
        add(t, "[a]");
        add(t, u[j].a);
        add(t, "[b]");
        add(t, u[j].b);
        cfg_sel_add = 0;
        check(cfg_unserved(t, SEL_DIR, NULL, 0) == u[j].unserved, u[j].name, what);
        t_free(t);
    }
    /* a choice with no HIMEM gets no line of the driver */
    t = t_new();
    add(t, "[menu]");
    add(t, "menuitem=a");
    add(t, "menuitem=b");
    add(t, "[a]");
    add(t, "DEVICE=C:\\DOS\\HIMEM.SYS");
    add(t, "[b]");
    add(t, "FILES=30");
    cfg_sel_add = 31;
    check(cfg_unserved(t, SEL_DIR, NULL, 0) == 1, "a choice with no line of the driver leaves Windows without it", what);
    t_free(t);
    cfg_sel_add = 0;
}

/* the run's own selector (roadmap task 4.17): where it goes, where it does not, and what
   the lines name afterwards; and the mouse driver given back exactly */
static void enhanced_cases(void)
{
    static const char what[] = "enhanced mode step";
    static const struct { const char *line, *want; int add, targets; const char *name; } c[] = {
        { NULL, SEL_LINE " /WINVXD:31", 31, 1, "a new line takes the 3.1x selector" },
        { NULL, SEL_LINE " /WINVXD:30", 30, 2, "a new line takes the 3.0 selector" },
        { NULL, SEL_LINE, 0, 4, "no selector where the run adds none" },
        { SEL_LINE " /WINVXD:30", SEL_LINE " /WINVXD:30", 31, 2, "the line's own selector is kept" },
        { SEL_LINE " /NOVXD", SEL_LINE " /NOVXD", 31, 0, "/NOVXD gets no selector" },
        { SEL_LINE " /WINVXD:31 /WINVXD:30", SEL_LINE " /WINVXD:31 /WINVXD:30", 0, 2,
          "a line's last selector counts" },
        { SEL_LINE " /WINVXD:30 -WINVXD:31", SEL_LINE " /WINVXD:30 -WINVXD:31", 0, 2,
          "a selector the driver does not read is passed over" },
        { SEL_LINE " /WINVXD:9 /WINVXD:31", SEL_LINE " /WINVXD:9 /WINVXD:31", 0, 0,
          "a malformed selector keeps the line's image out" },
        { SEL_LINE " /WIN", SEL_LINE " /WINVXD:31 /WIN", 31, 1, "/WIN gets the selector it needs" },
    };
    static const char *const old[] = { "mouse.drv", "MOUSE.DRV", "msmouse.drv", "" };
    TEXT *t, *was;
    unsigned i;
    int k;

    unserved_cases();
    for (i = 0; i < sizeof(c) / sizeof(c[0]); i++) {
        t = t_new();
        add(t, "DEVICE=C:\\DOS\\HIMEM.SYS");
        if (c[i].line)
            add(t, c[i].line);
        cfg_sel_add = c[i].add;
        check(cfg_targets(t, SEL_DIR, NULL) == c[i].targets && t->n == (c[i].line ? 2 : 1),
              "the lines' images, the text not changed", what);
        cfg_add(t, SEL_DIR, NULL);
        check(t->n == 2 && !strcmp(t->l[1], c[i].want), c[i].name, what);
        t_free(t);
    }
    /* /O's switches take the old ones' place */
    t = t_new();
    add(t, "DEVICE=C:\\DOS\\HIMEM.SYS");
    cfg_sel_add = 31;
    check(cfg_targets(t, SEL_DIR, "/NOVXD") == 0, "/O /NOVXD names no image", what);
    cfg_add(t, SEL_DIR, "/NOVXD");
    check(t->n == 2 && !strcmp(t->l[1], SEL_LINE " /NOVXD"), "/O /NOVXD writes no selector", what);
    t_free(t);
    cfg_sel_add = 0;

    /* mouse.drv and its description after an install and a removal, byte for byte */
    for (i = 0; i < sizeof(old) / sizeof(old[0]); i++) {
        char line[80];
        int same;

        t = t_new();
        was = t_new();
        for (k = 0; k < 2; k++) {
            TEXT *x = k ? was : t;
            add(x, "[boot]");
            if (old[i][0]) {
                sprintf(line, "mouse.drv=%s", old[i]);
                add(x, line);
            }
            add(x, "[boot.description]");
            add(x, "display.drv=VGA");
            if (old[i][0])
                add(x, "mouse.drv=A maker's own words");
        }
        same = !sys_install(t, "") && !sys_remove(t, "C:\\WINDOWS") && t->n == was->n;
        for (k = 0; same && k < was->n; k++)
            same = !strcmp(t->l[k], was->l[k]);
        check(same, old[i][0] ? old[i] : "no mouse.drv line", what);
        t_free(t);
        t_free(was);
    }
}

static int sel_count(TEXT *t, const char *line)
{
    int i, n = 0;
    for (i = 0; i < t->n; i++)
        n += !strcmp(t->l[i], line);
    return n;
}

static int sel_drivers(TEXT *t)
{
    int i, n = 0;
    for (i = 0; i < t->n; i++)
        n += dev_line(t->l[i], SYSFILE, NULL, NULL);
    return n;
}

static int sel_seen;
static char sel_names[80];

static void sel_each(void *arg, const char *name, const char *opts)
{
    (void)arg;
    sel_seen++;
    strcat(sel_names, name);
    strcat(sel_names, "=");
    strcat(sel_names, opts);
    strcat(sel_names, ";");
}

static void setup_folder_cases(void)
{
    static const char *const one[] = { SEL_HIMEM, "DEVICE=C:\\OLD\\RDCUDOS.SYS /WINVXD:31 /R:3", NULL };
    static const char *const bare[] = { SEL_HIMEM, NULL };
    static const char *const zero[] = { SEL_HIMEM, "DEVICE=C:\\OLD\\RDCUDOS.SYS /WINVXD:0", NULL };
    static const char *const noxms[] = { "DEVICE=C:\\OLD\\RDCUDOS.SYS /WINVXD:31", NULL };
    static const char *const two[] = { "[menu]", "menuitem=a", "menuitem=b", "[common]", SEL_HIMEM,
        "[a]", "DEVICE=C:\\OLD\\RDCUDOS.SYS /WINVXD:30", "[b]", "DEVICE=C:\\OLD\\RDCUDOS.SYS /R:2 /WINVXD:31", NULL };
    static const char *const half[] = { "[menu]", "menuitem=a", "menuitem=b", "[common]", SEL_HIMEM,
        "[a]", "DEVICE=C:\\OLD\\RDCUDOS.SYS /WINVXD:31", "[b]", "DEVICE=C:\\OLD\\RDCUDOS.SYS", NULL };
    static const char *const shared[] = { "[menu]", "menuitem=a", "menuitem=b", "[common]", SEL_HIMEM,
        "DEVICE=C:\\OLD\\RDCUDOS.SYS /WINVXD:31", "[a]", "[b]", NULL };
    static const char *const plat[] = { SEL_HIMEM, "DEVICE=C:\\PLAT\\PLATDRV.SYS /X",
        "DEVICEHIGH=C:\\HID\\RDCHDRV.SYS", NULL };
    static const char *const late[] = { "[menu]", "menuitem=a", "menuitem=b", "[common]", SEL_HIMEM,
        "[b]", "[common]", "DEVICE=C:\\PLAT\\PLATDRV.SYS", "[a]", "DEVICE=C:\\X\\X.SYS", NULL };
    static const char *const lateh[] = { "[menu]", "menuitem=a", "menuitem=b", "[common]", SEL_HIMEM,
        "[b]", "[common]", "DEVICE=C:\\HID\\RDCHDRV.SYS", "[a]", "DEVICE=C:\\X\\X.SYS", NULL };
    static const char *const lateo[] = { "[menu]", "menuitem=a", "menuitem=b", "[common]", SEL_HIMEM,
        "[b]", "[common]", "DEVICE=C:\\Y\\Y.SYS", "[a]", "DEVICE=C:\\X\\X.SYS", NULL };
    const char *what = "selector";
    char program[] = "RDCUINS.EXE", o[] = "/O", r3[] = "/R:3", vxd[] = "/WINVXD:31", glued[] = "/R:3/winvxd:30";
    char *argv[5];
    TEXT *t;
    int r, w, i;

    /* every rewrite of a line keeps that line's own selector */
    t = text_of(one);
    r = cfg_add(t, SEL_DIR, "/SPEED:150");
    check(r == 1 && t->n == 2 && !strcmp(t->l[1], SEL_LINE " /WINVXD:31 /SPEED:150"),
          "a new /O list keeps the line's own selector", what);
    t_free(t);
    t = text_of(one);
    r = cfg_add(t, SEL_DIR, NULL);
    check(r == 1 && t->n == 2 && !strcmp(t->l[1], SEL_LINE " /WINVXD:31 /R:3"),
          "an upgrade keeps the line's own selector, once", what);
    t_free(t);
    t = text_of(bare);
    r = cfg_add(t, SEL_DIR, "/WINVXD:31 /R:3");
    check(r == 0 && t->n == 2 && !strcmp(t->l[1], SEL_LINE " /R:3"),
          "a selector in the switches given is not written", what);
    t_free(t);
    t = text_of(two);
    r = cfg_add(t, SEL_DIR, "/SPEED:150");
    check(r == 2 && t->n == 9 && !strcmp(t->l[6], SEL_LINE " /WINVXD:30 /SPEED:150") &&
          !strcmp(t->l[8], SEL_LINE " /WINVXD:31 /SPEED:150") && !strcmp(t->l[5], "[a]") &&
          !strcmp(t->l[7], "[b]") && cfg_check(t) == 0,
          "each configuration keeps its own selector, in its own block", what);
    t_free(t);
    t = text_of(half);
    r = cfg_add(t, SEL_DIR, NULL);
    check(r == 2 && !strcmp(t->l[6], SEL_LINE " /WINVXD:31") && !strcmp(t->l[8], SEL_LINE) &&
          cfg_check(t) == 0, "a configuration with no selector gets none from another's line", what);
    t_free(t);
    t = text_of(shared);
    r = cfg_add(t, SEL_DIR, "/R:3");
    check(r == 1 && t->n == 8 && sel_count(t, SEL_LINE " /WINVXD:31 /R:3") == 1 && sel_drivers(t) == 1,
          "configurations of one line keep one line with its selector", what);
    t_free(t);

    /* the plan's selectors, the text not changed, nothing said */
    t = text_of(one);
    w = warnings;
    quiet(1);
    check(cfg_vxd(t, SEL_DIR, 1) == 1 && cfg_vxd(t, SEL_DIR, 0) == 1 && t->n == 2 && !strcmp(t->l[1], one[1]),
          "a line's own selector is effective after the run, the text not changed", what);
    t_free(t);
    t = text_of(bare);
    check(cfg_vxd(t, SEL_DIR, 1) == 2 && cfg_vxd(t, SEL_DIR, 0) == 0 && t->n == 1,
          "the run's new line has no selector of its own; the text as it is has no line", what);
    t_free(t);
    t = text_of(zero);
    check(cfg_vxd(t, SEL_DIR, 1) == 0, "a selector of 0 is no selector, and the file's is not read", what);
    t_free(t);
    t = text_of(half);
    check(cfg_vxd(t, SEL_DIR, 1) == 3, "one configuration with a selector and one without", what);
    t_free(t);
    t = text_of(noxms);
    check(cfg_vxd(t, SEL_DIR, 1) == 1, "a line the plan cannot place stays, with its selector", what);
    t_free(t);
    fflush(stdout);
    check(!rfile("QUIET.TMP")[0] && warnings == w, "the plan says nothing", what);
    quiet(0);

    /* the other packages' lines: the driver's after them, theirs as they were */
    t = text_of(plat);
    r = cfg_add(t, SEL_DIR, NULL);
    check(r == 0 && t->n == 4 && !strcmp(t->l[3], SEL_LINE) && !strcmp(t->l[1], plat[1]) &&
          !strcmp(t->l[2], plat[2]), "the driver's new line after the other packages' lines, theirs as they were", what);
    t_free(t);
    t = text_of(late);
    w = warnings;
    quiet(1);
    r = cfg_add(t, SEL_DIR, NULL);
    fflush(stdout);
    i = strstr(rfile("QUIET.TMP"), "no place in the configuration b follows the lines of the other rdc packages: "
               "no line is written there") != NULL;
    quiet(0);
    check(r == 0 && t->n == 11 && !strcmp(t->l[10], SEL_LINE) && sel_drivers(t) == 1 &&
          !strcmp(t->l[7], late[7]) && warnings == w + 1 && i,
          "a configuration with no place after the platform's line gets no line, with a warning", what);
    t_free(t);
    t = text_of(lateh);
    quiet(1);
    r = cfg_add(t, SEL_DIR, NULL);
    quiet(0);
    check(r == 0 && t->n == 11 && !strcmp(t->l[10], SEL_LINE) && sel_drivers(t) == 1,
          "a configuration with no place after rdc-winhid's line gets no line", what);
    t_free(t);
    t = text_of(lateo);
    quiet(1);
    r = cfg_add(t, SEL_DIR, NULL);
    quiet(0);
    check(r == CFG_NOPLACE && t->n == 10 && !sel_drivers(t),
          "with no other package's line there, no one place is still nothing written", what);
    t_free(t);

    /* the memory figure's configurations: each one that loads the driver, with its line */
    t = text_of(two);
    cfg_add(t, SEL_DIR, "/IRQ");
    sel_seen = 0;
    sel_names[0] = 0;
    r = cfg_each(t, sel_each, NULL);
    check(r == 2 && sel_seen == 2 && !strcmp(sel_names, "a=/WINVXD:30 /IRQ;b=/WINVXD:31 /IRQ;"),
          "each configuration that loads the driver, with its name and its line's switches", what);
    t_free(t);
    t = text_of(noxms);
    sel_seen = 0;
    sel_names[0] = 0;
    check(cfg_each(t, sel_each, NULL) == 1 && !strcmp(sel_names, "=/WINVXD:31;"),
          "the one configuration of a CONFIG.SYS without a menu", what);
    t_free(t);

    /* /O writes one list to every configuration: a selector after it is a bad argument */
    argv[0] = program;
    argv[1] = o;
    argv[2] = r3;
    argv[3] = vxd;
    argv[4] = NULL;
    setup_installs = setup_recover_calls = 0;
    quiet(1);
    r = test_setup_main(4, argv);
    fflush(stdout);
    i = strstr(rfile("QUIET.TMP"), "/WINVXD: is not taken after /O") != NULL;
    quiet(0);
    check(r == 1 && i && !setup_installs && !setup_recover_calls,
          "/WINVXD: after /O is refused with exit code 1 before any change", what);
    argv[3] = glued;
    setup_installs = setup_recover_calls = 0;
    quiet(1);
    r = test_setup_main(4, argv);
    quiet(0);
    check(r == 1 && !setup_installs && !setup_recover_calls,
          "/WINVXD: run together with another switch after /O is refused", what);
    argv[2] = NULL;
    argv[1] = r3;
}

#define RUNDIR_MAX 99u

int main(int argc, char **argv)
{
    const char *only = NULL;
    int selected[SECTION_COUNT] = {0};
    int arg = 2, map_failed = 0;
    unsigned i;

    if (argc < 2)
        goto bad_usage;
    fix = argv[1];
    if (arg < argc && strncmp(argv[arg], "--", 2))
        outdir = argv[arg++];
    for (; arg < argc; arg += 2) {
        if (arg + 1 >= argc || !strncmp(argv[arg + 1], "--", 2))
            goto bad_usage;
        if (!strcmp(argv[arg], "--map") && !map_path)
            map_path = argv[arg + 1];
        else if (!strcmp(argv[arg], "--only") && !only)
            only = argv[arg + 1];
        else
            goto bad_usage;
    }
    if (only && !select_sections(only, selected))
        goto bad_usage;
    /* Setup's path buffers hold PMAX (128) characters: under a longer folder checks fail that say
       nothing of the path. on Windows a whole run passed every check at 99 characters, not at 100 */
#ifdef __NT__
    if (!only && (!_fullpath(run_root, outdir ? outdir : ".", sizeof(run_root)) || strlen(run_root) > RUNDIR_MAX)) {
        printf("insttest: the run folder's path is too long: at most %u characters: %s\n",
               RUNDIR_MAX, outdir ? outdir : ".");
        return 2;
    }
#endif
    strcpy(wd, outdir ? outdir : ".");
    for (i = 0; i < SECTION_COUNT; i++) {
        if (!only || selected[i]) {
            section = sections[i].name;
            /* each section starts with no run state: the host model of each edit alone */
            st_cur = NULL;
            st_curpath[0] = 0;
            sections[i].run();
        }
    }
    if (map_path)
        map_failed = write_map(!only && fails == 0);
    free(map_buffer);
    printf("insttest: %d checks, %d failures\n", checks, fails);
    return fails || map_failed ? 1 : 0;

bad_usage:
    printf("usage: insttest FIXTURES [OUTDIR] [--map FILE] [--only NAME[,NAME...]]\n");
    return 2;
}
