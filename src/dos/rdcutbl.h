/* rdcutbl.h - the loading of the Thunderbolt and USB4 part's entries
   (rdcutbb.c; design record 0055, section 6.3). */
#ifndef RDCUTBL_H
#define RDCUTBL_H

/* Before the first use of the part: own is rdcu_params' own word. */
void rdcu_tbp_load(unsigned own);

#endif /* RDCUTBL_H */
