/* rptmodel.c - INIT's proof lines worded by the image (src/dos/rdcurpt.c; design record
   0002, section 4.50).

   Written new in rdc-usb-dos; test code, not a driver of this project. Built for the
   build host with Open Watcom 2 and run by scripts\build.ps1 -Target src and build.sh; a
   failure stops the build. scripts in tests/dos-host/rptalter.py build altered copies of
   rdcurpt.c against it, each of which must fail.

   Each case gives the shell's facts (struct rdcu_report_io), the self-test's result and
   the shell's statistics, calls rp_report and compares the whole text and the answer with
   the lines the shell printed itself before the move, as its messages and number routines
   (rp_bcd, rp_hex, rp_dec, rp_us) made them, here written out in full. The class
   formatter is stood in for by the host's vsprintf, which reads the conversions the file
   uses (%lu, %lX, %X, %02X, %02lX, %04lX, %08lX, %s) alike. */
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include "rdcucpu.h"
#include "rdcutest.h"

static unsigned checks, failures;

int RdcuClUtFormatV(char *buf, int size, const char *fmt, va_list ap)
{
    char tmp[1024];
    int n = vsprintf(tmp, fmt, ap);
    if (size <= 0) return 0;
    if (n > size - 1) n = size - 1;
    memcpy(buf, tmp, (size_t)n);
    buf[n] = 0;
    return n;
}

int RdcuClUtFormat(char *buf, int size, const char *fmt, ...)
{
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = RdcuClUtFormatV(buf, size, fmt, ap);
    va_end(ap);
    return n;
}

#include "rdcuqdiv.c"
#include "rdcurpt.c"

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL: %s\n", what);
    }
}

static char text[2048];
static struct rdcu_report_io io;
static struct rdcu_test tr;
static struct rdcu_shell sh;
static struct rdcu_params prm;

/* a machine that passes: XMS 3.00 rev 3.95, 4096 KB at 00400000h, a counter of 500,000 kHz */
static void base(void)
{
    memset(&io, 0, sizeof(io));
    memset(&tr, 0, sizeof(tr));
    memset(&sh, 0, sizeof(sh));
    memset(&prm, 0, sizeof(prm));
    memset(text, 0x5A, sizeof(text));
    io.test_lin = (u32)&tr;
    io.text_lin = (u32)text;
    io.text_size = sizeof(text);
    io.xms_ver = 0x0300;
    io.xms_rev = 0x0395;
    io.emb_kb = 4096;
    io.emb_phys = 0x00400000UL;
    io.pd_phys = 0x0040F000UL;
    io.img = 261120;
    io.xview = 1;
    io.seg = 0x0A2B;
    io.res = 27776;
    tr.run = 0x3F;
    tr.pool_bytes = 1048576;
    tr.stack_used = 2048;
    tr.stack_lo = 0x1000;
    tr.stack_hi = 0x5000;
    sh.khz = 500000;
    sh.last[0] = 250000000UL;
    sh.last[1] = 1500000UL;
    prm.shell_lin = (u32)&sh;
    prm.flags = RDCU_PF_TSC;
}

#define L_XMS   "RDCUDOS: XMS driver version 3.00, revision 3.95\r\n"
#define L_BLK   "RDCUDOS: XMS block of 4096 KB locked at physical 00400000h; page directory at 0040F000h; " \
                "image 261120 bytes with BSS and stack\r\n"
#define L_TSC   "RDCUDOS: time stamp counter, 500000 kHz\r\n"
#define L_NOTSC "RDCUDOS: no time stamp counter: the PIT clock; the shell counts its calls and does not time them\r\n"
#define L_RAW0  "RDCUDOS: real mode: the raw switch, A20 was on\r\n"
#define L_PASS  "RDCUDOS: self-test passed: stack, data, BSS, 1048576 bytes of locked memory written and read " \
                "back, a second mapping, the clock, the shell's data\r\n"
#define L_XOK   "RDCUDOS: the XMS driver's view of the block holds the pattern\r\n"
#define L_SEG   "RDCUDOS: at segment 0A2Bh, resident 27776 bytes\r\n"
#define L_STK   "RDCUDOS: core stack used 2048 of 16384 bytes; calls: init 500000 us, self-test 3000 us\r\n"

static void is(u32 want_ret, const char *want, const char *what)
{
    char m[160];
    u32 r = rp_report(&io, &prm);
    sprintf(m, "%s: the answer %lu", what, (unsigned long)r);
    check(r == want_ret, m);
    sprintf(m, "%s: the text", what);
    check(strcmp(text, want) == 0, m);
    if (strcmp(text, want) != 0) printf("  got:  %s\n  want: %s\n", text, want);
}

int main(void)
{
    base();
    is(0, L_XMS L_BLK L_TSC L_RAW0 L_PASS L_XOK L_STK L_SEG, "1: passed, raw switch, A20 was on");
    base();
    io.a20 = 1;
    is(0, L_XMS L_BLK L_TSC "RDCUDOS: real mode: the raw switch, A20 turned on by XMS local enable and put back\r\n"
       L_PASS L_XOK L_STK L_SEG, "2: A20 by XMS local enable");
    base();
    io.a20 = 2;
    is(0, L_XMS L_BLK L_TSC "RDCUDOS: real mode: the raw switch, A20 turned on by port 92h and put back\r\n"
       L_PASS L_XOK L_STK L_SEG, "3: A20 by port 92h");
    base();
    io.vcpi = 1;
    io.vcpi_ver = 0x0100;
    io.a20 = 2;
    is(0, L_XMS L_BLK L_TSC "RDCUDOS: V86 mode, VCPI version 1.00: the VCPI switch\r\n"
       L_PASS L_XOK L_STK L_SEG, "4: the VCPI switch, A20 not said");
    /* no counter: the PIT clock's line, the calls in ticks */
    base();
    prm.flags = 0;
    sh.khz = 0;
    sh.last[0] = 1234;
    sh.last[1] = 56;
    is(0, L_XMS L_BLK L_NOTSC L_RAW0 L_PASS L_XOK
       "RDCUDOS: core stack used 2048 of 16384 bytes; calls: init 1234 ticks, self-test 56 ticks\r\n" L_SEG,
       "5: no counter: ticks");
    /* a call so long that its microseconds do not fit 32 bits: ticks (rp_us's EDX >= ECX) */
    base();
    sh.khz = 999;
    sh.last[0] = 0xFFFFFFFFUL;          /* * 1000: the high word 999, not below 999 */
    sh.last[1] = 4294967UL;
    is(0, L_XMS L_BLK "RDCUDOS: time stamp counter, 999 kHz\r\n" L_RAW0 L_PASS L_XOK
       "RDCUDOS: core stack used 2048 of 16384 bytes; calls: init 4294967295 ticks, self-test 4299266 us\r\n"
       L_SEG, "6: a quotient past 32 bits in ticks, one within in us");
    base();
    sh.khz = 1000;
    sh.last[0] = 0xFFFFFFFFUL;          /* * 1000: the high word 999, below 1000 */
    sh.last[1] = 0;
    is(0, L_XMS L_BLK "RDCUDOS: time stamp counter, 1000 kHz\r\n" L_RAW0 L_PASS L_XOK
       "RDCUDOS: core stack used 2048 of 16384 bytes; calls: init 4294967295 us, self-test 0 us\r\n"
       L_SEG, "7: a product past 32 bits whose quotient fits: us");
    base();
    sh.khz = 3;
    sh.last[0] = 12884902UL;            /* * 1000 = 3 * 2^32 + ...: the high word 3, not below 3 */
    sh.last[1] = 12884901UL;            /* * 1000 below 3 * 2^32: us */
    is(0, L_XMS L_BLK "RDCUDOS: time stamp counter, 3 kHz\r\n" L_RAW0 L_PASS L_XOK
       "RDCUDOS: core stack used 2048 of 16384 bytes; calls: init 12884902 ticks, self-test 4294967000 us\r\n"
       L_SEG, "8: the bound of the quotient, at the high word");
    /* the init entry failed: the lines end with it, an error line */
    base();
    io.init_ret = 0x8000000AUL;
    is(1, L_XMS L_BLK L_TSC "\1RDCUDOS: the init entry failed: 8000000A\r\n", "9: the init entry failed");
    /* the self-test failed, by its entry or its checks */
    base();
    tr.failed = 0x105;
    tr.run = 0x13F;
    is(1, L_XMS L_BLK L_TSC L_RAW0 "\1RDCUDOS: self-test FAILED: checks failed 05h of 3F\r\n" L_XOK L_STK L_SEG,
       "10: a check failed: two digits of each");
    base();
    io.test_ret = 0xFFFFFFFFUL;
    is(1, L_XMS L_BLK L_TSC L_RAW0 "\1RDCUDOS: self-test FAILED: checks failed 00h of 3F\r\n" L_XOK L_STK L_SEG,
       "11: the entry refused");
    base();
    io.xview = 0;
    is(1, L_XMS L_BLK L_TSC L_RAW0 L_PASS
       "\1RDCUDOS: the XMS driver's view of the block does NOT hold the pattern\r\n" L_STK L_SEG,
       "12: the XMS view does not hold the pattern");
    /* the versions' BCD digits: the major one digit, the minor two */
    base();
    io.xms_ver = 0x1209;
    io.xms_rev = 0x0007;
    io.vcpi = 1;
    io.vcpi_ver = 0x0A5F;
    is(0, "RDCUDOS: XMS driver version 2.09, revision 0.07\r\n" L_BLK L_TSC
       "RDCUDOS: V86 mode, VCPI version A.5F: the VCPI switch\r\n" L_PASS L_XOK L_STK L_SEG,
       "13: the BCD digits as rp_bcd shows them");
    /* small numbers padded as rp_hex pads them */
    base();
    io.emb_phys = 0x1000;
    io.pd_phys = 0;
    io.seg = 0x9F;
    io.res = 0;
    is(0, L_XMS "RDCUDOS: XMS block of 4096 KB locked at physical 00001000h; page directory at 00000000h; "
       "image 261120 bytes with BSS and stack\r\n" L_TSC L_RAW0 L_PASS L_XOK L_STK
       "RDCUDOS: at segment 009Fh, resident 0 bytes\r\n", "14: the hexadecimal widths");
    /* a buffer shorter than the text: cut, ended with a zero, nothing written past it */
    base();
    io.text_size = 40;
    rp_report(&io, &prm);
    check(strlen(text) == 39 && memcmp(text, L_XMS, 39) == 0 && (u8)text[40] == 0x5A,
          "15: the text cut at the buffer's end");

    printf("rptmodel: %u checks, %u failed\n", checks, failures);
    return failures ? 1 : 0;
}
