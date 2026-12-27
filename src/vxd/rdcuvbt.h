/* rdcuvbt.h - the bridge for a client VxD (design record 0054): the devices it
   holds, its requests and its keyboard and mouse reports, over a table of host
   operations. rdcuvbtg.c binds the table to the core; tests/win386/btmod.c
   supplies a model.

   Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
#ifndef RDCUVBT_H
#define RDCUVBT_H

#include "rdcubtw.h"

/* Bluetooth controllers kept: the stack drives one, and the image's memory is
   scarce on Windows 3.x (design record 0054, section 10). The model keeps two. */
#ifndef RDBT_DEVS
#define RDBT_DEVS      1
#endif
#define RDBT_SEL_IFS   2        /* interfaces one selection may name */
#define RDBT_IFS       8        /* interfaces of one, functions of the client */
#define RDBT_PIPES     16
#define RDBT_IN_BUFS   8
#define RDBT_OUT_BUFS  8
#define RDBT_BUF       1100U    /* an ACL packet of the controller */
#define RDBT_BIG       4096U    /* one control transfer or piece of a long one */
#define RDBT_BUF_BYTES ((RDBT_IN_BUFS + RDBT_OUT_BUFS) * RDBT_BUF + RDBT_BIG)
#define RDBT_HIDS      4
#define RDBT_REPORTS   16
/* How long a transfer that cannot be answered later is waited for, at most. */
#define RDBT_WAIT_MS   5000UL
#define RDBT_CONFIG    512      /* bytes of a configuration descriptor kept */

/* A transfer as the host gives it to the core. The host keeps what else the
   core needs in `room`. */
struct rdbt_xf {
    unsigned char  setup[8];
    unsigned char *buf;
    unsigned long  phys, len, actual;
    int            in;
    int            status;              /* RDBT_*, set by rdbt_completed */
    volatile int   done;
    unsigned long  room[36];
};

struct rdbt_info {
    unsigned char        device[18];
    const unsigned char *config;        /* valid until the device's gone */
    unsigned long        config_len;
    unsigned char        speed, port;
};

struct rdbt_ops {
    int   (*info)(void *dev, struct rdbt_info *out);                    /* 0: gone */
    void *(*buffers)(void *dev, unsigned long bytes, unsigned long *phys);
    /* the endpoint descriptor at this offset of the device's configuration */
    int   (*pipe_open)(void *dev, unsigned long offset, void **pipe);   /* RDBT_* */
    /* waits. RDBT_OK: closed. Else its transfers may still be the core's. */
    int   (*pipe_close)(void *pipe);
    int   (*pipe_reset)(void *pipe);
    /* pipe 0: the default control pipe. RDBT_PENDING: taken, rdbt_completed
       follows. RDBT_TIMEOUT: no room yet, try again. Else refused. */
    int   (*submit)(void *dev, void *pipe, struct rdbt_xf *x);
    void  (*cancel)(void *dev, void *pipe, struct rdbt_xf *x);
    int   (*may_wait)(void);                /* on the work stack */
    void  (*wait)(const volatile int *done, unsigned long ms);
    void  (*wake)(void);                    /* a service pass soon */
    unsigned long (*lock)(void);
    void  (*unlock)(unsigned long token);
    unsigned long (*ms)(void);
    void  (*key)(unsigned keyboard, unsigned char usage, int up);
    void  (*mouse)(unsigned down, unsigned up, int x, int y, int wheel);
    unsigned long (*leds)(void);            /* bit 0 Num, 1 Caps, 2 Scroll Lock */
    void  (*log)(const char *line);
    int   (*stopping)(void);                /* the driver's stop has begun */
};

/* The host's table. On the target the bridge's state is in the cleared BSS and
   may be used before the driver's Device_Init; a model starts it over with
   rdbt_reset. From the driver's stop every call answers gone, no callback. */
extern const struct rdbt_ops rdbt_host;
void rdbt_reset(void);

/* 1: the interface descriptor is a Bluetooth controller's HCI interface. */
int rdbt_hci_if(unsigned short vid, unsigned short pid, const unsigned char *ifd);

/* The class row: a device's arrival (1: kept for the client), departure, the
   work stack's service and the tick. */
int  rdbt_offer(void *dev);
void rdbt_leaving(void *dev);
void rdbt_service(void);
void rdbt_tick(void);
/* The core keeps the transfer whose context this is (RdcuSvcXferKept); any
   other value is ignored. */
void rdbt_kept(void *context);
/* The host's completion of x (deferred context). */
void rdbt_completed(struct rdbt_xf *x, int status, unsigned long actual);

/* The table of 33 services, in the order of their numbers. */
extern void *const rdbt_table[RDBT_SERVICES];

unsigned long RDBT_CDECL rdbt_version(void);
int  RDBT_CDECL rdbt_desc(unsigned long func, int type, int index, void *buf, int len);
void RDBT_CDECL rdbt_cancel(struct rdbt_req *r);
unsigned long RDBT_CDECL rdbt_vattach(struct rdbt_client *c);
unsigned long RDBT_CDECL rdbt_claim(unsigned long devnode);
void RDBT_CDECL rdbt_release(unsigned long func);
int  RDBT_CDECL rdbt_vlist(struct rdbt_func *out, int max);
void RDBT_CDECL rdbt_vqueue(struct rdbt_req *r);
int  RDBT_CDECL rdbt_vcontrol(unsigned long func, const unsigned char *setup, void *buf,
                              unsigned long len, unsigned long timeout_ms);
int  RDBT_CDECL rdbt_vbulk(unsigned long func, unsigned long pipe, void *buf,
                           unsigned long len, unsigned long timeout_ms);
int  RDBT_CDECL rdbt_hid_add(int kind, const unsigned char *rd, int n);
void RDBT_CDECL rdbt_hid_input(int id, const unsigned char *report, unsigned long len);
void RDBT_CDECL rdbt_hid_remove(int id);
unsigned long RDBT_CDECL rdbt_hid_leds(void);

#endif
