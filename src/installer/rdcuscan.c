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
#include <conio.h>
#if defined(__I86__) && !defined(RDCU_WINSETUP)
#include <i86.h>
#endif
#include "rdcuscan.h"
#ifdef RDCU_WINSETUP
#include <windows.h>
#include "rdcuwrun.h"
#endif


#ifdef __I86__
#ifdef RDCU_WINSETUP
/* In Windows no port is touched: the CMOS index port also holds the NMI mask, and the
   interrupt flag is Windows' own */
static unsigned ext_kb(void)
{
    return w_ext_kb();
}
#else
/* memory above 1 MB in KB as the POST left it in the CMOS (30h and 31h), which no memory
   manager hides as it hides INT 15h AH=88h; at most 64 MB */
static unsigned ext_kb(void)
{
    unsigned lo, hi;

    /* no interrupt between an index and its byte */
    _disable();
    outp(0x70, 0x30);
    lo = inp(0x71);
    outp(0x70, 0x31);
    hi = inp(0x71);
    _enable();
    return lo | hi << 8;
}
#endif

/* INT 1Ah AX=B101h: 1 where there is a PCI BIOS, and so a 386 */
static int pci_bios(void)
{
    union REGS r;

    memset(&r, 0, sizeof(r));
    r.x.ax = 0xB101;
    int86(0x1A, &r, &r);
    return !r.h.ah && r.x.dx == 0x4350;         /* "PC" of EDX */
}

/* AX=B102h: 1 where a device of this identity is there */
static int pci_device(unsigned vendor, unsigned device)
{
    union REGS r;

    memset(&r, 0, sizeof(r));
    r.x.ax = 0xB102;
    r.x.cx = device;
    r.x.dx = vendor;
    int86(0x1A, &r, &r);
    return !r.x.cflag && !r.h.ah;
}

/* AX=B103h, class 0C0340h: a USB4 host interface. ECX takes all 32 bits */
static unsigned pci_usb4(void);
#pragma aux pci_usb4 = \
    ".386" \
    "push si" \
    "xor si,si" \
    "mov ecx,0C0340h" \
    "mov ax,0B103h" \
    "int 1Ah" \
    "mov al,0" \
    "jc done" \
    "test ah,ah" \
    "jnz done" \
    "mov al,1" \
    "done: mov ah,0" \
    "pop si" \
    value [ax] modify [ax bx cx dx];

/* a Thunderbolt 3 or USB4 host interface: the identities of rdc-usb-core's src/usb4/tbt_hw.c
   beside the class */
static int tb_there(void)
{
    static const unsigned intel[] = {
        0x156A, 0x156C, 0x1575, 0x1577, 0x15BF, 0x15D2, 0x15D9, 0x15E8, 0x15EB, 0x1134,
        0x1137, 0x8A0D, 0x8A17, 0x9A1B, 0x9A1D, 0x9A1F, 0x9A21
    };
    int i;

    if (!pci_bios())
        return 0;
    if (pci_usb4())
        return 1;
    for (i = 0; i < sizeof(intel) / sizeof(intel[0]); i++)
        if (pci_device(0x8086, intel[i]))
            return 1;
    return 0;
}

unsigned scan_new_parts(void)
{
    return parts_new_install(ext_kb(), tb_there());
}

unsigned scan_ext_kb(void)
{
    return ext_kb();
}
#else
/* the build host's test sets what the computer has */
unsigned scan_model_ext_kb;
int scan_model_tb;

unsigned scan_new_parts(void)
{
    return parts_new_install(scan_model_ext_kb, scan_model_tb);
}

unsigned scan_ext_kb(void)
{
    return scan_model_ext_kb;
}
#endif

/* The ACPI tables are read, never written, and only memory: INT 15h AH=87h in DOS, DPMI's
   mapping in Windows. A read is of at most 512 bytes, an even number */
#ifdef __I86__
static int bios_read(unsigned long at, void *to, unsigned len)
{
    static unsigned char gdt[48];
    union REGS r;
    struct SREGS s;
    unsigned long there;
    unsigned char __far *far_to = (unsigned char __far *)to;
    int k;

    /* below 1 MB as it stands: the look for the RSDP reads many short pieces */
    if (at + len <= 0x100000UL) {
        _fmemcpy(far_to, MK_FP((unsigned)(at >> 4), (unsigned)at & 15), len);
        return 1;
    }
    memset(gdt, 0, sizeof(gdt));
    there = ((unsigned long)FP_SEG(far_to) << 4) + FP_OFF(far_to);
    for (k = 0; k < 2; k++) {
        unsigned char *d = gdt + 16 + k * 8;
        unsigned long base = k ? there : at;

        d[0] = d[1] = 0xFF;
        d[2] = (unsigned char)base;
        d[3] = (unsigned char)(base >> 8);
        d[4] = (unsigned char)(base >> 16);
        d[5] = 0x93;
        d[7] = (unsigned char)(base >> 24);
    }
    segread(&s);
    far_to = (unsigned char __far *)gdt;
    s.es = FP_SEG(far_to);
    memset(&r, 0, sizeof(r));
    r.x.si = FP_OFF(far_to);
    r.x.cx = len / 2;
    r.h.ah = 0x87;
    int86x(0x15, &r, &r, &s);
    return !r.x.cflag && !r.h.ah;
}
#ifndef RDCU_WINSETUP
#define phys_read bios_read
static unsigned ebda_segment(void)
{
    return *(unsigned short __far *)MK_FP(0x40, 0x0E);
}
#else
/* in Windows' real mode (3.0) the BIOS is asked as in DOS; else DPMI maps */
static int phys_read(unsigned long at, void *to, unsigned len)
{
    return GetWinFlags() & WF_PMODE ? w_phys_read(at, to, len) : bios_read(at, to, len);
}
static unsigned ebda_segment(void)
{
    return GetWinFlags() & WF_PMODE ? w_ebda_segment() :
           *(unsigned short __far *)MK_FP(0x40, 0x0E);
}
#endif
#else
/* the build host's test sets what the tables name, and the keyboard's answer */
unsigned scan_model_lap, scan_model_mark;
int scan_model_nokbc, scan_model_letter, scan_model_asked, scan_model_typed;
#endif

#ifdef __I86__
#include "rdculapf.h"

unsigned scan_lap(void)
{
    return lapf_tables(phys_read, ebda_segment());
}

unsigned scan_bios_mark(void)
{
    return lapf_mark(phys_read);
}

int scan_kbc(void)
{
    return inp(0x64) != 0xFF;
}
#else
unsigned scan_lap(void)
{
    return scan_model_lap;
}

unsigned scan_bios_mark(void)
{
    return scan_model_mark;
}

int scan_kbc(void)
{
    return !scan_model_nokbc;
}

int scan_typed(void)
{
    return scan_model_typed;
}

int scan_letter(void (*left)(int seconds))
{
    left(15);
    scan_model_asked++;
    return scan_model_letter;
}
#endif

#if defined(__I86__) && !defined(RDCU_WINSETUP)
#include "rdculapf.h"
/* INT 15h AH=C2h: 1 where the BIOS did it */
static int pointing(unsigned ax, unsigned bx, union REGS *out)
{
    union REGS r;

    memset(&r, 0, sizeof(r));
    r.x.ax = ax;
    r.x.bx = bx;
    r.x.cflag = 1;
    int86(0x15, &r, out);
    return !out->x.cflag && !out->h.ah;
}

/* INT 15h AH=C2h as rdculapf.h asks it */
static int point(unsigned ax, unsigned bx, unsigned char *out)
{
    union REGS r;
    int ok = pointing(ax, bx, &r);

    out[0] = r.h.bl;
    out[1] = r.h.cl;
    out[2] = r.h.dl;
    return ok;
}

int scan_pad_bios(void)
{
    union REGS r;
    void (__interrupt __far *mouse)();

    memset(&r, 0, sizeof(r));
    int86(0x11, &r, &r);
    if (!(r.x.ax & 4))
        return 0;
    /* a mouse driver has the device: nothing is asked */
    mouse = _dos_getvect(0x33);
    if (mouse && *(unsigned char __far *)mouse != 0xCF)
        return 0;
    /* in Windows' DOS box the device is Windows' */
    r.x.ax = 0x1600;
    int86(0x2F, &r, &r);
    if (r.h.al && r.h.al != 0x80)
        return 0;
    return lapf_pad(point);
}

/* the driver by its mark in DOS's device chain, the word after its header's other fields the
   place of its byte that says it types (rdculap.asm) */
int scan_typed(void)
{
    union REGS r;
    struct SREGS s;
    unsigned char __far *h;
    unsigned at, seg;
    int i;

    segread(&s);
    r.h.ah = 0x52;
    int86x(0x21, &r, &r, &s);
    h = (unsigned char __far *)MK_FP(s.es, r.x.bx + 0x22);      /* NUL's header */
    for (i = 0; i < 256; i++) {
        at = *(unsigned short __far *)h;
        seg = *(unsigned short __far *)(h + 2);
        if (at == 0xFFFF)
            break;
        h = (unsigned char __far *)MK_FP(seg, at);
        if (!_fmemcmp(h + 18, "LP01", 4))
            return *(unsigned char __far *)MK_FP(seg, *(unsigned short __far *)(h + 30)) != 0;
    }
    return 0;
}

/* INT 16h alone: what a driver or the BIOS has typed by then. The K key stands at one place
   on QWERTY, QWERTZ and AZERTY, scan code 25h; any other key is taken and ignored */
static int key16(unsigned char ah, unsigned *ax)
{
    union REGPACK r;

    memset(&r, 0, sizeof(r));
    r.h.ah = ah;
    intr(0x16, &r);
    *ax = r.w.ax;
    return !ah || !(r.w.flags & INTR_ZF);
}

static unsigned tick16(void)
{
    return *(volatile unsigned __far *)MK_FP(0x40, 0x6C);
}

int scan_letter(void (*left)(int seconds))
{
    return lapf_letter(key16, tick16, left);
}
#elif defined(__I86__)
int scan_typed(void)
{
    return 0;
}

int scan_letter(void (*left)(int seconds))
{
    (void)left;
    return 0;
}

int scan_pad_bios(void)
{
    return 0;
}
#else
int scan_model_pad;

int scan_pad_bios(void)
{
    return scan_model_pad;
}
#endif

/* 1 where DOS says that drive (1 = A:) is another computer's or a CD-ROM's */
static int drive_remote(int drv)
{
    union REGS r;

    memset(&r, 0, sizeof(r));
    r.x.ax = 0x4409;
    r.h.bl = (unsigned char)drv;
    intdos(&r, &r);
    return !r.x.cflag && (r.x.dx & 0x1000);
}

int scan_remote(const char *path)
{
    if (path[0] == '\\' && path[1] == '\\')
        return 1;
    return path[0] && path[1] == ':' && drive_remote((path[0] | 0x20) - 'a' + 1);
}

void scan_running(const char *dir, void (*add)(const char *dir))
{
    if (dir[0] && !scan_remote(dir))
        add(dir);
}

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
        if (drive_remote(drv))              /* remote (network, CD-ROM) drives are skipped */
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
        /* a full name, as full_name's; an entry with none that begins with "." is left, and
           one on a remote drive, which may be gone when DOS needs it */
        if (!scan_full(d1, d2)) {
            if (!scan_remote(d2))
                add(d2);
        } else if (d1[0] != '.' && !scan_remote(d1)) {
            add(d1);
        }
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
