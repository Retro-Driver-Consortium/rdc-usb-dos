/* nvmodel.h - a model of an NVMe controller for the host tests of the DOS
   driver's NVMe core (design record 0052, section 15).

   Written new in rdc-usb-dos from the NVM Express Base Specification; test
   code, not a driver of this project. Its registers, its admin and NVM
   commands on an in-memory namespace, and the faults section 15 names. The
   "physical" addresses are offsets into the model's arena plus a base, so
   that a pointer the core is given and the address it writes into a command
   are told apart and checked against each other. */
#ifndef NVMODEL_H
#define NVMODEL_H

#include "rdcunvh.h"

#define NVM_ARENA      (512UL * 1024)
#define NVM_PA_BASE    0x00200000UL
#define NVM_NSMAX      48
#define NVM_DISK_SECTORS 4096UL

struct nvm_ns {
    u32 nsid;
    u64 nsze;
    u8 lbads;                   /* 9 to 12 */
    u16 ms;                     /* metadata size of the format */
    u8 dps, flbas, nlbaf, nsattr, wps;
    u8 nguid[16], eui[8];
    u8 *data;                   /* NVM_DISK_SECTORS sectors of 1 << lbads bytes, or none */
    u8 *dur;                    /* where the model tracks it (track): the medium itself; data is then the
                                   volatile cache over it, which a flush or a completed shutdown writes out */
};

struct nvm {
    /* configuration */
    u32 mqes, to, dstrd, css, mpsmin, crwms, crwmt, vs;
    u32 barlen;
    u32 rdy_delay_ms;           /* RDY set this long after EN 1 */
    u32 dis_delay_ms;           /* RDY cleared this long after EN 0 */
    u32 shst_delay_ms;          /* SHST 10b this long after SHN 01b; ~0 never */
    u8 mdts, vwc, nwpc;
    u32 rtd3e_us;               /* Identify Controller RTD3E */
    char sn[21], mn[41];
    int nns;
    struct nvm_ns ns[NVM_NSMAX];
    /* faults */
    int gone;                   /* every read all ones */
    u32 halt_after;             /* the host's stop asked once this many admin commands are given; 0 never */
    int cfs_on_cmd;             /* CSTS.CFS at the next command of opcode + 1 (I/O) or + 0x101 (admin); 0 none */
    int lose_next;              /* the next N completions are never posted */
    int fail_flush;             /* Flush completes with Internal Error */
    int fail_wp_feature;        /* Get Features 84h fails */
    int fail_create_sq;
    int stall_admin;            /* admin completions not posted */
    int cfs_on_enable;          /* CSTS.CFS set with RDY at the enable */
    int bogus_next;             /* a completion of another identifier, failed, posted after the next one */
    /* the volatile cache and the faults of one command (the data rules' sweep). An
       operation is its NVM opcode + 1: Flush 1, Write 2, Read 3; 0 none. */
    int track;                  /* set before nvm_add_ns: the medium kept apart from the cache */
    int reset_loses;            /* CC.EN 0 without a completed shutdown drops the cache */
    int fail_op;                /* the next such command fails; a write of them is half made */
    int cut_op;                 /* pulled as the next such command arrives */
    int hold_op;                /* the next such command is held: executed hold_ms later, where the
                                   controller is still enabled and may master the bus */
    u32 hold_ms;                /* 0: never executed, never completed */
    int held, held_late;        /* one held; late_ran counts those executed late */
    NVME_COMMAND held_cmd;
    u32 held_at, late_ran;
    u32 fired;                  /* how many of these faults have met their command */
    int (*dma_ok)(struct nvm *m);
    /* state */
    u32 cc, csts, aqa, intms;
    u32 asq_lo, asq_hi, acq_lo, acq_hi;
    u32 en_ms, dis_ms, shn_ms;
    int en_pending, dis_pending, shn_pending;
    u32 sqt[2], sqh[2], cqt[2], cqh[2];
    u32 sqsz[2], cqsz[2];
    u32 sqpa[2], cqpa[2];
    int cqphase[2];
    int iocq, iosq;
    /* counts read by the tests */
    u32 cq_overflow, cmds, admin_cmds, io_cmds, reads, writes, flushes, prp1, prp2, prplist, prp_bad;
    u32 cdw11_create_cq;
    u32 last_wr_cc;
    u32 writes_after_gone;
    u32 now_ms, us_acc;
    u32 stalls, parks, budget_us, call_us;
    u8 arena[NVM_ARENA];
};

void nvm_init(struct nvm *m);
void nvm_add_ns(struct nvm *m, u32 nsid, u8 lbads);
void *nvm_ptr(struct nvm *m, u32 pa);
u32 nvm_pa(struct nvm *m, void *p);
void nvm_mem(struct nvm *m, struct rdcunv_mem *mem);
extern const struct rdcunv_svc nvm_svc;    /* host = struct nvm * */
void nvm_tick(struct nvm *m);
void nvm_cut(struct nvm *m);    /* pulled: the cache lost, every read all ones */

#endif
