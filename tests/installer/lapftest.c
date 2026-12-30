/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * lapftest.c - what Setup asks a PC about its built-in pad (src/installer/rdculapf.h, design
 * record 0058, section 8), on the build PC: the ACPI walk over tables of this test's own,
 * and the identifications through INT 15h C2h over a model of the BIOS and its pad. No
 * guest has a pad that answers the latter, so this is their test.
 *
 *   wcl386 -bt=nt -l=nt -Isrc/installer tests/installer/lapftest.c
 */
#include <stdio.h>
#include <string.h>
#include "rdculapf.h"

static int checks, failed;

static void ck(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failed++;
        printf("FAIL: %s\n", what);
    }
}

/* ---------------------------------------------------------------- the memory */

#define LOW   0x9F000UL         /* the extended BIOS data area */
#define ROM   0xF0000UL
#define HIGH  0x7FE0000UL
static unsigned char low[1024], rom[1024], high[8192];
static int reads_bad;           /* a read over 512 bytes, or of an odd number */

static int rd(unsigned long at, void *to, unsigned len)
{
    unsigned char *m = NULL;
    unsigned long base = 0, size = 0;

    if (len > 512 || (len & 1))
        reads_bad = 1;
    if (at >= HIGH)
        m = high, base = HIGH, size = sizeof(high);
    else if (at >= ROM)
        m = rom, base = ROM, size = sizeof(rom);
    else if (at >= LOW)
        m = low, base = LOW, size = sizeof(low);
    memset(to, 0, len);
    if (m && at - base < size)
        memcpy(to, m + (at - base), at - base + len <= size ? len : (unsigned)(size - (at - base)));
    return 1;
}

static void le32_put(unsigned char *p, unsigned long v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}

static void rsdp(unsigned char *p, unsigned long rsdt)
{
    unsigned i, sum = 0;

    memcpy(p, "RSD PTR ", 8);
    le32_put(p + 16, rsdt);
    p[8] = 0;
    for (i = 0; i < 20; i++)
        sum += p[i];
    p[8] = (unsigned char)(0x100 - (sum & 0xFF));
}

/* RSDT at HIGH with a FACP at +100h, its DSDT at +400h, and an SSDT at +1000h: the AML of
   each table is n bytes */
static void tables(const void *dsdt, unsigned nd, const void *ssdt, unsigned ns)
{
    memset(low, 0, sizeof(low));
    memset(rom, 0, sizeof(rom));
    memset(high, 0, sizeof(high));
    rsdp(rom + 0x40, HIGH);
    memcpy(high, "RSDT", 4);
    le32_put(high + 4, 36 + 8);
    le32_put(high + 36, HIGH + 0x100);
    le32_put(high + 40, HIGH + 0x1000);
    memcpy(high + 0x100, "FACP", 4);
    le32_put(high + 0x100 + 40, HIGH + 0x400);
    memcpy(high + 0x400, "DSDT", 4);
    le32_put(high + 0x404, 36 + nd);
    memcpy(high + 0x424, dsdt, nd);
    memcpy(high + 0x1000, "SSDT", 4);
    le32_put(high + 0x1004, 36 + ns);
    memcpy(high + 0x1024, ssdt, ns);
}

/* 1 where an item of n bytes is found at every place of a table of len bytes, its last
   among them */
static int everywhere(const void *item, unsigned n, unsigned len, unsigned want, int in_ssdt)
{
    static unsigned char aml[2048];
    unsigned at;

    for (at = 0; at + n <= len; at++) {
        memset(aml, 'x', len);
        memcpy(aml + at, item, n);
        if (in_ssdt)
            tables("x", 1, aml, len);
        else
            tables(aml, len, "x", 1);
        if (lapf_tables(rd, 0) != want) {
            printf("  not at %u of %u\n", at, len);
            return 0;
        }
    }
    return 1;
}

static void walk(void)
{
    static const unsigned char pad[] = "_HID\x0C\x4F\x2E\x06\x00";
    static const unsigned char cid[] = "_CID\x12\x0B\x02\x0C\x16\x84\x00\x01";
    static const unsigned char i2c[] = "\x0C\x41\xD0\x0C\x50";
    static const unsigned char bare[] = "xxxxxxxxxxxx\x0C\x4F\x2E\x06\x00";

    tables("x", 1, "x", 1);
    ck(lapf_tables(rd, 0) == 0, "tables that name neither");
    ck(everywhere(pad, 9, 40, SCAN_PAD, 1), "a pad's id anywhere in a short table, at its end too");
    ck(everywhere(pad, 9, 1100, SCAN_PAD, 0), "and across the reads of a long one");
    ck(everywhere(cid, 12, 1100, SCAN_PAD, 1), "an id in a _CID's package");
    ck(everywhere(i2c, 5, 40, SCAN_I2C, 1), "an I2C HID device by its id's number, at the end too");
    ck(everywhere(i2c, 5, 600, SCAN_I2C, 0), "and across two reads");
    ck(everywhere("PNP0C50", 8, 600, SCAN_I2C, 1), "by its name PNP0C50");
    ck(everywhere("ACPI0C50", 9, 600, SCAN_I2C, 0), "by its name ACPI0C50");
    tables("x", 1, bare, sizeof(bare) - 1);
    ck(lapf_tables(rd, 0) == 0, "three bytes alone are no pad's id");
    tables(pad, 9, i2c, 5);
    ck(lapf_tables(rd, 0) == (SCAN_PAD | SCAN_I2C), "both tables are read");
    rom[0x40 + 8]++;
    ck(lapf_tables(rd, 0) == 0, "an RSDP with a bad sum is none");
    tables(pad, 9, "x", 1);
    memcpy(low + 32, rom + 0x40, 20);
    memset(rom, 0, sizeof(rom));
    ck(lapf_tables(rd, (unsigned)(LOW >> 4)) == SCAN_PAD, "the RSDP in the extended data area");
    ck(!reads_bad, "no read over 512 bytes, and none of an odd number");
}

/* ---------------------------------------------------------------- the pad */

enum { P_NONE_AT_ALL, P_MOUSE, P_SYNAPTICS, P_ELAN, P_ALPS };
static int kind, res, scale, calls, last;

static int ask(unsigned ax, unsigned bx, unsigned char *out)
{
    static int run_res, run_one, run_two;

    calls++;
    last = ax;
    out[0] = out[1] = out[2] = 0;
    if (kind == P_NONE_AT_ALL)
        return 0;
    if (ax == 0xC205 || ax == 0xC200 || ax == 0xC201) {
        run_res = run_one = run_two = 0;
        res = 2;
        scale = 1;
        return 1;
    }
    if (ax == 0xC203) {
        res = bx >> 8;
        run_res++;
        run_one = run_two = 0;
        return 1;
    }
    if (ax == 0xC206 && (bx >> 8) == 1) {
        scale = 1;
        run_one++;
        run_res = run_two = 0;
        return 1;
    }
    if (ax == 0xC206 && (bx >> 8) == 2) {
        scale = 2;
        run_two++;
        run_res = run_one = 0;
        return 1;
    }
    if (ax != 0xC206)
        return 0;
    /* the status: what a mouse says, unless the pad has heard its knock */
    out[0] = (unsigned char)(scale == 2 ? 0x10 : 0);
    out[1] = (unsigned char)res;
    out[2] = 100;
    if (kind == P_SYNAPTICS && run_res >= 4)
        out[0] = 2, out[1] = 0x47, out[2] = 0x17;
    if (kind == P_ELAN && run_one >= 3)
        out[0] = 0x3C, out[1] = 3, out[2] = 0xC8;
    if (kind == P_ALPS && run_two >= 3)
        out[0] = 0x73, out[1] = 2, out[2] = 0x0A;
    run_res = run_one = run_two = 0;
    return 1;
}

static int pad_of(int k)
{
    kind = k;
    calls = 0;
    res = 2;
    scale = 1;
    return lapf_pad(ask);
}

static void ident(void)
{
    ck(!pad_of(P_NONE_AT_ALL) && calls == 1, "a BIOS without the calls is asked once");
    ck(!pad_of(P_MOUSE) && last == 0xC201, "a mouse is no pad, and is reset");
    ck(pad_of(P_SYNAPTICS) == 1 && last == 0xC201, "a Synaptics pad");
    ck(pad_of(P_ELAN) == 1 && last == 0xC201, "an Elantech pad");
    ck(pad_of(P_ALPS) == 1 && last == 0xC201, "an ALPS pad");
}

/* ---------------------------------------------------------------- the BIOS's mark */

static unsigned char bios[0x10000];

static int rd_bios(unsigned long at, void *to, unsigned len)
{
    if (len > 512 || (len & 1))
        reads_bad = 1;
    memset(to, 0, len);
    if (at >= ROM && at - ROM < sizeof(bios))
        memcpy(to, bios + (at - ROM),
               at - ROM + len <= sizeof(bios) ? len : (unsigned)(sizeof(bios) - (at - ROM)));
    return 1;
}

/* the record's words: turned left by a bit, the byte added */
static unsigned fold(unsigned m, const void *p, unsigned n)
{
    const unsigned char *b = p;

    while (n--)
        m = (((m << 1) | (m >> 15)) + *b++) & 0xFFFFu;
    return m;
}

/* an entry point at F000:at for a table of len bytes at F000:table */
static void smbios(unsigned at, unsigned table, unsigned len)
{
    unsigned i, sum = 0;
    unsigned char *p = bios + at;

    memset(p, 0, 31);
    memcpy(p, "_SM_", 4);
    p[5] = 31;
    p[0x16] = (unsigned char)len;
    p[0x17] = (unsigned char)(len >> 8);
    le32_put(p + 0x18, ROM + table);
    for (i = 0; i < 31; i++)
        sum += p[i];
    p[4] = (unsigned char)(0x100 - (sum & 0xFF));
}

static void mark(void)
{
    static const char date[8] = { '0', '4', '/', '0', '1', '/', '1', '4' };
    static const char other[] = { 1, 8, 1, 0, 1, 2, 3, 4, 'M', 'a', 'k', 'e', 'r', 0, 0 };
    static const char type0[] = { 0, 9, 0, 0, 1, 2, 0, (char)0xE8, 3, 'F', 'i', 'r', 'm', 0,
                                  '1', '.', '2', 0, 0 };
    unsigned only = fold(0, date, 8), both = fold(only, type0, sizeof(type0));
    unsigned table = 0x1000, len = sizeof(other) + sizeof(type0);

    memset(bios, 0, sizeof(bios));
    memcpy(bios + 0xFFF5, date, 8);
    ck(lapf_mark(rd_bios) == only, "mark: the date alone where there is no table");
    memcpy(bios + table, other, sizeof(other));
    memcpy(bios + table + sizeof(other), type0, sizeof(type0));
    smbios(0x5A30, table, len);
    ck(lapf_mark(rd_bios) == both && both != only,
       "mark: the date and the type 0 structure, strings and both zeros");
    bios[table + sizeof(other) + sizeof(type0) - 4]++;
    ck(lapf_mark(rd_bios) != both, "mark: a BIOS version changes it");
    bios[table + sizeof(other) + sizeof(type0) - 4]--;
    bios[0x5A30 + 4]++;
    ck(lapf_mark(rd_bios) == only, "mark: an entry point with a wrong sum is none");
    smbios(0x5A30, table, len);
    bios[0x5A30 + 0x1A] = 0x20;
    bios[0x5A30 + 4] = (unsigned char)(bios[0x5A30 + 4] - 0x11);
    ck(lapf_mark(rd_bios) == only, "mark: a table above 1 MB is not read");
    smbios(0x5A30, table, len - 1);
    ck(lapf_mark(rd_bios) == only, "mark: a structure cut by the table's end is none");
    smbios(0x5A30, table, len);
    bios[table] = 127;
    ck(lapf_mark(rd_bios) == only, "mark: nothing after the table's last structure");
    ck(!reads_bad, "mark: every read is even and at most 512 bytes");
}

/* ---------------------------------------------------------------- the key asked for */

static unsigned kbuf[8], kn, kat, ticks_now, seconds_said;

static int key_model(unsigned char ah, unsigned *ax)
{
    if (kat >= kn) {
        *ax = 0;
        return !ah;
    }
    *ax = kbuf[kat];
    if (!ah)
        kat++;
    return 1;
}

/* the buffer is emptied first, so the words arrive after the first looks at the clock */
static unsigned arrive[8], na;
static unsigned tick_model(void)
{
    if (++ticks_now == 3) {
        memcpy(kbuf, arrive, sizeof(kbuf));
        kn = na;
        kat = 0;
    }
    return ticks_now;
}

static void left_model(int s)
{
    (void)s;
    seconds_said++;
}

static int press(unsigned a, unsigned b)
{
    arrive[0] = a;
    arrive[1] = b;
    na = b != 0xFFFF ? 2 : 1;
    kn = kat = ticks_now = seconds_said = 0;
    return lapf_letter(key_model, tick_model, left_model);
}

static void letter(void)
{
    ck(press(0x256B, 0xFFFF), "key: k");
    ck(press(0x254B, 0xFFFF), "key: K");
    ck(press(0x2500, 0xFFFF), "key: the K key's place with another letter");
    ck(press(0x006B, 0xFFFF), "key: the letter from no key");
    ck(!press(0x1C0D, 0x011B) && seconds_said == 15, "key: Enter and Esc are not it, 15 seconds");
    ck(press(0x0000, 0x256B), "key: K behind Ctrl+Break's empty word");
    kbuf[0] = 0x256B;
    kn = 1;
    kat = ticks_now = 0;
    na = 0;
    ck(!lapf_letter(key_model, tick_model, left_model), "key: one typed before is not taken");
}

int main(void)
{
    walk();
    ident();
    mark();
    letter();
    printf("lapftest: %d checks, %d failed\n", checks, failed);
    return failed != 0;
}
