; rdcumous.asm - RDCUMOUS.DRV, module MOUSE: the Windows 3.x mouse driver for USB mice in
; real and standard mode, with the wheel, the back and forward buttons and autoscroll
; through the wheel helper RDCUWHL.EXE (design record 0006; roadmap tasks 6.2 and 6.3).
;
; Adapted from WINUSB 1.2's src/win/winmouse.asm (WINMOUSE.DRV), at
; https://github.com/ages2001/WINUSB, commit 931b07fed072d1234be0c9c70c0760d43a746722,
; which carries no notice of its own; held to it by scripts/arrival/dos-ranges.json.
; A thin front end (D8): the USB mice are RDCUDOS.SYS's, which leaves their motion in its
; mailbox (rdcures.inc, mq_flags to mb_absy; rdcukq.c, ps2_flush); this driver finds the
; mailbox through RDCUDOS.SYS's interface on INT 2Fh, whose multiplex id it finds by its
; installation answer (rdcumx.inc), and reads it on every timer tick. Without that driver it
; takes the mailbox of RDCULAP.SYS, the built-in devices' driver, the same way (design record
; 0058, section 7).
;
; Left out of WINUSB's lines (record 0006, section 2): the PS/2 mouse driven through the
; keyboard controller (D4), Windows 95's paths (question 6), and the OLDWIN build for
; Windows 1 and 2 (D14). In 386 enhanced mode a PS/2 mouse is driven through the BIOS's
; pointing device calls with VMD told of it (roadmap question 150; record 0010, section
; 8.4), whether RDCUENH.386 is loaded or not, its buttons merged with the USB mice's. In
; 386 enhanced mode it also registers MouseCallback with
; RDCUENH.386's protected-mode entry, if that driver is loaded, from WINUSB's lines for
; WINUSB.386 with this repository's VxD id (design record 0010, sections 8.2, 20.8 and
; 22.10; task 7.3). The VxD refuses the registration while its input delivery is closed.
; And LapCallback with RDCULAP.386 (design record 0060, section 9), which reads a built-in
; touch pad in its own protocol. The BIOS's pointing device route stays enabled beside it:
; it is silent while that VxD has the pad, and works again by itself afterwards.
;
; Buttons: bit 0 left, 1 right, 2 middle, 3 back (4th), 4 forward (5th). The wheel and the
;   tilt are posted to the window registered with RdcUsbSetWheelWindow (RDCUWHL.EXE). Back
;   and forward are typed as Alt+Left / Alt+Right. The middle button goes to the helper when
;   it asked for it (autoscroll); during autoscroll (RdcUsbAutoScroll) the motion moves an
;   offset the helper reads instead of the cursor, and a click ends it. The helper answers
;   each post by RdcUsbWheelAck; one silent for two seconds is dropped (record 0006, M8).

        bits 16

%include "rdcupopf.inc"
segment _TEXT public class=CODE use16
segment _DATA public class=DATA use16
group DGROUP _DATA

extern GetModuleHandle
extern GetProcAddress
extern GetWinFlags

extern GetVersion

; The DOS driver's interface on INT 2Fh (record 0006, section 3; design record 0007): its
; multiplex id found at run time among C0h to FFh by its installation answer, as roadmap
; question 24 decided; the answer's words, the interface's major version and the public
; block's offsets are src/include/rdcuapi.inc's
%include "rdcuapi.inc"
; the mouse block, at the offset the public block gives (src/dos/rdcures.inc, mq_flags to mb_absy)
CBF_WINMBOX     equ 2000h               ; rdcuc2.inc, record 0006 section 3 M6
; RDCULAP.SYS's answer and the mailbox in its control block, at ES:DI (design record 0058,
; section 7): dx to mb_flags stand as in the block above, from LAP_BOX
LAP_MX_CX       equ 'LP'
LAP_API         equ 0100h
LAP_FLAGS       equ 12                  ; CBF_MBOX there while this driver holds the mailbox
CBF_MBOX        equ 1000h
LAP_BOX         equ 300                 ; the wheel word, and MB_DX to MB_FLAGS from here
LAP_ABS         equ 2042                ; mb_absx, mb_absy
MB_WHEELCTL     equ 2
MB_DX           equ 4
MB_DY           equ 6
MB_DZ           equ 8
MB_BTN          equ 9
MB_FLAGS        equ 11
MB_ABSX         equ 12

WM_WINWHEEL      equ 0400h + 3D3h
WM_WINTILT       equ 0400h + 3D4h
WM_WINMBUTTON    equ 0400h + 3D5h                ; wParam 1 middle button pressed, 0 released
WM_WINASEND      equ 0400h + 3D6h                ; a click ended autoscroll

SF_MOVEMENT     equ 0001h
SF_B1_DOWN      equ 0002h
SF_B1_UP        equ 0004h
SF_B2_DOWN      equ 0008h
SF_B2_UP        equ 0010h
SF_B3_DOWN      equ 0020h                       ; Windows 95/98/ME
SF_B3_UP        equ 0040h
SF_ABSOLUTE     equ 8000h                       ; BX, CX: normalized 0..65535

WO_XBUTTONS     equ 01h                         ; SetWheelOptions: back / forward keys
WO_MIDDLE       equ 02h                         ; middle button to the helper (autoscroll)

VK_MENU         equ 12h
VK_LEFT         equ 25h
VK_RIGHT        equ 27h

RDC_VXD_ID      equ 6D40h               ; RDCUENH.386's DDB id (src/win386/rdcuent.asm)
LAP_VXD_ID      equ 6D42h               ; RDCULAP.386's, and its interface (rdculav.h)
LAP_ASYNC       equ 4D50h               ; BX: the answer may come by the callback
LAP_MESSAGE     equ 0006h               ; DI: 2 the pad was taken, 4 it was given back
LAP_FROM_PAD    equ 0008h               ; DI: the pad's port is that VxD's

segment _DATA
event_proc      dd 0
vxd_entry       dd 0                    ; RDCUENH.386's PM entry, set while registered
lap_entry       dd 0                    ; RDCULAP.386's, the same
hwnd_wheel      dw 0
postmsg         dd 0
user_name       db 'USER', 0
enabled         db 0
last_buttons    db 0
absmode         db 0                    ; deliver: AX/BX are an absolute position
swap            db 0
hooked08        db 0
in_timer        db 0
latch           db 0
armed           db 0
granted         db 0
initial_held    db 0
delivered_down  db 0                    ; SF_Bn_DOWN bits delivered to event_proc
cb_sel          dw 0
cb_off          dw 0
old08           dd 0
mplex           db 0                    ; the DOS driver's multiplex id, 0 none found
wflags          db 0                    ; GetWinFlags' low byte, kept for the scan
want_cx         dw 0                    ; the signature the scan asks for
lap_free        dw 0                    ; RDCULAP.SYS's CX from function 03h, 1: it leaves the PS/2 device
usb_there       db 0                    ; RDCUDOS.SYS answered: RDCULAP.SYS is not asked
mb_fence        dw 0                    ; the route word, its bit set while the mailbox is ours
mb_fence_bit    dw 0
mb_wheel        dw 0                    ; the wheel word
mb_abs          dw 0                    ; mb_absx, mb_absy behind it
w_ticks         dw 0                    ; record 0006, M8: the timer's ticks while the mailbox is read
ack_n           db 0                    ; a post to the helper not yet answered by RdcUsbWheelAck
ack_t0          dw 0                    ; the tick of that post
dropped_hwnd    dw 0                    ; the helper's window dropped for its silence
dropped_opts    db 0                    ; its options then
rmregs          times 50 db 0
vmd_entry       dd 0                    ; VMD's protected-mode entry
old74           dd 0
ps2bios         db 0                    ; enhanced mode: the BIOS's PS/2 mouse enabled
bios_flag       db 0                    ; a report from the BIOS not yet delivered
bios_stat       db 0
bios_x          db 0
bios_y          db 0
ps2_btn         db 0                    ; enhanced mode: the PS/2 mouse's held buttons
usb_btn         db 0                    ; and the USB mice's
lap_btn         db 0                    ; and RDCULAP.386's sources'
lap_pad         db 0                    ; those of them that are the PS/2 pad's
lap_stale       db 0                    ; the BIOS's packets not believed after the pad was taken
dos_mouse       db 0                    ; a DOS mouse driver answered INT 33h
vmd_told        db 0                    ; VMD takes the device's kind once a session
pic_master      db 0                    ; the PICs' mask bits as they were, IRQ 2
pic_slave       db 0                    ; and IRQ 12
busy            db 0                    ; an event is being delivered
pend_wheel      dw 0
pend_tilt       dw 0
QMAX            equ 8
q_len           db 0                    ; the reports that came while busy, in order: the
q_btn           times QMAX db 0         ; buttons, whether the entry changes them (and then
q_chg           times QMAX db 0         ; takes no later movement), and the movement with
q_abs           times QMAX db 0         ; them (or the position, q_abs 1)
q_x             times QMAX dw 0
q_y             times QMAX dw 0
win4            db 0FFh                 ; Windows 95/98/ME (0FFh: not checked yet)
wopts           db WO_XBUTTONS          ; SetWheelOptions
keybd_ev        dd 0                    ; USER.keybd_event
mid_ww          db 0                    ; the middle button press went to the helper
as_on           db 0                    ; autoscroll running
as_x            dw 0                    ; motion since autoscroll started
as_y            dw 0
swallow         db 0                    ; buttons whose release is not delivered
ev_dx           dw 0
ev_dy           dw 0
ev_flags        dw 0
ev_btn          db 0
ev_chg          db 0

segment _TEXT

; ---------------------------------------------------------------------------
; DLL entry: DI = hInstance, DS = data segment
global LibEntry
LibEntry:
..start:
        mov ax, 1
        retf

; int FAR PASCAL WEP(int)
global WEP
WEP:
        mov ax, 1
        retf 2

; DS = DGROUP: win4 = 1 on Windows 95/98/ME (GetVersion 3.95 and later)
chk_win4:
        cmp byte [win4], 0FFh
        jne .x
        push ax
        push bx
        push cx
        push dx
        push es
        call far GetVersion
        mov byte [win4], 0
        cmp al, 3
        ja .y
        jb .r
        cmp ah, 95
        jb .r
.y:     mov byte [win4], 1
.r:     pop es
        pop dx
        pop cx
        pop bx
        pop ax
.x:     ret

; int FAR PASCAL Inquire(LPMOUSEINFO)
global Inquire
Inquire:
        push bp
        mov bp, sp
        push ds
        push di
        mov ax, DGROUP
        mov ds, ax
        call chk_win4
        cld
        les di, [bp+6]
        mov al, 1                       ; msExists
        stosb
        mov al, 0FFh                    ; msRelative
        stosb
        mov ax, 2                       ; msNumButtons: 3 where Windows knows the middle button
        add al, [win4]
        stosw
        mov ax, 125                     ; msRate
        stosw
        mov ax, 2                       ; thresholds
        stosw
        stosw
        xor ax, ax                      ; resolution
        stosw
        stosw
        mov ax, 14
        pop di
        pop ds
        pop bp
        retf 4

; void FAR PASCAL Enable(FARPROC lpEventProc)
global Enable
Enable:
        push bp
        mov bp, sp
        push ds
        push si
        push di
        mov ax, DGROUP
        mov ds, ax
        pushf
        cli
        mov ax, [bp+6]
        mov dx, [bp+8]
        cmp ax, [event_proc]
        jne .new_proc
        cmp dx, [event_proc+2]
        je .keep_proc
.new_proc:
        mov byte [delivered_down], 0    ; a replacement consumer has seen no downs
        mov [event_proc], ax
        mov [event_proc+2], dx
.keep_proc:
        popf_if
        cmp byte [enabled], 0
        jne .done
        call chk_win4
        call resolve_user
        mov ax, 1600h                   ; enhanced mode?
        int 2Fh
        test al, 7Fh
        jnz .enhanced
        ; USB mice: RDCUDOS.SYS leaves the movement in its mailbox, read on every timer tick
        call mbox_setup
        jc .alone
        mov bl, 0Ch                     ; mailbox and BIOS capture (0049, section 5.2)
        call mbox_mode
        jc .unmap
        test ax, ax
        jnz .unmap
        mov byte [granted], 1
        call hook08
        jc .release
        push es
        pushf
        cli
        mov es, [cb_sel]
        call fence
        jz .fenced
        mov al, [es:bx+MB_BTN]
        and al, 1Fh
        mov [last_buttons], al
        mov [initial_held], al
        ; Only a press latched after the held sample proves a new down
        ; (0049, sections 3 and 5.2). Keep pending absolute input.
        and byte [es:bx+MB_FLAGS], 89h   ; preserve everything except press bits
        mov byte [armed], 1
        popf_if
        pop es
        call wheel_sync
        cmp word [want_cx], LAP_MX_CX
        jne .nombox                     ; RDCUDOS.SYS reads the PS/2 mouse itself
        cmp word [lap_free], 1
        jne .nombox                     ; and RDCULAP.SYS the pad
        call bios_ps2_enable
        jmp .nombox
        ; No DOS driver has the pointing device: a plain PS/2 mouse, by the BIOS (design record
        ; 0058, section 7). A RDCUDOS.SYS that refuses is not replaced.
.alone: cmp byte [usb_there], 0
        jne .nombox
        call bios_ps2_enable
        jmp .nombox
.fenced:
        call unhook08
        popf_if
        pop es
.release:
        call mbox_release
        jmp .nombox
.unmap:
        call mbox_free
        jmp .nombox
.enhanced:
        ; RDCUENH.386's PM entry by INT 2Fh 1684h, function 1 with CX:DX
        ; (record 0010, section 20.8). A refusal leaves nothing to disable.
        mov ax, 1684h
        mov bx, RDC_VXD_ID
        xor di, di
        mov es, di
        int 2Fh
        mov ax, es
        or ax, di
        jz .ps2
        mov [vxd_entry], di
        mov [vxd_entry+2], es
        mov ax, 1                       ; register callback CX:DX
        mov cx, cs
        mov dx, MouseCallback
        call far [vxd_entry]
        test ax, ax
        jz .ps2
        mov word [vxd_entry], 0
        mov word [vxd_entry+2], 0
        ; a PS/2 mouse beside the USB mice, with or without RDCUENH.386
.ps2:   call bios_ps2_enable
        call lap_register
.nombox:
        mov byte [enabled], 1
.done:
        pop di
        pop si
        pop ds
        pop bp
        retf 4
; RDCULAP.386's PM entry by INT 2Fh 1684h, function 1 with BX LAP_ASYNC and CX:DX. AX 1: the
; callback says what comes of it; 0: served from now; anything else: refused. A refusal
; leaves nothing to disable.
lap_register:
        mov ax, 1684h
        mov bx, LAP_VXD_ID
        xor di, di
        mov es, di
        int 2Fh
        mov ax, es
        or ax, di
        jz .x
        mov [lap_entry], di
        mov [lap_entry+2], es
        mov ax, 1
        mov bx, LAP_ASYNC
        mov cx, cs
        mov dx, LapCallback
        call far [lap_entry]
        cmp ax, 1
        jbe .x
        mov word [lap_entry], 0
        mov word [lap_entry+2], 0
.x:     ret

; INT 15h pointing device call with retries on transmission errors. AX, BX as for INT 15h.
i15:
        push cx
        mov cx, 20
.r:     push ax
        push bx
        int 15h
        pop bx
        jnc .ok
        cmp ah, 4                       ; transmission error: retry
        pop ax
        jne .f
        loop .r
.f:     stc
        pop cx
        ret
.ok:    pop ax
        pop cx
        ret

; Enable a PS/2 mouse through the BIOS, and in enhanced mode tell VMD about it. As
; Windows' own PS/2 driver does (the DDK's ps2.asm), the BIOS is called with every
; interrupt of the first PIC but the keyboard's and the cascade masked, and a DOS mouse
; driver found now is enabled again at Disable.
bios_ps2_enable:
        int 11h
        test al, 04h                    ; pointing device installed?
        jz .x
        in al, 0A1h                     ; the mask bits of IRQ 12 and IRQ 2 as they were
        and al, 10h
        mov [pic_slave], al
        in al, 21h
        and al, 04h
        mov [pic_master], al
        mov ax, 0015h                   ; a DOS mouse driver? its state's size, asked
        xor bx, bx                      ; without the reset that would take its event
        int 33h                         ; handler from a program
        test bx, bx
        jz .nodos
        mov byte [dos_mouse], 1
.nodos: in al, 21h
        push ax
        or al, 0F9h
        out 21h, al
        call .dev
        cmp byte [ps2bios], 0
        jne .up
        call dos_mouse_back             ; with the interrupts still masked
.up:    pop ax
        out 21h, al
        cmp byte [ps2bios], 0
        je .x
        call hook74
        cmp byte [vmd_told], 0
        jne .x
        ; VMD: mouse type PS/2 on vector 74h, so IRQ 12 is routed to the system VM
        xor di, di
        mov es, di
        mov ax, 1684h
        mov bx, 000Ch
        int 2Fh
        mov ax, es
        or ax, di
        jz .x
        mov [vmd_entry], di
        mov [vmd_entry+2], es
        mov ax, 100h
        mov bx, 7404h
        call far [vmd_entry]
        jc .x                           ; refused: told again at the next Enable
        mov byte [vmd_told], 1
.x:     ret
.dev:
        mov ax, 0C205h                  ; initialize, 3-byte packets
        mov bh, 3
        call i15
        jc .x
        mov ax, 0C201h                  ; reset
        call i15
        jc .x
        mov ax, 0C203h                  ; resolution 8 counts/mm
        mov bh, 3
        call i15
        jc .x
        mov ax, 0C207h                  ; install our handler
        push cs
        pop es
        mov bx, BiosCallback
        call i15
        jc .x
        call .rest
        cmp byte [ps2bios], 0
        jne .x2
        mov ax, 0C207h                  ; not enabled: the handler taken out again
        xor bx, bx
        mov es, bx
        call i15
.x2:    ret
.rest:
        mov ax, 0C206h                  ; 1:1 scaling
        mov bh, 1
        call i15
        jc .x
        mov ax, 0C202h                  ; 100 reports per second
        mov bh, 5
        call i15
        jc .x
        mov byte [bios_flag], 0
        mov ax, 0C200h                  ; enable
        mov bh, 1
        call i15
        jc .x
        mov byte [ps2bios], 1
        ret

; the device disabled first, then its handler, the vector and the masks given back
bios_ps2_disable:
        cmp byte [ps2bios], 0
        je .x
        in al, 21h
        push ax
        or al, 0F9h
        out 21h, al
        mov ax, 0C200h
        xor bh, bh
        call i15
        mov ax, 0C207h
        xor bx, bx
        mov es, bx
        call i15
        call dos_mouse_back             ; with the interrupts still masked
        pop ax
        out 21h, al
        mov al, 74h
        mov di, old74
        call resetvec
        in al, 0A1h
        and al, 0EFh
        or al, [pic_slave]
        out 0A1h, al
        in al, 21h
        and al, 0FBh
        or al, [pic_master]
        out 21h, al
        mov byte [ps2bios], 0
.x:     ret

; a DOS mouse driver found at the setup: enabled again (INT 33h 0020h)
dos_mouse_back:
        cmp byte [dos_mouse], 0
        je .x
        mov byte [dos_mouse], 0
        mov ax, 0020h
        int 33h
.x:     ret

; called by the BIOS IRQ 12 handler with status, X, Y, Z on the stack
BiosCallback:
        push bp
        mov bp, sp
        push ax
        push ds
        mov ax, DGROUP
        mov ds, ax
        mov al, [bp+0Ch]
        mov [bios_stat], al
        mov al, [bp+0Ah]
        mov [bios_x], al
        mov al, [bp+08h]
        mov [bios_y], al
        mov byte [bios_flag], 1
        pop ds
        pop ax
        pop bp
        retf

hook74:
        mov al, 74h
        mov di, old74
        mov dx, Irq12
        call setvec
        in al, 0A1h
        and al, 0EFh
        out 0A1h, al
        in al, 21h
        and al, 0FBh
        out 21h, al
        ret

; standard and real mode: locate the mouse block (INT 2Fh, function 00h of the ids C0h to
; FFh in turn until one gives the installation answer, in protected mode through DPMI) and
; make a selector for it. RDCUDOS.SYS is asked for over all ids first, so that its
; aggregate of the mice is never passed by; only where none answers as it, RDCULAP.SYS.
; CF set when no id answers so.
mbox_setup:
        push es
        push di
        call far GetWinFlags
        mov [wflags], al
        mov byte [usb_there], 0
        mov word [want_cx], RDCU_MX_CX
.pass:  mov byte [mplex], RDCU_MX_FIRST
.scan:  test byte [wflags], 1
        jnz .pm
        mov ah, [mplex]                 ; real mode (Windows 3.0 WIN /R): call it directly
        xor al, al
        xor bx, bx                      ; no word of the answer left from an earlier call
        xor cx, cx
        xor dx, dx
        int 2Fh
        cmp al, 0FFh
        jne .fail
        cmp bx, RDCU_MX_BX
        jne .fail
        cmp cx, [want_cx]
        jne .fail
        call mb_locate                  ; DI to the mouse block, CF where the answer is not taken
        jc .fail
        mov [cb_sel], es
        mov [cb_off], di
        jmp .ok
.pm:    call mbox_regs
        mov ah, [mplex]
        mov [rmregs+1Ch], ax
        call mbox_simulate
        jc .fail
        cmp byte [rmregs+1Ch], 0FFh     ; AL
        jne .fail
        cmp word [rmregs+10h], RDCU_MX_BX ; BX
        jne .fail
        mov ax, [want_cx]
        cmp [rmregs+18h], ax            ; CX
        jne .fail
        call mbox_map
        jc .gone
        push es
        mov es, [cb_sel]
        mov di, [rmregs+00h]            ; DI
        mov dx, [rmregs+14h]            ; DX
        call mb_locate
        pop es
        jc .unmap
        mov [cb_off], di
.ok:    clc
        jmp .x
.unmap:
        call mbox_free
        jmp .fail
.gone:  cmp word [want_cx], RDCU_MX_CX  ; RDCUDOS.SYS answered, its block not mapped
        jne .fail
        mov byte [usb_there], 1
.fail:  inc byte [mplex]                ; the next id, up to FFh
        jnz .scan
        cmp word [want_cx], LAP_MX_CX
        je .none
        cmp byte [usb_there], 0
        jne .none
        mov word [want_cx], LAP_MX_CX
        jmp .pass
.none:  stc
.x:     pop di
        pop es
        ret

; DPMI 0.9, INT 31h 0000h/0007h/0008h. Own a writable 64 KiB data
; descriptor so Disable can free it (0049, section 5.2).
mbox_map:
        mov cx, 1
        xor ax, ax
        int 31h
        jc .x
        mov [cb_sel], ax
        mov bx, ax
        movzx edx, word [rmregs+22h]    ; returned real-mode ES
        shl edx, 4
        mov ecx, edx
        shr ecx, 16
        mov ax, 0007h
        int 31h
        jc .fail
        xor cx, cx
        mov dx, 0FFFFh
        mov ax, 0008h
        int 31h
        jnc .x
.fail:  call mbox_free
        stc
.x:     ret

mbox_free:
        mov bx, [cb_sel]
        mov word [cb_sel], 0
        mov word [cb_off], 0
        test bx, bx
        jz .x
        test byte [wflags], 1
        jz .x
        mov ax, 0001h                   ; DPMI 0.9, free LDT descriptor
        int 31h
.x:     ret

mbox_regs:
        push ds
        pop es
        mov di, rmregs
        mov cx, 25
        xor ax, ax
        cld
        rep stosw
        ret

mbox_simulate:
        mov di, rmregs
        mov ax, 0300h                   ; DPMI 0.9, simulate real-mode interrupt
        mov bx, 002Fh
        xor cx, cx
        int 31h
        ret

; BL = mode request. AX = DOS result, CF = DPMI failure (0049, section 5.2).
mbox_mode:
        test byte [wflags], 1
        jnz .pm
        mov ah, [mplex]
        mov al, 03h
        xor cx, cx
        int 2Fh
        mov [lap_free], cx
        clc
        ret
.pm:    push es
        push di
        call mbox_regs
        mov [rmregs+10h], bl
        mov ah, [mplex]
        mov al, 03h
        mov [rmregs+1Ch], ax
        call mbox_simulate
        mov ax, [rmregs+18h]
        mov [lap_free], ax
        mov ax, [rmregs+1Ch]
        pop di
        pop es
        ret

mbox_release:
        cmp byte [granted], 0
        je .free
        xor bl, bl
        call mbox_mode
        mov byte [granted], 0
.free:  jmp mbox_free

; ES:DI the installation answer's block, DX the answer's DX: DI the mouse block and where
; its route word, wheel word and position are, CF clear; CF set where the answer is not
; taken. RDCUDOS.SYS's (design record 0007, sections 3.2 and 11): a public block (RDCB) is
; followed only where its major version, DH's, and its mouse layout are this driver's; a
; DOS driver from before the public block answered DX 0001h, the mouse block's layout, with
; ES:DI at the mouse block itself, whose first words (the flags and the wheel word) are
; never RDCB. RDCULAP.SYS's (record 0058, section 7): DX 0100h and ES:DI its control block.
mb_locate:
        cmp word [want_cx], LAP_MX_CX
        je .lap
        mov byte [usb_there], 1         ; whatever its block, it is not replaced
        cmp word [es:di+RDCU_PB_SIG], 'RD'
        jne .old
        cmp word [es:di+RDCU_PB_SIG+2], 'CB'
        jne .old
        cmp dh, RDCU_API_MAJOR
        jne .no
        cmp byte [es:di+RDCU_PB_VERSION+1], RDCU_API_MAJOR
        jne .no
        cmp word [es:di+RDCU_PB_MLAYOUT], RDCU_MB_LAYOUT
        jne .no
        add di, [es:di+RDCU_PB_MOUSE]
        jmp .usb
.old:   cmp dx, RDCU_MB_LAYOUT
        jne .no
.usb:   mov [mb_fence], di              ; the block's first word, MB_ROUTE
        mov word [mb_fence_bit], CBF_WINMBOX
        lea ax, [di+MB_WHEELCTL]
        mov [mb_wheel], ax
        lea ax, [di+MB_ABSX]
        mov [mb_abs], ax
        clc
        ret
.lap:   cmp dx, LAP_API
        jne .no
        lea ax, [di+LAP_FLAGS]
        mov [mb_fence], ax
        mov word [mb_fence_bit], CBF_MBOX
        lea ax, [di+LAP_ABS]
        mov [mb_abs], ax
        add di, LAP_BOX
        mov [mb_wheel], di
        clc
        ret
.no:    stc
        ret

; Interrupt vectors are set through DOS: the DOS extender of Windows 3.0 standard mode
; routes hardware interrupts to vectors set this way (not to DPMI 0205h), and real mode
; has no DPMI at all. AL = vector, DS:DX = handler; old vector -> [DI]
setvec:
        push es
        push bx
        push ax
        mov ah, 35h
        int 21h
        mov [di], bx
        mov [di+2], es
        pop ax
        push ds
        push cs
        pop ds
        mov ah, 25h
        clc
        int 21h
        pop ds
        pop bx
        pop es
        ret

; AL = vector, restore from [DI]
resetvec:
        push ds
        mov dx, [di]
        mov ds, [di+2]
        mov ah, 25h
        int 21h
        pop ds
        ret

hook08:
        cmp byte [hooked08], 0
        je .install
        clc
        ret
.install:
        mov al, 08h
        mov di, old08
        mov dx, Timer08
        call setvec
        jc .x
        mov byte [hooked08], 1
.x:     ret

unhook08:
        cmp byte [hooked08], 0
        je .x
        ; Record 0049, section 5.2 limits Disable to configurations without
        ; a later hook: restore our predecessor even if the vector changed.
        mov al, 08h
        mov di, old08
        call resetvec
        mov byte [hooked08], 0
.x:     ret

; void FAR PASCAL Disable(void)
global Disable
Disable:
        pushf
        push ds
        push si
        push di
        mov ax, DGROUP
        mov ds, ax
        cmp byte [enabled], 0
        je .done
        mov byte [enabled], 0           ; a delivery this interrupted posts nothing more
        cmp word [lap_entry+2], 0
        je .nolap
        mov ax, 2                       ; RDCULAP.386: the pad to Windows' keyboard driver
        call far [lap_entry]
        mov word [lap_entry], 0
        mov word [lap_entry+2], 0
.nolap:
        call bios_ps2_disable
        mov byte [ps2_btn], 0
        mov byte [usb_btn], 0
        mov byte [lap_btn], 0
        mov byte [lap_pad], 0
        mov byte [lap_stale], 0
        call pend_clear
        cmp word [vxd_entry+2], 0
        je .novxd
        mov ax, 2                       ; RDCUENH.386: disable the callback
        call far [vxd_entry]
        mov word [vxd_entry], 0
        mov word [vxd_entry+2], 0
.novxd:
        pushf
        cli
        mov byte [armed], 0
        call unhook08
        popf_if
        call mbox_release
        mov al, [delivered_down]
        xor ah, ah
        shl ax, 1                      ; SF_Bn_DOWN -> SF_Bn_UP
        mov byte [last_buttons], 0
        mov byte [initial_held], 0
        mov byte [latch], 0
        mov byte [absmode], 0
        mov byte [mid_ww], 0
        mov byte [as_on], 0
        mov word [as_x], 0
        mov word [as_y], 0
        mov byte [swallow], 0
        ; Keep the active helper registration, clear pending posts and recovery.
        mov byte [ack_n], 0
        mov word [ack_t0], 0
        mov word [dropped_hwnd], 0
        mov byte [dropped_opts], 0
        mov word [w_ticks], 0
        xor bx, bx
        xor cx, cx
        call send_event
        mov byte [delivered_down], 0
        mov word [event_proc], 0
        mov word [event_proc+2], 0
        mov byte [enabled], 0
.done:  pop di
        pop si
        pop ds
        popf_if
        retf

; int FAR PASCAL MouseGetIntVect(void)
global MouseGetIntVect
MouseGetIntVect:
        push ds
        mov ax, DGROUP
        mov ds, ax
        mov ax, -1
        cmp byte [ps2bios], 0
        je .x
        mov ax, 74h
.x:     pop ds
        retf

; void FAR PASCAL SetWheelWindow(HWND)
global SetWheelWindow
SetWheelWindow:
        push bp
        mov bp, sp
        push ds
        mov ax, DGROUP
        mov ds, ax
        push si
        push di
        call resolve_user
        mov ax, [bp+6]
        cli
        mov [hwnd_wheel], ax
        test ax, ax
        jnz .set
        ; the helper is gone: no autoscroll, the middle button goes to Windows again
        and byte [wopts], ~WO_MIDDLE
        mov byte [as_on], 0
.set:   sti
        mov byte [ack_n], 0
        mov word [dropped_hwnd], 0
        call wheel_sync
        pop di
        pop si
        pop ds
        pop bp
        retf 2

; Bit 0 of the DOS driver's wheel word (the block's MB_WHEELCTL), while this driver
; reads the mailbox, set while the helper's window is registered and cleared otherwise,
; so that a notch reaches a program once, as the helper's scroll, and not also as the
; cursor keys the DOS driver makes of it for programs that know no wheel (record 0006,
; section 3, change M5). Outside the mailbox's mode nothing is written: the DOS driver
; puts the word back as it was at the mode's end (change M6). DS = DGROUP.
wheel_sync:
        push es
        push bx
        pushf
        cli
        call reader_box
        jz .p
        mov bx, [mb_wheel]
        and word [es:bx], 0FFFEh
        cmp word [hwnd_wheel], 0
        je .p
        or word [es:bx], 1
.p:     popf_if
        pop bx
        pop es
        ret

; With IF clear, ZF means the reader is fenced. AL=03h fences at
; acquire. For later revocation the shell must clear CBF_WINMBOX before
; withdrawing publication. Keep the route word readable and the grant
; releasable until Disable (0049, sections 3 and 5.2).
reader_box:
        cmp byte [armed], 0
        je .x
        mov es, [cb_sel]
        call fence
.x:     ret

; ES the mailbox's segment: ZF set where the route word no longer names this driver's
; reader, BX the mouse block
fence:
        push ax
        mov bx, [mb_fence]
        mov ax, [mb_fence_bit]
        test [es:bx], ax
        mov bx, [cb_off]
        pop ax
        ret

; Each tick (Timer08): a post to the helper not answered for two seconds (36 ticks)
; drops its registration as RdcUsbSetWheelWindow with 0 drops it, and the DOS driver's
; cursor keys for a notch come back (record 0006, section 3, change M8). The window and
; its options are kept, so that an answer that comes later (a busy system, not a helper
; that died) registers it again. Only the driver's own state and the DOS driver's wheel
; word are written; nothing is called. DS = DGROUP.
ACK_TICKS       equ 36
wheel_watch:
        cmp byte [ack_n], 0
        je .x
        cmp word [hwnd_wheel], 0
        je .x
        mov ax, [w_ticks]
        sub ax, [ack_t0]
        cmp ax, ACK_TICKS
        jb .x
        pushf
        cli
        mov ax, [hwnd_wheel]
        mov [dropped_hwnd], ax
        mov al, [wopts]
        mov [dropped_opts], al
        mov word [hwnd_wheel], 0
        and byte [wopts], ~WO_MIDDLE
        mov byte [as_on], 0
        mov byte [mid_ww], 0
        mov byte [ack_n], 0
        popf_if
        call wheel_sync
.x:     ret

; void FAR PASCAL RdcUsbWheelAck(HWND): the helper has taken a message posted to it,
; called from its window procedure (rdcuwhl.c). From the window registered: the post
; answered. From the window dropped for its silence: registered again, its options as
; they were (record 0006, section 3, change M8).
global WheelAck
WheelAck:
        push bp
        mov bp, sp
        push ds
        mov ax, DGROUP
        mov ds, ax
        mov ax, [bp+6]
        pushf
        cli
        test ax, ax
        jz .p
        cmp ax, [hwnd_wheel]
        jne .d
        mov byte [ack_n], 0
        jmp .p
.d:     cmp word [hwnd_wheel], 0
        jne .p
        cmp ax, [dropped_hwnd]
        jne .p
        mov [hwnd_wheel], ax
        mov al, [dropped_opts]
        mov [wopts], al
        mov word [dropped_hwnd], 0
        mov byte [ack_n], 0
        popf_if
        call wheel_sync
        jmp .x
.p:     popf_if
.x:     pop ds
        pop bp
        retf 2

; USER.PostMessage and USER.keybd_event (DS = DGROUP)
resolve_user:
        push ax
        push bx
        push cx
        push dx
        push es
        cmp word [postmsg+2], 0
        jne .x
        push ds
        push word user_name
        call far GetModuleHandle
        test ax, ax
        jz .x
        push ax
        push ax
        push word 0
        push word 110                   ; PostMessage
        call far GetProcAddress
        mov [keybd_ev], ax              ; temporary
        mov [keybd_ev+2], dx
        pop ax
        push ax
        push word 0
        push word 289                   ; keybd_event
        call far GetProcAddress
        cli
        mov bx, [keybd_ev]
        mov cx, [keybd_ev+2]
        mov [keybd_ev], ax
        mov [keybd_ev+2], dx
        mov [postmsg], bx
        mov [postmsg+2], cx
        sti
.x:     pop es
        pop dx
        pop cx
        pop bx
        pop ax
        ret

; void FAR PASCAL SetWheelOptions(WORD): WO_XBUTTONS, WO_MIDDLE
global SetWheelOptions
SetWheelOptions:
        push bp
        mov bp, sp
        push ds
        mov ax, DGROUP
        mov ds, ax
        mov al, [bp+6]
        mov [wopts], al
        pop ds
        pop bp
        retf 2

; DWORD FAR PASCAL AutoScroll(WORD mode): 1 start (the motion is held back and added up),
; 0 stop, 2 query; returns the motion since the start: low word X, high word Y
global AutoScroll
AutoScroll:
        push bp
        mov bp, sp
        push ds
        mov ax, DGROUP
        mov ds, ax
        mov ax, [bp+6]
        cli
        cmp ax, 1
        jne .n1
        mov word [as_x], 0
        mov word [as_y], 0
        mov byte [as_on], 1
        jmp .q
.n1:    test ax, ax
        jnz .q
        mov byte [as_on], 0
.q:     mov ax, [as_x]
        mov dx, [as_y]
        sti
        pop ds
        pop bp
        retf 2

; void FAR PASCAL MiddleButton(WORD down): a middle button event the helper hands back to
; Windows (95/98/ME)
global MiddleButton
MiddleButton:
        push bp
        mov bp, sp
        push ds
        push si
        push di
        mov ax, DGROUP
        mov ds, ax
        cmp byte [win4], 1
        jne .x
        cmp word [event_proc+2], 0
        je .x
        mov ax, SF_B3_UP
        cmp word [bp+6], 0
        je .up
        mov ax, SF_B3_DOWN
.up:    xor bx, bx
        xor cx, cx
        mov dx, 3
        xor si, si
        xor di, di
        push ds
        call far [event_proc]
        pop ds
.x:     pop di
        pop si
        pop ds
        pop bp
        retf 2

; ---------------------------------------------------------------------------
; common event path. In: AX dx, BX dy, CL buttons (bit 0 left, 1 right, 2 middle, 3 back,
; 4 forward), DX wheel, SI tilt. DS = DGROUP. The decisions are taken with interrupts off
; (the IRQ 12 handler can enter here while the timer handler is inside), the calls into
; USER come afterwards.
deliver:
        push bp
        mov bp, sp
        push dx                         ; [bp-2] wheel
        push si                         ; [bp-4] tilt
        sub sp, 10                      ; [bp-6] status, [bp-8] dX, [bp-10] dY, [bp-11] keys,
                                        ; [bp-12] middle button message, [bp-13] autoscroll end
        pushf
        cli
        mov word [bp-6], 0
        mov word [bp-12], 0
        mov byte [bp-13], 0
        ; autoscroll: the motion goes to the offset the helper reads, not to the cursor
        cmp byte [as_on], 0
        je .mv
        cmp byte [absmode], 0
        jne .asabs
        push cx
        mov cx, [as_x]
        call add_clamp
        mov [as_x], cx
        mov ax, bx
        mov cx, [as_y]
        call add_clamp
        mov [as_y], cx
        pop cx
.asabs: mov byte [absmode], 0
        xor ax, ax
        xor bx, bx
.mv:    mov [bp-8], ax
        mov [bp-10], bx
        cmp byte [absmode], 0
        je .rel
        mov word [bp-6], SF_MOVEMENT | SF_ABSOLUTE
        mov byte [absmode], 0
        jmp .btn
.rel:   or ax, bx
        jz .btn
        mov word [bp-6], SF_MOVEMENT
.btn:   and cl, 1Fh
        mov ch, [last_buttons]
        mov [last_buttons], cl
        xor ch, cl                      ; CH = changed buttons
        ; a press during autoscroll ends it; neither the press nor its release is delivered
        cmp byte [as_on], 0
        je .sw
        mov al, ch
        and al, cl
        jz .sw
        mov byte [as_on], 0
        mov byte [bp-13], 1
        or [swallow], al
        not al
        and ch, al
.sw:    mov al, cl
        not al
        and al, ch
        and al, [swallow]               ; releases of swallowed presses
        jz .b1
        not al
        and ch, al
        and [swallow], al
.b1:    test ch, 1
        jz .b2
        test cl, 1
        jz .b1up
        or word [bp-6], SF_B1_DOWN
        jmp .b2
.b1up:  or word [bp-6], SF_B1_UP
.b2:    test ch, 2
        jz .b3
        test cl, 2
        jz .b2up
        or word [bp-6], SF_B2_DOWN
        jmp .b3
.b2up:  or word [bp-6], SF_B2_UP
.b3:    test ch, 4
        jz .b45
        test cl, 4
        jz .b3up
        ; middle pressed: to the helper when it asked for it (autoscroll), else to Windows 95/98/ME
        test byte [wopts], WO_MIDDLE
        jz .b3win
        cmp word [hwnd_wheel], 0
        je .b3win
        cmp word [postmsg+2], 0
        je .b3win
        mov byte [mid_ww], 1
        mov byte [bp-12], 2
        jmp .b45
.b3win: mov byte [mid_ww], 0
        cmp byte [win4], 1
        jne .b45
        or word [bp-6], SF_B3_DOWN
        jmp .b45
.b3up:  cmp byte [mid_ww], 0            ; the release goes where the press went
        je .b3upw
        mov byte [mid_ww], 0
        mov byte [bp-12], 1
        jmp .b45
.b3upw: cmp byte [win4], 1
        jne .b45
        or word [bp-6], SF_B3_UP
.b45:   and ch, cl                      ; back / forward act on the press
        and ch, 18h
        test byte [wopts], WO_XBUTTONS
        jnz .k
        xor ch, ch
.k:     mov [bp-11], ch
        popf_if
        cmp byte [busy], 0              ; through post: entered with IF clear, the calls
        je .if                          ; out are made with it set
        sti
.if:    mov ax, [bp-6]
        mov bx, [bp-8]
        mov cx, [bp-10]
        call send_event
        cmp byte [enabled], 0           ; Disable ran inside that call
        je .x
        ; middle button and end of autoscroll for the helper
        cmp byte [bp-13], 0
        je .mid
        mov bx, WM_WINASEND
        xor dx, dx
        call post_wheel
.mid:   mov al, [bp-12]
        test al, al
        jz .keys
        dec al
        mov dl, al
        xor dh, dh
        mov bx, WM_WINMBUTTON
        call post_wheel
.keys:  test byte [bp-11], 08h          ; back: Alt+Left
        jz .fwd
        mov ax, VK_LEFT
        mov bx, 14Bh
        call alt_key
.fwd:   test byte [bp-11], 10h          ; forward: Alt+Right
        jz .wheel
        mov ax, VK_RIGHT
        mov bx, 14Dh
        call alt_key
.wheel: ; wheel and tilt go to the helper window
        mov dx, [bp-2]
        test dx, dx
        jz .tilt
        mov bx, WM_WINWHEEL
        call post_wheel
.tilt:  mov dx, [bp-4]
        test dx, dx
        jz .x
        mov bx, WM_WINTILT
        call post_wheel
.x:     mov sp, bp
        pop bp
        ret

; AX status, BX/CX movement. Track only downs sent to the live consumer
; so Disable can balance them (0049, section 3).
send_event:
        test ax, ax
        jz .x
        cmp word [event_proc+2], 0
        je .x
        mov dl, al
        shr dl, 1
        and dl, SF_B1_DOWN | SF_B2_DOWN | SF_B3_DOWN
        not dl
        and [delivered_down], dl
        mov dl, al
        and dl, SF_B1_DOWN | SF_B2_DOWN | SF_B3_DOWN
        or [delivered_down], dl
        mov dx, 2
        cmp byte [win4], 1
        jne .nb
        inc dx
.nb:    xor si, si
        xor di, di
        push ds
        sti
        call far [event_proc]
        pop ds
.x:     ret

; AX += CX into CX, limited to +-4000 (autoscroll offset)
add_clamp:
        push eax
        push edx
        movsx eax, ax
        movsx edx, cx
        add eax, edx
        cmp eax, 4000
        jle .lo
        mov eax, 4000
.lo:    cmp eax, -4000
        jge .ok
        mov eax, -4000
.ok:    mov cx, ax
        pop edx
        pop eax
        ret

; PostMessage(hwnd_wheel, BX, DX, 0)
post_wheel:
        cmp word [hwnd_wheel], 0
        je .x
        cmp word [postmsg+2], 0
        je .x
        push word [hwnd_wheel]
        push bx
        push dx
        push word 0
        push word 0
        call far [postmsg]
        cmp byte [ack_n], 0             ; record 0006, M8: the first post the helper has not
        jne .x                          ; answered yet, and its tick, kept
        mov ax, [w_ticks]
        mov [ack_t0], ax
        mov byte [ack_n], 1
.x:     ret

; Alt + the key AX (virtual key) / BX (scan code, BH = 1 extended) through USER.keybd_event
alt_key:
        cmp word [keybd_ev+2], 0
        je .x
        push bx
        push ax
        mov ax, VK_MENU
        mov bx, 38h
        call key_ev
        pop ax
        pop bx
        call key_ev
        or ax, 8000h
        call key_ev
        mov ax, VK_MENU | 8000h
        mov bx, 38h
        call key_ev
.x:     ret

; AX = virtual key (AH bit 7: released), BX = scan code
key_ev:
        pusha
        push ds
        push es
        xor si, si
        xor di, di
        call far [keybd_ev]
        pop es
        pop ds
        popa
        ret

; Called by RDCUENH.386 by nested execution in the System VM, in protected mode: AX, BX
; the motion or, with DI 1, the absolute position; CL the buttons, CH those delivered
; before; DX the wheel, SI the tilt (record 0010, sections 8.2 and 20.8). From WINUSB's
; MouseCallback for WINUSB.386.
global MouseCallback
MouseCallback:
        push ds
        push es
        push bp
        push di
        push si
        push dx
        push cx
        push bx
        push ax
        push ax
        mov ax, DGROUP
        mov ds, ax
        pop ax
        pushf
        cli                             ; a PS/2 report between would read absmode
        mov [usb_btn], cl
        or cl, [ps2_btn]
        or cl, [lap_btn]
        test di, 1                      ; RDCUENH.386: tablet position
        jz .rel
        mov byte [absmode], 1
.rel:   call post
        popf_if
        pop ax
        pop bx
        pop cx
        pop dx
        pop si
        pop di
        pop bp
        pop es
        pop ds
%ifdef RDCU_TEST_TRANSFER
        mov ax, 5244h                   ; the probe's sign that this ran (rdcuvinb.c), which puts AX back
%endif
        retf

; Called by RDCULAP.386 in the same way. CL every button of its sources, CH those of them
; that are the PS/2 pad's; DI bit 0 a position, bit 3 the pad's port is that VxD's; or 2, the
; pad was taken, and 4, given back. Of the pad's two routes one alone is believed: a report
; with bit 3 lets go what the BIOS's route holds, as a packet of the BIOS's (Irq12) lets go
; what CH named last, so that a packet Windows still had in hand holds no button.
global LapCallback
LapCallback:
        push ds
        push es
        push bp
        push di
        push si
        push dx
        push cx
        push bx
        push ax
        push ax
        mov ax, DGROUP
        mov ds, ax
        pop ax
        pushf
        cli
        test di, LAP_MESSAGE
        jz .report
        mov al, bl                      ; bit 0: the pad's port is the VxD's now
        xor bx, bx
        xor cx, cx
        xor dx, dx
        xor si, si
        ; Windows' keyboard driver may still have packets in hand from before, up to 32
        ; bytes of them: a button in one of those is an old one.
        mov byte [lap_stale], 0
        test di, 4                      ; what the BIOS's route holds, if any, is new too
        jnz .told
        test al, 1                      ; READY, but given back since: what comes is new,
        jz .told                        ; and what has come holds
        mov byte [lap_stale], 11
        mov byte [ps2_btn], 0
.told:  xor ax, ax
        xor di, di
.report:
        mov [lap_btn], cl
        mov [lap_pad], ch
        test di, LAP_FROM_PAD
        jz .both
        mov byte [ps2_btn], 0
.both:  or cl, [ps2_btn]
        or cl, [usb_btn]
        test di, 1
        jz .send
        mov byte [absmode], 1
.send:  call post
        popf_if
        pop ax
        pop bx
        pop cx
        pop dx
        pop si
        pop di
        pop bp
        pop es
        pop ds
        retf

; enhanced mode, IRQ 12: the BIOS reads the packet and calls BiosCallback, then delivered
Irq12:
        pushf                           ; the predecessor's frame: flags, CS, .back
        push cs
        push word .back
        push ax                         ; room for its address, entered by RETF with every
        push ax                         ; register and flag as the interrupt found them
        push bp
        mov bp, sp
        push ds
        push ax
        mov ax, DGROUP
        mov ds, ax
        mov ax, [old74]
        mov [bp+2], ax
        mov ax, [old74+2]
        mov [bp+4], ax
        pop ax
        pop ds
        pop bp
        retf
.back:  push ax
        push bx
        push cx
        push dx
        push si
        push di
        push bp
        push ds
        push es
        mov ax, DGROUP
        mov ds, ax
        cli
        cmp byte [bios_flag], 0
        je .x
        mov byte [bios_flag], 0
        cmp byte [lap_stale], 0
        je .fresh
        dec byte [lap_stale]
        jmp .x
.fresh: mov cl, [bios_stat]
        movzx ax, byte [bios_x]
        test cl, 10h
        jz .xp
        or ah, 0FFh
.xp:    movzx bx, byte [bios_y]
        test cl, 20h
        jz .yp
        or bh, 0FFh
.yp:    neg bx
        and cl, 07h
        mov [ps2_btn], cl
        mov ch, [lap_pad]               ; the pad is Windows' again: see LapCallback
        not ch
        and [lap_btn], ch
        mov byte [lap_pad], 0
        or cl, [usb_btn]
        or cl, [lap_btn]
        xor dx, dx
        xor si, si
        call post
.x:     pop es
        pop ds
        pop bp
        pop di
        pop si
        pop dx
        pop cx
        pop bx
        pop ax
        iret

; One event at a time: deliver calls Windows with interrupts enabled, and a report of
; either source that comes meanwhile is added up and delivered after it, so that
; Windows never takes a button's release before its press. IF clear on entry and exit.
; AX, BX movement or (absmode) position, CL every held button, DX wheel, SI tilt.
post:
        cmp byte [enabled], 0           ; Disable, or not yet enabled: nothing delivered
        jne .on
        mov byte [absmode], 0           ; and no position left for a later report
        ret
.on:    cmp byte [busy], 0
        je .now
        add [pend_wheel], dx
        add [pend_tilt], si
        push si
        push dx
                                        ; SI: the last entry
        mov dl, [q_len]
        xor dh, dh
        mov si, dx
        mov dl, [last_buttons]          ; DL: the buttons as last queued or delivered
        test si, si
        jz .cmp
        dec si
        mov dl, [q_btn+si]
.cmp:   mov dh, dl                      ; DH: what this report's buttons follow
        cmp byte [q_len], 0
        je .new
        cmp dl, cl
        jne .room
        push ax                         ; a position and a movement keep their order: each
        mov al, [absmode]               ; its own entry
        cmp al, [q_abs+si]
        pop ax
        jne .room
        cmp byte [q_chg+si], 0          ; movement after a change is not moved before it
        je .add
        mov di, ax
        or di, bx
        jnz .room
        cmp byte [absmode], 0
        je .add
.room:  cmp byte [q_len], QMAX          ; full: the newest state kept in the last place
        je .state
.new:   mov dl, [q_len]
        push dx
        xor dh, dh
        mov si, dx
        pop dx
        inc byte [q_len]
        mov byte [q_abs+si], 0
        mov byte [q_chg+si], 0
        mov di, si
        add di, di
        mov word [q_x+di], 0
        mov word [q_y+di], 0
.state: cmp dh, cl
        je .set
        mov byte [q_chg+si], 1
.set:   mov [q_btn+si], cl
.add:   mov di, si
        add di, di
        cmp byte [absmode], 0
        jne .abs
        cmp byte [q_abs+si], 0          ; full, the last a position: it stands
        jne .kept
        add [q_x+di], ax
        add [q_y+di], bx
        jmp .kept
.abs:   mov byte [absmode], 0
        mov byte [q_abs+si], 1
        mov [q_x+di], ax
        mov [q_y+di], bx
.kept:  pop dx
        pop si
        ret
.now:   mov byte [busy], 1
.one:   call deliver
        cli
        cmp byte [enabled], 0
        je .done
        cmp byte [q_len], 0             ; the oldest entry first, each in turn
        je .done
        mov cl, [q_btn]
        mov al, [q_abs]
        mov [absmode], al
        mov ax, [q_x]
        mov bx, [q_y]
        dec byte [q_len]
        xor si, si
.shift: mov dl, [q_btn+si+1]
        mov [q_btn+si], dl
        mov dl, [q_abs+si+1]
        mov [q_abs+si], dl
        mov dl, [q_chg+si+1]
        mov [q_chg+si], dl
        mov di, si
        add di, di
        mov dx, [q_x+di+2]
        mov [q_x+di], dx
        mov dx, [q_y+di+2]
        mov [q_y+di], dx
        inc si
        cmp si, QMAX-1
        jb .shift
        xor dx, dx
        xchg dx, [pend_wheel]
        xor si, si
        xchg si, [pend_tilt]
        jmp .one
.done:  mov byte [busy], 0
        ret

; every report that waited is dropped
pend_clear:
        xor ax, ax
        mov [q_len], al
        mov [pend_wheel], ax
        mov [pend_tilt], ax
        ret

; timer (standard and real mode): after RDCUDOS.SYS polled the USB stack, deliver the mailbox
Timer08:
        push ds
        push ax
        mov ax, DGROUP
        mov ds, ax
        pushf
        call far [old08]
        cmp byte [armed], 0
        je .x
        cmp byte [in_timer], 0
        jne .x
        mov byte [in_timer], 1
        push bx
        push cx
        push dx
        push si
        push di
        push bp
        push es
        inc word [w_ticks]              ; record 0006, M8
        call wheel_watch
        pushf
        cli
        call reader_box
        jz .empty
        mov ax, [es:bx+MB_DX]
        mov si, [es:bx+MB_DY]
        movsx dx, byte [es:bx+MB_DZ]
        mov cl, [es:bx+MB_BTN]
        and cl, 1Fh
        mov ch, [es:bx+MB_FLAGS]
        ; Pending fields and held changes are authoritative: mb_seq can wrap
        ; all the way back to the last value (0049, sections 3 and 7.1).
        ; RDCULAP.SYS makes no new publication while its unread bit is set.
        mov di, ax
        or di, si
        or di, dx
        jnz .pending
        test ch, 0F7h                   ; unread, absolute-valid and the five press bits
        jnz .pending
        cmp cl, [last_buttons]
        je .empty
.pending:
        test ch, 1
        jz .consume
        mov di, [mb_abs]
        mov ax, [es:di]
        mov si, [es:di+2]
        mov byte [absmode], 1
.consume:
        mov word [es:bx+MB_DX], 0
        mov word [es:bx+MB_DY], 0
        mov byte [es:bx+MB_DZ], 0
        mov byte [es:bx+MB_FLAGS], 0
        popf_if
        mov bx, si
        mov si, cx
        shr ch, 4
        and ch, 7
        shr si, 6
        and si, 18h                    ; MB_FLAGS bits 1-2 -> buttons 4-5
        mov di, cx                     ; low byte is the held sample
        mov [latch], ch
        mov cx, si
        or [latch], cl
        ; An up sample or a fresh press ends initial suppression. A press
        ; latch proves an intervening up even if the button is held again
        ; at the snapshot (0049, section 3). Unseed only those buttons.
        mov cx, di
        not cl
        or cl, [latch]
        and cl, [initial_held]
        not cl
        and [initial_held], cl
        and [last_buttons], cl
        mov cx, di
        xor si, si
        ; a button pressed and released between two ticks: deliver the press first
        mov ch, cl
        or ch, [last_buttons]
        not ch
        and ch, [latch]                 ; pressed, but neither down now nor before
        jz .one
        push cx
        or cl, ch
        call .send                      ; movement and the press
        pop cx
        xor ax, ax
        xor bx, bx
        xor dx, dx
        xor si, si
.one:   call .send
        jmp .done
        ; with a PS/2 mouse beside the mailbox: Irq12 may come in between (post)
.send:  cmp byte [ps2bios], 0
        je deliver
        cli
        mov [usb_btn], cl
        or cl, [ps2_btn]
        jmp post
.empty: popf_if
.done:  pop es
        pop bp
        pop di
        pop si
        pop dx
        pop cx
        pop bx
        mov byte [in_timer], 0
.x:     pop ax
        pop ds
        iret

