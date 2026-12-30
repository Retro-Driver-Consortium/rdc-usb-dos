/*
 * guardtest.c - the host test of what keeps a user's own data in the Windows run of Setup: the
 * try of Windows' INI writing (src/installer/rdcuprobe.h), the check that a settings file is
 * still the one that was read (rdcuedit.c, f_changed), and the reading of a Program Manager
 * group item by item (src/installer/rdcugrpf.h). Written new in rdc-usb-dos; test code. Run in
 * an empty folder.
 */
#include <stdio.h>
#include <string.h>
#include "rdcuedit.h"
#define GRPF_WITH_REPLY
#define GRPF_WITH_HAS
#include "rdcugrpf.h"
#include "rdcuprobe.h"

/* rdcuscan.c with this test's DOS: the drive N: is another computer's */
union scan_regs {
    struct { unsigned ax, bx, cx, dx, si, di, cflag; } x;
    struct { unsigned char al, ah, a2, a3, bl, bh, b2, b3; } h;
};
struct scan_find { char attrib, name[14]; };
static int scan_intdos(union scan_regs *in, union scan_regs *out)
{
    unsigned drive = in->h.bl;

    memset(out, 0, sizeof(*out));
    out->x.dx = drive == 'N' - 'A' + 1 ? 0x1000 : 0;
    return 0;
}
#define RDCU_RUN_MODEL
#undef _A_SUBDIR
#undef _A_HIDDEN
#undef _A_SYSTEM
#define _A_SUBDIR 0x10
#define _A_HIDDEN 0x02
#define _A_SYSTEM 0x04
#define REGS scan_regs
#define find_t scan_find
#define intdos scan_intdos
static unsigned scan_findfirst(const char *p, unsigned a, struct scan_find *f)
{
    (void)p; (void)a; (void)f;
    return 1;
}
static unsigned scan_findnext(struct scan_find *f) { (void)f; return 1; }
static unsigned scan_getfileattr(const char *p, unsigned *a)
{
    (void)p;
    *a = 0;
    return 2;
}
#define _dos_findfirst scan_findfirst
#define _dos_findnext scan_findnext
#define _dos_getfileattr scan_getfileattr
#include "rdcuscan.c"

#include "rdcuwins.h"
#include "rdcuscan.h"

void warn(const char *msg, const char *arg)
{
    printf(msg, arg);
    printf("\n");
}

static int checks, failures;

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL: %s\n", what);
    }
}

static void put(const char *p, const char *s)
{
    FILE *f = fopen(p, "wb");
    if (f) {
        fwrite(s, 1, strlen(s), f);
        fclose(f);
    }
}

/* ---- what Windows holds, as GetPrivateProfileString answers, and the file on the disk */

struct held {
    const char *sec, *key, *val;
};

struct win {
    const struct held *held;
    int flushed, gone;
};

static const char *const ini_text =
    "; a comment\r\n[boot]\r\nshell=progman.exe\r\nmouse.drv = \"mouse.drv\"\r\n\r\n"
    "[386Enh]\r\ndevice=*vmcpd\r\ndevice=*vkd\r\n;x=1\r\n[empty]\r\n";

static const struct held same[] = {
    { "boot", "shell", "progman.exe" }, { "boot", "mouse.drv", "mouse.drv" },
    { "386Enh", "device", "*vmcpd" }, { "386Enh", "device", "*vkd" }, { NULL, NULL, NULL }
};
static const struct held changed[] = {
    { "boot", "shell", "other.exe" }, { "boot", "mouse.drv", "mouse.drv" },
    { "386Enh", "device", "*vmcpd" }, { NULL, NULL, NULL }
};
static const struct held added[] = {
    { "boot", "shell", "progman.exe" }, { "boot", "mouse.drv", "mouse.drv" },
    { "boot", "sound.drv", "x.drv" }, { "386Enh", "device", "*vmcpd" }, { NULL, NULL, NULL }
};
static const struct held removed[] = {
    { "boot", "shell", "progman.exe" }, { "386Enh", "device", "*vmcpd" }, { NULL, NULL, NULL }
};

static int w_get(void *ctx, const char *sec, const char *key, const char *def, char *out, int max)
{
    struct win *w = ctx;
    const struct held *h;
    int n = 0;

    (void)max;
    for (h = w->held; h->sec; h++) {
        if (stricmp(h->sec, sec))
            continue;
        if (key && !stricmp(h->key, key)) {
            strcpy(out, h->val);
            return (int)strlen(out);
        }
        if (!key) {
            strcpy(out + n, h->key);
            n += (int)strlen(h->key) + 1;
        }
    }
    if (!key) {
        out[n] = 0;
        return n;
    }
    strcpy(out, def);
    return (int)strlen(out);
}

static void w_flush(void *ctx)
{
    struct win *w = ctx;

    w->flushed++;
    if (w->gone)
        remove("WIN.INI");
}

static int probe(const struct held *held, int gone)
{
    struct win w;
    struct probe_ini p;

    put("WIN.INI", ini_text);
    w.held = held;
    w.flushed = 0;
    w.gone = gone;
    p.path = "WIN.INI";
    p.flush = w_flush;
    p.get = w_get;
    p.ctx = &w;
    return ini_probe(&p);
}

static int probe_value(const char *line, const char *held)
{
    static struct held h[2];
    char text[128];
    struct win w;
    struct probe_ini p;

    sprintf(text, "[boot]\r\n%s", line);
    put("WIN.INI", text);
    h[0].sec = "boot";
    h[0].key = "o";
    h[0].val = held;
    h[1].sec = NULL;
    w.held = h;
    w.flushed = w.gone = 0;
    p.path = "WIN.INI";
    p.flush = w_flush;
    p.get = w_get;
    p.ctx = &w;
    return ini_probe(&p);
}

static void probe_cases(void)
{
    char after[512];
    size_t n;
    FILE *f;

    check(probe(same, 0) == 0, "the file says what Windows says");
    f = fopen("WIN.INI", "rb");
    n = f ? fread(after, 1, sizeof(after) - 1, f) : 0;
    after[n] = 0;
    if (f)
        fclose(f);
    check(!strcmp(after, ini_text), "nothing is written into the file");
    check(probe(changed, 0) == -1, "a value that did not reach the disk");
    check(probe(added, 0) == -1, "a key that did not reach the disk");
    check(probe(removed, 0) == -1, "a key deleted that is still on the disk");
    check(probe(same, 1) == -1, "a file that cannot be opened is an error");
    check(probe_value("o=\"'literal'\"\r\n", "'literal'") == 0, "one pair of quotes is Windows' to take off");
}

/* ---- the memory size, where nothing answers */

static void memory_cases(void)
{
    check(parts_ext_kb(0, 0, 0, 0) == 0 && parts_small_pc(parts_ext_kb(0, 0, 0, 0)),
          "unknown is a small PC");
    check(parts_ext_kb(0, 0, 0xFFFFFFFFUL, 0) == 0, "DPMI that does not say");
    check(parts_ext_kb(15360, 0, 0, 0) == 15360 && parts_ext_kb(0, 3072, 0, 0) == 3072 &&
          parts_ext_kb(0, 0, 4096, 0) == 15360 && parts_ext_kb(0, 0, 0, 7000) == 7000,
          "each way of asking");
}

/* ---- the running Windows on a network drive */

static int added_n;

static void add_one(const char *dir)
{
    (void)dir;
    added_n++;
}

static void remote_cases(void)
{
    scan_running("C:\\WINDOWS", add_one);
    check(added_n == 1, "the running Windows on this PC's disk");
    scan_running("N:\\WINDOWS", add_one);
    scan_running("\\\\server\\win", add_one);
    check(added_n == 1, "one on a network drive is not taken");
}

static void changed_cases(void)
{
    long size;
    unsigned long crc;

    put("SYSTEM.INI", "[boot]\r\n");
    check(!f_sum("SYSTEM.INI", &size, &crc) && !f_changed("SYSTEM.INI", size, crc), "as read");
    put("SYSTEM.INI", "[boot]\r\nx=1\r\n");
    check(f_changed("SYSTEM.INI", size, crc), "written since");
    remove("SYSTEM.INI");
    check(f_changed("SYSTEM.INI", size, crc), "deleted since");
    check(!f_changed("SYSTEM.INI", -1, 0), "nothing was taken");
}

/* ---- group files */

struct mem {
    unsigned char b[2048];
    unsigned n;
};

static int m_read(void *ctx, unsigned at, void *out, unsigned n)
{
    struct mem *m = ctx;

    if (at + n > m->n)
        return -1;
    memcpy(out, m->b + at, n);
    return 0;
}

static void m_word(struct mem *m, unsigned at, unsigned v)
{
    m->b[at] = (unsigned char)v;
    m->b[at + 1] = (unsigned char)(v >> 8);
}

static unsigned m_text(struct mem *m, const char *s)
{
    unsigned at = m->n;

    strcpy((char *)m->b + at, s);
    m->n += strlen(s) + 1;
    return at;
}

/* a group of name with these commands; an empty command is an empty place */
static void group(struct mem *m, const char *name, const char *const *command, int count)
{
    int i;

    memset(m, 0, sizeof(*m));
    memcpy(m->b, "PMCC", 4);
    m->n = 34 + 2 * count;
    m_word(m, 22, m_text(m, name));
    m_word(m, 32, count);
    for (i = 0; i < count; i++) {
        unsigned item = m->n;
        if (!command[i][0])
            continue;
        m->n += 24;
        m_word(m, 34 + 2 * i, item);
        m_word(m, item + 20, m_text(m, command[i]));
    }
}

static int kind(const char *const *command, int count)
{
    static struct mem m;

    group(&m, "RDC USB", command, count);
    return grpf_kind(m_read, &m, "RDC USB");
}

static void reply_cases(void)
{
    static const char reply[] =
        "\"RDC USB\",C:\\W\\RDCUSB.GRP,3,1\r\n"
        "\"Uninstall\",\"C:\\RDCUSB\\RDCUGRP.EXE /U C:\\RDCUSB\\RDCUUNI.EXE\",C:\\,x,0,0,0,0,0\r\n"
        "\"USB Tree\",C:\\RDCUSB\\RDCUTR16.EXE,C:\\,x,0,0,0,0,0\r\n"
        "\"Read Me\",\"NOTEPAD.EXE C:\\MY\\NOTES.TXT\",C:\\,x,0,0,0,0,0\r\n";
    static const char empty[] = "\"RDC USB\",C:\\W\\RDCUSB.GRP,0,1\r\n";
    char folder[128];
    unsigned n;

    check(grpf_reply_items(reply) == 3 && !grpf_reply_items(empty), "Program Manager's items");
    check(grpf_reply_folder(reply, folder, &n) && n == 10, "the folder, from the uninstall item");
    check(grpf_reply_title(reply, "USB Tree", folder, n) == 1, "Setup's item of a title");
    check(grpf_reply_title(reply, "Read Me", folder, n) == 2, "the user's item of a title");
    check(!grpf_reply_title(reply, "Camera", folder, n), "no item of a title");
    check(grpf_reply_foreign(reply, folder, n), "an item that is not Setup's");
}

static void group_cases(void)
{
    static const char *const ours[] = {
        "NOTEPAD.EXE C:\\RDCUSB\\MANUALS\\INDEX.TXT", "C:\\RDCUSB\\RDCUTR16.EXE", "",
        "C:\\RDCUSB\\RDCUMIX.EXE", "C:\\RDCUSB\\RDCUCAM.EXE",
        "C:\\RDCUSB\\RDCUGRP.EXE /U C:\\RDCUSB\\RDCUUNI.EXE", "NOTEPAD.EXE C:\\RDCUSB\\RDCUSB.TXT"
    };
    static const char *const users[] = { "D:\\MYTOOLS\\RDCUTR16.EXE /CUSTOM",
        "D:\\OLD\\RDCUTR16.EXE", "C:\\RDCUSB\\RDCUMIX.EXE /X", "NOTEPAD.EXE D:\\MY\\RDCUSB.TXT",
        "C:\\GAMES\\DOOM.EXE", "NOTEPAD.EXE C:\\MY\\NOTES.TXT",
        "NOTEPAD.EXE", "C:\\WINDOWS\\CALC.EXE C:\\RDCUSB\\RDCUUNI.EXE", "C:\\X\\MYRDCUMIX.EXE",
        "NOTEPAD.EXE C:\\MY\\INDEX.TXT" };
    const char *mixed[2];
    static const char *const none[] = { "" };
    static struct mem m;
    int i;

    check(kind(ours, 7) == GRPF_OURS, "every item Setup's");
    check(kind(ours + 1, 1) == GRPF_MIXED, "a shortcut of the user's to a program of the package");
    check(kind(ours + 6, 1) == GRPF_MIXED, "the manual alone");
    for (i = 0; i < (int)(sizeof(users) / sizeof(users[0])); i++) {
        mixed[0] = ours[5];
        mixed[1] = users[i];
        check(kind(mixed, 2) == GRPF_MIXED, users[i]);
    }
    check(kind(none, 1) == GRPF_MIXED && kind(none, 0) == GRPF_MIXED, "no item: the user's");
    group(&m, "RDC USB", ours, 7);
    check(grpf_has(m_read, &m, "RDC USB", "c:\\rdcusb\\rdcutr16.exe") == GRPF_HAS,
          "3.0: an item there is not added again");
    check(grpf_has(m_read, &m, "RDC USB", "C:\\RDCUSB\\RDCUMIX2.EXE") == GRPF_LACKS,
          "3.0: one not there is added");
    check(grpf_has(m_read, &m, "Main", "x") == GRPF_OTHER, "3.0: another group");
    m.n = 40;
    check(grpf_has(m_read, &m, "RDC USB", "x") == GRPF_UNREAD, "3.0: a name that cannot be read");
    group(&m, "RDC USB", ours, 2);
    m.n -= 4;
    check(grpf_has(m_read, &m, "RDC USB", "x") == GRPF_BROKEN, "3.0: items that cannot be read");
    group(&m, "Games", ours, 7);
    check(grpf_kind(m_read, &m, "RDC USB") == GRPF_OTHER, "another name");
    group(&m, "rdc usb", ours, 6);
    check(grpf_kind(m_read, &m, "RDC USB") == GRPF_OURS, "case not counted");
    m.n = 40;
    check(grpf_kind(m_read, &m, "RDC USB") == GRPF_UNREAD, "cut short");
    group(&m, "RDC USB", ours, 2);
    m.n -= 4;
    check(grpf_kind(m_read, &m, "RDC USB") == GRPF_UNREAD, "a command past the end");
    group(&m, "RDC USB", ours, 2);
    m.b[0] = 'X';
    check(grpf_kind(m_read, &m, "RDC USB") == GRPF_UNREAD, "not a group file");
    group(&m, "RDC USB", ours, 6);
    {
        FILE *f = fopen("G.GRP", "wb");
        fwrite(m.b, 1, m.n, f);
        fclose(f);
    }
    check(grp_made("G.GRP"), "the uninstaller's: Setup's own group");
    mixed[0] = ours[1];
    mixed[1] = users[0];
    group(&m, "RDC USB", mixed, 2);
    {
        FILE *f = fopen("G.GRP", "wb");
        fwrite(m.b, 1, m.n, f);
        fclose(f);
    }
    check(!grp_made("G.GRP"), "the uninstaller's: a group with a user's item");
}

int main(void)
{
    probe_cases();
    changed_cases();
    memory_cases();
    remote_cases();
    reply_cases();
    group_cases();
    remove("WIN.INI");
    remove("G.GRP");
    printf("guardtest: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
