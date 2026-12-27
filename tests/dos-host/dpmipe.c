/* dpmipe.c - DPMIPE.EXE, for readrun.py --scenario dpmi --host hxpe: the
 * steps of dpmitst.c as a Win32 console program (a PE file), run by HX's PE
 * loader DPMILD32 above HDPMI32 (roadmap question 47, question 96). Same
 * arguments and the same marker lines as dpmitst.c, which describes them.
 *
 * Test code, not a driver of this project. Built with Open Watcom 2 as a
 * Win32 console program:
 *
 *     wcl386 -q -bt=nt -l=nt -fe=DPMIPE.EXE dpmipe.c
 *
 * A PE file has no int386: the interrupts and DPMI calls are inline
 * assembly, which the DPMI host reflects to real mode (INT 16h, INT 33h) or
 * answers (INT 31h), as it does for the DOS extenders' programs.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dos.h>


extern unsigned get_cs(void);
#pragma aux get_cs = "xor eax,eax" "mov ax,cs" value [eax] modify [eax];
extern unsigned get_ds(void);
#pragma aux get_ds = "xor eax,eax" "mov ax,ds" value [eax] modify [eax];
/* INT 16h function 0 */
extern unsigned bios_key(void);
#pragma aux bios_key = "xor eax,eax" "int 16h" "movzx eax,ax" value [eax] modify [eax];
/* INT 33h with AX = fn: AX BX CX DX stored at out[0..3]; ESI is kept on the stack across the call,
 * a mouse driver may change SI */
extern void m33call(unsigned fn, unsigned *out);
#pragma aux m33call = "push esi" "int 33h" "pop esi" "mov [esi],eax" "mov [esi+4],ebx" "mov [esi+8],ecx" "mov [esi+12],edx"     parm [eax] [esi] modify [eax ebx ecx edx];
/* DPMI 0400h: AX BX CX DX stored at out[0..3] */
extern void dpmi_ver(unsigned *out);
#pragma aux dpmi_ver = "mov eax,400h" "int 31h" "mov [esi],eax" "mov [esi+4],ebx" "mov [esi+8],ecx"     "mov [esi+12],edx" parm [esi] modify [eax ebx ecx edx];
/* DPMI 0204h and 0205h: the protected-mode vector n as selector:offset, in out[0] and out[1] */
extern void pm_getvect(unsigned n, unsigned *out);
#pragma aux pm_getvect = "mov eax,204h" "int 31h" "movzx ecx,cx" "mov [esi],ecx" "mov [esi+4],edx"     parm [ebx] [esi] modify [eax ebx ecx edx];
extern void pm_setvect(unsigned n, unsigned sel, unsigned off);
#pragma aux pm_setvect = "mov eax,205h" "int 31h" parm [ebx] [ecx] [edx] modify [eax ebx ecx edx];

#define TICKS   (*(volatile unsigned long *)0x46CUL)
#define KHEAD   (*(volatile unsigned short *)0x41AUL)
#define KTAIL   (*(volatile unsigned short *)0x41CUL)
#define FSIZE   (256UL * 1024UL)
#define CHUNK   32768U

static volatile unsigned long i09;
/* the old vector as jmp fword ptr reads it: offset, then selector */
static struct {
    unsigned off;
    unsigned short sel;
} old09;
static unsigned char h09[32];
static unsigned char buf[CHUNK], back[CHUNK];

/* The protected-mode INT 09h handler, built at run time (a PE file's code
 * has no interrupt entry of its own that chains on):
 *     push ds / push eax / mov ax,<ds> / mov ds,ax / inc dword [i09] / pop eax / pop ds
 *     jmp fword ptr cs:[old09]
 * The counter is written through DS; CS is readable, not writable. */
static void make_h09(void)
{
    unsigned char *p = h09;
    unsigned ads = (unsigned)&i09, aold = (unsigned)&old09;
    unsigned short ds = (unsigned short)get_ds();
    *p++ = 0x1E;
    *p++ = 0x50;
    *p++ = 0x66; *p++ = 0xB8; *p++ = (unsigned char)ds; *p++ = (unsigned char)(ds >> 8);
    *p++ = 0x8E; *p++ = 0xD8;
    *p++ = 0xFF; *p++ = 0x05;
    memcpy(p, &ads, 4); p += 4;
    *p++ = 0x58;
    *p++ = 0x1F;
    *p++ = 0x2E; *p++ = 0xFF; *p++ = 0x2D;
    memcpy(p, &aold, 4);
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
    return (unsigned short)bios_key();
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

struct regs {
    unsigned ax, bx, cx, dx;
};

static void m33(struct regs *r)
{
    unsigned out[4];
    m33call(r->ax, out);
    r->ax = out[0];
    r->bx = out[1];
    r->cx = out[2];
    r->dx = out[3];
}

int main(int argc, char **argv)
{
    struct regs r;
    unsigned dv[4], pv[2];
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

    dpmi_ver(dv);
    printf("DPMI START VER=%u.%02u FLAGS=%04X CPU=%u PIC=%02X%02X\n",
           (dv[0] >> 8) & 0xFF, dv[0] & 0xFF, dv[1] & 0xFFFF, dv[2] & 0xFF, (dv[3] >> 8) & 0xFF, dv[3] & 0xFF);

    pm_getvect(9, pv);
    old09.sel = (unsigned short)pv[0];
    old09.off = pv[1];
    make_h09();
    pm_setvect(9, get_cs(), (unsigned)h09);

    printf("K16 TYPE:\n");
    read_line(line, sizeof(line), 60);
    printf("K16 GOT=%s I09=%lu\n", line, i09);

    memset(&r, 0, sizeof(r));
    r.ax = 0;
    m33(&r);
    printf("M33 RESET AX=%04X BX=%04X\n", r.ax, r.bx);
    r.ax = 0x0B;
    m33(&r);
    mx = my = 0;
    click = held = 0;
    printf("M33 MOVE:\n");
    t0 = TICKS;
    while (TICKS - t0 < 30UL * 182UL / 10UL) {
        r.ax = 0x0B;
        m33(&r);
        mx += (short)r.cx;
        my += (short)r.dx;
        r.ax = 3;
        m33(&r);
        if (r.bx & 1)
            held = 1;
        else if (held) {
            click = 1;
            break;
        }
    }
    t0 = TICKS;
    while (TICKS - t0 < 18UL) {
    }
    r.ax = 0x0B;
    m33(&r);
    mx += (short)r.cx;
    my += (short)r.dx;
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
    r.ax = 0x0B;
    m33(&r);
    printf("SPIN KEYS=%s MX=%d MY=%d\n", line, (short)r.cx, (short)r.dx);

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

    pm_setvect(9, old09.sel, old09.off);
    printf("DPMI DONE I09=%lu\n", i09);
    return 0;
}
