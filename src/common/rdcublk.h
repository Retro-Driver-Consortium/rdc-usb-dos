/* rdcublk.h - what the body's block layer (rdcublk.c, WINUSB's blk.c arrived)
   asks of its host, on the DOS host of the fourth milestone.

   Written new in rdc-usb-dos (design record 0002, section 4.5); not from WINUSB.
   WINUSB's blk.c includes its core.h and reads WINUSB's control block (its
   inc/winapi.h, struct wincb), neither of which is carried (D28). In their
   place: struct blkdev and struct winunit with the fields blk.c reads (their
   meaning as WINUSB's), a control block of this host's own form with only the
   fields blk.c reads, WINUSB's constants that blk.c names, and the helpers
   blk.c calls, each mapped onto rdc-usb-core's interim seam or this image.

   The control block lives in the shell's resident part (rdcures.inc, rdcu_cb),
   where DOS reads the units' BPBs and labels by far pointer; the image reaches
   it by its linear address (cb_lin). Its layout is shared with the shell: the
   offsets checked below are the shell's CB_ equates. */
#ifndef RDCUBLK_H
#define RDCUBLK_H

#include "rdcucpu.h"

#define WIN_MAXUNITS    16          /* WINUSB: 24 */
#define UT_NONE         0
#define UT_FIXED        1
#define UT_SLOT         2
#define US_PRESENT      0x01
#define US_CHANGED      0x02
#define US_WPROT        0x04
#define US_EJECTED      0x08
#define US_FOREIGN      0x10        /* a file system DOS cannot mount: a small empty read-only volume */
#define US_TAKEN        0x20        /* the drive letter of the slot went to another driver */
#define US_DROPW        0x40        /* not WINUSB's: a write to the changed unit was refused once; the next are
                                       dropped (record 0002, section 4.11). Read only beside US_CHANGED, kept
                                       through the disk's going and coming, and cleared when DOS builds the
                                       unit's BPB */
#define US_ASKED        0x80        /* not WINUSB's: the media check answered "changed" for the disk that is
                                       there; the next answer "don't know" until DOS builds the BPB (record
                                       0002, section 4.11). Cleared at a change and at the build */

#define OPT_ALL         0x0008      /* WINUSB's option: also the partitions DOS already has; never set here */
#define OPT2_NODISK     0x0001      /* WINUSB's option: no drive letters; never set here */

#define DK_AHCI         1
#define DK_NVME         2
#define DK_USB          3
#define DK_IDE          4

#define PM_DOS          1
#define plat_mode       PM_DOS

#define BOUNCE_SIZE     0x10000UL
#define CORENAME_STR    "RDCUDOS"

#define MIN(a, b)       ((a) < (b) ? (a) : (b))

struct winunit {                    /* 64 bytes, WINUSB's fields */
    u8 type;                        /* 0  UT_ */
    u8 state;                       /* 1  US_ */
    u8 disk;                        /* 2  the disk's index, 0xFF none */
    u8 part;                        /* 3  the partition's number on the disk */
    u32 key;                        /* 4  the disk's identity */
    u32 key2;                       /* 8 */
    u32 lba;                        /* 12 the partition's start, 512-byte sectors */
    u32 sectors;                    /* 16 its size */
    u32 serial;                     /* 20 the volume's serial number */
    u8 media;                       /* 24 */
    u8 ptype;                       /* 25 the partition type byte */
    u8 gen;                         /* 26 bumps at every media change */
    u8 lba_hi;                      /* 27 the start's bits 32-39 */
    u8 bpb[25];                     /* 28 the DOS 3.31 BPB */
    u8 label[11];                   /* 53 the volume label */
};

struct winmount {                   /* a partition DOS has as a drive through the BIOS (INT 2Fh 0803h) */
    u8 biosdrv;
    u8 pad[3];
    u32 start;
};

#define CB_MAXBIOS      8

/* The DOS shell's resident INT 13h map and AH=48h capacity fields.
   The boot loader supplies only the number map. */
struct rdcu_i13disks {
    u8 disk[CB_MAXBIOS];
    u32 sectors[CB_MAXBIOS];
    u32 sectors_hi[CB_MAXBIOS];
    /* design record 0051, sections 4.1 and 4.2; the DOS shell's alone (mode 1) */
    u8 hold;                        /* +72 the shell: the hold is on */
    u8 held[CB_MAXBIOS];            /* +73 the number is held; 0: the BIOS's, never matched (the image from the
                                       device path; the shell where the BIOS still reads the disk) */
    u8 done;                        /* +81 the image: its match is made */
    u8 amb;                         /* +82 the image: bit k, BIOS disk k not told from another by its match */
    u8 none;                        /* +83 bit k, a disk of a controller taken, matched to none (the image; the
                                       shell where the BIOS reads it no more) */
    /* design record 0051, section 4.4: INT 13h 48h's CHS fields as the BIOS gave them at
       INIT, written by the image from the shell's read; sectors per track 0: not given */
    u32 p48c[CB_MAXBIOS];           /* +84 cylinders */
    u16 p48h[CB_MAXBIOS];           /* +116 heads */
    u16 p48s[CB_MAXBIOS];           /* +132 sectors per track */
};

struct wincb {                      /* the shell's rdcu_cb; offsets as its CB_ equates */
    u8 nunits;                      /* 0  units reported to DOS */
    u8 firstdrive;                  /* 1  the drive of unit 0, 0 = A: */
    u8 slotreq;                     /* 2  /R:n; bit 7: the default, which grows (WINUSB's rule) */
    u8 nfixed;                      /* 3 */
    u8 nslots;                      /* 4 */
    u8 nbios;                       /* 5  BIOS hard disks */
    u8 nmounted;                    /* 6  entries of mounted[]; 0xFF: FreeDOS, every FAT partition */
    u8 bds_whole;                   /* 7  1: mounted[] is DOS's whole list (record 0012, question 190) */
    u16 dosver;                     /* 8  major in the high byte */
    u16 drvseg;                     /* 10 the shell's segment */
    u32 cb_lin;                     /* 12 this block's linear address */
    u16 opts;                       /* 16 */
    u16 opts2;                      /* 18 */
    u16 bpbptr[WIN_MAXUNITS];       /* 20 the BPB pointer array INIT returns */
    u8 biosgeom[CB_MAXBIOS][4];     /* 52 BIOS disk 80h + k by INT 13h 08h: cylinders (a word), heads, sectors */
    struct winmount mounted[16];    /* 84 */
    struct winunit units[WIN_MAXUNITS]; /* 212 */
};
#define WIN_BPBXOFF     (212 + 64 * WIN_MAXUNITS)       /* the full BPBs (FAT32: 53 bytes) follow the block */
#define WIN_BPBXSIZE    64
#define WIN_CBTOTAL     (WIN_BPBXOFF + WIN_BPBXSIZE * WIN_MAXUNITS)

extern struct wincb *cb;

/* ---- the block layer's disks (WINUSB's core.h, its fields) ---- */
struct blkdev;
/* A write may have reached the medium. The block layer must end this request. */
#define BLK_WRITE_UNCERTAIN (-4)

struct blkops {
    int (*rw)(struct blkdev *d, u64 lba, u32 cnt, void *buf, int write);
    int (*flush)(struct blkdev *d);
    int (*ready)(struct blkdev *d);
};
#define BLK_LOST    3           /* failed writes kept apart; more share the last place */

struct blkdev {
    struct blkops *ops;
    void *priv;
    u32 key;                        /* identity: the storage core's slot identity */
    u32 key2;
    u64 sectors;                    /* device sectors */
    u32 ssize;                      /* device sector size */
    u32 maxxfer;                    /* largest rw call, sectors */
    u8 kind;                        /* DK_ */
    u8 removable;
    u8 present;
    u8 wprot;
    u8 shared;                      /* BIOS disk 80h + shared - 1 is this disk; 0 none */
    u8 index;
    u16 owner;
    u8 cdrom;
    u8 past;                        /* not WINUSB's: partitions of its table past its end, given no letter
                                       (design record 0063, section 2.1), as last scanned */
    char model[41];
    char serial[21];
    u32 errors;
    u32 reads, writes;
    u32 crc0;                       /* not WINUSB's: the CRC-32 of the disk's first 512 bytes, as last read
                                       or written; 0 not known (design record 0010, section 9) */
};

/* design record 0002, section 4.55: what may not be on a disk, kept by the disk's identity,
   sector count and sector size, never by its slot; sectors 0: not known, no disk's */
#define BLK_MARKS   8
#define BLK_UNNAMED 24          /* bits for the losses past the table */
void blk_lost_set(u32 key, u32 key2, u64 sectors, u32 ssize);      /* marked whole */
/* a write of the sectors [from, to) to d made, or failed */
void blk_lost_note(struct blkdev *d, u64 from, u64 to, int failed);
int blk_lost_has(u32 key, u32 key2, u64 sectors, u32 ssize);
/* 1 where it may and no flush has answered so since the mark was made: a flush tells it
   once, and the mark stays for the disk's removal */
int blk_lost_flush(u32 key, u32 key2, u64 sectors, u32 ssize);
/* 1 where it may, and forgotten with that: the caller's answer tells it */
int blk_lost_take(u32 key, u32 key2, u64 sectors, u32 ssize);
/* a removal begins: what the one before told is forgotten; or its answer reached nobody,
   and the same disks' losses are owed again */
void blk_lost_heard(void);
void blk_lost_unheard(void);
/* the mark at place n < BLK_MARKS, 0 where free; the bits of the losses past the
   table; every mark forgotten and those bits set as given */
int blk_lost_row(unsigned n, u32 *key, u32 *key2, u64 *sectors, u32 *ssize);
int blk_lost_flushed(unsigned n);        /* row n: a flush has told it */
u32 blk_lost_unnamed(void);
void blk_lost_reset(u32 unnamed_bits);
/* a host's word that has arrived and is not yet in the marks, taken before any of them is
   read or made (the DOS driver's after a hand-over); NULL: none */
extern void (*blk_lost_sync)(void);
/* a write request of DOS's that was never made: 0 where the packet is no write, or its
   unit has no disk now */
int blk_dos_dropped(const u8 *pkt);

int blk_register(struct blkdev *d);
void blk_unregister(struct blkdev *d);
void blk_flush_all(void);         /* every present disk's flush (record 0002, section 4.28) */
int blk_read_abs(struct blkdev *d, u64 lba512, u32 cnt512, void *buf);
int blk_write_abs(struct blkdev *d, u64 lba512, u32 cnt512, const void *buf);
int blk_dos_request(u8 *pkt);
void blk_init(void);
void blk_scan_fixed(void);
#ifdef RDCU_POLL_CLASSES
void blk_keep_units(u32 mask);       /* the DOS driver, around Windows: rdcuback.c */
void blk_adopt_units(void);          /* the enhanced mode VxD, in place of blk_scan_fixed */
void blk_attach(struct blkdev *d);   /* a disk registered while blk_dosunits was 0 given its units */
#endif
int blk_count(void);
struct blkdev *blk_get(int i);
int blk_has_bpb(struct blkdev *d, const u8 *bpb);
extern int blk_dosunits;
extern u8 *bounce;
extern void (*blk_poll_hook)(void);

/* ---- what blk.c calls, on this host (rdcustor.c) ---- */
void kprintf(const char *fmt, ...);
#define dbg_level       rdcu_blk_debug
extern int rdcu_blk_debug;
#define DBG(...)        do { if (dbg_level) kprintf(__VA_ARGS__); } while (0)
void *rdcu_memcpy(void *d, const void *s, u32 n);
void *rdcu_memset(void *d, int c, u32 n);
int rdcu_memcmp(const void *a, const void *b, u32 n);
#define memcpy          rdcu_memcpy
#define memset          rdcu_memset
#define memcmp          rdcu_memcmp
u32 crc32(u32 crc, const void *p, u32 n);
void *kmalloc_align(u32 size, u32 align);
void *plat_rm(u32 segoff);
void plat_unit_changed(int unit);
/* a write to drive `letter` was answered as done and not made: say so. 0: the screen
   shows no text now, ask again */
int plat_lost_say(int letter);

/* the 64-bit arithmetic of blk.c's sector numbers, without the C library
   (roadmap question 15): Open Watcom calls its library for these */
u64 rdcu_mul64(u64 a, u32 b);
u64 rdcu_divq64(u64 a, u32 b);
u32 rdcu_mod64(u64 a, u32 b);
u64 rdcu_shl64(u64 a, int n);
u64 rdcu_shr64(u64 a, int n);

/* the take-over's match of a disk to a BIOS disk (record 0002, section 4.5),
   in place of WINUSB's match_bios */
void rdcu_bios_match(struct blkdev *d);
/* design record 0052, section 13, point 0: BIOS hard disk k as the reader
   read it, its valid EDD 3.0 path's PCI location plus 1 in *pci (0 none);
   0 where disk k was not read */
int rdcu_bios_path(u32 k, u32 *pci);
/* INT 13h 08h's count of hard disks as the BIOS gave it, before the shell's
   clamp to CB_MAXBIOS, in *n: 1 where the call was made and did not fail */
int rdcu_bios_count(u32 *n);

#endif
