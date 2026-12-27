/*
 * rdcuscan.c - the search for Windows installations (rdcuscan.h). Moved from rdcusetu.c, where
 * it came from WINUSB 1.2's src/tools/winsetup.c (commit 931b07f), so that SETUP.EXE runs the
 * same one in Windows.
 */
#ifndef RDCU_RUN_MODEL              /* the host test's model of Setup's run has its own */
#include <dos.h>
#endif
#include <stdio.h>
#include <string.h>
#include "rdcuedit.h"
#include "rdcuscan.h"

int (*scan_full)(const char *in, char *out);
int scan_rolled;

int file_there(const char *path)
{
    unsigned a;
    return _dos_getfileattr(path, &a) == 0 && !(a & _A_SUBDIR);
}

/* the end of a folder's name: no slash but a root's */
static void strip_slash(char *p)
{
    int n = strlen(p);
    if (n > 3 && p[n - 1] == '\\')
        p[n - 1] = 0;
}

int scan_in_dir(const char *dir, const char *name)
{
    char f[PMAX];
    if (strlen(dir) + strlen(name) + 2 > PMAX)
        return 0;
    path_join(f, dir, name);
    return file_there(f);
}

/* NE header field "expected Windows version" of an executable, 0 if unknown */
static unsigned ne_version(const char *path)
{
    unsigned char h[0x40];
    unsigned ne, v = 0;
    FILE *fp = fopen(path, "rb");
    if (!fp)
        return 0;
    if (fread(h, 1, 0x40, fp) == 0x40 && h[0] == 'M' && h[1] == 'Z') {
        ne = h[0x3C] | (h[0x3D] << 8);
        if (fseek(fp, ne, SEEK_SET) == 0 && fread(h, 1, 0x40, fp) == 0x40 && h[0] == 'N' && h[1] == 'E')
            v = h[0x3E] | (h[0x3F] << 8);
    }
    fclose(fp);
    return v;
}

/* version (major << 8 | minor) of the VS_FIXEDFILEINFO in the version resource of a
   file, 0 if there is none: USER.EXE of Windows 98 and ME still says 4.0 in its NE header */
static unsigned fv_build;           /* build number of the last file_version */
static unsigned file_version(const char *path)
{
    static unsigned char b[4096 + 16];
    unsigned keep = 0, n, i, v = 0;
    FILE *fp = fopen(path, "rb");
    if (!fp)
        return 0;
    for (;;) {
        n = fread(b + keep, 1, 4096, fp);
        if (!n)
            break;
        n += keep;
        for (i = 0; i + 16 <= n; i++) {
            if (b[i] == 0xBD && b[i + 1] == 0x04 && b[i + 2] == 0xEF && b[i + 3] == 0xFE) {
                /* dwSignature, dwStrucVersion, dwFileVersionMS: major in the high word */
                unsigned major = b[i + 10] | (b[i + 11] << 8), minor = b[i + 8] | (b[i + 9] << 8);
                if (major && major < 16 && minor < 256) {
                    v = (major << 8) | minor;
                    fv_build = b[i + 12] | (b[i + 13] << 8);
                }
                break;
            }
        }
        if (v || n < 16)
            break;
        keep = 15;
        memmove(b, b + n - keep, keep);
    }
    fclose(fp);
    return v;
}

static int win_ini_present(const char *dir, const char *name)
{
    char path[PMAX], roll[PMAX + 4];

    if (!path_join(path, dir, name))
        return 0;
    if (file_there(path))
        return 1;
    if (!scan_rolled)
        return 0;
    f_stage(roll, path, "RD$");
    if (file_there(roll))
        return 1;
    f_aside(roll, path, "RD$");
    return file_there(roll);
}

/* the Windows installed in 'dir': its files read here, the kind decided by rdcuwins.c;
   0 where there is none */
int scan_probe(const char *dir, struct winst *w)
{
    struct winfiles f;
    char path[PMAX];
    unsigned v;

    memset(&f, 0, sizeof(f));
    f.win_ini = win_ini_present(dir, "WIN.INI");
    f.system_ini = win_ini_present(dir, "SYSTEM.INI");
    if (!f.win_ini)
        return 0;
    f.win_com = scan_in_dir(dir, "WIN.COM");
    if (f.system_ini && f.win_com) {
        if (strlen(dir) + 20 > PMAX)
            return 0;
        path_join(path, dir, "SYSTEM\\USER.EXE");
        fv_build = 0;
        v = file_version(path);
        if (v < 0x0300)
            v = ne_version(path);
        f.user_version = v;
        f.user_build = fv_build;
        /* each asked whether or not the version has the kind look at it: which ones it
           does is rdcuwins.c's decision, not this file's */
        f.mmsystem = scan_in_dir(dir, "SYSTEM\\MMSYSTEM.DLL");
        f.ifsmgr = scan_in_dir(dir, "SYSTEM\\IFSMGR.386");
    } else {
        f.win200_bin = scan_in_dir(dir, "WIN200.BIN");
        if (f.win200_bin)
            f.win386_exe = scan_in_dir(dir, "WIN386.EXE");
        else
            f.win100_bin = scan_in_dir(dir, "WIN100.BIN");
    }
    if (!win_kind(&f, w))
        return 0;
    if (scan_full(dir, w->dir))
        strcpy(w->dir, dir);
    return w->ver;
}

/* directories up to two levels below the root of each local hard disk, and the PATH */
void scan_dirs(const char *path, void (*add)(const char *dir))
{
    struct find_t f1, f2;
    char d1[PMAX], d2[PMAX], pat[PMAX];
    const char *env = path, *s;
    int drv, n;
    union REGS r;

    for (drv = 3; drv <= 26; drv++) {
        r.x.ax = 0x4408;                    /* removable? (also tells if the drive exists) */
        r.h.bl = (unsigned char)drv;
        intdos(&r, &r);
        if (r.x.cflag || r.x.ax != 1)
            continue;
        r.x.ax = 0x4409;                    /* remote (network, CD-ROM) drives are skipped */
        r.h.bl = (unsigned char)drv;
        intdos(&r, &r);
        if (!r.x.cflag && (r.x.dx & 0x1000))
            continue;
        sprintf(d1, "%c:\\", 'A' + drv - 1);
        add(d1);
        sprintf(pat, "%c:\\*.*", 'A' + drv - 1);
        if (_dos_findfirst(pat, _A_SUBDIR | _A_HIDDEN | _A_SYSTEM, &f1))
            continue;
        do {
            if (!(f1.attrib & _A_SUBDIR) || f1.name[0] == '.')
                continue;
            sprintf(d1, "%c:\\%s", 'A' + drv - 1, f1.name);
            add(d1);
            sprintf(pat, "%s\\*.*", d1);
            if (_dos_findfirst(pat, _A_SUBDIR | _A_HIDDEN | _A_SYSTEM, &f2))
                continue;
            do {
                if (!(f2.attrib & _A_SUBDIR) || f2.name[0] == '.')
                    continue;
                sprintf(d2, "%s\\%s", d1, f2.name);
                add(d2);
            } while (!_dos_findnext(&f2));
        } while (!_dos_findnext(&f1));
    }
    while (env && *env) {
        s = env;
        while (*env && *env != ';')
            env++;
        n = env - s;
        if (*env)
            env++;
        if (n <= 0 || n >= PMAX - 16)
            continue;
        memcpy(d1, s, n);
        d1[n] = 0;
        rtrim(d1);
        strip_slash(d1);
        /* a full name, as full_name's; an entry with none that begins with "." is left */
        if (!scan_full(d1, d2))
            add(d2);
        else if (d1[0] != '.')
            add(d1);
    }
}

int scan_installed(char boot, int freedos, char *dir, char *have, STATE *st)
{
    static const char *const files[2] = { "CONFIG.SYS", "FDCONFIG.SYS" };
    char p[PMAX], drv[PMAX], whole[PMAX];
    TEXT *t;
    int k, i, r, line_there = 0;

    sprintf(dir, "%c:\\RDCUSB", boot);
    for (k = 0; k < 2 && !line_there; k++) {
        sprintf(p, "%c:\\%s", boot, files[freedos ? !k : k]);
        t = t_new();
        if (!t_load(t, p))
            for (i = 0; i < t->n && !line_there; i++)
                if (dev_line(t->l[i], SYSFILE, drv, NULL)) {
                    boot_path(whole, drv, boot);
                    if (*whole)
                        dir_of(dir, whole);
                    line_there = 1;
                }
        t_free(t);
    }
    r = path_join(p, dir, STFILE) ? st_read(p, st) : -1;
    if (r == 0) {
        st_vtext(have, st->ver);
        return 0;
    }
    st->nwin = 0;
    strcpy(have, path_join(p, dir, SYSFILE) && file_there(p) ? "unknown" : "none");
    return r == 1 ? 1 : -1;
}
