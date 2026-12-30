/* pkgtest.c - the host test of src/installer/rdcupkg.c (design record 0048, sections 10.4
   and 10.5): the download's RDCUDIST.TXT read strictly, a file held to its entry, the
   identity RDCUDOS.SYS carries and the enhanced mode images held to it, an image's module
   name, and the owner files of rdc-winhid and rdc-platform-drivers. Written new in
   rdc-usb-dos; test code. The files are made in a work folder given as the argument.
   Usage: pkgtest WORK. Exit 0 when every check passes, 1 otherwise. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef __LINUX__
#define MKDIR(p) mkdir(p, 0777)
#else
#include <direct.h>
#define MKDIR(p) mkdir(p)
#endif
#include "rdcupkg.h"

static int checks, fails;
static char work[400];

static void ck(int ok, const char *what)
{
    checks++;
    if (!ok) {
        fails++;
        printf("FAIL %s\n", what);
    }
}

/* ---------------------------------------------------------------- RDCUDIST.TXT */

static char dbuf[4096];
static unsigned long dlen;

static void put(const char *s)
{
    size_t n = strlen(s);
    memcpy(dbuf + dlen, s, n);
    dlen += (unsigned long)n;
}

/* a list of the given file lines with its END line, as scripts/rdcu-dist.py writes it */
static void dist_make(const char *head, const char *const *lines, int n, int count_delta, int crc_delta)
{
    char end[64];
    unsigned long c;
    int i;
    dlen = 0;
    put(head);
    for (i = 0; i < n; i++)
        put(lines[i]);
    c = pkg_crc(0xFFFFFFFFUL, dbuf, (unsigned)dlen) ^ 0xFFFFFFFFUL;
    sprintf(end, "END %d %08lX\r\n", n + count_delta, c + (unsigned long)crc_delta);
    put(end);
}

static const char *const good[] = {
    "DOS RDCUCORE.BIN 205632 0A1B2C3D\r\n",
    "DOS RDCUDOS.SYS 31438 DEADBEEF\r\n",
    "WIN1-3 RDCUENH.386 92086 01234567\r\n",
    "WIN1-3 RDCUW30.386 91840 89ABCDEF\r\n"
};

static void test_dist(void)
{
    static struct dist d;
    static const char *const bad_folder[] = { "WIN13 RDCUENH.386 1 00000000\r\n" };
    static const char *const bad_name[] = { "DOS rdcudos.sys 1 00000000\r\n" };
    static const char *const long_name[] = { "DOS RDCUDOSXX.SYS 1 00000000\r\n" };
    static const char *const long_ext[] = { "DOS RDCUDOS.SYSX 1 00000000\r\n" };
    static const char *const lower_hex[] = { "DOS RDCUDOS.SYS 1 deadbeef\r\n" };
    static const char *const lead_zero[] = { "DOS RDCUDOS.SYS 01 00000000\r\n" };
    static const char *const lf_only[] = { "DOS RDCUDOS.SYS 1 00000000\n" };
    static const char *const two_spaces[] = { "DOS  RDCUDOS.SYS 1 00000000\r\n" };
    static const char *const unsorted[] = { "DOS RDCUDOS.SYS 1 00000000\r\n", "DOS RDCUCORE.BIN 1 00000000\r\n" };
    static const char *const repeated[] = { "DOS RDCUDOS.SYS 1 00000000\r\n", "DOS RDCUDOS.SYS 1 00000000\r\n" };
    static const char *const win_first[] = { "WIN1-3 RDCUENH.386 1 00000000\r\n", "DOS RDCUDOS.SYS 1 00000000\r\n" };
    const struct dist_entry *e;

    dist_make("RDCUDIST 1 0.1.0.0\r\n", good, 4, 0, 0);
    ck(dist_parse(dbuf, dlen, &d) == 0 && d.n == 4 && !strcmp(d.version, "0.1.0.0"), "a good list is read");
    e = dist_find(&d, DIST_DOS, "rdcudos.sys");
    ck(e && e->size == 31438UL && e->crc == 0xDEADBEEFUL, "a DOS entry is found in any case, with its size and CRC-32");
    e = dist_find(&d, DIST_WIN13, "RDCUW30.386");
    ck(e && e->size == 91840UL && e->crc == 0x89ABCDEFUL, "a WIN1-3 entry is found");
    ck(dist_find(&d, DIST_DOS, "RDCUENH.386") == NULL, "an entry is found only in its own folder");
    ck(dist_find(&d, DIST_WIN13, "RDCUMIX.EXE") == NULL, "a file the list does not name is not found");

    dist_make("RDCUDIST 1 0.1.0.0\r\n", good, 4, 1, 0);
    ck(dist_parse(dbuf, dlen, &d) == -1 && d.n == 0, "a count that disagrees is refused, the list left empty");
    dist_make("RDCUDIST 1 0.1.0.0\r\n", good, 4, 0, 1);
    ck(dist_parse(dbuf, dlen, &d) == -1, "a CRC-32 that disagrees is refused");
    dist_make("RDCUDIST 2 0.1.0.0\r\n", good, 4, 0, 0);
    ck(dist_parse(dbuf, dlen, &d) == -1, "another format version is refused");
    dist_make("RDCUDIST 1 0.1.0.x\r\n", good, 4, 0, 0);
    ck(dist_parse(dbuf, dlen, &d) == -1, "a version that is not numbers is refused");
    dist_make("RDCUDIST 1 .......\r\n", good, 4, 0, 0);
    ck(dist_parse(dbuf, dlen, &d) == -1, "a version of dots alone is refused");
    dist_make("RDCUDIST 1 0.1.0\r\n", good, 4, 0, 0);
    ck(dist_parse(dbuf, dlen, &d) == -1, "a version of three numbers is refused");
    dist_make("RDCUDIST 1 0.1.0.0.0\r\n", good, 4, 0, 0);
    ck(dist_parse(dbuf, dlen, &d) == -1, "a version of five numbers is refused");
    {
        static const char nul_head[] = "RDCUDIST 1 0.1.0.0\0X\r\n";
        dlen = 0;
        memcpy(dbuf, nul_head, sizeof(nul_head) - 1);
        dlen = sizeof(nul_head) - 1;
        {
            char end[64];
            int i;
            unsigned long c;
            for (i = 0; i < 4; i++)
                put(good[i]);
            c = pkg_crc(0xFFFFFFFFUL, dbuf, (unsigned)dlen) ^ 0xFFFFFFFFUL;
            sprintf(end, "END 4 %08lX\r\n", c);
            put(end);
        }
        ck(dist_parse(dbuf, dlen, &d) == -1, "a version with a NUL inside is refused");
    }
    dist_make("RDCUDIST 1 0.1.0.0\r\n", good, 0, 0, 0);
    ck(dist_parse(dbuf, dlen, &d) == -1, "an empty list is refused");
    dist_make("RDCUDIST 1 0.1.0.0\r\n", good, 4, 0, 0);
    ck(dist_parse(dbuf, dlen - 2, &d) == -1, "an END line without its CR LF is refused");
    ck(dist_parse(dbuf, DIST_BYTES + 1, &d) == -1, "a list longer than the longest read is refused before it is read");
    dbuf[dlen] = 'x';
    ck(dist_parse(dbuf, dlen + 1, &d) == -1, "a byte after END is refused");
#define BAD(lines, what) dist_make("RDCUDIST 1 0.1.0.0\r\n", lines, sizeof(lines) / sizeof(lines[0]), 0, 0); \
    ck(dist_parse(dbuf, dlen, &d) == -1, what)
    BAD(bad_folder, "an unknown folder is refused");
    BAD(bad_name, "a name in small letters is refused");
    BAD(long_name, "a name longer than eight is refused");
    BAD(long_ext, "an extension longer than three is refused");
    BAD(lower_hex, "a CRC-32 in small letters is refused");
    BAD(lead_zero, "a size with a leading zero is refused");
    BAD(lf_only, "a line ended by LF alone is refused");
    BAD(two_spaces, "two spaces between fields are refused");
    BAD(unsorted, "names out of order are refused");
    BAD(repeated, "a name given twice is refused");
    BAD(win_first, "WIN1-3 before DOS is refused");
#undef BAD
}

/* ---------------------------------------------------------------- files */

static FILE *make(const char *name, const void *data, size_t n)
{
    static char path[512];
    FILE *f;
    sprintf(path, "%s/%s", work, name);
    f = fopen(path, "wb");
    if (f) {
        fwrite(data, 1, n, f);
        fclose(f);
    }
    return fopen(path, "rb");
}

static unsigned char big[6000];

static void test_match(void)
{
    struct dist_entry e;
    FILE *f;
    size_t i;
    for (i = 0; i < sizeof(big); i++)
        big[i] = (unsigned char)(i * 7 + 3);
    f = make("match.bin", big, sizeof(big));
    e.size = sizeof(big);
    e.crc = pkg_crc(0xFFFFFFFFUL, big, sizeof(big)) ^ 0xFFFFFFFFUL;
    ck(f && dist_file_matches(f, &e) == 0, "a file over several pieces matches its entry");
    e.size++;
    ck(f && dist_file_matches(f, &e) == 1, "a size that differs does not match");
    e.size--;
    e.crc ^= 1;
    ck(f && dist_file_matches(f, &e) == 1, "a CRC-32 that differs does not match");
    if (f)
        fclose(f);
}

static const char stamp[] = "RDCU DOS identity";

/* id: contract 4, pins 40, package 32 */
static void fill_id(unsigned char *id, int seed)
{
    int i;
    for (i = 0; i < PKG_ID_LEN; i++)
        id[i] = (unsigned char)(seed + i * 13);
}

/* a shell with the stamp at offset at, in a file of n bytes */
static FILE *shell(const char *name, size_t n, size_t at, const unsigned char *id, int stamps)
{
    memset(big, 0x90, sizeof(big));
    memcpy(big + at, stamp, sizeof(stamp));
    memcpy(big + at + sizeof(stamp), id, PKG_ID_LEN);
    if (stamps > 1)
        memcpy(big + 10, stamp, sizeof(stamp));
    return make(name, big, n);
}

/* an image carrying the package ID at pa and the pins and contract at pb */
static FILE *image(const char *name, const unsigned char *id, size_t pa, size_t pb, int twice)
{
    memset(big, 0, sizeof(big));
    memcpy(big + pa, id + 44, 32);
    memcpy(big + pb, id + 4, 40);
    memcpy(big + pb + 40, id, 4);
    if (twice)
        memcpy(big + 100, id + 44, 32);
    return make(name, big, sizeof(big));
}

static void test_identity(void)
{
    unsigned char id[PKG_ID_LEN], got[PKG_ID_LEN], other[PKG_ID_LEN];
    FILE *f;
    fill_id(id, 5);
    fill_id(other, 77);
    /* the stamp across the edge of the reader's first 1024-byte piece */
    f = shell("shell1.sys", 3000, 1015, id, 1);
    ck(f && pkg_shell_identity(f, got) == 0 && !memcmp(got, id, PKG_ID_LEN),
       "the identity after the stamp is read, the stamp across a piece's edge");
    if (f)
        fclose(f);
    f = shell("shell2.sys", 3000, 1500, id, 2);
    ck(f && pkg_shell_identity(f, got) == -1, "a stamp there twice is refused");
    if (f)
        fclose(f);
    f = shell("shell3.sys", 1500 + sizeof(stamp) + 20, 1500, id, 1);
    ck(f && pkg_shell_identity(f, got) == -1, "an identity cut short is refused");
    if (f)
        fclose(f);
    memset(big, 0x90, sizeof(big));
    f = make("shell4.sys", big, 3000);
    ck(f && pkg_shell_identity(f, got) == -1, "a file without the stamp is refused");
    if (f)
        fclose(f);

    f = image("img1.386", id, 1020, 4090, 0);
    ck(f && pkg_image_matches(f, id) == 0, "an image with the shell's package ID, pins and contract matches");
    ck(f && pkg_image_matches(f, other) == 1, "an image of another build does not match");
    if (f)
        fclose(f);
    f = image("img2.386", id, 1020, 4090, 1);
    ck(f && pkg_image_matches(f, id) == 1, "an image with the package ID twice does not match");
    if (f)
        fclose(f);
    memcpy(other, id, PKG_ID_LEN);
    other[0] ^= 1;                      /* the same pins and package, another contract */
    f = image("img3.386", id, 1020, 4090, 0);
    ck(f && pkg_image_matches(f, other) == 1, "an image of another contract does not match");
    if (f)
        fclose(f);
}

static void put32(unsigned char *p, unsigned long v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}

static FILE *le_image_n(const char *name, const char *module, size_t n, int le_sig)
{
    size_t le = 0x80, names = 0x200;
    memset(big, 0, sizeof(big));
    big[0] = 'M';
    big[1] = 'Z';
    put32(big + 0x3C, (unsigned long)le);
    memcpy(big + le, le_sig ? "LE\0\0" : "NE\0\0", 4);
    put32(big + le + 0x58, (unsigned long)names);
    big[le + names] = (unsigned char)n;
    memcpy(big + le + names + 1, module, n);
    return make(name, big, 2000);
}

#define le_image(name, module, sig) le_image_n(name, module, strlen(module), sig)

static void test_module(void)
{
    char m[16];
    FILE *f = le_image("enh.386", "RDCUENH", 1);
    ck(f && pkg_image_module(f, m, sizeof(m)) == 0 && !strcmp(m, "RDCUENH"), "the module name RDCUENH is read");
    if (f)
        fclose(f);
    f = le_image("w30.386", "RDCUW30 ", 1);
    ck(f && pkg_image_module(f, m, sizeof(m)) == 0 && !strcmp(m, "RDCUW30"), "RDCUW30 is read, its padding taken off");
    if (f)
        fclose(f);
    f = le_image("ne.386", "RDCUENH", 0);
    ck(f && pkg_image_module(f, m, sizeof(m)) == -1, "an image that is not LE is refused");
    if (f)
        fclose(f);
    f = le_image_n("nul.386", "RDCUENH\0X", 9, 1);
    ck(f && pkg_image_module(f, m, sizeof(m)) == -1, "a module name with a NUL inside is refused");
    if (f)
        fclose(f);
    f = le_image("long.386", "RDCUENHANCED", 1);
    ck(f && pkg_image_module(f, m, 8) == -1, "a name longer than the buffer is refused");
    if (f)
        fclose(f);
}

/* ---------------------------------------------------------------- owner files */

static void test_owners(void)
{
    char v[32];
    static const char hid[] =
        "[RDCHDRV]\r\nOwner=rdchid\r\nPath=RDCHID\\RDCHDRV.SYS\r\nVersion=1.0.0.0\r\nSha256=00\r\n"
        "[RDCMOU]\r\nOwner = rdchid\r\nPath=WINDOWS\\SYSTEM\\RDCMOU.DRV\r\nSha256=11\r\n"
        "[OTHER]\r\nOwner=someone\r\nPath=X\\RDCUDOS.SYS\r\nVersion=9\r\n";
    static const char plat[] =
        "3 C:\\WINDOWS by=platform\r\n1 D:\\WIN1 by=rdchid\r\n3 E:\\WIN31\r\n";

    ck(pkg_rdchown_claims(hid, "RDCHDRV.SYS", v, sizeof(v)) == 1 && !strcmp(v, "1.0.0.0"),
       "winhid's claim of RDCHDRV.SYS with its version");
    ck(pkg_rdchown_claims(hid, "rdcmou.drv", v, sizeof(v)) == 1 && !v[0],
       "winhid's claim of RDCMOU.DRV in any case, with no version");
    ck(pkg_rdchown_claims(hid, "RDCUDOS.SYS", v, sizeof(v)) == 0, "a section of another owner claims nothing");
    ck(pkg_rdchown_claims(hid, "RDCWHL.EXE", v, sizeof(v)) == 0, "a file no section names is not claimed");
    ck(pkg_rdchown_claims("Owner=rdchid\r\nPath=RDCHDRV.SYS\r\n", "RDCHDRV.SYS", v, sizeof(v)) == 0,
       "keys outside a section claim nothing");

    ck(pkg_platown_lists(plat, 3, "c:\\windows\\") == 1, "the platform's SYSTEM.INI hand-over, any case, a trailing backslash");
    ck(pkg_platown_lists(plat, 1, "D:\\WIN1") == 1, "a hand-over tagged by=rdchid is listed");
    ck(pkg_platown_lists(plat, 3, "E:\\WIN31") == 1, "an older untagged line is listed");
    ck(pkg_platown_lists(plat, 2, "C:\\WINDOWS") == 0, "another kind is not listed");
    ck(pkg_platown_lists(plat, 3, "C:\\WIN") == 0, "a directory that only begins the same is not listed");
}

/* ---------------------------------------------------------------- the selector (10.4) */

static void test_vxd(void)
{
    char sel[64], o[128];
    int on;
    ck(pkg_vxd_words("/R:3 /WINVXD:31 /SPEED:150", sel, sizeof(sel), &on) == 1 &&
       !strcmp(sel, " /WINVXD:31") && on, "a line's selector is found and selects an image");
    ck(pkg_vxd_words("/r:3/winvxd:30 -WINVXD:31", sel, sizeof(sel), &on) == 2 &&
       !strcmp(sel, " /winvxd:30 -WINVXD:31") && on, "selectors run together, in any case and with '-', each kept as written");
    ck(pkg_vxd_words("/WINVXD:0", sel, sizeof(sel), &on) == 1 && !on, "a selector of 0 selects no image");
    ck(pkg_vxd_words("/R:3 ; /WINVXD:31", sel, sizeof(sel), &on) == 0 && !sel[0] && !on,
       "a selector in the comment is none");
    ck(pkg_vxd_words("/WINVXDX /XWINVXD:31", NULL, 0, &on) == 0 && !on, "only the switch itself is a selector");
    ck(pkg_vxd_words("/WINVXD:31", sel, 6, NULL) == -1, "a selector that does not fit is refused");
    strcpy(o, "/R:3 /WINVXD:31 /SPEED:150/WINVXD:30 ; note /WINVXD:31");
    pkg_vxd_strip(o);
    ck(!strcmp(o, "/R:3 /SPEED:150 ; note /WINVXD:31"), "the selectors are taken out of the switches, the comment kept");
    strcpy(o, "/WINVXD:31");
    pkg_vxd_strip(o);
    ck(!o[0], "a line of the selector alone is left with no switches");
}

/* ---------------------------------------------------------------- the sources (10.4) */

static char rbase[400];

static void wbytes(const char *path, const void *data, size_t n)
{
    FILE *f = fopen(path, "wb");
    if (f) {
        fwrite(data, 1, n, f);
        fclose(f);
    }
}

static int fsum(const char *path, unsigned long *size, unsigned long *crc)
{
    static unsigned char b[1024];
    FILE *f = fopen(path, "rb");
    size_t n;
    unsigned long c = 0xFFFFFFFFUL;
    if (!f)
        return -1;
    *size = 0;
    while ((n = fread(b, 1, sizeof(b), f)) > 0) {
        c = pkg_crc(c, b, (unsigned)n);
        *size += n;
    }
    fclose(f);
    *crc = c ^ 0xFFFFFFFFUL;
    return 0;
}

/* an enhanced mode image: an LE header naming module, and the identity's package ID and its
   pins and contract */
static void full_image(const char *path, const char *module, const unsigned char *id)
{
    size_t le = 0x80, names = 0x200;
    memset(big, 0, sizeof(big));
    big[0] = 'M';
    big[1] = 'Z';
    put32(big + 0x3C, (unsigned long)le);
    memcpy(big + le, "LE\0\0", 4);
    put32(big + le + 0x58, (unsigned long)names);
    big[le + names] = (unsigned char)strlen(module);
    memcpy(big + le + names + 1, module, strlen(module));
    memcpy(big + 1020, id + 44, 32);
    memcpy(big + 4090, id + 4, 40);
    memcpy(big + 4130, id, 4);
    wbytes(path, big, sizeof(big));
}

static void full_shell(const char *path, const unsigned char *id)
{
    memset(big, 0x90, sizeof(big));
    if (id) {
        memcpy(big + 700, stamp, sizeof(stamp));
        memcpy(big + 700 + sizeof(stamp), id, PKG_ID_LEN);
    }
    wbytes(path, big, 3000);
}

#define R_LIST      0x0001      /* the download's layout: DOS holds RDCUDIST.TXT */
#define R_BADLIST   0x0002      /* its END line damaged */
#define R_NOW30     0x0004      /* WIN1-3 has no RDCUW30.386 */
#define R_NOWIN     0x0008      /* no WIN1-3 folder */
#define R_W30OUT    0x0010      /* the list names no RDCUW30.386 */
#define R_ENHCHG    0x0020      /* RDCUENH.386 changed after the list was written */
#define R_SWAP      0x0040      /* the two images' names swapped */
#define R_OTHER     0x0080      /* the images of another build */
#define R_NOID      0x0100      /* RDCUDOS.SYS without its identity */
#define R_NOINS     0x0200      /* RDCUINS.EXE, a DOS file of the list, missing */
#define R_OLDENH    0x0400      /* the installation folder holds RDCUENH.386 of another build */
#define R_SAMEENH   0x0800      /* the installation folder holds RDCUENH.386 of this build */
#define R_NOIMG     0x1000      /* the other layout: no images beside Setup */
#define R_INICHG    0x2000      /* RDCUSBD.INI, on the list, changed after it was written */
#define R_STATE     0x4000      /* Setup's own folder is an installation: its RDCUINS.INI */
#define R_BT        0x8000U     /* the images with the bridge and RDCUBTB.386 in WIN1-3, listed */
#define R_BTCHG     0x10000UL   /* RDCUENHB.386 changed after the list was written */
#define R_BTUNL     0x20000UL   /* the list names none of the bridge's files */
#define R_BTOTHER   0x40000UL   /* the images with the bridge of another build */
#define R_MAN       0x80000UL   /* a MANUALS folder beside Setup's, its two pages listed */
#define R_MANCHG    0x100000UL  /* one page changed after the list was written */
#define R_MANGONE   0x200000UL  /* the pages listed, the folder left off */

static char rsrc[450], rdir[450], rwin[450], rout[8192];

static int by_line(const void *a, const void *b)
{
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

/* a case's folders below the work folder: NAME/DOS (Setup's own), NAME/WIN1-3, NAME/INST */
static void rel_make(const char *name, long fl)
{
    unsigned char id[PKG_ID_LEN], other[PKG_ID_LEN];
    char p[500], lines[12][80];
    static const char *const dosf[2] = { "RDCUDOS.SYS", "RDCUINS.EXE" };
    unsigned long size, crc;
    const char *lp[12];
    int i, n = 0;

    fill_id(id, 5);
    fill_id(other, 77);
    sprintf(rbase, "%s/%s", work, name);
    MKDIR(rbase);
    sprintf(rsrc, "%s/DOS", rbase);
    sprintf(rwin, "%s/WIN1-3", rbase);
    sprintf(rdir, "%s/INST", rbase);
    MKDIR(rsrc);
    MKDIR(rdir);
    full_shell(strcat(strcpy(p, rsrc), "/RDCUDOS.SYS"), fl & R_NOID ? NULL : id);
    wbytes(strcat(strcpy(p, rsrc), "/RDCUINS.EXE"), "setup", 5);
    if (fl & R_LIST) {
        const char *imgdir = rwin;
        if (!(fl & R_NOWIN))
            MKDIR(rwin);
        for (i = 0; i < 2; i++) {
            sprintf(p, "%s/%s", rsrc, dosf[i]);
            fsum(p, &size, &crc);
            sprintf(lines[n], "DOS %s %lu %08lX\r\n", dosf[i], size, crc);
            lp[n] = lines[n];
            n++;
        }
        if (fl & R_INICHG) {
            sprintf(p, "%s/RDCUSBD.INI", rsrc);
            wbytes(p, "[RdcUsb]\r\n", 10);
            fsum(p, &size, &crc);
            sprintf(lines[n], "DOS RDCUSBD.INI %lu %08lX\r\n", size, crc);
            lp[n] = lines[n];
            n++;
            wbytes(p, "[RdcUsb]\r\nx=1\r\n", 15);
        }
        if (fl & R_STATE)
            wbytes(strcat(strcpy(p, rsrc), "/RDCUINS.INI"), "state", 5);
        sprintf(p, "%s/RDCUENH.386", imgdir);
        full_image(p, fl & R_SWAP ? "RDCUW30" : "RDCUENH", fl & R_OTHER ? other : id);
        fsum(p, &size, &crc);
        sprintf(lines[n], "WIN1-3 RDCUENH.386 %lu %08lX\r\n", size, crc);
        lp[n] = lines[n];
        n++;
        sprintf(p, "%s/RDCUW30.386", imgdir);
        full_image(p, fl & R_SWAP ? "RDCUENH" : "RDCUW30", fl & R_OTHER ? other : id);
        fsum(p, &size, &crc);
        if (!(fl & R_W30OUT)) {
            sprintf(lines[n], "WIN1-3 RDCUW30.386 %lu %08lX\r\n", size, crc);
            lp[n] = lines[n];
            n++;
        }
        if (fl & R_NOW30)
            remove(p);
        if (fl & R_BT) {
            static const char *const bt[3] = { "RDCUENHB.386", "RDCUW30B.386", "RDCUBTB.386" };
            static const char *const mod[2] = { "RDCUENH", "RDCUW30" };
            for (i = 0; i < 3; i++) {
                sprintf(p, "%s/%s", imgdir, bt[i]);
                if (i < 2)
                    full_image(p, mod[i], fl & R_BTOTHER ? other : id);
                else
                    wbytes(p, "vxd", 3);
                fsum(p, &size, &crc);
                if (!(fl & R_BTUNL)) {
                    sprintf(lines[n], "WIN1-3 %s %lu %08lX\r\n", bt[i], size, crc);
                    lp[n] = lines[n];
                    n++;
                }
                if (!i && fl & R_BTCHG) {
                    big[5000] ^= 1;
                    wbytes(p, big, sizeof(big));
                }
            }
        }
        if (fl & R_NOWIN) {
            sprintf(p, "%s/RDCUENH.386", imgdir);
            remove(p);
            sprintf(p, "%s/RDCUW30.386", imgdir);
            remove(p);
        }
        if (fl & R_ENHCHG) {
            sprintf(p, "%s/RDCUENH.386", imgdir);
            full_image(p, "RDCUENH", id);
            big[5000] ^= 1;
            wbytes(p, big, sizeof(big));
        }
        qsort((void *)lp, n, sizeof(lp[0]), by_line);       /* the list is sorted */
        if (fl & (R_MAN | R_MANGONE)) {
            static const char *const page[2] = { "INDEX.TXT", "DOS.TXT" };
            sprintf(p, "%s/MANUALS", rbase);
            if (!(fl & R_MANGONE))
                MKDIR(p);
            for (i = 0; i < 2; i++) {
                sprintf(p, "%s/MANUALS/%s", rbase, page[i]);
                size = 4;
                crc = 0x11111111UL;
                if (!(fl & R_MANGONE)) {
                    wbytes(p, "page", 4);
                    fsum(p, &size, &crc);
                    if (i && fl & R_MANCHG)
                        wbytes(p, "edit", 4);
                }
                sprintf(lines[n], "MANUALS %s %lu %08lX\r\n", page[i], size, crc);
                lp[n] = lines[n];
                n++;
            }
            qsort((void *)lp, n, sizeof(lp[0]), by_line);
        }
        dist_make("RDCUDIST 1 0.1.0.0\r\n", lp, n, 0, fl & R_BADLIST ? 1 : 0);
        sprintf(p, "%s/RDCUDIST.TXT", rsrc);
        wbytes(p, dbuf, dlen);
        if (fl & R_NOINS) {
            sprintf(p, "%s/RDCUINS.EXE", rsrc);
            remove(p);
        }
    } else if (!(fl & R_NOIMG)) {
        sprintf(p, "%s/RDCUENH.386", rsrc);
        full_image(p, fl & R_SWAP ? "RDCUW30" : "RDCUENH", fl & R_OTHER ? other : id);
        sprintf(p, "%s/RDCUW30.386", rsrc);
        full_image(p, fl & R_SWAP ? "RDCUENH" : "RDCUW30", fl & R_OTHER ? other : id);
    }
    if (fl & (R_OLDENH | R_SAMEENH)) {
        sprintf(p, "%s/RDCUENH.386", rdir);
        full_image(p, "RDCUENH", fl & R_OLDENH ? other : id);
    }
}

/* pkg_release on a case, its output kept in rout */
static int rel_run(const char *name, long fl, int need, char *img)
{
    char p[500];
    FILE *f;
    size_t n;
    int r;
    rel_make(name, fl);
    sprintf(p, "%s/out.txt", rbase);
    f = fopen(p, "w+b");
    if (!f)
        return -9;
    r = pkg_release(rsrc, rdir, need, img, f);
    rewind(f);
    n = fread(rout, 1, sizeof(rout) - 1, f);
    rout[n] = 0;
    fclose(f);
    return r;
}

static void test_release(void)
{
    char img[PKG_PATH];
    int r;

    /* the download's layout */
    r = rel_run("d-none", R_LIST, 0, img);
    ck(r == 0 && !img[0] && !rout[0], "download: a run that needs no image checks the DOS files alone and copies none");
    r = rel_run("d-win3", R_LIST, PKG_NEED_WIN3, img);
    ck(r == 0 && !strcmp(img, rwin) && !rout[0], "download: a Windows 3.x selected takes the images from WIN1-3 beside DOS");
    r = rel_run("d-sel", R_LIST, PKG_NEED_SEL, img);
    ck(r == 0 && !strcmp(img, rwin), "download: an effective selector takes the images from WIN1-3");
    r = rel_run("d-there", R_LIST | R_SAMEENH, 0, img);
    ck(r == 0 && !strcmp(img, rwin), "download: an image already in the installation folder makes them needed");
    r = rel_run("d-nowin", R_LIST | R_NOWIN, PKG_NEED_WIN3, img);
    ck(r == 1 && !img[0] && strstr(rout, "the folder") && strstr(rout, "WIN1-3 is missing") &&
       strstr(rout, "Extract the whole archive again"), "download: a missing WIN1-3 folder is named, with the advice, and refused");
    r = rel_run("d-now30", R_LIST | R_NOW30, PKG_NEED_WIN3, img);
    ck(r == 1 && strstr(rout, "RDCUW30.386 is missing"), "download: a file missing from WIN1-3 is named and refused");
    r = rel_run("d-chg", R_LIST | R_ENHCHG, PKG_NEED_SEL, img);
    ck(r == 1 && strstr(rout, "RDCUENH.386 differs from RDCUDIST.TXT"), "download: an image that differs from the list is named and refused");
    r = rel_run("d-out", R_LIST | R_W30OUT, PKG_NEED_WIN3, img);
    ck(r == 1 && strstr(rout, "RDCUW30.386 is not in RDCUDIST.TXT"), "download: an image the list does not name is refused");
    r = rel_run("d-noins", R_LIST | R_NOINS, 0, img);
    ck(r == 1 && strstr(rout, "RDCUINS.EXE is missing"), "download: a DOS file of the list missing is named and refused");
    r = rel_run("d-ini", R_LIST | R_INICHG, 0, img);
    ck(r == 1 && strstr(rout, "RDCUSBD.INI differs from RDCUDIST.TXT"), "download: a settings file that differs from the list is refused");
    r = rel_run("d-own", R_LIST | R_INICHG | R_STATE, 0, img);
    ck(r == 0 && !rout[0], "download: the settings file of an installation in Setup's own folder is the user's");
    r = rel_run("d-bad", R_LIST | R_BADLIST, 0, img);
    ck(r == 1 && strstr(rout, "RDCUDIST.TXT cannot be read"), "download: a damaged list is refused");
    r = rel_run("d-swap", R_LIST | R_SWAP, PKG_NEED_WIN3, img);
    ck(r == 1 && strstr(rout, "RDCUENH.386 is not the Windows 3.1 image") &&
       strstr(rout, "RDCUW30.386 is not the Windows 3.0 image"), "download: a swapped set is refused");
    r = rel_run("d-other", R_LIST | R_OTHER, PKG_NEED_WIN3, img);
    ck(r == 1 && strstr(rout, "is not of the same build as RDCUDOS.SYS"), "download: a mixed set is refused");
    r = rel_run("d-noid", R_LIST | R_NOID, PKG_NEED_WIN3, img);
    ck(r == 1 && strstr(rout, "carries no package identity"), "download: a shell without its identity is refused beside the images");
    r = rel_run("d-old", R_LIST | R_OLDENH, 0, img);
    ck(r == 0 && !strcmp(img, rwin), "download: an older image in the installation folder is replaced from WIN1-3");

    r = rel_run("d-bt", R_LIST | R_BT, PKG_NEED_WIN3, img);
    ck(r == 0 && !strcmp(img, rwin) && !rout[0], "download: the bridge's files are held to the list and pass");
    r = rel_run("d-btchg", R_LIST | R_BT | R_BTCHG, PKG_NEED_WIN3, img);
    ck(r == 1 && strstr(rout, "RDCUENHB.386 differs from RDCUDIST.TXT"),
       "download: a changed image with the bridge is refused");
    r = rel_run("d-btunl", R_LIST | R_BT | R_BTUNL, PKG_NEED_WIN3, img);
    ck(r == 1 && strstr(rout, "RDCUBTB.386 is not in RDCUDIST.TXT"),
       "download: a bridge file the list does not name is refused");
    r = rel_run("d-btoth", R_LIST | R_BT | R_BTOTHER, PKG_NEED_WIN3, img);
    ck(r == 1 && strstr(rout, "RDCUENHB.386 is not of the same build"),
       "download: an image with the bridge of another build is refused");
    ck(pkg_image("RDCUENHB.386") && pkg_image("rdcuw30b.386") && pkg_image("RDCUBTB.386"),
       "the bridge's files come from where the images do");

    r = rel_run("d-man", R_LIST | R_MAN, 0, img);
    ck(r == 0 && !rout[0], "download: the manual's pages are held to the list and pass");
    r = rel_run("d-mchg", R_LIST | R_MANCHG | R_MAN, 0, img);
    ck(r == 1 && strstr(rout, "DOS.TXT differs from RDCUDIST.TXT"), "download: a changed page is refused");
    r = rel_run("d-mgone", R_LIST | R_MANGONE, 0, img);
    ck(r == 0 && !rout[0], "download: the manual's folder left off is no fault");

    /* any other layout */
    r = rel_run("o-both", 0, 0, img);
    ck(r == 0 && !strcmp(img, rsrc), "other layout: the images beside Setup are taken");
    r = rel_run("o-sel", R_NOIMG, PKG_NEED_SEL | PKG_NEED_WIN3, img);
    ck(r == 1 && !img[0] && strstr(rout, "a /WINVXD selector"), "other layout: no images and an effective selector are refused");
    r = rel_run("o-warn", R_NOIMG, PKG_NEED_WIN3, img);
    ck(r == PKG_WARNED && !img[0] && strstr(rout, "WARNING") && strstr(rout, "386 enhanced"),
       "other layout: no images and no selector go on with the warning");
    r = rel_run("o-old", R_NOIMG | R_OLDENH, 0, img);
    ck(r == 1 && strstr(rout, "INST") && strstr(rout, "RDCUENH.386 is not of the same build"),
       "other layout: an older image left in the installation folder is refused beside the new shell");
    r = rel_run("o-same", R_NOIMG | R_SAMEENH, 0, img);
    ck(r == PKG_WARNED, "other layout: an image of this build left in the installation folder goes on");
    r = rel_run("o-swap", R_SWAP, 0, img);
    ck(r == 1 && strstr(rout, "is not the Windows 3.1 image"), "other layout: a swapped set beside Setup is refused");
    r = rel_run("o-other", R_OTHER, 0, img);
    ck(r == 1 && strstr(rout, "is not of the same build"), "other layout: a mixed set beside Setup is refused");
    ck(pkg_copied("RDCUDOS.SYS", "C:\\DL\\DOS", "", "C:\\RDCUSB") && !pkg_copied("RDCUENH.386", "C:\\DL\\DOS", "", "C:\\RDCUSB"),
       "the package copied to another folder, an image only where there is one to copy");
    ck(!pkg_copied("RDCUDOS.SYS", "C:\\DL\\DOS", "C:\\DL\\WIN1-3", "c:\\dl\\dos") &&
       pkg_copied("RDCUW30.386", "C:\\DL\\DOS", "C:\\DL\\WIN1-3", "c:\\dl\\dos"),
       "Setup run from the installation folder copies only the images from WIN1-3");
    ck(!pkg_copied("RDCUENH.386", "C:\\RDCUSB", "C:\\RDCUSB", "C:\\RDCUSB"), "an image beside Setup there is not copied on itself");
    ck(pkg_image("rdcuenh.386") && pkg_image("RDCUW30.386") && !pkg_image("RDCUDOS.SYS"), "the two images' names");

    /* a closed row: that image is not copied, everything else is */
    pkg_gate_30 = 0;
    ck(!pkg_admitted("RDCUW30.386") && pkg_admitted("RDCUENH.386") && pkg_admitted("RDCUDOS.SYS") &&
       !pkg_copied("RDCUW30.386", "C:\\DL\\DOS", "C:\\DL\\WIN1-3", "C:\\RDCUSB") &&
       pkg_copied("RDCUENH.386", "C:\\DL\\DOS", "C:\\DL\\WIN1-3", "C:\\RDCUSB"),
       "the Windows 3.0 row closed: the 3.1x image alone");
    pkg_gate_31 = 0;
    ck(!pkg_copied("RDCUENH.386", "C:\\DL\\DOS", "C:\\DL\\WIN1-3", "C:\\RDCUSB") &&
       pkg_copied("RDCUDOS.SYS", "C:\\DL\\DOS", "C:\\DL\\WIN1-3", "C:\\RDCUSB"),
       "both rows closed: no image, the driver still");
    pkg_gate_31 = pkg_gate_30 = 1;
    ck(pkg_has_switch("/S /NOVXD", "NOVXD") && pkg_has_switch("-novxd /Q", "NOVXD") &&
       !pkg_has_switch("/S ; /NOVXD", "NOVXD") && !pkg_has_switch("/NOVXDX", "NOVXD"),
       "a switch found up to the comment");
}

/* ---------------------------------------------------------------- the other packages (10.5) */

static void test_other(void)
{
    char p[500], b[256];
    FILE *f;
    size_t n;
    sprintf(p, "%s/RDCHOWN.INI", work);
    strcpy(b, "[RDCHDRV]\r\nOwner=rdchid\r\nPath=RDCHID\\RDCHDRV.SYS\r\nVersion=1.2.0.0\r\n");
    wbytes(p, b, strlen(b));
    sprintf(b, "%s/other.txt", work);
    f = fopen(b, "w+b");
    if (!f) {
        ck(0, "a scratch file for the other packages");
        return;
    }
    pkg_other(f, PKG_HID, p);
    pkg_other(f, PKG_HID, "");
    pkg_other(f, PKG_PLAT, p);
    sprintf(p, "%s/RDCHOWN2.INI", work);
    strcpy(b, "[RDCHDRV]\r\nOwner=other\r\nPath=RDCHDRV.SYS\r\nVersion=1.2.0.0\r\n");
    wbytes(p, b, strlen(b));
    pkg_other(f, PKG_HID, p);
    rewind(f);
    n = fread(b, 1, sizeof(b) - 1, f);
    b[n] = 0;
    fclose(f);
    ck(!strcmp(b, "  rdc-winhid, version 1.2.0.0\n  rdc-winhid, version unknown\n"
                  "  rdc-platform-drivers, version unknown\n  rdc-winhid, version unknown\n"),
       "the other packages named, with the owner file's version or version unknown");
}

/* ---------------------------------------------------------------- the memory figure (10.6) */

static void test_memory(void)
{
    unsigned char h[64];
    FILE *f;
    memset(h, 0, sizeof(h));
    put32(h + 12, 0x80004000UL + 0x31000UL);
    f = make("core.bin", h, sizeof(h));
    ck(f && pkg_core_xms(f) == 0x35000L, "the core image's XMS: its end with the paging tables");
    if (f)
        fclose(f);
    put32(h + 12, 0x80004000UL + 0x31001UL);
    f = make("core2.bin", h, sizeof(h));
    ck(f && pkg_core_xms(f) == 0x36000L, "the core image's XMS rounded up to 4 KB");
    if (f)
        fclose(f);
    put32(h + 12, 0x80003FFFUL);
    f = make("core3.bin", h, sizeof(h));
    ck(f && pkg_core_xms(f) == -1, "an end below the image's base is refused");
    if (f)
        fclose(f);
    f = make("core4.bin", h, 14);
    ck(f && pkg_core_xms(f) == -1, "a header cut short is refused");
    if (f)
        fclose(f);
    ck(pkg_resident("/R:3", 0, 0, 0, 30, 20, 40) == 30, "the default resident end");
    ck(pkg_resident("/NOSER", 0, 0, 0, 30, 20, 40) == 20, "/NOSER keeps no serial area");
    ck(pkg_resident("/WIN /IRQ", 0, 0, 0, 30, 20, 40) == 20, "/WIN keeps no serial area and no interrupt part");
    ck(pkg_resident("/IRQ", 0, 0, 0, 30, 20, 40) == 40, "/IRQ without /WIN keeps the interrupt part");
    ck(pkg_resident("/NOSER /IRQ", 0, 0, 0, 30, 20, 40) == 40, "/IRQ with /NOSER keeps the interrupt part, as INIT does");
    ck(pkg_resident("/WINVXD:31 /IRQX", 0, 0, 0, 30, 20, 40) == 30, "only the switches themselves count");
    ck(pkg_resident("", 1, 0, 0, 30, 20, 40) == 20, "the file's RdcUsbDosNoSerial");
    ck(pkg_resident("", 0, 1, 0, 30, 20, 40) == 40, "the file's RdcUsbUseInterrupts");
    ck(pkg_resident("/POLL", 0, 1, 0, 30, 20, 40) == 30, "/POLL wins over the file");
    ck(pkg_resident("/IRQ /POLL", 0, 1, 0, 30, 20, 40) == 30 &&
       pkg_resident("/POLL /IRQ", 0, 0, 0, 30, 20, 40) == 30, "/POLL wins over /IRQ in any order");
    ck(pkg_resident("/NOSER /POLL", 0, 1, 0, 30, 20, 40) == 20, "/POLL with /NOSER keeps no interrupt part");
    ck(pkg_resident("-IRQ", 0, 0, 0, 30, 20, 40) == 30, "-IRQ is not a switch the driver reads");
    ck(pkg_resident("/IRQ", 0, 0, 1, 30, 20, 40) == 20, "the file's RdcUsbDosWin");
    ck(pkg_resident("; /NOSER", 0, 0, 0, 30, 20, 40) == 30, "a switch in the comment does not count");
    ck(pkg_pool("", 0, 0, 3840UL) == 3840UL, "the default pool");
    ck(pkg_pool("", 0, 0, 1536UL) == 1536UL, "the smaller default");
    ck(pkg_pool("", 1, 5000UL, 1536UL) == 5000UL, "the file's pool");
    ck(pkg_pool("/POOL:6000", 1, 5000UL, 1536UL) == 6000UL, "the switch before the file");
    ck(pkg_pool("/POOL:9999", 0, 0, 3840UL) == 6592UL && pkg_pool("", 1, 100UL, 3840UL) == 1536UL,
       "the pool held to 1536..6592 KB");
    ck(pkg_pool("/POOL:0x1000", 1, 4000UL, 1536UL) == 4000UL, "a switch value not decimal is not taken");
    ck(pkg_pool_default(1, 1, 1, 0) == 1536UL && pkg_pool_default(1, 1, 1, 1) == 2560UL &&
       pkg_pool_default(1, 1, 1, 2) == 3840UL, "sound and cameras left out: by the xHCI count");
    ck(pkg_pool_default(1, 1, 0, 0) == 2560UL && pkg_pool_default(1, 1, 0, 1) == 3840UL,
       "Thunderbolt served counts as one more xHCI");
    ck(pkg_pool_default(0, 1, 1, 0) == 3840UL && pkg_pool_default(1, 0, 1, 0) == 3840UL,
       "sound or cameras loaded: 3840");
}

int main(int argc, char **argv)
{
    if (argc != 2 || strlen(argv[1]) > 300) {
        printf("usage: pkgtest WORK\n");
        return 2;
    }
    strcpy(work, argv[1]);
    /* both rows open, so that the images' handling is tested; closed rows in their own cases */
    pkg_gate_31 = pkg_gate_30 = 1;
    test_dist();
    test_match();
    test_identity();
    test_module();
    test_owners();
    test_vxd();
    test_release();
    test_other();
    test_memory();
    printf("pkgtest: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
