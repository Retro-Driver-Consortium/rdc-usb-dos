/* rdcubtw.h - the binary interface a client VxD calls on the VxD with device id
   3D34h: what a separately installed Bluetooth stack's transport and port VxDs
   use on Windows 3.x (design record 0054). Structure layouts, constants and
   service numbers only, as facts of USBWIN 1.3's src/inc/wdmbr.h (SHA-256
   7c631ddc495b39468aee8ea10e1d64ebf3ec0aad04d0aede5f201a508fc0f848), 4-byte
   packing; the declarations are written here.

   Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
#ifndef RDCUBTW_H
#define RDCUBTW_H

#if defined(__WATCOMC__)
#define RDBT_CDECL __cdecl
#define RDBT_STDCALL __stdcall
#elif defined(__i386__)
#define RDBT_CDECL __attribute__((cdecl))
#define RDBT_STDCALL __attribute__((stdcall))
#else
#define RDBT_CDECL
#define RDBT_STDCALL
#endif

#define RDBT_DEVICE_ID 0x3D34
/* The small VxD finds the enhanced mode driver by Set_Device_Focus, the one
   system control message any VxD may send (Windows 3.1 DDK, VDAG31.TXT,
   System_Control), with EDX = the driver's id 6D40h, ESI = this value and
   EDI = the address of a dword that takes the table's address. */
#define RDBT_HELLO 0x52420001UL
#define RDBT_SERVICES 33

/* Service 0's word: the bits a client looks at. */
#define RDBT_VER_BASE    0x00000100UL
#define RDBT_VER_CLIENT  0x00040000UL   /* services 14 to 19 */
#define RDBT_VER_SERIAL  0x00080000UL   /* 20 to 23: not offered */
#define RDBT_VER_DEVICES 0x00100000UL   /* 24 to 29 */
#define RDBT_VER_ISO     0x00200000UL   /* isochronous streams: not offered */
#define RDBT_VER_BULK    0x00400000UL   /* service 30 */
#define RDBT_VERSION (RDBT_VER_BASE | RDBT_VER_CLIENT | RDBT_VER_DEVICES | RDBT_VER_BULK)
#define RDBT_WDMBR_VERSION 0x0100UL

#define RDBT_WHOLE 0xFF

enum { RDBT_OP_XFER = 1, RDBT_OP_SELCFG, RDBT_OP_SELIF, RDBT_OP_RESETPIPE,
       RDBT_OP_ABORTPIPE, RDBT_OP_UNCONFIG, RDBT_OP_ISO };
#define RDBT_F_IN      0x0001
#define RDBT_F_SHORTOK 0x0002

#define RDBT_OK        0
#define RDBT_PENDING   1
#define RDBT_STALL     (-2)
#define RDBT_ERROR     (-3)
#define RDBT_TIMEOUT   (-4)
#define RDBT_CANCEL    (-5)
#define RDBT_BABBLE    (-6)
#define RDBT_GONE      (-7)
#define RDBT_SHORT     (-8)
#define RDBT_BADPARAM  (-9)
#define RDBT_NOMEM     (-10)

#define RDBT_MAGIC 0x52514257UL

#pragma pack(push, 4)

struct rdbt_func {
    unsigned long  handle;
    unsigned short vid, pid, bcd, bcdusb;
    unsigned char  cls, sub, proto;
    unsigned char  iface;
    unsigned char  speed;               /* 0 low 1 full 2 high 3 super 4 super+ */
    unsigned char  port;
    unsigned char  ncfg;
    unsigned char  rsv;
    char           inst[28];
    char           manuf[32];
    char           product[40];
    char           serial[24];
};

struct rdbt_req {
    unsigned long  magic;
    unsigned long  op;
    unsigned long  func;
    unsigned long  pipe;                /* 0: the default control pipe */
    unsigned char  setup[8];
    unsigned char *buf;
    unsigned long  len;
    unsigned long  actual;
    unsigned long  flags;
    volatile long  status;
    void          *ctx;
    volatile long  cancel;
    struct rdbt_req *next;
    void          *vx[4];
};

#define RDBT_MAXIF 16
#define RDBT_MAXEP 16
struct rdbt_pipe {
    unsigned long  handle;
    unsigned short maxpkt;
    unsigned char  ep, type, interval, rsv[3];
};
struct rdbt_if {
    unsigned char  ifnum, alt;
    unsigned char  cls, sub, proto;
    unsigned char  npipes;
    unsigned char  rsv[2];
    struct rdbt_pipe pipes[RDBT_MAXEP];
};
struct rdbt_sel {
    unsigned char  cfgval;
    unsigned char  nif;
    unsigned char  rsv[2];
    struct rdbt_if ifc[RDBT_MAXIF];
};

struct rdbt_client {
    unsigned long  size;
    void (RDBT_STDCALL *done)(void *ctx, struct rdbt_req *r);
    void (RDBT_STDCALL *changed)(void *ctx);
    void          *ctx;
};

#pragma pack(pop)

typedef char rdbt_func_size[sizeof(struct rdbt_func) == 144 ? 1 : -1];

#endif
