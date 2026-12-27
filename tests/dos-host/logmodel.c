/* logmodel.c - the DOS image's log ring through the contract service.
   logmodel.py compiles the production ring and service with these sink stubs. */
#include <stdio.h>
#include <string.h>
#include "rdcucpu.h"
#include "rdcutest.h"
#include "rdcuhost.h"

u32 rdcu_have_tsc = 1;
static char output[32768];
static unsigned written, checks, failures;

void plat_putc(char c)
{
    if (written < sizeof(output) - 1) output[written++] = c;
}

u32 rdcu_pit_clk(void)
{
    return 0;
}

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        printf("logmodel: FAIL %s\n", what);
        failures++;
    }
}

static void clear_sink(void)
{
    written = 0;
    output[0] = 0;
}

int main(void)
{
    static char fill[16319];
    static const char lines[] = "hid: keyboard\nmsc: disk\ndos: supplied ending\n";
    u32 cut;

    rdcu_log_buffered(1);
    check(RdcuSvcLogLine("hid: keyboard"), "first unterminated line accepted");
    check(RdcuSvcLogLine("msc: disk"), "second unterminated line accepted");
    check(RdcuSvcLogLine("dos: supplied ending\n"), "terminated line accepted");
    check(written == 0, "no sink writes during enqueue");
    rdcu_log_drain(1);
    check(written == sizeof("hid: keyboard\n") - 1, "drain stops at the first line end");
    rdcu_log_drain(~0UL);
    check(written == sizeof(lines) - 1 && memcmp(output, lines, sizeof(lines) - 1) == 0,
          "one line feed per line in the sink");

    clear_sink();
    cut = rdcu_logst.cut;
    rdcu_log("dos: ");
    check(!RdcuSvcLogLine("dropped"), "whole line dropped during an unfinished line");
    check(rdcu_logst.cut == cut + 1, "unfinished line refusal counted");
    rdcu_log("finished\n");
    check(RdcuSvcLogLine("next"), "enqueue resumes after the unfinished line ends");
    rdcu_log_drain(~0UL);
    output[written] = 0;
    check(strcmp(output, "dos: finished\nnext\n") == 0, "unfinished line kept intact");

    clear_sink();
    cut = rdcu_logst.cut;
    /* Leave 66 bytes: two for a one-byte line with its LF and 64 in reserve. */
    memset(fill, 'f', sizeof(fill) - 2);
    fill[sizeof(fill) - 2] = '\n';
    rdcu_log(fill);
    check(!RdcuSvcLogLine("xx"), "missing line feed counted in the room check");
    check(rdcu_logst.cut == cut + 1, "room refusal counted");
    check(RdcuSvcLogLine("x"), "line with exactly enough room accepted");
    rdcu_log_drain(~0UL);
    check(written == sizeof(fill) + 1 && memcmp(output, fill, sizeof(fill) - 1) == 0 &&
          memcmp(output + sizeof(fill) - 1, "x\n", 2) == 0, "room refusal writes no partial line");

    printf("logmodel: %u checks, %u failures\n", checks, failures);
    return failures != 0;
}
