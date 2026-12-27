/* rdcuacfg.c - the sound test program's mixer settings file (roadmap task 8.7; question
   860): its name, the reading and the writing of the records, and the finding of a device's
   record. No interface call is here; the program fills the records from the interface and
   the host test (tests/dostool/audtest.c) runs this file as it is.

   The file's form is written new here; the record's fields are WINUSB 1.4-pre's `struct
   winvolrec` (its src/tools/audtest.c, SHA-256
   25ff43a2e43934aec5d423cfa0d53e2c18e87728b9bd060dd27ddcd3932667b7), whose file the
   program's `save_vols` writes. */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include "rdcuacfg.h"

static unsigned le16(const unsigned char *p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8);
}

static unsigned long le32(const unsigned char *p)
{
    return (unsigned long)p[0] | ((unsigned long)p[1] << 8) |
           ((unsigned long)p[2] << 16) | ((unsigned long)p[3] << 24);
}

static void put16(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}

static void put32(unsigned char *p, unsigned long v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}

int auc_path(char *out, unsigned size, const char *dir)
{
    unsigned n = 0;
    if (!size) return AUC_EPATH;
    out[0] = 0;
    if (dir) {
        while (dir[n]) {
            if (n + 1 >= size) {
                out[0] = 0;
                return AUC_EPATH;
            }
            out[n] = dir[n];
            n++;
        }
    }
    if (n && out[n - 1] != '\\' && out[n - 1] != ':') {
        if (n + 1 >= size) {
            out[0] = 0;
            return AUC_EPATH;
        }
        out[n] = '\\';
        n++;
    }
    if (n + sizeof(AUC_NAME) > size) {
        out[0] = 0;
        return AUC_EPATH;
    }
    strcpy(out + n, AUC_NAME);
    return AUC_OK;
}

int auc_read(const char *path, struct auc_vol *recs, int max, int *n)
{
    unsigned char h[AUC_HDR], r[AUC_REC];
    FILE *f;
    long sz;
    int cnt, i, j;
    if (n) *n = 0;
    f = fopen(path, "rb");
    /* Only an absent file can leave the current mixer settings in use silently. */
    if (!f) return errno == ENOENT ? AUC_ENOENT : AUC_EIO;
    if (fread(h, 1, AUC_HDR, f) != AUC_HDR) {
        fclose(f);
        return AUC_ENOTOURS;
    }
    if (memcmp(h, AUC_MAGIC, 8)) {
        fclose(f);
        return AUC_ENOTOURS;
    }
    if (le16(h + 8) != AUC_VERSION || le16(h + 10) != AUC_REC || le16(h + 14) != 0) {
        fclose(f);
        return AUC_EFORM;
    }
    cnt = (int)le16(h + 12);
    if (fseek(f, 0, SEEK_END) || (sz = ftell(f)) < 0) {
        fclose(f);
        return AUC_EIO;
    }
    if (sz != (long)AUC_HDR + (long)AUC_REC * cnt) {
        fclose(f);
        return AUC_EFORM;
    }
    if (max < 0 || cnt > max || cnt > AUC_MAX) {
        fclose(f);
        return AUC_EFULL;
    }
    if (cnt && fseek(f, AUC_HDR, SEEK_SET)) {
        fclose(f);
        return AUC_EIO;
    }
    for (i = 0; i < cnt; i++) {
        if (fread(r, 1, AUC_REC, f) != AUC_REC) {
            fclose(f);
            return AUC_EIO;
        }
        if (le16(r + 30) != 0) {
            fclose(f);
            return AUC_EFORM;
        }
        recs[i].key = le32(r);
        for (j = 0; j < AUC_VOLS; j++)
            recs[i].vol[j] = (unsigned long)le16(r + 4 + 4 * j) |
                             ((unsigned long)le16(r + 6 + 4 * j) << 16);
        recs[i].src = r[28];
        recs[i].mute = r[29];
    }
    fclose(f);
    if (n) *n = cnt;
    return AUC_OK;
}

int auc_write(const char *path, const struct auc_vol *recs, int n)
{
    unsigned char h[AUC_HDR], r[AUC_REC];
    FILE *f;
    int i, j;
    if (n < 0 || n > AUC_MAX) return AUC_EFULL;
    f = fopen(path, "wb");
    if (!f) return AUC_EIO;
    memset(h, 0, sizeof(h));
    memcpy(h, AUC_MAGIC, 8);
    put16(h + 8, AUC_VERSION);
    put16(h + 10, AUC_REC);
    put16(h + 12, (unsigned)n);
    if (fwrite(h, 1, AUC_HDR, f) != AUC_HDR) {
        fclose(f);
        return AUC_EIO;
    }
    for (i = 0; i < n; i++) {
        memset(r, 0, sizeof(r));
        put32(r, recs[i].key);
        for (j = 0; j < AUC_VOLS; j++) {
            put16(r + 4 + 4 * j, (unsigned)(recs[i].vol[j] & 0xFFFFUL));
            put16(r + 6 + 4 * j, (unsigned)((recs[i].vol[j] >> 16) & 0xFFFFUL));
        }
        r[28] = recs[i].src;
        r[29] = recs[i].mute;
        if (fwrite(r, 1, AUC_REC, f) != AUC_REC) {
            fclose(f);
            return AUC_EIO;
        }
    }
    if (fclose(f)) return AUC_EIO;
    return AUC_OK;
}

int auc_find(const struct auc_vol *recs, int n, unsigned long key)
{
    int i;
    for (i = 0; i < n; i++)
        if (recs[i].key == key) return i;
    return -1;
}
