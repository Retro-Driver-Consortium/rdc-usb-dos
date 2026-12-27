/* The CD drives of the forwarded request model (diskmod.c): two slots of the fake
   storage core past the sticks', each rdc-usb-function-drivers' fake MMC drive, and the
   requests MSCDEX makes of RDCUCD.SYS. A disc's bytes are the fake's with the disc's
   own number in them, so that no sector passes for another disc's. */
#include "rdcucdtf.h"
#include "rdcucdl.h"
#undef RDCU_E_IO
#undef RDCU_E_BUSY
#include "rdcuapi.h"

#define CD_SLOTS 2
#define CD_FIRST 2              /* the first of their slots */
#define CONTROL_BLOCK 0x28000UL /* an IOCTL's, linear */
#define CD_KEY 0x0CDCDCD0UL
#define CD_CALL 0x2C000UL        /* the interface's request block, linear */

typedef struct {
    FAKE_DRIVE drive;
    int present, gen, disc;
    u32 identity, port, route, delay, hang, arrives;
    unsigned commands, reads;
    unsigned swap_at;           /* another disc before this read; 0 never */
} CDFAKE;
static CDFAKE cds[CD_SLOTS];

static void insert(CDFAKE *s, int medium)
{
    ++s->disc;
    FakeInsert(&s->drive, medium);
}

static unsigned char cd_byte(const CDFAKE *s, int disc, u32 lba, u32 offset)
{
    (void)s;
    return (unsigned char)(FakeByte(lba, offset) ^ (disc * 0x5B));
}

static void cd_execute(CDFAKE *s, SCSI_REQ *r)
{
    ULONG moved = 0, i;
    int answer;

    CHECK(rdcv_on_work_stack() && (!r->DataLength || !in_vm(r->Data, 1)) && r->DataLength <= 65536UL);
    ++s->commands;
    r->SrbStatus = SRBST_NO_DEVICE;
    if (!s->present)
        return;
    if (s->hang || s->delay)
        if (!wait_ms(s->hang ? s->hang : s->delay) || s->hang) {
            r->SrbStatus = SRBST_TIMEOUT;
            return;
        }
    if ((r->Cdb[0] == 0x28 || r->Cdb[0] == 0xBE) && ++s->reads == s->swap_at)
        insert(s, FAKE_CDROM);
    s->drive.Now = rdcv_ms();
    answer = FakePacket(&s->drive, r->Cdb, r->DataLength ? r->Data : NULL, r->DataLength, 0, r->Sense, &moved);
    if (answer == 2) {
        r->SenseLength = 18;
        r->ScsiStatus = SCSIST_CHECK_CONDITION;
        r->SrbStatus = SRBST_ERROR | SRBST_AUTOSENSE_VALID;
        return;
    }
    CHECK(!answer);
    if (r->Cdb[0] == 0x28 || r->Cdb[0] == 0xBE)
        for (i = 0; i < moved; ++i)
            ((unsigned char *)r->Data)[i] ^= (unsigned char)(s->disc * 0x5B);
    r->Transferred = moved;
    r->SrbStatus = SRBST_SUCCESS;
}

static void cd_slot(const CDFAKE *s, SCSI_SLOT_INFO *info)
{
    info->Present = (UCHAR)s->present;
    info->MediaGen = s->gen;
    if (s->present) {
        info->DeviceType = 5;
        info->Identity = s->identity;
        info->MediaReady = 1;
    }
}

static void cd_arrivals(void)
{
    unsigned i;
    for (i = 0; i < CD_SLOTS; ++i)
        if (cds[i].arrives && (s32)(rdcv_ms() - cds[i].arrives) >= 0) {
            cds[i].arrives = 0;
            cds[i].present = 1;
            ++cds[i].gen;
        }
}

/* The drives as DOS had them: the first at unit 0, the second at unit 1 if it is known. */
static void make_cds(int known)
{
    int i;
    for (i = 0; i < CD_SLOTS; ++i) {
        CDFAKE *s = &cds[i];
        RDHO_CD *row = &rdcu_offered.cds[i];
        FakeReset(&s->drive, FAKE_CDROM);
        s->drive.Autosense = 1;
        s->disc = i + 1;
        s->delay = 3;
        s->identity = CD_KEY;                           /* the same make, no serial number */
        s->port = PORT + 8 + i;
        s->route = 1;
        if (i >= known)
            continue;
        row->present = 1;
        row->key = CD_KEY;
        row->port = s->port;
        row->route = s->route;
    }
}

/* ---- RDCUCD.SYS's requests ---- */

static u32 header_at = PACKET;
static unsigned cd_fn = RDCU_FN_CDREQ, cd_buflen = 30, cd_count = 11, cd_told;     /* the IOCTL's count; the interface's answer */

static void put_far(unsigned char *p, u32 linear)
{
    u32 segment = linear > 0xFFFFFUL ? 0xFFFF : linear >> 4;
    put(p, segment << 16 | (linear - segment * 16), 4);
}

/* INT 2Fh as the shell hands it over (rdcucall.inc): of the block the status and retlen
   alone may change. */
static u32 cd_arg0, cd_arg1, cd_arg2, cd_rsv, cd_retlen;
static void cd_call_vxd(unsigned vm)
{
    unsigned char *p = v86[vm] + CD_CALL, was[32];

    memset(p, 0, 32);
    p[0] = (unsigned char)cd_fn;
    p[1] = (unsigned char)(cd_fn >> 8);
    p[2] = RDCU_E_DENIED;
    put(p + 4, cd_arg0, 4);
    put(p + 8, cd_arg1, 4);
    put(p + 12, cd_arg2, 4);
    put(p + 16, cd_buflen, 4);
    put(p + 20, 0xAAAAAAAAUL, 4);          /* whatever the caller left */
    put_far(p + 24, header_at);
    put(p + 28, cd_rsv, 4);
    memcpy(was, p, sizeof(was));
    client[14] = 0xBAD00000UL | (CD_CALL >> 4);
    client[4] = 0xBAD00000UL;
    far_call(vm, RDCU_VDISK_CD, 1);
    cd_told = p[2] | (unsigned)p[3] << 8;
    cd_retlen = p[20] | (u32)p[21] << 8 | (u32)p[22] << 16 | (u32)p[23] << 24;
    CHECK(p[0] == was[0] && p[1] == was[1] && !memcmp(p + 4, was + 4, 16) && !memcmp(p + 24, was + 24, 8));
}

/* The header in place, sent. Only its status, and the count of a read, may change. */
static unsigned cd_send(unsigned vm)
{
    unsigned char *p = v86[vm] + header_at, was[32];
    unsigned i;

    memcpy(was, p, sizeof(was));
    cd_call_vxd(vm);
    for (i = 0; i < sizeof(was); ++i)
        CHECK(p[i] == was[i] || i == 3 || i == 4 || (was[2] == 128 && (i == 18 || i == 19)));
    return p[3] | (unsigned)p[4] << 8;
}

static unsigned char *cd_head(unsigned vm, unsigned which, unsigned command, unsigned length)
{
    unsigned char *p = v86[vm] + header_at;

    memset(p, 0, 32);
    p[0] = (unsigned char)length;
    p[1] = (unsigned char)which;
    p[2] = (unsigned char)command;
    return p;
}

static unsigned cd_ioctl(unsigned vm, unsigned which, int out, unsigned code, unsigned argument)
{
    unsigned char *p = cd_head(vm, which, out ? 12 : 3, 26), *c = v86[vm] + CONTROL_BLOCK;

    put_far(p + 14, CONTROL_BLOCK);
    put(p + 18, cd_count, 2);
    memset(c - 4, 0xEE, 32);
    c[0] = (unsigned char)code;
    c[1] = (unsigned char)argument;
    return cd_send(vm);
}

static unsigned cd_long(unsigned vm, unsigned which, int mode, u32 start, unsigned count, int raw, u32 linear)
{
    unsigned char *p = cd_head(vm, which, 128, 27);

    p[13] = (unsigned char)mode;
    put_far(p + 14, linear);
    put(p + 18, count, 2);
    put(p + 20, start, 4);
    p[24] = (unsigned char)raw;
    return cd_send(vm);
}

/* 1: the sectors are the disc's, by the fake's bytes for cooked and raw ones */
static int cd_same(unsigned vm, const CDFAKE *s, int disc, u32 lba, u32 count, int raw, u32 linear)
{
    static unsigned char sector[2352];
    FAKE_DRIVE copy;
    UCHAR cdb[12];
    u32 i, k, size = raw ? 2352 : 2048;
    ULONG moved;

    for (i = 0; i < count; ++i) {
        if (raw) {
            copy = s->drive;
            memset(cdb, 0, sizeof(cdb));
            cdb[0] = 0xBE;
            put(cdb + 2, (lba + i) >> 24 | (lba + i) >> 8 & 0xFF00, 4);
            cdb[4] = (UCHAR)((lba + i) >> 8);
            cdb[5] = (UCHAR)(lba + i);
            cdb[8] = 1;
            cdb[9] = 0xF8;
            if (FakePacket(&copy, cdb, sector, size, 0, NULL, &moved) || moved != size)
                return 0;
        }
        for (k = 0; k < size; ++k)
            if (v86[vm][linear + i * size + k] !=
                (raw ? (unsigned char)(sector[k] ^ disc * 0x5B) : cd_byte(s, disc, lba + i, k)))
                return 0;
    }
    return 1;
}

static unsigned cd_changed(unsigned vm, unsigned which)
{
    CHECK(cd_ioctl(vm, which, 0, 9, 0x77) == 0x0100);
    CHECK(v86[vm][CONTROL_BLOCK + 2] == 0xEE);
    return v86[vm][CONTROL_BLOCK + 1];
}

static u32 cd_long_at(unsigned vm, unsigned at)
{
    const unsigned char *p = v86[vm] + CONTROL_BLOCK + at;
    return p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24;
}

/* ---- the scenarios ---- */

static void cd_reads(void)
{
    static const struct { u32 lba; unsigned count; int raw; u32 linear; } moves[] = {
        { 16, 1, 0, BUFFER }, { 100, 32, 0, BUFFER + 5 }, { 1000, 70, 0, BUFFER }, { 500, 60, 1, BUFFER + 3 },
        { 29999, 1, 0, 0x10FFF0UL - 2048 - 16 }, { 40, 0, 0, BUFFER }
    };
    u32 before = fake_us;
    unsigned i;

    /* The first request waits for the drive, and MSCDEX is told to look at the disc anew. */
    cds[0].arrives = rdcv_ms() + 700;
    CHECK(cd_changed(0, 0) == 0xFF && fake_us - before >= 600000UL && fake_us - before < 1500000UL);
    CHECK(cd_changed(1, 0) == 1);
    for (i = 0; i < sizeof(moves) / sizeof(moves[0]); ++i) {
        u32 bytes = moves[i].count * (moves[i].raw ? 2352UL : 2048UL);
        unsigned vm = i & 1;

        memset(v86[vm] + moves[i].linear - 16, 0xEE, bytes + 32);
        CHECK(cd_long(vm, 0, 0, moves[i].lba, moves[i].count, moves[i].raw, moves[i].linear) == 0x0100);
        CHECK(v86[vm][PACKET + 18] == moves[i].count);
        CHECK(cd_same(vm, &cds[0], 1, moves[i].lba, moves[i].count, moves[i].raw, moves[i].linear));
        CHECK(all_bytes(vm, moves[i].linear - 16, 16, 0xEE) && all_bytes(vm, moves[i].linear + bytes, 16, 0xEE));
    }
    /* Red Book, 40 sectors from 00:04:00: each piece at its own place */
    CHECK(cd_long(0, 0, 1, 0x000400UL, 40, 0, BUFFER) == 0x0100);
    CHECK(cd_same(0, &cds[0], 1, 150, 40, 0, BUFFER));
    CHECK(cd_ioctl(0, 0, 0, 1, 0) == 0x0100 && cd_long_at(0, 2) == 190);
    CHECK(cd_ioctl(0, 0, 0, 8, 0) == 0x0100 && cd_long_at(0, 1) == 30000);
    CHECK(cd_ioctl(0, 0, 0, 7, 1) == 0x0100 && v86[0][CONTROL_BLOCK + 2] == 0x30 && v86[0][CONTROL_BLOCK + 3] == 9);
    CHECK(cd_ioctl(0, 0, 0, 10, 0) == 0x0100 && v86[0][CONTROL_BLOCK + 1] == 1 && v86[0][CONTROL_BLOCK + 2] == 4);
    CHECK(v86[0][CONTROL_BLOCK + 7] == 0xEE);
    CHECK(cd_ioctl(0, 0, 0, 15, 0) == 0x0100 && !v86[0][CONTROL_BLOCK + 10] && v86[0][CONTROL_BLOCK + 11] == 0xEE);
    CHECK(cd_ioctl(0, 0, 0, 6, 0) == 0x0100 && cd_long_at(0, 1) == 0x0216);
    /* the door: locked, an eject refused, unlocked, ejected */
    CHECK(cd_ioctl(0, 0, 1, 1, 1) == 0x0100 && cds[0].drive.Locked);
    CHECK(cd_ioctl(0, 0, 1, 0, 0) == 0x8102 && !cds[0].drive.TrayOpen);
    CHECK(cd_ioctl(0, 0, 1, 1, 0) == 0x0100 && cd_ioctl(0, 0, 1, 0, 0) == 0x0100 && cds[0].drive.TrayOpen);
    CHECK(v86[0][CONTROL_BLOCK + 1] == 0);              /* nothing is written for IOCTL output */
    CHECK(cd_long(0, 0, 0, 16, 1, 0, BUFFER) == 0x810F && cd_changed(0, 0) == 0xFF);
    CHECK(cd_long(0, 0, 0, 16, 1, 0, BUFFER) == 0x8102 && !v86[0][PACKET + 18]);
}

static void cd_audio(void)
{
    unsigned char *p;

    FakeReset(&cds[0].drive, FAKE_AUDIO);
    cds[0].drive.Autosense = 1;
    cds[0].arrives = rdcv_ms() + 100;
    CHECK(cd_changed(0, 0) == 0xFF);
    p = cd_head(0, 0, 132, 22);
    put(p + 14, 500, 4);
    put(p + 18, 1000, 4);
    CHECK(cd_send(0) == 0x0300 && cds[0].drive.Audio == 0x11);
    CHECK(cd_ioctl(0, 0, 0, 12, 0) == 0x0300 && v86[0][CONTROL_BLOCK + 2] == 1);
    cd_head(0, 0, 133, 13);
    CHECK(cd_send(0) == 0x0100 && cds[0].drive.Audio == 0x12);
    cd_head(0, 0, 136, 13);
    CHECK(cd_send(0) == 0x0300 && cds[0].drive.Audio == 0x11);
    CHECK(cd_ioctl(0, 0, 0, 14, 0) == 0x0300 && v86[0][CONTROL_BLOCK + 2] == 0x01);
}

static void cd_refusals(void)
{
    static const struct { unsigned command, bytes; } fields[] = { { 3, 20 }, { 12, 20 }, { 131, 24 }, { 132, 22 } };
    unsigned char *p;
    unsigned n, i;

    cds[0].arrives = rdcv_ms() + 100;
    CHECK(cd_changed(0, 0) == 0xFF);
    fake_run_ms(3000);
    n = cds[0].reads;
    memset(v86[0] + BUFFER, 0xEE, 0x20000UL);
    CHECK(cd_long(0, 8, 0, 16, 1, 0, BUFFER) == 0x8101);
    CHECK(cd_long(0, 1, 0, 16, 1, 0, BUFFER) == 0x8102 && !v86[0][PACKET + 18]);
    CHECK(cd_ioctl(0, 1, 0, 6, 0) == 0x0100 && cd_long_at(0, 1) == 0x0817);
    CHECK(cd_changed(0, 1) == 0xFF && cd_changed(0, 1) == 0xFF);
    CHECK(cd_long(0, 0, 0, 30000, 1, 0, BUFFER) == 0x8108 && !v86[0][PACKET + 18]);
    CHECK(cd_long(0, 0, 2, 16, 1, 0, BUFFER) == 0x8103 && cd_long(0, 0, 0, 16, 1, 2, BUFFER) == 0x8103);
    CHECK(cd_long(0, 0, 0, 16, 1, 0, RESIDENT * 16 + 0x4000 - 1) == 0x810C && !v86[0][PACKET + 18]);
    CHECK(cd_long(0, 0, 0, 16, 1, 0, 0x10FFF0UL - 2047) == 0x810C);
    CHECK(cds[0].reads == n && all_bytes(0, BUFFER, 0x20000UL, 0xEE));
    /* the second piece ends past the address space: the first is told */
    CHECK(cd_long(0, 0, 0, 16, 40, 0, 0x10FFF0UL - 0x11000UL) == 0x810C && v86[0][PACKET + 18] == 32);
    CHECK(cd_same(0, &cds[0], 1, 16, 32, 0, 0x10FFF0UL - 0x11000UL));
    CHECK(cd_ioctl(0, 0, 0, 13, 0) == 0x8103 && cd_ioctl(0, 0, 1, 9, 0) == 0x8103);
    cd_head(0, 0, 134, 13);
    CHECK(cd_send(0) == 0x8103);                        /* a write */
    cd_head(0, 0, 13, 13);
    CHECK(cd_send(0) == 0x0100);
    cd_head(0, 0, 13, 12);                              /* shorter than a request header, as in DOS */
    CHECK(!cd_send(0) && cd_told == RDCU_E_SMALL && cd_retlen == RDCU_CDREQ_MIN);
    /* RDCUCD.SYS always gives 30: a read whose own header ends before its fields gets a status
       and nothing past that header */
    p = cd_head(0, 0, 128, 13);
    put_far(p + 14, BUFFER);
    put(p + 18, 1, 2);
    put(p + 20, 16, 4);
    CHECK(cd_send(0) == 0x810C && p[18] == 1 && !p[19] && all_bytes(0, BUFFER, 2048, 0xEE));
    cd_head(0, 0, 128, 24);
    CHECK(cd_send(0) == 0x810C);
    /* the other commands with fields: the control block, or the place on the disc, is not taken
       from past the header, and the drive is not asked */
    n = cds[0].commands;
    for (i = 0; i < sizeof(fields) / sizeof(fields[0]); ++i) {
        p = cd_head(0, 0, fields[i].command, fields[i].bytes - 1);
        put_far(p + 14, CONTROL_BLOCK);
        put(p + 18, 11, 2);
        memset(v86[0] + CONTROL_BLOCK, 0xEE, 32);
        v86[0][CONTROL_BLOCK] = fields[i].command == 12 ? 1 : 8;
        CHECK(cd_send(0) == 0x810C && all_bytes(0, CONTROL_BLOCK + 1, 31, 0xEE) && cds[0].commands == n);
    }
    /* a control block the caller says is shorter than the code's */
    n = cds[0].commands;
    cd_count = 4;
    CHECK(cd_ioctl(0, 0, 0, 8, 0xEE) == 0x810C && all_bytes(0, CONTROL_BLOCK + 1, 27, 0xEE));
    cd_count = 1;
    CHECK(cd_ioctl(0, 0, 1, 1, 1) == 0x810C && !cds[0].drive.Locked && cds[0].commands == n);
    cd_count = 5;
    CHECK(cd_ioctl(0, 0, 0, 8, 0) == 0x0100 && cd_long_at(0, 1) == 30000);
    cd_count = 11;
    /* a control block in the driver, or across the end of memory */
    p = cd_head(0, 0, 3, 26);
    put(p + 18, 11, 2);
    put_far(p + 14, RESIDENT * 16 + 0x3000);
    v86[0][RESIDENT * 16 + 0x3000] = 8;
    CHECK(cd_send(0) == 0x810C && !v86[0][RESIDENT * 16 + 0x3001]);
    put_far(p + 14, 0x10FFF0UL - 2);
    v86[0][0x10FFF0UL - 2] = 8;
    CHECK(cd_send(0) == 0x810C);
    put_far(p + 14, 0x10FFF0UL - 5);                    /* the volume size just fits */
    v86[0][0x10FFF0UL - 5] = 8;
    CHECK(cd_send(0) == 0x0100 && v86[0][0x10FFF0UL - 4] == 0x30 && v86[0][0x10FFF0UL - 3] == 0x75);
    /* a header the caller says is short, or one the driver may not write: no status there, and
       the interface says so */
    n = cds[0].commands;
    cd_buflen = RDCU_CDREQ_MIN - 1;
    CHECK(!cd_long(0, 0, 0, 16, 1, 0, BUFFER) && cd_told == RDCU_E_SMALL && cd_retlen == RDCU_CDREQ_MIN &&
          cds[0].commands == n);
    cd_buflen = 24;                                     /* a read's fields end at 25 */
    CHECK(!cd_long(0, 0, 0, 16, 1, 0, BUFFER) && cd_told == RDCU_E_SMALL && cd_retlen == 25 && cds[0].commands == n);
    /* what the interface does not read is 0, here as in DOS: the header is not touched */
    cd_buflen = 30;
    for (i = 0; i < 4; ++i) {
        cd_arg0 = i == 0; cd_arg1 = i == 1; cd_arg2 = i == 2; cd_rsv = i == 3;
        CHECK(!cd_long(0, 0, 0, 16, 1, 0, BUFFER) && cd_told == RDCU_E_BADARG && !cd_retlen && cds[0].commands == n);
    }
    cd_arg0 = cd_arg1 = cd_arg2 = cd_rsv = 0;
    CHECK(cd_long(0, 0, 0, 16, 1, 0, BUFFER) == 0x0100 && cd_told == RDCU_E_OK && !cd_retlen);
    n = cds[0].commands;
    cd_buflen = RDCU_CDREQ_MIN - 1;
    header_at = 0x10FFF0UL - 12;                        /* nothing past it is read either */
    memset(v86[0] + header_at, 0, 12);
    cd_call_vxd(0);
    CHECK(cd_told == RDCU_E_SMALL);
    header_at = PACKET;
    /* another function of the interface, the reserved 00A0h to 00AFh among them */
    cd_buflen = 30;
    for (cd_fn = 0; cd_fn < 0x200; ++cd_fn)
        if (cd_fn != RDCU_FN_CDREQ)
            CHECK(!cd_long(0, 0, 0, 16, 1, 0, BUFFER) && cd_told == RDCU_E_BADFN && cds[0].commands == n);
    cd_fn = RDCU_FN_CDREQ | 0x8000;
    CHECK(!cd_long(0, 0, 0, 16, 1, 0, BUFFER) && cd_told == RDCU_E_BADFN && cds[0].commands == n);
    cd_fn = RDCU_FN_CDREQ;
    /* long enough for the common header, not for the command's fields */
    cd_buflen = 24;
    CHECK(!cd_long(0, 0, 0, 16, 1, 0, BUFFER) && cd_told == RDCU_E_SMALL && cds[0].commands == n);
    CHECK(!v86[0][header_at + 3] && v86[0][header_at + 18] == 1);
    cd_buflen = 19;
    CHECK(!cd_ioctl(0, 0, 0, 8, 0) && cd_told == RDCU_E_SMALL && cds[0].commands == n);
    cd_buflen = 30;
    header_at = RESIDENT * 16 + 0x3000;
    CHECK(!cd_long(0, 0, 0, 16, 1, 0, BUFFER) && cd_told == RDCU_E_DENIED && cds[0].commands == n);
    memset(v86[0] + header_at, 0, 32);
    header_at = 0x10FFF0UL - 24;                        /* and one with no room for its fields */
    p = v86[0] + header_at;
    memset(p, 0, 24);
    p[0] = 24;
    p[2] = 128;
    cd_call_vxd(0);                                     /* a short header: its status, as in DOS */
    CHECK(p[3] == 0x0C && p[4] == 0x81 && cd_told == RDCU_E_OK && !cd_retlen && cds[0].commands == n);
    memset(p, 0, 24);
    p[0] = 27;                                          /* fields said to be there, past the end */
    p[2] = 128;
    cd_call_vxd(0);
    CHECK(!p[3] && !p[4] && cd_told == RDCU_E_DENIED && cds[0].commands == n);
    /* no buffer: address 0 is no header */
    header_at = 0;
    memset(v86[0], 0, 32);
    v86[0][0] = 26;
    cd_call_vxd(0);
    CHECK(cd_told == RDCU_E_SMALL && cd_retlen == RDCU_CDREQ_MIN && !v86[0][3] && !v86[0][4] &&
          cds[0].commands == n);
    header_at = PACKET;
}

static void cd_change(void)
{
    CDFAKE *s = &cds[0];

    /* A read that comes before the question is refused once: the disc is not known to be DOS's. */
    s->arrives = rdcv_ms() + 100;
    memset(v86[0] + BUFFER, 0xEE, 0x20000UL);
    CHECK(cd_long(0, 0, 0, 16, 1, 0, BUFFER) == 0x810F && !v86[0][PACKET + 18]);
    CHECK(all_bytes(0, BUFFER, 2048, 0xEE));
    CHECK(cd_long(0, 0, 0, 16, 1, 0, BUFFER) == 0x0100 && cd_same(0, s, 1, 16, 1, 0, BUFFER));
    CHECK(cd_changed(0, 0) == 0xFF && cd_changed(0, 0) == 1);
    /* another disc within the second the medium is taken as known, and after it */
    insert(s, FAKE_CDROM);
    memset(v86[0] + BUFFER, 0xEE, 2048);
    CHECK(cd_long(0, 0, 0, 16, 1, 0, BUFFER) == 0x810F && all_bytes(0, BUFFER, 2048, 0xEE));
    CHECK(cd_changed(0, 0) == 0xFF);
    CHECK(cd_long(0, 0, 0, 16, 1, 0, BUFFER) == 0x0100 && cd_same(0, s, 2, 16, 1, 0, BUFFER));
    fake_run_ms(2000);
    insert(s, FAKE_CDROM);
    CHECK(cd_long(0, 0, 0, 16, 1, 0, BUFFER) == 0x810F);
    CHECK(cd_changed(0, 0) == 0xFF && cd_changed(0, 0) == 1);
    /* between two pieces of one read */
    s->swap_at = s->reads + 2;
    memset(v86[0] + BUFFER, 0xEE, 0x20000UL);
    CHECK(cd_long(0, 0, 0, 200, 64, 0, BUFFER) == 0x810F && v86[0][PACKET + 18] == 32);
    CHECK(cd_same(0, s, 3, 200, 32, 0, BUFFER) && all_bytes(0, BUFFER + 65536UL, 65536UL, 0xEE));
    CHECK(cd_changed(0, 0) == 0xFF);
    /* the drive pulled, and back with another disc */
    s->present = 0;
    CHECK(cd_long(0, 0, 0, 16, 1, 0, BUFFER) & 0x8000);
    fake_run_ms(100);
    CHECK(cd_long(0, 0, 0, 16, 1, 0, BUFFER) == 0x8102);
    insert(s, FAKE_CDROM);
    s->arrives = rdcv_ms() + 1;
    fake_run_ms(300);
    CHECK(cd_long(0, 0, 0, 16, 1, 0, BUFFER) == 0x810F && cd_changed(0, 0) == 0xFF);
    CHECK(cd_long(0, 0, 0, 16, 1, 0, BUFFER) == 0x0100 && cd_same(0, s, 5, 16, 1, 0, BUFFER));
}

static void end_cd_vm(void) { if (cds[0].commands) vm_gone = 1; }

/* The drive forgets a change as it answers: an answer that never came is given again. */
static void cd_lost_answer(void)
{
    CDFAKE *s = &cds[0];

    s->arrives = rdcv_ms() + 100;
    CHECK(cd_changed(0, 0) == 0xFF && cd_changed(0, 0) == 1);
    insert(s, FAKE_CDROM);
    s->commands = 0;
    s->delay = 10;
    fake_irq_hook = end_cd_vm;
    (void)cd_ioctl(0, 0, 0, 9, 0x77);
    fake_irq_hook = NULL;
    CHECK(vm_gone && s->commands && !runs_on && v86[0][CONTROL_BLOCK + 1] == 0x77 && !v86[0][PACKET + 4]);
    vm_gone = 0;
    CHECK(cd_changed(1, 0) == 0xFF && cd_changed(1, 0) == 1);
    /* a read whose VM ends: nothing reaches it */
    memset(v86[0] + BUFFER, 0xEE, 4096);
    s->commands = 0;
    fake_irq_hook = end_cd_vm;
    (void)cd_long(0, 0, 0, 16, 2, 0, BUFFER);
    fake_irq_hook = NULL;
    CHECK(vm_gone && s->commands && all_bytes(0, BUFFER, 4096, 0xEE) && !v86[0][PACKET + 4]);
    vm_gone = 0;
    CHECK(cd_long(1, 0, 0, 16, 2, 0, BUFFER) == 0x0100);
}

static void cd_hung(void)
{
    CDFAKE *s = &cds[0];
    u32 before;
    unsigned n;

    s->arrives = rdcv_ms() + 100;
    CHECK(cd_changed(0, 0) == 0xFF);
    memset(v86[0] + BUFFER, 0xEE, 4096);
    s->hang = 45000;                                    /* each command times out below the limit */
    before = fake_us;
    CHECK(cd_long(0, 0, 0, 16, 2, 0, BUFFER) == 0x810B && !v86[0][PACKET + 18]);
    CHECK(fake_us - before < (RDCU_DISK_MS + 1000) * 1000UL && all_bytes(0, BUFFER, 4096, 0xEE));
    n = s->commands;
    s->hang = 90000;
    fake_run_ms(2000);
    before = fake_us;
    CHECK(cd_ioctl(0, 0, 0, 9, 0x77) == 0x8102 && fake_us - before >= RDCU_DISK_MS * 1000UL);
    before = fake_us;
    CHECK(cd_long(0, 0, 0, 16, 2, 0, BUFFER) == 0x8102 && fake_us - before < 1000UL);
    CHECK(s->commands == n + 1);
    s->hang = 0;
    fake_run_ms(60000);
    CHECK(s->commands == n + 1);                        /* nothing more for the request given up */
    CHECK(cd_changed(0, 0) == 0xFF);                    /* the answer that never came */
    CHECK(cd_long(0, 0, 0, 16, 2, 0, BUFFER) == 0x0100 && cd_same(0, s, 1, 16, 2, 0, BUFFER));
    /* One limit for all the pieces: given up in the second's test of the drive, whose
       read is then not sent. */
    s->delay = 35000;
    n = s->commands;
    before = fake_us;
    CHECK(cd_long(0, 0, 0, 16, 64, 0, BUFFER) == 0x810B && v86[0][PACKET + 18] == 32);
    CHECK(fake_us - before >= RDCU_DISK_MS * 1000UL && fake_us - before < (RDCU_DISK_MS + 1000) * 1000UL);
    s->delay = 3;
    fake_run_ms(60000);
    CHECK(s->commands == n + 2);
    CHECK(cd_long(0, 0, 0, 16, 2, 0, BUFFER) == 0x0100);
}

/* Two drives of one make in the other order, each back at the unit DOS had it as. */
static void cd_units(void)
{
    cds[1].arrives = rdcv_ms() + 100;
    cds[0].arrives = rdcv_ms() + 900;
    CHECK(cd_changed(0, 1) == 0xFF && rdcv_ms() < 800);
    CHECK(cd_long(0, 1, 0, 16, 1, 0, BUFFER) == 0x0100 && cd_same(0, &cds[1], 2, 16, 1, 0, BUFFER));
    CHECK(cd_changed(0, 0) == 0xFF);
    CHECK(cd_long(0, 0, 0, 16, 1, 0, BUFFER) == 0x0100 && cd_same(0, &cds[0], 1, 16, 1, 0, BUFFER));
}

/* A drive DOS did not have comes first: unit 0 waits for its own. */
static void cd_stranger(void)
{
    cds[1].arrives = rdcv_ms() + 100;
    cds[0].arrives = rdcv_ms() + 900;
    CHECK(cd_changed(0, 0) == 0xFF && cd_changed(0, 0) == 1);
    CHECK(cd_long(0, 0, 0, 16, 1, 0, BUFFER) == 0x0100 && cd_same(0, &cds[0], 1, 16, 1, 0, BUFFER));
    fake_run_ms(100);
    CHECK(cd_changed(0, 1) == 0xFF);
    CHECK(cd_long(0, 1, 0, 16, 1, 0, BUFFER) == 0x0100 && cd_same(0, &cds[1], 2, 16, 1, 0, BUFFER));
}

static void cd_missed(void)
{
    u32 before = fake_us;

    CHECK(cd_long(0, 0, 0, 16, 1, 0, BUFFER) == 0x8102);
    CHECK(fake_us - before >= 2000000UL && fake_us - before < 3000000UL);
    cds[0].arrives = rdcv_ms() + 1;
    fake_run_ms(300);
    CHECK(cd_changed(0, 0) == 0xFF && cd_long(0, 0, 0, 16, 1, 0, BUFFER) == 0x0100);
}

static void cd_nested_read(void)
{
    u32 saved[16];
    unsigned char packet[32];

    memcpy(saved, client, sizeof(saved));
    memcpy(packet, v86[0] + PACKET, sizeof(packet));
    nested_status = cd_long(1, 0, 0, 700, 1, 0, BUFFER);
    memcpy(client, saved, sizeof(saved));
    memcpy(v86[0] + PACKET, packet, sizeof(packet));
}

/* A disk's and a drive's requests have the one buffer in turn. */
static void cd_beside_a_disk(void)
{
    sticks[0].arrives = rdcv_ms() + 100;
    cds[0].arrives = rdcv_ms() + 100;
    CHECK(cd_changed(0, 0) == 0xFF);
    CHECK(dos(0, 4, 0, 9, 2, BUFFER) == 0x0100 && !memcmp(v86[0] + BUFFER, sticks[0].image + (START + 9) * 512, 1024));
    copy_hook = cd_nested_read;
    CHECK(cd_long(0, 0, 0, 16, 40, 0, BUFFER) == 0x0100 && nested_status == 0x8102);
    CHECK(cd_same(0, &cds[0], 1, 16, 40, 0, BUFFER));
    fill(0, BUFFER, 1024, 50);
    copy_hook = cd_nested_read;
    CHECK(dos(0, 8, 0, 600, 2, BUFFER) == 0x0100 && nested_status == 0x8102);
    told(0, 0, START + 600, 2, BUFFER);
    cd_nested_read();
    CHECK(nested_status == 0x0100 && cd_same(1, &cds[0], 1, 700, 1, 0, BUFFER) && same_images());
}

static void cd_scenario(void)
{
    unsigned n;

    if (is("cd-reads")) cd_reads();
    else if (is("cd-audio")) cd_audio();
    else if (is("cd-refusals")) cd_refusals();
    else if (is("cd-change")) cd_change();
    else if (is("cd-lost-answer")) cd_lost_answer();
    else if (is("cd-hung")) cd_hung();
    else if (is("cd-units")) cd_units();
    else if (is("cd-stranger")) cd_stranger();
    else if (is("cd-missed")) cd_missed();
    else if (is("cd-beside-a-disk")) cd_beside_a_disk();
    else CHECK(!"no such scenario");
    leave_windows(1);
    /* the entry a resident stub still had */
    n = cds[0].commands;
    CHECK(cd_long(0, 0, 0, 16, 1, 0, BUFFER) == 0x8102 && cds[0].commands == n);
    CHECK(critical == 0);
}
