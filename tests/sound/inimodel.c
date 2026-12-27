/* inimodel.c - the SYSTEM.INI form of the mixer settings (src/sound/rdcusini.c). */
#include <stdio.h>
#include <string.h>
#include "rdcuapi.h"
#include "rdcusini.h"

static int fails;
#define CHECK(what, cond) do { if (!(cond)) { printf("%s\n", what); fails++; } } while (0)

int main(void)
{
    char key[SINI_KEY_BYTES], text[SINI_VALUE_BYTES];
    unsigned long v = 0, back = 0;
    int i;
    static const char *const bad[] = { "", "1", "1,", ",1", "1,2,3", "65536,0", "0,65536", "-1,0",
                                       "1 ,2", "100000,1", "x" };

    CHECK("the order", sini_ctl(0) == RDCU_MX_MASTER && sini_ctl(5) == RDCU_MX_LINE &&
          sini_ctl(6) == RDCU_MX_MUTE && sini_ctl(7) == RDCU_MX_SRC);
    sini_key(key, 0x046D, 0x0A44, 0);
    CHECK("a key", !strcmp(key, "RdcUsbMixer.046D0A44.Master"));
    sini_key(key, 1, 0xFFFF, 7);
    CHECK("another key", !strcmp(key, "RdcUsbMixer.0001FFFF.Source"));
    for (i = 0; i < 6; i++) {
        sini_format(text, i, 0xFFFF0001UL);
        CHECK("a volume's text", !strcmp(text, "1,65535"));
        CHECK("a volume read back", sini_parse(text, i, &back) && back == 0xFFFF0001UL);
    }
    sini_format(text, 6, 1);
    CHECK("mute", !strcmp(text, "1") && sini_parse(text, 6, &v) && v == 1);
    CHECK("mute out of range", !sini_parse("2", 6, &v));
    CHECK("a source", sini_parse("16", 7, &v) && v == 16);
    CHECK("two sources", !sini_parse("3", 7, &v));
    CHECK("no source", !sini_parse("0", 7, &v));
    v = 77;
    for (i = 0; i < (int)(sizeof(bad) / sizeof(bad[0])); i++)
        CHECK("a damaged volume sets nothing", !sini_parse(bad[i], 0, &v) && v == 77);
    if (!fails) printf("inimodel: all passed\n");
    return fails != 0;
}
