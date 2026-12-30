#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""The image's side of the proof of the way of IRQ 12 (design record 0058, section 6):
rdculapd.c's aux_chain and what it calls, as they are, on stand-ins for the controller, the
pad's code and the loader's verdict. Which question is allowed, what becomes of a pad whose
bytes another program keeps, and when it is taken again.

  python3 -B tests/builtin-dos/chain.py OUT        from the repository's root (run-host.sh)

Each altered copy of the source has to fail. Written new in rdc-usb-dos."""

import os
from pathlib import Path
import re
import subprocess
import sys

import stubs

CASES = r"""
static u32 now;
static int may = 1, stood, resets, starts, enables, begins, probes, probe_ok = 1, reset_ok = 1, begin_result;
static u8 fifo[8]; static unsigned have;
static int enable_bad;
static struct { u8 raw[8192]; } block;
static u8 give_up, found12;

u32 rdcu_pit_init(volatile u32 *n) { (void)n; return 0; }
void core_yield(void) { }
void rdcu_pit_enter(void) { }
void rdcu_pit_leave(void) { }
u32 rdcu_pit_ms(void) { return now; }
void rdcu_pit_stall(u32 us) { (void)us; }
void kbk_core_init(u32 lin) { (void)lin; }
int kbk_may_take(void) { return may; }
void kbk_taken(void) { }
int kbk_stood_down(void) { return stood; }
void kbk_pad_silent(void) { }

void (*kbc_stray)(u8 b);
int (*kbc_aux_frame_pending)(void);
void (*kbc_kbd_sink)(const u8 *b, int n);
int kbc_begin(u8 *ccb) { *ccb = 0x47; begins++; return begin_result; }
static int owed, closes, rolled;
int kbc_cleanup_owed(void) { return owed; }
int kbc_retry_rollback(void) { rolled++; return 0; }
int kbc_close_route(u8 target) { (void)target; closes++; return 0; }
int kbc_end_checked(u8 ccb, int irq) { (void)ccb; (void)irq; return 0; }
void kbc_end(u8 ccb, int irq) { (void)ccb; (void)irq; }
int kbc_wait_in(void) { return 0; }
int kbc_write(u8 c, u8 d) { (void)c; (void)d; return 0; }
int aux_cmd(u8 c)
{
    if (c == 0xFF) { resets++; if (reset_ok) { fifo[0] = 0; fifo[1] = 0xAA; have = 2; } }
    if (c == 0xF4) { enables++; return enable_bad; }
    return 0;
}
int kbc_read(int aux, u32 ms) { (void)aux; (void)ms; return have ? fifo[--have] : -1; }
const struct ps2io kbc_io = { aux_cmd, 0, aux_cmd };
int ps2tp_active(void) { return 1; }
int ps2tp_reprogram(const struct ps2io *io) { (void)io; starts++; return 1; }
void ps2tp_tick(void) { }
void ptp_tick(void) { }
int rdchring_baseline(const volatile struct rdch_plat_link *l) { (void)l; return 0; }
void rdchring_poll(const volatile struct rdch_plat_link *l) { (void)l; }

/* One poll of the image 60 ms after the last, with the loader's verdict. */
static void poll(int chain, int live)
{
    now += 60;
    aux_replay()->chain = (u8)chain;
    aux_replay()->routes = (u8)live;
    plat_aux_poll();
    if (aux_reacquire && (s32)(plat_ms() - aux_retry_ms) >= 0) aux_start();
}
static int asked(void) { int a = aux_replay()->ask; aux_replay()->ask = 0; return a; }
static void fresh(void)
{
    memset(&block, 0, sizeof block);
    cb = (void *)&block;
    kb_give_up = &give_up; irq12_found = &found12;
    give_up = 0;
    now += 100000;
    may = 1; stood = 0; begin_result = 0; reset_ok = 1; have = 0;
    resets = starts = enables = begins = closes = rolled = 0;
    chain_lost = chain_fails = chain_was = chain_forced = chain_tries = chain_wait = chain_bios = 0;
    chain_ms = chain_bios_ms = 0;
    aux_state = aux_probed = aux_wastp = 1;
    aux_parked = aux_left = aux_reacquire = aux_dirty = aux_relative = aux_discard = 0;
    aux_rollback_pending = aux_restore_pending = pad_release_pending = 0;
    aux_bioscnt = 0;
    cbx()->mode = 1;
}
static void client(int on)
{
    cbx()->cbfn = on ? 0x07000000 : 0;
    cb->flags = on ? CBF_AUXBIOS : 0;
    cbx()->bioscnt++;
}
#define MUST(what) do { if (!(what)) { printf("chain: line %d: %s\n", __LINE__, #what); return 1; } } while (0)

static int c_question(void)
{
    fresh();
    poll(CHAIN_OK, 1);
    MUST(!asked());
    poll(CHAIN_NEW, 0);
    MUST(asked() && !begins);           /* its own protocol, reporting: yes, and no more than that */
    poll(CHAIN_ASKED, 0);
    MUST(!asked() && !begins);
    client(0);                          /* a program's calls have switched the reports off */
    aux_replay()->off = 1;
    poll(CHAIN_NEW, 0);
    now += 200;
    MUST(!asked());
    poll(CHAIN_NEW, 0);
    MUST(!asked());
    aux_replay()->off = 0;              /* the pad's status asked for: still reporting */
    now += 200;
    poll(CHAIN_NEW, 0);
    MUST(asked());
    client(1);
    poll(CHAIN_NEW, 0);
    MUST(!asked());                     /* its calls go on */
    poll(CHAIN_NEW, 0); poll(CHAIN_NEW, 0); poll(CHAIN_NEW, 0);
    MUST(asked() && !begins);           /* it has enabled the pad: its mouse reports */
    cb->flags |= CBF_WINSTD;            /* its driver may have the interrupt another way */
    poll(CHAIN_NEW, 0);
    MUST(!asked());
    fresh();
    aux_wastp = aux_state = 0;          /* no pad of ours */
    client(1);
    now += 1000;
    poll(CHAIN_NEW, 0); poll(CHAIN_NEW, 0); poll(CHAIN_NEW, 0); poll(CHAIN_NEW, 0);
    MUST(!asked());
    return 0;
}
static int c_lost(void)
{
    fresh();
    poll(CHAIN_LOST, 0);
    MUST(resets == 1 && enables == 1 && !aux_state && !cbx()->mode && !give_up);
    poll(CHAIN_LOST, 0); now += 5000; poll(CHAIN_LOST, 0);
    MUST(resets == 1 && begins == 1 && !starts);        /* left alone */
    poll(CHAIN_NEW, 0);
    MUST(begins == 1 && !chain_forced);
    poll(CHAIN_OK, 1);
    MUST(aux_state && cbx()->mode && probes);           /* the vector is good again: taken */
    poll(CHAIN_LOST, 0);
    MUST(resets == 2 && !aux_state);
    begins = 0;
    poll(CHAIN_OK, 1); now += 5000; poll(CHAIN_OK, 1);
    MUST(!aux_state && !begins);                        /* the second time: until the next start */
    aux_reacquire = 1; now += 5000; poll(CHAIN_OK, 1);
    MUST(!aux_state && !begins);
    return 0;
}
static int c_lost_beside_a_client(void)
{
    fresh();
    client(1);
    aux_replay()->reset++;
    poll(CHAIN_LOST, 0);                                /* its reset made the pad a mouse */
    MUST(!begins && !resets && !aux_state && !cbx()->mode);
    return 0;
}
static int c_lost_after_a_status_call(void)
{
    fresh();
    client(1);                                          /* no reset: still its own protocol */
    poll(CHAIN_LOST, 0);
    MUST(resets == 1 && !aux_state);
    return 0;
}
static int c_port_given_up(void)
{
    fresh();
    aux_state = 0;
    aux_restore_pending = 1;
    cb->flags = CBF_NOPORT;
    owed = 1;
    aux_retry();
    now += 5000;
    poll(CHAIN_OK, 1);
    now += 5000;
    poll(CHAIN_OK, 1);
    MUST(!aux_restore_pending && !closes && !rolled);   /* nothing written any more */
    mask_out = 0;
    aux_retry();
    now += 5000;
    poll(CHAIN_OK, 1);
    MUST(!mask_out);                                    /* nor the interrupt's mask */
    owed = 0;
    return 0;
}
static int c_mask_a_client_has(void)
{
    fresh();
    aux_state = 0;
    cb->flags = CBF_NOPORT;
    for (found12 = 0; found12 <= 0x10; found12 += 0x10) {    /* open or masked before: a client has it */
        chain_lost = 0;
        mask_out = 0;
        aux_retry();
        now += 5000;
        poll(CHAIN_OK, 1);
        MUST(!mask_out && chain_lost);
    }
    found12 = 0;
    return 0;
}
static int c_button_at_a_change_of_route(void)
{
    struct wincbx *x;
    unsigned at;

    fresh();
    x = cbx();
    output_route = output_first = output_count = m_buttons = m_last_buttons = m_dirty = 0;
    pointer_buttons[RDCH_POINTER_PAD] = 0;
    output_cbgen = aux_replay()->cbgen; output_mbgen = aux_replay()->mbgen;
    cb->flags = CBF_AUXBIOS;
    x->cbfn = 0x07000000;
    pointer_deliver(RDCH_POINTER_PAD, 0, 0, 0, 1, 0);
    MUST(x->phead != x->ptail && (x->pk[x->ptail][0] & 7) == 1);
    x->ptail = x->phead;                                /* the client has it */
    aux_replay()->delivered = 1;
    cb->flags |= CBF_MBOX;                              /* Windows' mouse driver is there */
    aux_replay()->mbgen++;
    at = x->ptail;
    pointer_begin_poll();
    MUST(x->phead == ((at + 1) & (WIN_AUXPK - 1)) && x->pk[at][0] == 0x08);
    MUST(!cb->mb_btn);
    x->ptail = x->phead;
    aux_replay()->delivered = 0;
    cb->mb_flags = 0;
    pointer_deliver(RDCH_POINTER_PAD, 0, 0, 0, 1, 0);   /* held on: the next report says so */
    MUST(cb->mb_btn == 1);
    cb->mb_flags = 0;
    cb->flags &= ~CBF_MBOX;                             /* Windows ends */
    aux_replay()->mbgen++;
    pointer_begin_poll();
    MUST(!cb->mb_btn && x->phead == x->ptail);
    pointer_deliver(RDCH_POINTER_PAD, 0, 0, 0, 0, 0);
    MUST(x->phead == x->ptail);
    output_route = 0;
    output_mbgen = 0;
    return 0;
}
static int c_button_after_a_stand_down(void)
{
    fresh();
    cb->flags = CBF_PEER;                               /* the mailbox's reader is RDCUDOS.SYS */
    pointer_deliver(RDCH_POINTER_PAD, 0, 0, 0, 1, 1);
    ps2_flush();
    MUST(cb->mb_btn == 1 && (cb->mb_flags & RDCH_MB_UNREAD));
    stood = 1;
    ent_poll_call(0);                                   /* the press is not read yet */
    cb->mb_flags &= ~RDCH_MB_UNREAD;
    ent_poll_call(0);
    MUST(!cb->mb_btn && (cb->mb_flags & RDCH_MB_UNREAD));
    fresh();                                            /* another pad's button */
    cb->flags = CBF_PEER;
    pointer_deliver(0, 0, 0, 0, 1, 1);
    ps2_flush();
    MUST(cb->mb_btn == 1);
    stood = 1;
    cb->mb_flags &= ~RDCH_MB_UNREAD;
    ent_poll_call(0);
    ent_poll_call(0);
    MUST(!cb->mb_btn);
    return 0;
}
static int c_lost_and_no_access(void)
{
    fresh();
    may = 0;                                            /* the port is off after a trip */
    poll(CHAIN_LOST, 0);
    MUST(!begins && aux_state && !chain_lost);
    may = 1;
    begin_result = KBC_CCB_AMBIGUOUS;                   /* a key on the wire */
    poll(CHAIN_LOST, 0);
    MUST(begins && aux_state);
    begins = 0;
    poll(CHAIN_LOST, 0);
    MUST(!begins);                                      /* not at every poll */
    for (probes = 0; begins < 10 && probes < 100; probes++) poll(CHAIN_LOST, 0);
    probes = 0;
    MUST(aux_state && !give_up);                        /* keys without an end */
    begin_result = 0;
    poll(CHAIN_LOST, 0); poll(CHAIN_LOST, 0);
    MUST(!aux_state && resets == 1 && !give_up);
    fresh();
    reset_ok = 0;                                       /* a pad that does not come back: port off */
    poll(CHAIN_LOST, 0); now += 1000; poll(CHAIN_LOST, 0); now += 1000; poll(CHAIN_LOST, 0);
    MUST(!aux_state && give_up);
    fresh();
    enable_bad = 1;                                     /* its F4h fails once */
    poll(CHAIN_LOST, 0);
    MUST(aux_state);
    enable_bad = 0; now += 1000;
    poll(CHAIN_LOST, 0);
    MUST(!aux_state && enables == 2 && !give_up);
    return 0;
}
static int c_windows_standard(void)
{
    fresh();
    poll(CHAIN_LOST, 0);
    cb->flags |= CBF_WINSTD;
    begins = 0;
    poll(CHAIN_OK, 1);
    MUST(!begins && !aux_state);                        /* Windows' own driver has it */
    cb->flags &= ~CBF_WINSTD;
    poll(CHAIN_OK, 1);
    MUST(aux_state);
    return 0;
}
int main(void)
{
    return c_question() | c_lost() | c_lost_beside_a_client() | c_lost_and_no_access() | c_windows_standard() |
           c_lost_after_a_status_call() | c_port_given_up() | c_mask_a_client_has() |
           c_button_at_a_change_of_route() | c_button_after_a_stand_down();
}
"""

ALTERED = (
    ("    if (chain_lost) return;\n", "", "taken again while it is lost"),
    ("chain_fails >= CHAIN_FAILS ||", "", "taken again for ever"),
    ("|| std_unread()) return 0;", ") return 0;", "taken from Windows' own driver"),
    ("aux_replay()->routes == 1 || chain_forced", "aux_replay()->routes == 1", "the pad stays in its protocol"),
    ("        chain_forced = 0;\n", "", "the other route is taken for ours later"),
    ("!q->off && ", "", "asked with the pad's reports off"),
    (" && !aux_relative && q->reset == aux_epoch;", " && !aux_dirty && x->bioscnt == aux_bioscnt;", "a status call keeps the pad in its protocol"),
    ("        chain_lost = 1;\n        chain_fails = CHAIN_FAILS;\n", "", "the mask is written over and over"),
    ("    if (silent && reason == AUX_PARK) return AUX_PAD_FAILED;", "", "a silent mouse"),
    ("(cb->flags & CBF_NOPORT) || !kbc", "!kbc", "a debt paid on a port given up"),
    ("        aux_restore_pending = 0;\n        /* IRQ", "        /* IRQ", "a restore kept for ever"),
    ("        chain_lost = 1;\n        chain_fails = CHAIN_FAILS;\n        return;\n", "        irq12_as_found();\n        chain_lost = 1;\n        chain_fails = CHAIN_FAILS;\n        return;\n", "a client's mask is written over"),
    ("        if (!callback_changed) release_client();\n", "", "a button stays down below Windows"),
    ("        m_buttons = level_from_pad = 0;\n", "", "the next reader begins with a button"),
    ("    pointer_release_ring();\n    ps2_flush();\n", "    ps2_flush();\n", "another pad's button stays down"),
    ("    ps2_flush();\n    if (pad_release_pending) release_pad_output();\n", "    if (pad_release_pending) release_pad_output();\n", "the release waits for a poll that has ended"),
    ("plat_ms() - chain_bios_ms >= 150", "1", "asked between a program's calls"),
    ("(aux_wastp && (cb->flags", "((cb->flags", "a plain mouse is asked"),
    ("        if (!kbk_may_take()) return 1;\n        if (chain_wait", "        if (chain_wait", "the port is used after a trip"),
    ("        if (chain_wait && plat_ms() - chain_ms < chain_wait * 100UL) return 1;\n", "", "a transaction at every poll"),
    ("        if (result) *kb_give_up = 1;\n", "", "a pad that stays in its protocol keeps the port"),
    ("        if (cb->flags & CBF_WINSTD) return 0;\n", "", "asked in Windows' standard mode"),
    ("result == KBC_CCB_AMBIGUOUS || ++chain_tries < 3", "++chain_tries < 3", "keys being typed count as failures"),
    ("result == KBC_CCB_AMBIGUOUS ? 1 : result ? 10 : 0", "result != 0 ? 10 : 0", "a key costs a second"),
    ("    if (own || aux_rollback_pending) {\n        if (!kbk", "    if (1) {\n        if (!kbk", "a client's pad is reset"),
    ("    if (was != CHAIN_LOST && chain_fails", "    if (chain_fails", "one handler counts twice"),
)


def build(core, out, name):
    text = stubs.core_text(core.replace("return *(volatile u32 *)0x46C;", "return 0;"))
    mocks = Path("tests/builtin-dos/routes.py").read_text(encoding="ascii")
    mocks = mocks[mocks.index("void cpu_pause(void)"):mocks.index("void fixture_window_start")]
    for taken in ("int ps2tp_prepare(const struct ps2io *io) { (void)io; return 0; }",
                  "int ps2tp_enable(void) { return 0; }"):
        assert mocks.count(taken) == 1, taken
        mocks = mocks.replace(taken, taken.replace("return 0;", "return 1;"))
    mocks, n = re.subn(r"(int ps2tp_probe\(.*?)return 0;", r"extern int fixture_probe(void);\n\1return fixture_probe();", mocks, flags=re.S)
    assert n == 1
    source = out / (name + ".c")
    source.write_text("#define DOS_VECTOR(number) 0UL\n#define DOS_VECTOR_OPCODE(address) 0xCF\n" + text + mocks +
                      "u32 dbg_level;\nint printf(const char *, ...);\nvoid keys_poll(void) { }\n"
                      "void rdchring_keys(const volatile struct rdch_plat_link *l) { (void)l; }\n"
                      "static int mask_out;\nu8 inb(u16 port) { (void)port; return 0; }\nvoid outb(u16 port, u8 v) { (void)v; if (port == 0xA1) mask_out++; }\n" +
                      stubs.SERIAL + CASES + "int fixture_probe(void) { probes++; return probe_ok; }\n", encoding="ascii")
    winhid, platform = Path(os.environ["WINHID"]), Path(os.environ["PLATFORMDIR"])
    folders = ["src/builtin/dos", "src/dos", winhid / "src/include", winhid / "src/core/ps2/dos9x",
               platform / "include", platform / "src/common/winusb9x", platform / "src/host/9x/core",
               platform / "src/host/9x/inc"]
    exe = out / name
    subprocess.run(["gcc", "-m32", "-w", "-D__cdecl=", "-DRDCH_DOS_RESIDENT", "-ffunction-sections", "-fdata-sections",
                    "-Wl,--gc-sections", "-fno-builtin", "-no-pie", "-fno-pie", *sum((["-I", str(f)] for f in folders), []),
                    "-o", exe, source], check=True)
    return subprocess.run([exe], capture_output=True, text=True)


def main():
    out = Path(sys.argv[1])
    core = Path("src/builtin/dos/rdculapd.c").read_text(encoding="ascii")
    run = build(core, out, "chain")
    print(run.stdout, end="")
    failed = run.returncode != 0
    if not failed:
        for n, (old, new, what) in enumerate(ALTERED):
            assert core.count(old) == 1, old
            if not build(core.replace(old, new), out, "chain-%d" % n).returncode:
                print("chain: altered copy not found: " + what)
                failed = True
    print("chain: 10 cases, %d altered copies%s" % (len(ALTERED), ", FAILED" if failed else ""))
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
