; SPDX-License-Identifier: GPL-2.0-or-later
; RDCULAP.SYS, DOS resident PS/2 loader. Derived from src/dos/winstor.asm.
; Real-mode vectors and Windows compatibility stay resident. The 32-bit
; PS/2 adapter and engine run from a locked XMS block through raw or VCPI entry.

%include "platid.inc"
%include "rdculapr.inc"
%include "hidid.inc"

        bits 16
        org 0

%define DRVNAME         'RDCULAP'
%define HDRNAME         'RDCULAP$'
%define COREFILE        'RDCULAP.BIN'
%define MODFILE         'RDCULAPI.MOD'
%define VXDFILE         'RDCULAP.386'

; BEGIN IMAGE CONSTANTS
IMAGE_MAGIC     equ 'RH9D'
IMAGE_BASE      equ 80004000h
HDR_SIZE        equ 44
CORE_STACK_SIZE equ 24 * 1024
IMAGE_LIMIT     equ 512 * 1024
CORE_POOL       equ 128 * 1024
HID_MX_BX       equ 'RD'
HID_MX_CX       equ 'LP'
HID_MX_API      equ 0100h           ; DX: the control block at ES:DI (record 0058, section 7)
PROBE15_AX      equ 0C2F0h          ; no BIOS C2h subfunction; answered only by int15
; Published rdc-usb-dos installation answer (rdcuapi.inc).
PEER_MX_BX      equ 'RD'
PEER_MX_CX      equ 'CU'
FN_INIT         equ 0
FN_POLL         equ 1
POLL_RING_BASELINE equ 1
FN_IRQ          equ 2
FN_SHUTDOWN     equ 3
SHUTDOWN_RING_ONLY equ 2        ; FN_SHUTDOWN argument, paired with rdchdos.c
SHUTDOWN_COMMIT equ 4          ; client-free commit after the chain accepts
SHUTDOWN_PREPARE equ 8         ; read-only validation on the client-free path
SHUTDOWN_RESTART equ 32        ; the PC restarts: the pad back to mouse mode
SHUTDOWN_NEUTRAL equ 16       ; neutralise in place for Windows standard mode
HANDOVER_CHECK equ 4           ; gate delivery but keep collecting native IRQ bytes
FN_RESUME       equ 4
FN_COUNT        equ 5
CORE_YIELD      equ 7FFF5949h   ; the image: not done, call again (rdculape.asm)
MISS_TICKS      equ 18          ; a second without the image, the pad ours: stand down
RESUME_APM      equ 4           ; FN_RESUME after an APM suspend (rdculapd.c)
APM_TRIES       equ 36          ; one a tick
; RH9D is the revision 8 image signature. AL=0Bh uses its own protocol revision.
CLEANUP_VERSION equ 1
CLEANUP_MAGIC   equ 'RH3C'
CLEANUP_TOKEN   equ 'RCLN'
; The build supplies OPT_NOKBC from the pinned winapi.h.
%ifndef OPT_NOKBC
%error OPT_NOKBC must come from winapi.h
%endif
; The /NOKBC admission of a platform with INPUT set opens only together with
; the event-ring reader, which delivers that platform's I2C pointer from the
; ring (record 0017, section 5). The ring reader slice sets this to 1.
HID_PLAT_NOKBC_ADMIT equ 1
; END IMAGE CONSTANTS

%ifndef OPT2_NOPS2
%error OPT2_NOPS2 must come from winapi.h
%endif
%ifndef OPT2_NOTP
%error OPT2_NOTP must come from winapi.h
%endif

CBF_VXD         equ 0001h
CBF_DOSCORE     equ 0002h
CBF_VCPI        equ 0020h
CBF_WHEEL4      equ 0100h
CBF_AUXWIN      equ 0400h
CBF_AUXBIOS     equ 0800h
CBF_MBOX        equ 1000h
CBF_QUIET       equ 00010000h
CBF_WINSTD      equ 00020000h
CBF_PADENH      equ 00040000h       ; the pad was ours when enhanced mode started (rdch386host.c)
CBF_ENHPAD      equ 00400000h       ; the core: RDCULAP.386 may take this pad over
AUX_OWNER_FLAGS equ CBF_VXD | CBF_AUXBIOS | CBF_AUXWIN | CBF_MBOX | CBF_WINSTD
OPT_VERBOSE     equ 0010h
OPT_NOVXD       equ 0040h
WIN_DOSOFF      equ 2192            ; struct windos (WINUSB, WINDISK)

SEL_CODE32      equ 08h
SEL_DATA32      equ 10h
SEL_CODE16      equ 18h
SEL_DATA16      equ 20h
SEL_TSS         equ 28h
SEL_VCPI        equ 30h

; Return from an interrupt handler that called the previous handler: the caller gets the
; result flags (CF, PF, AF, ZF, SF, OF) and keeps its own IF, TF and DF. A plain RETF 2
; would return with the interrupt flag of the handler (cleared by the INT).
%macro IRETRES 0
        push bp
        mov bp, sp
        push ax
        pushf
        pop ax
        and ax, 08D5h
        and word [bp+6], 0F72Ah
        or [bp+6], ax
        pop ax
        pop bp
        iret
%endmacro

; control block field offsets (see winapi.h)
CB_MAGIC        equ 0
CB_FLAGS        equ 12
CB_OPTS         equ 20
CB_COREPHYS     equ 24
CB_CORESIZE     equ 28
CB_DRVSEG       equ 34
CB_MPLEX        equ 36
CB_DOSVER       equ 38
CB_CBLIN        equ 284
CB_NOTE         equ 108             ; for RDCULAP.386 (rdculav.h, LAP_NOTE): its mark, then where an
CB_NOTE_MARK    equ 'LV01'          ; owed AEh is told (kb_ae's offset)
CB_TSCKHZ       equ 352
CB_VXDPATH      equ 356
CB_KQHEAD       equ 2000
CB_KQTAIL       equ 2001
CB_KQ           equ 2002
KQLEN           equ 20

; ---------------------------------------------------------------------------
; device header
hdr:    dd -1
        dw 8000h                ; character device
        dw strategy
        dw interrupt
        db HDRNAME               ; eight-character name DOS device name
; For RDCUDOS.SYS, which finds this header in DOS's device chain (design record 0058,
; section 6): the mark, the far address of lap_entry (rdculapx.inc) and the resident size
        db 'LP01'
hdr_entry       dw lap_entry, 0
hdr_end         dw resident_end         ; where this driver's memory ends: serial_keep and ky_wire move it
                dw peer_block           ; for RDCULAPC.EXE (record 0062, section 4)
                dw ky_on                ; for RDCUINS.EXE: not 0 where an I2C keyboard is typed now

; ---------------------------------------------------------------------------
; resident data
reqptr          dd 0
old2f           dd 0
old08           dd 0
old09           dd 0
old15           dd 0
old13           dd 0
old28           dd 0
xmsentry        dd 0
emb_handle      dw 0
emb_phys        dd 0
pd_phys         dd 0
drv_lin         dd 0
corefn          times FN_COUNT dd 0
core_stack      dd 0
call_fn         dd 0
call_arg        dd 0
call_ret        dd 0
save_cr0        dd 0
save_cr3        dd 0
save_ss         dw 0
save_sp         dw 0
save_esp        dd 0
rm_gdtr         dw 0
                dd 0
rm_idtr         dw 03FFh
                dd 0
busy            db 0
mode_vcpi       db 0
rdch_plat_link  times RL_SIZE db 0
; Written and read by the resident handlers, so kept below resident_end.
irq12_found     db 0            ; IRQ 12's mask bit (10h) before the last kbk_open
kb_give_up      db 0            ; the core: the pad does not come back, stand down
ws_had_pad      db 0            ; the pad was ours as Windows started
ws_psp          dw 0            ; the program that sent 1605h: Windows' loader
ws_ask          dw 0            ; the tick (irq0_n) of the last question whether Windows runs
ws_none         db 0            ; answers in a row that it does not
ws_i2c          db 0            ; an I2C device was served at Windows' start
ws_closed       db 0            ; kbk_close made at Windows' start: kbk_open at its end
port_opened     db 0            ; a kbk_open was made
missing         db 0            ; the image could not be entered since miss_from
miss_from       dd 0
say_off         db 0            ; the line about that is owed, said at DOS's next idle
apm_left        db 0            ; tries left to set the pad up again after an APM suspend
apm_tick        db 0
keep_watch      db 0            ; a failed start that stays for the watch
irq0_n          dd 0            ; IRQ0s since INT 08h was hooked
ky_on           db 0            ; an I2C keyboard is typed by this driver (rdculapy.inc is there)
ky_res          db 0            ; ends of a suspend seen: every I2C device is set up again
; A place where INIT writes a call into rdculapy.inc when an I2C keyboard is typed (ky_calls in
; rdculapz.inc). Without one it stays empty: nothing in memory names that part then.
%macro KY_PLACE 1
%1:     times 3 nop
%endmacro
ring_answered   db 0           ; mux answered, independent of ring attachment
ring_mux_id     db 0
platform_seg    dw 0            ; code segment from the admitted platform mux
aux_unverified  db 0            ; latched until a supported chain can be checked
peer_published  db 0           ; 0 empty or refused, 1 accepted, 3 withdrawal pending
peer_refresh    db 0           ; recheck after the lower 1606h handler
ring_version    dw 0
ring_caps       dd 0
ring_last_tick  dd 0
bios_irq_depth  db 0
core_ok         db 0
handover        db 0            ; Windows enhanced mode owns the hardware
dos_poll        db 0
resume_pending  db 0            ; zero, or the FN_RESUME reason plus one
a20_local       db 0            ; 1: XMS local enable, 2: port 92h, to be undone
a20_p92         db 0
mplex           db 0            ; the INT 2Fh multiplex id, found at INIT
mplex_free      db 0            ; the first free id, kept while the scan looks for a duplicate

pm_target       dd 0            ; linear of pm32
                dw SEL_CODE32
rm_target       dw rm_real
rm_seg          dw 0
vcpi_pmentry    dd 0
                dw SEL_VCPI
vcpi_sw_lin     dd 0

; VCPI switch structure
                align 4
vcpi_sw:
vsw_cr3         dd 0
vsw_gdtr        dd 0
vsw_idtr        dd 0
vsw_ldtr        dw 0
vsw_tr          dw SEL_TSS
vsw_eip         dd 0
vsw_cs          dw SEL_CODE32

                align 8
gdt:            times 9 dq 0
gdt_end:
gdtr            dw gdt_end - gdt - 1
                dd 0
                align 8
pm_idt:         times 32 dq 0
pm_idtr         dw 32 * 8 - 1
                dd 0
                align 4
tss:            times 104 db 0

; Win386 startup information structure
sis_ready       db 0
sis:            db 3, 0
sis_next        dd 0
sis_path        dd 0
sis_ref         dd 0
sis_inst        dd 0

                align 16
cb:             times 2048 db 0
; wincbx, right after the control block: the PS/2 touchpad's bytes caught on IRQ 12 for the
; core, and the packets the core makes for the pointing device BIOS callback of the DOS
; mouse driver (no 8042 round trip while the touchpad speaks its own protocol)
cbx_mode        db 0            ; bit 0: aux bytes go to cbx_q
cbx_bios        db 0            ; inside a pointing device BIOS call: aux bytes to the BIOS
cbx_head        db 0
cbx_tail        db 0
cbx_bioscnt     db 0            ; pointing device BIOS calls so far
cbx_ph          db 0            ; packets: written by the core
cbx_pt          db 0            ;          delivered here
cbx_psize       db 0            ; packet size the DOS driver asked for (C205h BH)
cbx_fn          dd 0            ; its callback (C207h ES:BX)
cbx_q           times 64 db 0
cbx_pk          times 16*4 db 0 ; status, X, Y, Z
auxdeliv        db 0
                times WIN_DOSOFF + 6 - ($ - cb) db 0 ; legacy mailbox layout
; Foreign aux replay has its own FIFO so a masked IRQ 12 cannot hold IRQ 1 replay.
aq_mouse        dd 0
aq_flags        dd 0
aq_head         db 0
aq_tail         db 0
aq_bytes        times 256 db 0
aq_routes       db 0            ; live_routes result published for the core
aq_cbgen        db 0            ; BIOS callback registration generation
aq_mbgen        db 0            ; Windows mailbox registration generation
aq_reset        db 0            ; a BIOS reset or initialization succeeded
aq_loss         db 0            ; one plus lost raw bytes modulo three
aq_loss_epoch   db 0            ; generation of the last dropped byte
aq_bios_tsc     dq 0            ; TSC at return from the latest BIOS C2h call
aq_epoch        times 64 db 0   ; reset generation for each raw AUX byte
aq_delivered    db 0            ; level passed to the BIOS callback
aq_device_id    db 0            ; device ID returned by the BIOS (C204h BH)
aq_chain        db 0            ; what is known of the way of IRQ 12 (rdculapq.inc)
aq_ask          db 0            ; the core's word that the pad may be asked
aq_tsc          times 64 dd 0   ; TSC / 1024 at which each raw AUX byte arrived
aq_off          db 0            ; a program's BIOS call has switched the pad's reports off
aq_owes         db 0            ; the core has a set-up of the pad half done, to go on with
hooks_retained  db 0
; The INT 15h vector at the last probe that reached int15 (see probe15).
rt15_vec        dd 0
rt15_tried      dd 0            ; the INT 15h vector at the last probe, reached or not
ws_result       db 0
ws_shutdown     db 0            ; FN_SHUTDOWN argument for this startup

; CF set on an 8086/80186 or a 286 (only 16-bit instructions here): FLAGS bits 12-15
; are always set on an 8086/80186 and always clear on a 286 in real mode
is386:
        push ax
        push bx
        pushf
        pop bx
        mov ax, bx
        and ax, 0FFFh
        push ax
        popf
        pushf
        pop ax
        and ax, 0F000h
        cmp ax, 0F000h
        je .no
        mov ax, bx
        or ax, 7000h
        push ax
        popf
        pushf
        pop ax
        push bx
        popf
        test ax, 7000h
        jz .no
        pop bx
        pop ax
        clc
        ret
.no:    push bx
        popf
        pop bx
        pop ax
        stc
        ret

; ---------------------------------------------------------------------------
strategy:
        mov [cs:reqptr], bx
        mov [cs:reqptr+2], es
        retf

interrupt:
        pushf
        cli
        cmp byte [cs:rq_onstk], 0
        jne .ownstk
        mov byte [cs:rq_onstk], 1
        mov [cs:rq_ss], ss
        mov [cs:rq_sp], sp
        push cs
        pop ss
        mov sp, rq_stack_top
        call .body
        cli
        mov ss, [cs:rq_ss]
        mov sp, [cs:rq_sp]
        mov byte [cs:rq_onstk], 0
        popf
        retf
.ownstk:
        call .body
        popf
        retf
.body:
        sti
        push ds
        push es
        les bx, [cs:reqptr]
        cmp byte [es:bx+2], 0
        jne .not0
        jmp init_fits                   ; INIT: is the whole driver in memory, then is386,
.asked: jnc .not0                       ; before the first 32-bit instruction
        push cs
        pop ds
        mov dx, msg_no386
        call print
        les bx, [cs:reqptr]
        mov byte [es:bx+0Dh], 0
        mov word [es:bx+0Eh], 0
        mov [es:bx+10h], cs
        mov word [es:bx+3], 810Ch
        pop es
        pop ds
        ret
.not0:  pushad
        les bx, [cs:reqptr]
        cmp byte [es:bx+2], 0
        jne .notinit
        jmp do_init
.notinit:
        mov word [es:bx+3], 8103h       ; unsupported character-device command
        popad
        pop es
        pop ds
        ret

; ---------------------------------------------------------------------------
; the controller's transaction, the aux interrupt bit asked for; IRQ 12's mask as it was
; before is kept for the core, which puts it back where it does not take the pad
kb_open:
        push ax
        push bx
        in al, 0A1h
        and al, 10h
        mov [cs:irq12_found], al
        mov bl, 1
        mov byte [cs:port_opened], 1    ; taken or not: an IRQ 12 may be latched
        call kbk_open
        pop bx
        pop ax
        ret

; A restart, Ctrl+Alt+Del through the BIOS's keyboard intercept or INT 19h, leaves the PC's
; devices as they are: the pad is put back to mouse mode first (design record 0058, section 9).
; Nothing is closed on the keyboard side. Every register and the flags are kept.
restart:
        call cp_settle
        pushf
        pushad
        cmp byte [cs:core_ok], 1
        jne .done
        cmp byte [cs:handover], 0
        jne .done
        mov eax, FN_SHUTDOWN
        mov ebx, SHUTDOWN_RESTART
        call callcore
.done:  popad
        popf
        ret

int19:  call restart
        KY_PLACE ..@ky_at_19            ; no Shift of ours for the next system (ky_bye)
        cli                             ; the next system loads over this memory
        call unhook
        jmp far [cs:old19]
old19   dd 0

; INT 19h: every pointer to a handler here goes back to what the handler replaced, so that
; none of ours runs in the next system's memory. The watch goes with INT 08h, so the pad's
; port is turned off first; the BIOS's pointing calls turn it on again.
unhook:
        pushf
        push ax
        push bx
        push cx
        push edx
        push si
        push di
        push es
        cmp byte [cs:handover], 0       ; Windows' enhanced mode has it: a DOS box restarts
        jne .vectors
        cmp byte [cs:kb_flags], 0       ; /NOKBC: nothing of the controller is ours
        je .vectors
        ; The watch is what would send a command still owed: the port off and the keyboard
        ; on are both taken before it goes, ten seconds being given to a busy controller, by the
        ; timer chip: IRQ 0 may be masked or in service here.
        ; A tick in between must not put the port on again: stood down, no trip running.
        mov byte [cs:kb_ae], 1
        test byte [cs:kb_flags], KBF_TOUCHED
        jz .service                     ; a start that never took the port
        mov byte [cs:kb_a7], 1
        and byte [cs:kb_state], ~KB_TRIP
        or byte [cs:kb_state], KB_STOOD
.service:
        ; INT 19h may come from an interrupt handler: every interrupt in service is ended, so
        ; that IRQ 12 can be taken below; and with a program's own timer rate, whose waits
        ; would be short: channel 0 back at the BIOS's divisor, in the mode it was found in.
        mov cx, 8
        mov al, 20h
.end:   out 0A0h, al
        out 20h, al
        dec cx
        jnz .end
        mov al, [cs:clk_m3]
        shl al, 1
        or al, 34h
        out 43h, al
        xor al, al
        out 40h, al
        out 40h, al
        call clk_begin
.owed:  mov si, kb_a7
        mov ah, 0A7h
        call kb_step
        cmp byte [cs:kb_a7], 0
        jne .wait
        mov si, kb_ae
        mov ah, 0AEh
        call kb_step
        cmp byte [cs:kb_ae], 0
        je .taken
.wait:  test byte [cs:kb_flags], KBF_TOUCHED
        jz .let
        call kb_drop
.let:   sti
        nop
        cli
        call clk_step
        cmp edx, KB_10S
        jb .owed
        mov al, 0AEh                    ; it takes nothing: written over what waits there, as
        out 64h, al                     ; a BIOS does, for when the controller is back
.taken: test byte [cs:kb_flags], KBF_TOUCHED
        jz .late
        call kb_drop
        mov al, [cs:core_ok]            ; INT 74h is ours in these two cases alone
        or al, [cs:keep_watch]
        jz .late
        ; An IRQ 12 still latched is taken by our handler, which ends it where no byte of
        ; the pad is there: left latched, the next system's handler would read port 60h
        ; and could take a key. So would a program's handler over ours: the vector is ours
        ; for that instant.
        push ds
        push eax
        xor ax, ax
        mov ds, ax
        push dword [74h*4]
        mov ax, cs
        shl eax, 16
        mov ax, int74
        mov [74h*4], eax
        in al, 21h
        push ax
        and al, 0FBh                    ; the second controller's line too
        out 21h, al
        in al, 0A1h
        and al, 0EFh
        out 0A1h, al
        sti
        nop
        nop
        cli
        pop ax
        out 21h, al
        pop dword [74h*4]
        pop eax
        pop ds
        mov ah, [cs:kb_found]           ; the mask as the start found it: a BIOS may open
        and ah, 10h                     ; IRQ 12 at the PC's start alone, not in C200h
        in al, 0A1h
        or al, ah
        out 0A1h, al
.late:  cmp byte [cs:kb_ae], 0          ; owed again in that window: within the same ten seconds
        je .vectors
        cmp edx, KB_10S
        jb .owed
.vectors:
        cmp byte [cs:handover], 0       ; a DOS box: the port is not its own
        jne .none
        cmp word [cs:ser_call], 0
        je .none
        call word [cs:ser_call]         ; ser_restart
.none:
        ; Every far pointer to a handler of ours in DOS's memory becomes what that handler
        ; replaced: the interrupt vectors, and the copies other programs keep of them. MS-DOS's
        ; stacks (STACKS=, on by default) take INT 08h, 09h and 74h over after this driver, and
        ; DOS's own INT 19h puts back what they had found: without this, our handlers. Four
        ; bytes that only look like one are changed too: nothing of this memory is used again.
        ; Not in the BIOS's own data at the end of that memory: up to INT 12h's size alone.
        cld
        xor bx, bx
        mov es, bx
        mov dx, [es:0413h]
        shl dx, 6
        sub dx, 0FFFh                   ; the last piece, which ends 16 bytes beyond
.segment:
        mov es, bx
        xor di, di
        call .scan
        mov di, 1
        call .scan
        cmp byte [cs:handover], 0       ; the rest of this memory is every DOS box's
        jne .out
        cmp bx, dx
        je .out
        add bx, 0FF0h                   ; the pieces overlap: a pointer lies whole in one
        cmp bx, dx
        jbe .segment
        mov bx, dx
        jmp short .segment
.out:   pop es
        pop di
        pop si
        pop edx
        pop cx
        pop bx
        pop ax
        popf
        ret
; the words of ES from DI on. Changes AX, CX, SI, DI.
.scan:  mov cx, 200h                    ; the vectors alone
        sub cx, di
        cmp byte [cs:handover], 0
        jne .more
        mov cx, 7FFFh
        cmp bx, dx
        jne .more
        mov cx, 7FF8h                   ; nothing above the end
        sub cx, di
.more:  mov ax, cs
        repne scasw
        jne .over
        cmp di, 4
        jb .next
        cmp byte [cs:handover], 0
        je .any
        test di, 3                      ; whole vectors alone
        jnz .next
.any:   mov ax, [es:di-4]
        not ax
        mov si, unhook_tab
.entry: cmp ax, [cs:si+2]
        je .ours
        add si, 4
        cmp si, unhook_end
        jb .entry
.next:  test cx, cx
        jnz .more
.over:  ret
.ours:  mov si, [cs:si]
        test si, si
        jz .next                        ; a row nobody has filled
        mov ax, [cs:si]
        mov [es:di-4], ax
        mov ax, [cs:si+2]
        mov [es:di-2], ax
        jmp short .next
; The pointer kept, and the handler with its bits turned over: as it is, with the next row's
; pointer beside it, it could look like a pointer to a handler.
unhook_tab:
        dw old08, 0FFFFh - (int08 - $$)
        dw old09, 0FFFFh - (int09 - $$)
        dw old13, 0FFFFh - (int13 - $$)
        dw old15, 0FFFFh - (int15 - $$)
..@ky_at_unhook:
        dw old15, 0FFFFh - (int15 - $$) ; once more; an I2C keyboard's INT 16h by ky_wire
        dw old19, 0FFFFh - (int19 - $$)
        dw old28, 0FFFFh - (int28 - $$)
        dw old2f, 0FFFFh - (int2f - $$)
        dw old2f, 0FFFFh - (cleanup_mux - $$)
        dw old74, 0FFFFh - (int74 - $$)
ser_row dw 0, 0                         ; the serial screen's line, where INIT has kept it
unhook_end:
ser_call dw 0                           ; ser_restart, the same

; the stand-down's line (unreached), once, from DOS's idle call
say_owed:
        cmp byte [cs:say_off], 0
        je .x
        mov byte [cs:say_off], 0
        push si
        mov si, msg_off
        call int2f.wsnotice
        pop si
.x:     ret
; DRAFT
msg_off         db 13, 10, 'RDCULAP: built-in pad off. Load the memory manager above RDCULAP in', 13, 10
                db 'CONFIG.SYS, then restart.', 13, 10, 0

; callcore: EAX = function index, EBX = argument. Returns EAX (-1 if busy/unavailable).
callcore:
        pushf
        cli
        cmp eax, FN_COUNT
        jae .busy
        cmp byte [cs:busy], 0
        jne .busy
        cmp byte [cs:core_ok], 1
        jne .busy
        mov byte [cs:busy], 1
        call kbw_enter
        push ds
        push es
        push fs
        push gs
        pushad
        mov [cs:call_fn], eax
        mov [cs:call_arg], ebx
        mov [cs:save_ss], ss
        mov [cs:save_sp], sp
        mov [cs:save_esp], esp
..@cc_switch:
        smsw ax
        test al, 1
        jnz .vcpi
        ; ---- real mode: raw switch with paging ----
        call a20_enable
        jc .unavailable
.a20ok:
        sgdt [cs:rm_gdtr]
        sidt [cs:rm_idtr]
        mov eax, cr3
        mov [cs:save_cr3], eax
        lgdt [cs:gdtr]
        lidt [cs:pm_idtr]
        mov eax, [cs:pd_phys]
        mov cr3, eax
        mov eax, cr0
        mov [cs:save_cr0], eax
        or eax, 80000001h
        mov cr0, eax
        jmp far dword [cs:pm_target]
.vcpi:
        test word [cs:cb+CB_FLAGS], CBF_VCPI
        jz .unavailable
        mov byte [cs:mode_vcpi], 1
        and byte [cs:gdt+SEL_TSS+5], 0FDh       ; TSS not busy
        mov esi, [cs:vcpi_sw_lin]
        mov ax, 0DE0Ch
        int 67h
        ; only reached if the switch failed
        mov byte [cs:mode_vcpi], 0
.unavailable:
        mov dword [cs:call_ret], -1
        call unreached
        jmp common_ret
.busy:
        popf
        mov eax, -1
        ret

; 16-bit protected-mode return path (CS = SEL_CODE16, base = driver)
rm16:
        mov ax, SEL_DATA16
        mov ds, ax
        mov es, ax
        mov fs, ax
        mov gs, ax
        mov ss, ax
        mov eax, cr0
        and eax, 7FFFFFFEh
        mov cr0, eax
        jmp far [cs:rm_target]
rm_real:
        mov ax, cs
        mov ds, ax
        mov eax, [save_cr3]
        mov cr3, eax
        lidt [rm_idtr]
        lgdt [rm_gdtr]
        mov ss, [save_ss]
        mov esp, [save_esp]
        call a20_restore
        jmp common_ret

vcpi_ret:                       ; back in V86 mode
        mov ax, cs
        mov ds, ax
        mov ss, [save_ss]
        mov esp, [save_esp]
common_ret:
        ; A wait inside the image: the interrupts that are pending are let in, the keyboard
        ; on and the pad's line masked, and the image goes on where it was. It stays
        ; marked busy, so none of them calls into it.
        cmp dword [cs:call_ret], CORE_YIELD
        jne .done
        call kbw_leave
        in al, 0A1h
        mov ah, al
        or al, 10h
        out 0A1h, al
        sti
        mov cx, 16
.open:  loop .open
        cli
        in al, 0A1h
        and al, 0EFh
        and ah, 10h
        or al, ah
        out 0A1h, al
        call kbw_enter
        jmp ..@cc_switch
.done:  mov byte [cs:busy], 0
        cmp dword [cs:call_ret], -1
        je .missed
        mov byte [cs:missing], 0
.missed:
        popad
        pop gs
        pop fs
        pop es
        pop ds
        mov eax, [cs:call_ret]
        cmp byte [cs:kb_wrote], 0
        je .untouched
        mov byte [cs:aq_off], 0         ; every set-up of the core's ends with the reports on
.untouched:
        call kbw_leave
        cmp byte [cs:kb_give_up], 0
        je .stands
        mov byte [cs:kb_give_up], 0
        call kbk_standdown
.stands:
        popf
        ret

; The image cannot be entered: A20 cannot be switched on, or a memory manager loaded after
; the driver runs the processor in V86 mode and the driver has no VCPI. A pad in its own
; protocol is then decoded by nothing: after a second of it the driver stands down (the
; BIOS and a mouse driver have the pad from then) and says so once. Changes EAX.
unreached:
        test byte [cs:cbx_mode], 1
        jz .x
        test byte [cs:kb_state], KB_STOOD
        jnz .x
        mov eax, [cs:irq0_n]
        cmp byte [cs:missing], 0
        jne .since
        mov byte [cs:missing], 1
        mov [cs:miss_from], eax
.x:     ret
.since: sub eax, [cs:miss_from]
        cmp eax, MISS_TICKS
        jb .x
        mov byte [cs:kb_give_up], 1
        mov byte [cs:say_off], 1
        ret

; A20 must be on for the raw switch (paging maps physical addresses 1:1 for the core).
; Outside of hardware interrupts this goes through the XMS driver (local enable/disable),
; so that HIMEM, and DPMI hosts that hook the XMS chain (HDPMI), keep track of the state.
; In a hardware interrupt HIMEM may be in the middle of its own A20 or block move code and
; must not be re-entered: there the fast A20 gate (port 92h) is used and put back as it
; was before the interrupt returns. CF set: A20 could not be enabled.
a20_check:                      ; CF clear when A20 is enabled
        push ds
        push es
        push ax
        xor ax, ax
        mov ds, ax
        not ax
        mov es, ax
        mov ax, [ds:0500h]
        cmp ax, [es:0510h]
        jne .on
        not word [ds:0500h]
        mov ax, [ds:0500h]
        cmp ax, [es:0510h]
        not word [ds:0500h]
        jne .on
        stc
        jmp .x
.on:    clc
.x:     pop ax
        pop es
        pop ds
        ret

a20_enable:
        mov byte [cs:a20_local], 0
        call a20_check
        jnc .ok
        cmp byte [cs:irq_onstk], 0
        jne .p92
        cmp dword [cs:xmsentry], 0
        je .p92
        mov ah, 05h
        call far [cs:xmsentry]
        cmp ax, 1
        jne .p92
        mov byte [cs:a20_local], 1
        call a20_check
        jnc .ok
        mov ah, 06h
        call far [cs:xmsentry]
        mov byte [cs:a20_local], 0
.p92:   in al, 92h
        cmp al, 0FFh
        je .fail
        mov [cs:a20_p92], al
        or al, 02h
        and al, 0FEh                    ; never pulse the reset bit
        out 92h, al
        call a20_check
        jc .p92fail
        mov byte [cs:a20_local], 2
.ok:    clc
        ret
.p92fail:
        mov al, [cs:a20_p92]
        and al, 0FEh
        out 92h, al
.fail:  stc
        ret

a20_restore:
        cmp byte [cs:a20_local], 1
        jne .p92
        mov ah, 06h
        call far [cs:xmsentry]
        ret
.p92:   cmp byte [cs:a20_local], 2
        jne .x
        mov al, [cs:a20_p92]
        and al, 0FEh
        out 92h, al
.x:     ret

; ---------------------------------------------------------------------------
; 32-bit protected mode part (CS = flat, EIP = driver linear + offset)
        bits 32
pm32:
        cld                     ; the interrupted code may run with DF = 1
        mov ax, SEL_DATA32
        mov ds, ax
        mov es, ax
        mov fs, ax
        mov gs, ax
        mov ss, ax
        ; Nothing may be pushed before ESP points to the core stack: ESP still holds the
        ; real-mode SP, and with the flat stack segment a push would land in DOS memory.
        ; The driver's linear address is patched into this instruction at init.
pm32_base:
        mov ebp, strict dword 0
        mov esp, [ebp+core_stack]
        push ebp
        push dword [ebp+call_arg]
        mov eax, [ebp+call_fn]
        call [ebp+corefn+eax*4]
        add esp, 4
        pop ebp
        mov [ebp+call_ret], eax
        cmp byte [ebp+mode_vcpi], 0
        jne .vback
        jmp SEL_CODE16:rm16
.vback:
        mov byte [ebp+mode_vcpi], 0
        ; the VCPI server reloads its own CR3 before reading the frame:
        ; the frame must live in conventional memory
        lea esp, [ebp+vstack_top]
        movzx eax, word [ebp+rm_seg]
        movzx ecx, word [ebp+save_ss]
        mov edx, [ebp+save_esp]
        push eax                ; GS
        push eax                ; FS
        push eax                ; DS
        push eax                ; ES
        push ecx                ; SS
        push edx                ; ESP
        push dword 00023002h    ; EFLAGS (VM, IOPL3)
        push eax                ; CS
        push dword vcpi_ret     ; EIP
        mov ax, 0DE0Ch
        call far dword [ebp+vcpi_pmentry]

; exception reporting while in protected mode: print and halt
%macro EXCSTUB 1
exc%1:  push strict dword %1
        jmp strict near exc_common
%endmacro
%assign i 0
%rep 32
EXCSTUB i
%assign i i+1
%endrep

exc_common:
        mov ax, SEL_DATA32
        mov ds, ax
        mov esi, [esp]          ; vector
        mov ebx, [esp+4]        ; error code or EIP
        mov ecx, [esp+8]
        mov edx, [esp+12]
        ; also on the first text line (white on red), for machines without port E9h/COM
        mov edi, 0B8000h
        push esi
        call pm_base
        lea esi, [eax+exc_text]
.t:     mov al, [esi]
        test al, al
        jz .td
        mov [edi], al
        mov byte [edi+1], 4Fh
        add edi, 2
        inc esi
        jmp .t
.td:    pop esi
        mov al, 'X'
        out 0E9h, al
        mov eax, esi
        call hex32
        mov eax, ebx
        call hex32
        mov eax, ecx
        call hex32
        mov eax, edx
        call hex32
        mov eax, cr2
        call hex32
.halt:  cli
        hlt
        jmp .halt

hex32:  push ecx
        mov ecx, 8
.l:     rol eax, 4
        push eax
        and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .d
        add al, 7
.d:     out 0E9h, al
        mov [edi], al
        mov byte [edi+1], 4Fh
        add edi, 2
        pop eax
        loop .l
        mov al, ' '
        out 0E9h, al
        mov [edi], al
        mov byte [edi+1], 4Fh
        add edi, 2
        pop ecx
        ret

; An NMI during a call into the image is returned from, not taken for a fault of ours.
nmi32:  iretd

; EAX = linear address of the driver (from the patched instruction at pm32_base)
pm_base:
        call .here
.here:  pop eax
        sub eax, .here - pm_base
        sub eax, pm_base
        ret

; written straight into text memory: the blanks reach the end of the first row
exc_text        db 'RDCULAP: internal error, please report these numbers'
                times 80 - ($ - exc_text) db ' '
                db '(vector, error/EIP, ..., CR2): ', 0

        bits 16

; ---------------------------------------------------------------------------
; 8042 injection queue drain (USB keyboard/mouse in DOS and standard mode). It runs from
; several interrupts (timer, INT 15h 4Fh inside the BIOS keyboard interrupt, the driver's
; requests) that can interrupt each other: the entry is taken and the queue advanced with
; interrupts off, so a nested call cannot send the same byte again and skip the next one
; (a lost E0 prefix turned arrow keys into keypad digits, a lost Shift or break code gave
; wrong or repeating keys).
kq_drain:
        KY_PLACE ..@ky_at_drain         ; the keys have rules of their own (ky_drain)
        pushf
        push ax
        push bx
        push cx
        cli
        cmp word [cs:rdch_plat_link+RL_STATE], RL_REFUSED
        jne .validate
        test word [cs:rdch_plat_link+RL_REFUSED_OPTS2], OPT2_NOPS2 | OPT2_NOTP
        jz .x
.validate:
        call aq_validate
        call irq12_route
        jc .x
        ; A BIOS callback can run before handover is set.
        cmp byte [cs:ws_shutdown], SHUTDOWN_RING_ONLY
        jne .handover
        cmp byte [cs:dos_poll], 0
        je .x
.handover:
        cmp byte [cs:handover], 0
        je .route
        cmp byte [cs:replay_drain], 0
        je .x
.route: cmp byte [cs:cbx_bios], 0
        jne .x
        in al, 64h
        test al, 03h
        jnz .x
        ; A driver can mask its IRQ while waiting for a controller reply.
        ; Leave that port's bytes queued until its interrupt is open again.
        in al, 21h
        test al, 02h
        jnz .aux
..@ky_at_keys:
        times 2 nop                     ; and then a jump to .aux
        mov bl, [cs:cb+CB_KQTAIL]
        cmp bl, [cs:cb+CB_KQHEAD]
        je .aux
        xor bh, bh
        shl bx, 1
        mov ax, [cs:cb+CB_KQ+bx]
        jmp .ok
.aux:   cmp byte [cs:replay_drain], HANDOVER_CHECK
        je .x
        test al, 04h
        jnz .x
        cmp byte [cs:cbx_mode], 0
        jne .x
        mov bl, [cs:aq_tail]
        cmp bl, [cs:aq_head]
        je .x
        in al, 0A1h
        test al, 10h
        jnz .x
        xor bh, bh
        mov al, [cs:aq_bytes+bx]
        mov ah, 0D3h
.ok:                                    ; AH = the command, AL = the data byte
        call kbk_write
        jc .timeout                     ; the entry stays queued
        cmp ah, 0D3h
        jne .keyboard
        inc byte [cs:aq_tail]
        jmp .x
.keyboard:
        shr bx, 1
        inc bl
        cmp bl, KQLEN
        jb .s
        xor bl, bl
.s:     mov [cs:cb+CB_KQTAIL], bl
.x:     pop cx
        pop bx
        pop ax
        popf
        clc
        ret
.timeout:
        pop cx
        pop bx
        pop ax
        popf
        stc
        ret

; The foreign queue belongs to the route that passed admission. Check
; it even when a masked IRQ or busy controller prevents replay.
aq_validate:
        mov al, [cs:aq_head]
        cmp al, [cs:aq_tail]
        je .done
        call live_routes
        jc .drop
        cmp byte [cs:cbx_mode], 0
        jne .drop
        push eax
        mov eax, [cs:cb+CB_FLAGS]
        and eax, AUX_OWNER_FLAGS
        cmp eax, [cs:aq_flags]
        jne .restore
        test byte [cs:cb+CB_FLAGS+3], CBF_PEER33
        jz .vector
        cmp al, al                      ; INT 33h is RDCUDOS's, as agreed
        jmp short .restore
.vector:
        push ds
        xor ax, ax
        mov ds, ax
        mov eax, [cs:aq_mouse]
        cmp eax, [33h*4]
        jne .mouse_done
        test eax, eax
        jz .mouse_done
        push es
        les bx, [33h*4]
        cmp byte [es:bx], 0CFh
        pop es
.mouse_done:
        pop ds
.restore:
        pop eax
        je .done
.drop:  mov [cs:aq_tail], al
.done:  ret

; ---------------------------------------------------------------------------
; Track successful BIOS pointing-device calls, including retirement during hand-over.
; C2h calls still reach the previous handler with their original input flags.
int15:
        ; A private probe proves that INT 15h C2h calls still reach this
        ; handler through whatever was hooked above it.
        cmp ax, PROBE15_AX
        jne .c2
        cmp bx, HID_MX_BX
        jne .c2
        cmp cx, HID_MX_CX
        jne .c2
        xchg bx, cx
        clc
        IRETRES
.c2:    pushf
        cmp ax, 4F53h                   ; the keyboard intercept: Del's make code
        jne .nodel
        push ds
        push ax
        xor ax, ax
        mov ds, ax
        mov al, [417h]                  ; Ctrl and Alt, both held
        and al, 0Ch
        cmp al, 0Ch
        pop ax
        pop ds
        jne .nodel
        call restart
.nodel: KY_PLACE ..@ky_at_15            ; the bytes of AH=4Fh (ky_seen)
        cmp ah, 53h
        je .apm
        cmp ah, 0C2h
        jne .chain
        call kbw_pass
        jnc .track
        cmp byte [cs:ux_state], UX_COMMITTED
..@ky_at_c2:
        jne near .chain                 ; the relay's client is followed after a stand-down too
.track: popf
        call cp_settle
        push ax
        push bx
        push es
        pushf
        inc byte [cs:cbx_bios]
        call far [cs:old15]
        pushf
        cli
        pusha
        mov bp, sp
        dec byte [cs:cbx_bios]
        inc byte [cs:cbx_bioscnt]
        push eax
        mov eax, [cs:irq0_n]
        mov [cs:aq_bios_tsc], eax
        mov dword [cs:aq_bios_tsc+4], 1 ; a stamp is there
        pop eax
        test word [bp+16], 1
        jnz .return
        call ux_status
        mov ax, [bp+22]         ; input AX, BX and ES above BIOS output flags
        cmp al, 05h             ; 05h and 01h leave the pad reset, its reports off
        je .quiet
        cmp al, 01h
        je .quiet
        cmp al, 00h
        jne .told
        cmp byte [bp+21], 0
        jne .talks
.quiet: mov byte [cs:aq_off], 1
        jmp short .told
.talks: mov byte [cs:aq_off], 0
.told:
        cmp al, 07h
        jne .n7
        ; Packets queued for the previous registration cannot follow it.
        mov bx, [bp+20]
        mov [cs:cbx_fn], bx
        mov bx, [bp+18]
        mov [cs:cbx_fn+2], bx
        or bx, [bp+20]
        jnz .newcb
        and word [cs:cb+CB_FLAGS], ~CBF_AUXBIOS
        jmp .newcb
.n7:    cmp al, 05h
        jne .n5
        mov bh, [bp+21]
        mov [cs:cbx_psize], bh
        jmp .reset
.n5:    cmp al, 04h
        je .device_id
        cmp al, 01h
        jne .enable
        mov byte [cs:aq_device_id], 0
        jmp .reset
.enable:
        cmp al, 00h
        jne .return
        cmp byte [bp+21], 0
        je .off
        test word [cs:cb+CB_FLAGS], CBF_AUXBIOS
        jnz .dropaux
        or word [cs:cb+CB_FLAGS], CBF_AUXBIOS
        jmp .newcb
.device_id:
        mov al, [cs:aq_device_id]
        cmp al, bh
        je .return
        mov [cs:aq_device_id], bh
        cmp al, 4
        je .format_changed
        cmp bh, 4
        jne .return
.format_changed:
        ; Packets already queued may use the previous wheel format.
        mov al, [cs:cbx_ph]
        mov [cs:cbx_pt], al
        jmp .return
.reset: inc byte [cs:aq_reset]
.off:   test word [cs:cb+CB_FLAGS], CBF_AUXBIOS
        jz .dropaux
        and word [cs:cb+CB_FLAGS], ~CBF_AUXBIOS
.newcb: call bios_output_changed
        jmp .return
.dropaux:
        mov al, [cs:aq_head]
        mov [cs:aq_tail], al
.return:
        popa
        popf
        lea sp, [esp+6]
        IRETRES
.chain: popf
        jmp far [cs:old15]
; APM's real mode calls, as RDCUDOS.SYS watches them: 5307h standby or suspend of all
; devices, which returns after the resume, and the resume events 530Bh returns. The pad may
; have lost its set-up: the next polls make it again.
.apm:   cmp ax, 5307h
        jne .event
        cmp bx, 1
        jne .chain
        cmp cx, 1
        jb .chain
        cmp cx, 2
        ja .chain
        popf
        pushf
        call far [cs:old15]
        pushf
        jc .left                        ; no suspend was made
        jmp short .resumed
.event: cmp ax, 530Bh
        jne .chain
        popf
        pushf
        call far [cs:old15]
        pushf
        jc .left
        cmp bx, 3                       ; normal resume
        je .resumed
        cmp bx, 4                       ; critical resume
        je .resumed
        cmp bx, 0Bh                     ; standby resume
        jne .left
.resumed:
        mov byte [cs:apm_left], APM_TRIES
        inc byte [cs:ky_res]
.left:  popf
        IRETRES

bios_output_changed:
        mov byte [cs:aq_delivered], 0
        mov byte [cs:ux_held], 0        ; the relay's buttons were another handler's
        inc byte [cs:aq_cbgen]
        mov al, [cs:cbx_ph]
        mov [cs:cbx_pt], al
        mov al, [cs:aq_head]
        mov [cs:aq_tail], al
        ret

; beside RDCUDOS.SYS
%include "rdculapx.inc"
%include "rdculapq.inc"

; DOS discovery and inherited mailbox registration, plus the Windows broadcasts.
%include "rdculapw.inc"
win30on         db 0

int2f:
        cmp byte [cs:win30on], 0
        je .now30
        WIN30_INT2F old2f
.now30: cmp ax, 1605h
        jne .notstart
        call cp_prove
        call cp_settle
        jmp .winstart
.notstart:
        cmp ax, 1606h
        je .winexit
        cmp ah, [cs:mplex]
        jne .chain
        cmp al, 00h
        jne .mailbox
        mov al, 0FFh
        mov bx, HID_MX_BX
        mov cx, HID_MX_CX
        mov dx, HID_MX_API
        push cs
        pop es
        mov di, cb
        iret
.mailbox:
        cmp al, 03h
        jne .chain
        cmp byte [cs:handover], 0
        jne .chain
        mov al, [cs:aq_head]
        mov [cs:aq_tail], al
        ; Align the old mailbox bit with the registration request in BL.
        mov al, [cs:cb+CB_FLAGS+1]
        shr al, 2
        xor al, bl
        test al, 4
        jz .same_mbox
        inc byte [cs:aq_mbgen]
.same_mbox:
        and word [cs:cb+CB_FLAGS], ~(CBF_WHEEL4 | CBF_AUXWIN | CBF_MBOX)
        test bl, 4
        jz .r3a
        or word [cs:cb+CB_FLAGS], CBF_MBOX
.r3a:
        test bl, 1
        jz .r3
        or word [cs:cb+CB_FLAGS], CBF_WHEEL4
.r3:    test bl, 2
        jz .r3b
        or word [cs:cb+CB_FLAGS], CBF_AUXWIN
.r3b:   mov cl, [cs:cbx_mode]           ; CX 1: the PS/2 device is not read here, and a driver
        and cx, 1                       ; of Windows may read it through the BIOS
        xor cl, 1
        xor ax, ax
        iret

.winstart:
        test dx, 1
        jz .wsenh
        push ax
        mov al, [cs:aq_head]
        mov [cs:aq_tail], al
        pop ax
        or byte [cs:cb+CB_FLAGS+2], CBF_WINSTD >> 16
        inc byte [cs:aq_mbgen]
        call .wxneutral
        jmp .chain
.wsenh:
        cmp byte [cs:core_ok], 1
        jne .wsveto
        cmp byte [cs:handover], 0
        jne .wsalready
        cmp byte [cs:resume_pending], 0
        jne .wsveto
        KY_PLACE ..@ky_at_enh           ; no Windows without a keyboard (ky_enh)
        cmp byte [cs:auxdeliv], 0
        jne .wsfailed
        cmp byte [cs:cbx_bios], 0
        jne .wsfailed
        cmp byte [cs:irq_onstk], 0
        jne .wsfailed
        cmp byte [cs:bios_irq_depth], 0
        jne .wsfailed
        call probe_platform_irq12
        call probe15
        call publish_routes
        mov byte [cs:ws_shutdown], 0
        cmp byte [cs:aux_unverified], 0
        jne .wspause
        cmp byte [cs:aq_routes], 1
        je .wspause
        cmp word [cs:platform_seg], 0
        je .wscheck
        call irq12_route
        jnc .wscheck
        ; An opaque foreign hook may go away at enhanced exit.
        mov byte [cs:ws_shutdown], SHUTDOWN_RING_ONLY
        jmp .wspause
.wscheck:
        cmp byte [cs:cbx_mode], 0
        jne .wsroute
.wspause:
        ; RDCULAP.386 takes the port only from a pad that was ours here and that
        ; the core names for it: a Synaptics pad, without /NOENHTP.
        and byte [cs:cb+CB_FLAGS+2], ~(CBF_PADENH >> 16)
        test byte [cs:cb+CB_FLAGS+2], CBF_ENHPAD >> 16
        jz .wsnopad
        test byte [cs:cbx_mode], 1
        jz .wsnopad
        or byte [cs:cb+CB_FLAGS+2], CBF_PADENH >> 16
.wsnopad:
        ; and HID over I2C where the module here serves a device (what it told of them)
        mov byte [cs:ws_i2c], 0
        cmp byte [cs:peer_published], 1
        jne .wsnoi2c
        cmp word [cs:peer_block+RDCH_PEER_EVIDENCE_COUNT_OFF], 0
        je .wsnoi2c
        mov byte [cs:ws_i2c], 1
.wsnoi2c:
        mov byte [cs:dos_poll], 0
        call peer_capable
        jne .wsretry
        mov byte [cs:handover], HANDOVER_CHECK
.wsretry:
        push ax
        mov al, [cs:cbx_mode]
        or [cs:ws_had_pad], al
        pop ax
        pushad
        push ds
        push es
        mov eax, FN_SHUTDOWN
        movzx ebx, byte [cs:ws_shutdown]
        cmp byte [cs:handover], HANDOVER_CHECK
        jne .wsvalidate
        or ebx, SHUTDOWN_PREPARE
.wsvalidate:
        call callcore
        mov [cs:ws_result], al          ; 0 success, 1 controller, 2 route, 3 transient
        pop es
        pop ds
        popad
        cmp byte [cs:ws_result], 1
        je .wscontroller
        cmp byte [cs:ws_result], 2
        je .wsroute
        cmp byte [cs:ws_result], 3
        je .wscallback
        cmp byte [cs:ws_result], 0
        jne .wscore
        cmp byte [cs:handover], HANDOVER_CHECK
        je .wschain_ready
        call aux_deliver
        mov byte [cs:handover], 1
        call .wsdrain
.wschain_ready:
        pushf
        call far [cs:old2f]
        test cx, cx
        jnz .wsrollback
        cmp byte [cs:handover], HANDOVER_CHECK
        jne .wsaccepted
        ; The lower chain accepted before the resident replayed its scans.
        call .wsdrain
        pushad
        mov byte [cs:handover], 1
        call publish_routes
        mov eax, FN_SHUTDOWN
        movzx ebx, byte [cs:ws_shutdown]
        or ebx, SHUTDOWN_COMMIT
        call callcore
        mov byte [cs:handover], 2       ; permit only the final callback drain
        call aux_deliver
        mov byte [cs:handover], 1
        call peer_withdraw
        popad
.wsaccepted:
        ; The lower chain accepted. DOS can no longer replay these scans.
        cmp byte [cs:ws_had_pad], 0
        je .wsclosed
        push cx                         ; the answer to Windows
        ; Where RDCULAP.386 is to read the pad, the aux interrupt bit stays on: a BIOS that
        ; found a USB mouse serves Windows' calls with that one and never sets the bit.
        cmp byte [cs:sis_ready], 0
        je .wsasfound
        test byte [cs:cb+CB_FLAGS+2], CBF_PADENH >> 16
        jz .wsasfound
        or byte [cs:kb_found], 02h
.wsasfound:
        xor cl, cl
        call kbk_close
        pop cx
        mov byte [cs:ws_closed], 1
        mov byte [cs:ws_had_pad], 0
.wsclosed:
        KY_PLACE ..@ky_at_win           ; the releases of the I2C keyboard's keys (ky_flush)
        push ax
        mov al, [cs:cb+CB_KQHEAD]
        mov [cs:cb+CB_KQTAIL], al
        pop ax
        push ax
        push bx
        mov ah, 62h                     ; the program that asks (win_ended)
        int 21h
        mov [cs:ws_psp], bx
        mov byte [cs:ws_none], 0
        pop bx
        pop ax
        cmp byte [cs:sis_ready], 0
        je .wsret
        ; RDCULAP.386 is offered only where it has a device to read (design record 0060, section 4)
        test byte [cs:cb+CB_FLAGS+2], CBF_PADENH >> 16
        jnz .wsoffer
        test byte [cs:cb+CB_FLAGS+3], CBF_I2CKBD
        jnz .wsoffer
        cmp byte [cs:ws_i2c], 0
        je .wsret
.wsoffer:
        mov [cs:sis_next], bx
        mov [cs:sis_next+2], es
        push cs
        pop es
        mov bx, sis
        jmp .wsret
.wscallback:
        ; Finish the abandoned pad's output before pausing the ring.
        cmp byte [cs:aux_unverified], 0
        jne .wscbcheck
        cmp byte [cs:ws_shutdown], SHUTDOWN_RING_ONLY
        jne .wsfailed
.wscbcheck:
        push ax
        mov al, [cs:cbx_pt]
        cmp al, [cs:cbx_ph]
        pop ax
        je .wsfailed
        call aux_deliver
        jmp .wsretry
.wsrollback:
        cmp byte [cs:handover], HANDOVER_CHECK
        je .wsrestore

        push ebx
        mov ebx, 1                      ; lower startup veto
        call .wxresume
        pop ebx
        jmp .wsdeclined
.wsalready:
        ; Windows started again before the prompt had told that the last one is gone
        ; (win_ended): the pad is given back already, and the VxD is offered as the first time.
        pushf
        call far [cs:old2f]
        test cx, cx
        jnz .wsdeclined
        jmp .wsclosed
.wscontroller:
        push si
        mov si, .wsmessage
        call .wsnotice
        pop si
        jmp .wsfailed
.wscore:
        push si
        mov si, .wscoremsg
        call .wsnotice
        pop si
        jmp .wsfailed
.wsroute:
        push si
        mov si, .wsroutemsg
        call .wsnotice
        pop si
.wsfailed:
        mov cx, 1
.wsrestore:
        mov byte [cs:handover], 0
        mov byte [cs:dos_poll], 1
        jmp short .wsdeclined
.wsveto:
        mov cx, 1
.wsdeclined:
        mov byte [cs:ws_had_pad], 0
        mov byte [cs:win30enh], 0
.wsret: iret
.chain: jmp far [cs:old2f]

; Use the active display even when screen logging is disabled.
.wsnotice:
        pushad
        push ds
        push es
        mov ah, 0Fh
        int 10h
        mov bl, 07h
.char:  mov al, [cs:si]
        inc si
        test al, al
        jz .printed
        mov ah, 0Eh
        int 10h
        jmp .char
.printed:
        pop es
        pop ds
        popad
        ret
.wsmessage db 'Cannot hand over PS/2. The keyboard controller is not responding.', 13, 10, 0
.wsroutemsg db 'Cannot hand over PS/2. Another program is using the pointing device.', 13, 10, 0
.wscoremsg db 'Cannot hand over PS/2. The driver could not be reached.', 13, 10, 0

; The protected-mode core cannot dispatch hardware IRQs. Let real mode
; replay and refill within one budget, including the last output byte.
.wsdrain:
        pushf
        pushad
        cmp byte [cs:aux_unverified], 0
        jne .wsdone
        cmp byte [cs:ws_shutdown], SHUTDOWN_RING_ONLY
        je .wsdone
        cmp word [cs:rdch_plat_link+RL_STATE], RL_REFUSED
        jne .wsstart
        test word [cs:rdch_plat_link+RL_REFUSED_OPTS2], OPT2_NOPS2 | OPT2_NOTP
        jz .wsdone
.wsstart:
        mov al, [cs:handover]
        mov [cs:replay_drain], al
        call clk_begin
        sti
.wsbyte:
        call kq_drain
        mov al, [cs:cb+CB_KQTAIL]
        cmp al, [cs:cb+CB_KQHEAD]
        jne .wswait
        ; Client-free acceptance drains scans already queued by DOS.
        cmp byte [cs:handover], HANDOVER_CHECK
        je .wslast
        mov eax, FN_SHUTDOWN
        mov ebx, 1
        call callcore
        mov al, [cs:cb+CB_KQTAIL]
        cmp al, [cs:cb+CB_KQHEAD]
        jne .wswait
        mov al, [cs:aq_tail]
        cmp al, [cs:aq_head]
        jne .wswait
.wslast:
        in al, 64h
        test al, 01h
        jz .wsdone
        call clk_step
        cmp edx, 250 * 1193
        jb .wslast
        jmp .wsdone
.wswait:
        call clk_step
        cmp edx, 250 * 1193
        jb .wsbyte
.wsdone:
        cli
        mov byte [cs:replay_drain], 0
        cmp byte [cs:handover], HANDOVER_CHECK
        je .wsdrained
        mov al, [cs:aq_head]
        mov [cs:aq_tail], al
.wsdrained:
        popad
        popf
        ret

.winexit:
        test dx, 1
        jz .wxenh
        push ax
        mov al, [cs:aq_head]
        mov [cs:aq_tail], al
        pop ax
        and byte [cs:cb+CB_FLAGS+2], ~(CBF_WINSTD >> 16)
        inc byte [cs:aq_mbgen]
        call .wxneutral
        jmp .wxrefresh
.wxenh:
        cmp byte [cs:handover], 0
        je .wxrefresh
        pushf
        call far [cs:old2f]
        call keys_first
        mov byte [cs:peer_refresh], 1
        push ebx
        mov ebx, 0                      ; enhanced exit
        call .wxresume
        pop ebx
.wxret: IRETRES
.wxrefresh:
        call peer_capable
        jne .chain
        pushf
        call far [cs:old2f]
        mov byte [cs:peer_refresh], 1
        jmp short .wxret
.wxresume:
        pushf
        pushad
        call probe_platform_irq12
        call probe15                    ; INT 15h with the caller's interrupt flag
        cli
        jnc .reachable
        ; A bypassing chain can retire the callback without calling int15.
        mov dword [cs:cbx_fn], 0
        and word [cs:cb+CB_FLAGS], ~CBF_AUXBIOS
        call bios_output_changed
.reachable:
        lea eax, [ebx+1]
        mov [cs:resume_pending], al
        call resume_dos
        mov byte [cs:handover], 0
        mov byte [cs:dos_poll], 1
        popad
        popf
        ret

.wxneutral:
        cmp byte [cs:core_ok], 1
        jne .neutral_done
        cmp byte [cs:handover], 0
        jne .neutral_done
        cmp byte [cs:irq_onstk], 0
        jne .neutral_done
        pushad
        push dword FN_SHUTDOWN
        pop eax
        push dword SHUTDOWN_NEUTRAL
        pop ebx
        call callcore
        popad
        jmp aux_deliver
.neutral_done:
        ret

; The core's first controller transaction would save a key that waits now and
; put it back behind keys the keyboard sends after it. A Shift press then came
; after its own release and stayed down. When the keyboard interrupt is open and
; pending, let it have its key first. The pointer's interrupt stays shut
; meanwhile: its handler could take the key. Nothing is read from the keyboard
; controller but its status: the port may belong to another program.
keys_first:
        pushf
        push ax
        push cx
        cli
        in al, 0A1h
        mov ah, al
        or al, 10h                      ; IRQ 12 alone: the handler may need others
        out 0A1h, al
        mov cx, 4000
.wait:  in al, 21h
        test al, 02h
        jnz .taken
        mov al, 0Ah                     ; read the pending requests
        out 20h, al
        in al, 20h
        test al, 02h
        jz .taken
        in al, 64h
        and al, 21h
        cmp al, 01h
        jne .taken                      ; no byte, or the pointer's
        sti
        nop
        cli
        loop .wait
.taken: in al, 0A1h                     ; a handler may have changed it
        and al, 0EFh
        and ah, 10h
        or al, ah
        out 0A1h, al
        pop cx
        pop ax
        popf
        ret

; Ring resume is independent of PS/2 reacquisition. The core retries PS/2.
resume_dos:
        call publish_routes
        cmp byte [cs:aq_routes], 1
        jne .foreign
        test byte [cs:cb+CB_FLAGS+3], CBF_PEER33
        jnz .resume                     ; INT 33h is RDCUDOS's, as agreed
        push ds
        push es
        xor ax, ax
        mov ds, ax
        mov eax, [33h*4]
        test eax, eax
        jz .mouse_checked
        les di, [33h*4]
        cmp byte [es:di], 0CFh          ; IRET is an unclaimed vector
.mouse_checked:
        pop es
        pop ds
        je .resume
.foreign:
        or ebx, 2
.resume:
        cmp byte [cs:ws_closed], 0
        je .opened
        call kb_open
        mov eax, -1
        jc .done                        ; still pending, tried again
        mov byte [cs:ws_closed], 0
.opened:
        mov eax, FN_RESUME
        call callcore
        test eax, eax
        js .done
        ; Return 1 resumes the ring and leaves PS/2 reacquisition to the core.
        mov byte [cs:resume_pending], 0
.done:  ret

live_routes:
        call irq12_route
        jc .done
        push eax
        push ds
        xor ax, ax
        mov ds, ax
        mov eax, [15h*4]
        rol eax, 16
        cmp ax, [cs:ux_seg15]           ; RDCUDOS on top: it passes C2h on to int15
        je .known
        rol eax, 16
        test eax, eax
        jz .unknown
        cmp eax, [cs:rt15_vec]          ; 0 where no probe reached int15
        jmp short .known
.unknown:
        cmp al, 1                       ; ZF clear
.known: pop ds
        pop eax
        jne .foreign
        test word [cs:cb+CB_FLAGS], CBF_VXD
        jnz .foreign
        clc
.done:  ret
.foreign:
        stc
        ret

; DOS STACKS and other sharing headers can lead back to our exact handler. Another program's
; is believed where its vector is proved. Not while the pad's answer is awaited.
irq12_route:
        push ax
        push bx
        push cx
        push dx
        push si
        push di
        push ds
        push es
        mov byte [cs:cp_way], 0
        cmp byte [cs:cp_left], 0
        jne .foreign
        cmp byte [cs:aux_unverified], 0
        jne .foreign
        xor ax, ax
        mov ds, ax
        les di, [74h*4]
        xor bx, bx
        call walk_irq12
        jnc .done
        call cp_known
        mov byte [cs:cp_way], 1
        jnc .done
        call note_opaque_irq12
.foreign:
        stc
.done:  pop es
        pop ds
        pop di
        pop si
        pop dx
        pop cx
        pop bx
        pop ax
        ret

; Start at ES:DI. BX is nonzero at INIT, when the BIOS region ends the
; walk. Carry is clear at our exact handler. Otherwise CX
; is zero at the walk limit, or DX names the terminal segment. SI is
; nonzero if a valid sharing header in the admitted segment was followed.
walk_irq12:
        xor si, si
        mov cx, 8
.hop:   mov ax, cs
        mov dx, es
        cmp dx, ax
        jne .shared
        cmp di, int74
        je .irq
.shared:
        cmp dx, [cs:ux_seg]             ; RDCUDOS passes IRQ 12 on to int74
        je .irq
        test bx, bx
        jz .header
        cmp dx, 0F000h
        jae .opaque
.header:
        test dx, dx
        jz .opaque
        cmp di, 0FFF8h                  ; Entire eight-byte prefix must fit.
        ja .opaque
        cmp byte [es:di], 0EBh
        jne .opaque
        cmp word [es:di+6], 424Bh       ; 'KB'
        jne .opaque
        cmp dx, [cs:platform_seg]
        jne .forward
        inc si
.forward:
        les di, [es:di+2]
        loop .hop
.opaque:
        stc
        ret
.irq:   clc
        ret

; DX is the opaque handler's segment when CX is nonzero.
; Opaque hooks outside the admitted segment can be removed at runtime.
note_opaque_irq12:
        cmp word [cs:platform_seg], 0
        je .done
        test cx, cx
        jz .latch
        cmp dx, [cs:platform_seg]
        jne .done
.latch: mov byte [cs:aux_unverified], 1
.done:  ret

; Enhanced-mode broadcasts can precede the first DOS idle scan.
probe_platform_irq12:
        cmp word [cs:platform_seg], 0
        jne .done
        pushad
        push ds
        push es
        call ring_scan_platform
        pop es
        pop ds
        popad
.done:  ret

; The route result for the core, which cannot read real-mode chains.
publish_routes:
        push ax
        call live_routes
        setnc al
        cmp byte [cs:aux_unverified], 0
        je .publish
        mov al, AUX_ROUTE_UNVERIFIED
.publish:
        mov [cs:aq_routes], al
        call cp_publish
        mov [cs:aq_chain], al
        ; whose INT 33h is: RDCUDOS's is agreed, another driver's over it is not
        push ds
        xor ax, ax
        mov ds, ax
        mov ax, [33h*4+2]
        pop ds
        and byte [cs:cb+CB_FLAGS+3], ~CBF_PEER33
        cmp ax, [cs:ux_dos]
        jne .mouse
        or byte [cs:cb+CB_FLAGS+3], CBF_PEER33
.mouse: pop ax
        ret

; Task level only (it calls INT 15h): record the INT 15h vector when a
; private probe still reaches int15. CF set if it did not reach.
probe15:
        pushad
        push ds
        push es
        xor ax, ax
        mov ds, ax
        mov eax, [15h*4]
        mov [cs:rt15_tried], eax
        mov ax, PROBE15_AX
        mov bx, HID_MX_BX
        mov cx, HID_MX_CX
        int 15h
        cmp bx, HID_MX_CX
        jne .unreachable
        cmp cx, HID_MX_BX
        jne .unreachable
        xor ax, ax
        mov ds, ax
        mov eax, [15h*4]
        ; A replacement installed during the call has not been probed.
        cmp eax, [cs:rt15_tried]
        jne .unreachable
        mov [cs:rt15_vec], eax
        clc
        jmp .done
.unreachable:
        ; The same wrapper can stop chaining without changing its vector.
        mov dword [cs:rt15_vec], 0
        stc
.done:  pop es
        pop ds
        popad
        ret

; ---------------------------------------------------------------------------
; timer: drive the DOS-mode core
int08:
        inc dword [cs:irq0_n]           ; first, before it chains: the PIT clock's N
        pushf
        call far [cs:old08]
        call kbw_tick
        KY_PLACE ..@ky_at_08            ; ky_tick
        call cp_tick
        cmp byte [cs:dos_poll], 0
        je .x
        cmp byte [cs:busy], 0
        jne .x
        cmp byte [cs:irq_onstk], 0
        jne .x
        call kq_drain
        call dos_safe
        jc .x
        call do_poll
%ifdef EVENT_RING
        call ring_idle_retry
%endif
.x:
        call ux_tick
        iret

; DOS idle: DOS is waiting for console input and may be interrupted safely
; Windows gone without a 1606h, after a crash (design record 0060, section 7). At DOS's idle
; call, once a second at most: two answers that 386 enhanced mode does not run, with another
; program running than the one that sent 1605h, and the pad is taken again as at 1606h. In a
; virtual machine Windows answers for itself; in its loader the program is still the same.
; Every register is kept.
win_ended:
        cmp byte [cs:handover], 1
        jne .r
        push eax
        push ebx
        push ecx
        push edx
        push esi
        push edi
        push ebp
        push ds
        push es
        mov ax, [cs:irq0_n]
        mov bx, ax
        sub bx, [cs:ws_ask]
        cmp bx, 19
        jb .x
        mov [cs:ws_ask], ax
        mov ax, 1600h
        int 2Fh
        test al, 7Fh                    ; 0 or 80h: no
        jnz .runs
        mov ah, 62h
        int 21h
        cmp bx, [cs:ws_psp]
        je .runs
        inc byte [cs:ws_none]
        cmp byte [cs:ws_none], 2
        jb .x
        mov byte [cs:win30enh], 0
        call keys_first
        mov byte [cs:peer_refresh], 1
        xor ebx, ebx                    ; as 1606h
        call int2f.wxresume
.runs:  mov byte [cs:ws_none], 0
.x:     pop es
        pop ds
        pop ebp
        pop edi
        pop esi
        pop edx
        pop ecx
        pop ebx
        pop eax
.r:     ret

int28:
        pushf
        call far [cs:old28]
        cmp byte [cs:in13], 0
        jne .x
        call win_ended
        call say_owed
        KY_PLACE ..@ky_at_28            ; ky_say
        cmp byte [cs:dos_poll], 0
        je .poll
        cmp byte [cs:handover], 0
        jne .poll
        ; Probe a changed vector once: a failed probe is not repeated at
        ; every idle call while the vector stays the same.
        push eax
        push ds
        xor ax, ax
        mov ds, ax
        mov eax, [15h*4]
        pop ds
        cmp eax, [cs:rt15_vec]
        je .same
        cmp eax, [cs:rt15_tried]
        je .same
        call probe15
.same:  pop eax
%ifdef EVENT_RING
        call ring_idle_retry
%endif
.poll:  pushf
        cli
        call do_poll
        popf
.x:     call ux_tick
        iret

; BIOS disk calls must not be interrupted by a mode switch: count them
int13:
        inc byte [cs:in13]
        pushf
        call far [cs:old13]
        pushf
        dec byte [cs:in13]
        popf
        IRETRES

; CF clear when the interrupted code may be suspended for a poll: DOS is not inside
; a function (InDOS, critical error) and no BIOS disk call is in progress. DOS calls
; HIMEM and the BIOS from inside its functions; a mode switch in the middle of those
; (A20 handling, block moves, BIOS 32-bit transitions) is not safe.
dos_safe:
        cmp byte [cs:in13], 0
        jne .no
        push ds
        push bx
        lds bx, [cs:indos_ptr]
        cmp word [bx-1], 0
        pop bx
        pop ds
        jne .no
        clc
        ret
.no:    stc
        ret

; poll the core on the private stack; interrupts disabled
do_poll:
        cmp byte [cs:dos_poll], 0
        je .x
        cmp byte [cs:handover], 0
        jne .x
        test word [cs:cb+CB_FLAGS], CBF_VXD
        jnz .x
        cmp byte [cs:busy], 0
        jne .x
        cmp byte [cs:cbx_bios], 0
        jne .x
        cmp byte [cs:irq_onstk], 0
        jne .x
        mov byte [cs:irq_onstk], 1
        mov [cs:irq_ss], ss
        mov [cs:irq_sp], sp
        push cs
        pop ss
        mov sp, irq_stack_top
        pushad
        push ds
        push es
        movzx ebx, byte [cs:resume_pending]
        test ebx, ebx
        jz .poll
        dec ebx
        call resume_dos
        test eax, eax
        js .restore
        jmp .run
.poll:  call publish_routes
        cmp byte [cs:apm_left], 0
        je .run
        call apm_resume
.run:   mov al, [cs:cbx_mode]
        and al, 1
        mov [cs:cp_had], al
        mov eax, FN_POLL
        xor ebx, ebx
        call callcore
        call kq_drain
        call cp_after
.restore:
        pop es
        pop ds
        popad
        mov ss, [cs:irq_ss]
        mov sp, [cs:irq_sp]
        mov byte [cs:irq_onstk], 0
        cmp byte [cs:resume_pending], 0
        jne .x
        call cp_deliver
.x:     ret

; After an APM suspend the pad is set up again, if it was in its own protocol: the
; controller's transaction, then the core lets the pad go and takes it. A refusal is tried
; again at a later tick.
apm_resume:
        test byte [cs:cbx_mode], 1
        jz .done
        mov al, [cs:irq0_n]
        cmp al, [cs:apm_tick]
        je .x
        mov [cs:apm_tick], al
        dec byte [cs:apm_left]
        cmp byte [cs:aq_routes], 1      ; another owner: the controller is not touched
        jne .x
        call kb_open
        jc .x
        mov eax, FN_RESUME
        mov ebx, RESUME_APM
        call callcore
        test eax, eax
        jnz .x                          ; busy, or the pad not taken: again
.done:  mov byte [cs:apm_left], 0
.x:     ret

; keyboard / aux interrupts: after the owner read port 60h, push the next queued byte
int09:
        pushf
        call far [cs:old09]
        call kbw_key
        cmp byte [cs:core_ok], 1        ; not in a driver that stays for its watch alone
        jne .x
        call kq_drain
.x:     iret

; IRQ 12: while the host drives a PS/2 touchpad its bytes are queued for the core (decoded at
; once when the moment is safe, else at the next poll); the BIOS gets them during its own
; pointing device calls. The sharing header lets another hook walk to the BIOS.
int74:
        jmp short int74.entry
old74   dd 0
        dw 424Bh
        db 0
        jmp short int74.reset
        times 7 db 0
int74.reset:
        retf
int74.entry:
        cmp byte [cs:ux_synth], 0       ; the relay's own INT 74h
        jne ux_irq
        call kbw_irq12
        jnc .mine
        iret
.mine:  jnz .on
        jmp far [cs:old74]
.on:    call cp_byte
        jnc .ours
        iret
.ours:
        cmp byte [cs:dos_poll], 0
        jne .collect
        cmp byte [cs:handover], HANDOVER_CHECK
        jne .bios
.collect:
        cmp word [cs:rdch_plat_link+RL_STATE], RL_REFUSED
        je .bios
        test byte [cs:cbx_mode], 1
        jz .bios
        cmp byte [cs:cbx_bios], 0
        jne .bios
        call irq12_route
        jc .bios
        push ax
        in al, 64h
        and al, 21h
        cmp al, 21h
        jne .notaux
        in al, 60h
        call kbw_taken
        push bx
        xor bh, bh
        mov bl, [cs:cbx_head]
        cmp byte [cs:aq_loss], 0
        jne .lost
        mov [cs:cbx_q+bx], al
        mov al, [cs:aq_reset]
        mov [cs:aq_epoch+bx], al
        ; The byte may wait for the next poll: the packet parser's gap rule
        ; needs the time it arrived, not the time it is decoded.
        push eax
        mov eax, [cs:irq0_n]
        shl bx, 2
        mov [cs:aq_tsc+bx], eax
        shr bx, 2
        pop eax
        inc bl
        and bl, 63
        cmp bl, [cs:cbx_tail]
        je .lost
        mov [cs:cbx_head], bl
        jmp short .full
.lost:  call aq_lose
.full:  pop bx
        mov al, 20h
        out 0A0h, al
        out 20h, al
        pop ax
        call aux_core
        iret
.notaux:
        ; no mouse byte (an IRQ 12 left over): a keyboard byte may wait, and the BIOS
        ; handler would read port 60h and take it (a lost key release); IRQ 1 delivers it
        mov al, 20h
        out 0A0h, al
        out 20h, al
        pop ax
        iret
.bios:  pushf
        inc byte [cs:bios_irq_depth]
        popf
        pushf
        call far [cs:old74]
        pushf
        dec byte [cs:bios_irq_depth]
        popf
        call kq_drain
        iret

; A byte of the pad is lost: counted modulo three. Changes AL.
aq_lose:
        mov al, [cs:aq_reset]
        cmp byte [cs:aq_loss], 0
        je .new
        cmp [cs:aq_loss_epoch], al
        jne .new
        inc byte [cs:aq_loss]
        cmp byte [cs:aq_loss], 3
        jbe .done
        mov byte [cs:aq_loss], 1
.done:  ret
.new:   mov [cs:aq_loss_epoch], al
        mov byte [cs:aq_loss], 2
        ret

; the core decodes the queued aux bytes now if DOS may be interrupted, then the packets go
; to the DOS mouse driver; all registers kept
aux_core:
        inc byte [cs:in_irq12]
        cmp byte [cs:handover], 0
        jne .x
        cmp byte [cs:busy], 0
        jne .x
        cmp byte [cs:irq_onstk], 0
        jne .x
        test word [cs:cb+CB_FLAGS], CBF_VXD
        jnz .x
        call dos_safe
        jc .x
        mov byte [cs:irq_onstk], 1
        mov [cs:irq_ss], ss
        mov [cs:irq_sp], sp
        push cs
        pop ss
        mov sp, irq_stack_top
        pushad
        push ds
        push es
        ; An INT 15h hook may have replaced the verified vector since the poll.
        call publish_routes
        mov eax, FN_IRQ
        mov ebx, 12
        call callcore
        pop es
        pop ds
        popad
        mov ss, [cs:irq_ss]
        mov sp, [cs:irq_sp]
        mov byte [cs:irq_onstk], 0
        call kq_drain
        call aux_deliver
        call ux_tick
.x:     pushf
        dec byte [cs:in_irq12]
        popf
        ret

; packets of the core to the pointing device BIOS callback, as the BIOS's IRQ 12 handler
; would call it: status, X, Y, Z pushed as words, far call
aux_deliver:
        cmp byte [cs:bios_irq_depth], 0
        jne .r
        test byte [cs:handover], 1 | HANDOVER_CHECK
        jnz .r
        cmp byte [cs:cbx_bios], 0
        jne .r
        cmp byte [cs:auxdeliv], 0
        jne .r
        mov byte [cs:auxdeliv], 1
        pushad
        push ds
        push es
.l:     xor bh, bh
        mov bl, [cs:cbx_pt]
        cmp bl, [cs:cbx_ph]
        je .done
        test word [cs:cb+CB_FLAGS], CBF_AUXBIOS
        jz .discard
        cmp word [cs:cbx_fn+2], 0
        je .discard
        inc byte [cs:cbx_pt]
        and byte [cs:cbx_pt], 15
        shl bx, 2
        ; The callback may enable interrupts while the BIOS still owns IRQ 12.
        pushf
        pushf
        cli
        in al, 0A1h
        mov ah, al
        or al, 10h
        out 0A1h, al
        popf
        push ax
        mov al, [cs:cbx_pk+bx]
        mov ah, al
        and ah, 7
        mov [cs:aq_delivered], ah
        or al, [cs:ux_held]             ; a USB button held reaches the same client
        xor ah, ah
        push ax
        mov al, [cs:cbx_pk+bx+1]
        push ax
        mov al, [cs:cbx_pk+bx+2]
        push ax
        mov al, [cs:cbx_pk+bx+3]
        push ax
        call far [cs:cbx_fn]
        cli
        add sp, 8
        pop ax
        and ah, 10h
        in al, 0A1h
        and al, ~10h
        or al, ah
        out 0A1h, al
        popf
        jmp .l
.discard:
        mov bl, [cs:cbx_ph]
        mov [cs:cbx_pt], bl
        inc byte [cs:aq_cbgen]
.done:  pop es
        pop ds
        popad
        mov byte [cs:auxdeliv], 0
.r:     ret

indos_ptr       dd 0            ; DOS InDOS flag (critical error flag at -1)
in13            db 0            ; nesting of BIOS disk calls
in_irq12        db 0            ; in the handling of an IRQ 12, after its end was said
; below init_fits, whose way uses them
rq_ss           dw 0
rq_sp           dw 0
rq_onstk        db 0
                align 4
vstack:         times 64 db 0
vstack_top:
                align 4
rq_stack:       times 1024 db 0
rq_stack_top:
irq_stack:
; FreeDOS's DEVICEHIGH does not hold the file's length to the upper memory block and reads
; it past the block's end, where there may be no memory. INIT asks here, before it reaches
; the part that may be missing: this stack is low in the driver and in use only once INIT
; has hooked an interrupt. The end is the INIT request's; one that is not above the driver
; was not given. As RDCUDOS.SYS does (its init_fits).
        cpu 8086
init_fits:
        push ax
        push cx
        push dx
        mov ax, [es:bx+0Eh]
        mov cl, 4
        shr ax, cl
        add ax, [es:bx+10h]             ; the end, in paragraphs
        jc .yes
        mov dx, cs
        cmp ax, dx
        jbe .yes
        add dx, (initbuf - $$ + 15) / 16
        jc .yes
        cmp ax, dx                      ; the end itself is too near: the last paragraph may
        ja .yes                         ; be FreeDOS's own
        ; There FreeDOS keeps the MCB that leads to its next upper memory block. This file
        ; has overwritten it, and DOS would stop at its next look at the chain: it is ended
        ; there, only where the free MCB before the driver leads to it and it is damaged.
        dec ax
        mov dx, cs
        cmp dx, 0A000h
        jb .say
        push ax
        mov ax, 3000h
        int 21h
        pop ax
        cmp bh, 0FDh
        jne .say
        mov bx, cs
        mov cx, 2                       ; the first driver high lies two paragraphs up
.mcb:   dec bx
        mov es, bx
        mov dx, [es:3]
        add dx, bx
        inc dx
        cmp dx, ax
        jne .next
        cmp byte [es:0], 'M'
        jne .next
        cmp word [es:1], 0
        je .link
.next:  loop .mcb
        jmp short .say
.link:  mov es, ax
        cmp byte [es:0], 'M'
        jne .end
        cmp word [es:1], 8
        jne .end
        cmp word [es:8], 'SC'
        je .say
.end:   mov byte [es:0], 'Z'
        mov word [es:1], 8
        mov word [es:3], 0
        mov word [es:8], 'SC'
        mov word [es:10], 0
.say:   push cs
        pop ds
        mov dx, msg_noroom
        mov ah, 09h
        int 21h
        les bx, [cs:reqptr]
        mov byte [es:bx+0Dh], 0
        mov word [es:bx+0Eh], 0
        mov [es:bx+10h], cs
        mov word [es:bx+3], 810Ch       ; error, done, general failure
        pop dx
        pop cx
        pop ax
        pop es
        pop ds
        ret
.yes:   pop dx
        pop cx
        pop ax
        call is386
        jmp interrupt.asked
; DRAFT
msg_noroom      db DRVNAME, ': not loaded, too little upper memory: use DEVICE= on this line,', 13, 10
                db 'or NOEMS on the line of JEMM386', 13, 10, '$'
        cpu default
                times 1024 - ($ - irq_stack) db 0
irq_stack_top:
irq_ss          dw 0
irq_sp          dw 0
irq_onstk       db 0

; Also retained by inert installations with incomplete INIT cleanup.
replay_drain    db 0
fhandle         dw 0FFFFh
core_psp        dw 0
emb_locked      db 0
emb_filler      dw 0

; The failed installation publishes its signature with a null control
; block. AL=0Bh uses the private cleanup protocol. Keep the header
; installed after cleanup so DOS can continue to walk the device chain.
cleanup_mux:
        cmp ah, [cs:mplex]
        jne .chain
        cmp al, 0
        jne .request
        mov al, 0FFh
        mov bx, HID_MX_BX
        mov cx, HID_MX_CX
        xor di, di
        mov es, di
        iret
.request:
        cmp al, 0Bh
        jne .chain
        mov ax, 2
        cmp edx, CLEANUP_MAGIC
        jne .reply
        cmp di, CLEANUP_VERSION
        jne .reply
        cmp esi, CLEANUP_TOKEN
        jne .reply
        mov ax, 1
        cmp byte [cs:cleanup_busy], 0
        jne .reply
        call dos_safe
        jc .reply
        mov byte [cs:cleanup_busy], 1
        pushad
        push ds
        push es
        push cs
        pop ds
        sti
        call cleanup_retry
        cli
        pop es
        pop ds
        popad
        mov byte [cs:cleanup_busy], 0
        cmp word [cs:emb_handle], 0
        jne .reply
        cmp word [cs:emb_filler], 0
        jne .reply
        cmp word [cs:fhandle], 0FFFFh
        jne .reply
        xor ax, ax
.reply: iret
.chain: jmp far [cs:old2f]

cleanup_busy    db 0

; BEGIN CLEANUP RELEASE
free_emb:
        cmp word [emb_handle], 0
        je .done
        cmp byte [emb_locked], 0
        je .free
        mov dx, [emb_handle]
        mov ah, 0Dh
        call release_xms
        jc .failed
        mov byte [emb_locked], 0
.free:  mov dx, [emb_handle]
        mov ah, 0Ah
        call release_xms
        jc .failed
        mov word [emb_handle], 0
.done:  clc
.failed:
        ret

free_filler:
        mov dx, [emb_filler]
        test dx, dx
        jz .done
        mov ah, 0Ah
        call release_xms
        jc .failed
        mov word [emb_filler], 0
.done:  clc
.failed:
        ret

; AH: release function, DX: handle. Retry once without losing the handle.
release_xms:
        push ax
        push dx
        call far [xmsentry]
        cmp ax, 1
        pop dx
        pop ax
        je .released
        call far [xmsentry]
        cmp ax, 1
        je .released
        stc
        ret
.released:
        clc
        ret

; Release the private handle table entry only after DOS confirms close.
close_core:
        cmp word [fhandle], 0FFFFh
        je .closed
        push ax
        push bx
        mov bx, [fhandle]
        mov ah, 3Eh
        call core_file_call
        pop bx
        pop ax
        jc .failed
        mov word [fhandle], 0FFFFh
.closed:
        clc
.failed:
        ret

; Keep the private PSP current only for the DOS file operation. A hard
; error must return to the driver, since this PSP cannot be terminated.
core_file_call:
        pushf
        push bp
        mov bp, sp
        sub sp, 6                       ; caller PSP and saved INT 24h vector
        pushad
        push ds
        push es
        mov ax, 3524h
        int 21h
        mov [bp-6], bx
        mov [bp-4], es
        push cs
        pop ds
        mov dx, core_file_error
        mov ax, 2524h
        int 21h
        mov ah, 51h
        int 21h
        mov [bp-2], bx
        cli
        mov bx, [cs:core_psp]
        mov ah, 50h
        int 21h
        pop es
        pop ds
        popad
        push bp
        test word [bp+2], 0200h
        jz .file
        sti
.file:  int 21h
        pop bp
        pushf
        cli
        pushad
        push ds
        push es
        mov bx, [bp-2]
        mov ah, 50h
        int 21h
        lds dx, [bp-6]
        mov ax, 2524h
        int 21h
        pop es
        pop ds
        popad
        popf
        jc .failed
        and word [bp+2], ~1
        jmp .restore
.failed:
        or word [bp+2], 1
.restore:
        mov sp, bp
        pop bp
        popf
        ret

core_file_error:
        mov al, 3                       ; DOS critical error response: Fail
        iret

; END CLEANUP RELEASE

; BEGIN CLEANUP RETRY
cleanup_retry:
        call free_emb
        call free_filler
        jmp close_core
; END CLEANUP RETRY

        align 16, db 0
core_file_psp:  times 100h db 0

; BEGIN RING LINK
; AH is the admitted platform mux. An INIT caller passes BX nonzero
; to report a failed ring check on the display.
ring_discover:
        pushf
        pushad
        push ds
        push es
        push bx
        mov si, ring_msg_caps
        mov edx, [cs:ring_caps]
        and edx, PLAT_CAP_VALID | PLAT_CAP_EXT | PLAT_CAP_RING
        cmp edx, PLAT_CAP_VALID | PLAT_CAP_EXT | PLAT_CAP_RING
        jne .refuse
        mov si, ring_msg_reply
        push ax
        call ring_extension
        pop ax
        jc .refuse
        xor di, di
        mov es, di
        mov al, 08h
        int 2Fh
        test ax, ax
        jnz .refuse
        mov si, ring_msg_header
        test di, 1
        jnz .refuse
        mov ecx, WIN_RING_HEADER
        call ring_reply_extent
        jc .refuse
        cmp dword [es:di+WR_SIGNATURE], WIN_RING_SIGNATURE
        jne .refuse
        cmp word [es:di+WR_VERSION], WIN_RING_VERSION
        jne .refuse
        movzx ebx, word [es:di+WR_HEADER_SIZE]
        cmp ebx, WIN_RING_HEADER
        jb .refuse
        movzx ecx, word [es:di+WR_ENTRY_SIZE]
        cmp ecx, WIN_RING_ENTRY
        jb .refuse
        movzx ebp, word [es:di+WR_COUNT]
        cmp ebp, 2
        jb .refuse
        ; Both factors are 16-bit. Compare the unsigned product to the
        ; remaining space after the header, allowing an exact fit.
        sub edx, ebx
        jb .refuse
        imul ebp, ecx
        cmp ebp, edx
        ja .refuse
        mov dx, es
        pushf
        cli
        mov cx, [es:di+WR_COUNT]
        cmp [es:di+WR_HEAD], cx
        jae .bad_index
        cmp [es:di+WR_TAIL], cx
        jae .bad_index
        mov [cs:rdch_plat_link+RL_LINEAR], eax
        mov [cs:rdch_plat_link+RL_SEG], dx
        mov [cs:rdch_plat_link+RL_OFF], di
        mov ax, [cs:ring_version]
        mov [cs:rdch_plat_link+RL_VERSION], ax
        mov eax, [cs:ring_caps]
        mov [cs:rdch_plat_link+RL_CAPS], eax
        mov word [cs:rdch_plat_link+RL_REFUSED_OPTS2], 0
        mov word [cs:rdch_plat_link+RL_STATE], RL_ATTACHED
        inc word [cs:rdch_plat_link+RL_SEQ]
        popf
        pop bx
        jmp .done
.bad_index:
        popf
.refuse:
        pop bx
        test bx, bx
        jz .done
        call int2f.wsnotice
.done:  pop es
        pop ds
        popad
        popf
        ret

; Platform record 0006 section 4.1.
ring_extension:
        xor di, di
        mov es, di
        mov al, 09h
        int 2Fh
        test ax, ax
        jnz .bad
        mov ecx, PLAT_EXT_SIZE
        call ring_reply_extent
        jc .bad
        cmp dword [es:di+PE_SIGNATURE], PLAT_QUERY_SIG
        jne .bad
        cmp word [es:di+PE_VERSION], PLAT_EXT_VERSION
        jne .bad
        cmp word [es:di+PE_SIZE], PLAT_EXT_SIZE
        jne .bad
        xor ax, ax
        xor ebx, ebx
.sum:   add ax, [es:di+bx]
        add bx, 2
        cmp bx, PLAT_EXT_SIZE
        jb .sum
        test ax, ax
        jnz .bad
        ret
.bad:   stc
        ret

; Require a non-null ES:DI and ECX readable bytes. Return the linear
; start in EAX and available bytes in EDX, bounded by segment and UMB.
ring_reply_extent:
        mov dx, es
        movzx eax, dx
        or dx, di
        jz .bad
        shl eax, 4
        movzx ebx, di
        add eax, ebx
        mov edx, 100000h
        sub edx, eax
        jb .bad
        neg ebx
        add ebx, 10000h
        cmp edx, ebx
        jbe .bounded
        mov edx, ebx
.bounded:
        cmp edx, ecx
        ret
.bad:   stc
        ret

ring_idle_retry:
        pushf
        cli
        cmp word [cs:rdch_plat_link+RL_STATE], RL_REFUSED
        je .out
        cmp word [cs:rdch_plat_link+RL_STATE], RL_ATTACHED
        jne .check
        call peer_capable
        jne .out
.check:
        cmp byte [cs:dos_poll], 0
        je .out
        cmp byte [cs:handover], 0
        jne .out
        cmp byte [cs:busy], 0
        jne .out
        cmp byte [cs:irq_onstk], 0
        jne .out
        ; Reserve the IRQ stack before enabling interrupts across the mux chain.
        mov byte [cs:irq_onstk], 1
        mov [cs:irq_ss], ss
        mov [cs:irq_sp], sp
        push cs
        pop ss
        mov sp, irq_stack_top
        pushad
        push ds
        push es
        call ring_read_ticks
        mov edx, eax
        sub edx, [cs:ring_last_tick]
        jnc .elapsed
        add edx, 1800B0h       ; BIOS tick counter rolls over at midnight
.elapsed:
        cmp byte [cs:peer_refresh], 0
        jne .retry
        cmp edx, 18
        jb .done
        cmp byte [cs:peer_published], 1
        jne .retry
        cmp edx, 1092           ; about one minute
        jb .done
.retry:
        mov byte [cs:peer_refresh], 0
        mov [cs:ring_last_tick], eax
        sti
        cmp byte [cs:ring_answered], 0
        jne .admitted
        call ring_scan_platform
        test al, al
        jz .done
        mov byte [cs:ring_answered], 1
        cmp al, 1
        je .admitted
        pushf
        cli
        call ring_refused_opts
        mov [cs:rdch_plat_link+RL_REFUSED_OPTS2], ax
        mov word [cs:rdch_plat_link+RL_STATE], RL_REFUSED
        inc word [cs:rdch_plat_link+RL_SEQ]
        popf
        jmp .done
.admitted:
        cmp word [cs:rdch_plat_link+RL_STATE], RL_ATTACHED
        je .peer
        mov ah, [cs:ring_mux_id]
        xor bx, bx
        call ring_discover
.peer:  cmp byte [cs:peer_published], 3
        jne .publish
        call peer_withdraw
        jz .done               ; refused withdrawal must remain pending
.publish:
        call peer_publish
.done:
        cli
        pop es
        pop ds
        popad
        mov ss, [cs:irq_ss]
        mov sp, [cs:irq_sp]
        mov byte [cs:irq_onstk], 0
.out:   popf
        ret
; END RING LINK

; One gate for the client-free broadcast and peer slot contracts.
peer_capable:
        cmp word [cs:ring_version], RDCH_MOD_CLIENT_FREE_VERSION
        jb .old
        push eax
        mov eax, [cs:ring_caps]
        and eax, RDCH_MOD_CLIENT_FREE_MASK
        cmp eax, RDCH_MOD_CLIENT_FREE_WORD
        pop eax
        ret
.old:   ret

peer_publish:
        call peer_capable
        jne .done
        cmp byte [cs:peer_published], 1
        je .register
        mov eax, FN_POLL
        mov ebx, POLL_RING_BASELINE
        call callcore
        test eax, eax
        jnz .done
.register:
        mov edi, RDCH_PEER_BLOCK_SIZE
        mov esi, [cs:drv_lin]
        add esi, peer_block
        call peer_slot
        mov [cs:peer_published], al
.done:  ret

peer_withdraw:
        cmp byte [cs:peer_published], 0
        je .done
        xor esi, esi
        xor edi, edi
        call peer_slot
        test al, al
        jnz .cleared
        mov byte [cs:peer_published], 3
        ret
.cleared:
        mov byte [cs:peer_published], 0
.done:  ret

; ESI and EDI are zero for withdrawal. Preserve the resident's segments.
peer_slot:
        push ds
        push es
        mov ah, [cs:ring_mux_id]
        mov al, RDCH_MOD_PEER_FUNCTION
        mov bx, HID_MX_BX
        mov cx, HID_MX_CX
        int 2Fh
        test ax, ax
        setz al
        pop es
        pop ds
        ret

ring_read_ticks:
        push ds
        xor ax, ax
        mov ds, ax
        mov eax, [46Ch]
        pop ds
        ret

; BEGIN PLATFORM GATE
ring_plat_admit:
        test dx, dx
        jz .fail
        cmp di, 10000h - 8
        ja .fail
        cmp word [es:di+6], 20
        jb .fail
        cmp di, 10000h - 20
        ja .fail
        ; A lower admission floor could accept a platform without the ring ABI.
        times -(HID_PLAT_CAP_MIN_VERSION < WIN_RING_MIN_VERSION) db 0
        cmp word [es:di+4], HID_PLAT_CAP_MIN_VERSION
        jb .fail
        test dword [es:di+16], PLAT_CAP_VALID
        jz .fail
        test dword [es:di+16], PLAT_CAP_INPUT
        jz .plat_ok
%if HID_PLAT_NOKBC_ADMIT
        cmp word [es:di+6], 24
        jb .fail
        cmp di, 10000h - 24
        ja .fail
        test dword [es:di+20], OPT_NOKBC
        jz .fail
%else
        jmp .fail
%endif
.plat_ok:
        clc
        ret
.fail:  stc
        ret

; Copy only fields covered by the admitted control block.
ring_evidence:
        mov dx, [es:di+4]
        mov [cs:ring_version], dx
        cmp dx, RDCH_MOD_CLIENT_FREE_VERSION
        jb .legacy
        ; The ownership verdict still applies if the ring layout is refused.
        mov [cs:rdch_plat_link+RL_VERSION], dx
        mov edx, [es:di+16]
        mov [cs:rdch_plat_link+RL_CAPS], edx
        jmp .caps
.legacy:
        mov edx, [es:di+16]
.caps:  mov [cs:ring_caps], edx
        ret

; A refused block has not passed W0. Check both extents before reading
; the second option word at the winapi.h offset.
ring_refused_opts:
        xor ax, ax
        mov dx, es
        or dx, di
        jz .done
        cmp di, 10000h - PLAT_CB_SIZE
        ja .done
        cmp word [es:di+6], PLAT_CB_SIZE
        jb .done
        mov ax, [es:di+PLAT_CB_OPTS2]
.done:  ret

; END PLATFORM GATE

; Only the INIT scan allocates a mux or cleans up inactive residents.
ring_scan_platform:
        mov ah, PLAT_MX_FIRST
.next:  push ax
        xor al, al
        xor bx, bx
        xor cx, cx
        xor si, si
        mov ds, si
        int 2Fh
        cmp al, 0FFh
        jne .advance
        cmp bx, PLAT_MX_BX
        jne .advance
        cmp cx, PLAT_MX_CX
        jne .advance
        mov dx, es
        or dx, di
        call ring_plat_admit
        pop ax
        mov al, 2
        jc .done
        mov dx, es
        mov [cs:platform_seg], dx
        mov [cs:ring_mux_id], ah
        call ring_evidence
        mov al, 1
.done:  ret
.advance:
        pop ax
        cmp ah, PLAT_MX_LAST
        je .absent
        inc ah
        jmp .next
.absent:
        xor al, al
        ret

ring_msg_caps   db DRVNAME, ': DOS ring unavailable: platform capabilities', 13, 10, 0
ring_msg_reply  db DRVNAME, ': DOS ring unavailable: platform reply', 13, 10, 0
ring_msg_header db DRVNAME, ': DOS ring unavailable: ring layout', 13, 10, 0

%include "rdculapp.inc"
        align RDCH_PEER_OFFSET_UNIT, db 0
peer_block:
        dd RDCH_PEER_SIGNATURE
        dw RDCH_PEER_VERSION, RDCH_PEER_BLOCK_SIZE
        db RDCH_PEER_SETTINGS_OFF / RDCH_PEER_OFFSET_UNIT
        db RDCH_PEER_CALIB_OFF / RDCH_PEER_OFFSET_UNIT
        db RDCH_PEER_LOCK_OFF / RDCH_PEER_OFFSET_UNIT, 0
        dw RDCH_PEER_SETTINGS_SIZE, RDCH_PEER_CALIB_SIZE
        times RDCH_PEER_BLOCK_SIZE - ($ - peer_block) db 0
%include "rdculapt.inc"
%include "rdculapk.inc"
; Two parts DOS gets back where their switch is not given: nothing above names them but
; through what INIT writes there (serial_keep, ky_wire).
resident_end:
%include "rdculapu.inc"
serial_end:
%include "rdculapy.inc"
ky_end:
%include "rdculapz.inc"
%include "rdculapj.inc"


; DOS INIT data is discarded after installation.
; The core parses the DEVICE= option tail synchronously during INIT.
optline         times 96 db 0
cmdline         dd 0
coresize        dd 0
imgtotal        dd 0
filesize        dd 0
emb_off         dd 0            ; offset of the 4K-aligned window start inside the EMB
vcpi_ok         db 0
pathbuf         times 96 db 0
actual_size     dd 0
hook_count      dw 0
usb_first       db 0            ; RDCUDOS.SYS was loaded before this driver
xmove:
xm_len          dd 0
xm_sh           dw 0
xm_so           dd 0
xm_dh           dw 0
xm_do           dd 0

msg_banner      db 'RDCULAP: built-in pointing device driver', 13, 10, '$'
msg_no386       db 'RDCULAP.SYS requires a 386 or later.', 13, 10, '$' ; record 0010 section 2
msg_noxms       db 'RDCULAP: not loaded. Put DEVICE=HIMEM.SYS (with its path) above RDCULAP in', 13, 10
                db 'CONFIG.SYS.', 13, 10, '$'
msg_noemb       db 'RDCULAP: not loaded. There is not enough extended memory, or it cannot be', 13, 10
                db 'used.', 13, 10, '$'
; the path, up to a whole row long, has a row of its own
msg_nofile      db 'RDCULAP: not loaded. Cannot read', 13, 10, '$'
msg_nofile_end  db '.', 13, 10, 'Run Setup again.', 13, 10, '$'
msg_badfile     db 'RDCULAP: not loaded. ', COREFILE, ' is damaged or from another version.', 13, 10
                db 'Run Setup again.', 13, 10, '$'
msg_v86         db 'RDCULAP: not loaded. The memory manager does not offer VCPI. Remove its', 13, 10
                db 'NOVCPI option, or load only HIMEM.SYS.', 13, 10, '$'
msg_conflict    db 'RDCULAP: not loaded. Another driver already serves the mouse or pointing', 13, 10
                db "device. Remove that driver's line (a mouse driver, a USB driver, or a second", 13, 10
                db 'RDCULAP) from CONFIG.SYS, then restart.', 13, 10, '$'
msg_order       db 'RDCULAP: not loaded. In CONFIG.SYS, put RDCULAP.SYS before RDCUDOS.SYS.', 13, 10, '$'
msg_core_failed db 'RDCULAP: not loaded. The pointing device could not be started. Restart the', 13, 10
                db 'computer.', 13, 10, '$'
msg_cleanup     db 'RDCULAP: part of the driver stays in memory after the failed start. Restart', 13, 10
                db 'the computer.', 13, 10, '$'
; DRAFT, two
msg_no_take     db 'RDCULAP: not loaded. The keyboard controller did not give up the pointing', 13, 10
                db "device. To leave the driver out, press F8 at DOS's start.", 13, 10, '$'
msg_watch       db 'RDCULAP: a small part stays in memory, so that the keyboard keeps working.', 13, 10
                db '$'
; DRAFT, eight
msg_ser_wrong   db 'RDCULAP: no touch screen. Write its switch as in /SERIAL:COM2,elo.', 13, 10, '$'
msg_no_ser      db 'RDCULAP: no touch screen on COM'
msg_no_ser_com  db '1. $'
msg_ser_absent  db 'The computer has no such port.', 13, 10, '$'
msg_ser_shared  db 'The port is used by the log of /COM1.', 13, 10, '$'
msg_ser_used    db 'Another program uses the port.', 13, 10, '$'
msg_ser_chip    db 'The port has no 16550 chip.', 13, 10, '$'
msg_ser_line    db "The port's interrupt does not arrive.", 13, 10, '$'
; DRAFT
msg_package     db 'RDCULAP: $'
msg_package_end db ' is missing or from another version. Run Setup again.', 13, 10, '$'
msg_crlf        db 13, 10, '$'          ; the end of what /Q lets through
; DRAFT, two
msg_ser         db 'RDCULAP: touch screen on COM'
msg_ser_com     db '1.', 13, 10, '$'
msg_ser_fit     db 'RDCULAP: to calibrate it, run RDCULAPC.', 13, 10, '$'
msg_vcpi        db "RDCULAP: using the memory manager's VCPI service.", 13, 10, '$'
corename        db COREFILE, 0
modname         db MODFILE, 0
modpath         times 96 + 2 db 0       ; the module's name is a letter longer
fitname         db 'RDCULAP.INI', 0
fitnew          db 'RDCULAP.NEW', 0
%include "rdculapm.inc"
vxdname         db VXDFILE, 0

; print the '$'-terminated message at CS:DX. /Q: only the error messages (the first one
; turns the quiet mode off, so that its details follow)
print:  cmp byte [cs:quiet], 0
        je .p
        cmp dx, msg_no386
        jb .q
        cmp dx, msg_crlf
        jb .err
.q:     ret
.err:   mov byte [cs:quiet], 0
.p:     push ax
        push ds
        push cs
        pop ds
        mov ah, 09h
        int 21h
        pop ds
        pop ax
        ret
quiet   db 0                            ; /Q

; the start's transaction, with the line for a refusal
kb_take:
        call kb_open
        jnc .x
        mov dx, msg_no_take
        call print
        stc
.x:     ret

do_init:
        push cs
        pop ds
        mov [rm_seg], cs
        mov [cb+CB_DRVSEG], cs
        mov [hdr_entry+2], cs
        ; CB defaults
        mov dword [cb+CB_MAGIC], 42433357h
        mov word [cb+4], 0121h
        mov word [cb+6], 2048
        mov dword [cb+CB_NOTE], CB_NOTE_MARK
        mov word [cb+CB_NOTE+4], kb_ae
        call scan_residents
        jc .conflict
        call check_routes
        jc .conflict
        mov al, [mplex]
        mov [cb+CB_MPLEX], al
        jmp .admitted
.conflict:
        cmp byte [usb_first], 0
        jne .order
        mov dx, msg_conflict
        call print
        jmp init_fail
.order: mov dx, msg_order
        call print
        jmp init_fail
.admitted:
        les bx, [reqptr]
        mov eax, [es:bx+12h]
        mov [cmdline], eax
        mov ah, 30h
        int 21h
        xchg al, ah
        mov [cb+CB_DOSVER], ax
        movzx eax, word [rm_seg]
        shl eax, 4
        mov [drv_lin], eax
        mov [pm32_base+1], eax          ; mov ebp, imm32 in pm32
        add eax, cb
        mov [cb+CB_CBLIN], eax
        call parse_cmdline
        mov eax, [drv_lin]
        add eax, optline
        mov [p_optline], eax            ; the core parses the option tail (hostopt.c)
        mov dx, msg_banner
        call print

        call check_files                ; before a port, a vector or memory is taken
        jc init_fail
        call read_fits
        call clk_init
        ; XMS
        mov ax, 4300h
        int 2Fh
        cmp al, 80h
        je .xms
        mov dx, msg_noxms
        call print
        jmp init_fail
.xms:   mov ax, 4310h
        int 2Fh
        mov [xmsentry], bx
        mov [xmsentry+2], es
        ; Windows 3.0 standard mode fix, once (WIN30FIX.COM or another WIN driver may have it)
        push es
        mov ax, 0D6FFh
        int 2Fh
        pop es
        cmp ax, 0FFFFh
        je .win30have
        mov byte [win30on], 1
        mov ax, [xmsentry]
        mov [win30xms], ax
        mov ax, [xmsentry+2]
        mov [win30xms+2], ax
.win30have:
        push cs
        pop es

        ; V86 mode needs VCPI
        smsw ax
        test al, 1
        jz .realmode
        call vcpi_detect
        jnc .vcpiok
        mov dx, msg_v86
        call print
        jmp init_fail
.vcpiok:
        mov byte [vcpi_ok], 1
        test word [cb+CB_OPTS], OPT_VERBOSE
        jz .realmode
        mov dx, msg_vcpi
        call print
.realmode:
        ; INT 08h first: the watch's hook and the count of IRQ0s, so that the start's budget
        ; holds the image's load as well. INT 09h with it: a BIOS that gave its AEh up is seen
        ; from here on. Both forward until the routes are live.
        mov al, [hooks]
        mov di, [hooks+1]
        mov dx, [hooks+3]
        call hook
        mov word [hook_count], 5
        mov al, [hooks+5]
        mov di, [hooks+6]
        mov dx, [hooks+8]
        call hook
        mov word [hook_count], 10
        test dword [cb+CB_OPTS], OPT_NOKBC
        jnz .nobudget
        test word [cb+PLAT_CB_OPTS2], OPT2_NOPS2 | OPT2_NOTP
        jnz .nobudget
        call kbi_start
        jc init_fail
.nobudget:
        call load_core
        jc init_fail
        call setup_pm
        jc init_fail
        call find_vxd
        call check_routes
        jnc .routes_clear
        mov dx, msg_conflict
        call print
        jmp init_fail
.routes_clear:
        mov byte [core_ok], 1

        push es
        mov ah, 34h
        int 21h
        mov [indos_ptr], bx
        mov [indos_ptr+2], es
        pop es

        ; All hooks forward until their own route becomes live. Install the
        ; replay and aux handlers before issuing the first 8042 transaction.
        mov si, [hook_count]
.hook_next:
        mov al, [hooks+si]
        mov di, [hooks+si+1]
        mov dx, [hooks+si+3]
        push si
        call hook
        pop si
        add si, 5
        mov [hook_count], si
        cmp si, hooks_end - hooks
        jb .hook_next

        mov word [p_aux_vector], int74
        mov [p_aux_vector+2], cs
        mov word [p_bios_vector], int15
        mov [p_bios_vector+2], cs
        mov eax, [p_bios_vector]
        mov [rt15_vec], eax
        call publish_routes
        mov eax, [drv_lin]
        add eax, rdch_plat_link
        mov [p_plat_link], eax
        mov eax, [drv_lin]
        add eax, peer_block
        mov [p_peer_block], eax
        mov eax, [drv_lin]
        add eax, irq0_n
        mov [p_irq0], eax
        add eax, kbk_shared - irq0_n
        mov [p_kbk], eax
        add eax, irq12_found - kbk_shared
        mov [p_irq12], eax
        add eax, kb_give_up - irq12_found
        mov [p_giveup], eax
        add eax, ky_on - kb_give_up
        mov [p_kyon], eax
        add eax, ky_block - ky_on
        mov [p_ky], eax
        mov [srb_vec+2], cs
        mov eax, [drv_lin]
        add eax, srb
        mov [p_serial], eax
        test dword [cb+CB_OPTS], OPT_NOKBC
        jnz .untouched
        test word [cb+PLAT_CB_OPTS2], OPT2_NOPS2 | OPT2_NOTP
        jnz .untouched
        call kb_take
        jc init_fail
.untouched:
        mov eax, FN_INIT
        mov ebx, [drv_lin]
        add ebx, params
        call callcore
        test eax, eax
        jz .core_started
        mov dx, msg_core_failed
        call print
        jmp init_fail
.core_started:
        call serial_keep
        call ring_start
        call peer_publish
        call ky_start
        ; SIS for Windows enhanced mode
        mov word [sis_path], cb+CB_VXDPATH
        mov [sis_path+2], cs
        mov word [sis_ref], cb
        mov [sis_ref+2], cs
        mov al, 2Fh
        mov di, old2f
        mov dx, int2f
        call hook
        mov al, 19h
        mov di, old19
        mov dx, int19
        call hook
        or word [cb+CB_FLAGS], CBF_DOSCORE
        mov byte [dos_poll], 1
        call kq_drain

        xor al, al
        call kbi_end
        les bx, [reqptr]
        mov ax, [hdr_end]
        mov [es:bx+0Eh], ax
        mov word [es:bx+10h], cs
        mov word [es:bx+3], 0100h
        jmp init_ret

init_fail:
        mov byte [core_ok], 0
        xor cl, cl
        call kbk_close
        mov al, 1
        call kbi_end
        jc .keep
        call restore_hooks
        cmp byte [kb_ae], 0             ; owed since kbi_end looked: both hooks once more
        jne .again
        call free_emb
        call free_filler
        call close_core
        les bx, [reqptr]
        mov byte [es:bx+0Dh], 0
        mov [es:bx+10h], cs
        cmp word [emb_handle], 0
        jne .retain
        cmp word [emb_filler], 0
        jne .retain
        cmp word [fhandle], 0FFFFh
        jne .retain
        cmp byte [hooks_retained], 0
        jne .retain
        mov word [es:bx+0Eh], 0
        mov word [es:bx+3], 810Ch
        mov byte [hdr+10], '#'          ; nothing stays: no header of this name to be found
        jmp init_ret
.again: mov si, 5
        cmp byte [port_opened], 0
        je .hook
        mov si, 10                      ; INT 74h's with them
.hook:  add word [hook_count], 5        ; 0 since restore_hooks
        mov al, [hooks+si]
        mov di, [hooks+si+1]
        mov dx, [hooks+si+3]
        call hook
        sub si, 5
        jnc .hook
.keep:
        mov byte [keep_watch], 1        ; the timer hook stays, and IRQ 12's where the port was opened
        call restore_hooks
        call free_emb
        call free_filler
        call close_core
        les bx, [reqptr]
        mov byte [es:bx+0Dh], 0
        mov [es:bx+10h], cs
.retain:
        ; DOS may discard a failed installation. Keep the inactive header
        ; and live resource records by returning a resident INIT extent.
        mov ax, [hdr_end]
        mov [es:bx+0Eh], ax
        mov word [es:bx+3], 0100h
        push es
        mov ah, 34h
        int 21h
        mov [indos_ptr], bx
        mov [indos_ptr+2], es
        pop es
        mov al, 2Fh
        mov di, old2f
        mov dx, cleanup_mux
        call hook
        mov al, 19h                     ; what stays hooked goes at INT 19h
        mov di, old19
        mov dx, int19
        call hook
        mov dx, msg_cleanup
        cmp byte [keep_watch], 0
        je .say
        cmp word [emb_handle], 0
        jne .say
        cmp word [emb_filler], 0
        jne .say
        cmp word [fhandle], 0FFFFh
        jne .say
        cmp byte [hooks_retained], 0
        jne .say
        mov dx, msg_watch
.say:   call print
init_ret:
        popad
        pop es
        pop ds
        ret

; core_init parameters (struct core_params)
params:
p_pool_lin      dd 0
p_pool_phys     dd 0
p_pool_size     dd 0
p_cb_lin        dd 0
p_mode          dd 1
p_flags         dd 0
p_plat_link     dd 0            ; core_params.reserved[0]
p_peer_block    dd 0            ; core_params.reserved[1]
p_optline       dd 0            ; core_params.options_lin

p_aux_vector    dd 0            ; DOS-private IRQ 12 vector
p_bios_vector   dd 0            ; DOS-private INT 15h vector
p_irq0          dd 0            ; linear address of irq0_n
p_kbk           dd 0            ; linear address of kbk_shared
p_irq12         dd 0            ; linear address of irq12_found
p_giveup        dd 0            ; linear address of kb_give_up
p_kyon          dd 0            ; linear address of ky_on
p_ky            dd 0            ; linear address of ky_block
p_serial        dd 0            ; linear address of srb

; The serial screen's port was taken: its handler stays, the driver's memory ends after it, and
; INT 19h knows of both. The line says which port, and why not where it was not taken.
serial_keep:
        mov al, [srb_com]
        add al, '0'
        mov [msg_ser_com], al
        mov [msg_no_ser_com], al
        movzx bx, byte [srb_result]
        cmp bl, 1
        jb .r
        je .taken
        cmp bl, 2
        je .wrong
        mov dx, msg_no_ser
        call print
        shl bx, 1
        mov dx, [ser_why+bx-6]
        jmp print
.wrong: mov dx, msg_ser_wrong
        jmp print
.taken: mov word [hdr_end], serial_end
        mov word [ser_call], ser_restart
        mov word [ser_row], srb_old
        mov word [ser_row+2], 0FFFFh - (int_ser - $$)
        mov dx, msg_ser
        call print
        cmp byte [srb_fitted], 0
        jne .r
        mov dx, msg_ser_fit
        call print
.r:     ret
; in the order of enum twport_result, from TWPORT_ABSENT on
ser_why dw msg_ser_absent, msg_ser_shared, msg_ser_used, msg_ser_used, msg_ser_chip, msg_ser_line

ring_start:
        call ring_read_ticks
        mov [ring_last_tick], eax
        cmp byte [ring_answered], 0
        je .done
        mov ah, [ring_mux_id]
        mov bx, 1
        call ring_discover
.done:  ret

; AL = vector, DI = old vector slot, DX = new handler
hook:
        push es
        push bx
        push ax
        mov ah, 35h
        int 21h
        mov [di], bx
        mov [di+2], es
        pop ax
        push ax
        mov ah, 25h
        int 21h
        pop ax
        pop bx
        pop es
        ret

%macro HOOK_ITEM 3
        db %1
        dw %2, %3
%endmacro
hooks:
        HOOK_ITEM 08h, old08, int08
        HOOK_ITEM 09h, old09, int09
        HOOK_ITEM 74h, old74, int74
        HOOK_ITEM 15h, old15, int15
        HOOK_ITEM 13h, old13, int13
        HOOK_ITEM 28h, old28, int28
hooks_end:

restore_hooks:
        push es
        xor ax, ax
        mov es, ax
        mov si, [hook_count]
.next:  test si, si
        jz .done
        sub si, 5
        mov [hook_count], si
        movzx bx, byte [hooks+si]
        cmp byte [keep_watch], 0
        je .restore
        cmp bl, 09h                     ; the timer's and the keyboard's hooks, 08h and 09h
        jbe .next
        cmp bl, 74h
        jne .restore
        cmp byte [port_opened], 0
        jne .next
.restore:
        shl bx, 2
        mov di, [hooks+si+1]
        mov dx, [hooks+si+3]
        mov ax, cs
        ; Compare and restore atomically with respect to interrupt hooks.
        pushf
        cli
        cmp [es:bx], dx
        jne .covered
        cmp [es:bx+2], ax
        jne .covered
        mov eax, [di]
        mov [es:bx], eax
        jmp .next_vector
.covered:
        mov byte [hooks_retained], 1
.next_vector:
        popf
        jmp .next
.done:  pop es
        ret

check_routes:
        ; A shared platform hook can lead back to the BIOS.
        ; A null or IRET INT 33h vector is unclaimed.
        push si
        push es
        mov ax, 3574h
        int 21h
        mov ax, es
        cmp ax, 0F000h
        jae .mouse
        mov di, bx
        mov bx, 1
        call walk_irq12
        jnc .fail
        test cx, cx
        jz .fail
        test si, si
        jz .opaque
        cmp dx, 0F000h
        jae .mouse
.opaque:
        test dx, dx
        jz .fail
        cmp dx, [platform_seg]
        jne .fail
        call note_opaque_irq12
.mouse: mov ax, 3533h
        int 21h
        mov ax, es
        or ax, bx
        jz .ok
        cmp byte [es:bx], 0CFh
        jne .fail
.ok:    pop es
        pop si
        clc
        ret
.fail:  pop es
        pop si
        stc
        ret

; BEGIN HOST CHECKS
scan_residents:
        mov byte [mplex], PLAT_MX_FIRST
        mov byte [mplex_free], 0
.next:  mov ah, [mplex]
        xor al, al
        xor bx, bx
        xor cx, cx
        xor dx, dx
        push ds
        push es
        xor si, si
        mov ds, si
        int 2Fh
        mov dx, es
        or dx, di
        cmp al, 0FFh
        jne .restore
        cmp bx, PLAT_MX_BX
        jne .restore
        cmp cx, PLAT_MX_CX
        je .plat
.restore:
        pop es
        pop ds
        test al, al
        jnz .busy
        ; Keep the historical compatibility IDs available to old drivers.
        cmp byte [mplex], 0D3h
        jb .free
        cmp byte [mplex], 0D6h
        jbe .advance
.free:  cmp byte [mplex_free], 0
        jne .advance
        mov al, [mplex]
        mov [mplex_free], al
        jmp .advance
.busy:  cmp al, 0FFh
        jne .advance
        cmp byte [mplex], WINUSB_MPLEX
        jne .hid
        cmp bx, WINUSB_MX_BX
        je .fail
.hid:   cmp bx, HID_MX_BX
        jne .advance
        cmp cx, HID_MX_CX
        je .duplicate
        cmp cx, PEER_MX_CX
        jne .advance
        mov byte [usb_first], 1
        jmp short .fail
.advance:
        cmp byte [mplex], PLAT_MX_LAST
        je .done
        inc byte [mplex]
        jmp .next
.done:  mov al, [mplex_free]
        test al, al
        jz .fail
        mov [mplex], al
        clc
        ret
.duplicate:
        test dx, dx
        jnz .fail
        ; Only the inactive resident advertises a null control block.
        ; Leave the discovery signature out of the private request so an
        ; older resident cannot accept it using the public signature.
        mov ah, [mplex]
        mov al, 0Bh
        xor bx, bx
        xor cx, cx
        mov edx, CLEANUP_MAGIC
        mov di, CLEANUP_VERSION
        mov esi, CLEANUP_TOKEN
        push ds
        push es
        int 2Fh
        pop es
        pop ds
.fail:  stc
        ret

.plat:
        ; ES:DI still points to the platform's wincb from winapi.h.
        call ring_plat_admit
        jc .plat_restore
        cmp byte [cs:ring_answered], 0
        jne .plat_restore
        call ring_evidence
        mov al, [cs:mplex]
        mov [cs:ring_mux_id], al
        mov ax, es
        mov [cs:platform_seg], ax
        mov byte [cs:ring_answered], 1
        clc
.plat_restore:
        pop es
        pop ds
        jc .fail
        jmp .advance
; DS:BX holds the complete header and actual_size is the DOS file length.
validate_header:
        cmp dword [bx], IMAGE_MAGIC
        jne .fail
        cmp dword [bx+4], IMAGE_BASE
        jne .fail
        mov eax, [bx+8]
        cmp eax, IMAGE_BASE + HDR_SIZE + 1
        jb .fail
        mov edx, eax
        sub edx, IMAGE_BASE
        cmp edx, [actual_size]
        jne .fail
        mov edx, [bx+12]
        cmp edx, IMAGE_BASE + IMAGE_LIMIT
        ja .fail
        cmp edx, eax
        jbe .fail
        cmp [bx+36], edx
        jne .fail
        test dl, 0Fh
        jnz .fail
        sub edx, CORE_STACK_SIZE
        cmp edx, eax
        jb .fail
        cmp edx, [bx+40]               ; stack starts at or above all BSS
        jne .fail
        lea si, [bx+16]
        mov cx, FN_COUNT
.entry: mov edx, [si]
        cmp edx, IMAGE_BASE + HDR_SIZE
        jb .fail
        cmp edx, eax
        jae .fail
        add si, 4
        loop .entry
        clc
        ret
.fail:  stc
        ret
; END HOST CHECKS

; ---------------------------------------------------------------------------
parse_cmdline:
        push es
        les si, [cmdline]
        ; copy the driver path to pathbuf
        xor di, di
.p:     mov al, [es:si]
        cmp al, ' '
        jbe .pe
        cmp al, '/'
        je .pe
        mov [pathbuf+di], al
        inc si
        inc di
        cmp di, 80
        jb .p
.pe:    mov byte [pathbuf+di], 0

        ; The bounded uppercase option tail is shared with hostopt.c.
        push si
        xor bx, bx
.oc:    mov al, [es:si]
        cmp al, 13
        je .ocd
        cmp al, 10
        je .ocd
        test al, al
        jz .ocd
        cmp al, 'a'
        jb .oc1
        cmp al, 'z'
        ja .oc1
        sub al, 20h
.oc1:   mov [optline+bx], al
        inc si
        inc bx
        cmp bx, 95
        jb .oc
.ocd:   mov byte [optline+bx], 0
        pop si
        ; options of the driver itself
.o:     mov al, [es:si]
        cmp al, 13
        je .done
        cmp al, 10
        je .done
        test al, al
        jz .done
        cmp al, '/'
        je .opt
        cmp al, '-'
        je .opt
        inc si
        jmp .o
.opt:   inc si
        ; token -> tok (upper case)
        xor di, di
.tk:    mov al, [es:si]
        cmp al, ' '
        jbe .te
        cmp al, '/'
        je .te
        cmp al, 'a'
        jb .tu
        cmp al, 'z'
        ja .tu
        sub al, 20h
.tu:    cmp di, 31
        jae .tn
        mov [tok+di], al
        inc di
.tn:    inc si
        jmp .tk
.te:    mov byte [tok+di], 0
        cmp word [tok], 'Q'             ; /Q: quiet, only errors on the screen
        jne .nq
        mov byte [quiet], 1
        or byte [cb+CB_FLAGS+2], CBF_QUIET >> 16
        jmp .o
.nq:    cmp dword [tok], 'NOVX'         ; /NOVXD: do not auto-load RDCULAP.386
        jne .nv
        cmp word [tok+4], 'D'
        jne .nv
        or word [cb+CB_OPTS], OPT_NOVXD
        jmp .o
.nv:    cmp word [tok], 'V'             ; /V: verbose
        jne .o
        or word [cb+CB_OPTS], OPT_VERBOSE
        jmp .o
.done:
        ; directory part of the path
        mov di, 0
        mov bx, 0
.d:     mov al, [pathbuf+di]
        test al, al
        jz .de
        cmp al, '\'
        je .dir
        cmp al, ':'
        jne .dn
.dir:   lea bx, [di+1]
.dn:    inc di
        jmp .d
.de:    ; substitute the core name after the directory
        push cs
        pop es
        mov si, corename
        lea di, [pathbuf+bx]
        cld
.copy:  lodsb
        stosb
        test al, al
        jnz .copy
        pop es
        ret

tok     times 32 db 0

find_vxd:
        ; A PS/2-only installation can enter enhanced mode without the
        ; separate static image. Offer the SIS only when the file is present.
        test word [cb+CB_OPTS], OPT_NOVXD
        jnz .done
        cmp byte [cb+CB_DOSVER+1], 7
        jae .done
        push es
        push cs
        pop es
        mov si, pathbuf
        mov di, cb+CB_VXDPATH
        mov dx, di
        cld
.path:  lodsb
        test al, al
        jz .name
        stosb
        cmp al, '\'
        je .dir
        cmp al, ':'
        jne .path
.dir:   mov dx, di
        jmp .path
.name:  mov di, dx
        mov si, vxdname
.copy:  lodsb
        stosb
        test al, al
        jnz .copy
        mov dx, cb+CB_VXDPATH
        mov ax, 4300h
        int 21h
        pop es
        jc .done
        test cx, 10h
        jnz .done
        mov byte [sis_ready], 1
.done:  ret

; ---------------------------------------------------------------------------
vcpi_detect:
        ; INT 67h must be installed
        push es
        xor ax, ax
        mov es, ax
        mov ax, [es:67h*4+2]
        pop es
        test ax, ax
        jz .no
        mov ax, 0DE00h
        int 67h
        test ah, ah
        jnz .no
        clc
        ret
.no:    stc
        ret

; XMS allocation (like function 09h: DX = KB -> AX = 1, DX = handle), above 16 MB when
; there is room there: Windows 3.x standard mode (and other 286 DOS extenders) can use only
; the extended memory below 16 MB, which the drivers should not take. The XMS driver gives
; the lowest free block that fits: a block filling the free memory below 16 MB, allocated
; first and freed after, pushes ours above it.
xah_kb          dw 0
xah_fill        dw 0
xms_alloc_high:
        push bx
        mov [xah_kb], dx
        call .alloc_image
        cmp ax, 1
        jne .return

        ; Sample the address. If locking fails, the main path retries the
        ; lock on this same handle and owns its cleanup on failure.
        mov dx, [emb_handle]
        mov ah, 0Ch
        call far [xmsentry]
        cmp ax, 1
        jne .keep
        mov byte [emb_locked], 1
        push dx
        push bx
        mov dx, [emb_handle]
        mov ah, 0Dh
        call release_xms
        pop bx
        pop dx
        jc .failed
        mov byte [emb_locked], 0
        cmp dx, 0100h
        jae .keep

        mov ax, 0100h
        sub ax, dx
        shl ax, 6
        shr bx, 10
        sub ax, bx
        jz .keep
        mov [xah_fill], ax
        call free_emb
        jc .failed
        mov dx, [xah_fill]
        mov ah, 09h
        call far [xmsentry]
        cmp ax, 1
        jne .plain
        mov [emb_filler], dx
        call .alloc_image
        push ax
        call free_filler
        pop ax
        jc .failed
        cmp ax, 1
        jne .plain
.keep:  mov dx, [emb_handle]
        mov ax, 1
        jmp .return
.plain: call .alloc_image
        jmp .return
.failed:
        xor ax, ax
.return:
        pop bx
        ret

.alloc_image:
        mov dx, [xah_kb]
        mov ah, 09h
        call far [xmsentry]
        cmp ax, 1
        jne .no_image
        mov [emb_handle], dx
.no_image:
        ret

; XMS move of xm_len bytes from conventional ESI(seg:off) to EMB offset EDI
xms_to_emb:
        mov [xm_len], ecx
        mov word [xm_sh], 0
        mov [xm_so], esi
        mov ax, [emb_handle]
        mov [xm_dh], ax
        mov [xm_do], edi
        mov si, xmove
        mov ah, 0Bh
        call far [xmsentry]
        cmp ax, 1
        jne .e
        clc
        ret
.e:     stc
        ret

; The init buffer: the memory after the driver's image while INIT runs (file pieces, page
; tables). DOS 5 and later say where the memory given to the driver ends (INIT request,
; offset 0Eh): an upper memory block of DEVICEHIGH may end only a little after the image,
; and writing past it destroyed what follows (a crash at the start with JEMM386's small
; UMBs). Use the 4 KB buffer inside the image in that case.
ibuf            dw initbuf
ichunk          dw 4000h
init_room:
        push es
        push bx
        les bx, [reqptr]
        movzx eax, word [es:bx+10h]     ; end of the memory for the driver
        shl eax, 4
        movzx edx, word [es:bx+0Eh]
        add eax, edx
        pop bx
        pop es
        movzx edx, word [rm_seg]
        shl edx, 4
        add edx, initbuf
        cmp eax, edx
        jb .x                           ; not given (DOS 4, DEVLOAD): the memory is there
        sub eax, edx
        cmp eax, 4000h + 16
        jae .x
        mov word [ibuf], smallbuf
        mov word [ichunk], 1000h
.x:     ret

; clear the init buffer (BX = bytes)
clrbuf:
        push es
        push cs
        pop es
        mov di, [ibuf]
        mov cx, bx
        xor al, al
        cld
        rep stosb
        pop es
        ret

; buffer far pointer for XMS moves
bufptr: mov esi, cs
        shl esi, 16
        mov si, [ibuf]
        ret

; What the driver's files are opened with: the buffer, and a PSP of the driver's own.
file_room:
        call init_room
        ; DOS AH=26h initializes a PSP in this resident extent. Supply an
        ; empty private JFT so there are no inherited handle references.
        push es
        mov dx, cs
        add dx, (core_file_psp - $$) / 16
        mov [core_psp], dx
        mov ah, 26h
        int 21h
        mov es, [core_psp]
        mov di, 18h
        mov ax, 0FFFFh
        mov cx, 10
        cld
        rep stosw
        mov word [es:32h], 20
        mov word [es:34h], 18h
        mov ax, es
        mov [es:36h], ax
        pop es
        ret

; Before anything else of the driver: its image, and the I2C module beside it where there is
; one, have to be of the build this file is of (scripts/rdcu-package.py). Each is opened,
; read once and closed. CF set: the line is said, and nothing but DOS's files was touched.
check_files:
        call file_room
        push es
        push cs
        pop es
        cld
        mov dx, pathbuf
        mov ax, 3D80h
        call core_file_call
        jnc .image
        call psp_path
        jc .no_image
        mov dx, pathbuf
        mov ax, 3D80h
        call core_file_call
        jc .no_image
.image: call same_package
        jc .no_image
        mov si, modname
        call open_beside
        jnc .module
        cmp ax, 2                       ; no such file: a package without it
        je .same
        jmp short .no_module
.module:
        call same_package
        jnc .same
.no_module:
        mov si, modname
        jmp short .say
.no_image:
        mov si, corename
.say:   mov dx, msg_package
        call print
        call printz
        mov dx, msg_package_end
        call print
        stc
        jmp short .done
.same:  clc
.done:  pop es
        ret

; Opens the file named at SI in the image's folder. ES = DS = CS. CF and AX as DOS gave them.
open_beside:
        push si
        mov si, pathbuf
        mov di, modpath
        mov bx, di
.path:  lodsb
        stosb
        cmp al, '\'
        je .name
        cmp al, ':'
        jne .more
.name:  mov bx, di
.more:  test al, al
        jnz .path
        mov di, bx
        pop si
.copy:  lodsb
        stosb
        test al, al
        jnz .copy
        mov dx, modpath
        mov ax, 3D80h
        jmp core_file_call

; The touch screens' fits out of RDCULAP.INI into the peer block (record 0062, section 5), or
; out of RDCULAP.NEW where a save was cut short. No file, and a line that is not one of ours,
; are passed over in silence: whether a record is whole the module sees by its seal.
FIT_FILE        equ 2048                ; read of it
FIT_NAME        equ 12                  ; bytes, rdculaps.h
FIT_LINE        equ 4 + 2 * FIT_NAME + 1 + 2 * RDCH_PEER_CALIB_SLOT_SIZE
FIT_NAMES       equ peer_block + RDCH_PEER_SETTINGS_DATA_OFF + 8
FIT_FOLDER      equ peer_block + RDCH_PEER_SETTINGS_DATA_OFF + 136      ; 80 bytes, rdculaps.h
read_fits:
        push es
        push cs
        pop es
        cld
        mov si, pathbuf                 ; where RDCULAPC.EXE finds the file
        mov di, FIT_FOLDER
        mov cx, 80 / 2
        rep movsw
        mov si, fitname
        call open_beside
        jnc .opened
        cmp ax, 2                       ; no such file
        jne .r
        mov si, fitnew
        call open_beside
        jc .r
.opened:
        mov [fhandle], ax
        mov bx, ax
        mov ah, 3Fh
        mov cx, FIT_FILE
        mov dx, [ibuf]
        call core_file_call
        jc .close
        mov si, dx
        add dx, ax                      ; the end of what was read
        xor bx, bx                      ; fits taken
.line:  lea ax, [si+FIT_LINE]
        cmp ax, dx
        ja .close
        cmp dword [si], 'Fit='
        jne .next
        push si
        add si, 4
        mov di, fitbuf
        mov cx, FIT_NAME
        call hexbytes
        jc .bad
        lodsb
        cmp al, ','
        jne .bad
        mov cx, RDCH_PEER_CALIB_SLOT_SIZE
        call hexbytes
        jc .bad
        cmp si, dx
        je .take
        mov al, [si]                    ; the end of the line
        cmp al, 13
        je .take
        cmp al, 10
        jne .bad
.take:  imul di, bx, FIT_NAME
        add di, FIT_NAMES
        mov si, fitbuf
        mov cx, FIT_NAME
        rep movsb
        imul di, bx, RDCH_PEER_CALIB_SLOT_SIZE
        add di, peer_block + RDCH_PEER_CALIB_OFF
        mov cx, RDCH_PEER_CALIB_SLOT_SIZE
        rep movsb
        inc bx
.bad:   pop si
        cmp bx, RDCH_PEER_CALIB_COUNT
        je .close
.next:  cmp si, dx
        jae .close
        lodsb
        cmp al, 10
        jne .next
        jmp .line
.close: call close_core
.r:     pop es
        ret

; CX bytes to DI from their hexadecimal digits at SI. CF set at another character.
hexbytes:
        call .digit
        jc .x
        mov ah, al
        call .digit
        jc .x
        shl ah, 4
        or al, ah
        stosb
        loop hexbytes
        clc
.x:     ret
.digit: lodsb
        sub al, '0'
        cmp al, 10
        jb .ok
        or al, 20h                      ; a letter, large or small, less '0'
        sub al, 'a' - '0'
        cmp al, 6
        jae .no
        add al, 10
.ok:    clc
        ret
.no:    stc
        ret
fitbuf  times FIT_NAME + RDCH_PEER_CALIB_SLOT_SIZE db 0

; AX = a file's handle: CF clear where its last 512 bytes hold this file's package mark. The
; file is closed whatever comes; a close that fails is a refusal.
same_package:
        mov [fhandle], ax
        mov bx, ax
        mov ax, 4202h                   ; from the end
        mov cx, 0FFFFh
        mov dx, -512
        call core_file_call
        jc .no
        mov ah, 3Fh
        mov cx, 512
        mov dx, [ibuf]
        call core_file_call
        jc .no
        mov cx, ax
        sub cx, PACKAGE_MARK
        jb .no
        inc cx
        mov di, [ibuf]
.look:  push cx
        push di
        mov si, package_mark
        mov cx, PACKAGE_MARK / 2
        repe cmpsw
        pop di
        pop cx
        je .yes
        inc di
        loop .look
.no:    call close_core
        stc
        ret
.yes:   jmp close_core

load_core:
        call file_room
        mov dx, pathbuf
        mov ax, 3D80h
        call core_file_call
        jnc .opened
        call psp_path
        jc .nofile
        mov dx, pathbuf
        mov ax, 3D80h
        call core_file_call
        jc .nofile
.opened:
        mov [fhandle], ax
        mov bx, [fhandle]
        mov ax, 4202h
        xor cx, cx
        xor dx, dx
        call core_file_call
        jc .nofile
        mov [actual_size], ax
        mov [actual_size+2], dx
        call .rewind
        jc .nofile
        mov bx, [fhandle]
        mov ah, 3Fh
        mov cx, HDR_SIZE
        mov dx, [ibuf]
        call core_file_call
        jc .nofile
        cmp ax, HDR_SIZE
        jne .bad
        mov bx, [ibuf]
        call validate_header
        jc .bad
        mov eax, [actual_size]
        mov [filesize], eax
        mov eax, [bx+12]
        sub eax, IMAGE_BASE
        mov [imgtotal], eax
        mov eax, [bx+36]
        mov [core_stack], eax
        lea si, [bx+16]
        push cs
        pop es
        mov di, corefn
        mov cx, FN_COUNT
        cld
        rep movsd

        ; XMS backs the page tables, image and resident engine pool.
        mov eax, [imgtotal]
        add eax, 4000h + 0FFFh
        and eax, 0FFFFF000h
        mov [coresize], eax
        add eax, CORE_POOL + 4096
        shr eax, 10
        mov dx, ax
        call xms_alloc_high
        cmp ax, 1
        jne .noemb
        mov ah, 0Ch
        call far [xmsentry]
        cmp ax, 1
        jne .noemb
        mov byte [emb_locked], 1
        mov [emb_phys], bx
        mov [emb_phys+2], dx
        mov eax, [emb_phys]
        add eax, 0FFFh
        and eax, 0FFFFF000h
        mov [pd_phys], eax
        sub eax, [emb_phys]
        mov [emb_off], eax

        call .rewind
        jc .nofile
        mov edi, [emb_off]
        add edi, 4000h
        mov edx, [filesize]
.rd:    test edx, edx
        jz .eof
        mov bx, [fhandle]
        mov ah, 3Fh
        movzx ecx, word [ichunk]
        cmp ecx, edx
        jbe .read
        mov cx, dx
.read:  push edx
        push cx
        mov dx, [ibuf]
        call core_file_call
        pop cx
        pop edx
        jc .nofile
        cmp ax, cx
        jne .bad
        movzx ecx, ax
        sub edx, ecx
        test cl, 1
        jz .even
        mov bx, [ibuf]
        mov si, cx
        mov byte [bx+si], 0
.even:  inc ecx
        and ecx, 0FFFFFFFEh
        push edx
        push edi
        push ecx
        call bufptr
        call xms_to_emb
        pop ecx
        pop edi
        pop edx
        jc .noemb
        add edi, ecx
        jmp .rd
.eof:   call close_core
        jc .nofile
        ; zero bss and stack
        mov bx, [ichunk]
        call clrbuf
        mov edi, [emb_off]
        add edi, 4000h
        add edi, [filesize]
        inc edi
        and edi, 0FFFFFFFEh
        mov edx, [emb_off]
        add edx, 4000h
        add edx, [imgtotal]
.z:     cmp edi, edx
        jae .zd
        mov ecx, edx
        sub ecx, edi
        movzx eax, word [ichunk]
        cmp ecx, eax
        jbe .zl
        mov ecx, eax
.zl:    inc ecx
        and ecx, 0FFFFFFFEh
        push edi
        push edx
        push ecx
        call bufptr
        call xms_to_emb
        pop ecx
        pop edx
        pop edi
        jc .noemb
        add edi, ecx
        jmp .z
.zd:    mov eax, [pd_phys]
        mov [cb+CB_COREPHYS], eax
        mov eax, [coresize]
        mov [cb+CB_CORESIZE], eax
        ; pool parameters (core window linear / physical)
        mov eax, [coresize]
        add eax, 80000000h
        mov [p_pool_lin], eax
        mov eax, [pd_phys]
        add eax, [coresize]
        mov [p_pool_phys], eax
        mov dword [p_pool_size], CORE_POOL
        mov eax, [cb+CB_CBLIN]
        mov [p_cb_lin], eax
        clc
        ret

.rewind:
        mov bx, [fhandle]
        mov ax, 4200h
        xor cx, cx
        xor dx, dx
        call core_file_call
        ret
.nofile:
        mov dx, msg_nofile
        call print
        mov si, pathbuf
        call printz
        mov dx, msg_nofile_end
        call print
        stc
        ret
.bad:   mov dx, msg_badfile
        call print
        stc
        ret
.noemb: mov dx, msg_noemb
        call print
        stc
        ret

; driver's path in the command tail of the running program (PSP:81h) and put the core file
; name next to it. CF clear: pathbuf holds the new path.
drvname         db DRVNAME, 0
psp_path:
        pushad
        push es
        mov ah, 62h
        int 21h
        mov es, bx
        movzx cx, byte [es:80h]
        cmp cx, 7Eh
        ja .fail
        mov si, 81h
        add cx, si                      ; end of the tail
.tok:   cmp si, cx
        jae .fail
        cmp byte [es:si], ' '
        ja .t0
        inc si
        jmp .tok
.t0:    mov bx, si                      ; token start
        mov dx, si                      ; name start (after the last '\' or ':')
.t1:    cmp si, cx
        jae .t2
        mov al, [es:si]
        cmp al, ' '
        jbe .t2
        inc si
        cmp al, '\'
        je .tn
        cmp al, ':'
        jne .t1
.tn:    mov dx, si
        jmp .t1
.t2:    cmp dx, bx                      ; a directory part is needed
        je .tok
        push si
        mov si, dx
        mov di, drvname
.cmp:   mov al, [cs:di]
        test al, al
        jz .match
        mov ah, [es:si]
        cmp ah, 'a'
        jb .up
        cmp ah, 'z'
        ja .up
        sub ah, 20h
.up:    cmp ah, al
        jne .no
        inc si
        inc di
        jmp .cmp
.no:    pop si
        jmp .tok
.match: pop si
        mov si, bx                      ; directory part to pathbuf
        xor di, di
.cp:    cmp si, dx
        jae .cpe
        cmp di, 80
        jae .fail
        mov al, [es:si]
        mov [pathbuf+di], al
        inc si
        inc di
        jmp .cp
.cpe:   mov si, corename
.cn:    mov al, [cs:si]
        mov [pathbuf+di], al
        inc si
        inc di
        test al, al
        jnz .cn
        pop es
        popad
        clc
        ret
.fail:  pop es
        popad
        stc
        ret

; RDTSC works on this CPU (some x86 SoCs, e.g. Vortex86, have a time stamp counter but do
; not report it in CPUID): CF clear when it runs and counts. An invalid opcode exception is
; caught through INT 06h (V86 monitors reflect it there).
printz: push ax
        push dx
        push si
.l:     mov dl, [cs:si]
        test dl, dl
        jz .e
        mov ah, 02h
        int 21h
        inc si
        jmp .l
.e:     pop si
        pop dx
        pop ax
        ret

; build descriptors, IDT, page tables and the VCPI switch structure
; set_desc: BX = selector, EAX = base, ECX = limit (20 bit), DL = access, DH = flags (G/D in bits 7/6)
set_desc:
        mov [gdt+bx], cx
        mov [gdt+bx+2], ax
        shr eax, 16
        mov [gdt+bx+4], al
        mov [gdt+bx+5], dl
        shr ecx, 16
        and cl, 0Fh
        or cl, dh
        mov [gdt+bx+6], cl
        mov [gdt+bx+7], ah
        ret

setup_pm:
        mov bx, SEL_CODE32
        xor eax, eax
        mov ecx, 0FFFFFh
        mov dx, 0C09Ah
        call set_desc
        mov bx, SEL_DATA32
        xor eax, eax
        mov ecx, 0FFFFFh
        mov dx, 0C092h
        call set_desc
        mov bx, SEL_CODE16
        mov eax, [drv_lin]
        mov ecx, 0FFFFh
        mov dx, 009Ah
        call set_desc
        mov bx, SEL_DATA16
        mov eax, [drv_lin]
        mov ecx, 0FFFFFh
        mov dx, 8092h
        call set_desc
        mov bx, SEL_TSS
        mov eax, [drv_lin]
        add eax, tss
        mov ecx, 67h
        mov dx, 0089h
        call set_desc
        ; gdtr / idtr / far pointers
        mov eax, [drv_lin]
        add eax, gdt
        mov [gdtr+2], eax
        mov eax, [drv_lin]
        add eax, pm_idt
        mov [pm_idtr+2], eax
        mov eax, [drv_lin]
        add eax, pm32
        mov [pm_target], eax
        mov [vsw_eip], eax
        mov eax, [drv_lin]
        add eax, gdtr
        mov [vsw_gdtr], eax
        mov eax, [drv_lin]
        add eax, pm_idtr
        mov [vsw_idtr], eax
        mov eax, [drv_lin]
        add eax, vcpi_sw
        mov [vcpi_sw_lin], eax
        mov eax, [pd_phys]
        mov [vsw_cr3], eax
        ; exception gates
        mov cx, 0
.g:     mov bx, cx
        shl bx, 3
        mov si, cx
        imul si, si, exc1 - exc0
        add si, exc0
        movzx eax, si
        add eax, [drv_lin]
        mov [pm_idt+bx], ax
        mov word [pm_idt+bx+2], SEL_CODE32
        mov word [pm_idt+bx+4], 8E00h
        shr eax, 16
        mov [pm_idt+bx+6], ax
        inc cx
        cmp cx, 32
        jb .g
        mov eax, [drv_lin]
        add eax, nmi32
        mov [pm_idt+2*8], ax
        shr eax, 16
        mov [pm_idt+2*8+6], ax

        ; page table 0: identity (real mode) or the VCPI server's first table
        mov bx, 4096
        call clrbuf
        cmp byte [vcpi_ok], 0
        je .ident
        push es
        push cs
        pop es
        mov di, [ibuf]
        mov si, gdt+SEL_VCPI
        mov ax, 0DE01h
        int 67h
        pop es
        test ah, ah
        jnz .fail
        mov [vcpi_pmentry], ebx
        or word [cb+CB_FLAGS], CBF_VCPI
        ; the HMA (100000h-10FFFFh) as it is: a server emulating A20 by paging may have it
        ; wrapped to 0-FFFFh at this moment, and DOS=HIGH keeps its buffers there
        mov di, [ibuf]
        add di, 256*4
        mov eax, 100000h
        mov cx, 16
.hma:   mov edx, [di]
        and edx, 0FFFh
        or edx, eax
        or edx, 7
        mov [di], edx
        add eax, 1000h
        add di, 4
        loop .hma
        jmp .pt0
.ident: xor eax, eax
        mov di, [ibuf]
        mov cx, 1024
.i:     mov edx, eax
        or edx, 7
        mov [di], edx
        add eax, 1000h
        add di, 4
        loop .i
.pt0:   mov edi, [emb_off]
        add edi, 1000h
        mov ecx, 4096
        call bufptr
        call xms_to_emb
        jc .fail
        ; core window page table: 80000000h -> EMB
        mov bx, 4096
        call clrbuf
        mov eax, [pd_phys]
        mov di, [ibuf]
        mov edx, [coresize]
        add edx, CORE_POOL
        shr edx, 12
        cmp edx, 1024
        jbe .wl
        mov edx, 1024
.wl:    mov cx, dx
.w:     mov ebx, eax
        or ebx, 3
        mov [di], ebx
        add eax, 1000h
        add di, 4
        loop .w
        mov edi, [emb_off]
        add edi, 2000h
        mov ecx, 4096
        call bufptr
        call xms_to_emb
        jc .fail
        ; page directory
        mov bx, [ibuf]
        mov eax, [pd_phys]
        add eax, 1007h
        mov [bx], eax
        mov eax, [pd_phys]
        add eax, 2003h
        mov [bx+512*4], eax
        mov eax, [pd_phys]
        mov edi, [emb_off]
        mov ecx, 4096
        call bufptr
        call xms_to_emb
        jc .fail
        clc
        ret
.fail:  mov dx, msg_noemb
        call print
        stc
        ret

        align 16
smallbuf:       times 4096 db 0
initbuf:
