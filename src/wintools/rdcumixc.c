/* rdcumixc.c - RDCUMIX.EXE's controls and its device list's texts, with no
   Windows call in them (design record 0035, section 6). Written new in
   rdc-usb-dos; the mappings are WINUSB 1.4-pre's src/win/winmix.c, its RANGE
   and its set_value, load_values and fill_devices. */
#include "rdcumixc.h"
#include "rdcusvol.h"

static int mix_clamp(int pos)
{
    if (pos < 0) return 0;
    if (pos > MIX_RANGE) return MIX_RANGE;
    return pos;
}

/* the louder side's level, the basis mix_set scales both sides by, so that a move up never
   lowers either side */
int mix_pos(unsigned long vol)
{
    unsigned long l = vol & 0xFFFFUL, r = (vol >> 16) & 0xFFFFUL;
    if (r > l) l = r;
    return MIX_RANGE - (int)((l * (unsigned long)MIX_RANGE + 32767UL) / 65535UL);
}

unsigned long mix_level(int pos)
{
    return (unsigned long)(MIX_RANGE - mix_clamp(pos)) * 65535UL / (unsigned long)MIX_RANGE;
}

unsigned long mix_set(unsigned long old, int pos, int lock)
{
    unsigned long l = mix_level(pos), r = l;
    if (!lock) {
        unsigned long ol = old & 0xFFFFUL, orr = (old >> 16) & 0xFFFFUL;
        unsigned long mx = ol > orr ? ol : orr;
        if (mx) {
            l = ol * l / mx;
            r = orr * r / mx;
        }
    }
    return l | (r << 16);
}

unsigned long mix_scroll(unsigned long now, int step, int pos, int lock, int *at)
{
    if (step) pos = mix_pos(now) + step;
    pos = mix_clamp(pos);
    *at = pos;
    return mix_set(now, pos, lock);
}

int mix_percent(int pos)
{
    return (MIX_RANGE - mix_clamp(pos)) * 100 / MIX_RANGE;
}

void mix_percent_text(char *out, unsigned size, int pos)
{
    int p = mix_percent(pos), i = 0;
    char b[4];
    if (!size) return;
    do {
        b[i++] = (char)('0' + p % 10);
        p /= 10;
    } while (p && i < 3);
    {
        unsigned o = 0;
        while (i > 0 && o + 2 < size) out[o++] = b[--i];
        if (o + 1 < size) out[o++] = '%';
        out[o] = 0;
    }
}

void mix_devline(char *out, unsigned size, int index, const char *name, int gone)
{
    static const char tail[] = " - unplugged";
    char b[3];
    unsigned o = 0, i = 0, k;
    if (!size) return;
    if (index < 0) index = 0;
    if (index > 99) index = 99;
    do {
        b[i++] = (char)('0' + index % 10);
        index /= 10;
    } while (index && i < 2);
    while (i > 0 && o + 1 < size) out[o++] = b[--i];
    if (o + 1 < size) out[o++] = ':';
    if (o + 1 < size) out[o++] = ' ';
    for (k = 0; name[k] && k < 47 && o + 1 < size; k++) out[o++] = name[k];
    if (gone)
        for (k = 0; tail[k] && o + 1 < size; k++) out[o++] = tail[k];
    out[o] = 0;
}

int mix_src_read(struct mix_src *s, int ok, unsigned v)
{
    s->ok = (unsigned char)(ok != 0);
    if (ok) s->cur = (unsigned char)v;
    return !ok;
}

void mix_src_set(struct mix_src *s, int ok, unsigned bit)
{
    if (ok) {
        s->cur = (unsigned char)bit;
        s->ok = 1;
    }
}

int mix_src_view(const struct mix_src *s, int *count, int *enable)
{
    int b, n = 0, sel = -1;
    for (b = 0; b < 5; b++)
        if (s->offered & (1 << b)) {
            if (s->cur & (1 << b)) sel = n;
            n++;
        }
    *count = n;
    *enable = s->ok && n > 1;
    return sel;
}

int mix_save_done(struct mix_save *s, int ok)
{
    if (ok) {
        s->pending = s->said = 0;
        return 0;
    }
    s->pending = 1;
    if (s->said) return 0;
    s->said = 1;
    return 1;
}

int mix_write_settings(const struct svl_io *io, const char *path, const char *text, int len)
{
    if (len < 0) return -1;
    /* The writer checks for a usable path even when the formatter gave no text. */
    return svl_write_file(io, path, text, (unsigned)len);
}
