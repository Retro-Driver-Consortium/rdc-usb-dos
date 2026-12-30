/*
 * rdculapf.h - what Setup asks a PC about its built-in pad (design record 0058, section 8):
 * the walk of the ACPI tables and the identifications through INT 15h C2h, over a read of
 * memory and a BIOS call that the program gives, so that tests/installer/lapftest.c runs
 * both on the build PC. rdcuscan.c includes it.
 */
#ifndef RDCULAPF_H
#define RDCULAPF_H

#include <string.h>
#include "rdcuedit.h"

/* len bytes, at most 512 and even, of physical memory at at: 1 where they were read */
typedef int (*lapf_read_fn)(unsigned long at, void *to, unsigned len);
/* INT 15h with ax and bx: 1 where the BIOS did it, out its BL, CL and DL */
typedef int (*lapf_point_fn)(unsigned ax, unsigned bx, unsigned char *out);

/* one byte below 1 MB through rd, -1 where it was not read */
static int lapf_byte(lapf_read_fn rd, unsigned long at)
{
    static unsigned char b[2];

    return rd(at & ~1UL, b, 2) ? b[(unsigned)at & 1] : -1;
}

/* the BIOS's mark of /I2CKBD:hhhh, as RDCULAP.SYS takes it (record 0061, section 2): the
   date at F000:FFF5 and, where an SMBIOS table lies below 1 MB, its type 0 structure */
static unsigned lapf_turn(lapf_read_fn rd, unsigned mark, unsigned long at, unsigned long end)
{
    for (; at < end; at++)
        mark = (((mark << 1) | (mark >> 15)) + (unsigned char)lapf_byte(rd, at)) & 0xFFFFu;
    return mark;
}

static unsigned lapf_mark(lapf_read_fn rd)
{
    unsigned long p, table = 0, end = 0, at, text;
    unsigned mark = lapf_turn(rd, 0, 0xFFFF5UL, 0xFFFFDUL), k, len;
    int sum, n;

    for (p = 0xF0000UL; p < 0x100000UL && !end; p += 16) {
        if (lapf_byte(rd, p) != '_' || lapf_byte(rd, p + 1) != 'S' ||
            lapf_byte(rd, p + 2) != 'M' || lapf_byte(rd, p + 3) != '_')
            continue;
        n = lapf_byte(rd, p + 5);
        if (n < 0x1E)
            continue;
        for (sum = 0, k = 0; k < (unsigned)n; k++)
            sum += lapf_byte(rd, p + k);
        if (sum & 0xFF)
            continue;
        for (table = 0, k = 4; k; k--)
            table = table << 8 | (unsigned char)lapf_byte(rd, p + 0x17 + k);
        len = (unsigned)lapf_byte(rd, p + 0x16) | (unsigned)lapf_byte(rd, p + 0x17) << 8;
        if (table >= 0x100000UL || table + len > 0x100000UL || len > 0xFFE0u)
            return mark;
        end = table + len;
    }
    for (at = table; at + 6 <= end; at = text) {
        n = lapf_byte(rd, at + 1);
        if (n < 4)
            break;
        for (text = at + n; text + 2 <= end; text++)
            if (!lapf_byte(rd, text) && !lapf_byte(rd, text + 1))
                break;
        if (text + 2 > end)
            break;
        text += 2;
        if (!lapf_byte(rd, at))
            return lapf_turn(rd, mark, at, text);
        if (lapf_byte(rd, at) == 127)
            break;
    }
    return mark;
}

#ifndef RDCU_WINSETUP
/* INT 16h with AH 0 or 1; for 1, 1 where a word waits (ZF clear). The word itself may be
   0000h, which Ctrl+Break leaves in the buffer, so it says nothing of that */
typedef int (*lapf_key_fn)(unsigned char ah, unsigned *ax);

static void lapf_drain(lapf_key_fn key)
{
    unsigned ax;
    int n;

    for (n = 0; n < 64 && key(1, &ax); n++)
        key(0, &ax);
}

/* 1 where the K key arrives within 15 seconds: tick the BIOS's count, 18.2 a second, left
   called with each second that is left */
static int lapf_letter(lapf_key_fn key, unsigned (*tick)(void), void (*left)(int seconds))
{
    unsigned last, now, ax, passed = 0;
    int shown = 0, s, got = 0;

    lapf_drain(key);
    last = tick();
    while (passed < 273 && !got) {
        s = 15 - (int)(passed * 10UL / 182);
        if (s != shown)
            left(shown = s);
        if (key(1, &ax)) {
            key(0, &ax);
            got = (ax & 0xDF) == 'K' || (ax >> 8 & 0xFF) == 0x25;
        }
        now = tick();
        if (now != last) {
            last = now;
            passed++;
        }
    }
    lapf_drain(key);
    return got;
}
#endif

static unsigned long le32(const unsigned char *p)
{
    return p[0] | (unsigned long)p[1] << 8 | (unsigned long)p[2] << 16 | (unsigned long)p[3] << 24;
}

/* an id counts only as a _HID's or a _CID's value, a _CID's package included: three bytes
   alone turn up in any table */
static int named_id(const unsigned char *b, unsigned i)
{
    unsigned k;

    for (k = 4; k <= 12 && k <= i; k++)
        if (!memcmp(b + i - k, "_HID", 4) || !memcmp(b + i - k, "_CID", 4))
            return 1;
    return 0;
}

/* what the AML of one table names, n bytes at at */
static unsigned aml_names(lapf_read_fn rd, unsigned long at, unsigned long n)
{
    static unsigned char b[544];
    /* EisaId's DWord: the prefix 0Ch, then the vendor's three letters packed */
    static const unsigned char vendor[3][2] = { { 0x4F, 0x2E }, { 0x16, 0x84 }, { 0x05, 0x90 } };
    unsigned r = 0, have = 0, got, i, k;

    if (n > 0x100000UL)
        n = 0x100000UL;
    while (n) {
        got = n > 512 ? 512 : (unsigned)n;
        if (!rd(at, b + have, (got + 1) & ~1U))
            break;
        at += got;
        n -= got;
        have += got;
        for (i = 0; i + 5 <= have; i++) {
            if (b[i] == 0x0C && b[i + 1] == 0x41 && b[i + 2] == 0xD0 && b[i + 3] == 0x0C &&
                b[i + 4] == 0x50)
                r |= SCAN_I2C;
            else if (i + 8 <= have &&
                     (!memcmp(b + i, "PNP0C50", 8) || !memcmp(b + i, "ACPI0C50", 8)))
                r |= SCAN_I2C;
            for (k = 0; k < 3; k++)
                if (b[i] == 0x0C && b[i + 1] == vendor[k][0] && b[i + 2] == vendor[k][1] &&
                    named_id(b, i))
                    r |= SCAN_PAD;
        }
        /* a name, and the one before an id, may stand across two reads */
        if (have > 24) {
            memmove(b, b + have - 24, 24);
            have = 24;
        }
    }
    return r;
}

/* the RSDP's address in the n paragraphs from segment seg, 0 where none: out its RSDT */
static unsigned long rsdp_in(lapf_read_fn rd, unsigned seg, unsigned n)
{
    static unsigned char b[20];
    unsigned long at = (unsigned long)seg << 4;
    unsigned i, k, sum;

    for (i = 0; i < n; i++, at += 16) {
        if (!rd(at, b, 8) || memcmp(b, "RSD PTR ", 8) || !rd(at, b, 20))
            continue;
        for (k = 0, sum = 0; k < 20; k++)
            sum += b[k];
        if (!(sum & 0xFF))
            return le32(b + 16);
    }
    return 0;
}

static unsigned lapf_tables(lapf_read_fn rd, unsigned ebda)
{
    static unsigned char head[44];
    static unsigned long entry[64];
    unsigned long rsdt, len, dsdt;
    unsigned r = 0, i, n;

    rsdt = ebda >= 0x8000U && ebda < 0xA000U ? rsdp_in(rd, ebda, 64) : 0;
    if (!rsdt)
        rsdt = rsdp_in(rd, 0xE000U, 0x2000U);
    if (!rsdt || !rd(rsdt, head, 36) || memcmp(head, "RSDT", 4))
        return 0;
    len = le32(head + 4);
    n = len < 36 ? 0 : len - 36 > sizeof(entry) ? 64 : (unsigned)(len - 36) / 4;
    if (!n || !rd(rsdt + 36, entry, n * 4))
        return 0;
    for (i = 0; i < n; i++) {
        if (!rd(entry[i], head, 44))
            continue;
        if (!memcmp(head, "SSDT", 4)) {
            len = le32(head + 4);
            if (len > 36)
                r |= aml_names(rd, entry[i] + 36, len - 36);
        } else if (!memcmp(head, "FACP", 4)) {
            dsdt = le32(head + 40);
            if (dsdt && rd(dsdt, head, 36) && !memcmp(head, "DSDT", 4) &&
                (len = le32(head + 4)) > 36)
                r |= aml_names(rd, dsdt + 36, len - 36);
        }
    }
    return r;
}

#ifndef RDCU_WINSETUP      /* SETUP.EXE asks nothing of the pad */
/* a PS/2 pad by the identification its maker answers; 0 for a mouse, and where the BIOS
   has no such calls */
static int lapf_pad(lapf_point_fn ask)
{
    unsigned char r[3];
    int i, ok, pad = 0;

    if (!ask(0xC205, 0x0300, r))        /* initialize, 3-byte packets */
        return 0;
    /* Synaptics: the identify query, resolution 0 four times and the status, whose second
       byte is 47h */
    for (i = 0, ok = 1; i < 4; i++)
        ok &= ask(0xC203, 0, r);
    if (ok && ask(0xC206, 0, r) && r[1] == 0x47)
        pad = 1;
    /* Elantech: scaling 1:1 three times and the status answers 3Ch 03h */
    if (!pad && ask(0xC200, 0, r)) {
        for (i = 0, ok = 1; i < 3; i++)
            ok &= ask(0xC206, 0x0100, r);
        if (ok && ask(0xC206, 0, r) && r[0] == 0x3C && r[1] == 3 && (r[2] == 0xC8 || !r[2]))
            pad = 1;
    }
    /* ALPS: scaling 2:1 three times and the status is the pad's signature, where a mouse
       told resolution 0 answers its status with 10h to 17h */
    if (!pad && ask(0xC203, 0, r)) {
        for (i = 0, ok = 1; i < 3; i++)
            ok &= ask(0xC206, 0x0200, r);
        if (ok && ask(0xC206, 0, r) && (r[1] == 2 || r[1] == 3) &&
            (r[0] == 0x22 || r[0] == 0x32 || r[0] == 0x33 || r[0] == 0x52 || r[0] == 0x53 ||
             r[0] == 0x60 || r[0] == 0x62 || r[0] == 0x63 || r[0] == 0x73))
            pad = 1;
    }
    ask(0xC201, 0, r);                  /* reset: as it was found */
    return pad;
}
#endif

#endif
