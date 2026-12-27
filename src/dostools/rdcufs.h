/*
 * rdcufs.h - partition tables and file system recognition for the DOS tool (design
 * record 0012, section 8), shared with the host test. From WINUSB 1.2's
 * src/tools/winfs.h (commit 931b07f), its lines placed by scripts/arrival/dos-ranges.json.
 */
#ifndef RDCUFS_H
#define RDCUFS_H

#include "rdcufmt.h"

/* reads cnt device sectors starting at lba into buf (size bytes); 0 = success */
typedef int (*fs_readfn)(void *ctx, unsigned long lba, unsigned cnt, unsigned char *buf, unsigned size);

struct fswork {
    unsigned char sec[8192];
    unsigned char blk[4096];
    unsigned char gsec[4096];   /* GPT entry sector, kept while partitions are examined */
};

struct fsdisk {
    struct fswork *work;
    fs_readfn      read;
    void          *ctx;
    unsigned long  ssize;       /* device sector size */
    unsigned long  sectors;     /* device sectors (0xFFFFFFFF when larger) */
    int            index;       /* core disk index, for the drive letters */
    const struct rdcu_unit *units;
    int            nunits;
    int            firstdrive;
};

/* partition table and the file system of every partition */
void win_partitions(struct sbuf *s, const struct fsdisk *d);

/* file system at device sector start (nsect sectors): name and version into out, volume label into label */
int win_fsdetect(const struct fsdisk *d, unsigned long start, unsigned long nsect, char *out, int outmax,
                 char *label, int lblmax);

/* "7.45 GB" style size of n sectors of ssize bytes */
void win_size(char *out, unsigned long n, unsigned long hi, unsigned long ssize);

#endif
