/* DOS MCB and sound ring fixtures. The driver routines are included by the runner. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "rdcuapi.h"
#include "rdcuauen.h"

struct rdcu_apish { u32 lol, caller, shell_lo, shell_hi, aud_umb, aud_ems; };
static unsigned char low[0x100000];
static struct rdcu_apish mailbox;
static struct rdcu_apish *sh = &mailbox;

static void *plat_rm(u32 faraddr)
{
    return low + ((faraddr >> 16) << 4) + (faraddr & 0xFFFF);
}

static struct adev fake;
static unsigned closed;

struct adev *adev_get(int dev) { return dev == 0 ? &fake : NULL; }
int aeng_busy(struct adev *a, int dir)
{
    (void)a; (void)dir;
    return 0;
}

int aeng_ctl(u32 n, u32 op, u32 arg)
{
    (void)n;
    (void)arg;
    if (op == RDCU_AC_CLOSE) closed++;
    return RDCU_E_OK;
}

unsigned short rdcu_api_call(struct rdcu_apireq *req, void *buf)
{
    if (req->fn == RDCU_FN_AUD_CTL)
        return (unsigned short)aeng_ctl(req->arg0, req->arg1, req->arg2);
    if (req->fn == RDCU_FN_AUD_OPEN && buf) {
        req->retlen = 1;
        return RDCU_E_OK;
    }
    return RDCU_E_BADFN;
}

static char audio_log[256];
static unsigned audio_logs;

static void rdcu_logf(u32 level, const char *fmt, ...)
{
    va_list ap;
    (void)level;
    va_start(ap, fmt);
    vsnprintf(audio_log, sizeof(audio_log), fmt, ap);
    va_end(ap);
    audio_logs++;
}

#include "audring.inc"

static int failures;

static void check(const char *label, int ok)
{
    if (!ok) {
        puts(label);
        failures++;
    }
}

static void word(unsigned char *p, unsigned n)
{
    p[0] = (unsigned char)n;
    p[1] = (unsigned char)(n >> 8);
}

static void mcb(unsigned at, int sig, unsigned owner, unsigned paras)
{
    unsigned char *p = low + at;
    p[0] = (unsigned char)sig;
    word(p + 1, owner);
    word(p + 3, paras);
}

#define FAR_RING 0x02100000UL

static struct winring *setup(void)
{
    struct winring *ring = plat_rm(FAR_RING);
    memset(low, 0, sizeof(low));
    memset(aud_rings, 0, sizeof(aud_rings));
    aud_rings[0].frame = 4;
    sh->lol = 0x01000002UL;
    sh->caller = 0x02010000UL;
    sh->shell_lo = 0x1800;
    sh->shell_hi = 0x2000;
    sh->aud_umb = sh->aud_ems = 0;
    word(low + 0x413, 640);
    word(low + 0x1000, 0x2000 / 16);
    mcb(0x2000, 'M', 0x201, 14);
    mcb(0x20F0, 'Z', 0x201, 64);
    ring->magic = RDCU_RING_MAGIC;
    ring->size = 256;
    return ring;
}

int main(void)
{
    struct winring *ring;
    struct rdcu_apireq req = { 0 };
    u32 first_handle;

    /* DOS's layout: the last conventional block ends at 9FFF0h, where the
       link MCB covers the adapter area up to the first upper block. It reads
       'Z' while DOS keeps the chains unlinked and 'M' while they are linked. */
    setup();
    mcb(0x20F0, 'M', 0x201, (0x9FFF0 - 0x2100) / 16);
    mcb(0x9FFF0, 'Z', 8, (0xC8000 - 0xA0000) / 16);
    mcb(0xC8000, 'Z', 0xC801, (0xE1000 - 0xC8010) / 16);
    sh->caller = 0xC8010000UL;
    ring = plat_rm(0xD0000000UL);
    ring->magic = RDCU_RING_MAGIC;
    ring->size = 256;
    check("unproven upper chain is refused", !aud_ring_open(0xD0000000UL, &aud_rings[0]));
    sh->aud_umb = 0xC8000UL;
    check("upper ring through the restored UMB link", aud_ring_open(0xD0000000UL, &aud_rings[0]) == ring &&
          aud_ring_check(&aud_rings[0], 0) == ring);
    low[0x9FFF0] = 'M';
    check("upper ring with the chains linked", aud_ring_check(&aud_rings[0], 0) == ring);
    check("adapter area between the chains is refused", !aud_span(0xB0000000UL, RDCU_RING_BYTES));
    memset(aud_rings, 0, sizeof(aud_rings));
    ring = plat_rm(0x20000000UL);
    ring->magic = RDCU_RING_MAGIC;
    ring->size = 256;
    sh->caller = 0x02010000UL;
    check("conventional ring with the upper chain linked", aud_ring_open(0x20000000UL, &aud_rings[0]) == ring);
    memset(aud_rings, 0, sizeof(aud_rings));
    sh->caller = 0xC8010000UL;
    ring = plat_rm(0xD0000000UL);
    sh->aud_ems = 0xD0000UL;
    check("ring inside the EMS page frame is refused", !aud_ring_open(0xD0000000UL, &aud_rings[0]));
    sh->aud_ems = 0;
    check("upper ring reopened", aud_ring_open(0xD0000000UL, &aud_rings[0]) == ring);
    sh->aud_ems = 0xD0000UL;
    check("ring under the EMS page frame closes at service", !aud_ring_check(&aud_rings[0], 0));
    memset(aud_rings, 0, sizeof(aud_rings));
    ring = plat_rm(0xCFFF0000UL);
    ring->magic = RDCU_RING_MAGIC;
    ring->size = 256;
    check("ring crossing into the EMS page frame is refused", !aud_ring_open(0xCFFF0000UL, &aud_rings[0]));
    memset(aud_rings, 0, sizeof(aud_rings));
    ring = plat_rm(0xCFF00000UL);
    ring->magic = RDCU_RING_MAGIC;
    ring->size = 256;
    check("ring data crossing into the EMS page frame is refused",
          !aud_ring_open(0xCFF00000UL, &aud_rings[0]));
    sh->aud_ems = 0;
    check("ring below the absent page frame", aud_ring_open(0xCFF00000UL, &aud_rings[0]) == ring);
    memset(aud_rings, 0, sizeof(aud_rings));
    mcb(0x20F0, 'Z', 0x201, 64);
    check("changed conventional terminator cannot reach a stale upper chain",
          !aud_ring_open(0xD0000000UL, &aud_rings[0]));

    ring = setup();
    aud_rings[0].frame = 6;
    ring->size = 252;
    check("six-byte ring opened at counter zero", aud_ring_open(FAR_RING, &aud_rings[0]) == ring &&
          aud_ring_check(&aud_rings[0], 0) == ring);
    ring = setup();
    check("valid ring held by the request owner", aud_ring_open(FAR_RING, &aud_rings[0]) == ring);
    check("unchanged arena", aud_ring_check(&aud_rings[0], 0) == ring);
    mcb(0x20F0, 'Z', 0, 64);
    check("freed arena", aud_ring_check(&aud_rings[0], 1) == NULL && ring->flags == 0);
    mcb(0x20F0, 'Z', 0x301, 64);
    check("reused by another owner", aud_ring_check(&aud_rings[0], 1) == NULL && ring->flags == 0);
    ring = setup();
    aud_ring_open(FAR_RING, &aud_rings[0]);
    mcb(0x20F0, 'Z', 0, 64);
    mcb(0x20F0, 'Z', 0x201, 64);
    check("same owner and same size between services cannot be distinguished",
          aud_ring_check(&aud_rings[0], 0) == ring);
    mcb(0x20F0, 'Z', 0x201, 2);
    check("shrunk below the ring", aud_ring_check(&aud_rings[0], 1) == NULL &&
          (ring->flags & RDCU_RF_GONE) != 0);
    ring = setup();
    aud_ring_open(FAR_RING, &aud_rings[0]);
    ring->rd = 255;
    ring->wr = 260;
    check("unaligned read cursor", aud_ring_check(&aud_rings[0], 0) == NULL);
    ring->rd = 0;
    ring->wr = 255;
    check("unaligned write cursor", aud_ring_check(&aud_rings[0], 0) == NULL);
    ring->rd = 8;
    ring->wr = 4;
    check("wrapped backlog", aud_ring_check(&aud_rings[0], 0) == NULL);
    ring->rd = 0xFFFFFFFCUL;
    ring->wr = 8;
    check("four-byte frame across the counter wrap", aud_ring_check(&aud_rings[0], 0) == ring);
    ring->rd = 0xFFFFFF00UL;
    ring->wr = 0xFFFFFFF0UL;
    check("four-byte frame nearing the counter wrap stays open", aud_ring_check(&aud_rings[0], 0) == ring);
    /* 2^32 is not a multiple of six: past the wrap the program's counter
       taken modulo the size is no longer on a frame (record 0035, section 3). */
    aud_rings[0].frame = 6;
    aud_rings[0].size = ring->size = 252;
    ring->rd = ring->wr = 0xFFFFFE00UL - 0xFFFFFE00UL % 252;
    check("six-byte frame far from the counter wrap", aud_ring_check(&aud_rings[0], 0) == ring);
    ring->rd = ring->wr = 0xFFFFFFFCUL - 252;
    check("six-byte frame one ring before the counter wrap", aud_ring_check(&aud_rings[0], 0) == ring);
    ring->rd = ring->wr = 0;
    check("six-byte frame at counter zero is serviced", aud_ring_check(&aud_rings[0], 0) == ring);
    ring->wr = 6;
    check("six-byte frame just after counter zero is serviced", aud_ring_check(&aud_rings[0], 0) == ring);
    ring->rd = ring->wr = 0xFFFFFFFCUL;
    check("six-byte frame within a ring of the counter wrap closes", aud_ring_check(&aud_rings[0], 0) == NULL);
    ring->wr = 8;
    check("six-byte frame across the counter wrap is refused", aud_ring_check(&aud_rings[0], 0) == NULL);
    aud_rings[0].frame = 4;
    aud_rings[0].size = ring->size = 256;
    ring->rd = ring->wr = 0;
    ring->size -= 4;
    check("changed data size", aud_ring_check(&aud_rings[0], 1) == NULL &&
          (ring->flags & RDCU_RF_GONE) != 0);
    ring = setup();
    aud_ring_open(FAR_RING, &aud_rings[0]);
    ring->magic = 0;
    check("changed magic", aud_ring_check(&aud_rings[0], 1) == NULL && ring->flags == 0);
    ring = setup();
    aud_ring_open(FAR_RING, &aud_rings[0]);
    mcb(0x2000, 'Z', 0x201, 14);
    check("stale MCB no longer linked", aud_ring_check(&aud_rings[0], 0) == NULL);
    check("above last arena", !aud_ring_open(FAR_RING, &aud_rings[0]));
    setup();
    check("HMA", !aud_ring_open(0xFFFF0100UL, &aud_rings[0]));
    check("segment wrap", !aud_span(0x0101FFF0UL, RDCU_RING_BYTES));
    mcb(0x20F0, 'Z', 0x201, 65535);
    check("arena end outside conventional memory", !aud_ring_open(FAR_RING, &aud_rings[0]));
    mcb(0x20F0, 'X', 0x201, 64);
    check("invalid arena signature", !aud_ring_open(FAR_RING, &aud_rings[0]));
    setup();
    mcb(0x20F0, 'Z', 0x301, 64);
    check("different request owner", !aud_ring_open(FAR_RING, &aud_rings[0]));
    ring = setup();
    req.fn = RDCU_FN_AUD_OPEN;
    req.buf = FAR_RING;
    req.arg2 = 16 | (2 << 8);
    check("open passes a validated ring", aud_serve(&req) == RDCU_E_OK && aud_ring(FAR_RING) == ring);
    first_handle = req.retlen;
    ring->size -= 4;
    req.fn = RDCU_FN_AUD_CTL;
    req.arg0 = first_handle;
    req.arg1 = RDCU_AC_START;
    check("invalidated ring is closed before a control",
          aud_serve(&req) == RDCU_E_BADARG && closed == 1 && aud_ring(FAR_RING) == NULL);
    ring->size += 4;
    ring->flags = 0;
    req.fn = RDCU_FN_AUD_OPEN;
    req.arg0 = 0;
    check("new ring handle", aud_serve(&req) == RDCU_E_OK && req.retlen != first_handle);
    req.fn = RDCU_FN_AUD_CTL;
    req.arg0 = first_handle;
    req.arg1 = RDCU_AC_CLOSE;
    check("stale handle cannot close the replacement", aud_serve(&req) == RDCU_E_BADARG && closed == 1);
    rdcu_audio_quiesce();
    check("handover closes the stream and sets gone", closed == 2 && (ring->flags & RDCU_RF_GONE));
    ring->flags = 0;
    req.fn = RDCU_FN_AUD_OPEN;
    req.arg0 = 0;
    check("open after handover", aud_serve(&req) == RDCU_E_OK);
    req.fn = RDCU_FN_AUD_CTL;
    req.arg0 = req.retlen;
    req.arg1 = RDCU_AC_START;
    fake.gone = 1;
    check("unplugged device returns NODEV and marks its ring",
          aud_serve(&req) == RDCU_E_NODEV && (ring->flags & RDCU_RF_GONE) && aud_ring(FAR_RING) == NULL);
    fake.gone = 0;
    check("a returning device does not revive an old ring", aud_serve(&req) == RDCU_E_NODEV);
    req.arg1 = RDCU_AC_CLOSE;
    check("the application can close its departed stream", aud_serve(&req) == RDCU_E_OK && closed == 3);
    req.fn = RDCU_FN_AUD_OPEN;
    req.arg0 = 0;
    check("open a stream for the timing log", aud_serve(&req) == RDCU_E_OK);
    req.fn = RDCU_FN_AUD_CTL;
    req.arg0 = req.retlen;
    req.arg1 = RDCU_AC_START;
    check("start a stream for the timing log", aud_serve(&req) == RDCU_E_OK);
    audio_logs = 0;
    rdcu_audio_report(200, 200, 2, 2, 200, 2);
    check("equality is within budget", audio_logs == 0);
    rdcu_audio_report(201, 201, 1, 2, 200, 2);
    check("engine overrun logs all figures", audio_logs == 1 &&
          !strcmp(audio_log, "dos: USB audio over budget. Engine pass 201 ticks, maximum 201 ticks. "
                  "Service lateness 1 ms, maximum 2 ms.\n"));
    rdcu_audio_report(202, 202, 2, 2, 200, 2);
    check("engine overrun is reported once", audio_logs == 1);
    rdcu_audio_report(5, 202, 3, 3, 200, 2);
    check("lateness has its own warning", audio_logs == 2 &&
          !strcmp(audio_log, "dos: USB audio over budget. Engine pass 5 ticks, maximum 202 ticks. "
                  "Service lateness 3 ms, maximum 3 ms.\n"));
    rdcu_audio_report(203, 203, 4, 4, 200, 2);
    check("repeated overruns are silent", audio_logs == 2);
    req.arg1 = RDCU_AC_CLOSE;
    check("explicit close logs all figures", aud_serve(&req) == RDCU_E_OK && audio_logs == 3 &&
          !strcmp(audio_log, "dos: USB audio closed. Engine pass 203 ticks, maximum 203 ticks. "
                  "Service lateness 4 ms, maximum 4 ms.\n"));
    req.fn = RDCU_FN_AUD_OPEN;
    req.arg0 = 0;
    check("reuse the stream slot", aud_serve(&req) == RDCU_E_OK);
    req.fn = RDCU_FN_AUD_CTL;
    req.arg0 = req.retlen;
    req.arg1 = RDCU_AC_START;
    check("start the replacement stream", aud_serve(&req) == RDCU_E_OK);
    rdcu_audio_report(201, 203, 3, 4, 200, 2);
    check("coincident overruns share one line on a new stream", audio_logs == 4);
    rdcu_audio_quiesce();
    check("forced close logs once", audio_logs == 5 &&
          !strncmp(audio_log, "dos: USB audio closed.", sizeof("dos: USB audio closed.") - 1));
    rdcu_audio_quiesce();
    check("already closed stream is silent", audio_logs == 5);
    return failures != 0;
}
