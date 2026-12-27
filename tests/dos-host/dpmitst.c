/* dpmitst.c - DPMI4G.EXE and DPMI32A.EXE, for readrun.py --scenario dpmi:
 * a 32-bit program under a DOS extender reads a USB keyboard, mouse and stick
 * while the DOS driver serves them, and spends time in protected mode while
 * the driver's timer calls arrive (roadmap question 47).
 *
 * Test code, not a driver of this project. Built with Open Watcom 2 as a
 * 32-bit flat program, once for DOS/4GW and once bound to DOS/32A:
 *
 *     wcl386 -q -bt=dos -l=dos4g -fe=DPMI4G.EXE dpmitst.c
 *     wcl386 -q -bt=dos -l=dos32a -fe=DPMI32A.EXE dpmitst.c
 *
 * DPMITST D S: D the stick's drive letter, S the seconds of the spin. Each
 * step prints a marker the harness waits for, then its result on one line:
 *
 *   K16 TYPE:   a line read by INT 16h, the keys waited for in protected mode
 *               (the BIOS's buffer read through the BIOS data area)
 *   K16 GOT=... I09=n          n: the keyboard interrupts seen by this
 *               program's protected-mode INT 09h handler, which chains on
 *   M33 MOVE:   INT 33h reset, then motion (function 0Bh) and the buttons
 *               (function 03h) until the left button is pressed and let go
 *   PM SPIN:    S seconds in protected mode calling nothing, reading the
 *               BIOS's tick count; the keys and motion that came meanwhile
 *   FILE:       256 KB written to D:\DPMITST.BIN, read back and compared
 *   DPMI DONE
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dos.h>
#include <i86.h>

#define TICKS   (*(volatile unsigned long *)0x46CUL)
#define KHEAD   (*(volatile unsigned short *)0x41AUL)
#define KTAIL   (*(volatile unsigned short *)0x41CUL)
#define FSIZE   (256UL * 1024UL)
#define CHUNK   32768U

static volatile unsigned long i09;
static void (__interrupt __far *old09)(void);
static unsigned char buf[CHUNK], back[CHUNK];

static void __interrupt __far new09(void)
{
    i09++;
    _chain_intr(old09);
}

static unsigned char pat(unsigned long i)
{
    return (unsigned char)(i * 31UL + (i >> 11));
}

static int key_ready(void)
{
    return KHEAD != KTAIL;
}

static unsigned short key_read(void)
{
    union REGS r;
    r.w.ax = 0;
    int386(0x16, &r, &r);
    return r.w.ax;
}

/* keys up to Enter (or max-1 of them), waiting at most secs seconds in
   protected mode for each */
static int read_line(char *out, int max, int secs)
{
    int n = 0;
    for (;;) {
        unsigned long t0 = TICKS;
        unsigned short k;
        while (!key_ready()) {
            if (TICKS - t0 > (unsigned long)secs * 182UL / 10UL)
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

static void m33(union REGS *r)
{
    int386(0x33, r, r);
}

int main(int argc, char **argv)
{
    union REGS r;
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

    memset(&r, 0, sizeof(r));
    r.w.ax = 0x0400;
    int386(0x31, &r, &r);
    printf("DPMI START VER=%u.%02u FLAGS=%04X CPU=%u PIC=%02X%02X\n",
           r.h.ah, r.h.al, r.w.bx, r.h.cl, r.h.dh, r.h.dl);

    old09 = _dos_getvect(9);
    _dos_setvect(9, new09);

    printf("K16 TYPE:\n");
    read_line(line, sizeof(line), 60);
    printf("K16 GOT=%s I09=%lu\n", line, i09);

    memset(&r, 0, sizeof(r));
    r.w.ax = 0;
    m33(&r);
    printf("M33 RESET AX=%04X BX=%04X\n", r.w.ax, r.w.bx);
    r.w.ax = 0x0B;
    m33(&r);
    mx = my = 0;
    click = held = 0;
    printf("M33 MOVE:\n");
    t0 = TICKS;
    while (TICKS - t0 < 30UL * 182UL / 10UL) {
        r.w.ax = 0x0B;
        m33(&r);
        mx += (short)r.w.cx;
        my += (short)r.w.dx;
        r.w.ax = 3;
        m33(&r);
        if (r.w.bx & 1)
            held = 1;
        else if (held) {
            click = 1;
            break;
        }
    }
    t0 = TICKS;
    while (TICKS - t0 < 18UL) {
    }
    r.w.ax = 0x0B;
    m33(&r);
    mx += (short)r.w.cx;
    my += (short)r.w.dx;
    printf("M33 MX=%ld MY=%ld CLICK=%d\n", mx, my, click);

    printf("PM SPIN:\n");
    spins = 0;
    t0 = TICKS;
    while (TICKS - t0 < secs * 182UL / 10UL)
        spins++;
    printf("SPIN TICKS=%lu LOOPS=%lu I09=%lu\n", TICKS - t0, spins, i09);
    got = 0;
    while (key_ready() && got < (int)sizeof(line) - 1) {
        unsigned short k = key_read();
        if ((k & 0xFF) >= 32 && (k & 0xFF) < 127)
            line[got++] = (char)(k & 0xFF);
    }
    line[got] = 0;
    r.w.ax = 0x0B;
    m33(&r);
    printf("SPIN KEYS=%s MX=%d MY=%d\n", line, (short)r.w.cx, (short)r.w.dx);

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

    _dos_setvect(9, old09);
    printf("DPMI DONE I09=%lu\n", i09);
    return 0;
}
