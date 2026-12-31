/* A USB device at the DOS class boundary. Completions come from the
   modeled deferred poll, through the real adapter and storage slots. */
#include <stdarg.h>
#include "rdcuasiu.h"
#include "rdcumssc.h"
#include "rdcumssg.h"
#include "rdcuosn.h"
#include "rdcublk.h"
#undef memset
#undef memcpy
#undef memcmp

struct ModelPipe {
    RDCU_OBJ_HEAD Head;
    RDCU_XFER *Pending;
    unsigned Address, Protocol, Stream;
    int Cancel;
    int Lost;               /* a stream handle after a failed close of its streams */
};

static RDCU_CORE model_core;
static RDCU_CTL_HEAD model_ctl = { &model_core };
static RDCU_OBJ_HEAD model_dev = { (RDCU_CTL *)&model_ctl };
static struct ModelPipe model_pipe[16];
static unsigned model_alt[256], model_speed, model_length, model_open;
static unsigned model_ready, model_commands, model_data, model_bad;
static unsigned model_tag, model_opcode, model_phase, model_bot_data, model_bot_read_ep;
static int model_fail_open;
/* The core's streams: what a query answers (0: the core has none), the
   opens and closes seen, the open that fails (its number from 1) and how,
   and the close's answer. */
static unsigned model_streams, model_stream_opens, model_stream_closes, model_stream_fail_at;
static RDCU_STATUS model_stream_fail, model_stream_close_status;
static unsigned model_lost_calls;
struct ModelSelection {
    unsigned Ifn, Alt, Open;
    RDCU_STATUS Status;
};
struct ModelSelectStep {
    RDCU_STATUS Status;
    int Move;
};
static struct ModelSelection model_selects[16];
static const struct ModelSelectStep *model_script;
static unsigned model_select_count, model_script_count;
static unsigned model_lba, model_lun, model_writes[2], model_flushes;
static unsigned model_medium, model_rmb, model_swap, model_two_luns, model_only_lun;
static unsigned model_product, model_serial, model_attach_stall;
static unsigned model_short_inquiry, model_no_medium, model_bot_open_with_uas;
static unsigned model_response_tag, model_response_code, model_tmf_functions[2];
static unsigned model_tmf_rejected, model_responses, model_resets, model_reset_ms, model_tmf_lun;
enum { MODEL_TMF_OK, MODEL_FAIL_TMF, MODEL_WITHHOLD_LUN_RESET, MODEL_WITHHOLD_ALL, MODEL_SWAP_ON_LUN_RESET };
static unsigned model_tmf_fault, model_stall_data, model_empty_first_bot;
static unsigned model_keep, model_keep_opcode, model_keep_max_lun, model_orphan;
static RDCU_XFER *model_late, *model_stalled_xfer;
static void *model_reserve, *model_stalled_buffer;
static unsigned model_exhaust_heap, model_uas_opens, model_uas_closes;
static unsigned model_data_cancelled;
static unsigned model_sense_format, model_sense_key;
static unsigned char model_sector[2][512];
static unsigned char model_high_sector[512], model_seed[512];
static unsigned model_drop_write_status, model_write_completion, model_write_ius;
static unsigned model_partial_cancel;
static unsigned char model_second_sector[512];
#define MODEL_HIGH_LBA 0x12341234UL
#define MODEL_SEED_LBA 0xABCD1234UL
static struct RdcuHost *model_host;
static RDCU_U32 model_ticket;
static int model_unplug, model_stall;
static unsigned model_tmf, model_dma_peak, model_stall_ms;
static unsigned char model_tag_bot[4];
static unsigned char model_config[65535];

/* USB 2.0 tables 9-10, 9-12 and 9-13; UAS 1.0 section 6.3.1. */
static const unsigned char model_bot[] = {
    9, 4, 0, 0, 2, 8, 6, 0x50, 0,
    7, 5, 0x85, 2, 0, 2, 0,
    7, 5, 0x06, 2, 0, 2, 0
};
static const unsigned char model_iu[] = {
    9, 4, 0, 1, 4, 8, 6, 0x62, 0,
    7, 5, 0x01, 2, 0, 2, 0,  4, 0x24, 1, 0,
    7, 5, 0x82, 2, 0, 2, 0,  4, 0x24, 2, 0,
    7, 5, 0x83, 2, 0, 2, 0,  4, 0x24, 3, 0,
    7, 5, 0x04, 2, 0, 2, 0,  4, 0x24, 4, 0
};

static RDCU_STATUS ModelInfo(RDCU_DEV *d, RDCU_DEV_INFO *info)
{
    (void)d;
    memset(info, 0, sizeof(*info));
    info->Device[0] = 18;
    info->Device[8] = 0x34;
    info->Device[9] = 0x12;
    info->Device[10] = (unsigned char)model_product;
    if (model_serial) {
        info->Device[12] = 2;
        info->Device[13] = 1;
        info->Device[16] = 3;
    }
    info->Config = model_config;
    info->ConfigLength = model_length;
    info->Speed = model_speed;
    info->Port = model_core.Class == RDCU_PCI_CLASS_XHCI && model_speed == RDCU_SPEED_HIGH ? 9 : 1;
    info->MaxTransfer = 65536;
    if (model_core.Class == RDCU_PCI_CLASS_EHCI) info->SgMax = 0x100000UL;
    if (model_core.Class == RDCU_PCI_CLASS_XHCI) info->SgMax = XHCI_ADAPT_MAX_TRANSFER;
    info->MaxControl = 4096;
    return RDCU_OK;
}

static RDCU_STATUS ModelSelect(RDCU_DEV *d, RDCU_U32 ifn, RDCU_U32 alt)
{
    const unsigned char *p;
    RDCU_STATUS status = RDCU_OK;
    unsigned step = model_select_count++;
    int move = 1;

    (void)d;
    if (step < model_script_count) {
        status = model_script[step].Status;
        move = model_script[step].Move;
    }
    if (model_core.Class == RDCU_PCI_CLASS_EHCI && ifn >= 32) {
        status = RDCU_E_NOT_SUPPLIED;
        move = 0;
    }
    if (move) {
        /* Budget the pinned engine's compact copy, parse and four
           endpoint searches before the modeled controller's select. */
        ModelProbeVisits(60);
        status = RDCU_E_PARAM;
        for (p = model_config + 9; p < model_config + model_length && *p; p += *p) {
            ModelProbeVisits(1);
            if (p[1] == 4 && p[2] == ifn && p[3] == alt) {
                model_alt[ifn] = (unsigned)alt;
                status = step < model_script_count ? model_script[step].Status : RDCU_OK;
                break;
            }
        }
    }
    if (status == RDCU_E_CANCELLED)
        RdcuSvcWaitCancel(model_host, RDCU_CANCEL_STOPPING);
    if (step < ARRAY_SIZE(model_selects)) {
        model_selects[step].Ifn = ifn;
        model_selects[step].Alt = alt;
        model_selects[step].Open = model_open;
        model_selects[step].Status = status;
    }
    return status;
}

/* USB 3.2 sections 9.6.6 and 9.6.7. */
static int ModelSuperEndpoint(const unsigned char *ep, const unsigned char *end)
{
    return end - ep >= 13 && ep[0] == 7 && ep[1] == 5 &&
           (ep[3] & 3) == 2 && ep[4] == 0 && ep[5] == 4 &&
           ep[7] == 6 && ep[8] == 0x30 && ep[9] <= 15 &&
           ep[10] <= 16 && ep[11] == 0 && ep[12] == 0;
}

static RDCU_STATUS ModelOpen(RDCU_DEV *d, const RDCU_U8 *ep, RDCU_PIPE **out)
{
    const unsigned char *p, *iface = NULL;
    unsigned i;
    (void)d;
    if (ep < model_config + 9 || ep >= model_config + model_length) return RDCU_E_PARAM;
    for (p = model_config + 9; p < ep; p += *p) {
        ModelProbeVisits(1);
        if (p[1] == 4) iface = p;
    }
    if (iface == NULL || iface[3] != model_alt[iface[2]]) return RDCU_E_PARAM;
    if (model_speed == RDCU_SPEED_SUPER && !ModelSuperEndpoint(ep, model_config + model_length))
        return RDCU_E_PARAM;
    if (iface[7] == 0x62 && ep[2] == model_fail_open) return RDCU_E_NOMEM;
    for (i = 1; i < ARRAY_SIZE(model_pipe); i++) {
        if (model_pipe[i].Address == 0) {
            model_pipe[i].Address = ep[2];
            model_pipe[i].Protocol = iface[7];
            /* An independent BOT interface starts with its own command phase. */
            model_open++;
            if (iface[7] == 0x50) {
                if (ep[2] & 0x80) model_phase = 0;
                if (model_uas_closes != model_uas_opens) model_bot_open_with_uas = 1;
            }
            if (iface[7] == 0x62) {
                model_uas_opens++;
                if (model_exhaust_heap && model_uas_opens == 1)
                    model_reserve = rdcu_heap_alloc(rdcu_os.heap_size - rdcu_os.heap_used - 16);
            }
            *out = (RDCU_PIPE *)&model_pipe[i];
            return RDCU_OK;
        }
    }
    return RDCU_E_NOMEM;
}

static void ModelDone(struct ModelPipe *p, RDCU_STATUS status, unsigned length)
{
    RDCU_XFER *x = p->Pending;
    p->Pending = NULL;
    p->Cancel = 0;
    x->Status = status;
    x->Actual = length;
    if (x == model_stalled_xfer && status == RDCU_E_CANCELLED) model_data_cancelled++;
    x->Complete(x);
}

static RDCU_STATUS ModelCancel(RDCU_PIPE *pipe)
{
    struct ModelPipe *p = (struct ModelPipe *)pipe;
    if (p->Lost) model_lost_calls++;
    if (p->Address == model_orphan && p->Pending != NULL) {
        model_late = p->Pending;
        return RDCU_E_CANCELLED;
    }
    if (p->Pending != NULL) ModelDone(p, RDCU_E_CANCELLED, 0);
    return RDCU_OK;
}

static RDCU_U32 ModelCancelRequest(RDCU_PIPE *pipe)
{
    struct ModelPipe *p = (struct ModelPipe *)pipe;

    p->Cancel = p->Pending != NULL;
    return p->Cancel;
}

static RDCU_BOOL ModelCancelOne(RDCU_PIPE *pipe, RDCU_XFER *x)
{
    struct ModelPipe *p = (struct ModelPipe *)pipe;

    if (p->Pending != x) return RDCU_FALSE;
    p->Cancel = 1;
    return RDCU_TRUE;
}

/* The streams of an endpoint gone, what they held cancelled. */
static void ModelDropStreams(unsigned address)
{
    unsigned i;

    for (i = 1; i < ARRAY_SIZE(model_pipe); i++)
        if (model_pipe[i].Stream != 0 && model_pipe[i].Address == address) {
            model_pipe[i].Lost = 0;     /* the core's own close */
            (void)ModelCancel((RDCU_PIPE *)&model_pipe[i]);
            model_pipe[i].Address = model_pipe[i].Stream = 0;
        }
}

static unsigned ModelStreamCount(void)
{
    unsigned i, n = 0;

    for (i = 1; i < ARRAY_SIZE(model_pipe); i++)
        n += model_pipe[i].Stream != 0;
    return n;
}

static RDCU_STATUS ModelStreamsQuery(RDCU_PIPE *pipe, RDCU_U32 *count, RDCU_U32 *answer)
{
    (void)pipe;
    *count = model_streams;
    *answer = 0;
    return RDCU_OK;
}

/* One-shot faults of the BIOS-disk probe, and a stream open that takes the
   heap the binding's second pool check asks for. */
#define MODEL_PEEK_MAX_LUN      1U
#define MODEL_PEEK_CAPACITY     2U
#define MODEL_PEEK_CLASS_RESET  4U
#define MODEL_PEEK_CSW_STALL    8U
#define MODEL_PEEK_CSW_TAG      16U     /* a status with another command's tag */
#define MODEL_PEEK_CSW_RESIDUE  32U     /* a status that names data not sent */
static unsigned model_peek_fault, model_stream_hog;
static void *model_hogged;

static RDCU_STATUS ModelPipeReset(RDCU_PIPE *pipe)
{
    (void)pipe;
    return RDCU_OK;
}

static RDCU_STATUS ModelStreamsOpen(RDCU_PIPE *pipe, RDCU_U32 count, RDCU_U32 decl,
                                    RDCU_PIPE **handles, RDCU_U32 *answer)
{
    struct ModelPipe *p = (struct ModelPipe *)pipe;
    unsigned i, n;

    (void)decl;
    *answer = 0;
    model_stream_opens++;
    if (model_stream_opens == model_stream_fail_at) return model_stream_fail;
    if (model_stream_hog && model_hogged == NULL)
        model_hogged = rdcu_heap_alloc(rdcu_os.heap_size - rdcu_os.heap_used - 6UL * 1024);
    if (count > model_streams) return RDCU_E_PARAM;
    for (n = 1; n <= count; n++) {
        for (i = 1; i < ARRAY_SIZE(model_pipe) && model_pipe[i].Address != 0; i++) {
        }
        if (i == ARRAY_SIZE(model_pipe)) return RDCU_E_NOMEM;
        model_pipe[i].Address = p->Address;
        model_pipe[i].Protocol = p->Protocol;
        model_pipe[i].Stream = n;
        handles[n - 1] = (RDCU_PIPE *)&model_pipe[i];
    }
    return RDCU_OK;
}

static RDCU_STATUS ModelStreamsClose(RDCU_PIPE *pipe)
{
    model_stream_closes++;
    if (model_stream_close_status != RDCU_OK) {
        unsigned i;
        for (i = 1; i < ARRAY_SIZE(model_pipe); i++)
            if (model_pipe[i].Stream != 0 &&
                model_pipe[i].Address == ((struct ModelPipe *)pipe)->Address)
                model_pipe[i].Lost = 1;
        return model_stream_close_status;
    }
    ModelDropStreams(((struct ModelPipe *)pipe)->Address);
    if (model_hogged != NULL) {
        rdcu_heap_free(model_hogged);
        model_hogged = NULL;
    }
    return RDCU_OK;
}

static RDCU_STATUS ModelClose(RDCU_PIPE *pipe)
{
    struct ModelPipe *p = (struct ModelPipe *)pipe;
    RDCU_STATUS status = ModelCancel(pipe);

    if (p->Stream == 0) ModelDropStreams(p->Address);

    if (p->Address == model_keep && model_late != NULL) status = RDCU_E_KEPT;
    if (p->Protocol == 0x62) {
        model_uas_closes++;
        if (model_reserve != NULL) {
            rdcu_heap_free(model_reserve);
            model_reserve = NULL;
        }
    }
    p->Address = 0;
    model_open--;
    return status;
}

/* the drive is not there when the port is reset: no restore */
static unsigned model_reset_gone;

static RDCU_STATUS ModelReset(RDCU_DEV *dev, RDCU_U32 kind)
{
    RDCU_STATUS s;
    unsigned i, begin = now_ms;

    if (kind != RDCU_RESET_PORT) return RDCU_E_REFUSED;
    /* A reset storm must fail the fixture without wedging the suite. */
    if (model_attach_stall && model_resets != 0) return RDCU_E_GONE;
    RdcuSvcDevResetBegin(model_host, dev);
    if (model_keep && model_late != NULL) {
        RdcuSvcDevResetEnd(model_host, dev, RDCU_E_KEPT);
        return RDCU_E_KEPT;
    }
    model_resets++;
    for (i = 1; i < ARRAY_SIZE(model_pipe); i++)
        if (model_pipe[i].Address != 0 && model_pipe[i].Stream == 0)
            (void)ModelClose((RDCU_PIPE *)&model_pipe[i]);
    model_phase = 0;
    model_stall = 0;
    if (model_swap) model_medium ^= 1;
    memset(model_alt, 0, sizeof(model_alt));
    if (model_reset_gone) {
        RdcuSvcDevResetEnd(model_host, dev, RDCU_E_GONE);
        return RDCU_E_GONE;
    }
    s = RdcuSvcDevResetRestore(model_host, dev);
    RdcuSvcDevResetEnd(model_host, dev, s);
    model_reset_ms = now_ms - begin;
    return s;
}

static RDCU_PIPE *ModelPipe0(RDCU_DEV *d)
{
    (void)d;
    return (RDCU_PIPE *)&model_pipe[0];
}

static RDCU_STATUS ModelSubmit(RDCU_PIPE *pipe, RDCU_XFER *x)
{
    struct ModelPipe *p = (struct ModelPipe *)pipe;
    if (p->Pending != NULL || x->StreamId != 0) {
        model_bad++;
        return RDCU_E_PARAM;
    }
    p->Pending = x;
    if (model_stall_data && model_stall && p->Address == 0x83) {
        model_stalled_xfer = x;
        model_stalled_buffer = x->Buffer;
        memset(x->Buffer, 0xD1, x->Length);
    }
    return RDCU_OK;
}

static void ModelData(unsigned char *b, unsigned n)
{
    memset(b, 0, n);
    switch (model_opcode) {
    case 0xA0:                                  /* REPORT LUNS */
        if (model_two_luns && n >= 24) {
            b[3] = 16;
            b[17] = 5;
        } else if (n >= 16) {
            b[3] = 8;
            b[9] = (unsigned char)model_only_lun;
        }
        break;
    case 0x12:                                  /* INQUIRY */
        if (n >= 36) { b[1] = model_rmb ? 0x80 : 0; b[4] = 31; }
        break;
    case 0x03:                                  /* REQUEST SENSE */
        if (model_no_medium && n >= 18) {
            b[0] = 0x70; b[2] = 2; b[7] = 10; b[12] = 0x3A;
        }
        break;
    case 0x25:                                  /* READ CAPACITY (10) */
        if (n >= 8) { b[2] = 0xFF; b[3] = 0xFF; b[6] = 2; }
        break;
    case 0x1A: if (n >= 4) b[0] = 3; break;     /* MODE SENSE (6) */
    case 0x28:                                  /* READ (10) */
        if (model_product && n == 512 && model_lba == 0) {
            b[0] = 0xEB; b[1] = 0x3C; b[2] = 0x90;
            memcpy(b + 3, "MSDOS5.0", 8);
            b[12] = 2;    /* bytes per sector */
            b[13] = 4;    /* sectors per cluster */
            b[14] = 1;    /* reserved sectors */
            b[16] = 2;    /* FATs */
            b[18] = 2;    /* root directory entries, high byte */
            b[21] = 0xF8;
            b[22] = 64;   /* sectors per FAT */
            b[34] = 1;    /* total sectors: 65536 */
            b[510] = 0x55; b[511] = 0xAA;
        }
        if (n == sizeof(model_sector[0]) && model_lba == 0x1234)
            memcpy(b, model_sector[model_medium], n);
        if (model_lba == 0x1234 && n == 1024) {
            memcpy(b, model_sector[model_medium], 512);
            memcpy(b + 512, model_second_sector, 512);
        }
        if (n == sizeof(model_high_sector) && model_lba == MODEL_HIGH_LBA)
            memcpy(b, model_high_sector, n);
        if (n == sizeof(model_seed) && model_lba == MODEL_SEED_LBA)
            memcpy(b, model_seed, n);
        break;
    }
}

static unsigned model_lba_high;             /* the last read's or write's address past 32 bits */

static int ModelHasData(void)
{
    return model_opcode == 0xA0 || model_opcode == 0x12 ||
           model_opcode == 0x25 || model_opcode == 0x1A ||
           model_opcode == 0x28 || model_opcode == 0x2A ||
           model_opcode == 0x5A || model_opcode == 0x03;
}

/* UAS 1.0 sections 6.2.5 and 6.2.8. The TMF has its own tag. */
static unsigned ModelTmfCode(const unsigned char *iu)
{
    unsigned function = iu[4], task = ((unsigned)iu[6] << 8) | iu[7];

    if (iu[8] == 0 && iu[9] == model_lun &&
        ((function == UAS_TMF_ABORT_TASK && task != 0 && task == model_tag) ||
         (function == UAS_TMF_LOGICAL_UNIT_RESET && task == 0)))
        return UAS_RC_TMF_COMPLETE;
    return UAS_RC_TMF_FAILED;
}

static void ModelPoll(void)
{
    struct ModelPipe *p;
    unsigned i, n;
    unsigned char *b;

    if (rdcu_os.dma_used > model_dma_peak) model_dma_peak = rdcu_os.dma_used;
    if (model_timed_poll) now_ms += 100;
    /* Let a broken engine turn fail the test instead of trapping the model. */
    if (model_timed_poll && now_ms - model_stall_ms > 60000) {
        RdcuSvcWaitCancel(model_host, RDCU_CANCEL_STOPPING);
        model_stall = 0;
        model_timed_poll = 0;
    }
    for (i = 0; i < ARRAY_SIZE(model_pipe); i++) {
        p = &model_pipe[i];
        if (p->Pending == NULL) continue;
        if (model_orphan && p->Address == model_orphan && model_opcode == model_keep_opcode && model_late == NULL) {
            model_late = p->Pending;
            RdcuSvcWaitCancel(model_host, RDCU_CANCEL_STOPPING);
        }
        if (p->Address == model_orphan && p->Pending == model_late) continue;
        if (model_late == NULL &&
            ((model_keep && p->Address == model_keep && model_opcode == model_keep_opcode) ||
             (model_keep_max_lun && i == 0 && p->Pending->Setup[0] == 0xA1 &&
              p->Pending->Setup[1] == 0xFE))) {
            model_late = p->Pending;
            p->Pending = NULL;
            p->Cancel = 0;
            model_late->Status = RDCU_E_KEPT;
            model_late->Actual = 0;
            RdcuSvcXferKept(model_host, model_late);
            continue;
        }
        if (p->Cancel) {
            n = 0;
            if (p->Protocol == 0x62 && p->Address == 4 &&
                (model_write_completion == 4 || model_write_completion == 5)) {
                model_partial_cancel = n = 512;
                model_write_completion = 0;
            }
            ModelDone(p, RDCU_E_CANCELLED, n);
            continue;
        }
        if (p->Stream != 0 && p->Stream != (model_phase == 4 ? model_response_tag : model_tag))
            continue;                   /* another tag's ring */
        b = p->Pending->Buffer;
        n = (unsigned)p->Pending->Length;
        if (i == 0 && (((model_peek_fault & MODEL_PEEK_MAX_LUN) &&
                        p->Pending->Setup[0] == 0xA1 && p->Pending->Setup[1] == 0xFE) ||
                       ((model_peek_fault & MODEL_PEEK_CLASS_RESET) &&
                        p->Pending->Setup[0] == 0x21 && p->Pending->Setup[1] == 0xFF))) {
            model_peek_fault &= p->Pending->Setup[1] == 0xFE ? ~MODEL_PEEK_MAX_LUN
                                                             : ~MODEL_PEEK_CLASS_RESET;
            ModelDone(p, RDCU_E_IO, 0);
            continue;
        }
        if (i != 0 && p->Protocol != 0x62 && p->Protocol != 1 && (p->Address & 0x80) &&
            model_phase == 2 && model_opcode == 0x25 &&
            (model_peek_fault & MODEL_PEEK_CAPACITY)) {
            model_peek_fault &= ~MODEL_PEEK_CAPACITY;
            model_phase = 0;
            ModelDone(p, RDCU_E_IO, 0);
            continue;
        }
        if (i != 0 && p->Protocol != 0x62 && p->Protocol != 1 && (p->Address & 0x80) &&
            model_phase == 3 && model_opcode == 0x25 &&
            (model_peek_fault & MODEL_PEEK_CSW_STALL)) {
            model_peek_fault &= ~MODEL_PEEK_CSW_STALL;
            ModelDone(p, RDCU_E_STALL, 0);
            continue;
        }
        if (i == 0) {
            const unsigned char *setup = p->Pending->Setup;
            if (model_serial && setup[0] == 0x80 && setup[1] == 6 &&
                setup[2] == 3 && setup[3] == 3 && setup[4] == 9 && setup[5] == 4 && n >= 4) {
                b[0] = 4; b[1] = 3; b[2] = (unsigned char)model_serial; b[3] = 0;
                n = 4;
            } else if (setup[0] == 0x21 && setup[1] == 0 && n == 12) {
                model_opcode = b[0];       /* CBI ADSC */
                model_lba = ((unsigned)b[2] << 24) | ((unsigned)b[3] << 16) |
                            ((unsigned)b[4] << 8) | b[5];
            } else if (n) {
                b[0] = 0;                   /* BOT GET MAX LUN */
            }
        } else if (p->Protocol == 0x62) {
            /* UAS 1.0 sections 6.2.2, 6.2.5, 6.2.7 and 6.2.8. */
            if (p->Address == 1 && n >= 32 && b[0] == 1) {
                model_tag = ((unsigned)b[2] << 8) | b[3];
                model_lun = b[9];
                model_opcode = b[16];
                /* READ(16) and WRITE(16): served as the ten-byte forms, the address's high half apart */
                if (model_opcode == 0x28 || model_opcode == 0x2A) model_lba_high = 0;
                if (model_opcode == 0x88 || model_opcode == 0x8A) {
                    model_opcode -= 0x60;
                    model_lba_high = b[18] * 0x1000000U + b[19] * 0x10000U + b[20] * 0x100U + b[21];
                }
                if (model_opcode == 0x2A) model_write_ius++;
                if (model_attach_stall && model_opcode == 0x12 && model_commands == 2) {
                    model_stall = model_stall_data = model_timed_poll = model_parkable = 1;
                    model_stall_ms = now_ms;
                    model_tmf_fault = MODEL_WITHHOLD_ALL;
                }
                if (model_no_medium && model_opcode == 0) {
                    model_sense_format = 0x70;
                    model_sense_key = 2;
                }
                model_lba = ((unsigned)b[18] << 24) | ((unsigned)b[19] << 16) |
                            ((unsigned)b[20] << 8) | b[21];
                if (b[16] & 0x80 && model_opcode != b[16])
                    model_lba = ((unsigned)b[22] << 24) | ((unsigned)b[23] << 16) | ((unsigned)b[24] << 8) | b[25];
                if (model_opcode == 0x2A) model_writes[model_medium]++;
                if (model_opcode == 0x35) model_flushes++;
                /* with streams no READY IU: the data goes on its stream */
                model_phase = ModelHasData() && !model_sense_format &&
                              !(model_opcode == 0x2A && model_write_completion == 3) ?
                              (ModelStreamCount() ? 2 : 1) : 3;
                model_commands++;
            } else if (p->Address == 1 && n >= 16 && b[0] == 5) {
                model_response_tag = ((unsigned)b[2] << 8) | b[3];
                model_response_code = ModelTmfCode(b);
                if (model_response_code != UAS_RC_TMF_COMPLETE) model_tmf_rejected++;
                if (model_tmf_fault != MODEL_TMF_OK &&
                    (model_tmf_fault != MODEL_SWAP_ON_LUN_RESET || b[4] != UAS_TMF_LOGICAL_UNIT_RESET))
                    model_response_code = UAS_RC_TMF_FAILED;
                if (model_tmf < ARRAY_SIZE(model_tmf_functions))
                    model_tmf_functions[model_tmf] = b[4];
                model_tmf_lun = b[9];
                model_tmf++;
                model_phase = 4;
            } else if (p->Address == 0x82 && model_phase == 4 &&
                       (model_tmf_fault <= MODEL_FAIL_TMF || model_tmf_fault == MODEL_SWAP_ON_LUN_RESET ||
                        (model_tmf_fault == MODEL_WITHHOLD_LUN_RESET && model_tmf == 1))) {
                memset(b, 0, 8);
                b[0] = 4;                     /* RESPONSE IU */
                b[2] = (unsigned char)(model_response_tag >> 8);
                b[3] = (unsigned char)model_response_tag;
                b[7] = (unsigned char)model_response_code;
                n = 8;
                model_responses++;
                model_phase = 0;
                if (model_response_code == UAS_RC_TMF_COMPLETE) {
                    model_stall = 0;
                    model_drop_write_status = 0;
                    if (model_tmf_fault == MODEL_SWAP_ON_LUN_RESET) model_medium ^= 1;
                }
            } else if (p->Address == 0x82 && model_phase == 1 && (!model_stall || model_stall_data)) {
                memset(b, 0, 4);
                b[0] = model_opcode == 0x2A ? 7 : 6;
                b[2] = (unsigned char)(model_tag >> 8);
                b[3] = (unsigned char)model_tag;
                n = 4;
                model_phase = 2;
                model_ready++;
            } else if (p->Address == 0x82 && model_phase == 3) {
                if (model_drop_write_status && model_opcode == 0x2A) continue;
                memset(b, 0, 16);
                b[0] = 3;
                b[2] = (unsigned char)(model_tag >> 8);
                b[3] = (unsigned char)model_tag;
                n = 16;
                if (model_opcode == 0x2A && model_write_completion == 3) {
                    b[6] = 8;                  /* BUSY before WRITE READY */
                    model_write_completion = 0;
                }
                if (model_sense_format) {
                    unsigned asc = model_sense_key == 2 ? 0x3A :
                                   model_sense_key == 7 ? 0x27 :
                                   model_sense_key == 4 ? 0x44 :
                                   model_write_completion == 4 ? 0x29 : 0x28;
                    b[6] = 2;                  /* CHECK CONDITION */
                    if (model_sense_format == 0x70) {
                        b[15] = 18;
                        memset(b + 16, 0, 18);
                        b[16] = 0x70;
                        b[18] = (unsigned char)model_sense_key;
                        b[23] = 10;
                        b[28] = (unsigned char)asc;
                        b[29] = 1;
                    } else {
                        b[15] = 8;
                        memset(b + 16, 0, 8);
                        b[16] = (unsigned char)model_sense_format;
                        b[17] = (unsigned char)model_sense_key;
                        b[18] = (unsigned char)asc;
                        b[19] = 1;
                    }
                    n += b[15];
                    model_sense_format = 0;
                }
                model_phase = 0;
            } else if (model_phase == 2 && (p->Address == 0x83 || p->Address == 4)) {
                if (model_stall) continue;
                if (p->Address == 0x83) {
                    ModelData(b, n);
                    /* REPORT LUNS and the engine's INQUIRY have completed. */
                    if (model_short_inquiry && model_opcode == 0x12 && model_commands > 2)
                        n = 4;
                } else if (n == 1024 && model_lba == 0x1234) {
                    memcpy(model_sector[model_medium], b, 512);
                    if (model_write_completion == 4 || model_write_completion == 5) {
                        /* Leave data-out pending after committing its prefix.
                           The matching final Status IU drives the cancel. */
                        model_sense_format = 0x70;
                        model_sense_key = model_write_completion == 5 ? 7 : 6;
                        model_phase = 3;
                        continue;
                    }
                    if (model_write_completion == 1) {
                        n = 512;
                    } else {
                        memcpy(model_second_sector, b + 512, 512);
                        if (model_write_completion == 2) {
                            model_sense_format = 0x73;
                            model_sense_key = 4;
                        }
                    }
                    model_write_completion = 0;
                } else if (n == sizeof(model_sector[0]) && model_lba == 0x1234) {
                    memcpy(model_sector[model_medium], b, n);
                } else if (n == sizeof(model_high_sector) && model_lba == MODEL_HIGH_LBA) {
                    memcpy(model_high_sector, b, n);
                }
                model_phase = 3;
                model_data++;
            } else {
                continue;
            }
        } else if (p->Protocol == 1) {
            if (p->Address & 0x80) {
                ModelData(b, n);
            } else if (model_opcode == 0x2A && model_lba == 0x1234 && n == 512) {
                memcpy(model_sector[model_medium], b, n);
            }
        } else {
            /* BOT 1.0 sections 5.1 and 5.2. */
            if (model_phase == 0 && !(p->Address & 0x80) && n == 31) {
                memcpy(model_tag_bot, b + 4, 4);
                model_opcode = b[15];
                model_lba = ((unsigned)b[17] << 24) | ((unsigned)b[18] << 16) |
                            ((unsigned)b[19] << 8) | b[20];
                model_bot_data = b[8] | b[9] | b[10] | b[11];
                model_phase = model_bot_data ? 2 : 3;
            } else if (model_phase == 2) {
                if (p->Address & 0x80) {
                    if (model_opcode == 0x28) model_bot_read_ep = p->Address;
                    ModelData(b, n);
                }
                if (model_empty_first_bot && p->Address == 0x85 && model_opcode == 0x12 && n >= 5)
                    b[0] = 0x7F;
                model_phase = 3;
            } else if (model_phase == 3 && (p->Address & 0x80) && n == 13) {
                memset(b, 0, n);
                memcpy(b, "USBS", 4);
                memcpy(b + 4, model_tag_bot, 4);
                if (model_no_medium && model_opcode == 0) b[12] = 1;
                if (model_opcode == 0x25 && (model_peek_fault & MODEL_PEEK_CSW_TAG)) b[5] ^= 1;
                if (model_opcode == 0x25 && (model_peek_fault & MODEL_PEEK_CSW_RESIDUE)) b[8] = 4;
                model_phase = 0;
            } else {
                continue;
            }
        }
        ModelDone(p, RDCU_OK, n);
        if (model_unplug && model_writes[model_medium] != 0) {
            model_unplug = 0;
            model_ticket = RdcuSvcDevAbsent(model_host, (RDCU_DEV *)&model_dev);
            /* The core closes what the class left open on an owed detach. */
            for (i = 1; i < ARRAY_SIZE(model_pipe); i++)
                if (model_pipe[i].Address != 0 && model_pipe[i].Stream == 0)
                    (void)ModelClose((RDCU_PIPE *)&model_pipe[i]);
            return;
        }
    }
}

/* One flush of the slot, which reaches the drive. A drive of this identity
   that left with writes not flushed is told by the flush failing once, the
   command sent and answered all the same (the class's lost-write rule); the
   next flush succeeds. */
static int ModelSync(unsigned unit)
{
    int r = UsbScsiSync(unit);

    if (r == USB_ERR_IO && model_flushes == 1) {
        model_flushes = 0;
        r = UsbScsiSync(unit);
    }
    return r == USB_OK && model_flushes == 1;
}

static int ModelIoAt(unsigned unit, unsigned char opcode, unsigned char *bytes, unsigned length, ULONG lba)
{
    SCSI_REQ r;

    memset(&r, 0, sizeof(r));
    r.Target = (UCHAR)unit;
    r.Direction = opcode == 0x2A ? SCSI_DIR_OUT : SCSI_DIR_IN;
    r.CdbLength = 10;
    r.Cdb[0] = opcode;
    r.Cdb[2] = (UCHAR)(lba >> 24);
    r.Cdb[3] = (UCHAR)(lba >> 16);
    r.Cdb[4] = (UCHAR)(lba >> 8);
    r.Cdb[5] = (UCHAR)lba;
    r.Cdb[8] = (unsigned char)(length / 512);
    r.Data = bytes;
    r.DataLength = length;
    return UsbScsiExecute(&r) && (r.SrbStatus & 0x3F) == SRBST_SUCCESS &&
           r.Transferred == length;
}

static int ModelIo(unsigned unit, unsigned char opcode, unsigned char *bytes, unsigned length)
{
    return ModelIoAt(unit, opcode, bytes, length, 0x1234);
}

static void ModelSense(unsigned unit, unsigned format)
{
    struct sdisk disk;
    unsigned char data[512] = {0};
    unsigned before;
    int result;

    memset(&disk, 0, sizeof(disk));
    disk.b.priv = &disk;
    disk.b.ssize = sizeof(data);
    disk.b.maxxfer = 1;
    disk.b.sectors = (u64)1 << 40;
    disk.slot = unit;
    disk.gen = slot_gen(unit);
    disk.used = 1;
    model_sense_format = format;
    model_sense_key = 7;
    model_rw_log[0] = 0;
    result = sd_rw(&disk.b, 0x1234, 1, data, 1);
    check(result == -3 && !disk.lost && strstr(model_rw_log, "sense 7/27/01") != NULL,
          "DATA PROTECT Status IU gives DOS write protection and decoded sense", format);

    model_sense_format = format;
    model_sense_key = 6;
    before = model_commands;
    result = sd_rw(&disk.b, 0x1234, 1, data, 0);
    check(result == -2 && disk.lost && sd_rw(&disk.b, 0x1234, 1, data, 0) == -2 &&
          model_commands == before + 1,
          "UNIT ATTENTION Status IU retires the DOS mapping without another command", format);
    model_sense_format = 0;
}

enum { MODEL_SHARED, MODEL_BOT_FIRST, MODEL_UAS_FIRST };

static const struct ModelSelectStep model_stall_select[] = {{ RDCU_E_STALL, 0 }};
static const struct ModelSelectStep model_io_select[] = {{ RDCU_E_IO, 0 }};
static const struct ModelSelectStep model_unsettled[] = {{ RDCU_E_IO, 1 }, { RDCU_E_IO, 0 }};
static const struct ModelSelectStep model_bad_rollback[] = {{ RDCU_OK, 1 }, { RDCU_E_IO, 0 }};
static const struct ModelSelectStep model_cancel_select[] = {{ RDCU_E_CANCELLED, 0 }};
static const struct ModelSelectStep model_gone_select[] = {{ RDCU_E_GONE, 0 }};
static const struct ModelSelectStep model_kept_select[] = {{ RDCU_E_KEPT, 0 }};

static void ModelMakeSuper(unsigned expected)
{
    static const unsigned char companion[] = {6, 0x30, 0, 0, 0, 0};
    unsigned endpoints = 0, j, off = model_length;
    const unsigned char *iface = NULL;

    for (j = 9; j < off; j += model_config[j]) {
        if (model_config[j + 1] == 4) iface = model_config + j;
        if (model_config[j + 1] == 5) {
            unsigned next = j + model_config[j];
            memmove(model_config + next + sizeof(companion), model_config + next, off - next);
            memcpy(model_config + next, companion, sizeof(companion));
            model_config[j + 4] = 0;
            model_config[j + 5] = 4;
            if (iface[7] == 0x62 && model_config[j + 2] != 1) model_config[next + 3] = 2;
            off += sizeof(companion);
            endpoints++;
            check(ModelSuperEndpoint(model_config + j, model_config + off),
                  "SuperSpeed descriptor carries a 1024-byte bulk packet and companion", j);
        }
    }
    check(endpoints == expected, "SuperSpeed fixture covers every bulk endpoint", endpoints);
    model_config[2] = (UCHAR)off;
    model_length = off;
}

static void ModelSetup(struct RdcuHost *host, unsigned speed, unsigned type,
                       int bot_alt, int bad, int refuse, int layout,
                       const struct ModelSelectStep *script, unsigned steps)
{
    static const unsigned char header[] = { 9, 2, 0, 0, 1, 1, 0, 0x80, 50 };
    unsigned uas_if = layout == MODEL_BOT_FIRST, bot_if = layout == MODEL_UAS_FIRST;
    unsigned uas_alt = layout != MODEL_SHARED || bot_alt == 0;
    unsigned i, j, off;

    memset(model_pipe, 0, sizeof(model_pipe));
    for (i = 0; i < ARRAY_SIZE(model_pipe); i++) model_pipe[i].Head.Ctl = model_dev.Ctl;
    MscUasForget();
    model_streams = model_stream_opens = model_stream_closes = model_stream_fail_at = 0;
    model_stream_fail = model_stream_close_status = RDCU_OK;
    memcpy(model_config, header, sizeof(header));
    off = sizeof(header);
    if (layout == MODEL_BOT_FIRST || (layout == MODEL_SHARED && bot_alt == 0)) {
        memcpy(model_config + off, model_bot, sizeof(model_bot));
        off += sizeof(model_bot);
    }
    if (layout != MODEL_SHARED) {
        static const unsigned char idle[] = {9, 4, 0, 0, 0, 8, 6, 0xFF, 0};
        memcpy(model_config + off, idle, sizeof(idle));
        model_config[off + 2] = (unsigned char)uas_if;
        off += sizeof(idle);
    }
    memcpy(model_config + off, model_iu, sizeof(model_iu));
    model_config[off + 2] = (unsigned char)uas_if;
    model_config[off + 3] = (unsigned char)uas_alt;
    if (bad == 1) model_config[off + 18] = 4;   /* misdirected pipe usage */
    if (bad == 2) model_config[off + 13] = 64;  /* illegal packet size at high speed */
    if (bad == 3) model_config[off + 16] = 0;   /* truncated descriptor walk */
    off += sizeof(model_iu);
    if (layout == MODEL_UAS_FIRST || (layout == MODEL_SHARED && bot_alt > 0)) {
        memcpy(model_config + off, model_bot, sizeof(model_bot));
        model_config[off + 2] = (unsigned char)bot_if;
        model_config[off + 3] = (unsigned char)bot_alt;
        off += sizeof(model_bot);
    }
    model_config[2] = (unsigned char)off;
    model_config[4] = layout == MODEL_SHARED ? 1 : 2;
    model_length = off;
    if (speed == RDCU_SPEED_FULL)
        for (j = 9; j < off; j += model_config[j])
            if (model_config[j + 1] == 5) {
                model_config[j + 4] = 64;
                model_config[j + 5] = 0;
            }
    if (speed == RDCU_SPEED_SUPER) {
        ModelMakeSuper(bot_alt < 0 ? 4 : 6);
    }
    memset(model_alt, 0, sizeof(model_alt));
    model_phase = model_open = model_ready = model_data = model_commands = model_bad = 0;
    model_speed = speed;
    model_fail_open = refuse;
    model_script = script;
    model_script_count = steps;
    model_select_count = 0;
    model_drop_write_status = model_write_completion = model_write_ius = model_partial_cancel = 0;
    memset(model_second_sector, 0x92, sizeof(model_second_sector));
    memset(model_sector[0], 0x31, sizeof(model_sector[0]));
    memset(model_high_sector, 0xA6, sizeof(model_high_sector));
    memset(model_sector[1], 0x72, sizeof(model_sector[1]));
    model_writes[0] = model_writes[1] = model_flushes = 0;
    model_unplug = model_stall = model_timed_poll = 0;
    model_tmf = model_tmf_rejected = model_responses = model_resets = model_reset_ms = 0;
    model_medium = model_rmb = model_swap = model_stall_data = model_two_luns = model_tmf_lun = 0;
    model_only_lun = model_short_inquiry = model_no_medium = model_bot_open_with_uas = 0;
    model_tmf_fault = MODEL_TMF_OK;
    model_keep = model_keep_opcode = model_keep_max_lun = model_orphan = model_exhaust_heap = 0;
    model_late = model_stalled_xfer = NULL;
    model_sense_format = model_opcode = model_bot_read_ep = 0;
    model_reserve = model_stalled_buffer = NULL;
    model_data_cancelled = model_uas_opens = model_uas_closes = 0;
    model_peek_fault = model_stream_hog = 0;
    model_hogged = NULL;
    model_host = host;
    host->cancel = RDCU_CANCEL_NONE;
    model_ticket = 0;
    model_core.Class = RDCU_PCI_CLASS_UHCI | ((RDCU_U32)type << 4);
}

static void ModelRun(struct RdcuHost *host, unsigned speed, unsigned type,
                     int bot_alt, int bad, int refuse, int proto, int layout,
                     const struct ModelSelectStep *script, unsigned steps,
                     unsigned expected_selects)
{
    RDCU_DEV *dev = (RDCU_DEV *)&model_dev;
    SCSI_SLOT_INFO si;
    unsigned uas_if = layout == MODEL_BOT_FIRST, bot_if = layout == MODEL_UAS_FIRST;
    unsigned uas_alt = layout != MODEL_SHARED || bot_alt == 0, probe_selects, resets;
    unsigned i, unit = UsbScsiSlotCount, start_heap, start_dma;
    RDCU_U32 ticket;
    static unsigned char large[65536];
    unsigned char data[512];
    int ok;

    ModelSetup(host, speed, type, bot_alt, bad, refuse, layout, script, steps);
    start_heap = rdcu_os.heap_used;
    start_dma = rdcu_os.dma_used;
    model_dma_peak = start_dma;
    rdcu_os.heap_peak = start_heap;
    (void)RdcuSvcDevPresent(host, dev);
    probe_selects = model_select_count;
    memset(&si, 0, sizeof(si));
    for (i = 0; i < UsbScsiSlotCount; i++) {
        UsbScsiGetSlot(i, &si);
        if (UsbScsiSlotPresent(i)) { unit = i; break; }
    }
    check(proto ? unit < UsbScsiSlotCount && si.Protocol == proto :
                  unit == UsbScsiSlotCount && model_open == 0,
          "UAS/BOT choice reaches the DOS slot, or leaves no slot", proto);
    if (expected_selects != 0) {
        check(probe_selects == expected_selects &&
              model_selects[0].Ifn == uas_if && model_selects[0].Alt == uas_alt &&
              model_selects[0].Status == (steps ? script[0].Status : RDCU_OK),
              layout == MODEL_SHARED ? "UAS selection follows the settling limit" :
              "device-wide UAS rank selects only the storage candidate", probe_selects);
        if (expected_selects == 2) {
            check(model_selects[1].Ifn == uas_if &&
                  model_selects[1].Alt == (unsigned)(refuse || bot_alt < 0 ? 0 : bot_alt) &&
                  model_selects[1].Status == (steps > 1 ? script[1].Status : RDCU_OK),
                  "the second select is the intended settlement", model_selects[1].Status);
        }
    }
    if (proto == 0x62) {
        unsigned char expected[512], write_data[512], seeded[512];
        unsigned i;

        for (i = 0; i < sizeof(expected); i++) {
            expected[i] = (UCHAR)(i * 13U + (i >> 8));
            seeded[i] = (UCHAR)(i * 7U + 0x33);
        }
        memcpy(write_data, expected, sizeof(write_data));
        memcpy(model_seed, seeded, sizeof(model_seed));
        ok = unit < UsbScsiSlotCount && ModelIoAt(unit, 0x2A, write_data, sizeof(write_data), MODEL_HIGH_LBA);
        memset(data, 0, sizeof(data));
        ok = ok && ModelIoAt(unit, 0x28, data, sizeof(data), MODEL_HIGH_LBA) &&
             memcmp(data, expected, sizeof(data)) == 0;
        check(ok, "DOS storage slot writes and reads a sector through UAS", unit);
        check(ModelIoAt(unit, 0x28, data, sizeof(data), MODEL_SEED_LBA) &&
              memcmp(data, seeded, sizeof(data)) == 0,
              "UAS reads the separately seeded high LBA", unit);
        check(unit < UsbScsiSlotCount && ModelSync(unit),
              "DOS slot flush reaches UAS SYNCHRONIZE CACHE", model_flushes);
        if (unit < UsbScsiSlotCount && si.Protocol == 0x62) {
            unsigned resident = rdcu_os.heap_used;
            unsigned peak = rdcu_os.heap_peak;

            rdcu_os.heap_peak = resident;
            model_parkable = 1;
            model_parks = 0;
            ok = ModelIo(unit, 0x28, large, sizeof(large));
            model_parkable = 0;
            check(ok && model_parks != 0 && rdcu_os.breaches == 0,
                  "DOS slot reads a full 64 KB streamless command", unit);
            check(resident - start_heap >= sizeof(large) &&
                  rdcu_os.heap_peak - resident < sizeof(large),
                  "full UAS command reuses its resident buffer", rdcu_os.heap_peak - resident);
            if (rdcu_os.heap_peak < peak) rdcu_os.heap_peak = peak;
        } else {
            check(0, "DOS slot reads a full 64 KB streamless command", unit);
        }
        printf("streamless class footprint: %lu heap bytes, %lu DMA pages; peak %lu bytes, %u pages\n",
               rdcu_os.heap_used - start_heap, rdcu_os.dma_used - start_dma,
               rdcu_os.heap_peak - start_heap, model_dma_peak - start_dma);
        check(model_commands >= 4 && model_ready >= 3 && model_data == model_ready && !model_bad,
              "streamless command, Ready IU, data and status through the slot", model_ready);
    }
    if (proto == 0x50)
        check(model_alt[bot_if] == (unsigned)bot_alt, "BOT alternate explicitly selected", model_alt[bot_if]);
    if (proto == 0x62 || (proto == 0x50 && bot_alt != 0)) {
        unsigned ifn = proto == 0x62 ? uas_if : bot_if;
        ok = unit < UsbScsiSlotCount && si.Protocol == proto && MscResetDevice(dev) == RDCUCL_OK;
        check(ok && model_alt[ifn] == (unsigned)(proto == 0x62 ? uas_alt : bot_alt) &&
              model_selects[probe_selects].Ifn == ifn && model_select_count == probe_selects + 1 &&
              UsbScsiSlotPresent(unit),
              "port reset restores the selected transport and preserves the slot", model_alt[ifn]);
    }
    if (proto == 0x62 && type == HCC_EHCI) {
        if (unit < UsbScsiSlotCount && si.Protocol == 0x62) {
            resets = model_resets;
            model_stall = model_timed_poll = 1;
            model_stall_ms = now_ms;
            model_parkable = 1;
            ok = ModelIo(unit, 0x28, data, sizeof(data));
            model_parkable = model_timed_poll = 0;
            check(!ok && model_tmf == 1 && model_tmf_functions[0] == UAS_TMF_ABORT_TASK &&
                  !model_tmf_rejected && model_responses == 1 && model_resets == resets && !model_stall &&
                  ModelIo(unit, 0x28, data, sizeof(data)),
                  "a timed-out command runs engine Work, aborts, and leaves the next read usable", model_tmf);
        } else {
            check(0, "a timed-out command runs engine Work, aborts, and leaves the next read usable", 0);
        }
    }
    if (proto == 0x62 && si.Protocol == 0x62 && layout == MODEL_SHARED) {
        ModelSense(unit, 0x70);
        ModelSense(unit, 0x72);
    }
    if (proto == 0x62 && unit < UsbScsiSlotCount && si.Protocol == 0x62 && type == HCC_XHCI) {
        model_writes[model_medium] = 0;
        model_unplug = 1;
        ok = ModelIo(unit, 0x2A, data, sizeof(data));
        check(!ok && model_writes[model_medium] == 1 && model_ticket != 0 &&
              !RdcuSvcDevAbsentDone(host, model_ticket),
              "unplug during a write leaves teardown owed without replay", model_writes[model_medium]);
        rdcu_hcc_bind->service();
        ticket = model_ticket;
    } else {
        if (proto == 0x62 && type == HCC_XHCI) {
            check(0, "unplug during a write leaves teardown owed without replay", unit);
        }
        ticket = RdcuSvcDevAbsent(host, dev);
    }
    if (!RdcuSvcDevAbsentDone(host, ticket) || rdcu_os.heap_used != start_heap || rdcu_os.dma_used != start_dma)
        printf("teardown diagnostics protocol %x ticket %lu done %d heap %ld DMA %ld\n", proto, ticket,
               RdcuSvcDevAbsentDone(host, ticket), rdcu_os.heap_used - start_heap, rdcu_os.dma_used - start_dma);
    check(RdcuSvcDevAbsentDone(host, ticket) &&
          (unit == UsbScsiSlotCount || !UsbScsiSlotPresent(unit)) &&
          model_open == 0 && rdcu_os.heap_used == start_heap && rdcu_os.dma_used == start_dma,
          "unplug removes the slot and gives back the class pool", model_open);
}

static void ModelCase(struct RdcuHost *host, unsigned speed, unsigned type,
                      int bot_alt, int bad, int refuse, int proto)
{
    ModelRun(host, speed, type, bot_alt, bad, refuse, proto, MODEL_SHARED, NULL, 0, 0);
}

static void ModelSelections(struct RdcuHost *host)
{
    unsigned type, speed;
    int alt, layout;

    for (alt = 0; alt <= 2; alt += 2) {
        ModelRun(host, RDCU_SPEED_HIGH, HCC_EHCI, alt, 0, 0, 0x50,
                 MODEL_SHARED, model_stall_select, 1, 2);
        ModelRun(host, RDCU_SPEED_HIGH, HCC_XHCI, alt, 0, 0, 0x50,
                 MODEL_SHARED, model_io_select, 1, 2);
    }
    ModelRun(host, RDCU_SPEED_HIGH, HCC_XHCI, 0, 0, 0, 0,
             MODEL_SHARED, model_unsettled, 2, 2);
    ModelRun(host, RDCU_SPEED_HIGH, HCC_XHCI, 2, 0, 0x83, 0,
             MODEL_SHARED, model_bad_rollback, 2, 2);
    ModelRun(host, RDCU_SPEED_HIGH, HCC_EHCI, 0, 0, 0, 0,
             MODEL_SHARED, model_cancel_select, 1, 1);
    ModelRun(host, RDCU_SPEED_HIGH, HCC_EHCI, 0, 0, 0, 0,
             MODEL_SHARED, model_gone_select, 1, 1);
    ModelRun(host, RDCU_SPEED_HIGH, HCC_EHCI, 0, 0, 0, 0,
             MODEL_SHARED, model_kept_select, 1, 1);
    ModelRun(host, RDCU_SPEED_HIGH, HCC_EHCI, -1, 0, 0, 0,
             MODEL_SHARED, model_stall_select, 1, 2);

    for (layout = MODEL_BOT_FIRST; layout <= MODEL_UAS_FIRST; layout++) {
        for (type = HCC_EHCI; type <= HCC_XHCI; type++)
            ModelRun(host, RDCU_SPEED_HIGH, type, 0, 0, 0, 0x62, layout, NULL, 0, 1);
        for (type = HCC_UHCI; type <= HCC_XHCI; type++) {
            if (type == HCC_EHCI) continue;
            speed = RDCU_SPEED_FULL;
            ModelRun(host, speed, type, 0, 0, 0, 0x50, layout, NULL, 0, 0);
        }
        ModelRun(host, RDCU_SPEED_SUPER, HCC_XHCI, 0, 0, 0, 0x50, layout, NULL, 0, 0);
        ModelRun(host, RDCU_SPEED_HIGH, HCC_XHCI, 0, 0, 0x83, 0x50, layout, NULL, 0, 2);
        ModelRun(host, RDCU_SPEED_HIGH, HCC_XHCI, 0, 0, 0x83, 0,
                 layout, model_bad_rollback, 2, 2);
    }
}

static unsigned ModelPresent(struct RdcuHost *host)
{
    unsigned unit;

    (void)RdcuSvcDevPresent(host, (RDCU_DEV *)&model_dev);
    for (unit = 0; unit < UsbScsiSlotCount; unit++)
        if (UsbScsiSlotPresent(unit)) break;
    return unit;
}

static int ModelAbsent(struct RdcuHost *host)
{
    RDCU_U32 ticket = RdcuSvcDevAbsent(host, (RDCU_DEV *)&model_dev);

    rdcu_hcc_bind->service();
    return RdcuSvcDevAbsentDone(host, ticket);
}

static void ModelShortInquiry(struct RdcuHost *host, int layout)
{
    SCSI_SLOT_INFO si;
    unsigned char sector[512];
    unsigned unit, i, slots = 0;
    unsigned heap = rdcu_os.heap_used, dma = rdcu_os.dma_used;

    ModelSetup(host, RDCU_SPEED_HIGH, HCC_EHCI, 0, 0, 0, layout, NULL, 0);
    model_short_inquiry = 1;
    unit = ModelPresent(host);
    for (i = 0; i < UsbScsiSlotCount; i++)
        if (UsbScsiSlotPresent(i)) slots++;
    if (unit < UsbScsiSlotCount) UsbScsiGetSlot(unit, &si);
    check(slots == 1 && si.Protocol == 0x50,
          "short bridged INQUIRY falls back to BOT", layout);
    check(model_commands == 3 && model_uas_opens == 4 && model_uas_closes == 4 &&
          model_open == 2 && !model_bot_open_with_uas &&
          (layout == MODEL_SHARED ?
           model_select_count == 2 && model_selects[1].Ifn == 0 &&
           model_selects[1].Alt == 0 && model_selects[1].Status == RDCU_OK &&
           model_selects[1].Open == 0 : model_select_count == 1),
          "short bridged INQUIRY closes UAS before BOT selection and open", layout);
    check(unit < UsbScsiSlotCount && ModelIo(unit, 0x28, sector, sizeof(sector)) &&
          memcmp(sector, model_sector[0], sizeof(sector)) == 0,
          "BOT after short bridged INQUIRY returns sector data", layout);
    check(ModelAbsent(host) && !UsbScsiSlotPresent(unit) && model_open == 0 &&
          rdcu_os.heap_used == heap && rdcu_os.dma_used == dma,
          "short bridged INQUIRY fallback releases its slot, heap and DMA", layout);
}

static void ModelDefaultBot(struct RdcuHost *host)
{
    const unsigned ifn = 32;
    unsigned i, unit, heap = rdcu_os.heap_used, dma = rdcu_os.dma_used;
    unsigned char sector[512];
    SCSI_SLOT_INFO si;

    ModelSetup(host, RDCU_SPEED_HIGH, HCC_EHCI, 0, 0, 0, MODEL_SHARED, NULL, 0);
    for (i = 9; i < model_length; i += model_config[i])
        if (model_config[i + 1] == 4) model_config[i + 2] = (unsigned char)ifn;
    unit = ModelPresent(host);
    if (unit < UsbScsiSlotCount) UsbScsiGetSlot(unit, &si);
    check(unit < UsbScsiSlotCount && si.Protocol == 0x50 && model_alt[ifn] == 0 &&
          ModelIo(unit, 0x28, sector, sizeof(sector)) &&
          memcmp(sector, model_sector[0], sizeof(sector)) == 0,
          "EHCI clean refusal of UAS leaves default BOT usable", unit);
    check(model_select_count == 1 && model_selects[0].Ifn == ifn &&
          model_selects[0].Alt == 1 && model_selects[0].Status == RDCU_E_NOT_SUPPLIED,
          "known default BOT needs no second select", model_select_count);
    check(ModelAbsent(host) && model_open == 0 &&
          rdcu_os.heap_used == heap && rdcu_os.dma_used == dma,
          "default BOT after clean refusal returns heap and DMA", model_open);
}

static void ModelEmptyRemovable(struct RdcuHost *host, int uas)
{
    SCSI_SLOT_INFO si;
    unsigned unit, heap = rdcu_os.heap_used, dma = rdcu_os.dma_used;

    ModelSetup(host, uas ? RDCU_SPEED_HIGH : RDCU_SPEED_FULL, HCC_EHCI, 0, 0, 0, MODEL_SHARED, NULL, 0);
    model_rmb = model_no_medium = 1;
    unit = ModelPresent(host);
    if (unit < UsbScsiSlotCount) UsbScsiGetSlot(unit, &si);
    check(unit < UsbScsiSlotCount && si.Protocol == (uas ? 0x62 : 0x50) && !si.MediaReady &&
          (si.Inquiry[1] & 0x80) && model_select_count == (uas ? 1 : 0) && model_open == (uas ? 4 : 2),
          uas ? "empty removable unit still binds UAS" : "empty removable unit still binds native BOT", unit);
    check(ModelAbsent(host) && !UsbScsiSlotPresent(unit) && model_open == 0 &&
          rdcu_os.heap_used == heap && rdcu_os.dma_used == dma,
          "empty removable unit releases its slot, heap and DMA", unit);
}

static void ModelAttachRecovery(struct RdcuHost *host, unsigned type)
{
    SCSI_SLOT_INFO si;
    unsigned char sector[512];
    unsigned unit, i, heap = rdcu_os.heap_used, dma = rdcu_os.dma_used;

    ModelSetup(host, RDCU_SPEED_HIGH, type, 0, 0, 0, MODEL_SHARED, NULL, 0);
    model_attach_stall = 1;
    unit = ModelPresent(host);
    model_attach_stall = model_parkable = model_timed_poll = 0;
    check(model_tmf != 0 && model_responses == 0 && model_resets == 0 &&
          now_ms - model_stall_ms < 60000,
          "unit discovery stops before an unpublished port reset", type);
    if (unit < UsbScsiSlotCount) UsbScsiGetSlot(unit, &si);
    check(unit < UsbScsiSlotCount && si.Protocol == 0x50 && model_alt[0] == 0 &&
          model_select_count == 2 && model_selects[1].Alt == 0 &&
          model_selects[1].Status == RDCU_OK && model_selects[1].Open == 0 && model_open == 2 &&
          model_uas_opens == 4 && model_uas_closes == 4,
          "unit discovery settles and binds BOT after UAS pipes close", type);
    check(unit < UsbScsiSlotCount && ModelIo(unit, 0x28, sector, sizeof(sector)),
          "BOT fallback services a sector read", type);
    for (i = 0; i < UsbScsiSlotCount; i++)
        check(i == unit || !UsbScsiSlotPresent(i), "failed UAS probe leaves no other slot", i);
    check(ModelAbsent(host) && model_open == 0 &&
          rdcu_os.heap_used == heap && rdcu_os.dma_used == dma,
          "unit discovery fallback returns heap and DMA at detach", type);
}

static void ModelIdentity(struct RdcuHost *host)
{
    static unsigned char control[WIN_CBTOTAL];
    static unsigned char block[BOUNCE_SIZE + 8192], sector[8192];
    unsigned i, unit;
    static const unsigned products[] = {1, 2, 1, 1, 1, 1};
    static const unsigned serials[] = {'X', 'X', 'Y', 'X', 'X', 'X'};
    static const unsigned only_luns[] = {0, 0, 0, 0, 5, 0xF5};
    SCSI_SLOT_INFO si;
    ULONG boot_key = 0, letter_key = 0;

    /* Put the two LUNs of the first disk in the second and third letters.
       With the first letter free again, only a sticky match takes the third. */
    cb = (struct wincb *)control;
    cb->slotreq = 3;
    bounce = block;
    secbuf = sector;
    blk_scan_fixed();
    cb->units[0].state = US_TAKEN;
    stor_on = 1;
    rdcu_mode = RDCU_MODE_BOOT;
    for (i = 0; i < ARRAY_SIZE(products); i++) {
        ModelSetup(host, RDCU_SPEED_HIGH, HCC_EHCI, 0, 0, 0, MODEL_SHARED, NULL, 0);
        model_product = products[i];
        model_serial = serials[i];
        model_two_luns = only_luns[i] == 0;
        model_only_lun = only_luns[i];
        unit = ModelPresent(host);
        if (unit < UsbScsiSlotCount) UsbScsiGetSlot(unit, &si);
        check(unit < UsbScsiSlotCount && si.Protocol == 0x62 && si.Lun == only_luns[i],
              "identity fixture publishes the physical UAS LUN", i);
        rdcu_stor_watch();
        if (i == 0) {
            check(boot_pick(0) && rdcu_slot_bios(unit),
                  "first UAS disk owns drive 80h", unit);
            boot_key = bd[0].key;
            check(boot_key == 0x095ACEF5UL, "bridged identity includes revision and USB serial", boot_key);
            letter_key = cb->units[2].key;
            check((cb->units[2].state & US_PRESENT) && letter_key == (boot_key ^ 0x50000000UL),
                  "second UAS LUN identity retains its LUN bits", letter_key);
        } else if (i < 3) {
            check(bd[0].state == BS_AWAY && !rdcu_slot_bios(unit),
                  "different UAS disk cannot reclaim drive 80h", bd[0].state);
            check(!(cb->units[2].state & US_PRESENT) && cb->units[2].key == letter_key &&
                  (cb->units[0].state & US_PRESENT) && (cb->units[1].state & US_PRESENT),
                  "different UAS disk does not match the reserved letter", cb->units[2].state);
        } else if (model_two_luns) {
            check(rdcu_slot_bios(unit) && bd[0].key == boot_key,
                  "original UAS disk reclaims drive 80h", unit);
            check((cb->units[2].state & US_PRESENT) && cb->units[2].key == letter_key,
                  "original UAS LUN reclaims its reserved letter", cb->units[2].state);
        } else {
            check(bd[0].state == BS_AWAY && bd[0].key == boot_key && !rdcu_slot_bios(unit),
                  "surviving UAS LUN cannot reclaim LUN 0's drive 80h", bd[0].state);
            check(unit < UsbScsiSlotCount && ModelIo(unit, 0x28, sector, 512) &&
                  model_lun == only_luns[i], "sparse UAS read reaches the physical LUN", model_lun);
            if (only_luns[i] == 5) {
                check(unit < UsbScsiSlotCount && si.Identity == letter_key,
                      "surviving UAS LUN keeps its slot identity", unit);
                check((cb->units[2].state & US_PRESENT) && cb->units[2].key == letter_key &&
                      cb->units[2].key2 == 5 && !(cb->units[0].state & US_PRESENT),
                      "surviving UAS LUN keeps its reserved letter", cb->units[2].state);
            } else {
                check(unit < UsbScsiSlotCount && si.Identity != letter_key &&
                      !(cb->units[2].state & US_PRESENT) && cb->units[2].key == letter_key,
                      "upper UAS LUN bits distinguish it from LUN 5", unit);
            }
        }
        check(ModelAbsent(host), "identity fixture detaches", i);
        rdcu_stor_watch();
        cb->units[0].state &= ~US_TAKEN;
    }
    model_product = model_serial = 0;
    rdcu_mode = RDCU_MODE_DOS;
    stor_on = 0;
}

/* One loss, one refusal (design record 0002, section 4.55). A device of two units, the
   second one's disk written and not flushed; it leaves, or its card does; back again, its
   first removal is refused and its second made, and no other device's is refused. */
enum { LS_CORE, LS_MARK, LS_TOLD, LS_SAME_PASS, LS_OTHER_PASS, LS_CARD_BACK, LS_CARD_AWAY, LS_OWN, LS_OWN_OTHER,
       LS_HANDED, LS_REPLACED, LS_UNSEEN, LS_BROKEN, LS_CLEAN, LS_N };

static unsigned LossPlug(struct RdcuHost *host, unsigned serial)
{
    ModelSetup(host, RDCU_SPEED_HIGH, HCC_EHCI, 0, 0, 0, MODEL_SHARED, NULL, 0);
    model_two_luns = 1;
    model_serial = serial;
    return ModelPresent(host) + 1;
}

static unsigned LossDevice(unsigned unit)
{
    SCSI_SLOT_INFO si;
    UsbScsiGetSlot(unit, &si);
    return si.DevIndex;
}

/* another device in the slots and out again: its own removal is made at once */
static void LossOther(struct RdcuHost *host, unsigned how)
{
    unsigned unit = LossPlug(host, 'A' + how);
    rdcu_stor_watch();
    check(unit < UsbScsiSlotCount && rdcu_stor_eject(LossDevice(unit)) == USB_OK, "one loss: another device is not refused", how);
    (void)ModelAbsent(host);
    rdcu_stor_watch();
}

static void ModelOneLoss(struct RdcuHost *host)
{
    static unsigned char control[WIN_CBTOTAL];
    static unsigned char block[BOUNCE_SIZE + 8192], sector[8192], data[512];
    static const char *const name[LS_N] = {
        "the core's record alone", "DOS's mark as well", "a mark Windows told meanwhile", "back in the same pass",
        "another in the same pass", "its card out of the reader and back", "its card out, the reader away, another there",
        "lost by its own command, back", "lost by its own command, another there", "gone as the marks are handed over",
        "another there as the marks are handed over", "its card out, the slots not looked at since",
        "never pulled, every command of its removal failing", "nothing lost" };
    unsigned unit, how, k, n, dev;
    u32 key, key2, ssize;
    u64 sectors;
    int r[4];

    for (how = 0; how < LS_N; how++) {
        cb = (struct wincb *)control;
        memset(control, 0, sizeof(control));
        cb->slotreq = 3;
        bounce = block;
        secbuf = sector;
        blk_scan_fixed();
        blk_lost_reset(0);
        stor_on = 1;
        unit = LossPlug(host, 'P' + how);
        rdcu_stor_watch();
        memset(data, 0x3C, sizeof(data));
        check(unit == 1 && sd[unit].reg && blk_write_abs(&sd[unit].b, 0x1234, 1, data) == 0,
              "one loss: a write not flushed, on a unit above the first", how);
        if (unit != 1 || !sd[unit].reg) return;
        key = sd[unit].b.key;
        key2 = sd[unit].b.key2;
        sectors = sd[unit].b.sectors;
        ssize = sd[unit].b.ssize;
        if (how == LS_CLEAN) check(UsbScsiSync(unit) == USB_OK, "one loss: flushed", how);
        if (how == LS_MARK || how == LS_TOLD) blk_lost_set(key, key2, sectors, ssize);
        if (how == LS_OWN || how == LS_OWN_OTHER) {
            sd[unit].lost = 1;                      /* its command met the departure; the detach comes later */
            rdcu_stor_watch();
            check(!sd[unit].reg, "one loss: out of the block layer before the detach", how);
        }
        if (how == LS_CARD_BACK || how == LS_CARD_AWAY || how == LS_UNSEEN) {
            model_sense_format = 0x70;
            model_sense_key = 2;
            (void)ModelIo(unit, 0x28, data, 512);
            model_sense_format = 0;
            if (how != LS_UNSEEN) rdcu_stor_watch();
        }
        if (how != LS_CARD_BACK && how != LS_UNSEEN && how != LS_BROKEN) {
            check(ModelAbsent(host), "one loss: pulled", how);
            if (how == LS_REPLACED) (void)LossPlug(host, 'A' + how);
            if (how == LS_HANDED || how == LS_REPLACED) {
                rdcu_stor_losses();
                check(blk_lost_has(key, key2, sectors, ssize), "one loss: marked before the hand-over", how);
                if (how == LS_REPLACED) (void)ModelAbsent(host);
            }
            if (how == LS_OTHER_PASS) {
                (void)LossPlug(host, 'A' + how);
                rdcu_stor_watch();
                check(blk_lost_has(key, key2, sectors, ssize), "one loss: marked though another is there", how);
                (void)ModelAbsent(host);
            }
            if (how != LS_SAME_PASS) rdcu_stor_watch();
            if (how == LS_TOLD) blk_lost_reset(0);  /* what Windows told does not come back */
            if (how == LS_CARD_AWAY || how == LS_OWN_OTHER) LossOther(host, how);
            unit = LossPlug(host, 'P' + how);
        }
        if (how != LS_UNSEEN) {
            rdcu_stor_watch();
            rdcu_stor_watch();
        }
        dev = LossDevice(unit);
        if (how == LS_BROKEN) {
            model_sense_format = 0x70;
            model_sense_key = 4;
        }
        for (k = n = 0; k < 4; k++) {
            r[k] = rdcu_stor_eject(dev);
            n += r[k] != USB_OK;
        }
        model_sense_format = 0;
        printf("one loss, %s: removals %d %d %d %d\n", name[how], r[0], r[1], r[2], r[3]);
        check(how == LS_TOLD || how == LS_CLEAN ? n == 0 : n == 1 && r[0] != USB_OK, "one loss is refused once", how);
        (void)ModelAbsent(host);
        rdcu_stor_watch();
        stor_on = 0;
    }
    model_serial = 0;
    blk_lost_reset(0);
}

/* A disk DOS had over UAS, found again inside Windows (design record 0010, section 9).
   The enhanced mode VxD has no UAS: it binds the storage core alone, as
   storage_attach in src/vxd/rdcuvmsc.c does here. */
static unsigned ModelWindowsPresent(struct RdcuHost *host)
{
    RDCU_DEV *dev = (RDCU_DEV *)&model_dev;
    RDCUCL_HOST *binding;
    unsigned unit;

    RdcuMsSlAttachBegin();
    (void)RdcuClChAttach(&RdcuMsClass, 0, host, dev, model_config + 9, model_config + model_length, &binding);
    RdcuMsSlAttachEnd();
    for (unit = 0; unit < UsbScsiSlotCount; unit++)
        if (UsbScsiSlotPresent(unit)) break;
    return unit;
}

static void ModelWindows(struct RdcuHost *host, int bot_alt)
{
    unsigned heap = rdcu_os.heap_used, dma = rdcu_os.dma_used, unit;
    unsigned char dos[512], win[512];
    SCSI_SLOT_INFO was, now;
    int found;

    ModelSetup(host, RDCU_SPEED_HIGH, HCC_EHCI, bot_alt, 0, 0, MODEL_SHARED, NULL, 0);
    model_product = 1;
    model_serial = 'X';
    unit = ModelPresent(host);
    if (unit < UsbScsiSlotCount) UsbScsiGetSlot(unit, &was);
    check(unit < UsbScsiSlotCount && was.Protocol == 0x62 && ModelIoAt(unit, 0x28, dos, sizeof(dos), 0x1234),
          "DOS serves the disk over UAS before Windows", bot_alt);
    check(ModelAbsent(host), "DOS lets the UAS disk go for Windows", bot_alt);

    /* the start in Windows enumerates it anew, on alternate 0 */
    ModelSetup(host, RDCU_SPEED_HIGH, HCC_EHCI, bot_alt, 0, 0, MODEL_SHARED, NULL, 0);
    model_product = 1;
    model_serial = 'X';
    unit = ModelWindowsPresent(host);
    found = unit < UsbScsiSlotCount;
    if (found) UsbScsiGetSlot(unit, &now);
    if (bot_alt == 0) {
        check(found && now.Protocol == 0x50 && now.Identity == was.Identity && now.Lun == was.Lun &&
              now.LastLba == was.LastLba && now.BlockSize == was.BlockSize && !model_select_count,
              "Windows has the disk over its Bulk-Only interface, by the identity DOS wrote down", unit);
        check(found && ModelIoAt(unit, 0x28, win, sizeof(win), 0x1234) && !memcmp(win, dos, sizeof(win)),
              "and reads the same sector", unit);
    } else {
        check(!found && !model_commands && !model_open && !model_writes[0] && !model_writes[1],
              "Windows sends nothing to a disk with no Bulk-Only default", unit);
    }
    RdcuClChDetach(&RdcuMsClass, (RDCU_DEV *)&model_dev);
    RdcuMsSlDetachEnd();
    check((!found || !UsbScsiSlotPresent(unit)) && model_open == 0 &&
          rdcu_os.heap_used == heap && rdcu_os.dma_used == dma,
          "the disk leaves Windows with its slot, heap and DMA", model_open);
    model_product = model_serial = 0;
}

static int ModelFilled(const unsigned char *data, unsigned length, unsigned byte)
{
    unsigned i;

    for (i = 0; i < length; i++)
        if (data[i] != byte) return 0;
    return 1;
}

enum { MODEL_RECOVER, MODEL_DIRECT, MODEL_FIXED, MODEL_RESTORE_FAIL };

static void ModelRecovery(struct RdcuHost *host, unsigned type, unsigned scenario, unsigned response)
{
    static const struct ModelSelectStep failed_restore[] = {{ RDCU_OK, 1 }, { RDCU_E_IO, 0 }};
    struct sdisk disk;
    RDCU_SCMD_SENSE sense;
    unsigned char data[512];
    unsigned unit, peer, commands, heap, dma;
    u32 gen, peerGen = 0;
    int result;

    ModelSetup(host, RDCU_SPEED_HIGH, type, 0, 0, 0, MODEL_SHARED,
               failed_restore, scenario == MODEL_RESTORE_FAIL ? 2 : 0);
    model_rmb = scenario != MODEL_FIXED;
    model_swap = response != MODEL_SWAP_ON_LUN_RESET;
    model_two_luns = !model_swap;
    heap = rdcu_os.heap_used;
    dma = rdcu_os.dma_used;
    unit = peer = ModelPresent(host);
    if (model_two_luns && peer < UsbScsiSlotCount) {
        peerGen = slot_gen(peer);
        for (unit = peer + 1; unit < UsbScsiSlotCount; unit++)
            if (UsbScsiSlotPresent(unit)) break;
    }
    check(unit < UsbScsiSlotCount, "reset fixture publishes a UAS slot", scenario);
    if (unit == UsbScsiSlotCount) {
        (void)ModelAbsent(host);
        return;
    }
    memset(&disk, 0, sizeof(disk));
    disk.b.priv = &disk;
    disk.b.ssize = sizeof(data);
    disk.b.maxxfer = 1;
    disk.b.sectors = (u64)1 << 40;
    disk.slot = unit;
    disk.gen = gen = slot_gen(unit);
    disk.used = 1;
    memset(data, 0xA5, sizeof(data));
    if (scenario == MODEL_RECOVER) {
        model_stall = model_stall_data = model_timed_poll = 1;
        model_tmf_fault = response;
        model_stall_ms = now_ms;
        model_parkable = 1;
        result = sd_rw(&disk.b, 0x1234, 1, data, 0);
        model_parkable = model_timed_poll = 0;
        if (response == MODEL_WITHHOLD_ALL) {
            /* An unanswered ABORT TASK quarantines the only management tag. */
            check(result == -1 && model_tmf == 1 && model_tmf_rejected == 0 &&
                  model_tmf_functions[0] == UAS_TMF_ABORT_TASK && !model_responses && model_resets == 1,
                  "unanswered ABORT TASK leaves no tag for LUN reset and escalates to port reset", model_tmf);
        } else if (response == MODEL_SWAP_ON_LUN_RESET) {
            check(result == -1 && model_tmf == 2 && model_tmf_rejected == 0 &&
                  model_tmf_functions[0] == UAS_TMF_ABORT_TASK &&
                  model_tmf_functions[1] == UAS_TMF_LOGICAL_UNIT_RESET &&
                  model_responses == 2 && model_resets == 0 && model_tmf_lun == 5,
                  "successful LOGICAL UNIT RESET ends the read without a port reset", type);
        } else {
            check(result == -1 && model_tmf == 2 && model_tmf_rejected == 0 &&
                  model_tmf_functions[0] == UAS_TMF_ABORT_TASK &&
                  model_tmf_functions[1] == UAS_TMF_LOGICAL_UNIT_RESET &&
                  model_responses == (response == MODEL_FAIL_TMF ? 2 : 1) && model_resets == 1,
                  "ABORT TASK and LOGICAL UNIT RESET escalate through the engine to port reset", model_tmf);
        }
        check(model_stalled_buffer != NULL && model_stalled_buffer != data &&
              model_data_cancelled == 1 && ModelFilled(data, sizeof(data), 0xA5),
              "reset drains the old transfer without copying its DMA buffer to DOS", model_data_cancelled);
        check(model_reset_ms < 2000, "reset does not wait for the command on its stack", model_reset_ms);
    } else {
        if (scenario == MODEL_RESTORE_FAIL)
            check(ModelIo(unit, 0x2A, data, sizeof(data)) && RdcuMsSlotUnflushed(unit) && model_writes[0] == 1,
                  "a write the drive has not confirmed, before its recovery fails", model_writes[0]);
        result = MscResetDevice((RDCU_DEV *)&model_dev);
        check(model_resets == 1 && (result == RDCUCL_OK) == (scenario != MODEL_RESTORE_FAIL),
              "direct port reset returns the modeled restore outcome", result);
    }
    commands = model_commands;
    model_rw_log[0] = 0;
    result = sd_rw(&disk.b, 0x1234, 1, data, 1);
    if (scenario == MODEL_FIXED) {
        rdcu_hcc_bind->service();
        check(result == 0 && slot_gen(unit) == gen && model_writes[1] == 1,
              "reset keeps the fixed-disk generation writable", result);
    } else if (scenario == MODEL_RESTORE_FAIL) {
        check(result != 0 && model_commands == commands && !model_writes[1],
              "failed restore sends no WRITE IU", result);
        /* record 0002, section 4.55: given up by the engine and still plugged in is not gone */
        check(UsbScsiSync(unit) == USB_ERR_IO,
              "a drive given up fails the flush of its writes, as one that is there", UsbScsiSlotPresent(unit));
        check(ModelIo(unit, 0x2A, data, sizeof(data)) == 0, "no write reaches it", unit);
        result = UsbScsiRemovalSync(unit);
        check(result == USB_ERR_IO || result == USB_OK, "its removal is answered as one of a disk that is there", result);
        check(UsbScsiRemovalSync(unit) == USB_OK, "and is not refused again", unit);
        check(model_commands == commands, "nothing is sent to it", model_commands);
    } else {
        (void)RdcuScmdSense(sreq.Sense, sreq.SenseLength, &sense);
        check(model_medium == 1 && result == -2 && disk.lost && sense.Key == 6 && sense.Asc == 0x28 &&
              model_commands == commands && model_writes[1] == 0 && slot_gen(unit) == gen,
              response == MODEL_SWAP_ON_LUN_RESET ?
              "LUN reset rejects the old medium generation before any write" :
              "reset rejects the old medium generation before any write", result);
        rdcu_hcc_bind->service();
        check(slot_gen(unit) != gen && UsbScsiSlotPresent(unit),
              "post-reset media service publishes the replacement generation", slot_gen(unit));
        if (model_two_luns) {
            check(UsbScsiSlotPresent(peer) && slot_gen(peer) == peerGen,
                  "LUN reset leaves the other removable LUN's generation intact", peer);
        }
        memset(data, 0, sizeof(data));
        check(ModelIo(unit, 0x28, data, sizeof(data)) && ModelFilled(data, sizeof(data), 0x72),
              "replacement medium reads through restored buffers", unit);
    }
    result = ModelAbsent(host);
    check(result && rdcu_os.heap_used == heap && rdcu_os.dma_used == dma,
          "reset fixture detaches and releases the old and restored buffers", type);
}

static void ModelCheckTmf(void)
{
    unsigned char iu[16];

    model_tag = 1;
    model_lun = 0;
    UasIuBuildTaskMgmt(iu, sizeof(iu), 2, UAS_TMF_ABORT_TASK, 3, 0);
    check(ModelTmfCode(iu) == UAS_RC_TMF_FAILED, "model rejects an ABORT TASK with a wrong tag", iu[7]);
    UasIuBuildTaskMgmt(iu, sizeof(iu), 2, UAS_TMF_ABORT_TASK_SET, 1, 0);
    check(ModelTmfCode(iu) == UAS_RC_TMF_FAILED, "model rejects an unsupported TMF function", iu[4]);
    UasIuBuildTaskMgmt(iu, sizeof(iu), 2, UAS_TMF_LOGICAL_UNIT_RESET, 1, 0);
    check(ModelTmfCode(iu) == UAS_RC_TMF_FAILED, "model rejects a LUN reset with a task tag", iu[7]);
}

enum { MODEL_KEEP_NONE, MODEL_KEEP_INQUIRY, MODEL_KEEP_MAX_LUN, MODEL_EMPTY_FIRST_BOT };

static void ModelNativeProbe(struct RdcuHost *host, unsigned type,
                             const struct ModelSelectStep *step, int keep, int binds)
{
    static const unsigned char idle[] = {9, 4, 0, 0, 0, 8, 6, 0xFF, 0};
    unsigned first = 9 + sizeof(idle);
    unsigned second = first + sizeof(model_bot);
    unsigned unit, heap = rdcu_os.heap_used, dma = rdcu_os.dma_used, kept = host->kept_xfers;
    unsigned char sector[512];

    ModelSetup(host, RDCU_SPEED_FULL, type, 2, 0, 0, MODEL_SHARED, step, step != NULL);
    memcpy(model_config + first, model_config + model_length - sizeof(model_bot), sizeof(model_bot));
    memcpy(model_config + 9, idle, sizeof(idle));
    memcpy(model_config + second, model_config + first, sizeof(model_bot));
    model_config[second + 3] = 0;
    model_config[second + 2] = 1;
    model_config[second + 11] = 0x87;
    model_config[second + 18] = 0x08;
    model_length = second + sizeof(model_bot);
    model_config[2] = (unsigned char)model_length;
    model_config[4] = 2;

    if (type == HCC_XHCI) {
        model_speed = RDCU_SPEED_SUPER;
        ModelMakeSuper(4);
    }
    if (keep == MODEL_KEEP_INQUIRY) {
        model_keep = 0x85;
        model_keep_opcode = 0x12;
    }
    model_keep_max_lun = keep == MODEL_KEEP_MAX_LUN;
    model_empty_first_bot = keep == MODEL_EMPTY_FIRST_BOT;
    unit = ModelPresent(host);
    model_empty_first_bot = 0;
    if (keep == MODEL_EMPTY_FIRST_BOT) {
        check(unit < UsbScsiSlotCount && model_select_count == 1 && model_open == 2 &&
              ModelIo(unit, 0x28, sector, sizeof(sector)) && model_bot_read_ep == 0x87 &&
              memcmp(sector, model_sector[0], sizeof(sector)) == 0,
              "empty BOT probe advances to the working interface", unit);
        check(ModelAbsent(host) && model_open == 0 && !UsbScsiSlotPresent(unit) &&
              rdcu_os.heap_used == heap && rdcu_os.dma_used == dma,
              "second BOT interface releases its slot, heap and DMA at detach", model_open);
        return;
    }
    check((unit < UsbScsiSlotCount) == binds && model_select_count == 1 &&
          model_selects[0].Ifn == 0 && model_selects[0].Alt == 2 &&
          (!keep || model_late != NULL),
          keep == MODEL_KEEP_MAX_LUN ? "kept GET MAX LUN stops the interface walk" :
          keep == MODEL_KEEP_INQUIRY ? "kept native INQUIRY stops the interface walk" :
          binds ? "clean native select refusal permits another interface" :
                  "unsettled native select stops the interface walk", unit);
    check(ModelAbsent(host), "native probe fixture detaches", keep);
    if (keep == MODEL_KEEP_MAX_LUN) {
        check(host->kept_xfers == kept + 1 && rdcu_os.dma_used == dma + 1,
              "kept GET MAX LUN retains the control DMA after absence", rdcu_os.dma_used - dma);
    }
}

static void ModelKeptProbe(struct RdcuHost *host)
{
    unsigned unit;

    /* a GET MAX LUN the controller still owns: nothing more is asked */
    ModelSetup(host, RDCU_SPEED_SUPER, HCC_XHCI, 2, 0, 0, MODEL_SHARED, NULL, 0);
    model_streams = 4;
    model_keep_max_lun = 1;
    unit = ModelPresent(host);
    check(unit == UsbScsiSlotCount && model_opcode == 0 && model_stream_opens == 0,
          "a kept GET MAX LUN ends the drive's binding with no command sent", model_opcode);
    check(ModelAbsent(host), "kept probe fixture detaches", 4);
}

static unsigned ModelKept(struct RdcuHost *host, unsigned type, int attach, int orphan, unsigned endpoint)
{
    unsigned char data[512], *pattern;
    unsigned unit, heap, dma, growth, pages = endpoint == 0x82 ? 1 : 16;
    unsigned kept = host->kept_xfers;
    int result = 0, absent;

    ModelSetup(host, RDCU_SPEED_HIGH, type, 0, 0, 0, MODEL_SHARED, NULL, 0);
    model_keep_opcode = attach ? 0x12 : 0x28;
    if (orphan) model_orphan = 0x83;
    if (attach) model_keep = endpoint;
    heap = rdcu_os.heap_used;
    dma = rdcu_os.dma_used;
    unit = ModelPresent(host);
    if (!attach && unit < UsbScsiSlotCount) {
        if (!orphan) model_keep = endpoint;
        model_stall_ms = now_ms;
        model_timed_poll = 1;
        memset(data, 0xA5, sizeof(data));
        result = ModelIo(unit, 0x28, data, sizeof(data));
        model_timed_poll = 0;
        check(!result && ModelFilled(data, sizeof(data), 0xA5),
              "kept or orphaned read returns once without changing the DOS buffer", result);
    }
    rdcu_hcc_bind->service();
    if (endpoint == 0x82) {
        check(unit < UsbScsiSlotCount && UsbScsiSlotUnit(unit) == NULL &&
              rdcu_os.heap_used - heap <= 1024 && rdcu_os.dma_used == dma + pages,
              "kept shared status retires the binding before unplug", rdcu_os.heap_used - heap);
    }
    absent = endpoint != 0x82 ? ModelAbsent(host) : 0;
    check(model_late != NULL && host->kept_xfers == kept + !orphan &&
          (attach ? unit == UsbScsiSlotCount && model_uas_opens == 4 && model_select_count == 1 :
                    unit < UsbScsiSlotCount && !UsbScsiSlotPresent(unit)) &&
          (endpoint == 0x82 || absent),
          "kept transfer retires the slot without BOT fallback", unit);
    growth = rdcu_os.heap_used - heap;
    check(growth <= 1024 && rdcu_os.dma_used == dma + pages,
          "kept transfer retires engine heap but keeps its DMA", growth);
    pattern = rdcu_heap_alloc(64 * 1024UL);
    heap = rdcu_os.heap_used;
    if (pattern != NULL && model_late != NULL) {
        memset(pattern, 0xB6, 64 * 1024UL);
        model_late->Status = RDCU_OK;
        model_late->Actual = model_late->Length;
        model_late->Complete(model_late);
    }
    check(pattern != NULL && model_late != NULL && rdcu_os.heap_used == heap &&
          ModelFilled(pattern, 64 * 1024UL, 0xB6) && rdcu_os.dma_used == dma + pages,
          "late core callback cannot reach retired class storage", growth);
    rdcu_heap_free(pattern);
    if (endpoint == 0x82) {
        check(ModelAbsent(host), "absence follows the late shared status callback", type);
    }
    return growth;
}

static const char *model_probe_line, *model_uas_desc, *model_bot_desc;
static unsigned model_probe_seen, model_uas_desc_seen, model_bot_desc_seen;

static void ModelStorageLog(const char *line)
{
    if (strcmp(line, model_probe_line) == 0) model_probe_seen++;
    if (strcmp(line, model_uas_desc) == 0) model_uas_desc_seen++;
    if (strcmp(line, model_bot_desc) == 0) model_bot_desc_seen++;
}

static void ModelProbe(struct RdcuHost *host, unsigned speed, unsigned type, int botAlt,
                       const char *probe, const char *uas, const char *bot)
{
    ModelSetup(host, speed, type, botAlt, 0, 0, MODEL_SHARED, NULL, 0);
    model_probe_line = probe;
    model_uas_desc = uas;
    model_bot_desc = bot;
    model_probe_seen = model_uas_desc_seen = model_bot_desc_seen = 0;
    model_log_line = ModelStorageLog;
    (void)ModelPresent(host);
    model_log_line = NULL;
    check(model_probe_seen == 1 && model_uas_desc_seen == 1 && model_bot_desc_seen == (botAlt >= 0),
          "storage probe reports its port, speed, descriptors and completed outcome", speed);
    check(ModelAbsent(host), "storage probe fixture detaches", type);
}

static void ModelUnwind(struct RdcuHost *host, int fragment)
{
    static void *pages[CT_UAS_POOL_MAX / 4096];
    unsigned i, unit, heap, dma;
    u32 phys;
    int absent;

    ModelSetup(host, RDCU_SPEED_HIGH, HCC_XHCI, 0, 0, 0, MODEL_SHARED, NULL, 0);
    if (fragment) {
        for (i = 0; i < rdcu_os.dma_pages; i++) pages[i] = rdcu_dma_take(4096, 4096, &phys);
        /* Keep every sixteenth page. A data pipe needs a run of 16. */
        for (i = 0; i < rdcu_os.dma_pages; i++)
            if (i % 16 != 15) rdcu_dma_give(pages[i], 4096);
    } else {
        model_exhaust_heap = 1;
    }
    heap = rdcu_os.heap_used;
    dma = rdcu_os.dma_used;
    check(rdcu_uas_pool_room(0), "unwind fixture passes UAS admission", fragment);
    unit = ModelPresent(host);
    check(model_select_count >= 2 && model_selects[0].Alt == 1 &&
          model_uas_opens == (fragment ? 2 : 1) && model_uas_closes == model_uas_opens &&
          model_reserve == NULL && unit < UsbScsiSlotCount && model_alt[0] == 0,
          "allocation failure unwinds a partial UAS open after admission", model_uas_opens);
    absent = ModelAbsent(host);
    check(absent && model_open == 0 && rdcu_os.heap_used == heap && rdcu_os.dma_used == dma,
          "allocation unwind returns heap and DMA to the fixture baseline", fragment);
    if (fragment)
        for (i = 15; i < rdcu_os.dma_pages; i += 16) rdcu_dma_give(pages[i], 4096);
}

static unsigned model_bot_binding_seen;

static void ModelBotBindingLog(const char *line)
{
    if (strcmp(line, "dos: storage: interface 00h, BOT (protocol 50h)\n") == 0) {
        model_bot_binding_seen++;
    }
}

static void ModelNativeBotConfig(struct RdcuHost *host)
{
    static const struct {
        unsigned Tail;
        unsigned Missing;
    } cases[] = {
        { 0, 0 }, /* well formed */
        { 0, 1 }, /* total length exceeds the bytes returned */
        { 1, 0 }, /* stray byte after the last endpoint */
        { 2, 0 }, /* zero-length descriptor after the last endpoint */
    };
    SCSI_SLOT_INFO si;
    unsigned i, unit;

    for (i = 0; i < ARRAY_SIZE(cases); i++) {
        ModelSetup(host, RDCU_SPEED_HIGH, HCC_EHCI, 0, 0, 0, MODEL_SHARED, NULL, 0);
        model_length = 9 + sizeof(model_bot);
        memset(model_config + model_length, 0, cases[i].Tail);
        model_length += cases[i].Tail;
        model_config[2] = (unsigned char)(model_length + cases[i].Missing);
        model_bot_binding_seen = 0;
        model_log_line = ModelBotBindingLog;
        unit = ModelPresent(host);
        model_log_line = NULL;
        if (unit < UsbScsiSlotCount) UsbScsiGetSlot(unit, &si);
        check(unit < UsbScsiSlotCount && si.Protocol == 0x50 &&
              model_select_count == 0, "native BOT config binds at alternate zero", i);
        check(model_bot_binding_seen == 1, "native BOT config logs protocol 50h", i);
        check(ModelAbsent(host), "native BOT config detaches", i);
    }
}

static void ModelTightNativeBot(struct RdcuHost *host)
{
    unsigned unit, dma = rdcu_os.dma_used;
    unsigned char data[512];
    void *reserve;

    ModelSetup(host, RDCU_SPEED_HIGH, HCC_EHCI, 0, 0, 0, MODEL_SHARED, NULL, 0);
    model_length = 9 + sizeof(model_bot);
    model_config[2] = (UCHAR)model_length;
    reserve = rdcu_heap_alloc(rdcu_os.heap_size - rdcu_os.heap_used - 20UL * 1024);
    check(reserve != NULL && rdcu_os.dma_used == dma,
          "tight native heap fixture leaves DMA available", dma);
    unit = ModelPresent(host);
    check(unit < UsbScsiSlotCount && model_select_count == 0 &&
          ModelIoAt(unit, 0x28, data, sizeof(data), 0x1234) && data[0] == 0x31,
          "native BOT attaches with a 20 KiB heap run", unit);
    check(ModelAbsent(host) && rdcu_os.dma_used == dma, "tight native BOT detaches", unit);
    rdcu_heap_free(reserve);
}

static void ModelPaddedBot(struct RdcuHost *host)
{
    unsigned at, unit;
    unsigned char data[512];
    SCSI_SLOT_INFO si;

    ModelSetup(host, RDCU_SPEED_HIGH, HCC_XHCI, 2, 0, 0x83, MODEL_SHARED, NULL, 0);
    for (at = model_length; at < 62000; at += 2) {
        model_config[at] = 2;
        model_config[at + 1] = 0xFF;
    }
    model_length = at;
    model_config[2] = (UCHAR)at;
    model_config[3] = (UCHAR)(at >> 8);
    model_turn = model_longest_turn = model_full_config_allocs = 0;
    model_measure_probe = model_parkable = 1;
    unit = ModelPresent(host);
    model_measure_probe = model_parkable = 0;
    check(model_full_config_allocs == 0, "nonzero BOT fallback uses a compact shadow", model_full_config_allocs);
    UsbScsiGetSlot(unit, &si);
    check(unit < UsbScsiSlotCount && si.Protocol == 0x50 && model_alt[0] == 2 &&
          ModelIoAt(unit, 0x28, data, sizeof(data), 0x1234) && data[0] == 0x31,
          "padded BOT alternate opens the original pipes and reads", unit);
    check(ModelAbsent(host), "padded BOT alternate detaches", unit);
}

static void ModelRejectSuperEndpoint(struct RdcuHost *host)
{
    RDCU_PIPE *pipe = NULL;
    unsigned char *ep;

    ModelSetup(host, RDCU_SPEED_SUPER, HCC_XHCI, 0, 0, 0, MODEL_SHARED, NULL, 0);
    ep = model_config + 18;
    ep[5] = 2;
    check(ModelOpen((RDCU_DEV *)&model_dev, ep, &pipe) == RDCU_E_PARAM,
          "SuperSpeed fixture rejects a 512-byte bulk endpoint", model_open);
    ep[5] = 4;
    ep[8] = 0xFF;
    check(ModelOpen((RDCU_DEV *)&model_dev, ep, &pipe) == RDCU_E_PARAM,
          "SuperSpeed fixture rejects a missing companion", model_open);
}

static void ModelDepartOnPark(void)
{
    model_park_hook = NULL;
    model_ticket = RdcuSvcDevAbsent(model_host, (RDCU_DEV *)&model_dev);
}

static void ModelLongProbe(struct RdcuHost *host)
{
    unsigned i, at, unit;
    SCSI_SLOT_INFO si;

    ModelSetup(host, RDCU_SPEED_HIGH, HCC_XHCI, 0, 0, 0, MODEL_SHARED, NULL, 0);
    model_config[9 + sizeof(model_bot) + 18] = 4; /* Wrong direction for pipe usage. */
    at = model_length;
    for (i = 2; i < 34; i++) {
        memcpy(model_config + at, model_bot, sizeof(model_bot));
        model_config[at + 2] = (UCHAR)i;
        at += sizeof(model_bot);
    }
    while (at < 60000) {
        model_config[at] = 2;
        model_config[at + 1] = 0xFF;
        at += 2;
    }
    memcpy(model_config + at, model_iu, sizeof(model_iu));
    model_config[at + 2] = 1;
    model_config[at + 3] = 0;
    at += sizeof(model_iu);
    model_config[2] = (UCHAR)at;
    model_config[3] = (UCHAR)(at >> 8);
    model_config[4] = 34;
    model_length = at;
    model_parks = 0;
    model_turn = model_longest_turn = model_full_config_allocs = 0;
    model_measure_probe = model_parkable = 1;
    unit = ModelPresent(host);
    model_measure_probe = model_parkable = 0;
    printf("long configuration: %u descriptor visits in longest modeled turn\n", model_longest_turn);
    check(model_full_config_allocs == 0, "UAS engine parses only the compact alternate", model_full_config_allocs);
    check(model_longest_turn <= 150000 && model_longest_turn > 140000,
          "large configuration bounds the longest modeled turn", model_longest_turn);
    UsbScsiGetSlot(unit, &si);
    check(unit < UsbScsiSlotCount && si.Protocol == 0x62 &&
          model_select_count == 1 && model_selects[0].Ifn == 1,
          "invalid pipe usage cannot rank BOT ahead of a later UAS interface", unit);
    check(model_parks >= 1000, "large configuration checks the worker allowance in batches", model_parks);
    check(ModelAbsent(host), "large configuration fixture detaches", unit);

    model_parkable = 1;
    model_park_hook = ModelDepartOnPark;
    i = model_select_count;
    unit = ModelPresent(host);
    check(model_park_hook == NULL && unit == UsbScsiSlotCount && model_select_count == i &&
          RdcuSvcDevAbsentDone(host, model_ticket),
          "large configuration stops after departure during a probe park", unit);
    model_park_hook = NULL;
    model_parkable = 0;
}

static void ModelAmbiguousWrite(struct RdcuHost *host, unsigned type, unsigned fault, unsigned high)
{
    struct sdisk disk;
    static struct blkops ops = {sd_rw, NULL, NULL};
    unsigned char data[512], back[512];
    static unsigned char block[BOUNCE_SIZE];
    unsigned unit, before;
    unsigned char *saved = bounce;
    RDCUMS_UNIT_INFO info;

    ModelSetup(host, RDCU_SPEED_HIGH, type, 0, 0, 0, MODEL_SHARED, NULL, 0);
    unit = ModelPresent(host);
    memset(&disk, 0, sizeof(disk));
    disk.b.priv = &disk;
    disk.b.ops = &ops;
    disk.b.ssize = sizeof(data);
    disk.b.maxxfer = 1;
    disk.b.sectors = (u64)1 << 40;
    disk.b.present = 1;
    disk.slot = unit;
    disk.gen = slot_gen(unit);
    disk.used = 1;
    memset(data, 0x5D, sizeof(data));
    RdcuMsUnitInfo(UsbScsiSlotUnit(unit), &info);
    check(unit < UsbScsiSlotCount && !info.Removable,
          "ambiguous write fixture is a fixed disk", unit);
    model_tmf_fault = fault;
    model_timed_poll = model_parkable = model_drop_write_status = 1;
    bounce = block;
    before = model_writes[0];
    check(blk_write_abs(&disk.b, ((u64)high << 32) | 0x1234, 1, data) == -1 &&
          model_writes[0] == before + 1 && model_lba_high == high && model_tmf != 0 && model_responses != 0 &&
          memcmp(model_sector[0], data, sizeof(data)) == 0 &&
          model_resets == (fault == MODEL_FAIL_TMF),
          "ambiguous UAS write fails once after accepting data", type);
    model_timed_poll = model_parkable = 0;
    check(!disk.lost && slot_gen(unit) == disk.gen &&
          blk_read_abs(&disk.b, ((u64)high << 32) | 0x1234, 1, back) == 0 && model_lba_high == high &&
          memcmp(back, data, sizeof(back)) == 0,
          "independent read follows the ambiguous write on the same fixed disk", type);
    bounce = saved;
    check(ModelAbsent(host), "ambiguous write fixture detaches", type);
}

static void ModelDefaultCbi(struct RdcuHost *host, unsigned speed, unsigned refuse)
{
    unsigned unit;
    unsigned char data[512];
    SCSI_SLOT_INFO si;

    ModelSetup(host, speed, HCC_XHCI, 0, 0, refuse, MODEL_SHARED, NULL, 0);
    model_config[9 + 7] = 1;
    unit = ModelPresent(host);
    UsbScsiGetSlot(unit, &si);
    check(unit < UsbScsiSlotCount && si.Protocol == 1 && model_alt[0] == 0 &&
          ModelIoAt(unit, 0x28, data, sizeof(data), 0x1234) && data[0] == 0x31,
          "default CBI reads with an extra UAS alternate", speed);
    memset(data, 0xBD, sizeof(data));
    check(unit < UsbScsiSlotCount && ModelIoAt(unit, 0x2A, data, sizeof(data), 0x1234) &&
          memcmp(data, model_sector[0], sizeof(data)) == 0,
          "default CBI writes with an extra UAS alternate", speed);
    check(ModelAbsent(host), "default CBI fixture detaches", speed);
}

/* A SuperSpeed drive with both alternates on xHCI, presented. streams: the
   core's answer to a query. */
static char model_failed_line[120];

static void ModelFailedLog(const char *line)
{
    if (strstr(line, "failed as UAS") != NULL) {
        strncpy(model_failed_line, line, sizeof(model_failed_line) - 1);
    }
}

static unsigned ModelSuper(struct RdcuHost *host, unsigned streams, unsigned fail_at,
                           RDCU_STATUS fail)
{
    nbd = 0;                            /* no BIOS disk: no probe over Bulk-Only */
    memset(bd, 0, sizeof(bd));
    ModelSetup(host, RDCU_SPEED_SUPER, HCC_XHCI, 2, 0, 0, MODEL_SHARED, NULL, 0);
    model_streams = streams;
    model_stream_fail_at = fail_at;
    model_stream_fail = fail;
    return ModelPresent(host);
}

static unsigned ModelProtocol(unsigned unit)
{
    SCSI_SLOT_INFO si;

    if (unit >= UsbScsiSlotCount) return 0;
    UsbScsiGetSlot(unit, &si);
    return si.Protocol;
}

/* The same drive coming again in this run. */
static unsigned ModelAgain(struct RdcuHost *host)
{
    model_phase = model_open = 0;
    memset(model_alt, 0, sizeof(model_alt));
    return ModelPresent(host);
}

/* One read that is never answered, up to the engine's port reset; then
   the drive leaves and comes again. The protocol it is bound with then. */
static unsigned ModelResetRound(struct RdcuHost *host, unsigned *unit)
{
    unsigned char data[512];
    unsigned resets = model_resets;

    model_stall = model_stall_data = model_timed_poll = model_parkable = 1;
    model_tmf_fault = MODEL_WITHHOLD_ALL;
    model_stall_ms = now_ms;
    (void)ModelIo(*unit, 0x28, data, sizeof(data));
    model_stall = model_stall_data = model_timed_poll = model_parkable = 0;
    model_tmf_fault = MODEL_TMF_OK;
    model_stalled_xfer = NULL;
    model_stalled_buffer = NULL;
    check(model_resets == resets + 1, "the unanswered read ends in a port reset", model_resets);
    if (!ModelAbsent(host)) return 0;
    *unit = ModelAgain(host);
    return ModelProtocol(*unit);
}

/* Section 9.3: which of the engine's port resets list a drive. */
static void ModelUnplugReset(struct RdcuHost *host, unsigned type)
{
    unsigned unit;

    ModelSetup(host, RDCU_SPEED_HIGH, type, 0, 0, 0, MODEL_SHARED, NULL, 0);
    model_product = 0x5A;
    unit = ModelPresent(host);
    check(ModelProtocol(unit) == 0x62, "unplug fixture binds UAS", ModelProtocol(unit));
    model_reset_gone = 1;
    check(ModelResetRound(host, &unit) == 0x62,
          "a drive pulled during a read is offered UAS again", type);
    check(ModelResetRound(host, &unit) == 0x50,
          "a second reset that finds nothing keeps a drive with Bulk-Only on it", type);
    model_reset_gone = 0;
    check(ModelAbsent(host), "unplug fixture detaches", type);

    model_product = 0x5B;
    unit = ModelPresent(host);
    check(ModelProtocol(unit) == 0x62, "reset fixture binds UAS", ModelProtocol(unit));
    check(ModelResetRound(host, &unit) == 0x50,
          "a port reset that finds the drive again lists it", type);
    check(ModelAbsent(host), "listed fixture detaches", type);
    model_product = 0;
}

static void ModelCompletedWrite(struct RdcuHost *host, unsigned speed, unsigned completion)
{
    struct sdisk disk;
    static struct blkops ops = {sd_rw, NULL, NULL};
    unsigned char data[1024], back[1024];
    static unsigned char block[BOUNCE_SIZE];
    unsigned unit;
    int result;
    unsigned char *saved = bounce;

    ModelSetup(host, speed, HCC_XHCI, speed == RDCU_SPEED_SUPER ? 2 : 0, 0, 0, MODEL_SHARED,
               NULL, 0);
    model_streams = speed == RDCU_SPEED_SUPER ? 4 : 0;
    unit = ModelPresent(host);
    check(ModelProtocol(unit) == 0x62, "completed write fixture binds UAS", speed);
    memset(&disk, 0, sizeof(disk));
    disk.b.priv = &disk;
    disk.b.ops = &ops;
    disk.b.ssize = 512;
    disk.b.maxxfer = 2;
    disk.b.sectors = (u64)1 << 40;
    disk.b.present = 1;
    disk.slot = unit;
    disk.gen = slot_gen(unit);
    memset(data, 0x5D, 512);
    memset(data + 512, 0xA8, 512);
    model_write_completion = completion;
    bounce = block;
    result = blk_write_abs(&disk.b, 0x1234, 2, data);
    /* over streams the data goes out with the command, so a BUSY write may
       have had it: it is told to DOS and not sent again */
    if (completion == 3 && speed == RDCU_SPEED_SUPER) {
        check(result == -1 && model_write_ius == 1 && !disk.lost && slot_gen(unit) == disk.gen,
              "a BUSY streamed write is not sent again", model_write_ius);
        bounce = saved;
        check(ModelAbsent(host), "streamed BUSY fixture detaches", completion);
        return;
    }
    if (completion == 3) {
        check(result == 0 && model_write_ius == 2 &&
              blk_read_abs(&disk.b, 0x1234, 2, back) == 0 && memcmp(back, data, sizeof(data)) == 0,
              "a pre-execution BUSY permits a fresh WRITE IU", completion);
        bounce = saved;
        check(ModelAbsent(host), "BUSY fixture detaches", completion);
        return;
    }
    if (completion == 5) {
        check(result == -3 && model_write_ius == 1 && model_partial_cancel == 512 &&
              !disk.lost && slot_gen(unit) == disk.gen,
              "admitted DATA PROTECT reports write protection without retry", result);
        bounce = saved;
        check(ModelAbsent(host), "DATA PROTECT fixture detaches", completion);
        return;
    }
    check(result == -1 && model_write_ius == 1 && memcmp(model_sector[0], data, 512) == 0,
          completion == 1 ? "short data-out issues exactly one WRITE IU" :
          completion == 2 ? "deferred CHECK CONDITION issues exactly one WRITE IU" :
                            "CHECK CONDITION during data-out issues exactly one WRITE IU", completion);
    if (completion == 4) {
        check(model_partial_cancel == 512, "intentional OUT cancel completes with the committed count",
              model_partial_cancel);
    }
    check(!disk.lost && slot_gen(unit) == disk.gen &&
          blk_read_abs(&disk.b, 0x1234, 2, back) == 0 && memcmp(back, data, 512) == 0 &&
          (completion == 2 ? memcmp(back + 512, data + 512, 512) == 0 : back[512] == 0x92),
          "fresh read sees the actual result of the uncertain write", completion);
    memset(data, 0xBE, sizeof(data));
    check(blk_write_abs(&disk.b, 0x1234, 2, data) == 0 && model_write_ius == 2 &&
          blk_read_abs(&disk.b, 0x1234, 2, back) == 0 && memcmp(back, data, sizeof(data)) == 0,
          "fresh write and read succeed on the same slot", completion);
    bounce = saved;
    check(ModelAbsent(host), "completed write fixture detaches", completion);
}

static void ModelStreamed(struct RdcuHost *host)
{
    static unsigned char large[65536];
    unsigned char data[512], out[512];
    unsigned unit, i, k;
    char failed_want[120];
    RDCU_DEV *dev = (RDCU_DEV *)&model_dev;

    unit = ModelSuper(host, 4, 0, RDCU_OK);
    check(ModelProtocol(unit) == 0x62, "SuperSpeed xHCI binds UAS with streams", ModelProtocol(unit));
    check(ModelStreamCount() == 6 && model_stream_opens == 3,
          "two streams on each of the three stream endpoints", ModelStreamCount());
    if (ModelProtocol(unit) != 0x62) {
        (void)ModelAbsent(host);
        return;
    }
    for (i = 0; i < sizeof(out); i++) out[i] = (UCHAR)(i * 11U + 3U);
    memset(data, 0, sizeof(data));
    check(ModelIo(unit, 0x2A, out, sizeof(out)) && ModelIo(unit, 0x28, data, sizeof(data)) &&
          memcmp(out, data, sizeof(data)) == 0 && !model_bad && model_ready == 0,
          "a streamed write and read through the slot, no READY IU", model_ready);
    model_parkable = 1;
    check(ModelIo(unit, 0x28, large, sizeof(large)) && rdcu_os.breaches == 0,
          "a streamed 64 KB read", 0);
    model_parkable = 0;
    check(ModelSync(unit), "a streamed cache flush", model_flushes);
    check(MscResetDevice(dev) == RDCUCL_OK && UsbScsiSlotPresent(unit) &&
          ModelStreamCount() == 6 && ModelIo(unit, 0x28, data, sizeof(data)),
          "a port reset opens the streams again and keeps the slot", ModelStreamCount());
    check(ModelAbsent(host) && ModelStreamCount() == 0, "the streamed drive detaches", ModelStreamCount());

    /* a clean refusal at each of the three opens: Bulk-Only, nothing left */
    model_failed_line[0] = 0;
    model_log_line = ModelFailedLog;
    for (k = 1; k <= 3; k++) {
        unit = ModelSuper(host, 4, k, RDCU_E_NOMEM);
        check(ModelProtocol(unit) == 0x50 && ModelStreamCount() == 0,
              "a refused stream open closes the others and binds Bulk-Only", k);
        check(ModelAbsent(host), "refused open fixture detaches", k);
    }
    /* neither a shortage nor a controller without streams lists the drive */
    for (k = 0; k < 3; k++) {
        unit = ModelSuper(host, k == 0 ? 4U : k - 1U, k == 0 ? 1U : 0U, RDCU_E_NOMEM);
        check(ModelProtocol(unit) == 0x50, "a drive without streams here binds Bulk-Only", k);
        check(ModelAbsent(host), "stream-less fixture detaches", k);
        model_streams = 4;
        model_stream_fail_at = 0;
        unit = ModelAgain(host);
        check(ModelProtocol(unit) == 0x62, "a refusal of streams leaves the drive offered UAS", k);
        check(ModelAbsent(host), "offered-again fixture detaches", k);
    }
    /* a later open refused without streams, or a drive that leaves between two
       opens, its rollback then finding it gone */
    for (k = 0; k < 2; k++) {
        ModelSetup(host, RDCU_SPEED_SUPER, HCC_XHCI, 2, 0, 0, MODEL_SHARED, NULL, 0);
        nbd = 0;
        model_streams = 4;
        model_stream_fail_at = 2;
        model_stream_fail = k == 0 ? RDCU_E_NOT_SUPPLIED : RDCU_E_GONE;
        model_stream_close_status = k == 0 ? RDCU_OK : RDCU_E_GONE;
        (void)ModelPresent(host);
        check(ModelAbsent(host), "refused second open fixture detaches", k);
        model_stream_fail_at = 0;
        model_stream_close_status = RDCU_OK;
        unit = ModelAgain(host);
        check(ModelProtocol(unit) == 0x62, k == 0 ? "a later open refused leaves the drive offered UAS" :
              "a drive that left between two opens is offered UAS again", k);
        check(ModelAbsent(host), "second open fixture detaches again", k);
    }
    check(model_failed_line[0] == 0, "a refusal of streams is not called a failure", 0);
    /* no streams, and the drive then fails to go back to its alternate 0 */
    {
        static const struct ModelSelectStep lost_restore[] = {{ RDCU_OK, 1 }, { RDCU_E_IO, 0 }};

        ModelSetup(host, RDCU_SPEED_SUPER, HCC_XHCI, 0, 0, 0, MODEL_SHARED, lost_restore, 2);
        nbd = 0;
        (void)ModelPresent(host);
        check(model_select_count == 2 && ModelAbsent(host), "failed restore fixture detaches",
              model_select_count);
        unit = ModelAgain(host);
        check(ModelProtocol(unit) == 0x50 && model_stream_opens == 0 && model_select_count == 2,
              "no streams and a failed restore keeps the drive on Bulk-Only", model_select_count);
        check(ModelAbsent(host), "kept-off fixture detaches", 0);
        model_failed_line[0] = 0;
    }
    /* an aborted open fails the drive */
    unit = ModelSuper(host, 4, 1, RDCU_E_IO);
    check(ModelAbsent(host), "aborted open fixture detaches", 0);
    model_log_line = NULL;
    /* the line /BOTID's two numbers are taken from */
    sprintf(failed_want, "dos: storage: 1234:%04x failed as UAS, Bulk-Only until restart\n",
            (unsigned)(model_product & 0xFF));
    check(strcmp(model_failed_line, failed_want) == 0,
          "a drive that fails as UAS is named in the log by its vendor and product", 0);
    /* the drive is on the list now */
    unit = ModelSuper(host, 4, 1, RDCU_E_IO);
    check(ModelAbsent(host), "list fixture detaches", 0);
    model_stream_opens = 0;
    model_stream_fail_at = 0;
    unit = ModelAgain(host);
    check(ModelProtocol(unit) == 0x50 && model_stream_opens == 0,
          "a drive that failed as UAS comes back over Bulk-Only", model_stream_opens);
    check(ModelAbsent(host), "list fixture detaches again", 0);
    /* an open whose outcome is not known: nothing bound, nothing selected after */
    for (k = 1; k <= 3; k++) {
        unit = ModelSuper(host, 4, k, RDCU_E_IO);
        check(unit == UsbScsiSlotCount &&
              model_select_count == 2 && model_selects[1].Alt == 0,
              "an unsettled stream open binds nothing and selects no alternate", k);
        check(ModelAbsent(host), "unsettled open fixture detaches", k);
    }
    /* a core without streams, and one with a single stream */
    unit = ModelSuper(host, 0, 0, RDCU_OK);
    check(ModelProtocol(unit) == 0x50, "no streams: Bulk-Only", 0);
    check(ModelAbsent(host), "no-streams fixture detaches", 0);
    unit = ModelSuper(host, 1, 0, RDCU_OK);
    check(ModelProtocol(unit) == 0x50 && model_stream_opens == 0, "one stream: Bulk-Only", 1);
    check(ModelAbsent(host), "one-stream fixture detaches", 1);

    /* section 9.4: the BIOS's disks. The model's disk has 65536 sectors */
    for (k = 0; k < 4; k++) {
        ModelSetup(host, RDCU_SPEED_SUPER, HCC_XHCI, 2, 0, 0, MODEL_SHARED, NULL, 0);
        model_streams = 4;
        memset(bd, 0, sizeof(bd));
        nbd = 1;
        bd[0].secs_lo = k == 0 ? 0x10000UL : k == 1 ? 0UL : 0x20000UL;
        bd[0].other = k == 3;
        if (k == 3) bd[0].secs_lo = 0x10000UL;
        unit = ModelPresent(host);
        check(ModelProtocol(unit) == (k < 2 ? 0x50 : 0x62),
              k == 0 ? "a disk the size of a BIOS disk stays on Bulk-Only" :
              k == 1 ? "a BIOS disk of unknown size keeps the drive on Bulk-Only" :
              k == 2 ? "a drive of another size than the BIOS's disks takes UAS" :
                       "a BIOS disk on another interface is not compared", k);
        check(ModelAbsent(host), "BIOS disk fixture detaches", k);
    }
    /* a Bulk-Only disk the BIOS numbers beside an interface of UAS alone,
       in either order */
    for (k = MODEL_BOT_FIRST; k <= MODEL_UAS_FIRST; k++) {
        ModelSetup(host, RDCU_SPEED_SUPER, HCC_XHCI, 0, 0, 0, k, NULL, 0);
        model_streams = 4;
        memset(bd, 0, sizeof(bd));
        nbd = 1;
        bd[0].secs_lo = 0x10000UL;
        bd[0].other = 0;
        unit = ModelPresent(host);
        check(ModelProtocol(unit) == 0x50 && model_stream_opens == 0,
              "a Bulk-Only interface goes before one of UAS alone at SuperSpeed", k);
        check(ModelAbsent(host), "two-interface fixture detaches", k);
    }
    nbd = 0;
    memset(bd, 0, sizeof(bd));

    /* section 9.4: the probe's own failures. GET MAX LUN that does not answer
       is no STALL */
    ModelSetup(host, RDCU_SPEED_SUPER, HCC_XHCI, 2, 0, 0, MODEL_SHARED, NULL, 0);
    model_streams = 4;
    model_peek_fault = MODEL_PEEK_MAX_LUN;
    unit = ModelPresent(host);
    check(ModelProtocol(unit) == 0x50 && model_stream_opens == 0,
          "a failed GET MAX LUN keeps the drive on Bulk-Only", model_stream_opens);
    check(ModelAbsent(host), "probe fixture detaches", 0);
    /* a capacity read that fails in its transport, and recovers */
    ModelSetup(host, RDCU_SPEED_SUPER, HCC_XHCI, 2, 0, 0, MODEL_SHARED, NULL, 0);
    model_streams = 4;
    model_peek_fault = MODEL_PEEK_CAPACITY;
    unit = ModelPresent(host);
    check(ModelProtocol(unit) == 0x50 && model_stream_opens == 0,
          "a probe that recovered leaves the drive on Bulk-Only", model_stream_opens);
    check(ModelAbsent(host), "probe fixture detaches", 1);
    /* a stalled status of the probe is read once more, as a drive that works
       over Bulk-Only may answer it */
    ModelSetup(host, RDCU_SPEED_SUPER, HCC_XHCI, 2, 0, 0, MODEL_SHARED, NULL, 0);
    model_streams = 4;
    memset(bd, 0, sizeof(bd));
    nbd = 1;
    bd[0].secs_lo = 0x20000UL;
    bd[0].other = 0;
    model_peek_fault = MODEL_PEEK_CSW_STALL | MODEL_PEEK_CLASS_RESET;
    unit = ModelPresent(host);
    check(ModelProtocol(unit) == 0x62 && !(model_peek_fault & MODEL_PEEK_CSW_STALL),
          "a probe's stalled status is read once more", model_peek_fault);
    check(ModelAbsent(host), "probe fixture detaches", 3);
    nbd = 0;
    memset(bd, 0, sizeof(bd));
    /* and does not */
    ModelSetup(host, RDCU_SPEED_SUPER, HCC_XHCI, 2, 0, 0, MODEL_SHARED, NULL, 0);
    model_streams = 4;
    model_peek_fault = MODEL_PEEK_CAPACITY | MODEL_PEEK_CLASS_RESET;
    unit = ModelPresent(host);
    check(unit == UsbScsiSlotCount && model_stream_opens == 0,
          "a probe that does not recover leaves the drive unbound", model_stream_opens);
    check(ModelAbsent(host), "probe fixture detaches", 2);

    /* a status that does not vouch for the capacity: the size read, which
       matches no BIOS disk, is not believed */
    for (k = 0; k < 2; k++) {
        ModelSetup(host, RDCU_SPEED_SUPER, HCC_XHCI, 2, 0, 0, MODEL_SHARED, NULL, 0);
        model_streams = 4;
        memset(bd, 0, sizeof(bd));
        nbd = 1;
        bd[0].secs_lo = 0x20000UL;
        bd[0].other = 0;
        model_peek_fault = k == 0 ? MODEL_PEEK_CSW_TAG : MODEL_PEEK_CSW_RESIDUE;
        unit = ModelPresent(host);
        check(model_stream_opens == 0 && ModelProtocol(unit) != 0x62,
              k == 0 ? "a probe status with a wrong tag keeps the drive off UAS" :
                       "a probe status with a residue keeps the drive off UAS", k);
        model_peek_fault = 0;
        check(ModelAbsent(host), "probe status fixture detaches", k);
    }
    nbd = 0;
    memset(bd, 0, sizeof(bd));
    /* the pool after the binding: no fault of the drive's */
    ModelSetup(host, RDCU_SPEED_SUPER, HCC_XHCI, 2, 0, 0, MODEL_SHARED, NULL, 0);
    model_streams = 4;
    model_stream_hog = 1;
    unit = ModelPresent(host);
    check(ModelProtocol(unit) == 0x50 && ModelStreamCount() == 0 && model_stream_opens == 3,
          "a bind that leaves no room for a further drive is undone", ModelProtocol(unit));
    check(ModelAbsent(host), "pool fixture detaches", 0);
    model_stream_hog = 0;
    unit = ModelAgain(host);
    check(ModelProtocol(unit) == 0x62, "a drive refused for pool room is offered UAS again",
          ModelProtocol(unit));
    check(ModelAbsent(host), "pool fixture detaches again", 0);

    /* section 9.3: a restore that fails */
    unit = ModelSuper(host, 4, 0, RDCU_OK);
    model_stream_fail_at = model_stream_opens + 1;
    model_stream_fail = RDCU_E_IO;
    check(MscResetDevice(dev) != RDCUCL_OK, "the failed restore is told", 0);
    check(ModelAbsent(host), "failed-restore fixture detaches", 0);
    model_stream_fail_at = 0;
    model_stream_opens = 0;
    unit = ModelAgain(host);
    check(ModelProtocol(unit) == 0x50 && model_stream_opens == 0,
          "a failed restore keeps the drive on Bulk-Only afterwards", model_stream_opens);
    check(ModelAbsent(host), "failed-restore fixture detaches again", 0);

    /* the loader: Bulk-Only at SuperSpeed, a UAS-only drive not at all */
    rdcu_mode = RDCU_MODE_BOOT;
    unit = ModelSuper(host, 4, 0, RDCU_OK);
    check(ModelProtocol(unit) == 0x50 && model_stream_opens == 0,
          "the loader binds Bulk-Only", model_stream_opens);
    check(ModelAbsent(host), "loader fixture detaches", 0);
    ModelSetup(host, RDCU_SPEED_SUPER, HCC_XHCI, -1, 0, 0, MODEL_SHARED, NULL, 0);
    model_streams = 4;
    unit = ModelPresent(host);
    check(unit == UsbScsiSlotCount && model_stream_opens == 0,
          "the loader binds no UAS-only drive", model_stream_opens);
    check(ModelAbsent(host), "loader UAS-only fixture detaches", 0);
    rdcu_mode = 0;

    /* a close that fails: kept, no crash */
    unit = ModelSuper(host, 4, 0, RDCU_OK);
    model_stream_close_status = RDCU_E_IO;
    (void)RdcuSvcDevAbsent(host, dev);
    rdcu_hcc_bind->service();
    check(!UsbScsiSlotPresent(unit), "a failed stream close still removes the drive", model_stream_closes);

    /* a refused open whose rollback's close fails: the first endpoint's stream
       handles may be the core's no longer */
    ModelSetup(host, RDCU_SPEED_SUPER, HCC_XHCI, 2, 0, 0, MODEL_SHARED, NULL, 0);
    model_streams = 4;
    model_stream_fail_at = 2;
    model_stream_fail = RDCU_E_NOMEM;
    model_stream_close_status = RDCU_E_IO;
    model_lost_calls = 0;
    unit = ModelPresent(host);
    check(unit == UsbScsiSlotCount && model_stream_closes == 1 && model_lost_calls == 0,
          "no stream handle is used after a failed close of the streams", model_lost_calls);
    check(ModelAbsent(host), "lost streams fixture detaches", 0);
    /* the refusal was clean, the rollback was not: the drive failed */
    model_stream_fail_at = 0;
    model_stream_close_status = RDCU_OK;
    unit = ModelAgain(host);
    check(ModelProtocol(unit) == 0x50, "a failed rollback keeps the drive on Bulk-Only afterwards", 0);
    check(ModelAbsent(host), "failed rollback fixture detaches", 0);
}

static void TestUas(void)
{
    struct RdcuHost host;
    void *heap_reserve;
    unsigned i, first;

    rdcu_os.heap_used = 0;
    rdcu_os_init(((u32)pool + 4095) & ~4095UL, 0x100000UL, 3840UL * 1024, 0);
    memset(&host, 0, sizeof(host));
    host.magic = RDCU_HCC_MAGIC;
    model_core.DevInfo = ModelInfo;
    model_core.DevSelectAlt = ModelSelect;
    model_core.DevPipe0 = ModelPipe0;
    model_core.DevReset = ModelReset;
    model_core.PipeOpen = ModelOpen;
    model_core.PipeClose = ModelClose;
    model_core.XferSubmit = ModelSubmit;
    model_core.XferCancel = ModelCancel;
    model_core.XferCancelOne = ModelCancelOne;
    model_core.XferCancelRequest = ModelCancelRequest;
    model_core.StreamsQuery = ModelStreamsQuery;
    model_core.StreamsOpen = ModelStreamsOpen;
    model_core.StreamsClose = ModelStreamsClose;
    model_core.PipeReset = ModelPipeReset;
    UsbScsiInit();
    rdcu_cls_bind();
    ModelNativeBotConfig(&host);
    ModelTightNativeBot(&host);
    ModelPaddedBot(&host);
    ModelDefaultCbi(&host, RDCU_SPEED_FULL, 0);
    ModelDefaultCbi(&host, RDCU_SPEED_HIGH, 0x83);
    for (i = 1; i <= 5; i++) {
        ModelCompletedWrite(&host, RDCU_SPEED_HIGH, i);
        nbd = 0;                        /* no BIOS disk: no probe over Bulk-Only */
        memset(bd, 0, sizeof(bd));
        ModelCompletedWrite(&host, RDCU_SPEED_SUPER, i);
    }
    ModelLongProbe(&host);
    ModelRejectSuperEndpoint(&host);
    ModelAmbiguousWrite(&host, HCC_EHCI, MODEL_TMF_OK, 0);
    ModelAmbiguousWrite(&host, HCC_XHCI, MODEL_FAIL_TMF, 1);
    ModelCase(&host, RDCU_SPEED_HIGH, HCC_EHCI, 0, 0, 0, 0x62);
    ModelCase(&host, RDCU_SPEED_HIGH, HCC_XHCI, 2, 0, 0, 0x62);
    ModelCase(&host, RDCU_SPEED_FULL, HCC_UHCI, 2, 0, 0, 0x50);
    ModelCase(&host, RDCU_SPEED_FULL, HCC_OHCI, 2, 0, 0, 0x50);
    ModelCase(&host, RDCU_SPEED_FULL, HCC_XHCI, 2, 0, 0, 0x50);
    ModelCase(&host, RDCU_SPEED_SUPER, HCC_XHCI, 2, 0, 0, 0x50);
    ModelCase(&host, RDCU_SPEED_SUPER, HCC_XHCI, -1, 0, 0, 0);
    ModelCase(&host, RDCU_SPEED_HIGH, HCC_EHCI, 2, 1, 0, 0x50);
    ModelCase(&host, RDCU_SPEED_HIGH, HCC_XHCI, 2, 0, 0x83, 0x50);
    ModelCase(&host, RDCU_SPEED_HIGH, HCC_EHCI, 2, 2, 0, 0x50);
    ModelCase(&host, RDCU_SPEED_HIGH, HCC_EHCI, 2, 3, 0, 0);
    ModelCase(&host, RDCU_SPEED_HIGH, HCC_EHCI, 0, 3, 0, 0x50);
    ModelCase(&host, RDCU_SPEED_HIGH, HCC_XHCI, 2, 0, 0x01, 0x50);
    ModelCase(&host, RDCU_SPEED_HIGH, HCC_XHCI, 2, 0, 0x82, 0x50);
    ModelCase(&host, RDCU_SPEED_HIGH, HCC_XHCI, 2, 0, 0x04, 0x50);
    heap_reserve = rdcu_heap_alloc(rdcu_os.heap_size - 48UL * 1024);
    check(heap_reserve != NULL, "fixture leaves too little heap to admit UAS", 0);
    ModelCase(&host, RDCU_SPEED_HIGH, HCC_XHCI, 2, 0, 0, 0x50);
    rdcu_heap_free(heap_reserve);
    rdcu_os.heap_used = 0;
    rdcu_os_init(((u32)pool + 4095) & ~4095UL, 0x100000UL, CT_UAS_POOL_MAX, 0);
    ModelCase(&host, RDCU_SPEED_HIGH, HCC_XHCI, 2, 0, 0, 0x62);
    ModelSelections(&host);
    ModelStreamed(&host);
    ModelUnplugReset(&host, HCC_EHCI);
    ModelUnplugReset(&host, HCC_XHCI);
    ModelDefaultBot(&host);
    ModelNativeProbe(&host, HCC_XHCI, NULL, MODEL_EMPTY_FIRST_BOT, 1);
    ModelCheckTmf();
    ModelIdentity(&host);
    ModelOneLoss(&host);
    ModelWindows(&host, 0);
    ModelWindows(&host, -1);
    ModelWindows(&host, 2);
    ModelShortInquiry(&host, MODEL_SHARED);
    ModelShortInquiry(&host, MODEL_BOT_FIRST);
    ModelEmptyRemovable(&host, 1);
    ModelEmptyRemovable(&host, 0);
    ModelAttachRecovery(&host, HCC_EHCI);
    ModelAttachRecovery(&host, HCC_XHCI);
    ModelProbe(&host, RDCU_SPEED_HIGH, HCC_XHCI, 0,
               "dos: storage: probe c0330/9/0 device 1234:0000 speed 2 descriptors 2 bound 0/1/62\n",
               "dos: storage: descriptor c0330/9/0 if 0 alt 1 subclass 06 protocol 62 endpoints 4\n",
               "dos: storage: descriptor c0330/9/0 if 0 alt 0 subclass 06 protocol 50 endpoints 2\n");
    ModelProbe(&host, RDCU_SPEED_FULL, HCC_OHCI, 2,
               "dos: storage: probe c0310/1/0 device 1234:0000 speed 1 descriptors 2 bound 0/2/50\n",
               "dos: storage: descriptor c0310/1/0 if 0 alt 0 subclass 06 protocol 62 endpoints 4\n",
               "dos: storage: descriptor c0310/1/0 if 0 alt 2 subclass 06 protocol 50 endpoints 2\n");
    ModelProbe(&host, RDCU_SPEED_SUPER, HCC_XHCI, -1,
               "dos: storage: probe c0330/1/0 device 1234:0000 speed 3 descriptors 1 unbound (SuperSpeed UAS streams unavailable)\n",
               "dos: storage: descriptor c0330/1/0 if 0 alt 0 subclass 06 protocol 62 endpoints 4\n", "");
    ModelRecovery(&host, HCC_EHCI, MODEL_RECOVER, MODEL_WITHHOLD_ALL);
    ModelRecovery(&host, HCC_XHCI, MODEL_RECOVER, MODEL_WITHHOLD_ALL);
    ModelRecovery(&host, HCC_EHCI, MODEL_RECOVER, MODEL_WITHHOLD_LUN_RESET);
    ModelRecovery(&host, HCC_XHCI, MODEL_RECOVER, MODEL_FAIL_TMF);
    ModelRecovery(&host, HCC_EHCI, MODEL_RECOVER, MODEL_SWAP_ON_LUN_RESET);
    ModelRecovery(&host, HCC_XHCI, MODEL_RECOVER, MODEL_SWAP_ON_LUN_RESET);
    ModelRecovery(&host, HCC_EHCI, MODEL_DIRECT, MODEL_TMF_OK);
    ModelRecovery(&host, HCC_EHCI, MODEL_FIXED, MODEL_TMF_OK);
    ModelRecovery(&host, HCC_XHCI, MODEL_RESTORE_FAIL, MODEL_TMF_OK);
    ModelUnwind(&host, 0);
    ModelUnwind(&host, 1);
    {
        static const struct ModelSelectStep clean[] = {{ RDCU_E_NOT_SUPPLIED, 0 }};
        ModelNativeProbe(&host, HCC_XHCI, clean, MODEL_KEEP_NONE, 1);
        ModelNativeProbe(&host, HCC_EHCI, model_stall_select, MODEL_KEEP_NONE, 1);
        ModelNativeProbe(&host, HCC_XHCI, model_unsettled, MODEL_KEEP_NONE, 0);
        ModelNativeProbe(&host, HCC_XHCI, NULL, MODEL_KEEP_INQUIRY, 0);
        ModelNativeProbe(&host, HCC_XHCI, NULL, MODEL_KEEP_MAX_LUN, 0);
    }
    first = ModelKept(&host, HCC_EHCI, 0, 0, 0x83);
    for (i = 0; i < 3; i++)
        check(ModelKept(&host, HCC_EHCI, 0, 0, 0x83) == first,
              "repeated kept transfers have a constant retirement cost", i);
    (void)ModelKept(&host, HCC_XHCI, 0, 0, 0x83);
    (void)ModelKept(&host, HCC_XHCI, 1, 0, 0x83);
    (void)ModelKept(&host, HCC_XHCI, 0, 1, 0x83);
    (void)ModelKept(&host, HCC_EHCI, 0, 0, 0x82);
    (void)ModelKept(&host, HCC_XHCI, 0, 0, 0x82);
    ModelKeptProbe(&host);
    rdcu_hcc_bind = NULL;
}
