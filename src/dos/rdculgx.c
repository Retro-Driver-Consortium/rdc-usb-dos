/* rdculgx.c - RDCUCORE.BIN: the DOS host's log on rdc-usb-core's text ring
   and export (rdculgx.h; design record 0007, section 16; rdc-usb-core's
   design records 0037 and 0060, section 8, question 1182).

   Written new in rdc-usb-dos; not from WINUSB. The 16 KB ring in the image's
   BSS, which kept RDCU_FN_LOG's characters, is the memory this image gives
   the core's RdcuLogSetup (usblogx.c, linked with the core's src/common), at the first
   character the log's sink sends, before which nothing is logged. Every line
   the sink sends, plat_putc (rdcuplat.c), reaches it through
   rdcu_log_keep: the characters of one line gathered, the CR plat_putc puts
   before each LF left out, and the line put by RdcuLogPut at its LF. So each
   line goes into the ring once, whichever path made it: the cores' and the
   shared layer's through UsbLog and OsLogStr, this host's through its
   buffered rdcu_log, the connection manager's through RdcuSvcLogLine, and
   the shared layer's tap, UsbLogTap, is left unset (question 1005). A line
   longer than the gathering buffer is put in parts, each ended by the core
   with an LF. RDCU_FN_LOG reads the ring by RdcuLogRead, the oldest whole
   lines that fit; RDCU_FN_LOGX by RdcuLogExport, the image of the text ring
   and the export's counts, with no controller named (rdc-usb-core's record 0060,
   section 3); the text ring alone is asked for.

   The image runs one call at a time with interrupts off (design record
   0002, section 2), so no line is put while the ring is read. */
#include "rdcuhost.h"
#include "usblogx.h"
#include "rdculgx.h"

/* the sink's hook (rdcutest.h) */
void rdcu_log_keep(char c);

#define LOG_KEEP    16384u              /* a power of two, record 0037's size */
#define LINE_KEEP   256u                /* UsbLog's line, 256 bytes with its zero */

static RDCU_U32 log_keep[LOG_KEEP / sizeof(RDCU_U32)];
static int log_set;                     /* RdcuLogSetup asked */
static char line[LINE_KEEP];
static unsigned line_n;

#if !defined(RDCU_ON_CONTRACT)
/* the one service usblogx.c calls that the interim seam's host defines
   nowhere else (rdcutsv.c gives the exchange and the clock): one processor,
   interrupts off in every call into the image, so indivisible as written,
   as rdcusvc.c's contract form has it */
RDCU_U32 RdcuSvcAtomicAdd(volatile RDCU_U32 *p, RDCU_I32 delta)
{
    *p += (RDCU_U32)delta;
    return *p;
}
#endif

void rdcu_log_keep(char c)
{
    if (!log_set) {
        log_set = 1;
        (void)RdcuLogSetup(log_keep, (RDCU_SIZE)sizeof(log_keep));
    }
    if (c == '\r') return;
    line[line_n++] = c;
    if (c == '\n' || line_n == LINE_KEEP - 1) {
        line[line_n] = 0;
        RdcuLogPut(line);
        line_n = 0;
    }
}

unsigned long rdcu_lgx_read(char *out, unsigned long max)
{
    if (out == RDCU_NULL || max == 0) return 0;
    return (unsigned long)RdcuLogRead(out, (RDCU_SIZE)max, RDCU_LOG_TEXT_OLDEST);
}

int rdcu_lgx_export(unsigned long mode, unsigned long epoch, unsigned long next, unsigned char *out,
                    unsigned long max, unsigned long *got)
{
    RDCU_LOG_ASK ask;
    RDCU_LOG_CURSOR cur;
    RDCU_SIZE bytes = 0;
    RDCU_STATUS st;

    *got = 0;
    ask.Size = (RDCU_U32)sizeof(ask);
    ask.Version = RDCU_LOG_ASK_VERSION;
    ask.Mode = (RDCU_U32)mode;
    ask.CtlCount = 0;
    ask.Ctls = (RDCU_CTL *const *)RDCU_NULL;
    ask.Instances = (const RDCU_U32 *)RDCU_NULL;
    ask.Cursors = (const RDCU_LOG_CURSOR *)RDCU_NULL;
    ask.CursorCount = 0;
    if (mode == RDCU_LOG_FROM_CURSORS) {
        cur.Kind = RDCU_LOG_KIND_TEXT;
        cur.Instance = 0;
        cur.Epoch = (RDCU_U32)epoch;
        cur.Next = (RDCU_U32)next;
        ask.Cursors = &cur;
        ask.CursorCount = 1;
    }
    st = RdcuLogExport(&ask, out, (RDCU_SIZE)max, &bytes);
    if (st == RDCU_E_PARAM) return RDCU_LGX_PARAM;
    if (st != RDCU_OK || bytes < RDCU_LOG_HEADER_BYTES || bytes > max) return RDCU_LGX_FAILED;
    *got = (unsigned long)bytes;
    return RDCU_LGX_OK;
}
