/* chstest.c - the host test of src/installer/rdcuchs.c, the file of choices that the Windows
   program SETUP.EXE writes and RDCUINS.EXE reads (design record 0053, section 3): written and
   read back, each value that does not fit refused by the writer, each damaged, cut, longer or
   reordered text refused by the reader, the paths DOS takes, and the Windows installations that
   take the real and standard mode drivers. Written new in rdc-usb-dos; test code, not a driver
   of this project. Usage: chstest. Exit 0 when every check passes, 1 otherwise. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdcuchs.h"
#include "rdcupkg.h"

static int checks, fails;

static void ck(int ok, const char *what)
{
    checks++;
    if (!ok) {
        fails++;
        printf("FAIL %s\n", what);
    }
}

/* what is read, and the room behind it that no text may reach */
static struct {
    struct choices c;
    unsigned char guard[2 * sizeof(struct winst)];
} got;
#define r (got.c)
static struct choices c;
static char buf[CHS_BYTES + 2], alt[CHS_BYTES + 300];

static void fill(int n)
{
    int i;

    memset(&c, 0, sizeof(c));
    strcpy(c.ver, "0.1.0.0");
    strcpy(c.source, "D:\\RDC\\DOS");
    strcpy(c.dir, "C:\\RDCUSB");
    strcpy(c.inst, CHS_NONE);
    strcpy(c.at, "C:\\RDCUSB");
    c.std = c.dos = 1;
    c.n = n;
    for (i = 0; i < n; i++) {
        c.win[i].ver = i & 1 ? WV_31 : WV_30;
        c.win[i].mme = i % 4 == 0;
        c.win[i].wfw = i % 4 == 1;
        sprintf(c.win[i].dir, "C:\\WIN%d", i);
    }
}

static int same(void)
{
    int i;

    if (strcmp(c.ver, r.ver) || strcmp(c.source, r.source) || strcmp(c.dir, r.dir) ||
        strcmp(c.inst, r.inst) || strcmp(c.at, r.at) || c.to_win != r.to_win || c.std != r.std || c.comm != r.comm ||
        c.wapi != r.wapi || c.dos != r.dos || c.snd30 != r.snd30 || strcmp(c.ser, r.ser) || strcmp(c.parts, r.parts) || c.n != r.n)
        return 0;
    for (i = 0; i < c.n; i++)
        if (!chs_same_kind(&c.win[i], &r.win[i]) || strcmp(c.win[i].dir, r.win[i].dir))
            return 0;
    return 1;
}

static int trip(void)
{
    unsigned n = chs_text(&c, buf, CHS_BYTES);
    return n && strlen(buf) == n && !chs_parse(buf, n, &r) && same();
}

/* a text with its last line made to fit again, so that the rule under test alone refuses it */
static int read_sealed(const char *s, int count)
{
    unsigned n = strlen(s);

    strcpy(alt, s);
    sprintf(alt + n, "END %d %08lX\r\n", count, ~pkg_crc(0xFFFFFFFFUL, alt, n) & 0xFFFFFFFFUL);
    return chs_parse(alt, strlen(alt), &r);
}

#define HEAD "RDCUSET 1 0.1.0.0\r\nSource=D:\\RDC\\DOS\r\nFolder=C:\\RDCUSB\r\nInstalled=none\r\nFound=C:\\RDCUSB\r\n"
#define REST "Return=Windows\r\nStd=1\r\nComm=0\r\nWapi=0\r\nDos=0\r\n"
#define W31  "Windows=030A- C:\\WINDOWS\r\n"

static void refused(void)
{
    static const struct { const char *text; int n; const char *what; } bad[] = {
        { "RDCUSET 2 0.1.0.0\r\nSource=D:\\RDC\\DOS\r\nFolder=C:\\RDCUSB\r\nInstalled=none\r\nFound=C:\\RDCUSB\r\n" REST W31, 1, "another form" },
        { "RDCUSET 1 0.1.0\r\nSource=D:\\RDC\\DOS\r\nFolder=C:\\RDCUSB\r\nInstalled=none\r\nFound=C:\\RDCUSB\r\n" REST W31, 1, "a version of three numbers" },
        { "RDCUSET 1 0.1.0.123456\r\nSource=D:\\RDC\\DOS\r\nFolder=C:\\RDCUSB\r\nInstalled=none\r\nFound=C:\\RDCUSB\r\n" REST W31, 1, "a version number of six digits" },
        { "RDCUSET 1 0.1.0.0\r\nFolder=C:\\RDCUSB\r\nSource=D:\\RDC\\DOS\r\nInstalled=none\r\nFound=C:\\RDCUSB\r\n" REST W31, 1, "two lines the other way round" },
        { "RDCUSET 1 0.1.0.0\r\nSource=D:\\RDC\\DOS\r\nFolder=C:\\\r\nInstalled=none\r\nFound=C:\\RDCUSB\r\n" REST W31, 1, "a root as the folder" },
        { "RDCUSET 1 0.1.0.0\r\nSource=D:\\RDC\\DOS\r\nFolder=RDCUSB\r\nInstalled=none\r\nFound=C:\\RDCUSB\r\n" REST W31, 1, "a folder with no drive" },
        { "RDCUSET 1 0.1.0.0\r\nSource=D:\\RDC\\DOS\r\nFolder=C:\\RDCUSB\r\nInstalled=some\r\nFound=C:\\RDCUSB\r\n" REST W31, 1, "an installed version that is none" },
        { HEAD "Return=Later\r\nStd=1\r\nComm=0\r\nWapi=0\r\nDos=0\r\n" W31, 1, "another way back" },
        { HEAD "Return=Windows\r\nStd=2\r\nComm=0\r\nWapi=0\r\nDos=0\r\n" W31, 1, "a box that is neither 0 nor 1" },
        { HEAD "Return=Windows\r\nStd=1\r\nWapi=0\r\nDos=0\r\n" W31, 1, "a line left out" },
        { HEAD "Return=Windows\r\nStd=1\nComm=0\r\nWapi=0\r\nDos=0\r\n" W31, 1, "a line end without CR" },
        { HEAD REST "Windows=030a- C:\\WINDOWS\r\n", 1, "a version in small letters" },
        { HEAD REST "Windows=030AX C:\\WINDOWS\r\n", 1, "a kind with no meaning" },
        { HEAD REST "Windows=030A-C:\\WINDOWS\r\n", 1, "no blank before the folder" },
        { HEAD REST "Windows=030A-XC:\\WINDOWS\r\n", 1, "another character in the blank's place" },
        { HEAD REST "Windows=030A- C:\\MY WIN\r\n", 1, "a Windows folder with a blank" },
        { HEAD REST W31, 2, "the count of another list" },
        { HEAD REST W31 "\r\n", 1, "an empty line" },
    };
    char many[1200];
    unsigned i, n;

    ck(!read_sealed(HEAD REST W31, 1) && !r.parts[0], "the text these cases alter is read");
    ck(!read_sealed(HEAD REST "Parts=SND,TB\r\n" W31, 1) && !strcmp(r.parts, "SND,TB"), "the parts");
    ck(!read_sealed(HEAD REST "Parts=NONE\r\n" W31, 1) && !strcmp(r.parts, "NONE"), "no part");
    ck(read_sealed(HEAD REST "Parts=\r\n" W31, 1) == -1, "an empty Parts line");
    ck(read_sealed(HEAD REST "Parts=SND,\r\n" W31, 1) == -1, "a list that ends in a comma");
    ck(read_sealed(HEAD REST "Parts=USB\r\n" W31, 1) == -1, "a part that is none");
    ck(read_sealed(HEAD REST W31 "Parts=SND\r\n", 1) == -1, "Parts after the Windows lines");
    ck(!read_sealed(HEAD REST "Sound30=1\r\n" W31, 1) && r.snd30 == 1, "the yes for 3.0's sound driver");
    ck(read_sealed(HEAD REST "Sound30=2\r\n" W31, 1) == -1, "a Sound30 that is no flag");
    for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
        ck(read_sealed(bad[i].text, bad[i].n) == -1 && !r.ver[0] && !r.n, bad[i].what);
    strcpy(many, HEAD REST);
    for (i = 0; i < MAXWIN; i++)
        strcat(many, W31);
    ck(!read_sealed(many, MAXWIN), "a full list is read");
    strcat(many, W31);
    memset(got.guard, 0x5A, sizeof(got.guard));
    ck(read_sealed(many, MAXWIN + 1) == -1, "one more than a full list");
    for (i = 0; i < sizeof(got.guard) && got.guard[i] == 0x5A; i++)
        ;
    ck(i == sizeof(got.guard), "one more than a full list stays inside the structure");

    /* every single byte changed, every cut, and anything after the end */
    fill(3);
    n = chs_text(&c, buf, CHS_BYTES);
    for (i = 0; i < n; i++) {
        memcpy(alt, buf, n);
        alt[i] ^= 1;
        if (chs_parse(alt, n, &r) != -1)
            break;
    }
    ck(i == n, "each byte changed is seen");
    for (i = 0; i < n; i++) {
        memcpy(alt, buf, n);
        if (chs_parse(alt, i, &r) != -1)
            break;
    }
    ck(i == n, "each cut text is seen");
    memcpy(alt, buf, n);
    alt[n] = '\n';
    ck(chs_parse(alt, n + 1, &r) == -1, "a byte after the end is seen");
    memcpy(alt, buf, n);
    alt[n] = 0;
    ck(chs_parse(alt, n + 1, &r) == -1, "a NUL after the end is seen");
    memset(alt, 'A', sizeof(alt));
    ck(chs_parse(alt, CHS_BYTES + 1, &r) == -1 && alt[CHS_BYTES + 1] == 'A',
       "a text longer than the limit, and nothing written behind the buffer");
}

static void paths(void)
{
    static const char *const good[] = { "C:\\", "C:\\A", "d:\\WIN.31\\SYS", "C:\\PROGRA~1\\RDC-1.0",
                                        "C:\\12345678.123" };
    static const char *const bad[] = { "", "C", "C:", "C:A", "\\A", "C:/A", "C:\\A\\", "C:\\\\A", "C:\\A B",
                                       "C:\\.A", "C:\\A.", "C:\\A.\\B", "C:\\A.B.C", "C:\\123456789",
                                       "C:\\A.1234", "C:\\A;B", "C:\\A=B", "C:\\A\xE9", "1:\\A" };
    char deep[200], what[60];
    unsigned i;

    for (i = 0; i < sizeof(good) / sizeof(good[0]); i++)
        ck(chs_path_ok(good[i]), good[i]);
    for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        /* by its number: one of them is not ASCII */
        sprintf(what, "a path DOS does not take, number %u", i + 1);
        ck(!chs_path_ok(bad[i]), what);
    }
    strcpy(deep, "C:");
    while (strlen(deep) < PMAX - 16)
        strcat(deep, "\\AB");
    ck(!chs_path_ok(deep), "a path with no room for a file below it");
}

int main(void)
{
    struct winst w[2];
    int i;

    fill(0);
    ck(trip(), "no Windows");
    fill(3);
    c.to_win = 1;
    ck(trip(), "three installations");
    fill(MAXWIN);
    c.std = c.dos = 0;
    c.comm = c.wapi = 1;
    strcpy(c.inst, "0.1.0.0");
    strcpy(c.parts, "SER,SND,CAM,TB,XFER,BT");
    c.snd30 = 1;
    strcpy(c.ser, "COM4,penmount6000");
    ck(trip(), "a serial screen");
    strcpy(c.parts, "ALL,LAP");
    ck(trip(), "every part and the built-in one");
    strcpy(c.parts, "NONE,LAP");
    ck(trip(), "the built-in part alone");
    strcpy(c.parts, "SER,LAP");
    ck(trip(), "one part and the built-in one");
    strcpy(c.ser, "COM2,penmount6000,19200,IRQ10");
    strcpy(c.parts, "SER,SND,CAM,XFER,BT,LAP");
    ck(trip(), "a full list and the other boxes");
    /* the longest values, so that the limit of the text holds them all */
    strcpy(c.inst, CHS_OLD);
    for (i = 0; i < MAXWIN; i++) {
        strcpy(c.win[i].dir, "C:");
        while (strlen(c.win[i].dir) + 9 < PMAX - 16)
            strcat(c.win[i].dir, "\\1234567A");
        c.win[i].dir[strlen(c.win[i].dir) - 1] = (char)('A' + i);
    }
    ck(trip(), "sixteen of the longest folders");
    ck(chs_text(&c, buf, 1024) == 0, "no room for the list");

    fill(1);
    strcpy(c.dir, "C:\\12345678\\12345678\\12345678\\12345678\\12345678\\12345678\\123");
    ck(strlen(c.dir) == 60 && trip(), "a folder of 60 characters");
    strcat(c.dir, "4");
    ck(!chs_text(&c, buf, CHS_BYTES), "a folder of 61");
    fill(1);
    strcpy(c.dir, "C:\\");
    ck(!chs_text(&c, buf, CHS_BYTES), "a root is not written");
    fill(1);
    strcpy(c.source, "D:\\MY DOS");
    ck(!chs_text(&c, buf, CHS_BYTES), "a source with a blank is not written");
    fill(1);
    strcpy(c.win[0].dir, "C:\\WIN\r\nX");
    ck(!chs_text(&c, buf, CHS_BYTES), "a folder with a line end is not written");

    refused();
    paths();

    memset(w, 0, sizeof(w));
    w[0].ver = WV_95;
    w[1].ver = WV_31;
    ck(chs_std_for(w, 2) && !chs_std_for(w, 1) && !chs_std_for(w, 0), "Windows 95 takes no 3.x driver");
    w[1].wfw = 1;
    ck(!chs_std_for(w, 2), "nor does Windows for Workgroups 3.11");
    w[1].wfw = 0;
    w[1].ver = WV_2X;
    ck(!chs_std_for(w, 2), "nor does Windows 2.x");
    {
        struct winst s1[1];

        memset(s1, 0, sizeof(s1));
        s1[0].ver = WV_31;
        ck(chs_std_state(s1, 0) == CHS_STD_NONE, "no Windows selected: the boxes' own line, grey");
        ck(chs_std_state(s1, 1) == CHS_STD_OPEN, "Windows 3.1: the boxes available");
        s1[0].wfw = 1;
        ck(chs_std_state(s1, 1) == CHS_STD_ONLY386, "Windows for Workgroups 3.11 alone: grey with the reason");
    }
    w[0] = w[1];
    ck(chs_same_kind(&w[0], &w[1]), "the same kind");
    w[0].mme = 1;
    ck(!chs_same_kind(&w[0], &w[1]), "the same version of another kind");

    ck(chs_ours("", 0) && chs_ours("RDCUSET", 7) && chs_ours("RDCUSET 1 ", 10), "our file, cut or empty too");
    ck(!chs_ours("RDCUSET my", 10) && !chs_ours("R", 1) && !chs_ours("[boot]\r\n", 8), "another file");
    chs_refusal(buf, "D:\\RDCUSET.INI", 1);
    ck(!strcmp(buf, "D:\\RDCUSET.INI is not a file of this Setup, so nothing was changed. Move or rename "
                    "that file, then run Setup again."), "the message for another file of that name");
    chs_refusal(buf, "D:\\RDCUSET.INI", 0);
    ck(!strcmp(buf, "Setup cannot write D:\\RDCUSET.INI, so nothing was changed. Check that the disk is not "
                    "full and that the file is not read-only."), "the message for a write that fails");

    printf("chstest: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
