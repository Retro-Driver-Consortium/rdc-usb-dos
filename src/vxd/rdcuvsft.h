/* rdcuvsft.h - whether a file is open on a drive, from one virtual machine's
   view of DOS's file tables (design record 0010, section 24.4). */
#ifndef RDCUVSFT_H
#define RDCUVSFT_H

#define RDCU_SFT_NONE           0       /* no file open on the drives */
#define RDCU_SFT_OPEN           1
#define RDCU_SFT_UNKNOWN        2       /* cannot be told */

/* n bytes at a linear address of the machine; 0: not read */
typedef int (*rdcu_sft_read_fn)(void *context, unsigned long linear, void *to, unsigned n);

/* lol: the List of Lists' linear address; drives: a bit each, bit 0 A: */
int rdcu_sft_open(rdcu_sft_read_fn read, void *context, unsigned long lol, unsigned long drives);

#endif
