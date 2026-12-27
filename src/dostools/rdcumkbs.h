/* rdcumkbs.h - the sector and the order of writes of RDCUMKB.EXE, the program that makes a
   floppy or a primary partition start RDCUBOOT.BIN and undoes it (design record 0017,
   sections 9 and 10.7; roadmap task 15.5). Kept apart from DOS in rdcumkbs.c so that the host
   test (tests/dostool/mkbtest.c) runs the same code as the program: every disk access goes
   through struct mkb_ops, which rdcumkb.c fills with DOS's calls and the test with a fake.

   Written new in rdc-usb-dos. */
#ifndef RDCUMKBS_H
#define RDCUMKBS_H

#define MKB_SEC         512
#define MKB_CODE_AT     0x3E    /* the boot code, after the extended BPB */
#define MKB_FLOPPY_MIN  1440UL  /* 720 KB, the smallest floppy taken (section 9) */

#define MKB_LOADER      "RDCUBOOT.BIN"
#define MKB_CORE        "RDCUCORE.BIN"
#define MKB_CFG         "RDCUBOOT.CFG"
#define MKB_SAVE        "RDCUBOOT.SAV"

/* the answers of mkb_check, mkb_make and mkb_undo: 0 done, else why not */
#define MKB_OK          0
#define MKB_E_REMOTE    1       /* a network drive, SUBST, or not a local DOS drive */
#define MKB_E_SERVED    2       /* served by this package's driver or loader */
#define MKB_E_BOOT      3       /* the drive DOS started from (a partition) */
#define MKB_E_BPS       4       /* not of 512-byte sectors */
#define MKB_E_SIG       5       /* no boot signature */
#define MKB_E_FAT32     6       /* FAT32 (or a cluster count past FAT16's) */
#define MKB_E_LAYOUT    7       /* a BPB whose areas do not fit the drive */
#define MKB_E_FLOPPYFS  8       /* a floppy of FAT16 */
#define MKB_E_SMALL     9       /* a floppy of fewer than 1,440 sectors */
#define MKB_E_HIDDEN    10      /* a floppy whose BPB counts hidden sectors */
#define MKB_E_PRIMARY   11      /* no primary FAT12 or FAT16 entry of a BIOS disk holds it */
#define MKB_E_AMBIG     12      /* more than one does */
#define MKB_E_READ      13      /* the boot sector cannot be read */
#define MKB_E_FILE      14      /* a file of the package is missing beside the program */
#define MKB_E_NO        15      /* the question answered no */
#define MKB_E_COPY      16      /* a file not copied, or not the same once copied */
#define MKB_E_SAVE      17      /* RDCUBOOT.SAV not written */
#define MKB_E_WRITE     18      /* the boot sector not written, or not read back the same */
#define MKB_E_NOTOURS   19      /* /U: the sector there is not this package's */
#define MKB_E_NOSAVE    20      /* /U: no RDCUBOOT.SAV */
#define MKB_E_BADSAVE   21      /* RDCUBOOT.SAV unreadable, of another file system, or this package's */

/* what the program found of the drive before its boot sector is read */
struct mkb_drive {
    int letter;                 /* 0 for A: */
    int floppy;                 /* A: or B: */
    int remote;                 /* IOCTL 4409h: remote or SUBST, or the call failed */
    int boot;                   /* DOS started from it (INT 21h 3305h) */
    int served;                 /* a drive of this package's driver, or a disk its loader serves */
    int samedir;                /* the program runs from the drive's root directory */
};

/* the disk's side. Each answers 0 where done. */
struct mkb_ops {
    int (*read)(void *c, unsigned char *sec);           /* the drive's boot sector */
    int (*write)(void *c, const unsigned char *sec);    /* the drive's boot sector written */
    /* the primary entries of the BIOS's hard disks that start at the BPB's hidden sectors,
       are FAT12 or FAT16, at least as long as the BPB's count, and whose first sector is
       this one: their number; *type the partition type of the last */
    int (*primary)(void *c, const unsigned char *sec, int *type);
    int (*have)(void *c, const char *name);             /* 1: the file is beside the program */
    int (*copy)(void *c, const char *name);             /* from beside the program to the root */
    /* the root's file and the one beside the program: 0 the same, 1 not, -1 either unread */
    int (*compare)(void *c, const char *name);
    int (*saved)(void *c, unsigned char *sec);          /* RDCUBOOT.SAV: 0 read, 1 none, -1 not 512 bytes or unread */
    int (*save)(void *c, const unsigned char *sec);     /* RDCUBOOT.SAV written and read back */
    int (*remove)(void *c, const char *name);           /* deleted from the root: 0, 1 none, -1 failed */
    int (*ask)(void *c);                                /* 1: yes */
    void (*say)(void *c, const char *line, const char *arg);   /* a line; arg for its %s, or NULL */
};

/* 12 or 16 for a BPB that the boot sector and the loader read, *clusters its cluster count;
   else -MKB_E_BPS, -MKB_E_SIG, -MKB_E_FAT32 or -MKB_E_LAYOUT */
int mkb_fat(const unsigned char *sec, unsigned long *clusters);
/* the BPB's sector count */
unsigned long mkb_total(const unsigned char *sec);
/* the BPB's hidden sectors */
unsigned long mkb_hidden(const unsigned char *sec);
/* 1 if the sector is one this package wrote: its jump and the loader's name in its code */
int mkb_ours(const unsigned char *sec);
/* the new sector: the disk's BPB kept, the extended BPB made whole with the file system's
   type from the cluster count, and code's jump and boot code around it */
void mkb_merge(unsigned char *out, const unsigned char *disk, const unsigned char *code, int fat, int floppy);
/* the primary entries of a BIOS disk's sector 0 that start at lba, of a FAT12 or FAT16
   type, at least total sectors long: their number, *type the type of the last */
int mkb_mbr_find(const unsigned char *mbr, unsigned long lba, unsigned long total, int *type);
/* 1 for a partition type the loader's partition form takes: 01h, 04h, 06h, 0Eh */
int mkb_fat_type(int type);
/* the drive refused or taken (MKB_OK), *fat its FAT; sec its boot sector */
int mkb_check(const struct mkb_drive *d, const unsigned char *sec, int nprimary, int *fat);

/* the drive made a start disk, in the order of section 9: files copied and compared, the
   old sector saved, the new written and read back; everything said and asked first unless
   yes */
int mkb_make(const struct mkb_ops *op, void *c, const struct mkb_drive *d, const unsigned char *code, int yes);
/* /U: the saved sector put back where the sector there is this package's, then the files */
int mkb_undo(const struct mkb_ops *op, void *c, const struct mkb_drive *d, int yes);

#endif
