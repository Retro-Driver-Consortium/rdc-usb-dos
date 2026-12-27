/* winstest.c - the host test of src/installer/rdcuwins.c, the Windows installations the
   installer finds: the kind of one from the files of a directory (tests/installer/
   fixtures/wins, one folder each) and the version of its SYSTEM\USER.EXE, the kind's name,
   the list of the ones found with the same directory kept once in any case, and the
   user's answer to which of them to set up. The version is given here as the installer
   reads it from SYSTEM\USER.EXE; the test does not read that file's version, the DOS side
   (rdcusetu.c) does. Written new in rdc-usb-dos; test code, not a driver of this project.
   Usage: winstest FIXTURES. Exit 0 when every check passes, 1 otherwise. */
#include <stdio.h>
#include <string.h>
#include "rdcuwins.h"

static int checks, fails;

static void ck(int ok, const char *what)
{
    checks++;
    if (!ok) {
        fails++;
        printf("FAIL %s\n", what);
    }
}

/* ---------------------------------------------------------------- the fixture folders */

/* the folder the decision is being given: FIXTURES/wins/<dir>, and the files the DOS side
   asks of it, as rdcusetu.c's win_probe asks them. A file with the extension of a program is
   kept with .TXT added, which .gitignore lets the tree keep (see the fixtures' WIN.INI) */
struct fix {
    const char *root;
    const char *dir;
};

static int fix_has(void *ctx, const char *name)
{
    struct fix *x = ctx;
    static char p[512];
    char *q;
    FILE *f;
    size_t n = strlen(x->root), m = strlen(x->dir), k = strlen(name);

    if (n + m + k + 8 > sizeof(p))
        return 0;
    sprintf(p, "%s/wins/%s/", x->root, x->dir);
    q = p + strlen(p);
    strcpy(q, name);
    for (; *q; q++)
        if (*q == '\\')
            *q = '/';
    f = fopen(p, "rb");
    if (!f)
        return 0;
    fclose(f);
    return 1;
}

static void files_of(struct winfiles *f, struct fix *x, unsigned ver, unsigned build)
{
    memset(f, 0, sizeof(*f));
    f->win_ini = fix_has(x, "WIN.INI");
    f->system_ini = fix_has(x, "SYSTEM.INI");
    f->win_com = fix_has(x, "WIN.COM.TXT");
    f->mmsystem = fix_has(x, "SYSTEM\\MMSYSTEM.DLL.TXT");
    f->ifsmgr = fix_has(x, "SYSTEM\\IFSMGR.386.TXT");
    f->win100_bin = fix_has(x, "WIN100.BIN.TXT");
    f->win200_bin = fix_has(x, "WIN200.BIN.TXT");
    f->win386_exe = fix_has(x, "WIN386.EXE.TXT");
    f->user_version = ver;
    f->user_build = build;
}

/* ---------------------------------------------------------------- the kind */

struct kcase {
    const char *dir;
    unsigned ver, build;
    int kind;
    const char *name;
    const char *what;
};

static const struct kcase kinds[] = {
    { "win10", 0, 0, WV_1X, "Windows 1.0x", "WIN100.BIN alone" },
    { "win2x", 0, 0, WV_2X, "Windows 2.x", "WIN200.BIN beside WIN100.BIN" },
    { "win386", 0, 0, WV_386, "Windows/386 2.x", "WIN200.BIN and WIN386.EXE" },
    { "win30", 0x0300, 0, WV_30, "Windows 3.0", "USER.EXE 3.0" },
    { "win30mme", 0x0300, 0, WV_30, "Windows 3.0 with Multimedia Extensions", "3.0 with MMSYSTEM.DLL" },
    { "win31", 0x030A, 0, WV_31, "Windows 3.1", "USER.EXE 3.10" },
    { "win31", 0x031F, 0, WV_31, "Windows 3.1", "USER.EXE 3.10 to 3.ff" },
    { "win31", 0x03FF, 0, WV_31, "Windows 3.1", "USER.EXE 3.ff" },
    { "wfw311", 0x030A, 0, WV_31, "Windows for Workgroups 3.11", "3.10 with IFSMGR.386" },
    { "win30mme", 0x030A, 0, WV_31, "Windows 3.1", "MMSYSTEM.DLL is no mark of 3.1" },
    { "wfw311", 0x0300, 0, WV_30, "Windows 3.0", "IFSMGR.386 is no mark of 3.0" },
    { "win9x", 0x0400, 0, WV_95, "Windows 95", "USER.EXE 4.00" },
    { "win9x", 0x0409, 0, WV_95, "Windows 95", "USER.EXE 4.09" },
    { "win9x", 0x040A, 1998, WV_98, "Windows 98", "USER.EXE 4.10, build 1998" },
    { "win9x", 0x040A, 2221, WV_98, "Windows 98", "USER.EXE 4.10, build 2221" },
    { "win9x", 0x040A, 2222, WV_98, "Windows 98 Second Edition", "USER.EXE 4.10, build 2222" },
    { "win9x", 0x0459, 2222, WV_98, "Windows 98 Second Edition", "USER.EXE 4.59" },
    { "win9x", 0x045A, 0, WV_ME, "Windows ME", "USER.EXE 4.5a" },
    { "win9x", 0x04FF, 0, WV_ME, "Windows ME", "USER.EXE 4.ff" },
    { "win9x", 0x0500, 0, 0, NULL, "USER.EXE 5.00 is no Windows this installer knows" },
    { "win9x", 0x0200, 0, 0, NULL, "USER.EXE 2.0 under SYSTEM.INI and WIN.COM" },
    { "win31", 0x0301, 0, 0, NULL, "USER.EXE 3.01 is between 3.0 and 3.1" },
    { "win31", 0x0309, 0, 0, NULL, "USER.EXE 3.09 is between 3.0 and 3.1" },
    { "win31", 0, 0, 0, NULL, "no USER.EXE version" },
    { "sys2x", 0x0300, 0, WV_30, "Windows 3.0", "SYSTEM.INI and WIN.COM win over WIN200.BIN" },
    { "sys2x", 0, 0, 0, NULL, "SYSTEM.INI and WIN.COM with no version: WIN200.BIN is not read" },
    { "win2x", 0x0300, 0, WV_2X, "Windows 2.x", "no SYSTEM.INI: WIN200.BIN decides" },
    { "none", 0x0300, 0, 0, NULL, "no WIN.INI" },
    { "winini", 0x0300, 0, 0, NULL, "WIN.INI alone" },
    { "sysonly", 0x0300, 0, 0, NULL, "SYSTEM.INI and WIN.COM with no WIN.INI" },
};

static void kind_cases(const char *root)
{
    struct fix x;
    struct winfiles f;
    struct winst w;
    unsigned i;
    char what[160];

    x.root = root;
    for (i = 0; i < sizeof(kinds) / sizeof(kinds[0]); i++) {
        x.dir = kinds[i].dir;
        files_of(&f, &x, kinds[i].ver, kinds[i].build);
        memset(&w, 0xAA, sizeof(w));
        sprintf(what, "%s (%s)", kinds[i].what, kinds[i].dir);
        ck(win_kind(&f, &w) == (kinds[i].kind != 0) && w.ver == (unsigned)kinds[i].kind,
           what);
        if (kinds[i].kind != 0)
            ck(!strcmp(win_name(&w), kinds[i].name), what);
    }
    /* a kind that is not 3.1 or 98 writes neither of their flags */
    x.dir = "win9x";
    files_of(&f, &x, 0x0400, 2222);
    memset(&w, 0xAA, sizeof(w));
    ck(win_kind(&f, &w) && !w.mme && !w.wfw && !w.se, "Windows 95 has no 3.0, 3.11 or 98 SE flag");
}

/* ---------------------------------------------------------------- the name */

struct ncase {
    unsigned ver;
    int mme, wfw, se;
    const char *name;
};

static const struct ncase names[] = {
    { WV_1X, 0, 0, 0, "Windows 1.0x" },
    { WV_2X, 0, 0, 0, "Windows 2.x" },
    { WV_386, 0, 0, 0, "Windows/386 2.x" },
    { WV_30, 0, 0, 0, "Windows 3.0" },
    { WV_30, 1, 0, 0, "Windows 3.0 with Multimedia Extensions" },
    { WV_31, 0, 0, 0, "Windows 3.1" },
    { WV_31, 0, 1, 0, "Windows for Workgroups 3.11" },
    { WV_95, 0, 0, 0, "Windows 95" },
    { WV_98, 0, 0, 0, "Windows 98" },
    { WV_98, 0, 0, 1, "Windows 98 Second Edition" },
    { WV_ME, 0, 0, 0, "Windows ME" },
    { 0, 0, 0, 0, "Windows" },
    { 0x0999, 1, 1, 1, "Windows" },
};

static void name_cases(void)
{
    struct winst w;
    unsigned i;

    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        memset(&w, 0, sizeof(w));
        w.ver = names[i].ver;
        w.mme = (char)names[i].mme;
        w.wfw = (char)names[i].wfw;
        w.se = (char)names[i].se;
        ck(!strcmp(win_name(&w), names[i].name), names[i].name);
    }
}

/* ---------------------------------------------------------------- the list */

static void list_at(struct winst *l, int i, const char *dir)
{
    memset(&l[i], 0, sizeof(l[i]));
    strcpy(l[i].dir, dir);
    l[i].ver = WV_31;
}

static void put_cases(void)
{
    struct winst l[MAXWIN], w, one;
    char dir[16], what[80];
    int n = 0, i;

    memset(&w, 0, sizeof(w));
    strcpy(w.dir, "C:\\WINDOWS");
    w.ver = WV_31;
    ck(win_put(l, &n, &w) == 1 && n == 1, "the first one added");
    strcpy(w.dir, "c:\\windows");
    ck(win_put(l, &n, &w) == 0 && n == 1 && !strcmp(l[0].dir, "C:\\WINDOWS"),
       "the same directory in other case kept once, the first spelling kept");
    strcpy(w.dir, "C:\\WINDOWS2");
    ck(win_put(l, &n, &w) == 1 && n == 2, "a longer name is another directory");
    strcpy(w.dir, "C:\\WINDOWS\\");
    ck(win_put(l, &n, &w) == 1 && n == 3, "a trailing backslash is another name");
    n = 0;
    for (i = 0; i < MAXWIN; i++) {
        sprintf(dir, "D%d", i);
        list_at(&one, 0, dir);
        ck(win_put(l, &n, &one) == 1, dir);
    }
    ck(n == MAXWIN, "a full list of MAXWIN");
    strcpy(w.dir, "D16");
    ck(win_put(l, &n, &w) == WIN_FULL && n == MAXWIN, "one more than MAXWIN refused as the list full");
    strcpy(w.dir, "d15");
    ck(win_put(l, &n, &w) == 0 && n == MAXWIN,
       "a directory listed, found again with the list full, counts once: not the list full");
    sprintf(what, "%d entries in a full list", MAXWIN);
    ck(!strcmp(l[0].dir, "D0") && !strcmp(l[MAXWIN - 1].dir, "D15"), what);
}

/* ---------------------------------------------------------------- the answer */

struct pcase {
    const char *line;
    int n;
    int ret;
    const char *take;           /* the first n entries: '0' or '1' */
};

static const struct pcase picks[] = {
    { "1", 3, 1, "100" },
    { "1,3", 3, 1, "101" },
    { "1 3", 3, 1, "101" },
    { "1;3", 3, 1, "101" },
    { " 1 , 2 ", 3, 1, "110" },
    { "2,1", 3, 1, "110" },
    { "\tA\t", 3, 1, "111" },
    { "a", 3, 1, "111" },
    { "0", 3, 1, "000" },
    { "1,0", 3, 1, "100" },
    { "0,2", 3, 1, "010" },
    { "01", 3, 1, "100" },
    { "1,", 3, 1, "100" },
    { "1\r\n", 3, 1, "100" },
    { "", 3, 0, "000" },
    { " ", 3, 0, "000" },
    { ",;,", 3, 0, "000" },
    { "4", 3, 0, "000" },
    { "12", 3, 0, "000" },
    { "32768", 3, 0, "000" },
    { "65536", 3, 0, "000" },
    { "65537", 3, 0, "000" },
    { "4294967297", 3, 0, "000" },
    { "1,999999999999999999999999", 3, 0, "000" },
    { "1x", 3, 0, "000" },
    { "x", 3, 0, "000" },
    { "-1", 3, 0, "000" },
    { "1.2", 3, 0, "000" },
    { "2", 1, 0, "0" },
    { "1", 1, 1, "1" },
    { "16", MAXWIN, 1, "0000000000000001" },
    { "17", MAXWIN, 0, "0000000000000000" },
    { "1", -1, 0, "" },
    { "1", MAXWIN + 1, 0, "" },
    { "0", 0, 1, "" },
    { "1", 0, 0, "" },
};

static void pick_cases(void)
{
    unsigned char take[MAXWIN];
    char got[MAXWIN + 1], what[128];
    unsigned i;
    int k, ok;

    for (i = 0; i < sizeof(picks) / sizeof(picks[0]); i++) {
        for (k = 0; k < MAXWIN; k++)
            take[k] = 0xAA;
        if (win_pick(picks[i].line, picks[i].n, take) != picks[i].ret) {
            sprintf(what, "answer %u (list count %d): %s", i, picks[i].n, picks[i].line);
            ck(0, what);
            continue;
        }
        if (!picks[i].ret)
            continue;                   /* a refused answer's entries are not read */
        for (k = 0; k < picks[i].n; k++)
            got[k] = take[k] ? '1' : '0';
        got[picks[i].n] = 0;
        ok = !strcmp(got, picks[i].take);
        ck(ok, picks[i].line);
    }
}

static void take_cases(void)
{
    struct winst l[MAXWIN];
    unsigned char take[MAXWIN];
    int n = 3;

    list_at(l, 0, "A");
    list_at(l, 1, "B");
    list_at(l, 2, "C");
    memset(take, 0, sizeof(take));
    take[0] = take[2] = 1;
    ck(win_take(l, &n, take) == 2 && n == 2 && !strcmp(l[0].dir, "A") && !strcmp(l[1].dir, "C"),
       "the first and the third kept, in order");
    n = 3;
    list_at(l, 0, "A");
    list_at(l, 1, "B");
    list_at(l, 2, "C");
    memset(take, 0, sizeof(take));
    ck(win_take(l, &n, take) == 0 && n == 0, "none kept");
    n = 3;
    memset(take, 1, sizeof(take));
    ck(win_take(l, &n, take) == 3 && n == 3 && !strcmp(l[0].dir, "A") && !strcmp(l[2].dir, "C"),
       "all kept as they were");
    n = 0;
    ck(win_take(l, &n, take) == 0 && n == 0, "an empty list");
}

/* the list and the answer together: the third and the first picked, the names of what is
   left read in the list's order */
static void choose_cases(void)
{
    struct winst l[3];
    unsigned char take[MAXWIN];
    int n = 3;

    list_at(l, 0, "C:\\WIN30");
    l[0].ver = WV_30;
    l[0].mme = 1;
    list_at(l, 1, "C:\\WIN31");
    l[1].ver = WV_31;
    list_at(l, 2, "C:\\WIN95");
    l[2].ver = WV_95;
    ck(win_pick("3,1", 3, take) && win_take(l, &n, take) == 2 && n == 2,
       "the third and the first of three chosen");
    ck(!strcmp(l[0].dir, "C:\\WIN30") && !strcmp(win_name(&l[0]), "Windows 3.0 with Multimedia Extensions") &&
       !strcmp(l[1].dir, "C:\\WIN95") && !strcmp(win_name(&l[1]), "Windows 95"),
       "the chosen ones kept in the list's order, each named");
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        printf("usage: winstest FIXTURES\n");
        return 2;
    }
    kind_cases(argv[1]);
    name_cases();
    put_cases();
    pick_cases();
    take_cases();
    choose_cases();
    printf("winstest: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
