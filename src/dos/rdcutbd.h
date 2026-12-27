/* rdcutbd.h - RDCUCORE.BIN: the Thunderbolt and USB4 host interfaces and the
   PCI Express hot plug ports found in the scan of PCI, and the hot plug's
   grant (rdcutbd.c; design record 0034, sections 2 and 5; roadmap tasks 10.1
   and 10.8).

   Written new in rdc-usb-dos; not from WINUSB. Pure: the configuration space
   is read through the caller's function, nothing is written. Plain C types
   only, so that a unit of the image on the interim seam and a unit on the
   contract may both include it. */
#ifndef RDCUTBD_H
#define RDCUTBD_H

#define RDCU_TBD_HOSTS_MAX  4u          /* host interfaces served; a further one counted and logged */
#define RDCU_TBD_PORTS_MAX  16u         /* rdc-usb-core's RDCU_PCIHP_PORTS_MAX */

/* A function's location, as rdc-usb-core's RDCU_PCIHP_LOC makes it. */
#define RDCU_TBD_LOC(bus, dev, fn)  ((((unsigned long)(bus) & 0xFFUL) << 8) | \
                                     (((unsigned long)(dev) & 0x1FUL) << 3) | \
                                     ((unsigned long)(fn) & 0x7UL))

/* The dword at `off` (a multiple of 4, below 100h) of the function at `loc`;
   all ones where no function answers. */
typedef unsigned long (*rdcu_tbd_read)(void *ctx, unsigned long loc, unsigned off);

/* Why a host interface found is not served. */
#define RDCU_TBD_OK         0u
#define RDCU_TBD_BAR_ABOVE  1u          /* BAR0 lies above 4 GB (task 1.6) */
#define RDCU_TBD_BAR_NONE   2u          /* BAR0 holds no memory address */

struct rdcu_tbd_host {
    unsigned long loc;
    unsigned long id;                   /* dword 00h: vendor 15:0, device 31:16 */
    unsigned long cls;                  /* dword 08h 31:8, the class code */
    unsigned long subsys;               /* dword 2Ch */
    unsigned long bar0;                 /* the address, BAR0's flag bits cleared */
    const char *name;                   /* the name rdc-usb-core's table gives it */
    unsigned why;                       /* RDCU_TBD_*: OK where served */
};

struct rdcu_tbd {
    unsigned nhosts;                    /* host interfaces kept in host[], served or not */
    unsigned seen_hosts;                /* every one matched, the ones past host[] included */
    unsigned served;                    /* those of host[] whose why is RDCU_TBD_OK */
    struct rdcu_tbd_host host[RDCU_TBD_HOSTS_MAX];
    unsigned nports;                    /* hot plug capable ports kept in port[] */
    unsigned seen_ports;                /* every one found, the ones past port[] included */
    unsigned long port[RDCU_TBD_PORTS_MAX];
};

/* Reads each of the `n` locations: a type 0 function that rdc-usb-core's
   TbtHwMatch takes is a host interface, a type 1 function that is a Root or
   Downstream Port with Slot Implemented and Hot-Plug Capable is a port the
   hot plug may watch. Both in the order of `locs`. */
void rdcu_tbd_scan(struct rdcu_tbd *t, const unsigned long *locs, unsigned n,
                   rdcu_tbd_read rd, void *ctx);

/* The ports granted to the hot plug, written to `out` (RDCU_TBD_PORTS_MAX
   entries), their count returned: every port found when /PCIHP is given, or
   when /NOTB is not and a host interface is served; else none (WINUSB 1.2's
   rule, record 0034, section 5). */
unsigned rdcu_tbd_grant(const struct rdcu_tbd *t, int pcihp, int notb, unsigned long *out);

#endif
