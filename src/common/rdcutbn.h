/* rdcutbn.h - the converter of the Thunderbolt and USB4 view into the nodes of
   RDCU_FN_TBTREE (rdcutbn.c; design record 0034, section 7.1; roadmap task 10.7).

   Written new in rdc-usb-dos; not from WINUSB. Plain C types only, so that a unit
   on rdc-usb-core's contract (src/dos/rdcutb.c) may include it beside the core's
   rdcuhost.h, which src/include/rdcuapi.h does not go with. */
#ifndef RDCUTBN_H
#define RDCUTBN_H

/* the bytes of a node, rdcuapi.h's RDCU_TNO_BYTES */
#define RDCU_TBN_BYTES          64u

/* how much of the view follows a host node: rdcuapi.h's RDCU_TV_ values, held
   to them by rdcutbn.c */
#define RDCU_TBN_WHOLE          0u
#define RDCU_TBN_BUSY           1u
#define RDCU_TBN_NOTBUILT       2u
#define RDCU_TBN_NOHANDLE       3u
#define RDCU_TBN_SHORT          4u
#define RDCU_TBN_NOROOM         5u
#define RDCU_TBN_BADVIEW        6u

/* A host interface as the driver found it in the scan of PCI. */
struct rdcu_tbn_host {
    unsigned long loc;                  /* bus << 8 | device << 3 | function */
    unsigned long id;                   /* dword 00h: vendor 15:0, device 31:16 */
    const char *name;                   /* the name rdc-usb-core's table gives it, or 0 */
    unsigned state;                     /* RDCU_TBN_WHOLE where view holds its view, else why not */
};

/* The nodes of one host interface: its host node, then, where h->state is
   RDCU_TBN_WHOLE and view holds bytes bytes of rdc-usb-core's RdcuTbtView (its
   head, then its nodes), a node for each of the view's routers, adapters but the
   host interface's own, tunnels and devices, in the view's order. Writes at most
   max nodes of RDCU_TBN_BYTES each to out (out may be 0 where max is 0) and
   returns the number the whole answer has. A view that cannot be read (another
   version, a size not the core's, fewer bytes than its head says) gives the host
   node alone, marked RDCU_TBN_BADVIEW; a view of fewer nodes than it needs, the
   nodes it holds, marked RDCU_TBN_SHORT. Pure: it reads view and h and writes out
   alone. Where the core's rdcutbt.h has no view (before its contract 0.17) the
   host node alone, marked RDCU_TBN_NOTBUILT. */
unsigned rdcu_tbn_convert(const void *view, unsigned long bytes, const struct rdcu_tbn_host *h,
                          void *out, unsigned max);

#endif
