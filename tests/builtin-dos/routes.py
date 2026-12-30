# SPDX-License-Identifier: GPL-2.0-or-later
"""Run the resident BIOS and Windows route decisions against host stubs."""

import os as _os
WINHID = _os.environ["WINHID"]
import os
from pathlib import Path
import re
import subprocess
import sys


import stubs


def between(source, start, end):
    begin = source.index(start)
    return source[begin:source.index(end, begin)]


def bios_code(source):
    bios = between(source, "int15:\n", "win30on")
    bios = bios.split("%include", 1)[0]
    bios = bios.replace("push es", "push word [input_es]").replace("        cli", "        nop")
    bios = re.sub(r"\b(pushf|popf|pusha|popa)\b", r"\1w", bios)
    bios = bios.replace("mov bp, sp", "mov ebp, esp").replace("[bp+", "[ebp+")
    bios = bios.replace("lea sp, [esp+6]", "lea esp, [esp+6]")
    bios = bios.replace("call far [old15]", "call old_bios_call")
    bios = bios.replace("jmp far [old15]", "jmp old_bios_chain")
    bios = bios.replace("IRETRES", "ret")
    return bios


def core_fixture(out):
    # Replace the physical BIOS tick address with a fixed host reading.
    # The stubs after it stand in for the clock, so the real INIT entry runs.
    core = Path("src/builtin/dos/rdculapd.c").read_text(encoding="ascii")
    core = core.replace("return *(volatile u32 *)0x46C;", "return 0;")
    core_source = out / "resident-route-core.c"
    core_source.write_text("""
#define DOS_VECTOR(number) 0UL
#define DOS_VECTOR_OPCODE(address) 0xCF
""" + stubs.core_text(core) + stubs.CORE + stubs.SERIAL + """
static u16 pit_count = 0xFFFF;
static unsigned pit_high = 2;
static u32 clock_ticks;
u32 dbg_level;

u8 inb(u16 port)
{
    if (port != 0x40) return 0;
    return pit_high++ ? (u8)(pit_count >> 8) : (u8)pit_count;
}
void outb(u16 port, u8 value)
{
    if (port == 0x43 && value == 0) {
        pit_count -= 1000;
        pit_high = 0;
    }
}
void cpu_pause(void) { }
u32 irq_save(void) { return 0; }
void irq_restore(u32 flags) { (void)flags; }
void rdchring_reseed(void) { }
void hostopt_parse(const char *s) { (void)s; }
int hostopt_has(const char *s, const char *name) { (void)s; (void)name; return 0; }
u8 ps2tp_noscroll;
int ps2tp_enhanced(void) { return 0; }
void pool_init(u32 lin, u32 phys, u32 size) { (void)lin; (void)phys; (void)size; }
void log_init(void) { }
void kprintf(const char *fmt, ...) { (void)fmt; }
void mouse_speed(int *dx, int *dy) { (void)dx; (void)dy; }
int ps2tp_prepare(const struct ps2io *io) { (void)io; return 0; }
int ps2tp_probe(const struct ps2io *io, void (*emit)(int, int, int, int, int))
{
    (void)io;
    (void)emit;
    return 0;
}
int ps2tp_enable(void) { return 0; }
int ps2tp_gate_open(void) { return 1; }
void ps2tp_set_abs(void (*emit)(int, int, int, int, int)) { (void)emit; }
int ps2tp_restore(const struct ps2io *io) { (void)io; return 0; }
void ps2tp_off(void) { }
void ps2tp_carry_buttons(unsigned buttons) { (void)buttons; }
void ps2tp_input_lost(void) { }
void ps2tp_byte(u8 b) { (void)b; }
void ps2tp_byte_at(u8 b, u32 at) { (void)b; (void)at; }
u32 ps2tp_stats(u32 *bad) { *bad = 0; return 0; }
void fixture_window_start(void *block)
{
    cb = block;
    aux_state = 1;
    (void)0;
    cbx()->mode = 1;
}
int fixture_window_mail(unsigned dx)
{
    return cb->mb_dx == dx && !cb->mb_dy && !cb->mb_btn;
}
void fixture_window_latch(void)
{
    cb->mb_flags &= ~RDCH_MB_UNREAD;
    ps2_flush();
}
void fixture_window_irq(void)
{
    plat_aux_irq();
    ps2_flush();
}
/* The driver types no keys for a wheel. These cases follow queued keyboard bytes through
   the routes and the drain, so the fixture queues the arrows itself where the route is live. */
void fixture_deliver_wheel(int delta)
{
    u8 key = delta > 0 ? 0x48 : 0x50;
    int n;

    pointer_deliver(RDCH_POINTER_PAD, 0, 0, delta, 0, 0);
    if (aux_unverified || !aux_live_route() || (cb->wheel_ctl & 1)) return;
    for (n = delta < 0 ? -delta : delta, n = (n > 4 ? 4 : n) * 3; n > 0; n--) {
        kq_put(0xD2, 0xE0);
        kq_put(0xD2, key);
        kq_put(0xD2, 0xE0);
        kq_put(0xD2, (u8)(key | 0x80));
    }
}
""", encoding="ascii")
    return core_source


def main():
    out = Path(sys.argv[1])
    loader = Path(sys.argv[2] if len(sys.argv) > 2 else "src/builtin/dos/rdculap.asm")
    case = sys.argv[3:]
    production = loader.read_text(encoding="ascii")
    source = stubs.places(production).replace("cs:", "")
    bios = bios_code(source)
    platform = Path(os.environ.get("PLATFORMDIR", "../plat-dev"))
    # The client-free platform no longer hooks IRQ 12: build a pass-through stub with the
    # resident's own sharing header.
    shared_irq = between(source, "int74:\n", "int74.entry:")
    shared_irq = re.sub(r"\b(int74|old74)\b", r"platform_\1", shared_irq).replace("retf", "ret")
    shared_irq += "platform_int74.entry:\n        jmp dword [platform_old74]\n"
    if "dw 424Bh" not in shared_irq:
        raise ValueError("resident IRQ 12 sharing header is absent")

    # Build each predecessor into the fixture header so its code stays read-only.
    shared_first = shared_irq.replace("platform_int74", "platform_first_irq")
    shared_first = shared_first.replace("platform_old74", "platform_first_old74")
    shared_first = shared_first.replace("dd 0", "dd fixture_bios_irq")
    shared_irq = shared_first + shared_irq.replace("dd 0", "dd int74")

    init_route = between(source, "check_routes:\n", "; BEGIN HOST CHECKS")
    init_route = (init_route.replace("int 21h", "call get_vector")
                  .replace("mov ax, es", "mov ax, [init_vector_segment]")
                  .replace("mov di, bx", "mov edi, ebx").replace("[es:bx]", "[ebx]"))

    # Keep the INIT publication and FN_INIT handoff in their production order.
    init_core = between(source, "        mov word [p_aux_vector], int74",
                        "        test eax, eax\n        jz .core_started")
    init_core = init_core.replace("        call ring_start", "        nop")
    init_core = init_core.replace("add eax, peer_block", "xor eax, eax")
    init_core = init_core.replace("], cs", "], 23h")
    init_core = init_core.replace("], int74", "], int74 - $$")
    init_core = init_core.replace("], int15", "], int15 - $$")
    params = between(source, "params:\n", "ring_start:\n")
    params = params[:params.index("serial_keep:\n")]     # the serial screen's end of INIT
    params = params.replace("p_cb_lin        dd 0", "p_cb_lin        dd cb")
    control_block = between(source, "cb:             times 2048", "hooks_retained ")
    control_block = control_block.replace("cbx_mode        db 0", "cbx_mode        db 1")
    has_aux_reset = "aq_reset " in control_block
    has_aux_loss = "aq_loss " in control_block
    window_cases = [("Og", "raw queue crosses a second BIOS reset"),
                    ("Om", "raw queue overflow with mailbox release"),
                    ("Ob", "raw queue overflow with BIOS release"),
                    ("OA", "relative-window 1605h accepts with keyboard replay pending"),
                    ("OV", "relative-window 1605h veto preserves pending keyboard replay")]
    has_standard_neutral = "SHUTDOWN_NEUTRAL equ" in source
    if not has_aux_reset:
        # The historical route-mutation runner links this fixture with an
        # older loader. Reserve the new core fields in its mock block.
        control_block += "aq_reset db 0\n dw 0\n dq 0\n times 64 db 0\n"
    cb_offsets = between(source, "CB_MAGIC ", "KQLEN ") + re.search(
        r"^KQLEN .*", source, re.M).group()

    windows = between(source, "int2f:\n", "; timer:").rsplit(";", 1)[0]
    windows = windows.replace("call far [old2f]", "call old_windows_call")
    windows = windows.replace("jmp far [old2f]", "jmp old_windows_chain")
    windows = windows.replace("push cs\n        pop es", "nop")
    windows = windows.replace("peer_block+RDCH_PEER_EVIDENCE_COUNT_OFF", "peer_evidence")
    windows = windows.replace("mov ds, ax", "nop")
    windows = windows.replace("in al, 64h", "call read_status")
    if "keys_first:\n" in windows:         # an older loader has none
        keys = between(windows, "keys_first:\n", "; Ring resume")
        model = re.sub(r"\bcx\b", "ecx", keys)
        model = model.replace("in al, 21h", "mov al, [pic_mask]")
        model = model.replace("in al, 0A1h", "mov al, [slave_mask]").replace("out 0A1h, al", "mov [slave_mask], al")
        model = model.replace("call read_status", "call read_key_status")
        model = model.replace("in al, 20h", "call read_requests").replace("out 20h, al", "nop")
        model = model.replace("        sti\n        nop\n        cli\n", "        call take_key\n")
        windows = windows.replace(keys, model)
    windows = windows.replace("call aux_deliver", "inc byte [deliveries]\n        call aux_deliver")
    windows = windows.replace("        sti", "        mov byte [irq_enabled], 1")
    windows = windows.replace("        cli", "        mov byte [irq_enabled], 0")
    windows = windows.replace("        rdtsc", "        call read_tsc")
    windows = windows.replace("les di, [74h*4]", "mov edi, [aux_vector]")
    windows = windows.replace("cmp di, int74", "cmp edi, int74")
    if "irq12_route:" in windows:
        windows = windows.replace("push ax", "push eax").replace("pop ax", "pop eax")
    windows = windows.replace("push di", "push edi").replace("pop di", "pop edi")
    windows = windows.replace("les di, [es:di+2]", "mov edi, [edi+2]")
    windows = windows.replace("[es:di+6]", "[edi+6]").replace("[es:di]", "[edi]")
    windows = windows.replace("mov dx, es", "call fixture_irq_segment").replace("mov cx, 8\n", "mov ecx, 8\n")
    windows = windows.replace("        int 15h", "        call fixture_int15")
    windows = windows.replace("[15h*4", "[bios_vector")
    windows = windows.replace("mov di, cb", "mov edi, cb").replace("IRETRES", "ret")
    windows = windows.replace("int 10h", "call video").replace("mov si, .wsmessage", "mov esi, .wsmessage").replace("mov si, .wsroutemsg", "mov esi, .wsroutemsg").replace("mov si, .wscoremsg", "mov esi, .wscoremsg").replace("[si]", "[esi]")
    windows = re.sub(r"\biret\b", "ret", windows)

    windows = windows.replace("int 21h", "mov bx, 77h")     # DOS: the program that runs
    windows = windows.replace("les di, [33h*4]", "mov edi, [mouse_vector]")
    windows = windows.replace("mov eax, [33h*4]", "mov eax, [mouse_vector]")
    windows = windows.replace("[33h*4+2]", "[mouse_vector+2]")
    irq = between(source, "int74:\n", "; packets of the core").replace("retf", "ret")
    irq = irq.replace("in al, 64h", "call read_status")
    irq = irq.replace("in al, 60h", "call read_pad")
    irq = irq.replace("out 0A0h, al", "nop").replace("out 20h, al", "nop")
    start = irq.index("        mov [irq_ss], ss")
    end = irq.index("        pushad", start)
    irq = irq[:start] + irq[end:]
    start = irq.index("        mov ss, [irq_ss]")
    end = irq.index("        mov byte [irq_onstk], 0", start)
    irq = irq[:start] + irq[end:]
    irq = irq.replace("push bx\n        xor bh, bh", "push ebx\n        xor ebx, ebx")
    irq = irq.replace(".full:  pop bx", ".full:  pop ebx")
    irq = irq.replace("pushf\n        call far [old74]", "call reentrant_irq")
    irq = irq.replace("[cbx_q+bx]", "[cbx_q+ebx]").replace("[aq_epoch+bx]", "[aq_epoch+ebx]")
    irq = irq.replace("[aq_tsc+bx]", "[aq_tsc+ebx]")
    irq = re.sub(r"^        (in|out) .+$", "        jmp fail", irq, flags=re.M)
    irq = irq.replace("iret", "ret")

    drain = between(source, "kq_drain:\n", "; Track successful")
    drain = drain.replace("        cli", "        nop")
    drain = drain.replace("mov ds, ax", "nop").replace("[33h*4]", "[mouse_vector]")
    drain = drain.replace("les bx, [mouse_vector]", "nop")
    drain = drain.replace("[es:bx]", "[mouse_opcode]")
    drain = drain.replace("in al, 64h", "call read_status")
    drain = drain.replace("in al, 21h", "xor al, al")
    drain = drain.replace("in al, 0A1h", "mov al, [slave_mask]")
    drain = drain.replace("out 64h, al", "call write_command")
    drain = drain.replace("out 60h, al", "call write_data")
    drain = drain.replace("mov cx, 4000", "mov ecx, 4000")
    drain = drain.replace("mov bl, [cb+CB_KQTAIL]", "movzx ebx, byte [cb+CB_KQTAIL]")
    drain = drain.replace("mov bl, [aq_tail]", "movzx ebx, byte [aq_tail]")
    drain = drain.replace("+bx", "+ebx")
    drain = re.sub(r"\b(push|pop) (ax|bx|cx)\b", r"\1 e\2", drain)

    timer = between(source, "int08:\n", "; DOS idle")
    timer = timer.replace("pushf\n        call far [old08]", "nop").replace("iret", "ret")
    timer = timer.replace("call dos_safe", "call timer_dos_safe")
    idle = between(source, "int28:\n", "; BIOS disk calls")
    idle = idle.replace("pushf\n        call far [old28]", "nop")
    idle = idle.replace("mov ds, ax", "nop").replace("[15h*4]", "[bios_vector]")
    idle = idle.replace("        cli", "        nop")
    idle = re.sub(r"\biret\b", "ret", idle)

    poll = between(source, "do_poll:\n", "; keyboard / aux interrupts")
    start = poll.index("        mov [irq_ss], ss")
    end = poll.index("        pushad", start)
    poll = poll[:start] + poll[end:]
    start = poll.index("        mov ss, [irq_ss]")
    end = poll.index("        mov byte [irq_onstk], 0", start)
    poll = poll[:start] + poll[end:]

    aux = between(source, "aux_deliver:\n", "indos_ptr ")
    aux = aux.replace("xor bh, bh\n        mov bl,", "movzx ebx, byte")
    aux = aux.replace("[cbx_pk+bx", "[cbx_pk+ebx").replace("add sp, 8", "add esp, 8")
    aux = aux.replace("call far [cbx_fn]", """
        cmp byte [frame_case], 0
        je .near_callback
        call far [frame_target]
        jmp .callback_done
.near_callback:
        call bios_callback
.callback_done:""")
    aux = aux.replace("        cli", "        mov byte [irq_enabled], 0")
    aux = aux.replace("in al, 0A1h", "mov al, [slave_mask]")
    aux = aux.replace("out 0A1h, al", "mov [slave_mask], al")

    compat = Path("src/builtin/dos/rdculapw.inc").read_text(encoding="ascii")
    compat = between(compat, "%macro WIN30_INT2F", "%endmacro") + "%endmacro\n"
    compat = compat.replace("cs:", "").replace("call far [cs:%1]", "call old_windows_call")
    compat = compat.replace("call far [%1]", "call old_windows_call")
    compat = compat.replace("push cs\n        pop es", "nop").replace("iret", "ret")

    retry = between(source, "ring_idle_retry:\n", "; END RING LINK")
    retry = re.sub(r"        mov \[irq_ss\], ss.*?mov sp, irq_stack_top\n", "", retry, flags=re.S)
    retry = re.sub(r"        mov ss, \[irq_ss\].*?mov sp, \[irq_sp\]\n", "", retry, flags=re.S)
    retry = retry.replace("        cli", "        nop").replace("        sti", "        nop")
    peer = between(source, "peer_capable:\n", "ring_read_ticks:\n")
    peer = peer.replace("int 2Fh", "call fixture_peer_mux")

    fixture = """%define EVENT_RING
bits 32
global _start
extern ent_init, fixture_deliver_wheel, fixture_window_start, fixture_window_irq, fixture_window_mail, fixture_window_latch
section .text
%include "rdculapr.inc"
%include "rdculapp.inc"
""" + between(source, "FN_INIT ", "; END IMAGE CONSTANTS") + """
HID_MX_BX equ 'RD'
HID_MX_CX equ 'CH'
HID_MX_API equ 0100h
PROBE15_AX equ 0C2F0h
CBF_WINSTD equ 20000h
CBF_AUXBIOS equ 800h
CBF_AUXWIN equ 400h
CBF_MBOX equ 1000h
CBF_VXD equ 1
AUX_OWNER_FLAGS equ CBF_VXD | CBF_AUXBIOS | CBF_AUXWIN | CBF_MBOX | CBF_WINSTD
CBF_WHEEL4 equ 100h
OPT_NOVXD equ 40h
""" + re.search(r"^WIN_DOSOFF .*", source, re.M).group() + "\n" + cb_offsets + """

_start:
        cmp dword [esp], 1
        je .existing
        mov eax, [esp+8]
        cmp byte [eax], 'N'
        je standard_neutral
        cmp byte [eax], 'J'
        je w2_handover
        cmp byte [eax], 'T'
        je indos_replay
        cmp byte [eax], 'b'
        je callback_generation
        cmp byte [eax], 'm'
        je mailbox_generation
        cmp byte [eax], 'i'
        je irq_veto
        cmp byte [eax], 'w'
        je irq_wheel
        cmp byte [eax], 'v'
        je foreign_veto
        cmp byte [eax], 'r'
        je resume_retry
        cmp byte [eax], 'E'
        je probe_es
        cmp byte [eax], 'V'
        je same_vector_probe
        cmp byte [eax], 'S'
        je same_vector_probe
        cmp byte [eax], 'K'
        je keyboard_handover
        cmp byte [eax], 'F'
        je callback_frame
        cmp byte [eax], 'O'
        je raw_window
        cmp byte [eax], 'B'
        je callback_pending_irq
        cmp byte [eax], 'H'
        je platform_sharing
        cmp byte [eax], 'P'
        je platform_order
        cmp byte [eax], 'x'
        je vxd_gate
        cmp byte [eax], 'c'
        je broadcast_callback
        cmp byte [eax], 's'
        je mock_delivery
        cmp byte [eax], 'q'
        je refused_replay
        cmp byte [eax], 'd'
        je refused_handover
        cmp byte [eax], 'h'
        je already_handed_over
        cmp byte [eax], 'j'
        je iret_mouse
.existing:
        mov byte [stage], 9
        mov byte [cb+CB_KQTAIL], KQLEN-1
        mov word [cb+CB_KQ+2*(KQLEN-1)], 0D200h
        mov byte [hold_ibf], 1
        clc
        call kq_drain
        jnc fail
        cmp byte [cb+CB_KQTAIL], KQLEN-1
        jne fail
        cmp byte [data_writes], 0
        jne fail
        mov byte [hold_ibf], 0
        mov byte [command_seen], 0
        stc
        call kq_drain
        jc fail
        cmp byte [cb+CB_KQTAIL], 0
        jne fail
        cmp byte [data_writes], 1
        jne fail
        mov byte [stage], 11
        mov byte [cbx_mode], 0
        mov byte [aq_head], 2
        mov byte [aq_bytes], 1
        mov byte [aq_bytes+1], 3
        mov byte [cb+CB_KQHEAD], 1
        mov word [cb+CB_KQ], 0D202h
        mov byte [slave_mask], 10h
        call kq_drain
        cmp word [last_write], 0D202h
        jne fail
        mov byte [slave_mask], 0
        call kq_drain
        cmp word [last_write], 0D301h
        jne fail
        call kq_drain
        cmp word [last_write], 0D303h
        jne fail
        mov byte [stage], 12
        mov byte [aq_head], 3
        mov dword [aux_vector], foreign_isr
        mov byte [slave_mask], 10h
        call kq_drain
        cmp word [last_write], 0D303h
        jne fail
        mov dword [aux_vector], int74
        mov byte [slave_mask], 0
        call kq_drain
        cmp word [last_write], 0D303h
        jne fail
        mov byte [aq_head], 4
        mov dword [mouse_vector], 10000h
        call kq_drain
        cmp byte [aq_tail], 4
        jne fail
        cmp word [last_write], 0D303h
        jne fail
        mov dword [aq_mouse], 10000h
        mov byte [aq_head], 5
        mov byte [mouse_opcode], 90h
        call kq_drain
        cmp byte [aq_tail], 5
        jne fail
        cmp word [last_write], 0D303h
        jne fail
        mov dword [mouse_vector], 0
        mov dword [aq_mouse], 0
        mov byte [cb+CB_KQHEAD], 0
        mov byte [cb+CB_KQTAIL], 0
        mov byte [cbx_mode], 1
        mov byte [stage], 1
        mov ax, 0C207h
        mov bx, 1234h
        call int15
        jc fail
        cmp ax, 0C207h
        jne fail
        cmp word [cbx_fn], 1234h
        jne fail
        cmp word [cbx_fn+2], 5678h
        jne fail
        cmp byte [cbx_bios], 0
        jne fail
        cmp byte [cbx_bioscnt], 1
        jne fail
        mov byte [bios_error], 1
        mov bx, 8765h
        call int15
        jnc fail
        cmp word [cbx_fn], 1234h
        jne fail
        mov byte [bios_error], 0
        mov ax, 0C204h
        call int15
        jc fail
        cmp bh, 4
        jne fail
        cmp byte [aq_device_id], 4
        jne fail
        mov byte [bios_error], 1
        mov ax, 0C204h
        xor bh, bh
        call int15
        jnc fail
        cmp byte [aq_device_id], 4
        jne fail
        mov byte [bios_error], 0
        mov ax, 0C205h
        mov bh, 4
        call int15
        cmp byte [cbx_psize], 4
        jne fail
        cmp byte [aq_device_id], 4
        jne fail
        mov ax, 0C200h
        mov bh, 1
        call int15
        test dword [cb+CB_FLAGS], CBF_AUXBIOS
        jz fail
        mov byte [handover], 1
        mov ax, 0C201h
        call int15
        cmp byte [aq_device_id], 0
        jne fail
        test dword [cb+CB_FLAGS], CBF_AUXBIOS
        jnz fail
        mov ax, 0C200h
        mov bh, 1
        call int15
        mov byte [handover], 0

        mov ax, 4310h
        call int2f
        cmp bx, win30entry
        jne fail
        mov ax, 0C203h
        mov bl, 4
        call int2f
        test dword [cb+CB_FLAGS], CBF_MBOX
        jz fail
        mov ax, 1605h
        mov dx, 1
        call int2f
        test dword [cb+CB_FLAGS], CBF_WINSTD
        jz fail
        cmp byte [shutdowns], 0
        jne fail
        mov ax, 1606h
        call int2f
        test dword [cb+CB_FLAGS], CBF_WINSTD
        jnz fail
        xor edx, edx
        mov byte [stage], 21
        mov byte [chained], 0
        cmp dword [esp], 1
        jne .local_refusal
        mov byte [stage], 23
        mov byte [win_refuses], 1
        mov dword [sis_next], 0ABCDh
        mov ax, 1605h
        call int2f
        cmp cx, 1
        jne fail
        cmp byte [shutdowns], 1
        jne fail
        cmp byte [chained], 1
        jne fail
        cmp byte [resumes], 1
        jne fail
        cmp byte [handover], 0
        jne fail
        cmp byte [dos_poll], 1
        jne fail
        cmp byte [win30enh], 0
        jne fail
        cmp dword [sis_next], 0ABCDh
        jne fail
        call do_poll
        cmp byte [polls], 1
        jne fail
        cmp byte [resumes], 1
        jne fail
        mov byte [shutdowns], 0
        mov byte [resumes], 0
        mov byte [polls], 0
        mov byte [deliveries], 0
        mov byte [chained], 0
        mov dword [ticks], 0
        mov byte [win_refuses], 0
.local_refusal:
        mov byte [stage], 22
        mov byte [auxdeliv], 1
        mov ax, 1605h
        call int2f
        mov byte [auxdeliv], 0
        cmp cx, 1
        jne fail
        cmp byte [chained], 0
        jne fail
        cmp byte [video_calls], 0
        jne fail
        cmp dword [esp], 1
        jne .local_done
        jmp .continue
.local_done:
        mov eax, [esp+8]
        cmp byte [eax], 't'
        jne .done_local
        mov byte [stage], 24
        mov byte [core_outcome], 3
        mov dword [expected_message], core_message
        mov ax, 1605h
        call int2f
        cmp cx, 1
        jne fail
        cmp byte [video_calls], 0
        jne fail
        cmp byte [chained], 0
        jne fail
        cmp byte [shutdowns], 1
        jne fail
        cmp byte [handover], 0
        jne fail
        cmp byte [dos_poll], 1
        jne fail
        call do_poll
        cmp byte [polls], 1
        jne fail
.done_local:
        xor ebx, ebx
        jmp done
.continue:
        mov dword [expected_message], core_message
        mov byte [core_outcome], -1
        mov ax, 1605h
        call int2f
        test cx, cx
        jz fail
        cmp byte [video_calls], 1
        jne fail
        cmp byte [video_chars], 57
        jne fail
        mov byte [video_calls], 0
        mov byte [video_chars], 0
        mov dword [expected_message], route_message
        mov byte [core_outcome], 2
        mov ax, 1605h
        call int2f
        test cx, cx
        jz fail
        cmp byte [video_calls], 1
        jne fail
        cmp byte [video_chars], 70
        jne fail
        cmp byte [handover], 0
        jne fail
        cmp byte [dos_poll], 1
        jne fail
        ; With the pad live, a covering IRQ 12 handler without a sharing
        ; header is another owner: refused with the route message and no
        ; core call. A sharing header that leads to int74 is not; the core
        ; is reached (and here unavailable).
        mov byte [video_calls], 0
        mov byte [video_chars], 0
        mov byte [core_outcome], -1
        mov dword [aux_vector], foreign_isr
        mov al, [shutdowns]
        mov [shutdowns_before], al
        mov ax, 1605h
        call int2f
        test cx, cx
        jz fail
        mov al, [shutdowns_before]
        cmp [shutdowns], al
        jne fail
        cmp byte [video_calls], 1
        jne fail
        cmp byte [video_chars], 70
        jne fail
        cmp byte [dos_poll], 1
        jne fail
        mov dword [expected_message], core_message
        mov byte [video_chars], 0
        mov dword [aux_vector], isp_header
        mov ax, 1605h
        call int2f
        mov al, [shutdowns_before]
        inc al
        cmp [shutdowns], al
        jne fail
        cmp byte [video_chars], 57
        jne fail
        mov dword [aux_vector], int74
        ; INT 15h covered by a program that chains the probe is not another
        ; owner; one that does not chain it is.
        mov byte [video_chars], 0
        mov word [bios_vector], 9876h
        mov byte [chainer15], 1
        mov ax, 1605h
        call int2f
        mov al, [shutdowns_before]
        add al, 2
        cmp [shutdowns], al
        jne fail
        cmp byte [video_chars], 57
        jne fail
        mov byte [chainer15], 0
        mov word [bios_vector], 5432h
        mov dword [expected_message], route_message
        mov byte [video_chars], 0
        mov byte [video_calls], 0
        mov ax, 1605h
        call int2f
        test cx, cx
        jz fail
        mov al, [shutdowns_before]
        add al, 2
        cmp [shutdowns], al
        jne fail
        cmp byte [video_calls], 1
        jne fail
        cmp byte [video_chars], 70
        jne fail
        cmp byte [dos_poll], 1
        jne fail
        ; The walk follows only well-formed sharing headers (short jump and
        ; KB signature), and at most seven of them.
%macro ROUTE_VETO 1
        mov dword [aux_vector], %1
        mov dword [expected_message], route_message
        mov byte [video_chars], 0
        mov al, [shutdowns]
        mov [shutdowns_before], al
        mov ax, 1605h
        call int2f
        test cx, cx
        jz fail
        mov al, [shutdowns_before]
        cmp [shutdowns], al
        jne fail
        cmp byte [video_chars], 70
        jne fail
%endmacro
        mov word [bios_vector], 0
        ROUTE_VETO hdr_noeb
        ROUTE_VETO hdr_nokb
        ROUTE_VETO hdr_c1
        mov dword [aux_vector], hdr_c2
        mov dword [expected_message], core_message
        mov byte [video_chars], 0
        mov al, [shutdowns]
        mov [shutdowns_before], al
        mov ax, 1605h
        call int2f
        mov al, [shutdowns_before]
        inc al
        cmp [shutdowns], al
        jne fail
        ; A probe answer must swap both registers.
        mov word [bios_vector], 7777h
        mov byte [bx_only], 1
        ROUTE_VETO int74
        mov byte [bx_only], 0
        mov word [bios_vector], 0
        ; Enhanced exit probes INT 15h before the route check of the resume.
        mov al, [resumes]
        mov [saved_resumes], al
        mov word [bios_vector], 6666h
        mov byte [chainer15], 1
        mov byte [handover], 1
        mov byte [dos_poll], 0
        mov al, [slave_mask]
        mov [saved_slave], al
        mov byte [slave_mask], 0Eh
        ; A key waits: the core must not find it in the controller.
        mov byte [key_waits], 3
        mov ax, 1606h
        call int2f
        cmp byte [resume_keys], 0
        jne fail
        cmp byte [resume_irq], 0
        jne fail
        cmp byte [slave_mask], 0Fh
        jne fail
        mov byte [slave_mask], 0Eh
        mov al, [saved_resumes]
        inc al
        cmp [resumes], al
        jne fail
        cmp byte [handover], 0
        jne fail
        ; A stale request beside a pointer byte: nothing is opened.
        mov byte [handover], 1
        mov byte [dos_poll], 0
        mov byte [key_waits], 3
        mov byte [key_status], 21h
        mov byte [pic_mask], 0B8h
        mov ax, 1606h
        call int2f
        cmp byte [resume_keys], 3
        jne fail
        cmp byte [slave_mask], 0Eh
        jne fail
        mov byte [key_status], 1
        ; With IRQ 1 masked nothing can take the key, and the wait ends at once.
        mov byte [handover], 1
        mov byte [dos_poll], 0
        mov byte [key_waits], 3
        mov byte [pic_mask], 0BAh
        mov byte [requests_read], 0
        mov ax, 1606h
        call int2f
        cmp byte [resume_keys], 3
        jne fail
        cmp byte [requests_read], 0
        jne fail
        mov byte [key_waits], 0
        mov byte [pic_mask], 0B8h
        mov al, [saved_slave]
        mov [slave_mask], al
        ; DOS idle probes a changed INT 15h vector once.
        mov al, [polls]
        mov [saved_polls], al
        mov al, [deliveries]
        mov [saved_deliveries], al
        mov word [bios_vector], 5555h
        mov byte [probe_calls], 0
        call int28
        mov eax, [bios_vector]
        cmp eax, [rt15_vec]
        jne fail
        cmp byte [probe_calls], 1
        jne fail
        mov byte [chainer15], 0
        mov word [bios_vector], 4444h
        mov byte [probe_calls], 0
        call int28
        call int28
        cmp byte [probe_calls], 1
        jne fail
        mov eax, [bios_vector]
        cmp eax, [rt15_vec]
        je fail
        mov al, [saved_polls]
        mov [polls], al
        mov al, [saved_deliveries]
        mov [deliveries], al
        mov al, [saved_resumes]
        mov [resumes], al
        mov dword [aux_vector], int74
        mov word [bios_vector], 0
        mov dword [expected_message], core_message
        mov byte [video_chars], 0
        mov ax, 1605h
        call int2f
        mov byte [video_calls], 0
        mov byte [video_chars], 0
        mov dword [expected_message], controller_message
        mov byte [core_outcome], 1
        mov ax, 1605h
        call int2f
        test cx, cx
        jz fail
        cmp byte [handover], 0
        jne fail
        cmp byte [dos_poll], 1
        jne fail
        cmp byte [win30enh], 0
        jne fail
        cmp byte [video_calls], 1
        jne fail
        cmp byte [video_chars], 67
        jne fail
        mov byte [core_outcome], 0
        mov byte [stage], 10
        mov dword [cb+CB_TSCKHZ], 1
        mov byte [spill], 1
        mov byte [output_pending], 1
        ; RDCHID.386 is told of the pad when it is ours and the core names it.
        or byte [cb+CB_FLAGS+2], (CBF_ENHPAD | CBF_PADENH) >> 16
        mov byte [cbx_mode], 0
        mov ax, 1605h
        call int2f
        mov byte [cbx_mode], 1
        test byte [cb+CB_FLAGS+2], CBF_PADENH >> 16
        jnz fail
        mov byte [output_pending], 0
        cmp byte [spill], 0
        jne fail
        cmp byte [cb+CB_KQHEAD], 1
        jne fail
        cmp byte [cb+CB_KQTAIL], 1
        jne fail
        cmp dword [ticks], 300
        jne fail
        cmp byte [irq_enabled], 0
        jne fail
        test cx, cx
        jnz fail
        cmp bx, 1234h                   ; no pad for RDCULAP.386: not offered
        jne fail
        cmp dword [sis_next], 0ABCDh
        jne fail
        cmp byte [handover], 1
        jne fail
        cmp byte [dos_poll], 0
        jne fail
        cmp byte [win30enh], 1
        jne fail
        cmp byte [deliveries], 1
        jne fail
        mov byte [chained], 0
        mov ax, 1606h
        call int2f
        cmp byte [resumes], 1
        jne fail
        cmp byte [dos_poll], 1
        jne fail
        cmp byte [handover], 0
        jne fail
        cmp byte [win30enh], 0
        jne fail
        mov byte [stage], 13
        mov byte [mock_reset], 1
        mov byte [mock_mail_pending], 1
        mov byte [mailbox_deliveries], 0
        or word [cb+CB_FLAGS], CBF_MBOX
        mov dword [aux_vector], foreign_isr
        mov byte [handover], 1
        mov byte [dos_poll], 0
        mov ax, 1606h
        call int2f
        cmp byte [resumes], 2
        jne fail
        cmp byte [last_resume], 2
        jne fail
        cmp byte [aq_routes], 0
        jne fail
        cmp byte [dos_poll], 1
        jne fail
        cmp byte [handover], 0
        jne fail
        call do_poll
        cmp byte [polls], 1
        jne fail
        cmp byte [mailbox_deliveries], 1
        jne fail
        cmp byte [mock_reset], 0
        jne fail
        cmp byte [resumes], 2
        jne fail
        mov dword [aux_vector], int74
        mov word [bios_vector], 9876h
        mov byte [handover], 1
        mov byte [dos_poll], 0
        mov ax, 1606h
        call int2f
        cmp byte [resumes], 3
        jne fail
        cmp byte [last_resume], 2
        jne fail
        cmp byte [aq_routes], 0
        jne fail
        cmp byte [dos_poll], 1
        jne fail
        cmp byte [handover], 0
        jne fail
        call do_poll
        cmp byte [polls], 2
        jne fail
        cmp byte [resumes], 3
        jne fail
        mov word [bios_vector], 0
        mov byte [stage], 14
        mov byte [cbx_mode], 0
        mov eax, [cb+CB_FLAGS]
        and eax, AUX_OWNER_FLAGS
        mov [aq_flags], eax
        mov byte [aq_head], 6
        mov byte [slave_mask], 10h
        mov byte [output_pending], 1
        mov dword [ticks], 0
        ; A pad that is ours and that the core names is offered to RDCHID.386.
        or byte [cb+CB_FLAGS+2], CBF_ENHPAD >> 16
        and byte [cb+CB_FLAGS+2], ~(CBF_PADENH >> 16)
        mov byte [cbx_mode], 1
        mov byte [aux_unverified], 1
        mov ax, 1605h
        call int2f
        mov byte [aux_unverified], 0
        test byte [cb+CB_FLAGS+2], CBF_PADENH >> 16
        jz fail
        test cx, cx
        jnz fail
        cmp bx, sis
        jne fail
        cmp word [sis_next], 1234h
        jne fail
        cmp byte [handover], 1
        jne fail
        cmp byte [aq_tail], 6
        jne fail
        ; Started again before the prompt had told that the last one is gone: offered again.
        mov word [sis_next], 0
        mov ax, 1605h
        call int2f
        test cx, cx
        jnz fail
        cmp bx, sis
        jne fail
        cmp word [sis_next], 1234h
        jne fail
        ; Without a pad: not offered; for a keyboard on I2C that is typed here, and for any
        ; device the I2C module serves, it is.
        and byte [cb+CB_FLAGS+2], ~(CBF_PADENH >> 16)
        mov ax, 1605h
        call int2f
        cmp bx, 1234h
        jne fail
        or byte [cb+CB_FLAGS+3], CBF_I2CKBD
        mov ax, 1605h
        call int2f
        cmp bx, sis
        jne fail
        and byte [cb+CB_FLAGS+3], ~CBF_I2CKBD
        mov byte [ws_i2c], 1
        mov ax, 1605h
        call int2f
        cmp bx, sis
        jne fail
        mov byte [ws_i2c], 0
        or byte [cb+CB_FLAGS+2], CBF_PADENH >> 16
        ; No file beside the driver, or /NOVXD: not offered.
        mov byte [sis_ready], 0
        mov ax, 1605h
        call int2f
        cmp bx, 1234h
        jne fail
        xor ebx, ebx
        jmp done
callback_generation:
        mov byte [stage], 31
        mov bx, 1234h
        mov ax, 0C207h
        call int15
        cmp byte [aq_cbgen], 1
        jne fail
        mov bh, 1
        mov ax, 0C200h
        call int15
        cmp byte [aq_cbgen], 2
        jne fail
        mov ax, 0C200h
        call int15
        cmp byte [aq_cbgen], 2
        jne fail
        mov byte [cbx_ph], 1
        mov bx, 4321h
        mov ax, 0C207h
        call int15
        cmp byte [aq_cbgen], 3
        jne fail
        cmp byte [cbx_pt], 1
        jne fail
        mov byte [cbx_ph], 2
        xor bx, bx
        mov ax, 0C200h
        call int15
        cmp byte [aq_cbgen], 4
        jne fail
        cmp byte [cbx_pt], 2
        jne fail
        mov word [input_es], 0
        xor bx, bx
        mov ax, 0C207h
        call int15
        cmp byte [aq_cbgen], 5
        jne fail
        xor ebx, ebx
        jmp done
mailbox_generation:
        mov byte [stage], 32
        mov ax, 0C203h
        mov bl, 4
        call int2f
        cmp byte [aq_mbgen], 1
        jne fail
        mov ax, 0C203h
        mov bl, 5
        call int2f
        cmp byte [aq_mbgen], 1
        jne fail
        mov ax, 0C203h
        xor bl, bl
        call int2f
        mov ax, 0C203h
        mov bl, 4
        call int2f
        cmp byte [aq_mbgen], 3
        jne fail
        mov dx, 1
        mov ax, 1605h
        call int2f
        cmp byte [aq_mbgen], 4
        jne fail
        mov ax, 1606h
        call int2f
        cmp byte [aq_mbgen], 5
        jne fail
        xor ebx, ebx
        jmp done
irq_veto:
        mov byte [stage], 33
        mov byte [cbx_mode], 0
        xor edx, edx
        call int74
        cmp byte [bios_irq_depth], 0
        jne fail
        cmp byte [shutdowns], 0
        jne fail
        cmp byte [chained], 0
        jne fail
        cmp byte [dos_poll], 1
        jne fail
        xor ebx, ebx
        jmp done
reentrant_irq:
        cmp byte [sharing_case], 0
        je .existing
        jmp dword [old74]
.existing:
        cmp byte [pending_irq_case], 0
        je .handover
        inc byte [bios_irq_calls]
        ret
.handover:
        cmp byte [bios_irq_depth], 1
        jne fail
        mov ax, 1605h
        call int2f
        cmp cx, 1
        jne fail
        ret
dos_safe:
        clc
        ret

irq_wheel:
        mov byte [stage], 67
        mov byte [wheel_case], 1
        mov word [cb+CB_FLAGS], CBF_AUXBIOS
        mov dword [cbx_fn], 230001h
        inc word [bios_vector]
        mov byte [chainer15], 1
        call probe15
        jc fail
        mov byte [probe_calls], 0
        call do_poll
        cmp byte [aq_routes], 1
        jne fail
        cmp byte [polls], 1
        jne fail
        cmp byte [eax+6], 's'
        je .segment
        inc word [bios_vector]
        jmp .changed
.segment:
        inc word [bios_vector+2]
.changed:
        mov byte [chainer15], 0
        mov byte [stage], 68
        call .notch
        cmp byte [polls], 1
        jne fail
        cmp byte [probe_calls], 0
        jne fail
        cmp byte [callbacks], 1
        jne fail
        mov byte [stage], 71
        call .no_keys

        mov byte [stage], 69
        call int28                      ; the replacement bypasses the probe
        cmp byte [probe_calls], 1
        jne fail
        call .notch
        cmp byte [probe_calls], 1
        jne fail
        cmp byte [callbacks], 2
        jne fail
        call .no_keys

        mov byte [stage], 70
        ; A second replacement chains. DOS idle can verify its new address.
        inc word [bios_vector]
        mov byte [chainer15], 1
        call int28
        cmp byte [probe_calls], 2
        jne fail
        cmp byte [callbacks], 2
        jne fail
        call .no_keys
        call .notch
        cmp byte [probe_calls], 2
        jne fail
        cmp byte [callbacks], 3
        jne fail
        cmp word [last_write], 0D2E0h
        jne fail
        cmp byte [data_writes], 1
        jne fail
        xor ebx, ebx
        jmp done
.notch:
        mov byte [output_pending], 21h
        call int74
        ret
.no_keys:
        cmp byte [cb+CB_KQHEAD], 0
        jne fail
        cmp byte [cb+CB_KQTAIL], 0
        jne fail
        cmp byte [data_writes], 0
        jne fail
        ret

read_pad:
        cmp byte [window_case], 0
        je .ordinary
        mov byte [window_obf], 0
        mov al, [window_byte]
        ret
.ordinary:
        cmp byte [wheel_case], 1
        jne fail
        mov byte [output_pending], 0
        mov al, 1                       ; model one decoded pad notch
        ret

foreign_veto:
        mov byte [stage], 34
        mov byte [mock_mail_pending], 1
        or word [cb+CB_FLAGS], CBF_MBOX
        mov byte [win_refuses], 1
        mov byte [steal_on_veto], 1
        xor edx, edx
        mov ax, 1605h
        call int2f
        cmp cx, 1
        jne fail
        cmp byte [last_resume], 3
        jne fail
        call do_poll
        cmp byte [polls], 1
        jne fail
        cmp byte [mailbox_deliveries], 1
        jne fail
        xor ebx, ebx
        jmp done
resume_retry:
        mov byte [stage], 35
        mov al, [eax+2]
        mov [retry_route], al
        mov byte [resume_outcome], -1
        cmp byte [eax+1], 'v'
        je .veto
        mov byte [handover], 1
        mov byte [dos_poll], 0
        mov ax, 1606h
        jmp .broadcast
.veto: mov byte [win_refuses], 1
        mov ax, 1605h
.broadcast:
        mov dword [mouse_vector], mouse_opcode
        mov byte [mouse_opcode], 90h
        xor edx, edx
        call int2f
        mov al, [win_refuses]
        or al, 2
        cmp byte [last_resume], al
        jne fail
        cmp byte [aq_routes], 1
        jne fail
        cmp byte [dos_poll], 1
        jne fail
        cmp byte [handover], 0
        jne fail
        call do_poll
        cmp byte [polls], 0
        jne fail
        cmp byte [resumes], 2
        jne fail
        mov al, [shutdowns]
        mov [shutdowns_before], al
        mov ax, 1605h
        xor edx, edx
        call int2f
        cmp cx, 1
        jne fail
        mov al, [shutdowns_before]
        cmp [shutdowns], al
        jne fail
        mov byte [resume_outcome], 1
        mov dword [mouse_vector], 0
        cmp byte [retry_route], 'c'
        je .retry
        mov dword [aux_vector], foreign_isr
.retry:
        call do_poll
        cmp byte [resumes], 3
        jne fail
        movzx eax, byte [win_refuses]
        mov dl, 1
        cmp byte [retry_route], 'c'
        je .check
        or eax, 2
        xor dl, dl
.check:
        cmp dword [last_resume], eax
        jne fail
        cmp byte [aq_routes], dl
        jne fail
        cmp byte [polls], 1
        jne fail
        call do_poll
        cmp byte [resumes], 3
        jne fail
        cmp byte [polls], 2
        jne fail
        xor ebx, ebx
        jmp done
vxd_gate:
        mov byte [stage], 36
        or word [cb+CB_FLAGS], CBF_VXD
        call do_poll
        cmp byte [polls], 0
        jne fail
        and word [cb+CB_FLAGS], ~CBF_VXD
        mov dword [aux_vector], foreign_isr
        call do_poll
        cmp byte [polls], 1
        jne fail
        cmp byte [aq_routes], 0
        jne fail
        xor ebx, ebx
        jmp done
broadcast_callback:
        mov byte [stage], 37
        mov bl, [eax+2]
        mov [callback_action], bl
        mov word [cbx_fn], 1234h
        mov word [cbx_fn+2], 5678h
        or word [cb+CB_FLAGS], CBF_AUXBIOS
        xor edx, edx
        mov byte [cbx_mode], 0
        cmp byte [callback_action], 'b'
        je .route_ready
        mov byte [steal_on_veto], 1
.route_ready:
        mov byte [cbx_psize], 3
        cmp byte [eax+1], 'e'
        je .exit
        mov byte [win_refuses], 1
        mov ax, 1605h
        jmp .broadcast
.exit:  mov byte [handover], 1
        mov byte [dos_poll], 0
        mov ax, 1606h
.broadcast:
        call int2f
        movzx ax, byte [win_refuses]
        cmp cx, ax
        jne fail
        mov al, [win_refuses]
        or al, 2
        cmp byte [last_resume], al
        jne fail
        cmp byte [dos_poll], 1
        jne fail
        cmp byte [handover], 0
        jne fail
        mov dl, [callback_action]
        xor dh, dh
        cmp dl, 'b'
        je .bypass_check
        cmp dl, 'u'
        je .retired
        mov eax, 56781234h
        cmp dl, 'r'
        jne .pointer
        mov ax, 4321h
.pointer:
        cmp dword [cbx_fn], eax
        jne fail
        cmp dl, 'i'
        jne .enable
        cmp byte [cbx_psize], 4
        jne fail
.enable:
        cmp dl, 'r'
        je .enabled
        cmp dl, 't'
        jne .disabled
.enabled:
        inc dh
        test word [cb+CB_FLAGS], CBF_AUXBIOS
        jz fail
        jmp .queued
.retired:
        cmp dword [cbx_fn], 0
        jne fail
.disabled:
        test word [cb+CB_FLAGS], CBF_AUXBIOS
        jnz fail
.queued:
        mov al, 1
        cmp dl, 't'
        jne .generation
        inc al
.generation:
        cmp byte [aq_cbgen], al
        jne fail
        cmp byte [cbx_pt], 1
        jne fail
        cmp byte [aq_tail], 1
        jne fail
        ; Force a packet after resume and run the actual resident drain.
        mov byte [cbx_ph], 2
        call aux_deliver
        cmp byte [callbacks], dh
        jne fail
        cmp byte [cbx_pt], 2
        jne fail
        xor ebx, ebx
        jmp done
.bypass_check:
        mov al, [aq_cbgen]
        mov ah, [cbx_pt]
        mov byte [cbx_ph], 2
        call aux_deliver
        cmp byte [callbacks], 0
        jne fail
        cmp byte [cbx_pt], 2
        jne fail
        cmp ax, 0101h
        jne fail
        cmp dword [cbx_fn], 0
        jne fail
        test word [cb+CB_FLAGS], CBF_AUXBIOS
        jnz fail
        cmp byte [aq_tail], 1
        jne fail
        xor ebx, ebx
        jmp done
mock_delivery:
        mov byte [stage], 38
        mov byte [chained], 1
        mov byte [mock_paused], 1
        mov byte [mock_reset], 1
        mov byte [mock_mail_pending], 1
        or word [cb+CB_FLAGS], CBF_MBOX
        mov byte [resume_outcome], -1
        mov eax, FN_RESUME
        xor ebx, ebx
        call callcore
        cmp eax, -1
        jne fail
        mov eax, FN_POLL
        call callcore
        cmp byte [mock_reset], 1
        jne fail
        cmp byte [mailbox_deliveries], 0
        jne fail
        mov byte [resume_outcome], 1
        mov eax, FN_RESUME
        xor ebx, ebx
        call callcore
        cmp eax, 1
        jne fail
        mov eax, FN_POLL
        call callcore
        cmp byte [mock_reset], 0
        jne fail
        cmp byte [mailbox_deliveries], 1
        jne fail
        mov eax, FN_POLL
        call callcore
        cmp byte [mailbox_deliveries], 1
        jne fail
        xor ebx, ebx
        jmp done
fail:   movzx ebx, byte [stage]
done:   mov eax, 1
        int 80h

old_bios_call:
        cmp byte [cbx_bios], 1
        jne fail
        cmp byte [bios_error], 0
        je .ok
        stc
        ret 2
.ok:    cmp ax, 0C204h
        jne .done
        mov bh, 4
.done:  clc
        ret 2
old_bios_chain:
        inc byte [stage]
        ret
video:
        cmp ah, 0Fh
        jne .character
        inc byte [video_calls]
        ret
.character:
        cmp ah, 0Eh
        jne fail
        push ebx
        movzx ebx, byte [video_chars]
        add ebx, [expected_message]
        cmp al, [ebx]
        jne fail
        pop ebx
        inc byte [video_chars]
        ret
; The probe reaches int15 when the vector is int15's or a chaining program
; covers it.
fixture_int15:
        inc byte [probe_calls]
        cmp byte [check_probe_es], 0
        je .probe
        xor dx, dx
        mov es, dx
.probe:
        cmp byte [bx_only], 0
        je .whole
        mov bx, HID_MX_CX
        ret
.whole: cmp word [bios_vector], 0
        je int15
        cmp byte [chainer15], 0
        je .bypass
        cmp dword [swap15], 0
        je int15
        call int15
        mov eax, [swap15]
        xor [bios_vector], eax
        mov dword [swap15], 0
        mov byte [chainer15], 0
        ret
.bypass:
        cmp ax, 0C207h
        jne .unrecognized
        cmp word [input_es], 0
        jne fail
        test bx, bx
        jnz fail
        mov byte [bypass_unregistered], 1
        clc
.unrecognized:
        ret
indos_replay:
        mov byte [stage], 81
        mov byte [indos], 1
        mov byte [cb+CB_KQHEAD], 1
        mov word [cb+CB_KQ], 0D202h
        call int08
        cmp byte [cb+CB_KQTAIL], 1
        jne fail
        cmp byte [data_writes], 1
        jne fail
        cmp byte [polls], 0
        jne fail
        jmp w2_handover.pass

w2_handover:
        mov byte [stage], 82
        mov word [ring_version], RDCH_MOD_CLIENT_FREE_VERSION
        mov dword [ring_caps], RDCH_MOD_CLIENT_FREE_WORD
        mov byte [ring_answered], 1
        mov word [rdch_plat_link], RL_ATTACHED
        mov byte [client_free], 1
        call peer_publish
        cmp byte [registrations], 1
        jne fail
        mov eax, [esp+8]
        mov dl, [eax+1]
        mov [w2_order], dl
        mov dl, [eax+2]
        mov [w2_case], dl
        or word [cb+CB_FLAGS], CBF_AUXBIOS
        mov dword [cbx_fn], 230001h
        mov byte [cbx_pk], 09h
        mov byte [cbx_ph], 1
        call aux_deliver
        cmp byte [aq_delivered], 1
        jne fail
        mov byte [deliveries], 0
        mov byte [cb+CB_KQHEAD], 1
        mov word [cb+CB_KQ], 0D29Dh ; Ctrl release
        cmp byte [w2_case], 'p'
        je .standard
        cmp byte [w2_case], 'm'
        je .standard
        cmp byte [w2_case], 's'
        je .standard
        cmp byte [w2_case], 'v'
        jne .local
        mov byte [win_refuses], 1
.local: cmp byte [w2_case], 'c'
        jne .route
        mov byte [core_outcome], 1
.route: cmp byte [w2_case], 'r'
        jne .start
        mov byte [core_outcome], 2
        mov dword [expected_message], int2f.wsroutemsg
.start:
        mov byte [indos], 1
        mov byte [cbx_head], 6
        mov dword [cbx_q], 08000009h
        mov word [cbx_q+4], 0
        xor edx, edx
        mov ax, 1605h
        call w2_broadcast
        cmp byte [w2_case], 'a'
        je .accepted
        cmp byte [w2_case], 'w'
        je .accepted
        cmp cx, 1
        jne fail
        cmp byte [module_stopped], 0
        jne fail
        cmp byte [handover], 0
        jne fail
        cmp byte [dos_poll], 1
        jne fail
        cmp byte [callbacks], 1
        jne fail
        cmp byte [aq_delivered], 1
        jne fail
        cmp byte [withdrawals], 0
        jne fail
        cmp byte [mock_paused], 0
        jne fail
        cmp byte [chained], 0
        jne .lower_veto
        cmp byte [w2_case], 'v'
        je fail
        jmp .pending
.lower_veto:
        cmp byte [w2_case], 'v'
        jne fail
        cmp byte [resumes], 0
        jne fail
.pending:
        cmp byte [cbx_head], 6
        jne fail
        cmp byte [cbx_tail], 0
        jne fail
        cmp dword [cbx_q], 08000009h
        jne fail
        cmp word [cbx_q+4], 0
        jne fail
        cmp byte [cb+CB_KQTAIL], 0
        jne fail
        call int08
        cmp byte [data_writes], 1
        jne fail
        cmp byte [cbx_head], 6
        jne fail
        mov byte [indos], 0
        call int08
        cmp byte [cbx_tail], 6
        jne fail
        jmp .pass
.accepted:
        mov byte [stage], 83
        cmp byte [data_writes], 1
        jne fail
        cmp word [last_write], 0D29Dh
        jne fail
        cmp byte [cb+CB_KQTAIL], 1
        jne fail
        cmp byte [replay_drain], 0
        jne fail
        mov byte [stage], 82
        mov byte [indos], 0
        cmp byte [cbx_head], 0
        jne fail
        test cx, cx
        jnz fail
        cmp byte [module_stopped], 1
        jne fail
        cmp byte [aq_delivered], 0
        jne fail
        cmp byte [callbacks], 2
        jne fail
        cmp byte [handover], 1
        jne fail
        cmp byte [withdrawals], 1
        jne fail
        cmp byte [w2_case], 'w'
        je .refused
        cmp byte [peer_published], 0
        jne fail
        jmp .exit
.refused:
        test byte [peer_published], 1
        jz fail
        cmp byte [slot_live], 1
        jne fail
.exit:  mov ax, 1606h
        call w2_broadcast
        cmp byte [module_pending], 1
        jne fail
        cmp byte [module_stopped], 1
        jne fail
        call int08
        cmp byte [peer_published], 1
        jne fail
        cmp byte [registrations], 2
        jne fail
        call int08
        cmp byte [module_stopped], 0
        jne fail
        cmp byte [w2_case], 'w'
        jne .pass
        cmp byte [withdrawals], 2
        jne fail
        jmp .pass
.standard:
        mov dx, 1
        mov ax, 1605h
        call w2_broadcast
        mov dx, 1
        mov ax, 1606h
        call w2_broadcast
        call int08
        cmp byte [w2_case], 'p'
        jne .retained
        cmp byte [slot_live], 1
        jne fail
        cmp byte [slot_updates], 2
        jne fail
        jmp .refreshed
.retained:
        cmp byte [slot_updates], 1
        jne fail
        cmp byte [registrations], 2
        jne fail
        cmp byte [w2_case], 'm'
        jne .standard_done
        mov dword [fixture_ticks], 1109
        call int08
        cmp byte [registrations], 2
        jne fail
        mov dword [fixture_ticks], 1110
        call int08
        cmp byte [slot_updates], 1
        jne fail
        cmp byte [registrations], 3
        jne fail
        jmp .standard_done
.refreshed:
        cmp byte [registrations], 2
        jne fail
.standard_done:
        cmp byte [withdrawals], 0
        jne fail
        cmp byte [peer_published], 1
        jne fail
.pass:  xor ebx, ebx
        jmp done

; The platform can wrap RDCH or be the handler RDCH calls. In both
; positions it sees the result of its own lower handler first.
w2_broadcast:
        cmp byte [w2_order], 'u'
        jne int2f
        push ax
        push dx
        call int2f
        pop dx
        pop ax
        jmp platform_after_chain

platform_after_chain:
        cmp ax, 1606h
        jne .start
        cmp byte [w2_case], 'p'
        jne .exit_mode
        mov byte [slot_live], 0
.exit_mode:
        test dx, 1
        jnz .done
        mov byte [module_pending], 1
        ret
.start: test dx, 1
        jnz .done
        test cx, cx
        jnz .done
        mov byte [module_stopped], 1
.done:  ret

timer_dos_safe:
        cmp byte [indos], 1
        cmc
        ret

old_windows_call:
        cmp byte [client_free], 0
        jne .w2
        cmp ax, 1605h
        jne .reply
        cmp byte [handover], 1
        jne fail
        cmp byte [dos_poll], 0
        jne fail
        cmp byte [stage], 68
        jb .probe
        cmp byte [stage], 72
        ja .probe
        cmp byte [cb+CB_KQTAIL], 0
        jne fail
        cmp byte [cb+CB_KQHEAD], 2
        jne fail
        cmp byte [ordinary_replay], 0
        je .probe
        ; The budget expired with OBF set. Acceptance itself must do no I/O.
        cmp byte [status_reads], 5
        jne fail
        cmp byte [command_seen], 0
        jne fail
        mov byte [status_reads], 0
.probe:
        cmp byte [check_probe_es], 0
        je .callback
        mov [lower_input_es], es
        push ds
        pop es
.callback:
        cmp byte [full_callback], 0
        je .reply
        cmp byte [callbacks], 17
        jne fail
.reply: cmp ax, 1606h
        jne .steal
        cmp byte [remove_on_exit], 0
        je .install
        mov dword [aux_vector], int74
.install:
        cmp byte [install_on_exit], 0
        je .steal
        mov byte [platform_present], 1
        mov dword [aux_vector], platform_bypass
.steal: cmp byte [steal_on_veto], 0
        je .veto
        mov dword [aux_vector], foreign_isr
.veto:  cmp byte [callback_action], 0
        je .status
        mov byte [cbx_ph], 1
        mov byte [aq_head], 1
        pushad
        mov ax, 0C207h
        mov bx, 4321h
        cmp byte [callback_action], 'b'
        je .bypass
        cmp byte [callback_action], 'i'
        je .init
        cmp byte [callback_action], 'z'
        je .reset
        cmp byte [callback_action], 't'
        je .toggle
        cmp byte [callback_action], 'r'
        je .call
        cmp byte [callback_action], 'd'
        je .disable
        mov word [input_es], 0
        xor bx, bx
        jmp .call
.disable:
        mov ax, 0C200h
        xor bx, bx
        jmp .call
.init:
        mov ax, 0C205h
        mov bh, 4
        jmp .call
.reset:
        mov ax, 0C201h
.call:  call int15
        jmp .action_done
.toggle:
        mov ax, 0C200h
        xor bx, bx
        call int15
        mov ax, 0C200h
        mov bh, 1
        call int15
        mov byte [cbx_ph], 2
        call aux_deliver
        cmp byte [callbacks], 0
        jne fail
        jmp .action_done
.bypass:
        mov word [bios_vector], 7777h
        mov word [input_es], 0
        xor bx, bx
        call fixture_int15
        jc fail
        cmp byte [bypass_unregistered], 1
        jne fail
.action_done:
        popad
.status:
        movzx ecx, byte [win_refuses]
        mov bx, 1234h
        inc byte [chained]
        ret 4
.w2:   push ax
        push dx
        movzx ecx, byte [win_refuses]
        inc byte [chained]
        pop dx
        pop ax
        cmp byte [w2_order], 'u'
        je .w2_done
        call platform_after_chain
.w2_done:
        ret 4
standard_neutral:
        or word [cb+CB_FLAGS], CBF_AUXBIOS
        mov dword [cbx_fn], 230001h
        mov byte [aq_delivered], 1
        mov byte [stage], 84
        mov ax, 1605h
        mov edx, 1
        call int2f
        cmp byte [aq_delivered], 0
        jne fail
        test byte [cb+CB_FLAGS+2], CBF_WINSTD >> 16
        jz fail
        mov byte [aq_delivered], 1
        mov byte [stage], 85
        mov ax, 1606h
        call int2f
        cmp byte [aq_delivered], 0
        jne fail
        test byte [cb+CB_FLAGS+2], CBF_WINSTD >> 16
        jnz fail
        cmp byte [dos_poll], 1
        jne fail
        xor ebx, ebx
        jmp done

old_windows_chain:
        cmp byte [stage], 84
        je .neutral
        cmp byte [stage], 85
        jne .ordinary
.neutral:
        cmp byte [aq_delivered], 0
        jne fail
        ret
.ordinary:
        pushf
        cmp byte [client_free], 0
        je .done
        popf
        pushf
        call old_windows_call
        ret
.done:  popf
        ret
callcore:
        cmp eax, FN_INIT
        je .init
        cmp eax, FN_IRQ
        je .irq
        cmp eax, FN_RESUME
        je .resume
        cmp eax, FN_POLL
        je .poll
%if HAS_STANDARD_NEUTRAL
        cmp eax, FN_SHUTDOWN
        jne .ordinary
        cmp ebx, SHUTDOWN_NEUTRAL
        je .neutral
.ordinary:
%endif
        cmp byte [dos_poll], 0
        jne fail
        cmp eax, FN_SHUTDOWN
        jne .resume
        cmp ebx, 1
        je .refill
        mov [last_shutdown], bl
        inc byte [shutdowns]
        cmp byte [client_free], 0
        je .legacy_shutdown
        test ebx, SHUTDOWN_COMMIT
        jnz .commit
        test ebx, SHUTDOWN_PREPARE
        jz fail
        movsx eax, byte [core_outcome]
        ret
.commit:
        cmp byte [chained], 1
        jne fail
        cmp byte [cbx_head], 6
        jne fail
        cmp byte [cbx_tail], 0
        jne fail
        mov byte [cbx_head], 0
        mov byte [cbx_pk+4], 08h
        mov byte [cbx_ph], 2
.legacy_shutdown:
        cmp byte [full_callback], 0
        je .ordinary_shutdown
        cmp byte [full_callback], 2
        je .ring_only
        cmp byte [aq_routes], AUX_ROUTE_UNVERIFIED
        jne fail
        test ebx, ebx
        jnz fail
        jmp .full_queue
.ring_only:
        cmp byte [aq_routes], 0
        jne fail
        cmp byte [aux_unverified], 0
        jne fail
        cmp ebx, SHUTDOWN_RING_ONLY
        jne fail
.full_queue:
        mov byte [cbx_mode], 0
        mov eax, 3
        cmp byte [callbacks], 0
        je .shutdown_done
        cmp byte [callbacks], 15
        jne fail
        mov byte [cbx_pk+15*4], 0Ah
        mov byte [cbx_pk], 08h
        mov byte [cbx_pk+1], 0
        mov byte [cbx_ph], 1
        xor eax, eax
.ordinary_shutdown:
        cmp byte [model_live_pad], 0
        je .outcome
        ; Model the live pad's ordinary shutdown reaching the controller.
        call read_status
.outcome:
        movsx eax, byte [core_outcome]
        test eax, eax
        jnz .shutdown_done
        mov byte [mock_paused], 1
.shutdown_done:
        ret
.neutral:
        cmp byte [dos_poll], 1
        jne fail
        movzx eax, byte [cbx_pt]
        mov byte [cbx_pk+eax*4], 08h
        inc al
        and al, 15
        mov [cbx_ph], al
        xor eax, eax
        ret
.refill:
        cmp byte [client_free], 0
        jne fail
        cmp byte [irq_enabled], 1
        jne fail
        cmp byte [handover], 1
        jne fail
        cmp byte [spill], 0
        je .refilled
        mov byte [spill], 0
        mov byte [cb+CB_KQHEAD], 1
        mov word [cb+CB_KQ], 0D200h
.refilled:
        xor eax, eax
        ret
.resume:
        cmp eax, FN_RESUME
        jne fail
        cmp byte [chained], 0
        je fail
        movzx edx, byte [win_refuses]
        mov [last_resume], ebx
        and ebx, 1
        cmp ebx, edx
        jne fail
        mov dl, [irq_enabled]
        mov [resume_irq], dl
        mov dl, [key_waits]
        mov [resume_keys], dl
        inc byte [resumes]
        movsx eax, byte [resume_outcome]
        test eax, eax
        js .resume_done
        mov byte [mock_paused], 0
.resume_done:
        ret
.init:
        push ebx
        call ent_init
        add esp, 4
        ret
.irq:
        cmp byte [window_case], 0
        jne fixture_window_irq
        cmp ebx, 12
        jne fail
        movzx eax, byte [cbx_tail]
        cmp al, [cbx_head]
        je fail
        cmp byte [cbx_q+eax], 1
        jne fail
        inc byte [cbx_tail]
        movzx eax, byte [cbx_ph]
        cmp byte [sharing_case], 0
        jne .shared_wheel
        mov dword [cbx_pk+eax*4], 01000008h
        inc byte [cbx_ph]
        ; The core fixtures check the full conversion and native payloads.
        cmp byte [aq_routes], 1
        jne .polled
        mov word [cb+CB_KQ], 0D2E0h
        inc byte [cb+CB_KQHEAD]
        jmp .polled
.shared_wheel:
        ; Model the decoder's output at the core pointer-delivery boundary.
        movsx eax, byte [notch_delta]
        push eax
        call fixture_deliver_wheel
        add esp, 4
        jmp .polled
.poll:
        test ebx, ebx
        jnz .polled
        cmp byte [module_pending], 0
        je .count_poll
        cmp byte [slot_live], 1
        jne .count_poll
        mov byte [module_pending], 0
        mov byte [module_stopped], 0
.count_poll:
        cmp byte [client_free], 0
        je .poll_counted
        mov al, [cbx_head]
        mov [cbx_tail], al
.poll_counted:
        inc byte [polls]
        cmp byte [mock_paused], 0
        jne .polled
        mov byte [mock_reset], 0
        test word [cb+CB_FLAGS], CBF_MBOX
        jz .polled
        cmp byte [mock_mail_pending], 0
        je .polled
        mov byte [mock_mail_pending], 0
        inc byte [mailbox_deliveries]
.polled:
        xor eax, eax
        ret
read_tsc:
        mov eax, [ticks]
        add dword [ticks], 50
        xor edx, edx
        ret
platform_sharing:
        ; The admitted peer is present at INIT only when the platform loads first.
        mov byte [stage], 72
        mov dl, [eax+1]
        mov [sharing_order], dl
        mov byte [sharing_case], 1
        mov byte [wheel_case], 1
        mov dword [aux_vector], fixture_bios_irq
        mov word [init_vector_segment], 0F000h
        cmp byte [eax+1], 'h'
        jne .order
        mov word [runtime_platform_segment], 0F000h
.order:
        cmp byte [eax+1], 'f'
        jne .init
        mov word [platform_seg], 3000h
        mov word [init_vector_segment], 3000h
        mov dword [aux_vector], platform_first_irq
.init:
        call check_routes
        jc fail
        cmp byte [aux_unverified], 0
        jne fail
        ; Model DOS vector installation. The saved far pointers are flat here.
        mov eax, [aux_vector]
        mov [old74], eax
        mov dword [aux_vector], int74
        ; The model supplies decoded wheel events and does not acquire a pad.
        or word [cb+CB_OPTS], OPT_NOKBC
        mov word [bios_vector], int15 - $$
        mov byte [stage], 75
        call init_core
        test eax, eax
        jnz fail
        mov byte [stage], 77
        cmp byte [aq_routes], 1
        jne fail
        cmp word [platform_seg], 0
        jne .poll
        cmp byte [sharing_order], 'n'
        je .no_hook
        mov dword [aux_vector], platform_int74
.no_hook:
        mov byte [platform_present], 1
        call ring_scan_platform
.poll:
        mov byte [stage], 78
        ; A peer walks from the IVT, including RDCHDRV's header in either order.
        mov edi, [aux_vector]
        cmp edi, platform_int74
        je .platform_above
        cmp edi, int74
        jne fail
        call share_next
        cmp byte [sharing_order], 'n'
        je .to_bios_check
        cmp edi, platform_first_irq
        jne fail
        jmp .to_bios
.to_bios_check:
        cmp edi, fixture_bios_irq
        jne fail
        jmp .bios_ok
.platform_above:
        call share_next
        cmp edi, int74
        jne fail
.to_bios:
        call share_next
        cmp edi, fixture_bios_irq
        jne fail
.bios_ok:
        mov byte [stage], 73
        mov byte [chainer15], 1
        call probe15
        jc fail
        call do_poll
        mov ax, [runtime_platform_segment]
        cmp word [platform_seg], ax
        jne fail
        cmp byte [aux_unverified], 0
        jne fail
        cmp byte [aq_routes], 1
        jne fail
        ; With pad capture disabled, the saved route still reaches the BIOS.
        mov byte [cbx_mode], 0
        call dword [aux_vector]
        cmp byte [sharing_bios_calls], 1
        jne fail
        mov byte [cbx_mode], 1
        mov byte [stage], 74
        mov byte [notch_delta], 1
        mov esi, up_keys
        call .wheel
        mov byte [notch_delta], -1
        mov esi, down_keys
        call .wheel
        ; A later INT 15h change invalidates the route before the next event.
        mov byte [stage], 76
        inc word [bios_vector]
        mov byte [output_pending], 21h
        mov byte [data_writes], 0
        call dword [aux_vector]
        cmp byte [aq_routes], 0
        jne fail
        cmp byte [cb+CB_KQHEAD], 12
        jne fail
        cmp byte [data_writes], 0
        jne fail
        xor ebx, ebx
        jmp done
.wheel:
        mov byte [cb+CB_KQHEAD], 0
        mov byte [cb+CB_KQTAIL], 0
        mov byte [data_writes], 0
        mov [wheel_expected], esi
        mov byte [output_pending], 21h
        call dword [aux_vector]
        cmp byte [cb+CB_KQHEAD], 12
        jne fail
        mov edi, cb+CB_KQ
        mov ecx, 12
.keys:
        mov ax, [esi]
        cmp ax, [edi]
        jne fail
        add esi, 2
        add edi, 2
        ; IRQ 12 may have already written the first byte.
        call kq_drain
        loop .keys
        cmp byte [cb+CB_KQTAIL], 12
        jne fail
        cmp byte [data_writes], 12
        jne fail
        ret

share_next:
        cmp byte [edi], 0EBh
        jne fail
        cmp word [edi+6], 424Bh
        jne fail
        mov edi, [edi+2]
        ret

get_vector:
        cmp ax, 3574h
        jne .mouse
        mov ebx, [aux_vector]
        ret
.mouse:
        cmp ax, 3533h
        jne fail
        xor ebx, ebx
        mov word [init_vector_segment], 0
        ret
fixture_bios_irq:
        ; INIT must stop at the BIOS even if its bytes look like a KB header.
        jmp short .handler
        dd int74
        dw 424Bh
.handler:
        inc byte [sharing_bios_calls]
        ret

fixture_irq_segment:
        mov dx, 0F000h
        cmp edi, fixture_bios_irq
        je .fixture_segment
        mov dx, 23h
        cmp edi, platform_first_irq
        je .fixture_platform
        cmp edi, platform_int74
        je .fixture_runtime_platform
        cmp edi, platform_wrapper
        je .fixture_platform
        cmp edi, platform_bypass
        jne .fixture_segment
.fixture_platform:
        mov dx, 3000h
        jmp .fixture_segment
.fixture_runtime_platform:
        mov dx, [runtime_platform_segment]
.fixture_segment:
        ret

platform_order:
        mov byte [stage], 51
        cmp byte [eax+1], 'f'
        je .first
        mov byte [stage], 52
        cmp byte [eax+1], 'e'
        je .exit_load
        cmp byte [eax+1], 'c'
        je full_callback_start
        cmp byte [eax+1], 'n'
        je ring_only_callback_start
        cmp byte [eax+1], 'd'
        je .dos_hook
        cmp byte [eax+1], 's'
        je .dos_segment
        cmp byte [eax+1], 'w'
        je .dos_budget
        mov byte [cbx_mode], 1
        mov byte [platform_present], 1
        mov dword [aux_vector], platform_wrapper
        cmp byte [eax+1], 'o'
        je .opaque
        cmp byte [eax+1], 'b'
        je .budget
        cmp byte [eax+1], 'r'
        jne .start
        mov byte [stage], 53
        ; The IRQ can run before the first late admission scan.
        call platform_wrapper
        cmp byte [status_reads], 0
        jne fail
        jmp .start
.opaque:
        mov byte [stage], 56
        mov dword [aux_vector], opaque_wrapper
        jmp .once
.budget:
        mov byte [stage], 57
        mov dword [aux_vector], hdr_c1
        mov dword [hdr_c8+2], platform_wrapper
.covered:
        mov dword [expected_message], route_message
        jmp .start
.once:
        ; Duplicate startup broadcasts must not run shutdown again.
        xor edx, edx
        mov ax, 1605h
        call int2f
        test cx, cx
        jnz fail
        cmp byte [aux_unverified], 0
        jne fail
        cmp byte [aq_routes], 0
        jne fail
        cmp byte [handover], 1
        jne fail
        mov ax, 1605h
        call int2f
        test cx, cx
        jnz fail
        cmp byte [shutdowns], 1
        jne fail
        cmp byte [last_shutdown], 2
        jne fail
        cmp byte [chained], 2
        jne fail
        cmp byte [video_calls], 0
        jne fail
        cmp byte [status_reads], 0
        jne fail
        cmp byte [data_writes], 0
        jne fail
        mov byte [remove_on_exit], 1
        mov ax, 1606h
        call int2f
        cmp byte [last_resume], 0
        jne fail
        cmp byte [aq_routes], 1
        jne fail
        cmp byte [dos_poll], 1
        jne fail
        cmp byte [aux_unverified], 0
        jne fail
        xor ebx, ebx
        jmp done
.dos_hook:
        mov byte [stage], 60
        mov word [platform_seg], 3000h
        mov dword [aux_vector], foreign_isr
        call do_poll
        cmp byte [aux_unverified], 0
        jne fail
        cmp byte [aq_routes], 0
        jne fail
        cmp byte [status_reads], 0
        jne fail
        cmp byte [cbx_mode], 1
        jne fail
        mov dword [aux_vector], int74
        call do_poll
        cmp byte [aux_unverified], 0
        jne fail
        cmp byte [aq_routes], 1
        jne fail
        cmp byte [status_reads], 0
        je fail
        cmp byte [cbx_mode], 1
        jne fail
        xor ebx, ebx
        jmp done
.dos_segment:
        mov byte [stage], 61
        mov dword [aux_vector], platform_wrapper
        jmp .dos_latch
.dos_budget:
        mov byte [stage], 62
        mov dword [aux_vector], hdr_c1
        mov dword [hdr_c8+2], int74
.dos_latch:
        mov word [platform_seg], 3000h
        call do_poll
        cmp byte [aux_unverified], 1
        jne fail
        mov dword [aux_vector], int74
        call do_poll
        cmp byte [aq_routes], AUX_ROUTE_UNVERIFIED
        jne fail
        cmp byte [status_reads], 0
        jne fail
        xor ebx, ebx
        jmp done
.first:
        ; INIT has already recorded the opaque predecessor below int74.
        mov byte [aux_unverified], 1
        jmp .start
.exit_load:
        mov byte [stage], 54
        ; Windows starts on the original IRQ route. Its exit sees the
        ; platform, with no evidence that the predecessor reaches us.
        mov byte [install_on_exit], 1
.start:
        xor edx, edx
        mov ax, 1605h
        call int2f
        test cx, cx
        jnz fail
        cmp byte [handover], 1
        jne fail
        cmp byte [chained], 1
        jne fail
        cmp byte [video_calls], 0
        jne fail
        cmp byte [video_chars], 0
        jne fail
        cmp byte [command_seen], 0
        jne fail
        cmp byte [data_writes], 0
        jne fail
        cmp byte [install_on_exit], 1
        je .exit
        cmp byte [aq_routes], AUX_ROUTE_UNVERIFIED
        jne fail
        cmp byte [status_reads], 0
        jne fail
.exit:
        mov byte [status_reads], 0
        xor edx, edx
        mov ax, 1606h
        call int2f
        cmp byte [last_resume], 2
        jne fail
        cmp byte [aq_routes], AUX_ROUTE_UNVERIFIED
        jne fail
        cmp byte [dos_poll], 1
        jne fail
        or word [cb+CB_FLAGS], CBF_MBOX
        mov byte [mock_mail_pending], 1
        call do_poll
        cmp byte [mailbox_deliveries], 1
        jne fail
        cmp byte [status_reads], 0
        jne fail
        cmp byte [data_writes], 0
        jne fail
        xor ebx, ebx
        jmp done

same_vector_probe:
        mov byte [stage], 65
        mov word [bios_vector], 9876h
        mov byte [chainer15], 1
        call probe15
        mov eax, [bios_vector]
        cmp [rt15_vec], eax
        jne fail
        cmp byte [probe_calls], 1
        jne fail

        mov byte [stage], 66
        mov byte [model_live_pad], 1
        mov eax, [esp+8]
        cmp byte [eax], 'V'
        jne .no_swap
        mov dword [swap15], 1
        cmp byte [eax+1], 'o'
        je .refuse
        shl dword [swap15], 16
        jmp .refuse
.no_swap:
        mov byte [chainer15], 0
.refuse:
        mov dword [expected_message], route_message
        xor edx, edx
        mov ax, 1605h
        call int2f
        cmp byte [status_reads], 0
        jne fail
        cmp byte [command_seen], 0
        jne fail
        cmp byte [data_writes], 0
        jne fail
        cmp cx, 1
        jne fail
        cmp byte [video_calls], 1
        jne fail
        cmp byte [video_chars], 70
        jne fail
        cmp byte [aq_routes], 0
        jne fail
        cmp byte [chained], 0
        jne fail
        cmp byte [dos_poll], 1
        jne fail
        cmp byte [probe_calls], 2
        jne fail

        mov byte [stage], 67
        cmp dword [rt15_vec], 0
        jne fail
        cmp dword [rt15_tried], 239876h
        jne fail
        push dword [bios_vector]
        mov dword [bios_vector], 0
        call live_routes
        pop dword [bios_vector]
        jnc fail
        mov byte [idle_probe_count], 2
        cmp dword [bios_vector], 239876h
        je .retry_startup
        call int28
        inc byte [idle_probe_count]
        mov eax, [bios_vector]
        cmp [rt15_tried], eax
        jne fail
        cmp dword [rt15_vec], 0
        jne fail
.retry_startup:
        mov byte [chainer15], 1
        call int28
        call int28
        mov al, [idle_probe_count]
        cmp [probe_calls], al
        jne fail
        cmp byte [aq_routes], 0
        jne fail
        mov byte [status_reads], 0
        xor edx, edx
        mov ax, 1605h
        call int2f
        test cx, cx
        jnz fail
        mov al, [idle_probe_count]
        inc al
        cmp [probe_calls], al
        jne fail
        mov eax, [bios_vector]
        cmp [rt15_vec], eax
        jne fail
        cmp byte [aq_routes], 1
        jne fail
        cmp byte [shutdowns], 1
        jne fail
        cmp byte [status_reads], 0
        je fail
        cmp byte [chained], 1
        jne fail
        xor ebx, ebx
        jmp done

probe_es:
        cmp byte [eax+1], 'r'
        sete [check_return_es]
        mov byte [stage], 58
        mov byte [check_probe_es], 1
        mov byte [win_refuses], 1
        xor edx, edx
        push cs
        pop es
        mov ax, 1605h
        call int2f
        cmp cx, 1
        jne fail
        cmp byte [chained], 1
        jne fail
        cmp byte [resumes], 1
        jne fail
        cmp byte [probe_calls], 2
        jne fail
        cmp byte [check_return_es], 1
        je .returned
        mov ax, cs
        cmp [lower_input_es], ax
        jne fail
        xor ebx, ebx
        jmp done
.returned:
        mov byte [stage], 59
        mov ax, es
        mov dx, ds
        cmp ax, dx
        jne fail
        xor ebx, ebx
        jmp done

keyboard_handover:
        mov byte [stage], 68
        test byte [eax+1], 20h
        jnz .decision
        mov byte [ordinary_replay], 1
        mov byte [stage], 71
.decision:
        cmp byte [eax+1], 'v'
        je .route
        cmp byte [eax+1], 'V'
        je .route
        inc byte [stage]
        mov byte [win_refuses], 0
.route:
        mov byte [cbx_mode], 1
        cmp byte [ordinary_replay], 0
        jne .blocked
        mov byte [platform_present], 1
        mov dword [aux_vector], opaque_wrapper
        jmp .queue
.blocked:
        mov byte [output_pending], 1
        mov dword [cb+CB_TSCKHZ], 1
.queue:
        mov byte [cb+CB_KQHEAD], 2
        mov word [cb+CB_KQ], 0D29Dh
        mov word [cb+CB_KQ+2], 0D2AAh
        xor edx, edx
        mov ax, 1605h
        call int2f
        mov al, SHUTDOWN_RING_ONLY
        cmp byte [ordinary_replay], 0
        je .check_shutdown
        xor al, al
.check_shutdown:
        cmp [last_shutdown], al
        jne fail
        cmp byte [status_reads], 0
        jne fail
        cmp byte [data_writes], 0
        jne fail
        cmp byte [command_seen], 0
        jne fail
        cmp byte [win_refuses], 0
        je .accepted
        cmp cx, 1
        jne fail
        cmp byte [ordinary_replay], 0
        jne .ordinary_veto
        cmp byte [last_resume], 3
        jne fail
        call kq_drain
        cmp byte [status_reads], 0
        jne fail
        mov dword [aux_vector], int74
        jmp .replay
.ordinary_veto:
        cmp byte [last_resume], 1
        jne fail
        mov byte [output_pending], 0
.replay:
        call kq_drain
        cmp word [last_write], 0D29Dh
        jne fail
        call kq_drain
        cmp word [last_write], 0D2AAh
        jne fail
        call kq_drain
        cmp byte [data_writes], 2
        jne fail
        jmp .empty
.accepted:
        test cx, cx
        jnz fail
        cmp byte [handover], 1
        jne fail
.empty:
        cmp byte [cb+CB_KQTAIL], 2
        jne fail
        xor ebx, ebx
        jmp done

ring_only_callback_start:
        mov byte [stage], 61
        mov byte [full_callback], 2
        mov dword [aux_vector], opaque_wrapper
        jmp full_callback_setup
full_callback_start:
        mov byte [stage], 55
        mov byte [full_callback], 1
        mov dword [aux_vector], platform_wrapper
full_callback_setup:
        mov byte [platform_present], 1
        mov byte [cbx_mode], 1
        or word [cb+CB_FLAGS], CBF_AUXBIOS
        mov word [cbx_fn+2], 23h
        mov byte [cbx_ph], 15
        mov byte [cbx_pk], 09h         ; pad press
        mov byte [cbx_pk+4], 0Bh       ; ring press, both held
        mov ebx, 2
.fill:  mov byte [cbx_pk+ebx*4], 0Bh
        mov [cbx_pk+ebx*4+1], bl
        inc ebx
        cmp ebx, 15
        jb .fill
        xor edx, edx
        mov ax, 1605h
        call int2f
        test cx, cx
        jnz fail
        cmp byte [handover], 1
        jne fail
        cmp byte [shutdowns], 2
        jne fail
        cmp byte [chained], 1
        jne fail
        cmp byte [status_reads], 0
        jne fail
        cmp byte [command_seen], 0
        jne fail
        cmp byte [data_writes], 0
        jne fail
        xor ebx, ebx
        jmp done

raw_window:
        mov byte [stage], 80
        mov byte [window_case], 1
        mov dl, [eax+1]
        mov [window_kind], dl
        push cb
        call fixture_window_start
        add esp, 4
        mov word [cb+CB_FLAGS], CBF_MBOX
        cmp byte [window_kind], 'm'
        je .reset
        cmp byte [window_kind], 'g'
        je .reset
        mov word [cb+CB_FLAGS], CBF_AUXBIOS
        mov dword [cbx_fn], 230001h
        mov byte [cbx_psize], 3
.reset:
        mov ax, 0C201h
        call int15
        jc fail
        mov ax, 0C200h
        mov bh, 1
        call int15
        jc fail
        mov byte [busy], 1
        cmp byte [window_kind], 'g'
        je .generations
        cmp byte [window_kind], 'A'
        je .held
        cmp byte [window_kind], 'V'
        je .held
        ; Put a partial report from this epoch ahead of the next reset.
        mov al, 09h
        call .byte
        mov ax, 0C201h
        call int15
        jc fail
        mov ax, 0C200h
        mov bh, 1
        call int15
        jc fail
        ; The new epoch gets 62 slots. Its final report loses Y.
        mov ecx, 20
.fill:
        push ecx
        mov al, 09h
        call .byte
        mov al, 0
        call .byte
        call .byte
        pop ecx
        loop .fill
        mov al, 09h
        call .byte
        mov al, 0
        call .byte
        call .byte
        mov byte [busy], 0
        call fixture_window_irq
        mov al, 0C8h
        call .byte
        mov al, 08h
        call .byte
        call .byte
        cmp byte [window_kind], 'b'
        je .bios
        ; Acknowledge the held level before checking the pending release.
        call fixture_window_latch
        push dword 0
        call fixture_window_mail
        add esp, 4
        test eax, eax
        jz fail
        jmp .passed
.bios:
        call aux_deliver
        ; A held-level callback and a release, with no false motion.
        cmp byte [callbacks], 2
        jne fail
        jmp .passed
.held:
        mov al, 09h
        call .byte
        mov al, 0
        call .byte
        call .byte
        mov byte [busy], 0
        call fixture_window_irq
        call aux_deliver
        cmp byte [callbacks], 1
        jne fail
        mov byte [status_reads], 0
        mov eax, window_start_case
        mov dl, [window_kind]
        mov [eax+1], dl
        jmp keyboard_handover
.generations:
        mov al, 08h
        call .byte
        mov al, 3
        call .byte
        mov al, 0
        call .byte
        mov al, 19h
        call .byte
        mov ax, 0C201h
        call int15
        jc fail
        mov ax, 0C200h
        mov bh, 1
        call int15
        jc fail
        mov al, 08h
        call .byte
        mov al, 5
        call .byte
        mov al, 0
        call .byte
        mov byte [busy], 0
        call fixture_window_irq
        push dword 8
        call fixture_window_mail
        add esp, 4
        test eax, eax
        jz fail
.passed:
        xor ebx, ebx
        jmp done
.byte:
        mov [window_byte], al
        mov byte [window_obf], 1
        call int74
        mov al, [window_byte]
        ret

callback_frame:
        mov byte [frame_case], 1
        mov ax, cs
        mov [frame_target+4], ax
        mov eax, 0ABCDC205h
        mov edx, 12345678h
        mov bh, 4
        call int15
        jc fail
        cmp eax, 0ABCDC205h
        jne fail
        cmp edx, 12345678h
        jne fail
        cmp byte [cbx_psize], 4
        jne fail
        %if HAS_AUX_RESET
        cmp byte [aq_reset], 1
        jne fail
        %endif
        mov ax, 0C200h
        mov bh, 1
        call int15
        %if HAS_AUX_RESET
        cmp byte [aq_reset], 1
        jne fail
        %endif
        mov byte [cbx_ph], 1
        mov ax, cs
        mov word [cbx_fn+2], ax
        mov dword [cbx_pk], 0DF7F929h
        mov [frame_sp], esp
        call aux_deliver
        cmp esp, [frame_sp]
        jne fail
        cmp byte [callbacks], 1
        jne fail
        xor ebx, ebx
        jmp done

; IBM PS/2 BIOS Interface Technical Reference, Pointing Device BIOS
; Interface: status, X, Y, Z pushed in that order, each as a word.
; The ELF far call uses a 32-bit return offset and selector slot.
frame_callback:
        cmp word [esp+8], 000Dh
        jne fail
        cmp word [esp+10], 00F7h
        jne fail
        cmp word [esp+12], 00F9h
        jne fail
        cmp word [esp+14], 0029h
        jne fail
        inc byte [callbacks]
        retf

callback_pending_irq:
        mov byte [stage], 74
        mov byte [pending_irq_case], 1
        mov byte [cbx_mode], 0          ; IRQ 12 would chain to BIOS.
        mov byte [cbx_ph], 1
        mov word [cb+CB_FLAGS], CBF_AUXBIOS
        mov dword [cbx_fn], 230001h
        cmp byte [eax+1], 'm'
        jne .invoke
        mov byte [slave_mask], 10h
        mov byte [expected_mask], 10h
.invoke:
        call aux_deliver
        cmp byte [callbacks], 1
        jne fail
        cmp byte [bios_irq_calls], 0
        jne fail
        mov al, [expected_mask]
        or al, 02h
        cmp [slave_mask], al
        jne fail
        xor ebx, ebx
        jmp done

bios_callback:
        cmp byte [window_case], 0
        je .pending
        cmp word [esp+6], 0
        jne fail
        cmp word [esp+8], 0
        jne fail
        mov al, 09h
        cmp byte [callbacks], 0
        je .window_level
        mov al, 08h
.window_level:
        cmp [esp+10], al
        jne fail
.pending:
        cmp byte [pending_irq_case], 0
        je .wheel
        ; Model STI with IRQ 12 pending at the slave PIC.
        mov byte [irq_enabled], 1
        test byte [slave_mask], 10h
        jnz .masked
        call int74
.masked:
        or byte [slave_mask], 02h       ; Another PIC mask bit changes.
.wheel:
        cmp byte [wheel_case], 0
        je .ordinary
        cmp word [esp+4], 1
        jne fail
.ordinary:
        cmp byte [full_callback], 0
        je .count
        pushad
        movzx ecx, byte [callbacks]
        mov edx, 0Bh
        xor eax, eax
        cmp ecx, 0
        jne .motion
        mov dl, 09h
.motion:
        cmp ecx, 2
        jb .check
        cmp ecx, 15
        jae .release
        mov eax, ecx
        jmp .check
.release:
        mov dl, 0Ah                    ; pad release, ring still held
        cmp ecx, 15
        je .check
        cmp ecx, 16
        jne fail
        mov dl, 08h                    ; pause releases the ring level
.check: cmp [esp+32+10], dx
        jne fail
        cmp [esp+32+8], ax
        jne fail
        popad
.count: inc byte [callbacks]
        ret

; Step A shape. It has no sharing header and the saved vector is private.
platform_wrapper:
        pushf
        call int74
        popf
        ret
opaque_wrapper:
        pushf
        call platform_wrapper
        popf
        ret
platform_bypass:
        pushf
        popf
        ret

fixture_peer_mux:
        cmp al, RDCH_MOD_PEER_FUNCTION
        jne fail
        cmp bx, 'RD'
        jne fail
        cmp cx, 'CH'
        jne fail
        or esi, esi
        jz .withdraw
        cmp edi, RDCH_PEER_BLOCK_SIZE
        jne fail
        inc byte [registrations]
        cmp esi, peer_block
        jne fail
        cmp byte [slot_live], 1
        je .same
        inc byte [slot_updates]
        mov byte [slot_live], 1
.same:
        xor ax, ax
        ret
.withdraw:
        test edi, edi
        jnz fail
        inc byte [withdrawals]
        cmp byte [w2_case], 'w'
        jne .clear
        cmp byte [withdrawals], 1
        jne .clear
        mov ax, 0FFFFh
        ret
.clear: mov byte [slot_live], 0
        xor ax, ax
        ret
ring_read_ticks:
        mov eax, [fixture_ticks]
        ret
ring_discover:
        ret                    ; no ring reply in the legacy route model
ring_refused_opts:
        jmp fail
ring_scan_platform:
        cmp byte [platform_present], 0
        je .absent
        push ax
        mov ax, [runtime_platform_segment]
        mov [platform_seg], ax
        pop ax
.absent:
        ret

refused_handover:
        mov byte [stage], 40
        mov word [rdch_plat_link+RL_STATE], RL_REFUSED
        xor edx, edx
        mov ax, 1605h
        call int2f
        cmp byte [shutdowns], 1
        jne fail
        cmp byte [chained], 1
        jne fail
        cmp byte [status_reads], 0
        jne fail
        xor ebx, ebx
        jmp done

already_handed_over:
        mov byte [stage], 41
        mov byte [handover], 1
        mov byte [dos_poll], 0
        mov byte [win_refuses], 1
        xor edx, edx
        mov ax, 1605h
        call int2f
        cmp cx, 1
        jne fail
        cmp byte [chained], 1
        jne fail
        cmp byte [shutdowns], 0
        jne fail
        cmp byte [resumes], 0
        jne fail
        cmp byte [handover], 1
        jne fail
        cmp byte [dos_poll], 0
        jne fail
        xor ebx, ebx
        jmp done

iret_mouse:
        mov byte [stage], 42
        mov dword [mouse_vector], mouse_iret
        mov byte [win_refuses], 1
        xor edx, edx
        mov ax, 1605h
        call int2f
        cmp cx, 1
        jne fail
        cmp byte [resumes], 1
        jne fail
        cmp byte [last_resume], 1
        jne fail
        xor ebx, ebx
        jmp done

refused_replay:
        mov byte [stage], 39
        mov word [rdch_plat_link+RL_STATE], RL_REFUSED
        mov byte [cb+CB_KQHEAD], 1
        mov word [cb+CB_KQ], 0D202h
        call kq_drain
        cmp byte [data_writes], 0
        jne fail
        mov word [rdch_plat_link+RL_REFUSED_OPTS2], OPT2_NOTP
        call kq_drain
        cmp byte [data_writes], 1
        jne fail
        xor ebx, ebx
        jmp done

read_requests:
        mov byte [requests_read], 1
        cmp byte [key_waits], 1
        sbb al, al
        inc al
        shl al, 1
        ret
; The open keyboard interrupt takes a key while the pointer's is shut.
take_key:
        test byte [pic_mask], 2
        jnz fail
        test byte [slave_mask], 10h
        jz fail
        dec byte [key_waits]
        ; The handler may shut a line for itself.
        or byte [slave_mask], 1
        ret
read_key_status:
        mov al, [key_status]
        ret
read_status:
        cmp byte [window_obf], 0
        je .ordinary
        mov al, 21h
        ret
.ordinary:
        inc byte [status_reads]
        mov al, [hold_ibf]
        and al, [command_seen]
        shl al, 1
        or al, [output_pending]
        ret
write_command:
        mov [last_write+1], al
        mov byte [command_seen], 1
        ret
write_data:
        cmp byte [hold_ibf], 0
        jne fail
        mov [last_write], al
        cmp byte [sharing_case], 0
        je .count
        push ecx
        movzx ecx, byte [data_writes]
        cmp ecx, 12
        jae fail
        push edx
        mov edx, [wheel_expected]
        mov cx, [edx+ecx*2]
        cmp cx, [last_write]
        jne fail
        pop edx
        pop ecx
.count:
        inc byte [data_writes]
        ret
init_core:
""" + init_core + """        ret
""" + compat + bios + windows + drain + poll + aux + timer + idle + retry + peer + irq + init_route + shared_irq + """
section .data
stage db 1
ordinary_replay db 0
frame_case db 0
frame_target dd frame_callback
             dw 0
frame_sp dd 0
pending_irq_case db 0
bios_irq_calls db 0
expected_mask db 0
wheel_case db 0
sharing_case db 0
sharing_order db 0
sharing_bios_calls db 0
wheel_expected dd 0
notch_delta db 0
init_vector_segment dw 0
runtime_platform_segment dw 3000h
up_keys times 3 dw 0D2E0h, 0D248h, 0D2E0h, 0D2C8h
down_keys times 3 dw 0D2E0h, 0D250h, 0D2E0h, 0D2D0h
hold_ibf db 0
output_pending db 0
irq_enabled db 0
key_waits db 0
resume_irq db 0
resume_keys db 0
key_status db 1
saved_slave db 0
requests_read db 0
pic_mask db 0B8h
replay_drain db 0
spill db 0
ticks dd 0
mouse_vector dd 0
mouse_iret db 0CFh
status_reads db 0
mouse_opcode db 0CFh
slave_mask db 0
last_write dw 0
command_seen db 0
data_writes db 0
win30xms dd 0
win30on db 1
win30enh db 0
win30entry equ 2345h
handover db 0
CBF_PADENH equ 00040000h
CBF_ENHPAD equ 00400000h
mplex db 0C2h
dos_poll db 1
resume_pending db 0
busy db 0
polls db 0
core_ok db 1
irq_onstk db 0
deliveries db 0
callbacks db 0
full_callback db 0
shutdowns db 0
shutdowns_before db 0
resumes db 0
resume_outcome db 0
last_resume dd 0
retry_route db 0
bypass_unregistered db 0
window_start_case db "KA", 0
window_case db 0
window_kind db 0
window_byte db 0
window_obf db 0
mock_reset db 0
mock_paused db 0
mock_mail_pending db 0
callback_action db 0
mailbox_deliveries db 0
steal_on_veto db 0
win_refuses db 0
chained db 0
controller_message db "Cannot hand over PS/2. The keyboard controller is not responding.", 13, 10, 0
core_message db "Cannot hand over PS/2. The driver could not be reached.", 13, 10, 0
route_message db "Cannot hand over PS/2. Another program is using the pointing device.", 13, 10, 0
expected_message dd controller_message
chainer15 db 0
swap15 dd 0
idle_probe_count db 0
rt15_vec dd 230000h
rt15_tried dd 0
in13 db 0
probe_calls db 0
check_probe_es db 0
check_return_es db 0
lower_input_es dw 0
bx_only db 0
saved_polls db 0
saved_deliveries db 0
saved_resumes db 0
hdr_noeb db 90h, 10h
        dd int74
        dw 424Bh
hdr_nokb db 0EBh, 10h
        dd int74
        dw 0
hdr_c1 db 0EBh, 10h
        dd hdr_c2
        dw 424Bh
hdr_c2 db 0EBh, 10h
        dd hdr_c3
        dw 424Bh
hdr_c3 db 0EBh, 10h
        dd hdr_c4
        dw 424Bh
hdr_c4 db 0EBh, 10h
        dd hdr_c5
        dw 424Bh
hdr_c5 db 0EBh, 10h
        dd hdr_c6
        dw 424Bh
hdr_c6 db 0EBh, 10h
        dd hdr_c7
        dw 424Bh
hdr_c7 db 0EBh, 10h
        dd hdr_c8
        dw 424Bh
hdr_c8 db 0EBh, 10h
        dd int74
        dw 424Bh
aux_unverified db 0
platform_seg dw 0
platform_present db 0
install_on_exit db 0
remove_on_exit db 0
bios_irq_depth db 0
ws_result db 0
ws_shutdown db 0
last_shutdown db 0
foreign_isr db 90h
isp_header db 0EBh, 10h
        dd int74
        dw 424Bh
video_calls db 0
video_chars db 0
core_outcome db 0
model_live_pad db 0
bios_error db 0
input_es dw 5678h
rdch_plat_link times RL_SIZE db 0
sis_next dd 0
sis_ready db 1
kb_found db 0
sis equ 3456h
aux_vector dd int74
bios_vector dw 0, 23h
drv_lin dd 0
peer_published db 0
peer_evidence dw 0
peer_refresh db 0
client_free db 0
indos db 0
w2_order db 0
w2_case db 0
registrations db 0
slot_updates db 0
fixture_ticks dd 18
withdrawals db 0
slot_live db 0
ring_last_tick dd 0
ring_answered db 1
ring_mux_id db 0E7h
ring_version dw 0
ring_caps dd 0
peer_block equ 100h
module_pending db 0
module_stopped db 0
""" + params + control_block + """

"""
    # The DOS vector points to the handler's offset in CS, whereas the
    # fixture uses a flat host address and a synthetic code selector.
    fixture = fixture.replace("mov ax, cs", "mov ax, 23h")
    fixture = fixture.replace("cmp byte [win30enh], 0\n        jne fail",
                              "cmp byte [win30enh], 0\n        jne fail\n        inc byte [stage]")
    fixture += stubs.ROUTES
    if "OPT_NOKBC\n        jnz .untouched" in fixture:
        fixture = stubs.controller_left_out(fixture)
    asm = out / "resident-routes.asm"
    obj = out / "resident-routes.o"
    exe = out / "resident-routes"
    # The core exports its own cb pointer. Retain a separate loader buffer.
    asm.write_text(re.sub(r"\bcb\b", "fixture_cb", fixture), encoding="ascii")
    option_reader = Path(__file__).resolve().parent / "nokbc-option.py"
    nokbc = subprocess.check_output([sys.executable, "-B", option_reader, platform],
                                    encoding="ascii").strip()
    aux_opts = [f"-D{option}=" + subprocess.check_output(
        [sys.executable, "-B", option_reader, platform, option], encoding="ascii").strip()
        for option in ("OPT2_NOPS2", "OPT2_NOTP")]
    subprocess.run(["nasm", "-f", "elf32", f"-DOPT_NOKBC={nokbc}", *aux_opts, f"-DHAS_AUX_RESET={int(has_aux_reset)}",
                    f"-DHAS_STANDARD_NEUTRAL={int(has_standard_neutral)}",
                    "-I", "src/builtin/dos/", "-o", obj, asm], check=True)
    core_source = core_fixture(out)
    # DOS writes the previous vector into the handler's executable header.
    subprocess.run(["gcc", "-m32", "-Wl,-N", "-D__cdecl=", "-DRDCH_DOS_RESIDENT", "-ffreestanding",
                    "-fno-pie", "-ffunction-sections", "-fdata-sections", "-no-pie",
                    "-mpreferred-stack-boundary=2",
                    "-nostdlib", "-Wl,--gc-sections", "-I", "src/builtin/dos",
                    "-I", "src/dos", "-I", WINHID + "/src/include", "-I", WINHID + "/src/core/ps2/dos9x",
                    "-I", platform / "include", "-I", platform / "src/common/winusb9x",
                    "-I", platform / "src/host/9x/core", "-I", platform / "src/host/9x/inc",
                    "-o", exe, obj, core_source, WINHID + "/src/core/ps2/dos9x/kbc.c", "-lgcc"], check=True)
    if case:
        raise SystemExit(subprocess.run([exe, *case]).returncode)
    failures = 0
    for case, name in (((), "lower refusal resumes DOS and acceptance links SIS"),
                       *(((("N",), "standard start and exit drain release before chaining"),)
                         if has_standard_neutral else ()),
                       (("local",), "local refusal bypasses lower handler"),
                       (("transient",), "transient refusal resumes polling silently"),
                       (("bios-generation",), "BIOS consumer generation"),
                       (("mail-generation",), "mailbox consumer generation"),
                       (("irq-veto",), "enhanced start reenters IRQ 12 chain"),
                       (("wheel-offset",), "IRQ wheel after INT 15h offset change"),
                       (("wheel-segment",), "IRQ wheel after INT 15h segment change"),
                       (("veto-route",), "foreign IRQ after lower veto"),
                       (("re",), "enhanced exit retries unavailable resume"),
                       (("rv",), "lower veto retries unavailable resume"),
                       (("rec",), "enhanced exit retry clears route failure"),
                       (("rvc",), "lower veto retry clears route failure"),
                       (("x",), "VxD owns DOS input"),
                       (("cvu",), "lower 1605h unregisters callback"),
                       (("cvr",), "lower 1605h replaces callback"),
                       (("ceu",), "lower 1606h unregisters callback"),
                       (("cer",), "lower 1606h replaces callback"),
                       (("ced",), "lower 1606h disables callback"),
                       (("cvb",), "lower 1605h bypass retires callback"),
                       (("ceb",), "lower 1606h bypass retires callback"),
                       (("cez",), "lower 1606h resets callback delivery"),
                       (("cei",), "lower 1606h initializes packet size and disables delivery"),
                       (("cet",), "lower 1606h re-enables existing callback"),
                       (("s",), "mock effects require core resume and pending work"),
                       (("q",), "refused controller replay guard"),
                       (("drain",), "no 8042 status reads during refused handover"),
                       (("T",), "W2 timer drains resident queue under InDOS"),
                       *((("J" + order + case,), "W2 " + position + ", " + scenario)
                         for order, position in (("l", "platform below"), ("u", "platform above"))
                         for case, scenario in (("a", "accepted start and empty-slot exit"),
                                                ("c", "controller refusal with accepting chain"),
                                                ("r", "route refusal before chain"),
                                                ("v", "lower veto after resident preparation"),
                                                ("s", "standard exit retains slot"),
                                                ("w", "refused withdrawal retries"))),
                       (("Hn",), "W2 platform with no IRQ 12 hook"),
                       (("Hf",), "KB sharing platform first publishes route and delivers both wheel directions"),
                       (("Ha",), "KB sharing platform last publishes route and delivers both wheel directions"),
                       (("Hh",), "KB sharing high-segment runtime platform publishes route and delivers both wheel directions"),
                       (("Pf",), "platform first, unverified aux and live ring"),
                       (("Pa",), "platform after RDCHDRV, unverified aux and live ring"),
                       (("Po",), "enhanced ring-only hand-over and route restored at exit"),
                       (("Pd",), "plain DOS foreign hook removed"),
                       (("Ps",), "plain DOS latches admitted platform segment"),
                       (("Pw",), "plain DOS latches exhausted IRQ walk"),
                       (("Pb",), "late platform beyond IRQ 12 walk budget"),
                       (("Same-vector",), "same INT 15h vector bypasses then chains at 1605h"),
                       (("Vo",), "INT 15h offset changes during a chained probe"),
                       (("Vs",), "INT 15h segment changes during a chained probe"),
                       (("Ei",), "INT 15h probe preserves lower 1605h input ES"),
                       (("Er",), "veto rollback preserves lower 1605h returned ES"),
                       (("Pc",), "late platform with full callback queue at 1605h"),
                       (("Pn",), "ring-only 1605h drains neutral callback before lower handler"),
                       (("Kv",), "ring-only veto preserves resident keyboard replay order"),
                       (("Ka",), "ring-only acceptance discards resident keys without port I/O"),
                       (("KV",), "ordinary veto preserves keys after replay budget"),
                       (("KA",), "ordinary acceptance discards keys after replay budget"),
                       *(((case,), name) for case, name in window_cases if has_aux_loss),
                       (("F",), "BH=4 BIOS callback far stack has Z, Y, X and status words"),
                       (("Bu",), "callback STI with pending IRQ 12 and initially open mask"),
                       (("Bm",), "callback STI preserves an initially masked IRQ 12"),
                       (("Pr",), "late platform IRQ before admission"),
                       (("Pe",), "platform bypass first seen at enhanced exit"),
                       (("handover",), "lower veto while already handed over"),
                       (("j",), "INT 33h IRET stub does not block resume")):
        code = subprocess.run([exe, *case]).returncode
        failures += code != 0
        print(f"{'PASS' if code == 0 else 'FAIL'}: DOS routes {name} (exit {code})")
    if failures:
        raise SystemExit(1)

    if loader == Path("src/builtin/dos/rdculap.asm"):
        mutant = out / "skip-accept-replay.asm"
        before = "        jne .wsaccepted\n"
        replay = between(production, before, "        pushad") + "        pushad"
        mutant.write_text(production.replace(replay, before + "        pushad", 1),
                          encoding="ascii")
        mutant_out = out / mutant.stem
        mutant_out.mkdir(exist_ok=True)
        status = subprocess.run([sys.executable, "-B", __file__, mutant_out,
                                 mutant, "Jla"]).returncode
        if status != 83:
            raise SystemExit(f"FAIL: omitted acceptance replay (exit {status}, expected 83)")
        print("PASS: omitted acceptance replay caught (exit 83)")

        for name, target, expected in (("start", ".chain", 84), ("exit", ".wxrefresh", 85)):
            mutant = out / f"skip-standard-{name}.asm"
            jump = f"        jmp {target}\n"
            neutral = "        call .wxneutral\n" + jump
            assert production.count(neutral) == 1
            mutant.write_text(production.replace(neutral, jump), encoding="ascii")
            mutant_out = out / mutant.stem
            mutant_out.mkdir(exist_ok=True)
            status = subprocess.run([sys.executable, "-B", __file__, mutant_out,
                                     mutant, "N"]).returncode
            if status != expected:
                raise SystemExit(f"FAIL: omitted standard {name} release (exit {status}, expected {expected})")
            print(f"PASS: omitted standard {name} release caught (exit {status})")


if __name__ == "__main__":
    main()
