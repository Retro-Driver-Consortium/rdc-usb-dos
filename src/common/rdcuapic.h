/* rdcuapic.h - the body's answer to the programming interface's call: what
   rdcuapi.c gives its host and what it asks of it.

   Written new in rdc-usb-dos (design record 0007, sections 3.3, 11 and 12; design
   record 0011, sections 6 and 15). The host takes a call from its own entry (the
   DOS shell's request slot, run by the timer entry; later the VxD's), finds the
   caller's buffer by its linear address, and calls rdcu_api_call in work context.
   rdcuapi.c holds every bound and refusal; the host only gives what it keeps,
   through the functions below, each into memory rdcuapi.c has zeroed. */
#ifndef RDCUAPIC_H
#define RDCUAPIC_H

#include "rdcuapi.h"

#ifndef RDCU_API_V09
#define RDCU_API_V09 0
#endif

/* the call answered: retlen and the buffer written, the status returned (the host
   writes it into the block). buf is the caller's buffer at its linear address, or
   NULL where the block's buf is 0. */
unsigned short rdcu_api_call(struct rdcu_apireq *r, void *buf);

/* The classifier describes the whole half-open linear range. Admit an upper
   range only with positive evidence of containment in one allocated DOS UMB.
   Exclusions include EMS, video, ROM, MCB headers and host-owned storage. */
enum rdcu_api_address_class {
    RDCU_API_ADDRESS_EXCLUDED,
    RDCU_API_ADDRESS_CONVENTIONAL,
    RDCU_API_ADDRESS_UMB
};

struct rdcu_api_memory {
    unsigned long request;              /* original ES:BX, before normalization */
    enum rdcu_api_address_class (*classify)(void *ctx, unsigned long first, unsigned long end);
    void *ctx;
    int bounded;
};

unsigned short rdcu_api_call_at(struct rdcu_apireq *r, void *buf, const struct rdcu_api_memory *mem);

#if RDCU_API_V09
unsigned short rdcu_ser_list(struct rdcu_apireq *r, void *buf);
unsigned short rdcu_ser_rate(struct rdcu_apireq *r);
#endif

/* Install the resident host's generic-transfer operations. */
struct rdcu_xfer_ops;
void rdcu_api_xfer_ops(const struct rdcu_xfer_ops *host);

/* of the host: struct rdcu_info filled from what the host and the body keep; the
   structure is zeroed before the call and its version set after it */
void rdcu_api_info(struct rdcu_info *in);

/* RDCU_FN_USBTREE and RDCU_FN_HCS: the nodes, or the controllers, written into
   out (zeroed), at most max of them; the number there are, whatever max */
unsigned rdcu_api_tree(struct rdcu_usbnode *out, unsigned max);
unsigned rdcu_api_hcs(struct rdcu_hc *out, unsigned max);

/* RDCU_FN_TBTREE (interface 0.7; record 0034, section 7.1): the Thunderbolt and
   USB4 nodes written into out (zeroed), at most max of them; the number there
   are, whatever max; 0 where no host interface is served */
unsigned rdcu_api_tbt(struct rdcu_tbnode *out, unsigned max);

/* RDCU_FN_USBDESC: the device descriptor (18 bytes) and the configuration of the
   device whose id is id; 0 where no device has that id */
int rdcu_api_desc(unsigned long id, const unsigned char **dev, const unsigned char **cfg, unsigned *cfglen);

/* RDCU_FN_USBEJECT: the device whose id is id stopped for its removal; the
   answer as an RDCU_E_ code (record 0012, section 6) */
unsigned short rdcu_api_eject(unsigned long id);
/* its answer where the list of stopped devices has no room (RDCU_EJECT_FULL) */
#define RDCU_E_EJECT_FULL       0x7FFF

/* RDCU_FN_INPUT and RDCU_FN_BIOSMAP: the structure filled */
void rdcu_api_input(struct rdcu_input *in);
void rdcu_api_biosmap(struct rdcu_biosmap *m);

/* RDCU_FN_DISKS: disk i described; 0 where there is no disk i (the disks are
   0 to n - 1) */
int rdcu_api_disk(unsigned i, struct rdcu_diskinfo *d);

/* RDCU_FN_RAWREAD: cnt (at least 1) of disk's sectors from lba read, as many as
   the host reads in one call, into buf where buf is not NULL; *bytes the bytes
   read; an RDCU_E_ code */
unsigned short rdcu_api_read(unsigned disk, unsigned long lba, unsigned long cnt, void *buf, unsigned long *bytes);

/* RDCU_FN_UNITS: the units DOS was given, *n of them, and the first's drive */
const struct rdcu_unit *rdcu_api_units(unsigned *n, unsigned *first);

/* RDCU_FN_SETOPT (record 0007, section 13): an option's value in force, and an
   option set to a value rdcuapi.c has held to the option's bounds; opt is
   RDCU_OPT_DEBUG or RDCU_OPT_SPEED, no other */
unsigned long rdcu_api_getopt(unsigned opt);
void rdcu_api_setopt(unsigned opt, unsigned long v);

/* RDCU_FN_FLUSH: every present disk's cache written, as blk_flush_all goes over
   them; *done the disks the device flushed, *failed those it did not (an error,
   or passed over at a stop's bound); a disk gone during its flush is neither.
   Work context: the commands park. */
void rdcu_api_flush(unsigned long *done, unsigned long *failed);

/* RDCU_FN_LOG: the host's log, its oldest whole lines that fit in max bytes,
   copied into out; the bytes copied */
unsigned long rdcu_api_log(char *out, unsigned long max);

/* RDCU_FN_LOGX (record 0007, section 16): the export image of the host's log
   into out, at most max bytes (at least RDCU_LOGX_MIN), in mode (RDCU_LOGX_*,
   at most RDCU_LOGX_OLDEST), from the cursor epoch and next in
   RDCU_LOGX_CURSOR; *got the bytes written. RDCU_E_OK; RDCU_E_NODEV where the
   host has no log to read from a cursor; RDCU_E_IO for any other refusal of
   the export, nothing written. */
unsigned short rdcu_api_logx(unsigned long mode, unsigned long epoch, unsigned long next, unsigned char *out,
                             unsigned long max, unsigned long *got);

/* RDCU_FN_AUD_VOLS (record 0035, section 5): the saved mixer settings, the
   records the settings file RDCUSND.VOL made (rdcuini.c); out zeroed by
   rdcuapi.c, at most max records written, the number there are whatever max.
   The records set, kept in their place. The file's path, zero-terminated, into
   out, at most max bytes with its zero; the bytes written, the zero included. */
void rdcu_api_audsave(unsigned long dev);
/* The mute a user set (RDCU_MX_MUTE) or saved, given to a USB device's own
   mute control as well as to the engine's mix: a device that starts muted
   plays only once unmuted. Work context. Never called on the device's own. */
void rdcu_audio_mute(int dev, int mute);
/* MIDI input port operation on the sound worker, shared with the future
   /USBMIDIIN consumer. -2 means no such input, -1 means it is not running. */
int rdcu_audio_midiin_shared(int dev, unsigned char *buf, int max, int cmd);
unsigned rdcu_api_vols(struct rdcu_volrec *out, unsigned max);
unsigned short rdcu_api_volset(const struct rdcu_volrec *in, unsigned n);
unsigned long rdcu_api_volpath(char *out, unsigned long max);

/* of rdcuapi.c, for the host's ring of the log: buf holds size bytes (a power of
   two, at most 64 KB), pos the place of the next byte, used the bytes held (at
   most size), whole 1 where the oldest byte held begins a line (nothing given up
   yet, or the last byte given up a line's end). No count grows without bound, so
   none wraps however long the driver runs. The host zeroes the structure and sets
   buf and size; rdcu_api_logput keeps it. */
struct rdcu_logring {
    char *buf;
    unsigned long size, pos, used;
    int whole;
};
void rdcu_api_logput(struct rdcu_logring *g, char c);

/* the oldest whole line held and those after it that fit in max bytes, whole
   lines only, copied into out; the bytes copied */
unsigned long rdcu_api_logcopy(const struct rdcu_logring *g, char *out, unsigned long max);

/* of the body: a DOS request header of the CD device served, its status word set
   (rdcucdx.c, design record 0011, section 4) */
int cd_dos_request(unsigned char *pkt);

#endif
