/* rdculxf.c - the DOS tool's text of RDCU_FN_LOGX's answer (rdculxf.h; design
   record 0007, section 16; design record 0012, section 7).

   Written new in rdc-usb-dos. The image is rdc-usb-core's export (its
   rdcuhost.h, RdcuLogExport): a header, a directory of entries, the
   sections, every number a little-endian 32-bit word read from its bytes,
   so that the text is the same where int is 16 bits and where it is 32.
   Every offset and size is held to the bytes the call returned before a
   byte of it is read. The export's counts are rdcuhost.h's RDCU_LOGC_*
   words, in their order. The texts are drafts (AGENTS.md: the maintainers'
   wording). */
#include <stdio.h>
#include <string.h>
#include "rdcuapi.h"
#include "rdculxf.h"

#define LX_ENTRY_MIN    44UL    /* the entry's words a reader takes, through Units */
#define LX_ENTRIES_MAX  130UL   /* the export's directory at most (rdc-usb-core's record 0037) */

static unsigned long lx32(const unsigned char *b, unsigned long off)
{
    return (unsigned long)b[(unsigned)off] | ((unsigned long)b[(unsigned)off + 1] << 8) |
           ((unsigned long)b[(unsigned)off + 2] << 16) | ((unsigned long)b[(unsigned)off + 3] << 24);
}

static void lx_put(lx_out out, void *ctx, const char *s)
{
    out(ctx, s, (unsigned)strlen(s));
}

/* a text section's lines, LF ends made CR LF; a last line with no LF ended */
static void lx_lines(const unsigned char *p, unsigned long n, lx_out out, void *ctx)
{
    unsigned long i, start = 0;
    for (i = 0; i < n; i++) {
        if (p[(unsigned)i] == '\n' || p[(unsigned)i] == '\r') {
            if (p[(unsigned)i] == '\n') {
                out(ctx, (const char *)p + (unsigned)start, (unsigned)(i - start));
                out(ctx, "\r\n", 2);
            } else if (i > start) {
                out(ctx, (const char *)p + (unsigned)start, (unsigned)(i - start));
            }
            start = i + 1;
        }
    }
    if (start < n) {
        out(ctx, (const char *)p + (unsigned)start, (unsigned)(n - start));
        out(ctx, "\r\n", 2);
    }
}

int lx_show(const unsigned char *img, unsigned long n, lx_out out, void *ctx)
{
    char t[256];                        /* the counts line with seven words of ten digits */
    unsigned long entries, at, eb, e, kind, flags, off, bytes, total;
    int bad = 0;

    if (n < RDCU_LOGX_MIN || lx32(img, 0) != RDCU_LOGX_MAGIC) {
        lx_put(out, ctx, "The log's export did not begin with its header.\r\n");
        return 1;
    }
    total = lx32(img, 4UL * RDCU_LOGX_H_TOTAL);
    entries = lx32(img, 4UL * RDCU_LOGX_H_ENTRIES);
    at = lx32(img, 4UL * RDCU_LOGX_H_AT);
    eb = lx32(img, 4UL * RDCU_LOGX_H_ENTRY);
    flags = lx32(img, 4UL * RDCU_LOGX_H_FLAGS);
    /* the header alone: no directory follows, whatever its count says */
    if (flags & RDCU_LOGX_F_HEADER_ONLY) {
        sprintf(t, "The driver's log export: its header alone; a whole answer needs %lu bytes\r\n",
                lx32(img, 4UL * RDCU_LOGX_H_NEEDED));
        lx_put(out, ctx, t);
        return 0;
    }
    if (total > n || eb < LX_ENTRY_MIN || entries > LX_ENTRIES_MAX || at < RDCU_LOGX_MIN || at > total ||
        (total - at) / eb < entries) {
        lx_put(out, ctx, "The log's export has a header that does not hold.\r\n");
        return 1;
    }
    sprintf(t, "The driver's log export: %lu bytes, %lu sections%s\r\n", total, entries,
            (flags & RDCU_LOGX_F_CUT) ? ", shortened to fit" : "");
    lx_put(out, ctx, t);
    for (e = 0; e < entries; e++) {
        unsigned long d = at + e * eb;
        kind = lx32(img, d + 4UL * RDCU_LOGX_E_KIND);
        off = lx32(img, d + 4UL * RDCU_LOGX_E_OFFSET);
        bytes = lx32(img, d + 4UL * RDCU_LOGX_E_BYTES);
        if (bytes != 0 && (off > total || total - off < bytes)) {
            sprintf(t, "Section %lu lies outside the export.\r\n", e);
            lx_put(out, ctx, t);
            bad = 1;
            continue;
        }
        if (kind == RDCU_LOGX_K_TEXT && bytes == 0) {
            lx_put(out, ctx, "No log lines.\r\n");
        } else if (kind == RDCU_LOGX_K_TEXT) {
            sprintf(t, "Log lines %lu to %lu", lx32(img, d + 4UL * RDCU_LOGX_E_FIRST),
                    lx32(img, d + 4UL * RDCU_LOGX_E_NEXT) - 1UL);
            lx_put(out, ctx, t);
            if (lx32(img, d + 4UL * RDCU_LOGX_E_LOST) != 0) {
                sprintf(t, ", %lu lost before them", lx32(img, d + 4UL * RDCU_LOGX_E_LOST));
                lx_put(out, ctx, t);
            }
            lx_put(out, ctx, ":\r\n");
            lx_lines(img + (unsigned)off, bytes, out, ctx);
        } else if (kind == RDCU_LOGX_K_COUNTS && bytes >= 28) {
            sprintf(t, "Ring %lu bytes, %lu records accepted; refused: %lu too long, %lu busy, %lu before the ring;"
                    " given up %lu; cleared %lu\r\n", lx32(img, off), lx32(img, off + 4), lx32(img, off + 8),
                    lx32(img, off + 12), lx32(img, off + 16), lx32(img, off + 20), lx32(img, off + 24));
            lx_put(out, ctx, t);
        } else {
            sprintf(t, "Section of kind %lu: %lu bytes, not shown\r\n", kind, bytes);
            lx_put(out, ctx, t);
        }
    }
    return bad;
}
