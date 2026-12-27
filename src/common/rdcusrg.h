/* rdcusrg.h - the shell's serial area and the contract image's worker.
   Design record 0016, sections 12 and 13. */
#ifndef RDCUSRG_H
#define RDCUSRG_H

#include "rdcutest.h"

#define RDCU_SER_STATUS_CAP 2           /* serial area flags, SAF_RX_STATUS */
#define RDCU_SER_PORTS  2
#define RDCU_SER_RX     512
#define RDCU_SER_TX     256
#define RDCU_SER_OPEN   1
#define RDCU_SER_FOSSIL 2
#define RDCU_SER_OWNED  4
#define RDCU_SER_PASS   1
#define RDCU_SER_TX_BUSY   1
#define RDCU_SER_TX_HALTED 2

/* rdcui14.inc's SA_, SP_ and ser_rq. Shared words are aligned and each
   side publishes its own counts only after it has touched the bytes. */
struct rdcu_ser_block {
    u8 com, fe;
    u16 seq;
    u32 baud;
    u8 data, parity, stop, mcr, brk, flow, purge_tx, purge_rx;
    u16 tx_wr, rx_rd;
    u8 lsr_ack[4], msr_ack[4];
    u16 tx_purge_end, line_gen;
    u8 present, gen;
    u16 done_seq, tx_rd, rx_wr;
    u8 tx_busy, msr, lsr_count[4];
    u16 line_ack;
    u16 rx_off, tx_off;
    u8 msr_count[4];
    u16 reset, reset_ack;
    u8 taken_tx, taken_rx, applied_tx, applied_rx;
};

#if RDCU_API_V09
/* s14_owners follows the rings. The worker reads the COMM acknowledgement
   mirror and owns only channels. This row is private to the driver. */
struct rdcu_ser_owner {
    u32 live, ended;
    u16 root, reserved;
    u8 gen, reason, lease, ready;
    u8 mirror[8], last[8], channels[8];
    u16 tx_core, tx_flight, tx_end;
    u8 flow, gates;
    u16 reset_taken;
    u8 control, manual;
    u16 dcb_flow;
    u8 xon, xoff;
    u16 xon_lim, xoff_lim, user_capacity, user_free;
    u32 contest_at;
    u8 removal, planned;
    u16 arena_cursor;
};
#endif

struct rdcu_ser_area {
    u8 magic[4], nports, flags, first, reserved0;
    u16 bytes, rx_size, tx_size, rx_status_seg;
    struct rdcu_ser_block ports[RDCU_SER_PORTS];
    u8 rings[RDCU_SER_PORTS * (RDCU_SER_RX + RDCU_SER_TX)];
#if RDCU_API_V09
    struct rdcu_ser_owner owners[RDCU_SER_PORTS];
    u32 ids[RDCU_SER_PORTS];    /* the adapter each number is for, 0 none: the worker's */
#endif
};

struct rdcu_ser_rq {
    u16 op;
    volatile u16 status;
    u8 port, reserved[3];
    u32 area;
};

#if defined(RDCU_SER_MODEL) && RDCU_API_V09
#include "rdcusrif.h"

struct rdcu_ser_model_callbacks {
    UCIF_CALLBACKS base;
    void (*associated)(void *, unsigned long, unsigned long, unsigned short);
    unsigned long (*span)(void *, unsigned long, const unsigned char *,
                          unsigned long, unsigned long, unsigned long, unsigned short);
};
volatile u8 *rdcu_ser_model_status(u16 segment);
#endif

struct RdcuHost;
struct RdcuDev;

/* INIT gives the two linear addresses before the worker starts. */
void rdcu_ser_area(u32 lin);
void rdcu_ser_request(u32 lin);
void rdcu_ser_disable(void);
/* The area's size, and whether the rings an area names are inside it. */
u32 rdcu_ser_area_bytes(void);
int rdcu_ser_area_fits(u32 lin);
void rdcu_ser_lost(void);       /* a stop with no detach: every port told gone */
void rdcu_ser_register(void);
int rdcu_ser_take(int failed);
#if RDCU_API_V09
void rdcu_ser_poll(volatile u32 *poll);
/* The shell's poll_from at a critical error's idle poll: serial work waits. */
#define RDCU_SER_POLL_HELD 0x200UL
/* The worker is parked inside the serial service. */
int rdcu_ser_serving(void);
void rdcu_ser_stopping(struct RdcuHost *host, int gone);
void rdcu_ser_present(struct RdcuHost *host, struct RdcuDev *dev, int complete);
void rdcu_ser_restarted(struct RdcuHost *host, int usable);
void rdcu_ser_discovery(unsigned window_ms);
#endif
void rdcu_ser_lost_host(struct RdcuHost *host);

#endif
