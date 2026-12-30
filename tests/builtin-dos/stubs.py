# SPDX-License-Identifier: GPL-2.0-or-later
"""The keyboard controller's calls and the timer chip's waits for the fixtures here, which run
pieces of RDCULAP.SYS as 32-bit host code. Each call answers as if nothing were wrong; the
calls themselves are tested by tests/builtin/lapkbc.py."""

import re


# callcore's
ENTRY = """
section .text
kbw_enter:
kbw_leave:
kbk_standdown:
unreached:
        ret
section .data
kb_give_up db 0
missing db 0
"""

# do_init's
INIT = """
section .text
kbi_start:
kbi_end:
kbk_close:
kb_open:
kb_take:
        clc
        ret
clk_init:
ky_start:                       ; the keys (rdculapz.inc) are keys.py's
serial_keep:                    ; no /SERIAL: the driver's end stays
        ret
section .data
hdr_end dw 3000h                ; resident_end of the fixtures
srb_vec dd 0
srb dd 0
p_serial dd 0
ky_on db 0
ky_block db 0
p_kyon dd 0
p_ky dd 0
irq0_n dd 0
p_irq0 dd 0
p_kbk dd 0
p_irq12 dd 0
p_giveup dd 0
kbk_shared times 5 db 0
irq12_found db 0
hdr times 22 db 0             ; the device header with the far entry's address (LP01)
hdr_entry dw 0, 0
usb_first db 0
msg_order equ 2
kb_give_up db 0
port_opened db 0
kb_ae db 0
keep_watch db 0
"""

# the resident pieces routes.py runs: the queue's write through that fixture's controller
ROUTES = """
section .data
srb_vec dd 0
srb dd 0
section .text
kbw_tick:
kbw_taken:
kbk_close:
restart:
int19:
say_owed:
win_ended:                              ; tests/builtin/joint.py runs it
        ret
ws_psp dw 0
ws_none db 0
kbw_pass:
        clc
        ret
kbw_irq12:
        push eax
        mov al, 1
        or al, al               ; CF=0, ZF=0: the loader's own reader
        pop eax
        ret
kb_open:
        clc
        ret
; one input clock of the fixture's time is one millisecond to the loader: 50 a reading
clk_begin:
        add dword [ticks], 50
        xor edx, edx
        ret
clk_step:
        add dword [ticks], 50
        add edx, 50 * 1193
        ret
kbk_write:
        push eax
        push ecx
        xchg al, ah
        call write_command
        mov ecx, 4000
.wait:  call read_status
        test al, 02h
        loopnz .wait
        jnz .cut
        pop ecx
        mov eax, [esp]
        call write_data
        pop eax
        clc
        ret
.cut:   pop ecx
        pop eax
        stc
        ret
; the proof of the way of IRQ 12 (rdculapq.inc): nothing is proved here, and nothing asked
cp_known:
        stc
        ret
cp_byte:
        clc
        ret
cp_publish:
        xor al, al
cp_tick:
cp_after:
cp_settle:
cp_prove:
        ret
cp_deliver:
        jmp aux_deliver
; beside RDCUDOS.SYS (rdculapx.inc): not joined
ux_tick:
ux_irq:
ux_status:
        ret
CBF_PEER33 equ 04h
UX_COMMITTED equ 1
section .data
ux_seg dw 0FFFFh
ux_dos dw 0FFFFh
ux_seg15 dw 0FFFFh
ux_state db 0
ux_held db 0
ux_synth db 0
cp_left db 0
cp_way db 0
in_irq12 db 0
cp_had db 0
kbk_shared times 5 db 0
old19 dd 0
irq0_n dd 0
irq12_found db 0
kb_give_up db 0
ws_had_pad db 0
ws_closed db 0
ws_i2c db 0
CBF_I2CKBD equ 08h
apm_left db 0
apm_tick db 0
say_off db 0
ky_on db 0
ky_res db 0
ky_block db 0
"""



def places(text):
    """Without an I2C keyboard: the places INIT fills for one stay empty (tests/builtin-dos/keys.py)."""
    text, n = re.subn(r"        KY_PLACE \.\.@\w+", "        times 3 nop", text.replace(".nodel: KY_PLACE", ".nodel:\n        KY_PLACE"))
    assert n == 7, n
    return text


def controller_left_out(text):
    """The loader's text without its lines for the controller's part in do_init: /NOKBC,
    /NOPS2 and /NOTP keep the controller untouched there, which these fixtures do not run."""
    text, n = re.subn(r"        test dword \[cb\+CB_OPTS\], OPT_NOKBC\n        jnz (\.\w+)\n"
                      r"        test word \[cb\+PLAT_CB_OPTS2\], OPT2_NOPS2 \| OPT2_NOTP\n        jnz \1\n"
                      r"(        call \w+\n        jc init_fail\n)\1:\n", "", text)
    assert n in (1, 2), n           # routes.py takes one of the two parts
    return text


def core_text(core):
    """rdculapd.c for routes.py: the loader's three bytes stand in the image's own data."""
    for field, name in (("[2]", "irq0_n = (volatile u32 *)"), ("[4]", "irq12_found = (const volatile u8 *)"),
                        ("[5]", "kb_give_up = (volatile u8 *)")):
        line = name + "((const u32 *)(p + 1))" + field + ";"
        assert core.count(line) == 1, line
        core = core.replace(line, name + "&fixture_loader;")
    # the fixtures that start at a later entry than INIT find them set as well
    for decl in ("static volatile u32 *irq0_n;", "static const volatile u8 *irq12_found;",
                 "static volatile u8 *kb_give_up;"):
        assert core.count(decl) == 1, decl
        core = core.replace(decl, decl[:-1] + " = (void *)&fixture_loader;")
    return "static unsigned long fixture_loader;\n" + core


# after rdculapd.c: the clock and the controller's calls
CORE = """
void core_yield(void) { }
u32 rdcu_pit_init(volatile u32 *n) { (void)n; return 0; }
void rdcu_pit_enter(void) { }
void rdcu_pit_leave(void) { }
u32 rdcu_pit_ms(void) { static u32 ms; return ms += 1; }
void rdcu_pit_stall(u32 us) { (void)us; }
void kbk_core_init(u32 shared_lin) { (void)shared_lin; }
int kbk_may_take(void) { return 1; }
void kbk_taken(void) { }
int kbk_stood_down(void) { return 0; }
void kbk_pad_silent(void) { }
void keys_init(volatile struct ky_state *s, volatile struct ky_block *b, int asked, int nokbc,
               volatile struct rdch_peer_block *p)
{ (void)s; (void)b; (void)asked; (void)nokbc; (void)p; }
void keys_poll(void) { }
void keys_up(void) { }
void keys_leave(void) { }
void rdchring_keys(const volatile struct rdch_plat_link *l) { (void)l; }
"""

# the serial touch screen (rdculapu.c): none, tested by tests/builtin-i2c/serial.c
SERIAL = """
void lap_serial_init(volatile struct rdculap_ser *b, const char *o, volatile unsigned char *s,
                     volatile unsigned short *q, unsigned d) { (void)b; (void)o; (void)s; (void)q; (void)d; }
void lap_serial_poll(void) { }
void lap_serial_release(void) { }
void lap_serial_again(void) { }
"""
