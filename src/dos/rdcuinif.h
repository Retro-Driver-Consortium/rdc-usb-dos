/* Render the version 2 diagnostic rows for the console and log. */
#ifndef RDCUINIF_H
#define RDCUINIF_H

#include "rdcuini2.h"

static char *rdcu_ini_decimal(char *out, u32 value)
{
    if (value >= 10) out = rdcu_ini_decimal(out, value / 10);
    *out++ = '0' + value % 10;
    return out;
}

static char *rdcu_ini_append(char *out, const char *text)
{
    while (*text) *out++ = *text++;
    return out;
}

static void rdcu_ini_format(const struct rdcu_ini_msg *msg, const char *name,
                            u32 low, u32 high, char *out)
{
    char spelling[RDCU_INI_NAME_BYTES + 1];
    unsigned i;

    if (!name && msg->name[0]) {
        for (i = 0; i < RDCU_INI_NAME_BYTES && msg->name[i]; ++i) {
            unsigned char ch = msg->name[i];
            spelling[i] = ch >= 32 && ch <= 126 ? ch : '?';
        }
        spelling[i] = 0;
        name = spelling;
    }
    if (!name) name = "the key";

    if (msg->code == RDCU_INI_FILE_LONG) {
        out = rdcu_ini_append(out, "RDCUSBD.INI is longer than 65536 bytes, the rest is not read\n");
        *out = 0;
        return;
    }
    if (msg->code == RDCU_INI_CHANGED) {
        out = rdcu_ini_append(out, "the file changed while loading; its pre-core settings were applied from the first read\n");
        *out = 0;
        return;
    }
    out = rdcu_ini_append(out, "RDCUSBD.INI line ");
    out = rdcu_ini_decimal(out, msg->line);
    out = rdcu_ini_append(out, ": ");
    switch (msg->code) {
    case RDCU_INI_UNKNOWN: out = rdcu_ini_append(out, name); out = rdcu_ini_append(out, " is not a setting, ignored"); break;
    case RDCU_INI_RANGE:
        out = rdcu_ini_append(out, name);
        out = rdcu_ini_append(out, "=");
        out = rdcu_ini_decimal(out, msg->offered);
        if (msg->key_index < RDCU_INI_KEY_COUNT) {
            out = rdcu_ini_append(out, " is outside ");
            out = rdcu_ini_decimal(out, low);
            out = rdcu_ini_append(out, " to ");
            out = rdcu_ini_decimal(out, high);
        }
        out = rdcu_ini_append(out, ", ");
        out = rdcu_ini_decimal(out, msg->value);
        out = rdcu_ini_append(out, " used");
        break;
    case RDCU_INI_NUMBER:
        out = rdcu_ini_append(out, "no number in ");
        out = rdcu_ini_append(out, name);
        out = rdcu_ini_append(out, ", the default is used");
        break;
    case RDCU_INI_EMPTY: out = rdcu_ini_append(out, name); out = rdcu_ini_append(out, " is empty, ignored"); break;
    case RDCU_INI_FLAG_ZERO: out = rdcu_ini_append(out, name); out = rdcu_ini_append(out, ": flags are on-only; 0 has no effect"); break;
    case RDCU_INI_NO_SECTION: out = rdcu_ini_append(out, "key before a section, ignored"); break;
    case RDCU_INI_LINE_LONG: out = rdcu_ini_append(out, "line is longer than 255 characters, ignored"); break;
    case RDCU_INI_ANSWERED: out = rdcu_ini_append(out, name); out = rdcu_ini_append(out, " is answered by the driver, ignored"); break;
    case RDCU_INI_REFUSES: out = rdcu_ini_append(out, name); out = rdcu_ini_append(out, " would refuse INIT and was dropped"); break;
    case RDCU_INI_TEST_ONLY: out = rdcu_ini_append(out, name); out = rdcu_ini_append(out, " is only read by a test build, ignored"); break;
    case RDCU_INI_NOT_SUPPORTED: out = rdcu_ini_append(out, name); out = rdcu_ini_append(out, " is unsupported, ignored"); break;
    case RDCU_INI_POOL_DEFAULT: out = rdcu_ini_append(out, name); out = rdcu_ini_append(out, ": the file's pool does not fit, the default used"); break;
    case RDCU_INI_DUPLICATE: out = rdcu_ini_append(out, name); out = rdcu_ini_append(out, " replaces an earlier value"); break;
    default: out = rdcu_ini_append(out, "unrecognized message"); break;
    }
    out = rdcu_ini_append(out, "\n");
    *out = 0;
}

#endif
