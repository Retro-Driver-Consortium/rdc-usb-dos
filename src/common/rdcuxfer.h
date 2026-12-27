/* rdcuxfer.h - generic USB device ownership (design record 0045). */
#ifndef RDCUXFER_H
#define RDCUXFER_H

#define RDCU_XFER_OPENS 4
#define RDCU_XFER_SLOTS 40
#define RDCU_XFER_OVERHEAD 384UL

struct rdcu_apireq;

/* The host publishes a nonzero generation once per presentation. Zero with
   present set reports exhaustion. A tree slot can outlive a presentation. */
struct rdcu_xfer_dev {
    unsigned long generation, max_transfer, max_control;
    unsigned short vid, pid;
    unsigned char present, eligible, queue_ok;
};

struct rdcu_xfer_ops {
    unsigned long (*now_ms)(void);
    void (*dev_info)(unsigned long id, struct rdcu_xfer_dev *info);
    /* Work context. Return true when all storage can be retired. */
    int (*withdraw_complete)(unsigned long id, unsigned long generation);
};

/* All entries run serialized by the host. Request arguments and ranges have
   already been checked by rdcuapi.c, except the OPEN lease and flags. The host may call close and poll in a
   bounded context: neither advances the drain. */
unsigned short rdcu_xfer_ident(struct rdcu_apireq *r, void *buf);
unsigned short rdcu_xfer_open(struct rdcu_apireq *r);
unsigned short rdcu_xfer_close(unsigned long handle);
void rdcu_xfer_absent(unsigned long id);
void rdcu_xfer_reset_begin(unsigned long id);
void rdcu_xfer_stop(void);
void rdcu_xfer_tick(void);
int rdcu_xfer_refunction(unsigned long id);

/* Work-context interface. Descriptor pointers live only for that step. */
struct rdcu_xfer_config {
    const unsigned char *data;
    unsigned long length, sg_max;
    const void *domain;
    unsigned char *other_configurations; /* the presentation's qualifier cache */
    unsigned char configurations, qualifier, limited_bulk, queue_ok;
};

/* Internal pipe-open result, distinct from core backpressure and public status. */
#define RDCU_XFER_NOBW 0xFFFFu

struct rdcu_xfer_io {
    int (*config)(unsigned long id, unsigned long generation, struct rdcu_xfer_config *c);
    unsigned short (*open)(unsigned long id, unsigned long generation,
                           const unsigned char *endpoint, void **pipe);
    /* Open and reset return BUSY to retry, close returns false. */
    unsigned short (*reset)(void *pipe, const void *domain);
    int (*close)(void *pipe, const void *domain);
    unsigned short (*submit)(void *pipe, unsigned slot, const void *domain,
                             void *data, unsigned long dma,
                             unsigned long length, unsigned long sg_max,
                             int in, const unsigned char *setup);
    int (*cancel_one)(void *pipe, unsigned slot);
    void (*cancel_pipe)(void *pipe);
};

void rdcu_xfer_pool(const struct rdcu_xfer_io *host, void *linear,
                    unsigned long physical, unsigned long size);
void rdcu_xfer_copy_yield(void (*cooperate)(void));
unsigned short rdcu_xfer_start(struct rdcu_apireq *r, const void *buf);
unsigned short rdcu_xfer_poll(struct rdcu_apireq *r, void *buf, int bounded);
unsigned short rdcu_xfer_cancel(struct rdcu_apireq *r);
void rdcu_xfer_complete(unsigned slot, unsigned short status, unsigned long actual, int kept);
void rdcu_xfer_keep_domain(const void *domain);

struct RdcuXfer;
void rdcu_xfd_init(unsigned long linear, unsigned long physical, unsigned long size);
int rdcu_xfd_kept(struct RdcuXfer *xfer);

#ifdef RDCU_XFER_MODEL
unsigned short rdcu_xfer_model_live(unsigned long handle);
void rdcu_xfer_model_seed(unsigned long used);
#endif

#endif
