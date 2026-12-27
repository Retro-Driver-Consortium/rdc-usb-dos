/* rdcuvpart.h - the optional parts of the Windows 3.x enhanced mode driver:
   serial ports, sound and MIDI, cameras and the Bluetooth bridge, and the way
   a call of the programming interface reaches them (design record 0010,
   section 23).

   A part is a table of entries. The driver's core asks for it once at its
   start and then knows the part by the table alone, so that how a part gets
   into memory (linked in, or loaded beside the image) changes nothing here.
   Keyboard, mouse, disks and CD drives are the core's and are no part.

   All entries are called on the core's work stack, one at a time, with
   interrupts on: never two at once, never from an interrupt. Keyboard and
   disks are served by the same stack, so no entry waits: work that takes
   longer goes on in service(), a pass at a time. A part runs in ring 0 and
   is trusted to keep this; the core cannot end an entry that does not return.

   The two tables are the part's side of the interface and of the machines of
   Windows. USB itself a part reaches as the DOS driver's glue does, by the
   class-driver contract's own functions (RdcuClCbRegister, the RdcuClCh and
   RdcuClAc calls, the core's device calls), called by name: they are resolved
   when the part is linked or placed, and are not in these tables. */
#ifndef RDCUVPART_H
#define RDCUVPART_H

/* The request block is rdcuapi.h's. It is only named here: rdcuapi.h's error codes
   share two names with rdcuhost.h's, so a unit takes it in itself, after that
   header and its own #undef of RDCU_E_IO and RDCU_E_BUSY. */
struct rdcu_apireq;

/* The version of the two tables below. The core takes a part of its own
   version only: each side looks at size and abi before any other field, and a
   table of another version or a shorter one is as no table. These two leading
   fields and the entry's calling convention never change. */
#define RDCU_VPART_ABI          2       /* 2: a mapping may go before vm_gone(), core.mapped */

#define RDCU_VPART_SERIAL       0       /* RDCU_FN_SER_PORTS to SER_XFER */
#define RDCU_VPART_SOUND        1       /* RDCU_FN_AUD_*: wave and MIDI */
#define RDCU_VPART_CAMERA       2       /* RDCU_FN_CAM_* */
#define RDCU_VPART_BT           3       /* no function of the interface */
#define RDCU_VPART_COUNT        4

/* The selector of the V86 entry for a call of the programming interface,
   after RDCU_VDISK_DOS, _BIOS and _CD: ES:BX names the struct rdcu_apireq.
   The DOS driver's resident part hands on a function of a part's range while
   the entry is published; the block's status is RDCU_E_AWAY before the call
   and the VxD changes it, so that a call nothing took is told as before. */
#define RDCU_VSEL_API           3

/* Who made a call: the virtual machine, as VMM's handle. */
struct rdcu_vcaller {
    unsigned long vm;
};

/* What the core does for a part. */
struct rdcu_vpart_core {
    unsigned short size, abi;           /* this structure's size; RDCU_VPART_ABI */
    /* What a part takes by alloc and map is counted for it: what it still holds
       after a failed start or after stop() the core frees and unmaps, and a
       machine's mappings after vm_gone(). */
    /* whole pages, fixed and zeroed, kept until freed; 0: refused */
    void *(*alloc)(unsigned long bytes);
    void (*free)(void *p);
    /* The ring of the call being served (record 0035, section 3): for
       RDCU_FN_AUD_OPEN, whose buf is a ring, the core locks its pages before the
       call and copies nothing, and call() gets buf 0. map(c, r->buf, bytes), bytes
       at most r->buflen, gives the ring at a linear address that is good in every
       machine until unmap or the machine's end (see mapped); what is not mapped is unlocked
       after the call. A caller that gave no length has buflen as the rest of the
       ring's segment. 0: no ring of this call, or it could not be locked. */
    void *(*map)(const struct rdcu_vcaller *c, unsigned long farptr, unsigned long bytes);
    void (*unmap)(void *p, unsigned long bytes);
    unsigned long (*now_ms)(void);
    void (*log)(const char *line);
    /* The sound bridge (record 0035, section 14.7). The DOS linear address of the
       DOS driver's control block, as the hand-over gave it; 0: none. */
    unsigned long (*bridge_at)(void);
    /* a DOS linear address below the HMA's end, in the System VM's mapping; 0: none */
    volatile unsigned char *(*dos)(unsigned long linear);
    /* 1 while p is a mapping of map's. A machine's end unlocks its mappings at once, before
       vm_gone() is told, which may be a long while after: a part that keeps a mapping asks
       before each use and touches nothing where this answers 0. */
    int (*mapped)(const void *p);
};

/* What a part does. An entry may be 0 where the part has nothing to do there,
   except call for a part with functions. */
struct rdcu_vpart {
    unsigned short size, abi;           /* this structure's size; RDCU_VPART_ABI */
    unsigned short id;                  /* RDCU_VPART_* */
    /* the functions it answers, exactly its range under RDCU_VPART_*; 0, 0: none.
       A part with a range has a call entry, or it is not taken. */
    unsigned short fn_first, fn_last;
    unsigned short reserved;
    /* before the first device is bound. The class row is registered as the last
       step, after everything that can fail: nonzero means that nothing is
       registered and nothing runs, and the part is left out for this session
       while the rest goes on. Its functions are answered only after zero. */
    int (*start)(void);
    /* one call: r and buf are the core's own copies (buf 0 where the block's buf
       is 0, buflen bytes otherwise). The core writes back the returned status,
       retlen as the part set it (a length, or the value of a call that answers
       in retlen: it may exceed buflen) and of buf the first retlen bytes, never
       more than the caller's buflen, at the addresses the caller gave. */
    unsigned short (*call)(struct rdcu_apireq *r, void *buf, const struct rdcu_vcaller *c);
    void (*service)(unsigned long now_ms);      /* each worker pass */
    /* A machine that has called a part ends: close what it opened. Told to every
       part; the core keeps 64 such machines at once, and a call from one more is
       answered busy and reaches no part. */
    void (*vm_gone)(unsigned long vm);
    /* Windows ends, or USB is stopped: once, after which no entry is called.
       Streams closed, no callback and no transfer left when it returns. At a fatal
       stop the core takes back nothing the part holds. */
    void (*stop)(int fatal);
    /* A fatal exit of Windows with no ordered stop, in place of stop: once, after
       which no entry is called. The one entry not on the work stack, interrupts
       possibly off: a part writes memory alone here, so that what DOS finds is
       true, and calls nothing. */
    void (*lost)(void);
};

/* A part's one entry point: its table, or 0 where it cannot serve. */
typedef const struct rdcu_vpart *(*rdcu_vpart_entry_fn)(const struct rdcu_vpart_core *core);

#endif
