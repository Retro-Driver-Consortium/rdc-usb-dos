/*
 * rdcudoxp.c - the plan put into the file of RDCUDOX.SYS (rdcudox.h; design record 0053,
 * section 12). No DOS or Windows call: for SETUP.EXE and the host tests.
 */
#include <stddef.h>
#include <string.h>
#include "rdcudox.h"

unsigned long fp_crc(unsigned long c, const void *p, unsigned n)
{
    const unsigned char *b = p;
    int k;

    c = ~c & 0xFFFFFFFFUL;
    while (n--) {
        c ^= *b++;
        for (k = 0; k < 8; k++)
            c = c & 1 ? (c >> 1) ^ 0xEDB88320UL : c >> 1;
    }
    return ~c & 0xFFFFFFFFUL;
}

/* two entries that would use one name, staged and rollback names counted: 1, else 0: an
   installation folder may be a Windows' SYSTEM folder */
static int clash(const struct fp_plan *p)
{
    char a[FP_PATH], b[FP_PATH];
    int i, k, x, y;

    for (i = 0; i < p->n; i++)
        for (k = i + 1; k < p->n; k++) {
            const struct fp_ent *e = &p->ent[i], *g = &p->ent[k];

            if (e->act == FA_GROUP || g->act == FA_GROUP)
                continue;
            for (x = 0; x < 3; x += e->act == FA_PUT ? 1 : 2)
                for (y = 0; y < 3; y += g->act == FA_PUT ? 1 : 2) {
                    fp_path(p, e, x, a);
                    fp_path(p, g, y, b);
                    if (!strcmp(a, b))
                        return 1;
                }
        }
    return 0;
}

int fp_put(char *img, unsigned long len, struct fp_plan *p)
{
    unsigned long at, end, c;
    unsigned tail = sizeof(struct fp_plan) + sizeof(struct fp_state);

    if (len < tail || len > 0xF000UL)
        return -1;
    /* the plan's place holds its mark and version 0, once */
    for (at = len, c = 0; c + tail <= len; c++)
        if (!memcmp(img + (unsigned)c, FP_SIG "\0\0", 10)) {
            if (at != len)
                return -1;
            at = c;
        }
    if (at == len)
        return -1;
    end = at + tail;
    memcpy(p->sig, FP_SIG, 8);
    p->ver = FP_VER;
    p->at = at;
    p->isize = len;
    c = fp_crc(0, img, (unsigned)at);
    p->icrc = fp_crc(c, img + (unsigned)end, (unsigned)(len - end));
    p->crc = fp_crc(0, p, offsetof(struct fp_plan, crc));
    if (!fp_ok(p) || clash(p))
        return -1;
    memcpy(img + (unsigned)at, p, sizeof(*p));
    memset(img + (unsigned)(end - sizeof(struct fp_state)), 0, sizeof(struct fp_state));
    return 0;
}
