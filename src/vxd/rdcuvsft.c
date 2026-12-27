/* rdcuvsft.c - DOS's system file table and FCB table walked for a file open on
   one of the drives of a device about to be removed (design record 0010,
   section 24.4). The layouts are those of DOS 4 and later and FreeDOS: from the
   List of Lists a far pointer to the first block of each table (+4, the system
   file table; +1Ah, the FCB table); a block is the next block's far pointer
   (offset FFFFh: none), a word of entries and the entries of 59 bytes, each
   with its count of handles (+0, 0 free) and its device information word (+5:
   bit 15 a remote file, bit 7 a character device, bits 0 to 5 the drive).

   Written new in rdc-usb-dos; not from WINUSB. It only reads, through the
   caller's read; anything it cannot read or follow is "cannot be told". */
#include "rdcuvsft.h"

#define ENTRY_BYTES     59
#define MOST_BLOCKS     64
#define MOST_ENTRIES    255

static unsigned long linear_of(const unsigned char *p)
{
    return ((unsigned long)(p[2] | (unsigned)p[3] << 8) << 4) + (p[0] | (unsigned)p[1] << 8);
}

/* one table from the far pointer at head */
static int table(rdcu_sft_read_fn read, void *context, unsigned long head, unsigned long drives)
{
    unsigned char far_[4], block[6], entry[7];
    unsigned long at;
    unsigned blocks, count, i, info;

    if (!read(context, head, far_, 4)) return RDCU_SFT_UNKNOWN;
    for (blocks = 0; blocks < MOST_BLOCKS; blocks++) {
        if (far_[0] == 0xFF && far_[1] == 0xFF) return RDCU_SFT_NONE;
        at = linear_of(far_);
        if (at == 0 || !read(context, at, block, 6)) return RDCU_SFT_UNKNOWN;
        count = block[4] | (unsigned)block[5] << 8;
        if (count > MOST_ENTRIES) return RDCU_SFT_UNKNOWN;
        for (i = 0; i < count; i++) {
            if (!read(context, at + 6 + (unsigned long)i * ENTRY_BYTES, entry, 7)) return RDCU_SFT_UNKNOWN;
            if (!(entry[0] | entry[1])) continue;
            info = entry[5] | (unsigned)entry[6] << 8;
            if (info & 0x8080) continue;
            if ((info & 0x3F) < 32 && (drives & (1UL << (info & 0x3F)))) return RDCU_SFT_OPEN;
        }
        far_[0] = block[0];
        far_[1] = block[1];
        far_[2] = block[2];
        far_[3] = block[3];
    }
    return RDCU_SFT_UNKNOWN;            /* a chain that does not end */
}

int rdcu_sft_open(rdcu_sft_read_fn read, void *context, unsigned long lol, unsigned long drives)
{
    int files, fcbs;
    if (lol == 0) return RDCU_SFT_UNKNOWN;
    files = table(read, context, lol + 4, drives);
    if (files == RDCU_SFT_OPEN) return files;
    fcbs = table(read, context, lol + 0x1A, drives);
    if (fcbs == RDCU_SFT_OPEN) return fcbs;
    return files != RDCU_SFT_NONE ? files : fcbs;
}
