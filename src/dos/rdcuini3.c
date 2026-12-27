/* The image's INIT settings pass (design record 0050, section 15). */
#include "rdcuinif.h"

#define DETAIL(lo, hi, fallback, switches, flags, kind) { lo, hi, fallback, kind },
static const struct {
    u32 low, high, fallback;
    u8 kind;
} details[] = { RDCU_INI_DETAILS(DETAIL) };

#define PARSE(name, pass, flags, recipe) { name, recipe, pass, flags },
static const struct {
    const char *name, *recipe;
    u8 pass, flags;
} keys[] = { RDCU_INI_PARSE_TABLE(PARSE) };

#define ANSWERED(name) name,
static const char *const answered[] = { RDCU_INI_ANSWERED_NAMES(ANSWERED) NULL };

static struct {
    struct rdcu_ini_result result;
    struct rdcu_ini_msg messages[RDCU_INI_MSG_MAX];
} block;
static char path[128];
static char *console;
static unsigned console_used;

static void console_note(const struct rdcu_ini_msg *msg, const char *name)
{
    char text[RDCU_INI_DIAG_SIZE];
    unsigned key, length, i;
    if (!console) return;
    key = msg->key_index;
    if (msg->code == RDCU_INI_CHANGED)
        *rdcu_ini_append(text, "The diagnostics above belong to a file that changed while loading. Pre-core settings came from the first read.") = 0;
    else if (key < RDCU_INI_KEY_COUNT)
        rdcu_ini_format(msg, keys[key].name, details[key].low, details[key].high, text);
    else rdcu_ini_format(msg, name, 0, 0, text);
    for (length = 0; text[length] && text[length] != '\n'; ++length) {}
    if (console_used + length + 3 > RDCU_INI_CONSOLE_SIZE) return;
    for (i = 0; i < length; ++i) {
        char ch = text[i];
        console[console_used++] = ch >= ' ' && ch <= '~' && ch != '$' ? ch : '?';
    }
    console[console_used++] = '\r';
    console[console_used++] = '\n';
    console[console_used] = '$';
}


static void clear(void *data, unsigned length)
{
    unsigned char *p = data;
    while (length--) *p++ = 0;
}

static unsigned lower(unsigned c)
{
    return c >= 'A' && c <= 'Z' ? c + 'a' - 'A' : c;
}

static int equal(const char *a, const char *b)
{
    while (lower((u8)*a) == lower((u8)*b)) {
        if (!*a) return 1;
        ++a;
        ++b;
    }
    return 0;
}

static void note(u16 line, unsigned code, unsigned key, u32 value, u32 offered, const char *name)
{
    struct rdcu_ini_result *r = &block.result;
    struct rdcu_ini_msg entry;
    unsigned i;
    clear(&entry, sizeof(entry));
    entry.line = line;
    entry.code = code;
    entry.key_index = key;
    entry.value = value;
    entry.offered = offered;
    if (name) {
        for (i = 0; i < sizeof(entry.name) && name[i]; ++i)
            entry.name[i] = name[i] >= ' ' && name[i] <= '~' ? name[i] : '?';
    }
    console_note(&entry, name);
    ++r->errors;
    i = r->msg_count;
    if (i == RDCU_INI_MSG_MAX) {
        ++r->omitted;
        --i;
        if (line >= block.messages[i].line && code != RDCU_INI_FILE_LONG &&
            code != RDCU_INI_POOL_DEFAULT) return;
    } else ++r->msg_count;
    while (i && line < block.messages[i - 1].line) {
        block.messages[i] = block.messages[i - 1];
        --i;
    }
    block.messages[i] = entry;
}

static unsigned digit(unsigned c)
{
    if (c >= '0' && c <= '9') return c - '0';
    c = lower(c);
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return 16;
}

/* Return zero for bad syntax and -1 for overflow. */
static int number(const char *s, u32 *out)
{
    u32 v = 0;
    unsigned base = 10, d;
    if (s[0] == '0' && lower((u8)s[1]) == 'x') {
        s += 2;
        base = 16;
    }
    if (!*s) return 0;
    while (*s) {
        d = digit((u8)*s++);
        if (d >= base) return 0;
        if (v > (0xffffffffUL - d) / base) return -1;
        v = v * base + d;
    }
    *out = v;
    return 1;
}

static int list(const char *s)
{
    unsigned fields, count = 0, value, d;
    const char *start = s;
    do {
        if (++count > 16) return 0;
        for (fields = 0; fields < 2; ++fields) {
            value = digit((u8)*s++);
            if (value == 16) return 0;
            d = digit((u8)*s);
            if (d < 16) {
                value = value * 16 + d;
                ++s;
            }
            if (fields ? (value > 31 || *s++ != '.') : (*s++ != ':')) return 0;
        }
        if (*s < '0' || *s++ > '7') return 0;
        if (!*s) return s - start <= RDCU_INI_DOSCONTROLLERS_MAX;
    } while (*s++ == ',');
    return 0;
}

static const char *choice(const char *s, u32 *value)
{
    u32 v = 0;
    while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0');
    *value = v;
    return s + 1;                       /* generated separator */
}

static const char *next_choice(const char *s)
{
    while (*s && *s != ',') ++s;
    return *s ? s + 1 : s;
}

static int enum_ok(const char *s, u32 value)
{
    u32 v;
    while (*s) {
        s = choice(s, &v);
        if (v == value) return 1;
        s = next_choice(s);
    }
    return 0;
}

static int blank(char c)
{
    return c == ' ' || c == '\t';
}

static void line(struct rdcu_ini_io *io)
{
    char *name = (char *)io->text;
    char *split, *end, *text;
    struct rdcu_ini_row *row;
    unsigned key, code = 0;
    int numeric;
    u32 value = 0, offered = 0;

    if (!io->section) {
        note(io->line, RDCU_INI_NO_SECTION, RDCU_INI_NO_KEY, 0, 0, NULL);
        return;
    }
    for (split = name; *split && *split != '='; ++split) {}
    for (end = split; end != name && blank(end[-1]); --end) {}
    text = split;
    if (*text) ++text;
    while (blank(*text)) ++text;
    *end = 0;
    numeric = number(text, &offered);
    for (key = 0; key < RDCU_INI_KEY_COUNT; ++key)
        if (equal(name, keys[key].name)) break;
    if (key == RDCU_INI_KEY_COUNT) {
        for (key = 0; answered[key]; ++key)
            if (equal(name, answered[key])) break;
        note(io->line, answered[key] ? RDCU_INI_ANSWERED : RDCU_INI_UNKNOWN,
             RDCU_INI_NO_KEY, 0, offered, name);
        return;
    }
#ifndef RDCU_TEST_BUILD
    if (keys[key].flags & RDCU_INI_TEST) {
        note(io->line, RDCU_INI_TEST_ONLY, key, 0, offered, NULL);
        return;
    }
#endif
    row = &block.result.rows[key];
    if (row->line) note(io->line, RDCU_INI_DUPLICATE, key, 0, offered, NULL);
    if (row->present) --block.result.settings;
    clear(row, sizeof(*row));
    row->line = io->line;
    row->offered = offered;
    if (!*text) code = RDCU_INI_EMPTY;
    else if (details[key].kind == RDCU_INI_KIND_LIST) {
        if (!list(text)) code = RDCU_INI_NUMBER;
    } else if (details[key].kind == RDCU_INI_KIND_ENUM && numeric >= 0 &&
               (!numeric || !enum_ok(keys[key].recipe, offered))) {
        row->source = RDCU_INI_DROPPED;
        code = RDCU_INI_REFUSES;
        value = offered;
    } else if (numeric != 1) code = RDCU_INI_NUMBER;
    else if (offered < details[key].low || offered > details[key].high) {
        code = RDCU_INI_RANGE;
        value = (keys[key].flags & RDCU_INI_CLAMP)
              ? (offered < details[key].low ? details[key].low : details[key].high)
              : details[key].fallback;
    } else if (!offered && details[key].kind == RDCU_INI_KIND_FLAG) code = RDCU_INI_FLAG_ZERO;
    else value = offered;

    if (code) note(io->line, code, key, value, offered, NULL);
    if (!code || (code == RDCU_INI_RANGE && (keys[key].flags & RDCU_INI_CLAMP))) {
        row->present = 1;
        row->source = RDCU_INI_FILE;
        row->value = value;
        ++block.result.settings;
    }
}

static void emit(struct rdcu_ini_io *io, struct rdcu_ini_row *effects)
{
    struct rdcu_ini_result *r = &block.result;
    const char *recipe;
    char *out = (char *)io->output;
    unsigned i;
    u32 value, test;
    for (i = 0; i < RDCU_INI_KEY_COUNT; ++i) {
        if (keys[i].pass == 1) continue;
        effects[i] = r->rows[i];
        recipe = keys[i].recipe;
        if (!r->rows[i].present || !*recipe) continue;
        value = r->rows[i].value;
        if (details[i].kind == RDCU_INI_KIND_ENUM || (keys[i].flags & RDCU_INI_BITS)) {
            while (*recipe) {
                recipe = choice(recipe, &test);
                if (*recipe == '/' && ((keys[i].flags & RDCU_INI_BITS) ? (value & test) : value == test)) {
                    *out++ = ' ';
                    while (*recipe && *recipe != ',') *out++ = *recipe++;
                }
                recipe = next_choice(recipe);
            }
        } else {
            *out++ = ' ';
            while (*recipe && *recipe != '{') *out++ = *recipe++;
            if (*recipe) out = rdcu_ini_decimal(out, value);
        }
    }
    clear(out, 11);                    /* existing switch parsers look ahead */
}

u32 rdcu_ini_stream(struct rdcu_ini_io *io)
{
    struct rdcu_ini_result *r = &block.result;
    struct rdcu_ini_row *effects = (struct rdcu_ini_row *)io->rows;
    struct rdcu_ini_row *row;
    unsigned i;
    int changed;
    console = (char *)io->console;
    console_used = 0;
    if (console) *console = '$';
    if (io->event == RDCU_INI_STREAM_BEGIN) {
        clear(&block, sizeof(block));
    } else if (io->event == RDCU_INI_STREAM_LINE) {
        line(io);
    } else if (io->event == RDCU_INI_STREAM_LONG) {
        note(io->line, RDCU_INI_LINE_LONG, RDCU_INI_NO_KEY, 0, 0, NULL);
    } else if (io->event == RDCU_INI_STREAM_EMIT) {
        changed = io->status != io->first_status ||
                  (io->status == RDCU_INI_READ &&
                   (io->bytes != io->first_bytes || io->hash != io->first_hash ||
                    io->long_file != io->first_long));
        if (changed) {
            clear(&block, sizeof(block));
            note(0, RDCU_INI_CHANGED, RDCU_INI_NO_KEY, 0, 0, NULL);
        } else if (io->status != RDCU_INI_READ) clear(&block, sizeof(block));
        if (io->first_long && io->first_status == RDCU_INI_READ) {
            r->flags = RDCU_INI_TOO_LONG;
            if (!changed) note(io->line, RDCU_INI_FILE_LONG, RDCU_INI_NO_KEY, 0, 0, NULL);
        }
        emit(io, effects);
    } else if (io->event == RDCU_INI_STREAM_END) {
        for (i = 0; i < RDCU_INI_KEY_COUNT; ++i) {
            row = &r->rows[i];
            if (keys[i].pass == 1) {
                const struct rdcu_ini_row *first = &effects[i];
                r->settings -= row->present;
                if (first->source == RDCU_INI_DROPPED || first->source == RDCU_INI_UNSUPPORTED) {
                    note(first->line, first->source == RDCU_INI_UNSUPPORTED
                         ? RDCU_INI_NOT_SUPPORTED
                         : i == RDCU_INI_DOSPOOLKB_ID || i == RDCU_INI_DOSXFERPOOLKB_ID
                         ? RDCU_INI_POOL_DEFAULT : RDCU_INI_REFUSES,
                         i, first->value, first->offered, NULL);
                    *row = *first;
                    row->value = 0;
                    row->present = 0;
                    row->source = RDCU_INI_DROPPED;
                } else if (first->source != RDCU_INI_DEFAULT || row->present || !row->line) {
                    *row = *first;
                }
                r->settings += row->present;
            } else if (effects[i].source == RDCU_INI_SWITCH ||
                       (row->present && effects[i].source == RDCU_INI_FILE)) {
                row->source = effects[i].source;
                row->value = effects[i].value;
            }
        }
        r->magic = RDCU_INI_MAGIC;
        r->version = RDCU_INI_VERSION;
        r->key_count = RDCU_INI_KEY_COUNT;
        r->file_status = io->first_status;
        if (io->path) {
            const char *from = (const char *)io->path;
            for (i = 0; i + 1 < sizeof(path) && from[i]; ++i) path[i] = from[i];
            path[i] = 0;
            r->path_lin = (u32)path;
        }
        r->msg_off = sizeof(*r);
        io->size = sizeof(*r) + r->msg_count * sizeof(block.messages[0]);
        return (u32)r;
    }
    return 0;
}
