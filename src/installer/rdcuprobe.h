/*
 * rdcuprobe.h - Windows keeps WIN.INI and the last private profile file in memory, and its
 * flush says nothing of a write that failed. So after the flush SETUP.EXE reads the file back
 * and holds it against what Windows answers (design record 0053, section 11.4). Nothing is
 * written into the file. Written new in rdc-usb-dos; a header, so that the host test reads the
 * same lines.
 */
#ifndef RDCUPROBE_H
#define RDCUPROBE_H

#include <stdio.h>
#include <string.h>

#define PROBE_LINE  512
#define PROBE_KEYS  2048
#define PROBE_SECS  64
#define PROBE_NONE  "\001"

struct probe_ini {
    const char *path;                   /* the INI file as DOS has it */
    void (*flush)(void *ctx);
    /* as GetPrivateProfileString: the value of key in sec, def where there is none; with key
       NULL the names of sec's keys, each ended by a NUL and the list by another */
    int (*get)(void *ctx, const char *sec, const char *key, const char *def, char *out,
               int max);
    void *ctx;
};

static char probe_up(char c)
{
    return c >= 'a' && c <= 'z' ? (char)(c - 32) : c;
}

static int probe_same(const char *a, const char *b)
{
    while (*a && probe_up(*a) == probe_up(*b))
        a++, b++;
    return !*a && !*b;
}

/* blanks and line ends off both ends, then a pair of quotes around the whole, as Windows reads
   a value */
static char *probe_trim(char *s)
{
    size_t n;

    while (*s == ' ' || *s == '\t')
        s++;
    n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n' ||
                 s[n - 1] == 0x1A))
        s[--n] = 0;
    return s;
}

static char *probe_bare(char *s)
{
    size_t n = strlen(s);

    if (n > 1 && (*s == '"' || *s == '\'') && s[n - 1] == *s) {
        s[n - 1] = 0;
        s++;
    }
    return s;
}

/* each key Windows lists for the section has been met in the file: the list's names that were
   met are blanked with 1 */
static int probe_all_met(const char *list)
{
    for (; *list; list += strlen(list) + 1)
        if (*list != 1 && *list != ';')   /* a comment with a "=" is no key */
            return 0;
    return 1;
}

/* every entry of the name in the list blanked: 1 where there was one unmet. Windows lists a
   key as often as the section has it, [386Enh]'s device lines among them, and answers each
   with the first one's value */
static int probe_meet(char *list, const char *key)
{
    int met = 0;

    for (; *list; list += strlen(list) + 1)
        if (*list != 1 && probe_same(list, key)) {
            memset(list, 1, strlen(list));
            met = 1;
        }
    return met;
}

/* 0 where, after the flush, the file says what Windows says: every key of every section the
   file has, and no key more in those sections. -1 where it does not, or cannot be read. A
   section Windows would have and the file not at all is not seen */
static int ini_probe(const struct probe_ini *p)
{
    static char line[PROBE_LINE], list[PROBE_KEYS], value[PROBE_LINE];
    static char secs[PROBE_SECS][40];
    FILE *f;
    int nsecs = 0, in = 0, i, r = 0, whole = 1;
    char *s, *eq, *end;
    const char *sec = NULL;

    p->flush(p->ctx);
    f = fopen(p->path, "rb");
    if (!f)
        return -1;
    while (!r && fgets(line, sizeof(line), f)) {
        int rest = !whole;              /* the tail of a line longer than the buffer */

        whole = strchr(line, '\n') != NULL || strlen(line) < sizeof(line) - 1;
        if (rest)
            continue;
        s = probe_trim(line);
        if (*s == '[' && (end = strchr(s, ']')) != NULL) {
            if (in && !probe_all_met(list))
                r = -1;
            *end = 0;
            s++;
            in = strlen(s) < sizeof(secs[0]) && nsecs < PROBE_SECS;
            /* Windows reads the first section of a name */
            for (i = 0; in && i < nsecs; i++)
                if (probe_same(secs[i], s))
                    in = 0;
            if (in) {
                strcpy(secs[nsecs], s);
                sec = secs[nsecs++];
                memset(list, 0, sizeof(list));
                /* a list cut short is not held against the file */
                if (p->get(p->ctx, sec, NULL, "", list, sizeof(list)) >= (int)sizeof(list) - 2)
                    memset(list, 0, sizeof(list));
            }
        } else if (in && *s != ';' && (eq = strchr(s, '=')) != NULL) {
            *eq++ = 0;
            s = probe_trim(s);
            /* the first line of a key is the one Windows answers with */
            i = probe_meet(list, s);
            p->get(p->ctx, sec, s, PROBE_NONE, value, sizeof(value));
            if (!strcmp(value, PROBE_NONE))
                r = -1;                 /* deleted in Windows, still on the disk */
            else if (i && whole && strcmp(value, probe_bare(probe_trim(eq))) &&
                     strcmp(value, probe_trim(eq)))
                r = -1;
        }
    }
    if (!r && in && !probe_all_met(list))
        r = -1;
    if (ferror(f))
        r = -1;
    fclose(f);
    return r;
}

#endif
