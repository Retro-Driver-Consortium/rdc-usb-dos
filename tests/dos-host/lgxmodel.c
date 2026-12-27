/* lgxmodel.c - the host test of RDCUCORE.BIN's log on rdc-usb-core's text ring
   and export (src/dos/rdculgx.c; design record 0007, section 16), linked with
   rdc-usb-core's own src/common/usblogx.c and usblogw.c in their seam form, as
   the image links them.

   Written new in rdc-usb-dos; test code, not a driver of this project.

   What it holds: nothing read before the first character; the ring given at
   the first character; each line put once at its LF, the CR before it left
   out, a line still being written not read; RDCU_FN_LOG's read of the oldest
   whole lines that fit; a line longer than the gathering buffer put in two
   records; RDCU_FN_LOGX's image newest, from a cursor of an earlier answer
   and from the oldest, its text section and the export's counts word for
   word; the header alone in 64 bytes with the whole answer's size; a buffer
   below the header and a mode not listed refused as the core refuses them,
   nothing written.

   Built for the build host by Open Watcom 2's wcl386 (scripts/build.ps1 and
   build.sh). Exit 0 when every check passes. */
#include <stdio.h>
#include <string.h>
#include "rdcuhost.h"
#include "rdculgx.h"

void rdcu_log_keep(char c);

static unsigned checks, failures;
static RDCU_U32 clock_ms = 500;

static void check(const char *what, int ok)
{
    checks++;
    if (!ok) {
        failures++;
        printf("lgxmodel: FAIL %s\n", what);
    }
}

/* the two services usblogx.c calls that rdculgx.c does not define: one
   thread, so the exchange is a plain one */
RDCU_U32 RdcuSvcAtomicXchg(volatile RDCU_U32 *p, RDCU_U32 value)
{
    RDCU_U32 old = *p;
    *p = value;
    return old;
}

RDCU_U32 RdcuSvcClockMs(void)
{
    return clock_ms;
}

static void keep(const char *s)
{
    while (*s) rdcu_log_keep(*s++);
}

static unsigned long w32(const unsigned char *b, unsigned long off)
{
    return (unsigned long)b[off] | ((unsigned long)b[off + 1] << 8) | ((unsigned long)b[off + 2] << 16) |
           ((unsigned long)b[off + 3] << 24);
}

/* entry e's word w of the image at b */
static unsigned long ent(const unsigned char *b, unsigned long e, unsigned long w)
{
    return w32(b, w32(b, 4 * RDCU_LOGH_ENTRIES_AT) + e * w32(b, 4 * RDCU_LOGH_ENTRY_BYTES) + 4 * w);
}

static int text_is(const unsigned char *b, unsigned long e, const char *s)
{
    unsigned long n = (unsigned long)strlen(s);
    return ent(b, e, RDCU_LOGE_KIND) == RDCU_LOG_KIND_TEXT && ent(b, e, RDCU_LOGE_BYTES) == n &&
           memcmp(b + ent(b, e, RDCU_LOGE_OFFSET), s, n) == 0;
}

static unsigned char img[20000];
static char out[20000];

int main(void)
{
    unsigned long got, n, whole, epoch, next, i;
    char lng[301];
    int r;

    check("nothing read before the first character", rdcu_lgx_read(out, sizeof(out)) == 0);
    keep("core: one\r\n");
    keep("dos: two\r\n");
    keep("par");
    n = rdcu_lgx_read(out, sizeof(out));
    check("the whole lines, each once, no CR, not the line being written",
          n == 19 && memcmp(out, "core: one\ndos: two\n", 19) == 0);
    check("the oldest whole lines that fit", rdcu_lgx_read(out, 12) == 10 && memcmp(out, "core: one\n", 10) == 0);
    check("no buffer, nothing", rdcu_lgx_read(RDCU_NULL, 100) == 0 && rdcu_lgx_read(out, 0) == 0);

    memset(img, 0xA5, sizeof(img));
    r = rdcu_lgx_export(RDCU_LOG_NEWEST, 0, 0, img, sizeof(img), &got);
    check("the export newest: answered", r == RDCU_LGX_OK && got == w32(img, 4 * RDCU_LOGH_TOTAL_BYTES));
    check("its magic and version", w32(img, 0) == RDCU_LOG_MAGIC && w32(img, 4) == RDCU_LOG_VERSION);
    check("a text ring, nothing cut", w32(img, 4 * RDCU_LOGH_FLAGS) == 0);
    check("two sections: the text and the counts, no controller",
          w32(img, 4 * RDCU_LOGH_ENTRIES) == 2 && ent(img, 1, RDCU_LOGE_KIND) == RDCU_LOG_KIND_EXPORT_COUNTS);
    check("the text: the two lines", text_is(img, 0, "core: one\ndos: two\n"));
    check("records 0 to 1", ent(img, 0, RDCU_LOGE_FIRST) == 0 && ent(img, 0, RDCU_LOGE_NEXT) == 2);
    check("the counts: the ring's 16384 bytes, 2 records, none refused, none given up, no clear",
          w32(img, ent(img, 1, RDCU_LOGE_OFFSET)) == 16384 && w32(img, ent(img, 1, RDCU_LOGE_OFFSET) + 4) == 2 &&
          w32(img, ent(img, 1, RDCU_LOGE_OFFSET) + 8) == 0 && w32(img, ent(img, 1, RDCU_LOGE_OFFSET) + 12) == 0 &&
          w32(img, ent(img, 1, RDCU_LOGE_OFFSET) + 16) == 0 && w32(img, ent(img, 1, RDCU_LOGE_OFFSET) + 20) == 0 &&
          w32(img, ent(img, 1, RDCU_LOGE_OFFSET) + 24) == 0);
    check("the clock", w32(img, 4 * RDCU_LOGH_CLOCK_MS) == clock_ms);
    whole = got;
    epoch = ent(img, 0, RDCU_LOGE_EPOCH);
    next = ent(img, 0, RDCU_LOGE_NEXT);

    keep("t\r\n");
    r = rdcu_lgx_export(RDCU_LOG_FROM_CURSORS, epoch, next, img, sizeof(img), &got);
    check("from the cursor of the answer before: the line after it alone", r == RDCU_LGX_OK && text_is(img, 0, "part\n"));
    check("mode 1 answered", w32(img, 4 * RDCU_LOGH_MODE) == RDCU_LOG_FROM_CURSORS);
    r = rdcu_lgx_export(RDCU_LOG_FROM_CURSORS, epoch, 1, img, sizeof(img), &got);
    check("from record 1", r == RDCU_LGX_OK && text_is(img, 0, "dos: two\npart\n"));
    r = rdcu_lgx_export(RDCU_LOG_FROM_OLDEST, 0, 0, img, sizeof(img), &got);
    check("from the oldest: every line", r == RDCU_LGX_OK && text_is(img, 0, "core: one\ndos: two\npart\n"));

    memset(img, 0xA5, sizeof(img));
    r = rdcu_lgx_export(RDCU_LOG_NEWEST, 0, 0, img, 64, &got);
    check("64 bytes: the header alone", r == RDCU_LGX_OK && got == 64 &&
          (w32(img, 4 * RDCU_LOGH_FLAGS) & RDCU_LOGF_HEADER_ONLY) != 0 && img[64] == 0xA5);
    check("with the whole answer's size", w32(img, 4 * RDCU_LOGH_NEEDED_BYTES) == whole + 4);
    memset(img, 0xA5, sizeof(img));
    r = rdcu_lgx_export(RDCU_LOG_NEWEST, 0, 0, img, 63, &got);
    check("63 bytes: refused, nothing written", r == RDCU_LGX_PARAM && got == 0 && img[0] == 0xA5);
    r = rdcu_lgx_export(3, 0, 0, img, sizeof(img), &got);
    check("mode 3: refused, nothing written", r == RDCU_LGX_PARAM && got == 0 && img[0] == 0xA5);

    for (i = 0; i < 300; i++) lng[i] = (char)('a' + i % 26);
    lng[300] = 0;
    keep(lng);
    keep("\r\n");
    r = rdcu_lgx_export(RDCU_LOG_FROM_OLDEST, 0, 0, img, sizeof(img), &got);
    n = ent(img, 0, RDCU_LOGE_BYTES);
    check("a line of 300: two records, the first of 255 characters, each ended",
          r == RDCU_LGX_OK && ent(img, 0, RDCU_LOGE_NEXT) == 5 && n == 24 + 256 + 46 &&
          img[ent(img, 0, RDCU_LOGE_OFFSET) + 24 + 255] == '\n' &&
          memcmp(img + ent(img, 0, RDCU_LOGE_OFFSET) + 24, lng, 255) == 0 &&
          memcmp(img + ent(img, 0, RDCU_LOGE_OFFSET) + 24 + 256, lng + 255, 45) == 0);

    printf("lgxmodel: %u checks, %u failures\n", checks, failures);
    return failures ? 1 : 0;
}
