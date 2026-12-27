/* wvertest.c - the host test of src/wintools/rdcuwver.h (design record 0014, section 1):
   which Windows versions, as the low word of GetVersion gives them, have topmost windows.
   Build: wcl386 -q -bt=nt -l=nt -wx -we -I=src/wintools tests/wintools/wvertest.c (or gcc).
   Test code. */
#include <stdio.h>
#include "rdcuwver.h"

int main(void)
{
    static const struct { unsigned ver; int topmost; const char *what; } t[] = {
        { 0x0003, 0, "3.0" }, { 0x0A03, 1, "3.10" }, { 0x0B03, 1, "3.11" },
        { 0x0903, 0, "3.9, below 3.10" }, { 0x3203, 1, "3.50" }, { 0x5F03, 1, "3.95, Windows 95 as 16-bit programs see it" },
        { 0x0004, 1, "4.0" }, { 0x0A02, 0, "2.10" }, { 0x0301, 0, "1.03" }
    };
    unsigned i, bad = 0;
    for (i = 0; i < sizeof(t) / sizeof(t[0]); i++)
        if (rdcu_has_topmost(t[i].ver) != t[i].topmost) {
            printf("FAIL %s\n", t[i].what);
            bad++;
        }
    printf("wvertest: %u checks, %u failures\n", i, bad);
    return bad != 0;
}
