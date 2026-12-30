/*
 * rdcugrpf.h - a Program Manager group file of Windows 3.0 and 3.1 read item by item, so that
 * only a group whose every item is Setup's own is deleted (design record 0009, section 4.11).
 * Written new in rdc-usb-dos; a header, so that RDCUGRP.EXE, the uninstaller and the host test
 * read the same lines.
 *
 * The file: "PMCC"; at 22 the offset of the group's name; at 32 the count of items, and from 34
 * the offset of each, 0 an empty place; an item's command at the offset its word at 20 gives.
 */
#ifndef RDCUGRPF_H
#define RDCUGRPF_H

/* n bytes of the file from at into b: 0, or -1 */
typedef int (*grpf_read)(void *ctx, unsigned at, void *b, unsigned n);

#define GRPF_UNREAD (-1)        /* not a group file that can be read through */
#define GRPF_OTHER  0           /* a group of another name */
#define GRPF_OURS   1           /* of the name, each item Setup's, the uninstall item among them */
#define GRPF_MIXED  2           /* of the name, with another item, or none */

#define GRPF_ITEMS  200

static int grpf_word(grpf_read rd, void *ctx, unsigned at, unsigned *v)
{
    unsigned char b[2];

    if (rd(ctx, at, b, 2))
        return -1;
    *v = b[0] | (unsigned)b[1] << 8;
    return 0;
}

static int grpf_string(grpf_read rd, void *ctx, unsigned at, char *out, unsigned max)
{
    unsigned i;

    for (i = 0; i < max; i++) {
        if (rd(ctx, at + i, out + i, 1))
            return -1;
        if (!out[i])
            return 0;
    }
    return -1;
}

static char grpf_up(char c)
{
    return c >= 'a' && c <= 'z' ? (char)(c - 32) : c;
}

static int grpf_same(const char *a, const char *b)
{
    while (*a && grpf_up(*a) == grpf_up(*b))
        a++, b++;
    return !*a && !*b;
}

/* 1 where s ends in end, case not counted, at the start of s or after a \ or a : */
static int grpf_ends(const char *s, const char *end)
{
    unsigned n = 0, k = 0;

    while (s[n])
        n++;
    while (end[k])
        k++;
    return n >= k && grpf_same(s + n - k, end) &&
           (n == k || end[0] == '\\' || s[n - k - 1] == '\\' || s[n - k - 1] == ':');
}

/* command split: its program in first, the rest returned */
static const char *grpf_split(const char *command, char first[128])
{
    const char *p = command;
    unsigned n = 0;

    while (*p == ' ')
        p++;
    while (*p && *p != ' ' && n < 127)
        first[n++] = *p++;
    first[n] = 0;
    while (*p == ' ')
        p++;
    return p;
}

/* 1 where path is the file name in the folder of n bytes of folder, case not counted */
static int grpf_in(const char *path, const char *folder, unsigned n, const char *name)
{
    unsigned i;

    for (i = 0; i < n; i++)
        if (grpf_up(path[i]) != grpf_up(folder[i]))
            return 0;
    return grpf_same(path + n, name);
}

/* 1 where command is the uninstall item's, which nobody makes by hand:
   "folder\RDCUGRP.EXE /U folder\RDCUUNI.EXE". n takes the folder's length with its slash,
   and folder the command, which begins with it */
static int grpf_uninstall(const char *command, char folder[128], unsigned *n)
{
    char first[128];
    const char *p = grpf_split(command, first);
    unsigned i, k = 0;

    for (i = 0; first[i]; i++)
        if (first[i] == '\\' || first[i] == ':')
            k = i + 1;
    if (!k || !grpf_same(first + k, "RDCUGRP.EXE") || p[0] != '/' || grpf_up(p[1]) != 'U' ||
        p[2] != ' ' || !grpf_in(p + 3, first, k, "RDCUUNI.EXE"))
        return 0;
    for (i = 0; i < k; i++)
        folder[i] = first[i];
    *n = k;
    return 1;
}

/* 1 where command is one Setup gives an item beside the uninstall item of the folder
   (rdcusetu.c, grp_make): a program of the package there with nothing after it, or Notepad with
   that folder's manual. Another's shortcut to a file of the same name is not */
static int grpf_ours_command(const char *command, const char *folder, unsigned n)
{
    static const char *const program[] = { "RDCUTR16.EXE", "RDCUMIX.EXE", "RDCUCAM.EXE" };
    char first[128];
    const char *p = grpf_split(command, first);
    unsigned i;

    for (i = 0; i < sizeof(program) / sizeof(program[0]); i++)
        if (!*p && grpf_in(first, folder, n, program[i]))
            return 1;
    return grpf_ends(first, "NOTEPAD.EXE") &&
           (grpf_in(p, folder, n, "RDCUSB.TXT") || grpf_in(p, folder, n, "MANUALS\\INDEX.TXT"));
}

/* the command of item i (from 0): 1, 0 where the place is empty, -1 */
static int grpf_command(grpf_read rd, void *ctx, unsigned i, char *out, unsigned max)
{
    unsigned item, at;

    if (grpf_word(rd, ctx, 34 + 2 * i, &item))
        return -1;
    if (!item)
        return 0;
    if (grpf_word(rd, ctx, item + 20, &at) || at < 34 || grpf_string(rd, ctx, at, out, max))
        return -1;
    return 1;
}

#ifndef GRPF_NO_KIND
static int grpf_kind(grpf_read rd, void *ctx, const char *name)
{
    char sig[4], s[160], folder[128];
    unsigned at, count, i, n = 0, found = 0, again = 0;
    int r;

    if (rd(ctx, 0, sig, 4) || sig[0] != 'P' || sig[1] != 'M' || sig[2] != 'C' || sig[3] != 'C' ||
        grpf_word(rd, ctx, 22, &at) || at < 34 || grpf_string(rd, ctx, at, s, sizeof(s)))
        return GRPF_UNREAD;
    if (!grpf_same(s, name))
        return GRPF_OTHER;
    if (grpf_word(rd, ctx, 32, &count) || count > GRPF_ITEMS)
        return GRPF_UNREAD;
    for (i = 0; i < count; i++) {
        r = grpf_command(rd, ctx, i, s, sizeof(s));
        if (r < 0)
            return GRPF_UNREAD;
        if (r && !found && grpf_uninstall(s, folder, &n))
            found = i + 1;
    }
    if (!found)
        return GRPF_MIXED;
    for (i = 0; i < count; i++) {
        r = grpf_command(rd, ctx, i, s, sizeof(s));
        if (r < 0)
            return GRPF_UNREAD;
        if (r && i != found - 1 && !grpf_ours_command(s, folder, n))
            again = 1;
    }
    return again ? GRPF_MIXED : GRPF_OURS;
}
#endif

#ifdef GRPF_WITH_HAS
#define GRPF_HAS      1         /* grpf_has: a group of the name with that command */
#define GRPF_LACKS    2         /* a group of the name without it */
#define GRPF_BROKEN (-2)        /* of the name, and its items cannot be read */

/* for Windows 3.0, which cannot say what a group holds, asked only so that an item is not added
   a second time: GRPF_OTHER, GRPF_HAS, GRPF_LACKS, GRPF_BROKEN, or GRPF_UNREAD where the name
   itself cannot be read */
static int grpf_has(grpf_read rd, void *ctx, const char *name, const char *command)
{
    char sig[4], s[160];
    unsigned at, count, i;
    int r, has = GRPF_LACKS;

    if (rd(ctx, 0, sig, 4) || sig[0] != 'P' || sig[1] != 'M' || sig[2] != 'C' || sig[3] != 'C' ||
        grpf_word(rd, ctx, 22, &at) || at < 34 || grpf_string(rd, ctx, at, s, sizeof(s)))
        return GRPF_UNREAD;
    if (!grpf_same(s, name))
        return GRPF_OTHER;
    if (grpf_word(rd, ctx, 32, &count) || count > GRPF_ITEMS)
        return GRPF_BROKEN;
    for (i = 0; i < count; i++) {
        r = grpf_command(rd, ctx, i, s, sizeof(s));
        if (r < 0)
            return GRPF_BROKEN;
        if (r && grpf_same(s, command))
            has = GRPF_HAS;
    }
    return has;
}
#endif

#ifdef GRPF_WITH_REPLY
/* Program Manager's answer about a group (Windows 3.1): a line for the group, then one for each
   item, "title","command",... . A field into out, quoted or not; the byte after its comma */
static const char *grpf_field(const char *p, char *out, unsigned max)
{
    unsigned n = 0;
    int quoted = *p == '"';

    if (quoted)
        p++;
    while (*p && *p != '\r' && *p != '\n' && (quoted ? *p != '"' : *p != ',')) {
        if (n < max - 1)
            out[n++] = *p;
        p++;
    }
    out[n] = 0;
    if (quoted && *p == '"')
        p++;
    return *p == ',' ? p + 1 : p;
}

/* the item's line after p, or NULL: its title and command */
static const char *grpf_line(const char *p, char title[128], char command[160])
{
    while (*p && *p != '\n')
        p++;
    if (!*p || !p[1] || p[1] == '\r')
        return NULL;
    p++;
    grpf_field(grpf_field(p, title, 128), command, 160);
    return p;
}

static int grpf_reply_items(const char *reply)
{
    char title[128], command[160];
    int n = 0;

    while ((reply = grpf_line(reply, title, command)) != NULL)
        n++;
    return n;
}

/* the installation folder, with its slash, from the uninstall item: 1, or 0 with none */
static int grpf_reply_folder(const char *reply, char folder[128], unsigned *n)
{
    char title[128], command[160];

    while ((reply = grpf_line(reply, title, command)) != NULL)
        if (grpf_uninstall(command, folder, n))
            return 1;
    return 0;
}

static int grpf_reply_ours(const char *command, const char *folder, unsigned n)
{
    char own[128];
    unsigned k;

    return grpf_uninstall(command, own, &k) || grpf_ours_command(command, folder, n);
}

/* 1 where an item of the group is not Setup's */
static int grpf_reply_foreign(const char *reply, const char *folder, unsigned n)
{
    char title[128], command[160];

    while ((reply = grpf_line(reply, title, command)) != NULL)
        if (!grpf_reply_ours(command, folder, n))
            return 1;
    return 0;
}

/* the items of this title: 0 none, 1 each of them Setup's, 2 one that is not */
static int grpf_reply_title(const char *reply, const char *name, const char *folder, unsigned n)
{
    char title[128], command[160];
    int r = 0;

    while ((reply = grpf_line(reply, title, command)) != NULL)
        if (grpf_same(title, name)) {
            if (!grpf_reply_ours(command, folder, n))
                return 2;
            r = 1;
        }
    return r;
}
#endif

#endif
