/* nvtest.c - the DOS driver's NVMe core (src/nvme/rdcunvc.c, rdcunvs.c and
   the structure checks of rdcunvme.h) on the controller model of nvmodel.c
   (design record 0052, section 15).

   Written new in rdc-usb-dos; test code, not a driver of this project. Each
   case builds a model, attaches and starts the core on it and checks what
   section 3 and sections 8 to 11 say; a failed check prints FAILED and the
   run exits 1. tests/nvme/nvalter.py's altered copies of the core must each
   fail here. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "nvmodel.h"

static unsigned checks, failures;
static struct nvm M;
static struct rdcunv_ctl C;
static struct rdcunv_mem MEM;

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAILED: %s\n", what);
    }
}

static void fresh(void)
{
    int i;

    for (i = 0; i < M.nns; i++) free(M.ns[i].data);
    nvm_init(&M);
    nvm_mem(&M, &MEM);
}

static int up(void)
{
    int rc = rdcunv_attach(&C, &nvm_svc, &M, M.barlen, &MEM);

    if (rc != RDCUNV_OK) return rc;
    return rdcunv_start(&C);
}

static struct rdcunv_ns ns_of(int i)
{
    struct rdcunv_ns n;

    memset(&n, 0, sizeof(n));
    rdcunv_ns_get(&C, i, &n);
    return n;
}

static void fill(u32 bytes, u8 seed)
{
    u32 i;

    for (i = 0; i < bytes; i++) ((u8 *)MEM.bounce)[i] = (u8)(seed + i * 7);
}

static int same(u32 bytes, u8 seed)
{
    u32 i;

    for (i = 0; i < bytes; i++)
        if (((u8 *)MEM.bounce)[i] != (u8)(seed + i * 7)) return 0;
    return 1;
}

static void t_start(void)
{
    char mn[41], sn[21];
    struct rdcunv_ns n;

    fresh();
    nvm_add_ns(&M, 1, 9);
    M.rdy_delay_ms = 40;            /* past one call's budget: the stack parks */
    check(up() == RDCUNV_OK, "start: a controller of one namespace starts");
    check(rdcunv_ns_count(&C) == 1, "start: one namespace");
    n = ns_of(0);
    check(n.served && n.ssize == 512 && n.sectors == NVM_DISK_SECTORS && n.nsid == 1, "start: the namespace's size");
    check(n.key != 0 && n.key2 != 0, "start: the identity keys");
    rdcunv_ids(&C, mn, sn);
    check(strcmp(mn, "Model NVMe Disk") == 0 && strcmp(sn, "SN0001") == 0, "start: model and serial trimmed");
    check(M.intms == 0xFFFFFFFFUL, "start: INTMS all ones (polling only)");
    check(M.cdw11_create_cq == NVME_QUEUE_PHYS_CONTIG, "start: the I/O completion queue with IEN clear");
    check(M.parks > 0, "start: a long ready wait parks the stack");
    check((M.cc & 0x00FFC781UL) == (NVME_CC_IOSQES | NVME_CC_IOCQES | NVME_CC_ENABLE), "start: CC's fields");
    check(M.aqa == ((15UL << 16) | 15), "start: the admin queue at 16 entries");
    check(rdcunv_max_sectors(&C, 512) == 128, "start: MDTS 5 gives the 64 KB bounce's 128 sectors");
    check(rdcunv_ready(&C), "start: ready");
    check(rdcunv_ctl_size() == sizeof(struct rdcunv_ctl), "the state's size");
}

static void t_rw(void)
{
    fresh();
    nvm_add_ns(&M, 1, 9);
    check(up() == RDCUNV_OK, "rw: start");
    fill(4096, 1);
    check(rdcunv_rw(&C, 1, 10, 8, 1) == RDCUNV_OK && M.prp1 == 1, "rw: one page, PRP2 unused");
    fill(8192, 2);
    check(rdcunv_rw(&C, 1, 20, 16, 1) == RDCUNV_OK && M.prp2 == 1, "rw: two pages, PRP2 the second");
    fill(65536, 3);
    check(rdcunv_rw(&C, 1, 100, 128, 1) == RDCUNV_OK && M.prplist == 1, "rw: 16 pages, PRP2 a list");
    {
        u32 i, ok = 1;
        for (i = 0; i < 65536; i++) ok &= M.ns[0].data[100 * 512 + i] == (u8)(3 + i * 7);
        check(ok, "rw: the 16 pages' data on the medium");
        for (i = 0, ok = 1; i < 8192; i++) ok &= M.ns[0].data[20 * 512 + i] == (u8)(2 + i * 7);
        check(ok, "rw: the two pages' data on the medium");
    }
    fill(512, 4);
    check(rdcunv_rw(&C, 1, 300, 1, 1) == RDCUNV_OK, "rw: one sector");
    memset(MEM.bounce, 0, 65536);
    check(rdcunv_rw(&C, 1, 100, 128, 0) == RDCUNV_OK && same(65536, 3), "rw: the 16 pages read back");
    memset(MEM.bounce, 0, 8192);
    check(rdcunv_rw(&C, 1, 20, 16, 0) == RDCUNV_OK && same(8192, 2), "rw: the two pages read back");
    memset(MEM.bounce, 0, 4096);
    check(rdcunv_rw(&C, 1, 10, 8, 0) == RDCUNV_OK && same(4096, 1), "rw: the page read back");
    check(M.prp_bad == 0, "rw: every PRP entry by the rules");
    M.bogus_next = 1;
    check(rdcunv_rw(&C, 1, 10, 8, 0) == RDCUNV_OK && same(4096, 1), "rw: a completion of another identifier passed over");
    check(rdcunv_rw(&C, 1, 0, 129, 0) == RDCUNV_E_IO, "rw: past the limit refused");
    check(rdcunv_rw(&C, 1, NVM_DISK_SECTORS - 1, 2, 0) == RDCUNV_E_IO, "rw: past the end refused");
    check(rdcunv_rw(&C, 2, 0, 1, 0) == RDCUNV_E_IO, "rw: a namespace not served refused");
    check(rdcunv_flush(&C, 1) == RDCUNV_OK && M.flushes == 1, "flush: sent where VWC says a cache");
    M.fail_flush = 1;
    check(rdcunv_flush(&C, 1) == RDCUNV_E_IO, "flush: its failure returned");
    fresh();
    nvm_add_ns(&M, 1, 12);
    M.vwc = 0;
    check(up() == RDCUNV_OK, "rw 4K: start");
    check(rdcunv_max_sectors(&C, 4096) == 16, "rw 4K: 16 sectors");
    fill(4096 * 3, 9);
    check(rdcunv_rw(&C, 1, 5, 3, 1) == RDCUNV_OK && M.prplist == 1, "rw 4K: three pages by a list");
    check(rdcunv_flush(&C, 1) == RDCUNV_OK && M.flushes == 0, "flush: none without a cache");
}

static void t_limits(void)
{
    fresh();
    nvm_add_ns(&M, 1, 9);
    M.mdts = 0;
    check(up() == RDCUNV_OK && rdcunv_max_sectors(&C, 512) == 128, "MDTS 0: the bounce's limit");
    fresh();
    nvm_add_ns(&M, 1, 9);
    M.mdts = 1;
    check(up() == RDCUNV_OK && rdcunv_max_sectors(&C, 512) == 16, "MDTS 1: 8 KB");
    fill(8192, 5);
    check(rdcunv_rw(&C, 1, 0, 16, 1) == RDCUNV_OK && rdcunv_rw(&C, 1, 0, 17, 1) == RDCUNV_E_IO, "MDTS 1: held");
    fresh();
    nvm_add_ns(&M, 1, 9);
    M.mpsmin = 1;
    check(up() == RDCUNV_E_UNSUP, "MPSMIN above 4 KB: not served");
    fresh();
    nvm_add_ns(&M, 1, 9);
    M.css = 0;
    check(up() == RDCUNV_E_UNSUP, "no NVM command set: not served");
    fresh();
    nvm_add_ns(&M, 1, 9);
    M.dstrd = 2;
    M.barlen = 0x1000 + 3 * 16 + 3;
    check(up() == RDCUNV_E_UNSUP, "a window too small for the doorbells: not served");
    fresh();
    nvm_add_ns(&M, 1, 9);
    M.dstrd = 2;
    M.barlen = 0x1000 + 3 * 16 + 4;
    check(up() == RDCUNV_OK, "a window just large enough: served");
    fill(512, 1);
    check(rdcunv_rw(&C, 1, 0, 1, 1) == RDCUNV_OK, "a doorbell stride of 16 bytes");
    fresh();
    nvm_add_ns(&M, 1, 9);
    M.mqes = 1;
    check(up() == RDCUNV_OK && M.aqa == ((1UL << 16) | 1), "MQES 1: two entries");
    fill(512, 1);
    check(rdcunv_rw(&C, 1, 0, 1, 1) == RDCUNV_OK && rdcunv_rw(&C, 1, 1, 1, 1) == RDCUNV_OK &&
          rdcunv_rw(&C, 1, 2, 1, 0) == RDCUNV_OK, "MQES 1: the queue wraps");
    fresh();
    nvm_add_ns(&M, 1, 9);
    M.mqes = 11;
    check(up() == RDCUNV_OK && M.aqa == ((7UL << 16) | 7), "MQES 11: eight entries, a power of two");
    {
        int i, ok = 1;
        for (i = 0; i < 40; i++) ok &= rdcunv_rw(&C, 1, (u32)i, 1, 0) == RDCUNV_OK;
        check(ok && M.cq_overflow == 0, "MQES 11: forty commands through the phase changes");
    }
    fresh();
    nvm_add_ns(&M, 1, 9);
    M.fail_create_sq = 1;
    check(up() == RDCUNV_E_IO && !rdcunv_ready(&C), "a refused submission queue ends the start");
}

static void t_ready(void)
{
    fresh();
    nvm_add_ns(&M, 1, 9);
    M.to = 0;
    M.rdy_delay_ms = 450;
    check(up() == RDCUNV_OK, "CAP.TO 0 taken as 500 ms: 450 ms is in time");
    fresh();
    nvm_add_ns(&M, 1, 9);
    M.to = 0;
    M.rdy_delay_ms = 650;
    check(up() == RDCUNV_E_TIMEOUT, "CAP.TO 0 taken as 500 ms: 650 ms is late");
    fresh();
    nvm_add_ns(&M, 1, 9);
    M.to = 1;
    M.crwms = 1;
    M.crwmt = 4;
    M.rdy_delay_ms = 1500;
    check(up() == RDCUNV_OK, "CAP.CRWMS: the enable waited within CRWMT");
    fresh();
    nvm_add_ns(&M, 1, 9);
    M.cfs_on_cmd = 0x101 + NVME_ADMIN_IDENTIFY;
    check(up() == RDCUNV_E_FATAL, "CSTS.CFS during a command: fatal");
    fresh();
    nvm_add_ns(&M, 1, 9);
    M.cfs_on_enable = 1;
    check(up() == RDCUNV_E_FATAL, "CSTS.CFS at the enable: fatal");
    fresh();
    nvm_add_ns(&M, 1, 9);
    M.stall_admin = 1;
    check(up() == RDCUNV_E_TIMEOUT && M.now_ms <= NVMEWIN_ADMIN_TIMEOUT_MS + 100, "an admin command that never completes: the start gives up");
    fresh();
    nvm_add_ns(&M, 1, 9);
    M.gone = 1;
    check(up() == RDCUNV_E_GONE, "all ones: gone");
    fresh();
    nvm_add_ns(&M, 1, 9);
    check(up() == RDCUNV_OK, "gone later: start");
    M.gone = 1;
    check(rdcunv_rw(&C, 1, 0, 1, 0) == RDCUNV_E_GONE, "gone later: a read returns gone");
    check(!rdcunv_ready(&C), "gone later: not ready");
    rdcunv_fence_now(&C);
    {
        int out;
        check(rdcunv_stop(&C, 3000, &out) == RDCUNV_E_GONE && out == RDCUNV_OUT_GONE, "gone later: the stop's outcome");
    }
    check(M.writes_after_gone == 0, "gone: nothing written to a controller that has gone");
}

static void t_namespaces(void)
{
    struct rdcunv_ns n;
    int i, served = 0;

    fresh();
    nvm_add_ns(&M, 1, 9);
    nvm_add_ns(&M, 2, 9);
    M.ns[1].ms = 8;
    nvm_add_ns(&M, 3, 9);
    M.ns[2].dps = 1;
    nvm_add_ns(&M, 4, 9);
    M.ns[3].flbas = 0x20;
    M.ns[3].nlbaf = 63;
    nvm_add_ns(&M, 5, 13);
    nvm_add_ns(&M, 6, 11);
    check(up() == RDCUNV_OK, "namespaces: start");
    check(rdcunv_ns_count(&C) == 6, "namespaces: six kept");
    check(ns_of(1).reason == RDCUNV_NS_META && !ns_of(1).served, "namespaces: metadata not served");
    check(ns_of(2).reason == RDCUNV_NS_PI, "namespaces: protection information not served");
    check(ns_of(3).reason == RDCUNV_NS_FLBAS, "namespaces: an extended format index not served");
    check(ns_of(4).reason == RDCUNV_NS_SSIZE, "namespaces: 8 KB sectors not served");
    check(ns_of(5).served && ns_of(5).ssize == 2048, "namespaces: 2 KB sectors served");
    fresh();
    for (i = 1; i <= 6; i++) nvm_add_ns(&M, (u32)i, 9);
    check(up() == RDCUNV_OK, "namespaces: six of one format");
    for (i = 0; i < rdcunv_ns_count(&C); i++) served += ns_of(i).served;
    check(served == 4 && ns_of(4).reason == RDCUNV_NS_LIMIT, "namespaces: at most four served");
    check(ns_of(0).key != ns_of(1).key, "namespaces: identities differ");
    fresh();
    nvm_add_ns(&M, 1, 9);
    nvm_add_ns(&M, 3, 9);
    memset(M.ns[1].nguid, 0, 16);
    M.ns[1].eui[0] = 1;
    M.vs = 0x00010000;
    check(up() == RDCUNV_OK, "NVMe 1.0: NSID 1 to NN");
    check(rdcunv_ns_count(&C) == 2 && ns_of(1).nsid == 3, "NVMe 1.0: the inactive NSID 2 passed over");
    fresh();
    nvm_add_ns(&M, 1, 9);
    nvm_add_ns(&M, 2, 9);
    nvm_add_ns(&M, 3, 9);
    M.ns[0].nsattr = 1;
    M.nwpc = 1;
    M.ns[1].wps = 1;
    check(up() == RDCUNV_OK, "write protection: start");
    check(ns_of(0).wprot == 0, "write protection: the feature's state wins over NSATTR");
    check(ns_of(1).wprot == 1, "write protection: the feature's state read");
    {
        u32 n0 = M.io_cmds;
        check(rdcunv_rw(&C, 2, 0, 1, 1) == RDCUNV_E_WPROT && M.io_cmds == n0, "write protection: a write refused, not sent");
    }
    M.ns[2].wps = 1;
    check(rdcunv_rw(&C, 3, 0, 1, 1) == RDCUNV_E_WPROT, "write protection: the status of a write returned");
    n = ns_of(2);
    check(n.wprot == 1, "write protection: the status sets wprot");
    fresh();
    nvm_add_ns(&M, 1, 9);
    M.ns[0].nsattr = 1;
    M.nwpc = 1;
    M.fail_wp_feature = 1;
    check(up() == RDCUNV_OK && ns_of(0).wprot == 1, "write protection: NSATTR kept where the feature fails");
    fresh();
    nvm_add_ns(&M, 1, 9);
    nvm_add_ns(&M, 2, 9);
    M.ns[0].nsattr = 1;
    M.nwpc = 1;
    M.fail_wp_feature = 2;
    check(up() == RDCUNV_OK && ns_of(0).wprot == 1 && ns_of(1).served, "write protection: a query that hangs: served without it");
}

static void t_hang(void)
{
    u32 k;

    fresh();
    nvm_add_ns(&M, 1, 9);
    check(up() == RDCUNV_OK, "hang: start");
    k = ns_of(0).key;
    M.lose_next = 1;
    check(rdcunv_rw(&C, 1, 0, 1, 0) == RDCUNV_E_TIMEOUT, "hang: a lost completion times out");
    check(M.now_ms >= RDCUNV_IO_TIMEOUT_MS && M.now_ms <= RDCUNV_IO_TIMEOUT_MS + 100, "hang: given up at the I/O timeout");
    check(rdcunv_rw(&C, 1, 0, 1, 0) == RDCUNV_E_IO, "hang: nothing more before the reset");
    check(rdcunv_hang(&C) == RDCUNV_OK, "hang: the first allows a reset");
    check(rdcunv_reset(&C) == RDCUNV_OK, "hang: the reset finds the same disk");
    check(ns_of(0).key == k, "hang: the same identity");
    fill(512, 7);
    check(rdcunv_rw(&C, 1, 0, 1, 1) == RDCUNV_OK, "hang: served after the reset");
    M.now_ms += 1000;
    check(rdcunv_hang(&C) == RDCUNV_E_HANG2, "hang: a second within 60 s refused");
    M.now_ms += 61000;
    check(rdcunv_hang(&C) == RDCUNV_OK, "hang: one after 60 s allowed");
    strcpy(M.sn, "SN0002              ");
    check(rdcunv_reset(&C) == RDCUNV_E_CHANGED, "hang: another controller's SN after the reset");
    check(!rdcunv_ready(&C) && !(M.cc & NVME_CC_ENABLE), "hang: a changed controller left disabled");
    fresh();
    nvm_add_ns(&M, 1, 9);
    check(up() == RDCUNV_OK, "hang size: start");
    M.ns[0].nsze = NVM_DISK_SECTORS / 2;
    check(rdcunv_reset(&C) == RDCUNV_E_CHANGED, "hang: a size changed after the reset");
    fresh();
    nvm_add_ns(&M, 1, 9);
    check(up() == RDCUNV_OK, "hang format: start");
    M.ns[0].flbas = 1;
    M.ns[0].nlbaf = 1;
    M.ns[0].lbads = 12;
    check(rdcunv_reset(&C) == RDCUNV_E_CHANGED, "hang: a format changed after the reset");
    fresh();
    nvm_add_ns(&M, 1, 9);
    check(up() == RDCUNV_OK, "hang 2: start");
    M.ns[0].nguid[3] ^= 1;
    check(rdcunv_reset(&C) == RDCUNV_E_CHANGED, "hang: an NGUID changed after the reset");
    fresh();
    nvm_add_ns(&M, 1, 9);
    check(up() == RDCUNV_OK, "hang model: start");
    M.mn[0] ^= 1;
    check(rdcunv_reset(&C) == RDCUNV_E_CHANGED, "hang: another model with the same SN after the reset");
    fresh();
    nvm_add_ns(&M, 1, 9);
    check(up() == RDCUNV_OK, "hang 3: start");
    M.to = 1;
    M.rdy_delay_ms = 5000;
    check(rdcunv_reset(&C) == RDCUNV_E_FATAL, "hang: a reset that fails");
    M.cfs_on_cmd = 1 + NVME_CMD_READ;
    M.rdy_delay_ms = 1;
    check(rdcunv_reset(&C) == RDCUNV_OK && rdcunv_rw(&C, 1, 0, 1, 0) == RDCUNV_E_FATAL, "hang: CFS in a read");
}

static void t_stop(void)
{
    int out = -1;
    u32 t0;

    fresh();
    nvm_add_ns(&M, 1, 9);
    check(up() == RDCUNV_OK, "stop: start");
    check(rdcunv_stop(&C, 3000, &out) == RDCUNV_OK && out == RDCUNV_OUT_CLEAN, "stop: clean");
    check(rdcunv_disabled(&C) && !(M.cc & NVME_CC_ENABLE) && !(M.csts & NVME_CSTS_RDY), "stop: disabled");
    fresh();
    nvm_add_ns(&M, 1, 9);
    M.shst_delay_ms = 0xFFFFFFFFUL;
    check(up() == RDCUNV_OK, "stop 2: start");
    t0 = M.now_ms;
    check(rdcunv_stop(&C, 3000, &out) == RDCUNV_OK && out == RDCUNV_OUT_NOTCONF, "stop: a shutdown that does not complete");
    check(M.now_ms - t0 <= 3000 + 5, "stop: within its bound");
    check(!(M.cc & NVME_CC_ENABLE) && rdcunv_disabled(&C), "stop: CC.EN still written 0 and RDY read 0");
    fresh();
    nvm_add_ns(&M, 1, 9);
    M.dis_delay_ms = 100000;
    check(up() == RDCUNV_OK, "stop 3: start");
    t0 = M.now_ms;
    check(rdcunv_stop(&C, 3000, &out) == RDCUNV_OK && out == RDCUNV_OUT_NOTCONF, "stop: a disable that does not complete");
    check(M.now_ms - t0 <= 3000 + 5 && !rdcunv_disabled(&C), "stop: not disabled, within its bound");
    fresh();
    nvm_add_ns(&M, 1, 9);
    M.shst_delay_ms = 0xFFFFFFFFUL;
    M.to = 2;
    M.dis_delay_ms = 600;
    check(up() == RDCUNV_OK, "stop 4: start");
    t0 = M.now_ms;
    rdcunv_stop(&C, 3000, &out);
    check(M.now_ms - t0 <= 3000 + 5 && rdcunv_disabled(&C), "stop: the disable keeps its share of the bound");
    fresh();
    nvm_add_ns(&M, 1, 9);
    check(up() == RDCUNV_OK, "fence: start");
    t0 = M.stalls;
    rdcunv_fence_now(&C);
    check(M.stalls == t0 && !(M.last_wr_cc & NVME_CC_ENABLE), "fence: CC.EN 0 written, no wait");
}

static void t_round2(void)
{
    int out = -1, i, k;
    u32 t0;

    /* a host's bound over the commands: a lost completion given up at it */
    fresh();
    nvm_add_ns(&M, 1, 9);
    check(up() == RDCUNV_OK, "deadline: start");
    M.lose_next = 1;
    t0 = M.now_ms;
    rdcunv_deadline(&C, 1500);
    check(rdcunv_flush(&C, 1) == RDCUNV_E_TIMEOUT && M.now_ms - t0 <= 1600, "deadline: a flush given up at the host's bound");
    rdcunv_deadline(&C, 0);
    /* CSTS.CFS at the stop: no shutdown, not confirmed */
    fresh();
    nvm_add_ns(&M, 1, 9);
    check(up() == RDCUNV_OK, "stop CFS: start");
    M.csts |= NVME_CSTS_CFS;
    check(rdcunv_stop(&C, 3000, &out) == RDCUNV_OK && out == RDCUNV_OUT_NOTCONF, "stop: CFS gives not confirmed");
    /* the host's stop asked at each admin command of a start in turn: none given after it */
    for (k = 1; k <= 5; k++) {
        fresh();
        nvm_add_ns(&M, 1, 9);
        nvm_add_ns(&M, 2, 9);
        M.halt_after = (u32)k;
        check(up() == RDCUNV_E_HALT && M.admin_cmds == (u32)k, "halt: no admin command given after the stop is asked");
        check(rdcunv_stop(&C, 3000, &out) == RDCUNV_OK && out == RDCUNV_OUT_CLEAN, "halt: shut down, clean");
    }
    /* the namespaces not served do not crowd out one that is */
    fresh();
    for (i = 1; i <= 8; i++) {
        nvm_add_ns(&M, (u32)i, 9);
        M.ns[i - 1].ms = 8;
    }
    check(up() == RDCUNV_OK, "room: start");
    nvm_add_ns(&M, 9, 9);
    check(up() == RDCUNV_OK, "room: again with a ninth, usable");
    {
        int served = 0;
        for (i = 0; i < rdcunv_ns_count(&C); i++) served += ns_of(i).served;
        check(served == 1, "room: the usable one served past eight not served");
    }
    /* one that can be served past the first 32 identifiers */
    for (k = 0; k < 2; k++) {
        int served = 0;
        fresh();
        for (i = 1; i <= 40; i++) {
            nvm_add_ns(&M, (u32)i, 9);
            M.ns[i - 1].ms = i == 33 || i == 40 ? 0 : 8;
        }
        if (k) M.vs = 0x00010000;
        check(up() == RDCUNV_OK, "a long list: start");
        for (i = 0; i < rdcunv_ns_count(&C); i++) served += ns_of(i).served;
        check(served == 2, k ? "a long list: NSID 33 and 40 served, NVMe 1.0" : "a long list: NSID 33 and 40 served");
    }
    /* a list that does not increase ends */
    fresh();
    for (i = 40; i >= 1; i--) {
        nvm_add_ns(&M, (u32)i, 9);
        M.ns[40 - i].ms = 8;
    }
    check(up() == RDCUNV_OK && rdcunv_ns_count(&C) <= RDCUNV_MAXSEEN, "a list out of order: the rest not read");
    /* a smaller MDTS after a reset */
    fresh();
    nvm_add_ns(&M, 1, 9);
    check(up() == RDCUNV_OK, "mdts reset: start");
    M.mdts = 1;
    check(rdcunv_reset(&C) == RDCUNV_E_CHANGED, "mdts reset: a smaller transfer limit is a change");
    /* what is left of the calling bound: the shutdown gets it less the disable's quarter of the whole */
    fresh();
    nvm_add_ns(&M, 1, 9);
    M.shst_delay_ms = 0xFFFFFFFFUL;
    M.dis_delay_ms = 700;
    check(up() == RDCUNV_OK, "stop_in: start");
    t0 = M.now_ms;
    check(rdcunv_stop_in(&C, 3000, 1000, &out) == RDCUNV_OK && out == RDCUNV_OUT_NOTCONF, "stop_in: not confirmed");
    check(M.now_ms - t0 <= 1005 && rdcunv_disabled(&C), "stop_in: within what is left, the disable's quarter kept");
    /* RTD3E longer than the shutdown's share: confirmed only where SHST reads complete within it */
    fresh();
    nvm_add_ns(&M, 1, 9);
    M.rtd3e_us = 8000000UL;
    check(up() == RDCUNV_OK, "rtd3e: start");
    check(rdcunv_stop(&C, 3000, &out) == RDCUNV_OK && out == RDCUNV_OUT_CLEAN, "rtd3e: an early SHST is clean");
    fresh();
    nvm_add_ns(&M, 1, 9);
    M.rtd3e_us = 8000000UL;
    M.shst_delay_ms = 0xFFFFFFFFUL;
    check(up() == RDCUNV_OK, "rtd3e 2: start");
    t0 = M.now_ms;
    check(rdcunv_stop(&C, 3000, &out) == RDCUNV_OK && out == RDCUNV_OUT_NOTCONF && M.now_ms - t0 <= 3005,
          "rtd3e: waited for its share only, not confirmed");
}

int main(void)
{
    t_start();
    t_rw();
    t_limits();
    t_ready();
    t_namespaces();
    t_hang();
    t_stop();
    t_round2();
    printf("nvtest: %u checks, %u failed\n", checks, failures);
    return failures ? 1 : 0;
}
