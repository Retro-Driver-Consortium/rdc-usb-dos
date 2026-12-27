/* dpmidj.c - DPMIDJ.EXE, for readrun.py --scenario dpmi --host djgpp: the
 * steps of dpmitst.c as a DJGPP program, so that DJGPP's own stub loads
 * CWSDPMI (roadmap question 47, question 96). Same arguments and the same
 * marker lines as dpmitst.c, which describes them.
 *
 * Test code, not a driver of this project. Built with DJGPP's gcc, inside a
 * DOS guest (nothing of DJGPP runs on the build host):
 *
 *     gcc -O2 -o dpmidj.exe dpmidj.c
 *
 * The program carries DJGPP's stub, which looks for CWSDPMI.EXE in the
 * program's directory and on the PATH and loads it for the run when no DPMI
 * host is present; nothing is made resident first.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dos.h>
#include <dpmi.h>
#include <go32.h>
#include <sys/farptr.h>

#define TICKS()   _farpeekl(_dos_ds, 0x46CUL)
#define KHEAD()   _farpeekw(_dos_ds, 0x41AUL)
#define KTAIL()   _farpeekw(_dos_ds, 0x41CUL)
#define FSIZE     (256UL * 1024UL)
#define CHUNK     32768U

static volatile unsigned long i09;
static unsigned char buf[CHUNK], back[CHUNK];

/* chained in front of the old handler: counts, and the host goes on to it */
static void new09(void)
{
    i09++;
}
static void new09_end(void)
{
}

static unsigned char pat(unsigned long i)
{
    return (unsigned char)(i * 31UL + (i >> 11));
}

static int key_ready(void)
{
    return KHEAD() != KTAIL();
}

static unsigned short key_read(void)
{
    __dpmi_regs r;
    memset(&r, 0, sizeof(r));
    r.x.ax = 0;
    __dpmi_int(0x16, &r);
    return r.x.ax;
}

static int read_line(char *out, int max, int secs)
{
    int n = 0;
    for (;;) {
        unsigned long t0 = TICKS();
        unsigned short k;
        while (!key_ready()) {
            if (TICKS() - t0 > (unsigned long)secs * 182UL / 10UL)
                goto end;
        }
        k = key_read();
        if ((k & 0xFF) == 13)
            break;
        if (n < max - 1 && (k & 0xFF) >= 32 && (k & 0xFF) < 127)
            out[n++] = (char)(k & 0xFF);
    }
end:
    out[n] = 0;
    return n;
}

static void m33(__dpmi_regs *r)
{
    __dpmi_int(0x33, r);
}

int main(int argc, char **argv)
{
    __dpmi_regs r;
    __dpmi_version_ret v;
    _go32_dpmi_seginfo si, old;
    char drive, line[64], name[20];
    unsigned long secs, t0, spins, i, w, rd, bad;
    long mx, my;
    int click, held, got;
    FILE *f;

    if (argc < 3) {
        printf("DPMITST D S\n");
        return 1;
    }
    drive = argv[1][0];
    secs = strtoul(argv[2], NULL, 10);
    setvbuf(stdout, NULL, _IONBF, 0);

    __dpmi_get_version(&v);
    printf("DPMI START VER=%u.%02u FLAGS=%04X CPU=%u PIC=%02X%02X\n",
           v.major, v.minor, v.flags, v.cpu, v.master_pic, v.slave_pic);

    _go32_dpmi_get_protected_mode_interrupt_vector(9, &old);
    _go32_dpmi_lock_data((void *)&i09, sizeof(i09));
    _go32_dpmi_lock_code(new09, (unsigned long)new09_end - (unsigned long)new09);
    si.pm_offset = (unsigned long)new09;
    si.pm_selector = _my_cs();
    _go32_dpmi_chain_protected_mode_interrupt_vector(9, &si);

    printf("K16 TYPE:\n");
    read_line(line, sizeof(line), 60);
    printf("K16 GOT=%s I09=%lu\n", line, i09);

    memset(&r, 0, sizeof(r));
    r.x.ax = 0;
    m33(&r);
    printf("M33 RESET AX=%04X BX=%04X\n", r.x.ax, r.x.bx);
    r.x.ax = 0x0B;
    m33(&r);
    mx = my = 0;
    click = held = 0;
    printf("M33 MOVE:\n");
    t0 = TICKS();
    while (TICKS() - t0 < 30UL * 182UL / 10UL) {
        r.x.ax = 0x0B;
        m33(&r);
        mx += (short)r.x.cx;
        my += (short)r.x.dx;
        r.x.ax = 3;
        m33(&r);
        if (r.x.bx & 1)
            held = 1;
        else if (held) {
            click = 1;
            break;
        }
    }
    t0 = TICKS();
    while (TICKS() - t0 < 18UL) {
    }
    r.x.ax = 0x0B;
    m33(&r);
    mx += (short)r.x.cx;
    my += (short)r.x.dx;
    printf("M33 MX=%ld MY=%ld CLICK=%d\n", mx, my, click);

    printf("PM SPIN:\n");
    spins = 0;
    t0 = TICKS();
    while (TICKS() - t0 < secs * 182UL / 10UL)
        spins++;
    printf("SPIN TICKS=%lu LOOPS=%lu I09=%lu\n", TICKS() - t0, spins, i09);
    got = 0;
    while (key_ready() && got < (int)sizeof(line) - 1) {
        unsigned short k = key_read();
        if ((k & 0xFF) >= 32 && (k & 0xFF) < 127)
            line[got++] = (char)(k & 0xFF);
    }
    line[got] = 0;
    r.x.ax = 0x0B;
    m33(&r);
    printf("SPIN KEYS=%s MX=%d MY=%d\n", line, (short)r.x.cx, (short)r.x.dx);

    printf("FILE:\n");
    sprintf(name, "%c:\\DPMITST.BIN", drive);
    w = rd = bad = 0;
    f = fopen(name, "wb");
    if (f != NULL) {
        for (i = 0; i < FSIZE; i += CHUNK) {
            unsigned j;
            for (j = 0; j < CHUNK; j++)
                buf[j] = pat(i + j);
            w += fwrite(buf, 1, CHUNK, f);
        }
        if (fclose(f) != 0)
            w = 0;
    }
    f = fopen(name, "rb");
    if (f != NULL) {
        for (i = 0; i < FSIZE; i += CHUNK) {
            unsigned j, n = fread(back, 1, CHUNK, f);
            rd += n;
            for (j = 0; j < n; j++)
                if (back[j] != pat(i + j))
                    bad++;
        }
        fclose(f);
    }
    printf("FILE W=%lu R=%lu CMP=%s\n", w, rd, (w == FSIZE && rd == FSIZE && bad == 0) ? "OK" : "BAD");

    _go32_dpmi_set_protected_mode_interrupt_vector(9, &old);
    printf("DPMI DONE I09=%lu\n", i09);
    return 0;
}
