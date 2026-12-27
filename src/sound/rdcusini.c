/* rdcusini.c - see rdcusini.h. A value that does not read whole and in range
   sets nothing: a damaged line never turns a device up. */
#include "rdcuapi.h"
#include "rdcusini.h"

static const char *const names[SINI_CTLS] = {
    "Master", "Wave", "Synth", "Input", "Cd", "Line", "Mute", "Source"
};

unsigned long sini_ctl(int i)
{
    return i < 6 ? (unsigned long)i : i == 6 ? RDCU_MX_MUTE : RDCU_MX_SRC;
}

static char *put(char *out, const char *s)
{
    while (*s) *out++ = *s++;
    return out;
}

static char *hex4(char *out, unsigned short v)
{
    static const char hex[] = "0123456789ABCDEF";
    int shift;

    for (shift = 12; shift >= 0; shift -= 4) *out++ = hex[(v >> shift) & 15];
    return out;
}

static char *decimal(char *out, unsigned long v)
{
    char digits[10];
    int n = 0;

    do {
        digits[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    while (n) *out++ = digits[--n];
    return out;
}

void sini_key(char *out, unsigned short vid, unsigned short pid, int i)
{
    out = put(out, SINI_PREFIX);
    out = hex4(hex4(out, vid), pid);
    *out++ = '.';
    *put(out, names[i]) = 0;
}

/* a number of at most 65535 ending at stop; 0 where there is none */
static const char *number(const char *s, char stop, unsigned long *v)
{
    unsigned long n = 0;
    int digits = 0;

    while (*s >= '0' && *s <= '9') {
        n = n * 10 + (unsigned long)(*s++ - '0');
        if (++digits > 5) return 0;
    }
    if (!digits || n > 65535UL || *s != stop) return 0;
    *v = n;
    return s;
}

int sini_parse(const char *text, int i, unsigned long *value)
{
    unsigned long left, right;
    const char *s = number(text, i < 6 ? ',' : 0, &left);

    if (!s) return 0;
    if (i < 6) {
        if (!number(s + 1, 0, &right)) return 0;
        *value = left | right << 16;
        return 1;
    }
    /* mute 0 or 1; the source one of the five RDCU_AS_ bits */
    if (i == 6 ? left > 1 : left != 1 && left != 2 && left != 4 && left != 8 && left != 16) return 0;
    *value = left;
    return 1;
}

void sini_format(char *out, int i, unsigned long value)
{
    if (i < 6) {
        out = decimal(out, value & 0xFFFF);
        *out++ = ',';
        out = decimal(out, value >> 16);
    } else {
        out = decimal(out, value);
    }
    *out = 0;
}
