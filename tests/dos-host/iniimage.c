/* Host transport for the same image parser used by the DOS shell. */
#include <stdio.h>
#include <stddef.h>
#ifdef __NT__
#include <fcntl.h>
#include <io.h>
#endif
#include "rdcuini2.h"

typedef char io_layout[(sizeof(struct rdcu_ini_io) == 51 &&
                        offsetof(struct rdcu_ini_io, line) == 2 &&
                        offsetof(struct rdcu_ini_io, text) == 7 &&
                        offsetof(struct rdcu_ini_io, size) == 23 &&
                        offsetof(struct rdcu_ini_io, console) == 27) ? 1 : -1];

#define TEXT_MAX 512
static char text[TEXT_MAX], output[TEXT_MAX], path[128];
static char console[RDCU_INI_CONSOLE_SIZE];
static struct rdcu_ini_row effects[RDCU_INI_KEY_COUNT];

int main(void)
{
    struct rdcu_ini_io io;
    struct rdcu_ini_result *result;
    u16 length;
#ifdef __NT__
    setmode(fileno(stdin), O_BINARY);
    setmode(fileno(stdout), O_BINARY);
#endif
    while (fread(&io, sizeof(io), 1, stdin) == 1) {
        if (io.event == RDCU_INI_STREAM_LINE) {
            if (fread(&length, sizeof(length), 1, stdin) != 1 || length >= sizeof(text) ||
                fread(text, 1, length, stdin) != length) return 1;
            text[length] = 0;
        }
        if (io.event == RDCU_INI_STREAM_EMIT || io.event == RDCU_INI_STREAM_END)
            if (fread(effects, sizeof(effects), 1, stdin) != 1) return 1;
        io.text = (u32)text;
        io.path = io.path ? (u32)path : 0;
        io.rows = (u32)effects;
        io.output = (u32)output;
        io.console = io.console ? (u32)console : 0;
        result = (struct rdcu_ini_result *)rdcu_ini_stream(&io);
        if (io.console) fwrite(console, sizeof(console), 1, stdout);
        if (io.event == RDCU_INI_STREAM_EMIT) {
            fwrite(effects, sizeof(effects), 1, stdout);
            fwrite(output, sizeof(output), 1, stdout);
        }
        if (result) {
            fwrite(&io.size, sizeof(io.size), 1, stdout);
            fwrite(result, io.size, 1, stdout);
        }
        if (fflush(stdout)) return 1;
    }
    return ferror(stdin) != 0;
}
