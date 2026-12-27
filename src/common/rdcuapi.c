/* rdcuapi.c - the body's answer to the driver's programming interface: the call's
   dispatch and its functions, every bound and refusal of each.

   Written new in rdc-usb-dos (design record 0007, sections 3.3 to 3.5, 11 and 12;
   design record 0011, section 6 and section 15, step 2; design record 0012,
   sections 5 to 7), not arrived from WINUSB's core_api and usb_api (roadmap
   questions 195 and 220): RDCU_FN_INFO, RDCU_FN_HCS and RDCU_FN_INPUT answer this
   repository's own structures, RDCU_FN_CDREQ hands the request header to the MSCDEX
   half (rdcucdx.c, cd_dos_request), leaving out WINUSB's poll and wait for a
   drive being enumerated (record 0011, R5), and the others read what the
   host keeps of rdc-usb-core's devices and the block layer's disks, where
   WINUSB's read its own USB stack, which is not carried (D28). The layouts of
   WINUSB's structures are kept (question 114); no line of its code is.
   RDCU_FN_SETOPT and RDCU_FN_FLUSH (record 0007, section 13) keep WINUSB's
   option numbers and its bounds of the pointer speed, with this repository's
   bounds of the log's level and answers (questions 595 to 597). The sound and
   camera calls (records 0035 and 0036, steps S1 and C1) carry the codes and
   structures. Sound dispatch reaches the engine in the DOS image (step S2a).
   The camera calls go to the glue where built (record 0036, steps C2 and C3).
   RDCU_FN_AUD_VOLS serves the settings file (design record 0035, section 5).
   RDCU_FN_TBTREE
   (interface 0.7; design record 0034, section 7.1) answers WINUSB's node array
   from the host's nodes. The code still not built (RDCU_FN_RAWIO) answers
   RDCU_E_BADFN, as any unknown code does.

   Shared by every host: it calls no operating system, only the host's functions
   of rdcuapic.h and the body's cd_dos_request. Built also for the build host against tests/dos-host/apimodel.c. */
#include <stddef.h>
#include "rdcuapic.h"
#include "rdcuxfer.h"
#ifdef RDCU_CAM_GLUE
#include "rdcucamg.h"
#endif

/* the structure's offsets are the interface's (rdcuapi.h): held at compile time */
typedef char rdcu_info_size_[sizeof(struct rdcu_info) == RDCU_INFO_BYTES ? 1 : -1];
typedef char rdcu_info_state_[(unsigned long)&((struct rdcu_info *)0)->state == RDCU_INFO_STATE ? 1 : -1];
typedef char rdcu_info_build_[(unsigned long)&((struct rdcu_info *)0)->build == RDCU_INFO_BUILD ? 1 : -1];
typedef char rdcu_info_hc_[(unsigned long)&((struct rdcu_info *)0)->hc_served == RDCU_INFO_HCSERVED ? 1 : -1];
typedef char rdcu_info_pool_[(unsigned long)&((struct rdcu_info *)0)->pool_free == RDCU_INFO_POOLFREE ? 1 : -1];
typedef char rdcu_info_cd_[(unsigned long)&((struct rdcu_info *)0)->cd_drives == RDCU_INFO_CDDRIVES ? 1 : -1];
typedef char rdcu_req_size_[sizeof(struct rdcu_apireq) == RDCU_REQ_BYTES ? 1 : -1];
typedef char rdcu_req_buf_[(unsigned long)&((struct rdcu_apireq *)0)->buf == RDCU_REQ_BUF ? 1 : -1];
typedef char rdcu_node_size_[sizeof(struct rdcu_usbnode) == RDCU_NODE_BYTES ? 1 : -1];
typedef char rdcu_node_ps_[(unsigned long)&((struct rdcu_usbnode *)0)->portstatus == RDCU_NODE_PORTSTATUS ? 1 : -1];
typedef char rdcu_node_serial_[(unsigned long)&((struct rdcu_usbnode *)0)->serial == RDCU_NODE_SERIAL ? 1 : -1];
typedef char rdcu_hc_size_[sizeof(struct rdcu_hc) == RDCU_HC_BYTES ? 1 : -1];
typedef char rdcu_hc_base_[(unsigned long)&((struct rdcu_hc *)0)->base == RDCU_HC_BASE ? 1 : -1];
typedef char rdcu_in_size_[sizeof(struct rdcu_input) == RDCU_IN_BYTES ? 1 : -1];
typedef char rdcu_in_dev_[(unsigned long)&((struct rdcu_input *)0)->dev == RDCU_IN_DEV ? 1 : -1];
typedef char rdcu_disk_size_[sizeof(struct rdcu_diskinfo) == RDCU_DISK_BYTES ? 1 : -1];
typedef char rdcu_disk_usb_[(unsigned long)&((struct rdcu_diskinfo *)0)->usbdev == RDCU_DISK_USBDEV ? 1 : -1];
typedef char rdcu_unit_size_[sizeof(struct rdcu_unit) == RDCU_UNIT_BYTES ? 1 : -1];
typedef char rdcu_unit_label_[(unsigned long)&((struct rdcu_unit *)0)->label == RDCU_UNIT_LABEL ? 1 : -1];
typedef char rdcu_bm_size_[sizeof(struct rdcu_biosmap) == RDCU_BM_BYTES ? 1 : -1];
typedef char rdcu_tn_size_[sizeof(struct rdcu_tbnode) == RDCU_TNO_BYTES ? 1 : -1];
typedef char rdcu_tn_route_[(unsigned long)&((struct rdcu_tbnode *)0)->route_lo == RDCU_TNO_ROUTELO ? 1 : -1];
typedef char rdcu_tn_tunnel_[(unsigned long)&((struct rdcu_tbnode *)0)->tunnel == RDCU_TNO_TUNNEL ? 1 : -1];
typedef char rdcu_tn_bw_[(unsigned long)&((struct rdcu_tbnode *)0)->bw_down == RDCU_TNO_BWDOWN ? 1 : -1];
typedef char rdcu_tn_name_[(unsigned long)&((struct rdcu_tbnode *)0)->name == RDCU_TNO_NAME ? 1 : -1];
typedef char rdcu_bm_flags_[(unsigned long)&((struct rdcu_biosmap *)0)->flags == RDCU_BM_FLAGS ? 1 : -1];
typedef char rdcu_ring_size_[sizeof(struct rdcu_ring) == RDCU_RING_BYTES ? 1 : -1];
typedef char rdcu_ring_flags_[(unsigned long)&((struct rdcu_ring *)0)->flags == RDCU_RING_FLAGS ? 1 : -1];
typedef char rdcu_auddev_size_[sizeof(struct rdcu_auddev) == RDCU_AUDDEV_BYTES ? 1 : -1];
typedef char rdcu_auddev_rate_[(unsigned long)&((struct rdcu_auddev *)0)->rate == RDCU_AUDDEV_RATE ? 1 : -1];
typedef char rdcu_auddev_vid_[(unsigned long)&((struct rdcu_auddev *)0)->vid == RDCU_AUDDEV_VID ? 1 : -1];
typedef char rdcu_auddev_pid_[(unsigned long)&((struct rdcu_auddev *)0)->pid == RDCU_AUDDEV_PID ? 1 : -1];
typedef char rdcu_auddev_insrc_[(unsigned long)&((struct rdcu_auddev *)0)->insrc == RDCU_AUDDEV_INSRC ? 1 : -1];
typedef char rdcu_auddev_hwvol_[(unsigned long)&((struct rdcu_auddev *)0)->hwvol == RDCU_AUDDEV_HWVOL ? 1 : -1];
typedef char rdcu_auddev_gone_[(unsigned long)&((struct rdcu_auddev *)0)->gone == RDCU_AUDDEV_GONE ? 1 : -1];
typedef char rdcu_auddev_name_[(unsigned long)&((struct rdcu_auddev *)0)->name == RDCU_AUDDEV_NAME ? 1 : -1];
typedef char rdcu_volrec_size_[sizeof(struct rdcu_volrec) == RDCU_VOLREC_BYTES ? 1 : -1];
typedef char rdcu_volrec_mute_[(unsigned long)&((struct rdcu_volrec *)0)->mute == RDCU_VOLREC_MUTE ? 1 : -1];
typedef char rdcu_camdev_size_[sizeof(struct rdcu_camdev) == RDCU_CAMDEV_BYTES ? 1 : -1];
typedef char rdcu_camdev_name_[(unsigned long)&((struct rdcu_camdev *)0)->name == RDCU_CAMDEV_NAME ? 1 : -1];
typedef char rdcu_cammode_size_[sizeof(struct rdcu_cammode) == RDCU_CAMMODE_BYTES ? 1 : -1];
typedef char rdcu_cammode_max_[(unsigned long)&((struct rdcu_cammode *)0)->maxsize == RDCU_CAMMODE_MAXSIZE ? 1 : -1];
typedef char rdcu_frame_size_[sizeof(struct rdcu_frame) == RDCU_FRAME_BYTES ? 1 : -1];
typedef char rdcu_frame_type_[(unsigned long)&((struct rdcu_frame *)0)->type == RDCU_FRAME_TYPE ? 1 : -1];

#ifndef RDCU_API_SOUND_ONLY
static void zero(void *p, unsigned long n)
{
    unsigned char *s = (unsigned char *)p;
    while (n--) *s++ = 0;
}

static void copy(void *d, const void *s, unsigned long n)
{
    unsigned char *a = (unsigned char *)d;
    const unsigned char *b = (const unsigned char *)s;
    while (n--) *a++ = *b++;
}

/* RDCU_E_SMALL with the bytes that would do in retlen */
static unsigned short small(struct rdcu_apireq *r, unsigned long need)
{
    r->retlen = need;
    return RDCU_E_SMALL;
}

/* an array's bytes, held at FFFFFFFFh where the product does not fit */
static unsigned long bytes_of(unsigned long n, unsigned long size)
{
    return n > 0xFFFFFFFFUL / size ? 0xFFFFFFFFUL : n * size;
}

/* a single structure (section 3.5): written up to buflen, a caller of an earlier
   minor version answered by the part it knows; only no buffer is too small */
static unsigned short one(struct rdcu_apireq *r, unsigned char *buf, const void *s, unsigned long size)
{
    unsigned long n;
    if (buf == 0 || r->buflen == 0) return small(r, size);
    n = r->buflen < size ? r->buflen : size;
    copy(buf, s, n);
    r->retlen = n;
    return RDCU_E_OK;
}

/* an array's room (question 221): the whole of it, or RDCU_E_SMALL with nothing
   written; the count is held to buflen by a division, so that no product wraps */
static int room(const struct rdcu_apireq *r, const unsigned char *buf, unsigned long n, unsigned long size)
{
    return buf != 0 && n <= r->buflen / size;
}

#ifndef RDCU_API_VXD
/* RDCU_FN_INFO: the structure written up to the caller's buflen (record 0007,
   section 3.5), so that a caller written for an earlier minor version, with a
   smaller structure, is answered; only no buffer at all is too small */
static unsigned short api_info(struct rdcu_apireq *r, unsigned char *buf)
{
    struct rdcu_info in;
    unsigned char *s = (unsigned char *)&in;
    unsigned long i, n;
    if (buf == 0 || r->buflen == 0) return small(r, sizeof(in));
    for (i = 0; i < sizeof(in); i++) s[i] = 0;
    rdcu_api_info(&in);
    in.version = RDCU_API_VERSION;
    n = r->buflen < sizeof(in) ? r->buflen : sizeof(in);
    for (i = 0; i < n; i++) buf[i] = s[i];
    r->retlen = n;
    return RDCU_E_OK;
}
#endif

#ifndef RDCU_API_VXD
/* RDCU_FN_CDREQ: buf the DOS request header the CD device (RDCUCD.SYS) was given,
   served by the MSCDEX half (record 0011, sections 4 and 6), which sets the
   header's status word; a unit with no drive is answered at once (R5). The call
   itself succeeds, the answer being the header's. */
static unsigned short api_cdreq(struct rdcu_apireq *r, unsigned char *buf)
{
    unsigned need = RDCU_CDREQ_MIN;
    if (buf == 0 || r->buflen < need || buf[0] < need) return small(r, need);
    /* The fields past the request header that rdcucdx.c reads, by command: the
       sizes of rdcu_fwd_cd_packet (rdcuvfwd.c), which the Windows VxD holds its
       caller to. A buffer short of them RDCU_E_SMALL; a header whose own length
       is short of them gets the status the VxD gives it, its fields not read */
    switch (buf[2]) {
    case 3: case 12: need = 20; break;      /* IOCTL input and output */
    case 128: need = 25; break;             /* read long */
    case 131: need = 24; break;             /* seek */
    case 132: need = 22; break;             /* play audio */
    }
    if (r->buflen < need) return small(r, need);
    if (buf[0] < need) {
        buf[3] = 0x0C;                      /* error, done, general failure */
        buf[4] = 0x81;
        return RDCU_E_OK;
    }
    cd_dos_request(buf);
    return RDCU_E_OK;
}
#endif

/* RDCU_FN_USBTREE and RDCU_FN_HCS: the host asked first for the count, then for
   the entries, into the caller's buffer zeroed first; the host does not wait
   between the two (it answers in one stretch of the worker) */
static unsigned short api_tree(struct rdcu_apireq *r, unsigned char *buf)
{
    unsigned n = rdcu_api_tree(0, 0), m;
    if (!room(r, buf, n, sizeof(struct rdcu_usbnode))) return small(r, bytes_of(n, sizeof(struct rdcu_usbnode)));
    zero(buf, (unsigned long)n * sizeof(struct rdcu_usbnode));
    m = rdcu_api_tree((struct rdcu_usbnode *)buf, n);
    r->retlen = (unsigned long)(m < n ? m : n) * sizeof(struct rdcu_usbnode);
    return RDCU_E_OK;
}

static unsigned short api_hcs(struct rdcu_apireq *r, unsigned char *buf)
{
    unsigned n = rdcu_api_hcs(0, 0), m;
    if (n > RDCU_HC_MAX) n = RDCU_HC_MAX;
    if (!room(r, buf, n, sizeof(struct rdcu_hc))) return small(r, (unsigned long)n * sizeof(struct rdcu_hc));
    zero(buf, (unsigned long)n * sizeof(struct rdcu_hc));
    m = rdcu_api_hcs((struct rdcu_hc *)buf, n);
    r->retlen = (unsigned long)(m < n ? m : n) * sizeof(struct rdcu_hc);
    return RDCU_E_OK;
}

/* RDCU_FN_TBTREE (record 0034, section 7.1): an array as RDCU_FN_USBTREE is,
   RDCU_E_NODEV where no host interface is served, as WINUSB answers where it
   has none (its tbt.c, tbt_api_tree) */
static unsigned short api_tbtree(struct rdcu_apireq *r, unsigned char *buf)
{
    unsigned n = rdcu_api_tbt(0, 0), m;
    if (n == 0) return RDCU_E_NODEV;
    if (!room(r, buf, n, sizeof(struct rdcu_tbnode))) return small(r, bytes_of(n, sizeof(struct rdcu_tbnode)));
    zero(buf, (unsigned long)n * sizeof(struct rdcu_tbnode));
    m = rdcu_api_tbt((struct rdcu_tbnode *)buf, n);
    r->retlen = (unsigned long)(m < n ? m : n) * sizeof(struct rdcu_tbnode);
    return RDCU_E_OK;
}

/* RDCU_FN_USBEJECT: the host's answer; its one reason of its own goes in retlen */
static unsigned short api_eject(struct rdcu_apireq *r)
{
    unsigned short st = rdcu_api_eject(r->arg0);
    if (st != RDCU_E_EJECT_FULL) return st;
    r->retlen = RDCU_EJECT_FULL;
    return RDCU_E_DENIED;
}

/* RDCU_FN_USBDESC: WINUSB's blob, the device descriptor, the configuration and
   the BOS each after its 16-bit length; no BOS is read (its length 0) */
static unsigned short api_desc(struct rdcu_apireq *r, unsigned char *buf)
{
    const unsigned char *dev = 0, *cfg = 0;
    unsigned clen = 0;
    unsigned long need, n = 0;
    if (!rdcu_api_desc(r->arg0, &dev, &cfg, &clen) || dev == 0) return RDCU_E_NODEV;
    if (cfg == 0) clen = 0;
    need = 2 + 18 + 2 + (unsigned long)clen + 2;
    if (buf == 0 || r->buflen < need) return small(r, need);
    buf[n++] = 18;
    buf[n++] = 0;
    copy(buf + n, dev, 18);
    n += 18;
    buf[n++] = (unsigned char)clen;
    buf[n++] = (unsigned char)(clen >> 8);
    copy(buf + n, cfg, clen);
    n += clen;
    buf[n++] = 0;
    buf[n++] = 0;
    r->retlen = n;
    return RDCU_E_OK;
}

static unsigned short api_input(struct rdcu_apireq *r, unsigned char *buf)
{
    struct rdcu_input in;
    if (buf == 0 || r->buflen == 0) return small(r, sizeof(in));
    zero(&in, sizeof(in));
    rdcu_api_input(&in);
    if (in.ndev > RDCU_IN_MAXDEV) in.ndev = RDCU_IN_MAXDEV;
    return one(r, buf, &in, sizeof(in));
}

static unsigned short api_disks(struct rdcu_apireq *r, unsigned char *buf)
{
    struct rdcu_diskinfo d;
    unsigned n, i;
    for (n = 0; n < 256; n++) {
        zero(&d, sizeof(d));
        if (!rdcu_api_disk(n, &d)) break;
    }
    if (!room(r, buf, n, sizeof(d))) return small(r, (unsigned long)n * sizeof(d));
    for (i = 0; i < n; i++) {
        zero(&d, sizeof(d));
        rdcu_api_disk(i, &d);
        d.index = (unsigned char)i;
        d.model[sizeof(d.model) - 1] = 0;
        d.serial[sizeof(d.serial) - 1] = 0;
        d.letters[sizeof(d.letters) - 1] = 0;
        copy(buf + (unsigned long)i * sizeof(d), &d, sizeof(d));
    }
    r->retlen = (unsigned long)n * sizeof(d);
    return RDCU_E_OK;
}

/* RDCU_FN_RAWREAD (question 115: read only): arg0 the disk, arg1 its first
   sector (the device's sectors), arg2's low word the count and its bit 31 "count
   only" (the sectors read, nothing copied: the form WINUSB's benchmark uses).
   The count is held to the disk's end, to whole sectors of buflen and to what
   the host reads in one call; a first sector past the end RDCU_E_IO, as WINUSB's
   RAWIO answers it; a count of 0 reads nothing */
static unsigned short api_rawread(struct rdcu_apireq *r, unsigned char *buf)
{
    struct rdcu_diskinfo d;
    unsigned long cnt = r->arg2 & 0xFFFFUL, left, bytes = 0;
    int only = (r->arg2 & 0x80000000UL) != 0;
    unsigned short st;
    zero(&d, sizeof(d));
    if (r->arg0 > 255 || !rdcu_api_disk((unsigned)r->arg0, &d) || !d.present || d.ssize == 0) return RDCU_E_NODEV;
    if (!only && (buf == 0 || r->buflen < d.ssize)) return small(r, d.ssize);
    if (d.sectors_hi == 0 && r->arg1 >= d.sectors_lo) return RDCU_E_IO;
    /* the sectors from arg1 to the end; past 32 bits (sectors_hi set), at least
       the 32-bit sector numbers' rest, 0 standing for 2^32 */
    left = d.sectors_hi ? 0UL - r->arg1 : d.sectors_lo - r->arg1;
    if (left != 0 && cnt > left) cnt = left;
    if (!only && cnt > r->buflen / d.ssize) cnt = r->buflen / d.ssize;
    if (cnt == 0) return RDCU_E_OK;
    st = rdcu_api_read((unsigned)r->arg0, r->arg1, cnt, only ? 0 : buf, &bytes);
    if (st != RDCU_E_OK) return st;
    if (bytes > cnt * d.ssize) bytes = cnt * d.ssize;
    r->retlen = bytes;
    return RDCU_E_OK;
}

/* RDCU_FN_UNITS (record 0007, section 3.4): retlen the bytes in its low word
   and the first unit's drive in its high word */
static unsigned short api_units(struct rdcu_apireq *r, unsigned char *buf)
{
    unsigned n = 0, first = 0;
    const struct rdcu_unit *u = rdcu_api_units(&n, &first);
    if (u == 0) n = 0;
    if (!room(r, buf, n, sizeof(struct rdcu_unit)))
        return small(r, (((unsigned long)n * sizeof(struct rdcu_unit)) & 0xFFFFUL) | ((unsigned long)(first & 0xFF) << 16));
    copy(buf, u, (unsigned long)n * sizeof(struct rdcu_unit));
    r->retlen = (((unsigned long)n * sizeof(struct rdcu_unit)) & 0xFFFFUL) | ((unsigned long)(first & 0xFF) << 16);
    return RDCU_E_OK;
}

static unsigned short api_biosmap(struct rdcu_apireq *r, unsigned char *buf)
{
    struct rdcu_biosmap m;
    if (buf == 0 || r->buflen == 0) return small(r, sizeof(m));
    zero(&m, sizeof(m));
    rdcu_api_biosmap(&m);
    return one(r, buf, &m, sizeof(m));
}

#ifndef RDCU_API_VXD
/* RDCU_FN_LOG (record 0012, section 7; question 226): whole lines, from the
   oldest held */
static unsigned short api_log(struct rdcu_apireq *r, unsigned char *buf)
{
    unsigned long n;
    if (buf == 0 || r->buflen == 0) return RDCU_E_SMALL;
    n = rdcu_api_log((char *)buf, r->buflen);
    r->retlen = n < r->buflen ? n : r->buflen;
    return RDCU_E_OK;
}
#endif

#ifndef RDCU_API_VXD
/* RDCU_FN_LOGX (record 0007, section 16): the log's combined export, the host's
   image passed whole; arg0 the mode, arg1 and arg2 a cursor's epoch and next
   in RDCU_LOGX_CURSOR. A buffer below the image's header RDCU_E_SMALL, a mode
   not listed RDCU_E_BADARG, each before the host is asked; retlen the image's
   bytes */
static unsigned short api_logx(struct rdcu_apireq *r, unsigned char *buf)
{
    unsigned long n = 0;
    unsigned short st;
    if (buf == 0 || r->buflen < RDCU_LOGX_MIN) return small(r, RDCU_LOGX_MIN);
    if (r->arg0 > RDCU_LOGX_OLDEST) return RDCU_E_BADARG;
    if (r->arg0 != RDCU_LOGX_CURSOR && (r->arg1 || r->arg2)) return RDCU_E_BADARG;
    st = rdcu_api_logx(r->arg0, r->arg1, r->arg2, buf, r->buflen, &n);
    if (st == RDCU_E_OK) r->retlen = n < r->buflen ? n : r->buflen;
    return st;
}
#endif

#ifndef RDCU_API_VXD
/* RDCU_FN_SETOPT (record 0007, section 13): arg0 the option, arg1 its value,
   RDCU_OPT_ASK only asks; the value held to the option's bounds, the speed
   between 25 and 400 percent as WINUSB holds it (its usb.c, WINF_SETOPT), the
   log's level between 1 and 4 (question 595); retlen the value in force after
   the call, for either option (WINUSB answers the speed's alone); any other
   option RDCU_E_BADARG with nothing set (question 596). No buffer is read or
   written. */
static unsigned short api_setopt(struct rdcu_apireq *r)
{
    unsigned long v = r->arg1, lo, hi;
    unsigned opt;
    if (r->arg0 == RDCU_OPT_DEBUG) {
        opt = RDCU_OPT_DEBUG;
        lo = RDCU_OPT_DEBUGMIN;
        hi = RDCU_OPT_DEBUGMAX;
    } else if (r->arg0 == RDCU_OPT_SPEED) {
        opt = RDCU_OPT_SPEED;
        lo = RDCU_OPT_SPEEDMIN;
        hi = RDCU_OPT_SPEEDMAX;
    } else {
        return RDCU_E_BADARG;
    }
    if (v != RDCU_OPT_ASK) rdcu_api_setopt(opt, v < lo ? lo : v > hi ? hi : v);
    r->retlen = rdcu_api_getopt(opt);
    return RDCU_E_OK;
}
#endif

#endif /* !RDCU_API_SOUND_ONLY */

#ifdef RDCU_DOS_AUDIO
#include "rdcuauen.h"

/* The engine answers WINUSB's "bad function" to a call it cannot take as
   given: here the function exists, so it is a bad argument. */
static unsigned short sound(unsigned short status)
{
    return status == WINE_BADFN ? RDCU_E_BADARG : status;
}

static unsigned short api_audio_devs(struct rdcu_apireq *r, struct rdcu_auddev *out)
{
    int i;
    for (i = 0; i < MAXADEV; i++) {
        struct adev *a = adev_get(i);
        if (a && !a->hidden) r->retlen += RDCU_AUDDEV_BYTES;
    }
    if (out == NULL) return RDCU_E_OK;
    if (r->buflen < r->retlen) return RDCU_E_SMALL;
    for (i = 0; i < MAXADEV; i++) {
        struct adev *a = adev_get(i);
        unsigned j;
        if (a == NULL || a->hidden) continue;
        for (j = 0; j < sizeof(*out); j++) ((unsigned char *)out)[j] = 0;
        out->id = (unsigned char)i;
        out->type = a->type;
        out->caps = a->caps;
        out->insrcs = a->insrcs;
        out->rate = a->out.rate ? a->out.rate : a->in.rate;
        out->vid = a->vid;
        out->pid = a->pid;
        out->insrc = a->insrc;
        out->hwvol = a->hwvol;
        out->gone = a->gone;
        for (j = 0; j + 1 < sizeof(out->name) && a->name[j]; j++) out->name[j] = a->name[j];
        out++;
    }
    return RDCU_E_OK;
}

static unsigned short api_audio_midi(struct rdcu_apireq *r, const unsigned char *b)
{
    unsigned char msg[3];
    unsigned long len = r->buflen;
    if (len > 0xFFFFUL || (len && b == NULL)) return RDCU_E_BADARG;
    if (!len) {
        msg[0] = (unsigned char)r->arg1;
        msg[1] = (unsigned char)(r->arg1 >> 8);
        msg[2] = (unsigned char)(r->arg1 >> 16);
        b = msg;
        len = 3;
        if (msg[0] < 0x80 || (msg[0] & 0xE0) == 0xC0 || msg[0] == 0xF1 || msg[0] == 0xF3)
            len = 2;
        else if (msg[0] >= 0xF4)
            len = 1;
    }
    return (unsigned short)aeng_dev_midi((int)(r->arg0 & 0xFF), b, (int)len);
}

/* The /USBMIDIIN consumer can use the first input device's same byte
   queue through this entry. Each read consumes the bytes it returns. */
int rdcu_audio_midiin_shared(int dev, unsigned char *buf, int max, int cmd)
{
    struct adev *a = adev_get(dev);

    if (!a || a->gone || !(a->caps & WINAC_MIDIIN) || !a->ops->midiin)
        return -2;
    return a->ops->midiin(a, buf, max, cmd);
}

static unsigned short api_audio_midiin(struct rdcu_apireq *r, unsigned char *b)
{
    int n, max = 0;
    if (r->arg1 > 2) return RDCU_E_BADARG;
    if (!r->arg1) {
        if (!b || !r->buflen || r->buflen > 0xFFFFUL) return RDCU_E_BADARG;
        max = (int)r->buflen;
    }
    n = rdcu_audio_midiin_shared((int)(r->arg0 & 0xFF), max ? b : NULL, max, (int)r->arg1);
    if (n == -2) return RDCU_E_NODEV;
    if (n < 0) return r->arg1 ? RDCU_E_NODEV : RDCU_E_OK;
    if (!r->arg1) {
        if (n > max) return RDCU_E_IO;
        r->retlen = (unsigned long)n;
    }
    return RDCU_E_OK;
}

static unsigned short api_audio_mix(struct rdcu_apireq *r)
{
    unsigned long dev = r->arg0 & 0xFF;
    int set = (r->arg1 & RDCU_AUD_SET) != 0;
    /* Only bit 31 is a flag: the engine refuses any other selector bit. */
    int status = aeng_mix((int)dev, r->arg1 & ~RDCU_AUD_SET, set, r->arg2, &r->retlen);
    if (status == WINE_OK && set && (r->arg1 & ~RDCU_AUD_SET) == RDCU_MX_MUTE)
        rdcu_audio_mute((int)dev, r->arg2 != 0);
    if (status == WINE_OK && set) rdcu_api_audsave(dev);
    return sound((unsigned short)status);
}

#ifdef RDCU_API_SOUND_ONLY
/* The sound part of the Windows 3.x enhanced mode driver (record 0035, section
   15): the calls that need no ring. The part opens and controls the streams. */
unsigned short rdcu_api_sound(struct rdcu_apireq *r, void *buf)
{
    unsigned char *b = (unsigned char *)buf;
    r->retlen = 0;
    switch (r->fn) {
    case RDCU_FN_AUD_DEVS:
        return api_audio_devs(r, (struct rdcu_auddev *)b);
    case RDCU_FN_AUD_MIX:
        return api_audio_mix(r);
    case RDCU_FN_AUD_MIDI:
        return sound(api_audio_midi(r, b));
    case RDCU_FN_AUD_MIDIIN:
        return api_audio_midiin(r, b);
    case RDCU_FN_AUD_VOLS:
        return RDCU_E_NODEV;
    default:
        return RDCU_E_BADFN;
    }
}
#endif
#endif

#ifndef RDCU_API_SOUND_ONLY
#ifndef RDCU_API_VXD
/* RDCU_FN_AUD_VOLS (record 0035, section 5): 0 the saved mixer settings, WINUSB's
   winvolrec array answered whole or RDCU_E_SMALL (question 221); 1 the records
   set from buf, whole records held to RDCU_VOLS_MAX, the rest of buflen passed
   over; 2 the settings file's path, zero-terminated and held to buflen, retlen
   the bytes written with the zero. The host keeps the records and the path
   (rdcuini.c); nothing is applied to an engine until sound's step S2. */
static unsigned short api_vols(struct rdcu_apireq *r, unsigned char *buf)
{
    unsigned long n;
    switch (r->arg0) {
    case RDCU_VOLS_GET:
        n = rdcu_api_vols(0, 0);
        if (n > RDCU_VOLS_MAX) n = RDCU_VOLS_MAX;
        if (!room(r, buf, n, sizeof(struct rdcu_volrec))) return small(r, n * sizeof(struct rdcu_volrec));
        zero(buf, n * sizeof(struct rdcu_volrec));
        n = rdcu_api_vols((struct rdcu_volrec *)buf, (unsigned)n);
        if (n > r->buflen / sizeof(struct rdcu_volrec)) n = r->buflen / sizeof(struct rdcu_volrec);
        r->retlen = n * sizeof(struct rdcu_volrec);
        return RDCU_E_OK;
    case RDCU_VOLS_SET:
        if (buf == 0 || r->buflen < sizeof(struct rdcu_volrec)) return small(r, sizeof(struct rdcu_volrec));
        n = r->buflen / sizeof(struct rdcu_volrec);
        if (n > RDCU_VOLS_MAX) n = RDCU_VOLS_MAX;
        return rdcu_api_volset((const struct rdcu_volrec *)buf, (unsigned)n);
    case RDCU_VOLS_PATH:
        if (buf == 0 || r->buflen == 0) return small(r, RDCU_VOLS_PATHMAX);
        r->retlen = rdcu_api_volpath((char *)buf, r->buflen);
        if (r->retlen > r->buflen) r->retlen = r->buflen;
        return RDCU_E_OK;
    default:
        return RDCU_E_BADARG;
    }
}
#endif

#ifndef RDCU_API_VXD
/* RDCU_FN_FLUSH (record 0007, section 13; question 597): every present disk's
   cache written, as WINUSB's WINF_FLUSH writes them by blk_flush_all (its
   corent.c); retlen the disks flushed in its low word and those not flushed in
   its high word, each held to FFFFh; RDCU_E_IO where one was not, the others
   asked all the same (WINUSB answers WINE_OK always). No buffer is read or
   written. */
static unsigned short api_flush(struct rdcu_apireq *r)
{
    unsigned long done = 0, failed = 0;
    rdcu_api_flush(&done, &failed);
    if (done > 0xFFFFUL) done = 0xFFFFUL;
    if (failed > 0xFFFFUL) failed = 0xFFFFUL;
    r->retlen = done | (failed << 16);
    return failed ? RDCU_E_IO : RDCU_E_OK;
}
#endif

#ifndef RDCU_API_VXD
/* the ring's state is its place, its fill and whether its oldest byte begins a
   line: a full ring gives up its oldest byte for each new one, and the oldest
   byte held then begins a line exactly where the byte given up was a line's end */
void rdcu_api_logput(struct rdcu_logring *g, char c)
{
    unsigned long mask = g->size - 1;
    if (g->buf == 0 || g->size == 0 || (g->size & mask) != 0) return;
    if (g->used < g->size) {
        if (g->used == 0) g->whole = 1;
        g->used++;
    } else {
        g->whole = g->buf[g->pos] == '\n';
    }
    g->buf[g->pos] = c;
    g->pos = (g->pos + 1) & mask;
}
#endif

#ifndef RDCU_API_VXD
unsigned long rdcu_api_logcopy(const struct rdcu_logring *g, char *out, unsigned long max)
{
    unsigned long mask = g->size - 1, used = g->used, start, i, n, end;
    if (g->buf == 0 || g->size == 0 || (g->size & mask) != 0 || used > g->size) return 0;
    start = (g->pos - used) & mask;
    i = 0;
    if (!g->whole) {
        /* the oldest byte held is inside a line whose start was given up: from
           the first line's end on */
        while (i < used && g->buf[(start + i) & mask] != '\n') i++;
        if (i == used) return 0;
        i++;
    }
    start = (start + i) & mask;
    used -= i;
    end = 0;
    for (n = 0; n < used && n < max; n++)
        if (g->buf[(start + n) & mask] == '\n') end = n + 1;
    for (n = 0; n < end; n++) out[n] = g->buf[(start + n) & mask];
    return end;
}
#endif

#if (!defined(RDCU_ON_CONTRACT) || RDCU_API_V09) && !defined(RDCU_API_VXD)
/* Record 0045, slice 1: check the original far pointer before consulting
   the host's view of the whole linear range. */
static int usb_range(const struct rdcu_api_memory *mem, unsigned long farptr,
                     unsigned long len, unsigned long *first)
{
    unsigned long offset = farptr & 0xFFFFUL;
    unsigned long end;
    enum rdcu_api_address_class kind;

    if (!farptr || !len || len > 0x10000UL - offset) return 0;
    *first = (farptr >> 16) * 16 + offset;
    end = *first + len;
    if (*first < 0x500 || end > 0x100000UL) return 0;
    if (mem->classify == NULL) return 0;
    kind = mem->classify(mem->ctx, *first, end);
    return kind == RDCU_API_ADDRESS_CONVENTIONAL || kind == RDCU_API_ADDRESS_UMB;
}

#if RDCU_API_V09
static unsigned short api_serial(struct rdcu_apireq *r, void *buf,
                                  const struct rdcu_api_memory *mem)
{
    unsigned long request, payload, len = r->buflen ? r->buflen : 1;

    if (!mem || !usb_range(mem, mem->request, RDCU_REQ_BYTES, &request) || r->rsv || r->arg2)
        return RDCU_E_BADARG;
    if (r->fn == RDCU_FN_SER_RATE) {
        if (r->arg0 >= 2 || r->buf || r->buflen) return RDCU_E_BADARG;
        return rdcu_ser_rate(r);
    }
    if (r->arg0 || r->arg1) return RDCU_E_BADARG;
    if (r->buf && (!buf || !usb_range(mem, r->buf, len, &payload) ||
        (payload < request + RDCU_REQ_BYTES && request < payload + len)))
        return RDCU_E_BADARG;
    return rdcu_ser_list(r, r->buf ? buf : NULL);
}
#endif

static int usb_ep(unsigned long ep)
{
    return (ep & ~0x8FUL) == 0 && (ep & 0x0F) != 0;
}

static int usb_args(const struct rdcu_apireq *r)
{
    if (r->rsv) return 0;
    if (r->fn == RDCU_FN_USB_OPEN || r->fn == RDCU_FN_USB_IDENT) {
        if (!r->arg0 || r->arg0 >= RDCU_ID_HC) return 0;
    } else if (!(r->arg0 & RDCU_USB_HANDLE_BIT)) {
        return 0;
    }

    switch (r->fn) {
    case RDCU_FN_USB_OPEN:
        return !r->buf && !r->buflen;
    case RDCU_FN_USB_CLOSE:
        return !r->arg1 && !r->arg2 && !r->buf && !r->buflen;
    case RDCU_FN_USB_CONTROL:
        /* bmRequestType: type 3 and recipients 4 through 31 are reserved. */
        return (r->arg1 & 0x60) != 0x60 && (r->arg1 & 0x1F) <= 2 &&
               (r->arg2 >> 16) <= RDCU_USB_TIMEOUT_MAX && r->buflen <= RDCU_USB_CONTROL_MAX &&
               ((r->arg1 & 0x80) ? !r->buf : (!!r->buf == !!r->buflen));
    case RDCU_FN_USB_IDENT:
        return !r->arg1 && !r->arg2 && (!!r->buf == !!r->buflen);
    case RDCU_FN_USB_XFER:
        return usb_ep(r->arg1) && r->arg2 <= RDCU_USB_TIMEOUT_MAX &&
               r->buflen <= RDCU_USB_DATA_MAX &&
               ((r->arg1 & 0x80) ? (!r->buf && r->buflen) : (!!r->buf == !!r->buflen));
    case RDCU_FN_USB_RESETEP:
        return usb_ep(r->arg1) && !r->arg2 && !r->buf && !r->buflen;
    case RDCU_FN_USB_BENCH:
        return usb_ep(r->arg1) && !r->arg2 && r->buf && r->buflen == RDCU_USBBENCH_BYTES;
    case RDCU_FN_USB_READQ:
        return usb_ep(r->arg1) && (r->arg1 & 0x80) && r->arg2 <= RDCU_USB_TIMEOUT_MAX &&
               !r->buf && r->buflen && r->buflen <= RDCU_USB_DATA_MAX;
    case RDCU_FN_USB_POLL:
        return !(r->arg2 & ~((unsigned long)RDCU_USB_POLL_LARGE)) &&
               (r->arg1 || (!r->arg2 && !r->buflen)) &&
               (!!r->buf == !!r->buflen);
    case RDCU_FN_USB_CANCEL:
        return r->arg1 && !r->arg2 && !r->buf && !r->buflen;
    default:
        return 0;
    }
}

static unsigned short usb_stub(struct rdcu_apireq *r, void *buf,
                               const struct rdcu_api_memory *mem)
{
    unsigned long request, payload;

    if (mem == NULL || !usb_range(mem, mem->request, RDCU_REQ_BYTES, &request) || !usb_args(r))
        return RDCU_E_BADARG;
    if (r->buf) {
        if (!usb_range(mem, r->buf, r->buflen, &payload) ||
            (payload < request + RDCU_REQ_BYTES && request < payload + r->buflen))
            return RDCU_E_BADARG;
    }
    if (r->fn == RDCU_FN_USB_BENCH) {
        const volatile struct rdcu_usbbench *bench = buf;
        if (bench == NULL || bench->reserved || !bench->bytes_per_transfer ||
            bench->bytes_per_transfer > RDCU_USB_DATA_MAX || !bench->count ||
            bench->count > 65535UL || bench->timeout_ms > RDCU_USB_TIMEOUT_MAX ||
            !bench->depth || bench->depth > 8)
            return RDCU_E_BADARG;
    }
    switch (r->fn) {
    case RDCU_FN_USB_IDENT:
        return rdcu_xfer_ident(r, buf);
    case RDCU_FN_USB_OPEN:
        return rdcu_xfer_open(r);
    case RDCU_FN_USB_CLOSE:
        return rdcu_xfer_close(r->arg0);
    case RDCU_FN_USB_POLL:
        return rdcu_xfer_poll(r, buf, mem->bounded);
    case RDCU_FN_USB_CANCEL:
        return rdcu_xfer_cancel(r);
    default:
        if (mem->bounded) {
            r->retlen = 5;
            return RDCU_E_BUSY;
        }
        return rdcu_xfer_start(r, buf);
    }
}

#endif

/* The arguments a function reads (1 arg0, 2 arg1, 4 arg2). The others and
   the reserved word are 0, so that a later interface can give them a meaning.
   -1: a function that checks its own (serial, USB) or does not exist. */
static int args_read(unsigned fn)
{
    switch (fn) {
    case RDCU_FN_INFO: case RDCU_FN_USBTREE: case RDCU_FN_TBTREE: case RDCU_FN_HCS:
    case RDCU_FN_INPUT: case RDCU_FN_DISKS: case RDCU_FN_UNITS: case RDCU_FN_CDREQ:
    case RDCU_FN_BIOSMAP: case RDCU_FN_LOG: case RDCU_FN_FLUSH: case RDCU_FN_AUD_DEVS:
    case RDCU_FN_CAM_DEVS:
        return 0;
    case RDCU_FN_USBDESC: case RDCU_FN_USBEJECT: case RDCU_FN_AUD_VOLS:
    case RDCU_FN_CAM_MODES: case RDCU_FN_CAM_STOP:
        return 1;
    case RDCU_FN_SETOPT: case RDCU_FN_AUD_MIDI: case RDCU_FN_AUD_MIDIIN:
    case RDCU_FN_CAM_START: case RDCU_FN_CAM_FRAME:
        return 3;
    case RDCU_FN_RAWREAD: case RDCU_FN_LOGX: case RDCU_FN_AUD_OPEN: case RDCU_FN_AUD_CTL:
    case RDCU_FN_AUD_MIX:
        return 7;
    default:
        return -1;
    }
}

unsigned short rdcu_api_call(struct rdcu_apireq *r, void *buf)
{
    return rdcu_api_call_at(r, buf, NULL);
}

unsigned short rdcu_api_call_at(struct rdcu_apireq *r, void *buf, const struct rdcu_api_memory *mem)
{
    unsigned char *b = (unsigned char *)buf;
    int used = args_read(r->fn);

    r->retlen = 0;
#if defined(RDCU_ON_CONTRACT) && !RDCU_API_V09
    (void)mem;
#endif
    if (used >= 0 && (r->rsv || (!(used & 1) && r->arg0) || (!(used & 2) && r->arg1) ||
                      (!(used & 4) && r->arg2)))
        return RDCU_E_BADARG;
#ifdef RDCU_API_VXD
    /* the enhanced mode VxD answers these alone (record 0010, section 24);
       RDCU_FN_INFO it answers over the kept copy (rdcuvapi.c) */
    (void)mem;
    switch (r->fn) {
    case RDCU_FN_USBTREE:
        return api_tree(r, b);
    case RDCU_FN_USBDESC:
        return api_desc(r, b);
    case RDCU_FN_USBEJECT:
        return api_eject(r);
    case RDCU_FN_TBTREE:
        return api_tbtree(r, b);
    case RDCU_FN_HCS:
        return api_hcs(r, b);
    case RDCU_FN_INPUT:
        return api_input(r, b);
    case RDCU_FN_DISKS:
        return api_disks(r, b);
    case RDCU_FN_RAWREAD:
        return api_rawread(r, b);
    case RDCU_FN_UNITS:
        return api_units(r, b);
    case RDCU_FN_BIOSMAP:
        return api_biosmap(r, b);
    default:
        return RDCU_E_BADFN;
    }
}
#else
    switch (r->fn) {
#if RDCU_API_V09
    case RDCU_FN_SER_PORTS:
    case RDCU_FN_SER_RATE:
        return api_serial(r, b, mem);
#endif
    case RDCU_FN_USB_OPEN:
    case RDCU_FN_USB_CLOSE:
    case RDCU_FN_USB_CONTROL:
    case RDCU_FN_USB_IDENT:
    case RDCU_FN_USB_XFER:
    case RDCU_FN_USB_RESETEP:
    case RDCU_FN_USB_BENCH:
    case RDCU_FN_USB_READQ:
    case RDCU_FN_USB_POLL:
    case RDCU_FN_USB_CANCEL:
#if !defined(RDCU_ON_CONTRACT) || RDCU_API_V09
        return RDCU_API_V09 ? usb_stub(r, b, mem) : RDCU_E_BADFN;
#else
        return RDCU_E_BADFN;
#endif
    case RDCU_FN_INFO:
        return api_info(r, b);
    case RDCU_FN_USBTREE:
        return api_tree(r, b);
    case RDCU_FN_USBDESC:
        return api_desc(r, b);
    case RDCU_FN_USBEJECT:
        return api_eject(r);
    case RDCU_FN_TBTREE:
        return api_tbtree(r, b);
    case RDCU_FN_HCS:
        return api_hcs(r, b);
    case RDCU_FN_INPUT:
        return api_input(r, b);
    case RDCU_FN_DISKS:
        return api_disks(r, b);
    case RDCU_FN_RAWREAD:
        return api_rawread(r, b);
    case RDCU_FN_UNITS:
        return api_units(r, b);
    case RDCU_FN_CDREQ:
        return api_cdreq(r, b);
    case RDCU_FN_BIOSMAP:
        return api_biosmap(r, b);
    case RDCU_FN_LOG:
        return api_log(r, b);
    case RDCU_FN_LOGX:
        return api_logx(r, b);
    case RDCU_FN_SETOPT:
        return api_setopt(r);
    case RDCU_FN_FLUSH:
        return api_flush(r);
    /* the sound settings (record 0035, section 5) are the driver's own */
    case RDCU_FN_AUD_VOLS:
        return api_vols(r, b);
    /* The DOS image serves engine calls on its worker (record 0035, S2a). */
#ifdef RDCU_DOS_AUDIO
    case RDCU_FN_AUD_DEVS:
        return api_audio_devs(r, (struct rdcu_auddev *)b);
    case RDCU_FN_AUD_OPEN:
        /* no bit beyond the direction, and none beyond the float flag */
        if (r->arg0 > 0x1FFUL || r->arg2 > 0x1FFFFUL) return RDCU_E_BADARG;
        return sound((unsigned short)aeng_open((int)(r->arg0 & 0xFF), (r->arg0 >> 8) & 1,
                                               b ? r->buf : 0, r->arg1, r->arg2 & 0xFF,
                                               (r->arg2 >> 8) & 0xFF, (r->arg2 >> 16) & 1,
                                               &r->retlen));
    case RDCU_FN_AUD_CTL:
        return sound((unsigned short)aeng_ctl(r->arg0, r->arg1, r->arg2));
    case RDCU_FN_AUD_MIX:
        return api_audio_mix(r);
    case RDCU_FN_AUD_MIDI:
        return sound(api_audio_midi(r, b));
    case RDCU_FN_AUD_MIDIIN:
        return api_audio_midiin(r, b);
#else
    case RDCU_FN_AUD_DEVS:
    case RDCU_FN_AUD_OPEN:
    case RDCU_FN_AUD_CTL:
    case RDCU_FN_AUD_MIX:
    case RDCU_FN_AUD_MIDI:
    case RDCU_FN_AUD_MIDIIN:
        return RDCU_E_NODEV;
#endif
    case RDCU_FN_CAM_DEVS:
    case RDCU_FN_CAM_MODES:
    case RDCU_FN_CAM_START:
    case RDCU_FN_CAM_STOP:
    case RDCU_FN_CAM_FRAME:
#ifdef RDCU_CAM_GLUE
        return rdcu_cam_call(rdcu_api_camera, r, b);
#else
        return RDCU_E_NODEV;
#endif
    default:
        return RDCU_E_BADFN;
    }
}
#endif
#endif /* !RDCU_API_SOUND_ONLY */
