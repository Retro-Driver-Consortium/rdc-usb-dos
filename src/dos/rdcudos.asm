; rdcudos.asm - RDCUDOS.SYS, the DOS driver's 16-bit shell: the first to fourth milestones
;
; Adapted from WINUSB 1.2's src/dos/winstor.asm (https://github.com/ages2001/WINUSB,
; commit 931b07fed072d1234be0c9c70c0760d43a746722), which carries no notice of its own;
; arrived on the author's grant as docs/legal-provenance.md records it (D3, D23).
; Kept from it: the device header and the request entry, callcore with the raw switch
; and the VCPI switch, the return to real mode, A20, pm32 and the exception report, the
; XMS allocation above 16 MB, load_core, psp_path and setup_pm. Left out: everything
; else, each line with its class and place in scripts/arrival/dos-ranges.json, which
; holds every line kept here to WINUSB's (scripts/arrival/dosranges.py checks it, line
; by line). WINUSB's dispatch, control block and switches are not carried; this
; repository's own lines are in rdcures.inc and rdcuinit.inc and in the insertions the
; map lists, each with its reason. Design record 0002, section 4.1, says what this is,
; section 4.3 what the second milestone adds (the boot loop in rdcuinit.inc, the parameters),
; section 4.4 what the third adds (the count of IRQ0s in int08, the gate of its polls), and
; section 4.5 what the fourth adds: the block device's header, its requests run to their end
; by rdcures.inc's rdcu_req_run, the control block's fields at INIT, the INT 13h service
; (rdcui13.inc) hooked where a BIOS disk is served, the units and their BPB pointers
; answered at INIT's end, and the BIOS disks' geometry and drives (rdcublki.inc), all from
; WINUSB's lines with the edits the map lists. Design record 0003 adds the USB keyboard's
; way to DOS, WINUSB's lines: kq_drain, the INT 09h and INT 16h hooks (int09, int16, poll16),
; the queue drained after each poll and each device request.
; Its section 6 adds the USB mouse's, WINUSB's lines: the INT 15h hook (int15), the INT 33h
; provider (int33, m33_pull) and its state, the INT 74h hook (int74).
;
; Build: nasm -f bin -I src\dos\ -o RDCUDOS.SYS rdcudos.asm (scripts\build.ps1 -Target src)

        bits 16
        org 0

%include "rdcuho.inc"
%include "rdcubhl.inc"
; Record 0051, section 6: the link to the Windows 9x boot VxD, resident (rdcuwbsh.inc).
; Interface 0.13's settings workspace has no room for the settings file key and the
; switch WINBOOT (record 0050's table; the check at mbrbuf below), without which the link
; could not be switched on: until room is made there it is assembled into the 0.8 shell
; alone, and into any shell given -DRDCU_WINBOOT=1; WINBOOT itself is the build's,
; -DRDCU_WINBOOT_ON=1, off by default.
%ifndef RDCU_WINBOOT
%ifdef RDCU_API_V09
%if RDCU_API_V09
%define RDCU_WINBOOT 0
%endif
%endif
%endif
%ifndef RDCU_WINBOOT
%define RDCU_WINBOOT 1
%endif
%ifndef RDCU_WINBOOT_ON
%define RDCU_WINBOOT_ON 0
%endif
%if RDCU_WINBOOT
%define RDCU_WB_LINK                    ; tested by %ifdef, so that a file assembled alone needs no define
%endif
%include "rdcuikey.inc"
%include "rdcuini2.inc"

; ini_mark row[, eax]: a switch's value, 1 or eax, marked in its settings row.
; A call and the row's offset, so that each use costs five bytes of the INI
; workspace; ini_mark_routines holds the code, once. Every register is kept,
; the flags are not.
%macro ini_mark 1-2 1
%ifidni %2, eax
        call ini_mark_eax
%else
%if %2 != 1
%error ini_mark takes the value 1 or eax
%endif
        call ini_mark_one
%endif
        dw %1 * INI_ROW_SIZE
%endmacro
%macro ini_mark_routines 0
ini_mark_one:
        push edx
        mov edx, 1
        jmp short ini_mark_row
ini_mark_eax:
        push edx
        mov edx, eax
ini_mark_row:
        push bp
        mov bp, sp
        push bx
        mov bx, [bp+6]                  ; the return address: the row's offset
        add word [bp+6], 2
        mov bx, [cs:bx]
        cmp byte [ini_phase], INI_REAL
        jne .quiet
        mov byte [ini_rows + bx + INI_SOURCE], RDCU_INI_SWITCH
        jmp short .value
.quiet: cmp byte [ini_phase], 0
        jne .done
        cmp byte [ini_rows + bx + INI_SOURCE], RDCU_INI_FILE
        jne .done
.value: mov [ini_rows + bx + rdcu_ini_row.value], edx
.done:  pop bx
        pop bp
        pop edx
        ret
%endmacro
%include "rdcupin.inc"
%include "rdcupkg.inc"
%ifdef RDCU_TEST_INITFAIL
%include "rdcupktf.inc"
%endif

%define DRVNAME         'RDCUDOS'
%define BANNER          'RDC USB Driver for DOS 0.1.2.0'
%define COREFILE        'RDCUCORE.BIN'
RDCU_E_INIT     equ 0                   ; the image's entries (rdcuent.asm)
RDCU_E_TEST     equ 1
RDCU_E_TIMER    equ 2
RDCU_E_SHUT     equ 3
RDCU_NENT       equ 4
; the options a switch sets (p_opts), WINUSB's bits
OPT_VERBOSE     equ 0010h
OPT_DEBUG       equ 0020h
OPT_NOHID       equ 0080h
OPT_NOMSC       equ 0100h
OPT_COM1        equ 0200h
OPT_NOKBC       equ 0400h
OPT_SCREEN      equ 00010000h
; this repository's own switches, which WINUSB has no bit for (p_own; record 0002, section 4.22)
SW_NORTCCHK     equ 1
SW_MULTITT      equ 2               ; /MULTITT: a hub's multiple-TT setting (record 0002, section 4.33)
SW_WIN          equ 8               ; /WIN: DOS discovers and reserves slots (record 0010, section 19.8)
SW_IRQ          equ 4               ; a controller's interrupt is wanted: set unless /POLL or the file says 0 (record 0004, section 14.9)
SW_POLL         equ 4000h           ; /POLL: controllers are polled; wins over /IRQ and the file
SW_NORTC        equ 8000h           ; /NORTC, or RdcUsbDosRtc=0 written in the file: no extra polls of its own accord
SW_NOSER        equ 20h             ; /NOSER: leave USB serial functions alone (record 0016, section 13.7)
; the parts the user can leave out (record 0055)
SW_NOSND        equ 40h             ; /NOSND: USB sound and MIDI
SW_NOCAM        equ 80h             ; /NOCAM: USB cameras
SW_NOXFER       equ 100h            ; /NOXFER: programs' own transfers, and their buffers
SW_NOBT         equ 200h            ; /NOBT: the Bluetooth bridge for Windows
OPT_NOXHCI      equ 00040000h         ; WINUSB's bits: the controller types left to the BIOS (record 0002, section 4.27)
OPT_NOEHCI      equ 00080000h
OPT_NOOHCI      equ 00100000h
OPT_NOUHCI      equ 00200000h
OPT_NOROUTE     equ 00400000h         ; Intel xHCI port routing (record 0002, section 4.47.6)
; the second options word's switches (p_opts2), WINUSB's bits (record 0034, section 6)
OPT2_NOTB       equ 0001h
OPT2_NOTBPCIE   equ 0002h
OPT2_NOTBUSB    equ 0004h
OPT2_PCIHP      equ 0008h
OPT2_NVME       equ 0010h       ; /NVME: NVMe drives behind a tunnel served (design record 0052, section 11)
OPT2_NOUAS      equ 0100h
OPT2_UASBIOS    equ 0200h

SEL_CODE32      equ 08h
SEL_DATA32      equ 10h
SEL_CODE16      equ 18h
SEL_DATA16      equ 20h
SEL_TSS         equ 28h
SEL_VCPI        equ 30h

; ---------------------------------------------------------------------------
; device header
hdr:    dd -1
        dw 08C2h                ; block, 32-bit sectors, generic IOCTL, IOCTL query, removable
        dw strategy
        dw interrupt
hdr_units:
        db 1
        db 'RDCUSB '            ; by this name PLATDRV.SYS and PLAT.386 know the driver (record 0035, 14.7)

; ---------------------------------------------------------------------------
; resident data
reqptr          dd 0                    ; the request of the pair under way
                times 3 dd 0            ; those of the pairs it broke into (req_keep)
old08           dd 0
old09           dd 0
old74           dd 0
old15           dd 0
old13           dd 0
old14           dd 0                   ; the restart list reads it even without the serial part
old28           dd 0
old16           dd 0
tick16          dw 0FFFFh
irq_pend        db 0                    ; a controller's interrupt was held and no INT 16h has polled since
xmsentry        dd 0
emb_handle      dw 0
emb_phys        dd 0
pd_phys         dd 0
drv_lin         dd 0
img_entry       times RDCU_NENT dd 0
img_stack       dd 0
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
core_ok         db 0
dos_usb         db 0
a20_local       db 0            ; 1: XMS local enable, 2: port 92h, to be undone
a20_p92         db 0

; INT 33h mouse driver state (the standard DOS mouse API, used by DOS programs and by the
; "Microsoft Mouse" driver of Windows 1.0x / 2.x). Position is tracked from the USB mouse
; mailbox the core fills; the resident provider needs no hook inside Windows.
m33_on          db 0            ; INT 33h provider installed
old33           dd 0
m33_x           dw 320
m33_y           dw 100
m33_btn         db 0
m33_lastbtn     db 0
m33_show        dw 0FFFFh       ; cursor visibility count, < 0 = hidden
m33_xmin        dw 0
m33_xmax        dw 639
m33_ymin        dw 0
m33_ymax        dw 199
m33_mickx       dw 0            ; motion counters for function 0Bh
m33_micky       dw 0
m33_pcnt        dw 0, 0, 0      ; button press counts
m33_rcnt        dw 0, 0, 0      ; button release counts
m33_px          dw 0, 0, 0      ; cursor x/y at the last press / release of each button
m33_py          dw 0, 0, 0
m33_rx          dw 0, 0, 0
m33_ry          dw 0, 0, 0
m33_hand        dd 0            ; function 0Ch event handler
m33_mask        dw 0
m33_wheel       db 0            ; accumulated wheel counter (CuteMouse API)
m33_wmode       db 0            ; a client enabled the wheel API (function 11h)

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

; ---------------------------------------------------------------------------
; While Windows runs in 386 enhanced mode (record 0010, section 21), Strategy
; completes its own packet: the VxD does through its V86 entry, with ES:BX as
; DOS gave it, and without one the packet is answered "error, done, drive not
; ready", nothing moved. Interrupt does nothing, neither touching reqptr or the
; request stack, so that two VMs' pairs cannot meet in shared storage.
strategy:
        pushf                           ; DOS's flags kept on both routes
        cmp word [cs:old08], RDCU_ROUTE_DOS     ; ho_route once INIT has asked (init_fits); until
strategy_route  equ $ - 3               ; then a word that is 0 and low enough to be in memory
        jne .closed
        cli                             ; an interrupt's own pair moves the same words
        call req_keep
        mov [cs:reqptr], bx
        mov [cs:reqptr+2], es
        popf
        retf
.closed:
        call rdcu_vxd_here
        je .nready
        push byte RDCU_VDISK_DOS
        call far [cs:ho_result + RDHO_RESULT.v86_entry]
        add sp, 2
        popf
        retf
.nready:
%ifdef RDCU_TEST_TRANSFER
        push si
        mov si, win_refused_log
        call e9_str
        pop si
%endif
        call rdcu_req_nready
        popf
        retf
; What the V86 entry serves, pushed before the call (src/vxd/rdcuvdsk.h).
RDCU_VDISK_DOS  equ 0
RDCU_VDISK_BIOS equ 1
RDCU_VDISK_CD   equ 2
RDCU_VSEL_API   equ 3                   ; rdcuvpart.h

interrupt:
        pushf
        cmp word [cs:old08], RDCU_ROUTE_DOS     ; as in strategy
interrupt_route equ $ - 3
        jne .closed                     ; its Strategy answered the packet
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
        call req_back
        mov ss, [cs:rq_ss]
        mov sp, [cs:rq_sp]
        mov byte [cs:rq_onstk], 0
        popf
        retf
.ownstk:
        call .body
        cli
        call req_back   ; nested
.closed:
        popf
        retf
.body:
        sti
        push ds
        push es
        ; INIT: is the whole driver in memory (init_fits, below), then the processor, before
        ; the first instruction that needs a 386, in the part INIT discards (rdcu386.inc;
        ; record 0013, section 3.3). Up to init_fits the way uses nothing that lies higher.
        push bx
        les bx, [cs:reqptr]
        cmp byte [es:bx+2], 0
        pop bx
        jne .is386
        jmp init_fits
.is386:
        pushad
        les bx, [cs:reqptr]
        cmp byte [es:bx+2], 0
        jne .notinit
        jmp do_init
.notinit:
.blockreq:
        cmp byte [cs:core_ok], 1
        jne .fail
        test byte [cs:ho_switches], RDHO_SW_WIN
        jnz .nready                      ; the reserved unit has no medium
        cmp dword [cs:req_dos], 0       ; a request while one is served (from an interrupt): not ready
        jne .nready
        mov al, 1                       ; taken before the block's pointer is written: a pair
        xchg al, [cs:devbusy]           ; from an interrupt between the two would change it
        test al, al
        jnz .nready
        mov ax, es                      ; ES:BX is still reqptr
        movzx eax, ax
        shl eax, 4
        movzx ebx, bx
        add ebx, eax
        mov [cs:req_dos+4], ebx         ; the packet's linear address
        mov si, req_dos
        mov ecx, RDCU_TA_DOS
        call rdcu_req_run               ; the worker serves it; timer calls until it is done
        mov byte [cs:devbusy], 0
        jmp .done
.fail:                                  ; ES:BX is still reqptr on both refusals
        mov word [es:bx+3], 810Ch       ; error, done, general failure
        jmp .done
.nready:
        call rdcu_req_nready
.done:
        test byte [cs:ho_switches], RDHO_SW_WIN
        jnz .return
        call kq_drain
.return:
        popad
        pop es
        pop ds
        ret

; A program's interrupt may call the driver between DOS's Strategy and Interrupt, or
; inside Interrupt, with a whole pair of its own. Strategy puts the pointer it finds aside
; and Interrupt brings it back, three deep, so that the pair broken into still serves its
; own request. A Strategy that no Interrupt follows leaves an entry that the next ones push
; out. Interrupts off; the processor may be an 8086 (INIT's refusal). AX and SI kept.
req_keep:
        push ax
        push si
        mov si, 10
.one:   mov ax, [cs:reqptr+si]
        mov [cs:reqptr+si+4], ax
        sub si, 2
        jns .one
        pop si
        pop ax
        ret
req_back:
        push ax
        push si
        xor si, si
.one:   mov ax, [cs:reqptr+si+4]
        mov [cs:reqptr+si], ax
        add si, 2
        cmp si, 12
        jb .one
        pop si
        pop ax
        ret

; ES:BX a request answered "error, done, drive not ready", nothing moved; by
; interrupt, by the closed Strategy and by the gate's refusal. AX kept.
rdcu_req_nready:
        push ax
        mov word [es:bx+3], 8102h       ; error, done, drive not ready
        ; Only the block transfers served by dos_rw have a count here.
        mov al, [es:bx+2]
        cmp al, 04h                    ; read
        je .clear_count
        cmp al, 08h                    ; write
        je .clear_count
        cmp al, 09h                    ; write with verify
        jne .x
.clear_count:
        mov word [es:bx+12h], 0         ; nothing moved
.x:     pop ax
        ret

; ---------------------------------------------------------------------------
; callcore: EAX = function index, EBX = argument. Returns EAX (-1 if busy/unavailable).
callcore:
        pushf
        cli
        cmp byte [cs:busy], 0
        jne .busy
        cmp byte [cs:core_ok], 1
        jne .busy
        mov byte [cs:busy], 1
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
        smsw ax
        test al, 1
        jnz .vcpi
        ; ---- real mode: raw switch with paging ----
        call a20_enable
        jnc .a20ok
        mov dword [cs:call_ret], -1
        jmp common_ret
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
        mov byte [cs:mode_vcpi], 1
        and byte [cs:gdt+SEL_TSS+5], 0FDh       ; TSS not busy
        mov esi, [cs:vcpi_sw_lin]
        mov ax, 0DE0Ch
        int 67h
        ; only reached if the switch failed
        mov byte [cs:mode_vcpi], 0
        mov dword [cs:call_ret], -1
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
        mov byte [cs:busy], 0
        popad
        pop gs
        pop fs
        pop es
        pop ds
        mov eax, [cs:call_ret]
        popf
        ret

; A20 must be on for the raw switch (paging maps physical addresses 1:1 for the core).
; This runs from interrupt handlers too, where HIMEM may be in the middle of its own
; A20 or block move code and must not be re-entered: the state is tested directly,
; the fast A20 gate (port 92h) is used and restored, and XMS is only a fallback
; outside of hardware interrupts. CF set: A20 could not be enabled.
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
        in al, 92h
        cmp al, 0FFh
        je .xms
        mov [cs:a20_p92], al
        or al, 02h
        and al, 0FEh                    ; never pulse the reset bit
        out 92h, al
        call a20_check
        jc .p92fail
        mov byte [cs:a20_local], 2
        jmp .ok
.p92fail:
        mov al, [cs:a20_p92]
        and al, 0FEh                    ; never pulse the reset bit (record 0013, section 3.1)
        out 92h, al
.xms:   cmp byte [cs:irq_onstk], 0
        jne .fail
        cmp byte [cs:apm_noxms], 0      ; an APM call's stop or start (rdcures.inc): not re-entered either
        jne .fail
        cmp dword [cs:xmsentry], 0
        je .fail
        mov ah, 05h
        call far [cs:xmsentry]
        cmp ax, 1
        jne .fail
        mov byte [cs:a20_local], 1
.ok:    clc
        ret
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
        test al, 02h                    ; set with A20 off: something else had closed it, and the
        jnz a20_shut                    ; byte written back would leave it on (record 0066)
        and al, 0FEh                    ; never pulse the reset bit (record 0013, section 3.1)
        out 92h, al
.x:     ret

; Record 0066: A20 off although port 92h says on, which is how HIMEM's keyboard controller
; handler leaves a PC whose two gates are not joined. A BIOS that asks port 92h alone would run
; its timer's 32-bit code so. CF set: the write was made, a20_shut owed. Interrupts are off.
; Nothing but the test in every other case, and not even that in V86 mode. Keeps every register.
a20_tick:
        push ax
        smsw ax
        test al, 1
        jnz .no
        call a20_check
        jnc .no
        in al, 92h
        cmp al, 0FFh
        je .no
        test al, 02h
        jz .no                          ; the BIOS sees it and opens A20 itself
        and al, 0FEh                    ; never pulse the reset bit
        out 92h, al                     ; the bit as it was: the write opens the gate, and
                                        ; where it does not, a20_shut finds A20 off
        pop ax
        stc
        ret
.no:    pop ax
        clc
        ret

; A20 off again by the keyboard controller, port 92h's bit left set: with the bit clear such a
; BIOS would shut A20 behind HIMEM's back at a later tick. The writes are HIMEM's own. Left on
; where it is off already or the controller does not take the command. Keeps every register.
a20_shut:
        pushf
        cli
        push ax
        push cx
        call a20_check
        jc .x
        mov cx, 4000
        call .ready
        jnz .x
        mov al, 0D1h                    ; write the output port
        out 64h, al
        call .taken
        jnz .x
        mov al, 0DDh                    ; A20 off, the reset line high
        out 60h, al
        call .taken
        jnz .x
        mov al, 0FFh                    ; no line pulsed: the end of the sequence for a USB
        out 64h, al                     ; controller's legacy support, as HIMEM ends it
.x:     pop cx
        pop ax
        popf
        ret
.taken: xor cx, cx                      ; under way: 65,536 reads, as its answer is due
.ready: in al, 64h                      ; ZF set: its input buffer is empty, within CX reads
        test al, 02h
        loopnz .ready
        ret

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
        mov esp, [ebp+img_stack]
        push ebp
        push dword [ebp+call_arg]
        mov eax, [ebp+call_fn]
        call [ebp+img_entry+eax*4]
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

; EAX = linear address of the driver (from the patched instruction at pm32_base)
pm_base:
        call .here
.here:  pop eax
        sub eax, .here - pm_base
        sub eax, pm_base
        ret

exc_text        db DRVNAME, ' CORE EXCEPTION (vector, error/EIP, ..., CR2): ', 0

        bits 16


; ---------------------------------------------------------------------------
; 8042 injection queue drain (USB keyboard/mouse in DOS and standard mode)
kq_drain:
        clc
.in:    pushf                           ; record 0003, section 6.7: one byte taken and its tail moved with
        cli                             ; no interrupt between, from the request path's enabled interrupts too
        push ax
        push bx
        push cx
        ; An E0h and the byte after it are one code, and the BIOS holds the E0h as a flag
        ; (40:96h bit 1). A byte of the PC's keyboard that came between them would take it,
        ; and a release read so leaves its key down: the flag is taken back and the E0h goes
        ; again after that byte. No byte of ours goes while an E0h of the PC's own is held. An
        ; E1h (the Pause key) holds nothing back: a USB Pause key's own bytes follow it.
        push ds
        push byte 40h
        pop ds
        jc .held                        ; int09, before the BIOS reads: only the take-back
        cmp byte [cs:kq_e0], 0E0h
        je .go                          ; the prefix held is ours
        test byte [96h], 02h
        jnz .x
.go:    mov bl, [cs:cb+CB_KQTAIL]
        cmp bl, [cs:cb+CB_KQHEAD]
        je .held                        ; the byte after an E0h can still be to come
        cmp byte [cs:kbc_hold], 0       ; record 0006, M9: the BIOS talks to the pointing device
        jne .held                       ; a byte of the PC's can still take the prefix
%if RDCU_API_V09
        xor bh, bh
        shl bx, 1
        cmp byte [cs:ptr_res+RDCU_PTR_RES_AUX_COMMITTED], 0
        je .port
        cmp byte [cs:cb+CB_KQ+bx+1], 0D3h
        je .drop                        ; a standalone AUX byte staged before hand-over
.port:
%endif
        in al, 64h
        test al, 03h
        jnz .busy
%if !RDCU_API_V09
        xor bh, bh
        shl bx, 1
%endif
        mov ax, [cs:cb+CB_KQ+bx]
        xchg al, ah
        out 64h, al
        mov cx, 4000
.w:     in al, 64h
        test al, 02h
        loopnz .w
        jnz .x                         ; record 0003, section 9: retry the entry on IBF timeout
        mov al, ah
        out 60h, al
        cmp byte [cs:cb+CB_KQ+bx+1], 0D2h
        jne .drop
        mov [cs:kq_e0], al
%if !RDCU_API_V09
.drop:
%endif
%if RDCU_API_V09
.drop:
%endif
        mov al, [cs:cb+CB_KQTAIL]
.wrap:  inc al
        cmp al, KQLEN
        jb .s
        sub al, KQLEN
.s:     mov [cs:cb+CB_KQTAIL], al
.x:     pop ds
        pop cx
        pop bx
        pop ax
        popf
        ret
.held:  in al, 64h
.busy:  and al, 21h                     ; a byte of the keyboard waits (not an auxiliary one):
        cmp al, 01h                     ; the PC's, where the BIOS holds our E0h
        jne .x
        cmp byte [cs:kq_e0], 0E0h
        jne .x
        btr word [96h], 1
        jnc .x                          ; not read yet: the byte waiting is that E0h
        mov al, [cs:cb+CB_KQTAIL]       ; the tail back by one: the E0h goes again
        mov [cs:kq_e0], al              ; (a tail is never E0h: the pair is closed)
        add al, KQLEN - 2
        jmp short .wrap

; INT 15h: track the BIOS pointing device state, so mouse packets are injected into
; the aux port only while a DOS mouse driver consumes them
int15:
        pushf
        cmp ah, 4Fh
        jne .other
        call rdcu_restart_watch
        jc .consume
        popf                            ; pass the keyboard intercept's original carry to the BIOS
        jmp far [cs:old15]
.consume:
        popf
        push bp
        mov bp, sp
        and word [bp+6], ~1             ; IBM PS/2 and PC BIOS Interface, INT 15h AH=4Fh
        pop bp
        iret
.other:
        popf
        cmp ah, 53h                     ; APM (rdcures.inc; record 0002, section 4.15)
        je rdcu_apm15
        cmp ah, 0C2h
        jne .chain
%if RDCU_API_V09
        cmp byte [cs:ptr_res+RDCU_PTR_RES_AUX_COMMITTED], 0
        jne .held
%endif
        cmp al, 00h
        je .enab
        cmp al, 01h                     ; reset and initialize leave the device disabled
        je .off
        cmp al, 05h
        jne .dev
.off:   and word [cs:cb+CB_FLAGS], ~CBF_AUXBIOS
        jmp .dev
.enab:  cmp bh, 1                       ; record 0003, section 6.8: enable takes BH 0 and 1 only;
        ja .dev                         ; another value is refused and changes nothing
        and word [cs:cb+CB_FLAGS], ~CBF_AUXBIOS
        test bh, bh
        jz .dev
        or word [cs:cb+CB_FLAGS], CBF_AUXBIOS
.dev:
        jmp c2_serve                    ; record 0003, section 6.6: answered here where the BIOS does not
%if RDCU_API_V09
        ; The pad's port is RDCULAP.SYS's (record 0058, section 6). The call goes down, and no
        ; key is given to the controller while the BIOS talks to the device.
.held:  inc byte [cs:kbc_hold]
        pushf
        call far [cs:old15]
        pushf
        dec byte [cs:kbc_hold]
        popf
        push ax                         ; the BIOS's result flags, the caller's interrupt flag
        push bp
        mov bp, sp
        lahf
        mov [bp+8], ah
        pop bp
        pop ax
        iret
%endif
.chain: jmp far [cs:old15]

; ---------------------------------------------------------------------------
; A controller polled (its IRQ is shared with other devices) would be served only on the
; 18.2 Hz timer tick: a USB mouse reports at most 127 counts per report, so it moves slowly
; and in steps, and the sound of a USB Audio device has gaps. In DOS and Windows standard
; mode the RTC periodic interrupt (1024 Hz, every fourth one used) polls the core too. The
; BIOS handler of INT 70h (called first) acknowledges the RTC and the PICs.
old70u          dd 0
usb_rtcon       db 0
usb_rtcwant     db 0
usb_rtcb        db 0
usb_rdiv        db 0
int70u:
        call rdcu_rtc_own               ; answered here, or the BIOS's handler chained (rdcures.inc; record 0004, section 5.2)
        jc .own
        pushf
        call far [cs:old70u]
.own:
        cmp byte [cs:usb_rtcon], 0
        je .x
        call rdcu_rtc_pie               ; the BIOS may turn the periodic interrupt off (rdcures.inc)
        inc byte [cs:usb_rdiv]
        test byte [cs:usb_rdiv], 3
        jnz .x
        call dos_safe
        jc .x
        call rdcu_fp_poll               ; within the tick's allowance (rdcures.inc; design record 0004, stage 2)
.x:     call rdcu_rtc_leave             ; the CMOS index left where the BIOS leaves it
        iret

usb_rtc_on:
        cmp byte [cs:usb_rtcwant], 0
        je .x
        cmp byte [cs:usb_rtcon], 0
        jne .x
        push ax
        pushf
        cli
        mov al, 0Ah                     ; rate: the standard 1024 Hz if none is set
        out 70h, al
        in al, 71h
        test al, 0Fh
        jnz .rate
        or al, 06h
        mov ah, al
        mov al, 0Ah
        out 70h, al
        mov al, ah
        out 71h, al
.rate:  mov al, 0Bh
        out 70h, al
        in al, 71h
        mov [cs:usb_rtcb], al
        or al, 40h
        mov ah, al
        mov al, 0Bh
        out 70h, al
        mov al, ah
        out 71h, al
        mov al, 0Ch
        out 70h, al
        in al, 71h
        in al, 0A1h
        and al, 0FEh
        out 0A1h, al
        in al, 21h
        and al, 0FBh
        out 21h, al
        mov byte [cs:usb_rtcon], 1
        popf
        pop ax
.x:     ret

usb_rtc_off:
        cmp byte [cs:usb_rtcon], 0
        je .x
        push ax
        pushf
        cli
        mov byte [cs:usb_rtcon], 0
        mov al, 0Bh
        out 70h, al
        in al, 71h
        and al, 0BFh
        mov ah, [cs:usb_rtcb]
        and ah, 40h
        or ah, al
        mov al, 0Bh
        out 70h, al
        mov al, ah
        out 71h, al
        popf
        pop ax
.x:     ret

; ---------------------------------------------------------------------------
; INT 33h: the standard DOS mouse API, backed by the USB mouse. Position is kept up to date
; from the mouse mailbox the core fills (CBF_MBOX), so the same provider serves DOS programs
; and the Microsoft Mouse driver of Windows 1.0x / 2.x without any hook inside Windows.

; fold the accumulated mailbox motion into the absolute position and button state. CS = resident.
%if RDCU_API_V09
; Record 0049 sections 3 and 5.2. Top of chain is proof of eligibility,
; and CBF_MBOX records admission by reset. All callers already exclude IRQs.
ptr_check_reader:
        test word [cs:cb+CB_FLAGS], CBF_MBOX
        jz .done
        test word [cs:cb+CB_FLAGS], CBF_WINMBOX
        jnz .done
        call m33_top
        jne m33_fence
.done:  ret

m33_top:
        push ax
        push es
        xor ax, ax
        mov es, ax
        cmp word [es:33h*4], int33
        jne .done
        mov ax, cs
        cmp [es:33h*4+2], ax
.done:  pop es
        pop ax
        ret

m33_fence:
        push ax
        and word [cs:cb+CB_FLAGS], ~CBF_MBOX
        call ptr_reader_change
        mov byte [cs:m33_wheel], 0
        xor ax, ax
        mov [cs:m33_btn], ax
        call m33_clear_counts
        pop ax
        ret

m33_clear_counts:
        pushf
        push cx
        push di
        push es
        push cs
        pop es
        cld
        mov di, m33_mickx
        mov cx, (m33_hand - m33_mickx) / 2
        rep stosw
        pop es
        pop di
        pop cx
        popf
        ret

m33_eligible:
        call m33_top
        jne .no
        cmp byte [cs:ptr_res+RDCU_PTR_RES_ROUTE], RDCU_PTR_ROUTE_COMBINED_SOFTWARE
        ja .no
        cmp byte [cs:stop_run], 0
        jne .no
        cmp byte [cs:ho_on], 0
        je .open
        ; Windows has the controllers: while its driver runs it fills the mailbox for a DOS
        ; session that has the mouse (record 0010, section 8.3).
        cmp dword [cs:ho_active], 0     ; revoked: the result's phase is the last session's
        je .no
        cmp byte [cs:ho_result + RDHO_RESULT.phase], RDHO_RUNNING
        jne .no
.open:  cmp byte [cs:rst_on], 0
        jne .no
        clc
        ret
.no:    stc
        ret
%endif

m33_pull:
        push ax
        push bx
        push cx
        push dx
        push si
%if RDCU_API_V09
        push bp
        pushf
        cli
        call m33_eligible
        jc .skip
        ; Each word is taken and cleared by one instruction: in Windows the VxD writes the
        ; mailbox between any two of them, CLI or not, and nothing it adds may be lost.
        xor ax, ax
        xchg ax, [cs:mb_dx]
        xor bx, bx
        xchg bx, [cs:mb_dy]
        mov dl, 0
        xchg dl, [cs:mb_dz]
        pop si                          ; the flags pushed above
        ; The presses, the buttons and a tablet's place belong together: a report written
        ; meanwhile moves mb_seq, and they are read again, its presses added.
        xor cl, cl
        mov bp, 8                       ; a fixed limit (question 1328)
.take:  mov ch, [cs:mb_seq]
        mov dh, [cs:mb_flags]
        and dh, 8Eh
        xchg dh, [cs:mb_flags]
        or cl, dh
        mov dh, [cs:mb_btn]
        push word [cs:mb_absy]
        push word [cs:mb_absx]
        cmp ch, [cs:mb_seq]
        je .whole
        dec bp
        jz .whole                       ; a report at every try: the last values stand
        add sp, 4
        jmp .take
.whole: push dx
        mov bp, sp
        push si
        popf
        movzx si, cl
        add [cs:m33_mickx], ax
        add [cs:m33_micky], bx
%else
        mov ax, [cs:mb_dx]
        mov bx, [cs:mb_dy]
        mov word [cs:mb_dx], 0
        mov word [cs:mb_dy], 0
        add [cs:m33_mickx], ax
        add [cs:m33_micky], bx
        mov dl, [cs:mb_dz]
        mov byte [cs:mb_dz], 0
%endif
        add [cs:m33_wheel], dl
        mov cx, [cs:m33_x]
        add cx, ax
        mov ax, [cs:m33_xmin]
        cmp cx, ax
        jge .xh
        mov cx, ax
.xh:    mov ax, [cs:m33_xmax]
        cmp cx, ax
        jle .xo
        mov cx, ax
.xo:    mov [cs:m33_x], cx
        mov cx, [cs:m33_y]
        add cx, bx
        mov ax, [cs:m33_ymin]
        cmp cx, ax
        jge .yh
        mov cx, ax
.yh:    mov ax, [cs:m33_ymax]
        cmp cx, ax
        jle .yo
        mov cx, ax
.yo:    mov [cs:m33_y], cx
%if RDCU_API_V09
        ; A tablet's position (design record 0003, section 6.1; not WINUSB's): when the
        ; image has put a new one in the mailbox (mb_flags bit 0, mb_absx and mb_absy,
        ; 0 to 65535 across), it becomes the position within the limits set, rounded,
        ; and its change is added to the motion counters. The absolute sample and
        ; validity bit were taken with the relative motion and buttons. An axis
        ; whose limits are reversed is left alone.
        test si, 1
        jz .na
%else
        ; A tablet's position (design record 0003, section 6.1; not WINUSB's): when the
        ; image has put a new one in the mailbox (mb_flags bit 0, mb_absx and mb_absy,
        ; 0 to 65535 across), it becomes the position within the limits set, rounded,
        ; and its change is added to the motion counters. The bit is cleared before
        ; the two words are read, so a position that arrives meanwhile is read at the
        ; next call. An axis whose limits are reversed is left alone.
        test byte [cs:mb_flags], 1
        jz .na
        and byte [cs:mb_flags], 0FEh
%endif
        mov ax, [cs:m33_xmax]
        mov cx, [cs:m33_xmin]
        cmp ax, cx
        jl .ay
        sub ax, cx
%if RDCU_API_V09
        mul word [bp+2]
%else
        mul word [cs:mb_absx]
%endif
        add ax, 8000h
        adc dx, cx
        mov ax, dx
        sub ax, [cs:m33_x]
        add [cs:m33_mickx], ax
        mov [cs:m33_x], dx
.ay:    mov ax, [cs:m33_ymax]
        mov cx, [cs:m33_ymin]
        cmp ax, cx
        jl .na
        sub ax, cx
%if RDCU_API_V09
        mul word [bp+4]
%else
        mul word [cs:mb_absy]
%endif
        add ax, 8000h
        adc dx, cx
        mov ax, dx
        sub ax, [cs:m33_y]
        add [cs:m33_micky], ax
        mov [cs:m33_y], dx
.na:
        ; buttons: bit0 left, bit1 right, bit2 middle
        ; Record 0003, section 6.7 (not WINUSB's): the presses the image latched in the
        ; mailbox since the last call (mb_flags bits 4 to 6) are taken with the state and
        ; cleared, with no interrupt between, so that a click between two calls is counted:
        ; a latched button up now was pressed and released; one down before was released
        ; and pressed again, and released again if it is up now.
%macro m33_count 3                      ; the count, the place's x and y (m33_pcnt, m33_px, m33_py)
        push cx
        inc word [cs:%1+bx]
        mov cx, [cs:m33_x]
        mov [cs:%2+bx], cx
        mov cx, [cs:m33_y]
        mov [cs:%3+bx], cx
        pop cx
%endmacro
%if RDCU_API_V09
        mov al, [bp+1]
        mov dx, si
        mov dh, dl
%else
        pushf
        cli
        mov al, [cs:mb_btn]
        mov dh, [cs:mb_flags]
        and byte [cs:mb_flags], 8Fh
        popf
%endif
        shr dh, 4
        and dh, 7                       ; the latched presses
        and al, 7
        mov ah, [cs:m33_lastbtn]
        mov [cs:m33_btn], al
        mov [cs:m33_lastbtn], al
        mov dl, al
        xor dl, ah                      ; changed buttons
        xor si, si                      ; button index
.bl:    mov bx, si
        mov cl, bl
        mov ch, 1
        shl ch, cl
        shl bx, 1
        test dh, ch
        jz .plain
        test ah, ch
        jnz .was
        test al, ch
        jnz .bprs                       ; up before, down now: the press
        m33_count m33_pcnt, m33_px, m33_py      ; up before and now: a click
        m33_count m33_rcnt, m33_rx, m33_ry
        jmp .bn
.was:   m33_count m33_rcnt, m33_rx, m33_ry      ; down before: released and pressed again
        m33_count m33_pcnt, m33_px, m33_py
        test al, ch
        jnz .bn
        m33_count m33_rcnt, m33_rx, m33_ry
        jmp .bn
.plain: test dl, ch
        jz .bn
        test al, ch
        jz .brel
.bprs:  m33_count m33_pcnt, m33_px, m33_py      ; press
        jmp .bn
.brel:  m33_count m33_rcnt, m33_rx, m33_ry      ; release
.bn:    inc si
        cmp si, 3
        jb .bl
%if RDCU_API_V09
        add sp, 6
        jmp .leave
.skip:  popf
.leave: pop bp
%endif
        pop si
        pop dx
        pop cx
        pop bx
        pop ax
        ret

int33:
        cmp byte [cs:m33_on], 0
        je .chain
        push ds
        push si
        push bp
        push cs
        pop ds
%if RDCU_API_V09
        call ptr_check_reader
        call m33_eligible
        jc .neutral
        cmp ax, 0
        je .reset
        test word [cs:cb+CB_FLAGS], CBF_MBOX
        jz .neutral
%else
        cmp ax, 0
        je .reset
%endif
        cmp ax, 1
        je .show
        cmp ax, 2
        je .hide
        cmp ax, 3
        je .getpos
        cmp ax, 4
        je .setpos
        cmp ax, 5
        je .press
        cmp ax, 6
        je .release
        cmp ax, 7
        je .xrange
        cmp ax, 8
        je .yrange
        cmp ax, 0Bh
        je .motion
        cmp ax, 0Ch
        je .sethand
        cmp ax, 11h
        je .wheel
        cmp ax, 24h
        je .version
        ; unhandled: return harmless
        pop bp
        pop si
        pop ds
        iret
.reset:
%if RDCU_API_V09
        ; Record 0049 sections 3 and 5.2. A fenced reader needs a fresh
        ; snapshot before reset applies the normal INT 33h defaults.
        test word [cs:cb+CB_FLAGS], CBF_MBOX
        jnz .defaults
        call ptr_reader_change
.defaults:
        mov word [m33_x], 320
        mov word [m33_y], 100
        mov word [m33_show], 0FFFFh
        mov word [m33_xmin], 0
        mov word [m33_xmax], 639
        mov word [m33_ymin], 0
        mov word [m33_ymax], 199
        mov al, [mb_btn]
        and al, 7
        mov ah, al
        mov [m33_btn], ax
        and byte [mb_flags], 8Fh
        xor ax, ax
        call m33_clear_counts
        or word [cs:cb+CB_FLAGS], CBF_MBOX
%else
        or word [cs:cb+CB_FLAGS], CBF_MBOX
        mov word [m33_x], 320
        mov word [m33_y], 100
        mov byte [m33_btn], 0
        mov byte [m33_lastbtn], 0
        mov word [m33_show], 0FFFFh
        mov word [m33_xmin], 0
        mov word [m33_xmax], 639
        mov word [m33_ymin], 0
        mov word [m33_ymax], 199
%endif
        mov dword [m33_hand], 0
        ; A reset gives the wheel back to the cursor keys (design record 0003, section
        ; 6.5; not WINUSB's): a client that wants the wheel asks again with function 11h.
        mov byte [m33_wmode], 0
        and word [cs:mq_wheelctl], 0FFFEh
        mov ax, 0FFFFh                  ; mouse installed
        mov bx, 2                       ; two buttons
        jmp .out
.show:  inc word [m33_show]
        jmp .ok
.hide:  dec word [m33_show]
        jmp .ok
.getpos:
        call m33_pull
        mov cx, [m33_x]
        mov dx, [m33_y]
        xor bx, bx
        mov bl, [m33_btn]
        cmp byte [m33_wmode], 0
        je .out
        mov bh, [m33_wheel]             ; CuteMouse wheel delta in BH, then cleared
        mov byte [m33_wheel], 0
        jmp .out
.setpos:
        mov [m33_x], cx
        mov [m33_y], dx
        jmp .ok
.press:
        call m33_pull
        and bx, 1                       ; button number (0 left, 1 right)
        mov si, bx
        shl si, 1
        mov cx, [m33_px+si]             ; x at the last press
        mov dx, [m33_py+si]             ; y at the last press
        mov bx, [m33_pcnt+si]           ; press count since the last call
        mov word [m33_pcnt+si], 0
        xor ax, ax
        mov al, [m33_btn]               ; current button state
        jmp .out
.release:
        call m33_pull
        and bx, 1
        mov si, bx
        shl si, 1
        mov cx, [m33_rx+si]
        mov dx, [m33_ry+si]
        mov bx, [m33_rcnt+si]
        mov word [m33_rcnt+si], 0
        mov ax, [m33_btn]
        and ax, 7
        jmp .out
.xrange:
        mov [m33_xmin], cx
        mov [m33_xmax], dx
        jmp .ok
.yrange:
        mov [m33_ymin], cx
        mov [m33_ymax], dx
        jmp .ok
.motion:
        call m33_pull
        mov cx, [m33_mickx]
        mov dx, [m33_micky]
        mov word [m33_mickx], 0
        mov word [m33_micky], 0
        jmp .out
.sethand:
        mov [m33_hand], dx
        mov [m33_hand+2], es
        mov [m33_mask], cx
        jmp .ok
.wheel:
        ; CuteMouse wheel API: declare wheel support and let the client read it itself,
        ; so the wheel-to-keys fallback in the core stops for this client.
        mov byte [m33_wmode], 1
        or word [cs:mq_wheelctl], 1
        mov ax, 574Dh                   ; 'WM'
        xor bx, bx
        mov cx, 1                        ; wheel present
        jmp .out
.version:
        mov bx, 0631h                   ; report version 6.31
        mov cx, 0400h                   ; CH = type 4 (PS/2), CL = 0
        jmp .out
.ok:    pop bp
        pop si
        pop ds
        iret
.out:   pop bp
        pop si
        pop ds
        iret
%if RDCU_API_V09
.neutral:
        xor ax, ax
        xor bx, bx
        xor cx, cx
        xor dx, dx
        jmp .out
%endif
.chain: jmp far [cs:old33]

; ---------------------------------------------------------------------------
; timer: drive the DOS-mode USB stack
int08:
        inc dword [cs:st_irq0]          ; first, before it chains: the PIT clock's N (record 0002, section 4.4)
        call a20_tick                   ; record 0066: a BIOS that goes by port 92h's bit alone
        jc .opened
        pushf
        call far [cs:old08]
        jmp short .chained
.opened:
        pushf
        call far [cs:old08]
        call a20_shut
.chained:
%if RDCU_API_V09
        pushf
        cli
        call ptr_check_reader
        push eax
        push edx
        push ds
        push cs
        pop ds
        call ptr_expire
        cmp word [res_end], ser_area_end
        jb .same_tick                   ; /NOSER and /WIN may discard the serial tail
        mov eax, [st_irq0]
        cmp eax, [s14_tick_seen]
        je .same_tick
        mov [s14_tick_seen], eax
        call s14_tick
.same_tick:
        pop ds
        pop edx
        pop eax
        popf
%endif
        cmp byte [cs:polls_on], 0       ; hooked before the init entry: it counts only until INIT ends
        je .x
        call rdcu_ho_letters
        test byte [cs:ho_switches], RDHO_SW_WIN
        jnz .x
        call dos_safe
        jnc .safe
        inc dword [cs:st_unsafe]
        jmp .x
.safe:
        call chk2f                      ; INT 2Fh still this driver's (rdcu2f.inc; record 0007, section 3.1)
        mov byte [cs:st_poll_from], 0   ; the timer (record 0002, section 4.22)
        call do_poll
        call sd_service                 ; outside DOS (rdcusd.inc)
.x:
        iret


; DOS idle: DOS is waiting for console input and may be interrupted safely
int28:
        pushf
        call far [cs:old28]
        cmp byte [cs:in13], 0
        je .idle
        inc dword [cs:st_in13]
        jmp .x
.idle:
        call rdcu_ho_idle               ; what DOS says after Windows (record 0010, section 22.7)
        pushf
        cli
        mov byte [cs:st_poll_from], 1   ; an idle point (record 0002, section 4.22)
        call do_poll
        popf
        call rdcu_aside_say             ; owed, and the gate has just been asked (rdcuwin.inc)
        call sd_service                 ; DOS idle (rdcusd.inc)
.x:     iret

; keyboard BIOS: a program (or DOS itself, inside a function: COPY CON, handle reads of CON)
; waiting for a key gets the USB keyboard polled; the timer does not poll while DOS is
; inside a function, so without this a USB keyboard would never answer there
int16:
        call typ16                      ; record 0003, section 3.2: AX=0305h kept for the image
        push ax
        and ah, 0EFh
        cmp ah, 01h
        je .stat
        test ah, ah
        jnz .chain
.lp:    call poll16
        pop ax
        push ax
        inc ah                          ; 00h -> 01h, 10h -> 11h: a key waiting?
        pushf
        call far [cs:old16]
        jnz .chain
        sti
        hlt
        jmp .lp
.stat:  call poll16
.chain: pop ax
        jmp far [cs:old16]

; at most once per timer tick (programs ask for keys in tight loops)
poll16:
        cmp byte [cs:in13], 0
        jne .x
        push ds
        push ax
        xor ax, ax
        mov ds, ax
        mov ax, [046Ch]
        cmp ax, [cs:tick16]
        mov [cs:tick16], ax
        pop ax
        pop ds
        jne .due
        cmp byte [cs:irq_pend], 0       ; a held interrupt is served at once, this tick or not
        je .x                           ; (record 0004, section 18.5)
.due:   push eax
        mov eax, [cs:st_calls+RDCU_E_TIMER*4]
        pushf
        cli
        mov byte [cs:st_poll_from], 1   ; an idle point (record 0002, section 4.22)
        push cx
        mov cl, [cs:irq_pend]
        mov byte [cs:irq_pend], 0       ; a hold made during the poll or after it stays
        push cx
        call do_poll
        pop cx
        cmp eax, [cs:st_calls+RDCU_E_TIMER*4]
        jne .made
        or [cs:irq_pend], cl            ; refused: the next call asks again
.made:  pop cx
        popf
        pop eax
.x:     ret


; BIOS disk calls must not be interrupted by a mode switch: count them
int13:
%ifdef RDCU_TRACE13
        call t13_in
%endif
        inc byte [cs:in13]
        pushf
        call far [cs:old13]
        pushf
        sub byte [cs:in13], 1           ; issue 0006 (record 0002, section 4.24): never below 0, so
        adc byte [cs:in13], 0           ; a call that returns after the count was put back leaves 0
%ifdef RDCU_TRACE13
        call t13_out
%endif
        ; the caller's own flags back (IF, TF, DF and the rest), with the older handler's
        ; result in the arithmetic ones (record 0013, section 3.2)
        push bp
        mov bp, sp                      ; [bp] BP, +2 the result's flags, +4 IP, +6 CS, +8 the INT's flags
        push ax
        mov ax, [bp+2]
        and ax, 08D5h                   ; OF SF ZF AF PF CF
        and word [bp+8], 0F72Ah
        or [bp+8], ax
        pop ax
        pop bp
        add sp, 2
        iret

%ifdef RDCU_TRACE13
; diagnosis only (issue 0006): each INT 13h entry and exit to port E9h
; "T13+ n=NN ax=AAAA dx=DDDD at=CCCC:IIII ss=SSSS:PPPP" / "T13- n=NN ax=AAAA fl=FFFF"
t13_in: pushf
        push bp
        push ax
        mov bp, sp
        push si
        mov si, t13_ti
        call t13_s
        mov al, [cs:in13]
        call t13_b
        mov si, t13_ta
        call t13_s
        mov ax, [bp]
        call t13_w
        mov si, t13_td
        call t13_s
        mov ax, dx
        call t13_w
        mov si, t13_tc
        call t13_s
        mov ax, [bp+10]                 ; ax bp fl ret | ip cs fl of the INT
        call t13_w
        mov al, ':'
        out 0E9h, al
        mov ax, [bp+8]
        call t13_w
        mov si, t13_tss
        call t13_s
        mov ax, ss
        call t13_w
        mov al, ':'
        out 0E9h, al
        mov ax, bp
        add ax, 14
        call t13_w
        mov al, 0Ah
        out 0E9h, al
        pop si
        pop ax
        pop bp
        popf
        ret
t13_out:                                ; stack: ret, flags of the call
        push bp
        push ax
        mov bp, sp
        push si
        mov si, t13_to
        call t13_s
        mov al, [cs:in13]
        call t13_b
        mov si, t13_ta
        call t13_s
        mov ax, [bp]
        call t13_w
        mov si, t13_tf
        call t13_s
        mov ax, [bp+6]
        call t13_w
        mov al, 0Ah
        out 0E9h, al
        pop si
        pop ax
        pop bp
        ret
t13_s:  mov al, [cs:si]
        test al, al
        jz .x
        out 0E9h, al
        inc si
        jmp t13_s
.x:     ret
t13_w:  push ax
        mov al, ah
        call t13_b
        pop ax
t13_b:  push ax
        shr al, 4
        call .n
        pop ax
        push ax
        call .n
        pop ax
        ret
.n:     and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .o
        add al, 7
.o:     out 0E9h, al
        ret
t13_ti  db 'T13+ n=', 0
t13_to  db 'T13- n=', 0
t13_ta  db ' ax=', 0
t13_td  db ' dx=', 0
t13_tc  db ' at=', 0
t13_tss db ' ss=', 0
t13_tf  db ' fl=', 0
%endif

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
%if RDCU_API_V09
        ; The explicit stop/start calls still run on the request stack.
        cmp byte [cs:stop_run], 0
        jne .x
%endif
        cmp byte [cs:busy], 0
        jne .busy
        cmp byte [cs:irq_onstk], 0
        jne .busy
        mov byte [cs:irq_onstk], 1
        mov [cs:irq_ss], ss
        mov [cs:irq_sp], sp
        push cs
        pop ss
        mov sp, irq_stack_top
        pushad
        push ds
        push es
.poll:  mov eax, RDCU_E_TIMER
        xor ebx, ebx
%if RDCU_API_V09
        ; InDOS is allowed at idle. At a critical error the prompt's keys
        ; come from this poll, so it runs, but a parked serial request and
        ; its wake are left for another entry: no due bits are taken, no
        ; line is re-armed and bit 1 of the rearm byte tells the image.
        cmp byte [cs:st_poll_from], 1
        jne .irq
        push ds
        lds bx, [cs:indos_ptr]
        cmp byte [bx-1], 0
        pop ds
        mov bx, 0
        je .irq
        mov byte [cs:st_poll_from+1], 2
        jmp short .enter
%endif
.irq:   cmp byte [cs:irq_kept], 0
        je .enter
        cmp dword [cs:req_dos], 0
        jne .enter
        cmp dword [cs:req_i13], 0
        jne .enter
%if !RDCU_API_V09
        ; The compatibility shell checks only IRQ rearm at idle.
        cmp byte [cs:st_poll_from], 1
        jne .allow
        push ds
        lds bx, [cs:indos_ptr]
        cmp byte [bx-1], 0
        pop ds
        mov bx, 0
        jne .enter
.allow:
%endif
        call irq_spent
        jc .enter
        mov byte [cs:st_poll_from+1], 1
.enter:
%if RDCU_API_V09
        cmp word [cs:res_end], ser_area_end
        jb .no_serial
        test byte [cs:st_poll_from+1], 2
        jnz .no_serial
        ; Transfer the due work to this poll. A numbered call which
        ; publishes during the entry writes into the next poll's byte.
        mov dl, [cs:s14_pending]
        mov [cs:st_poll_from+2], dl
        mov byte [cs:s14_pending], 0
%endif
        call rdcu_timed
%if RDCU_API_V09
        mov dx, [cs:st_poll_from+2]
        not dh
        and dl, dh
        or [cs:s14_pending], dl
        mov word [cs:st_poll_from+2], 0
        cmp byte [cs:s14_in], 0
        jne .keep_ser
        cmp byte [cs:req_ser], 3
        jne .keep_ser
        mov byte [cs:req_ser], 0
.keep_ser:
        jmp short .poll_done
.no_serial:
        call rdcu_timed
.poll_done:
%endif
        mov byte [cs:st_poll_from+1], 0
        call rdcu_rtc_auto              ; record 0004, section 18.4
        call kq_drain
        call wcb_chk                    ; the sound bridge's answer still in front (rdcuwcb.inc)
        pop es
        pop ds
        popad
        mov ss, [cs:irq_ss]
        mov sp, [cs:irq_sp]
        mov byte [cs:irq_onstk], 0
        call c2_run                     ; record 0003, section 6.6: the packets to the handler of INT 15h C207h
        jmp .x
.busy:  inc dword [cs:st_busy]
.x:     ret

; The drain can end with a pair still open (IBF, the pointing device calls), and a byte of the
; PC's keyboard then raises this interrupt with our E0h held by the BIOS: the prefix is taken
; back before the BIOS reads that byte.
int09:
        pushf
        stc
        call kq_drain.in
        call far [cs:old09]
        call kq_drain
        iret

int74:
%if RDCU_API_V09
        pushf
        cmp byte [cs:c2_sim], 0
        jne .local
        cmp byte [cs:ptr_res+RDCU_PTR_RES_AUX_COMMITTED], 0
        je .local
        popf
        jmp far [cs:old74]              ; record 0049 section 5.3.1: peer owns IRQ 12
.local: popf
%endif
        cmp byte [cs:c2_sim], 0         ; record 0003, section 6.6: an INT 74h made by c2_run ends in
        jne c2_irq                      ; the handler's call, not in the BIOS
        pushf
        call far [cs:old74]
        call kq_drain
        iret


indos_ptr       dd 0            ; DOS InDOS flag (critical error flag at -1)
rq_ss           dw 0                    ; below init_fits, whose way uses them
rq_sp           dw 0
irq_ss          dw 0
irq_sp          dw 0
irq_onstk       db 0
rq_onstk        db 0
devbusy         db 0                    ; a device request has the block
in13            db 0            ; nesting of BIOS disk calls
                align 4
vstack:         times 64 db 0
vstack_top:
                align 4
rq_stack:       times 1024 db 0
rq_stack_top:
irq_stack:
; FreeDOS's DEVICEHIGH does not hold the file's length to the upper memory block and reads
; it past the block's end, where there may be no memory (record 0002, section 4.56). INIT
; asks here, before it reaches the part that may be missing: this stack is low in the
; driver and holds nothing until rdcu_stk_fill. The end is the INIT request's; one that is
; not above the driver was not given. All registers but ES are kept; every instruction is
; the 8086's.
        cpu 8086
init_fits:
        push ax
        push bx
        push cx
        push dx
        les bx, [cs:reqptr]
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
        cmp ax, dx                      ; the end itself is too near: the last paragraph is
        ja .yes                         ; FreeDOS's own (below)
        ; FreeDOS links its first block to the next one by an MCB in the block's last
        ; paragraph. The driver's bytes lie there now, and DOS would stop at its next look
        ; at the chain: the chain is ended there. Only in upper memory under FreeDOS, where the
        ; free MCB before the driver leads to that paragraph and no such link is left in it.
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
.say:   push ds
        push cs
        pop ds
        mov dx, msg_noroom
        mov ah, 09h
        int 21h
        pop ds
        les bx, [cs:reqptr]
        mov byte [es:bx+0Dh], 0
        mov word [es:bx+0Eh], 0
        mov [es:bx+10h], cs
        mov word [es:bx+3], 810Ch       ; error, done, general failure
        pop dx
        pop cx
        pop bx
        pop ax
        pop es
        pop ds
        ret
.yes:   mov word [cs:strategy_route], ho_route
        mov word [cs:interrupt_route], ho_route
        pop dx
        pop cx
        pop bx
        pop ax
        jmp cpu_init
msg_noroom      db DRVNAME, ': not loaded, too little upper memory: use DEVICE= on this line,', 13, 10
                db 'or NOEMS on the line of JEMM386', 13, 10, '$'
        cpu default
                times 1024 - ($ - irq_stack) db 0
irq_stack_top:
        db 'RDCU DOS identity', 0
        dd RDCU_CONTRACT
; Diagnostic shells still open the normal image. Their offer IDs differ.
core_identity:
        db RDCU_PIN_BYTES, RDCU_IMAGE_PACKAGE_BYTES
core_identity_end:

%include "rdcures.inc"
%include "rdcu2f.inc"
%include "rdcuw30x.inc"                 ; Windows 3.0 in standard mode above 16 MB
%include "rdcuwcb.inc"                  ; the sound bridge's answer (record 0035, section 14.7)
%include "rdcucds.inc"
%include "rdcusd.inc"
%include "rdcui13.inc"
ser_part:
%include "rdcui14.inc"
%include "rdcuirqs.inc"                 ; a controller's interrupt, with /IRQ (design record 0004, section 14.9)


resident_end:

; ===========================================================================
; initialization (discarded after INIT)
; ===========================================================================
init_ok         db 0
cmdline         dd 0
coresize        dd 0
imgtotal        dd 0
filesize        dd 0
fhandle         dw 0FFFFh
emb_kb          dw 0
%if RDCU_API_V09
xfer_reserved   dd 0
%endif
win_bytes       dd 0            ; the image's own pages in the block: coresize less the holes
emb_off         dd 0            ; offset of the 4K-aligned window start inside the EMB
; the pages of the image a load leaves out (design record 0055, section 6.2):
; the block holds the rest packed, in the linear order, so that the physical
; offset of a linear one is it less the holes below it
holes           dd 0            ; all their bytes
holes_file      dd 0            ; those of them the file holds
hole_end        dw 0            ; past the last entry: rdcu_holes sets it
hole_tab        times 50 dw 0   ; start page, end page: from 80000000h, ascending
hole_bits       dd 0            ; p_own's bits of the parts left out
ld_page         dw 0            ; the image's page the next piece copied is,
ld_n            dw 0            ; the bytes of the file's piece read,
ld_k            dw 0            ; and those of it done
HOLE_MAX        equ 25          ; the ranges of the five parts that can be left out
HOLE_LIST       equ HOLE_MAX * 16       ; the list's bytes, at +128 of the image
SW_TBOUT        equ 400h        ; the Thunderbolt and USB4 part is not in memory (RDCU_SW_TBOUT)
SW_SNDOUT       equ 800h        ; sound and MIDI likewise (RDCU_SW_SNDOUT),
SW_CAMOUT       equ 1000h       ; the cameras (RDCU_SW_CAMOUT),
SW_SEROUT       equ 2000h       ; the serial ports (RDCU_SW_SEROUT)
SW_NVOUT        equ 10000h      ; the NVMe drives (RDCU_SW_NVOUT)
vcpi_ok         db 0
pathbuf         times 96 db 0
xmove:
xm_len          dd 0
xm_sh           dw 0
xm_so           dd 0
xm_dh           dw 0
xm_do           dd 0

msg_banner      db BANNER, 13, 10, '$'
msg_no386       db DRVNAME, ': 386 or later required', 13, 10, '$'
msg_noxms       db DRVNAME, ': XMS driver (HIMEM.SYS) not loaded', 13, 10, '$'
msg_noemb       db DRVNAME, ': cannot allocate extended memory', 13, 10, '$'
msg_nofile      db DRVNAME, ': cannot read $'
msg_badfile     db DRVNAME, ': ', COREFILE, ' is invalid', 13, 10, '$'
msg_v86         db DRVNAME, ': V86 mode without VCPI server, core disabled', 13, 10, '$'
msg_units1      db DRVNAME, ': drives $'
msg_units2      db ':$'
msg_nounits     db DRVNAME, ': no drive letters assigned', 13, 10, '$'
msg_crlf        db 13, 10, '$'
corename        db COREFILE, 0
; print the '$'-terminated message at CS:DX. /Q: only the error messages (the first one
; turns the quiet mode off, so that its details follow)
print:
        call rdcu_e9msg                 ; the log has every line, whatever the screen shows
        cmp byte [cs:quiet], 0
        je .p
        cmp dx, msg_no386
        jb .q
        cmp dx, msg_units1
        jb .err
        cmp dx, msg_notinst             ; this driver's own errors, whose texts lie in rdcuinit.inc
        je .err
        cmp dx, msg_hver1
        je .err
        cmp dx, msg_pver1
        je .err
        cmp dx, msg_ho_conflict
        je .err
        cmp dx, msg_ho_win_range
        je .err
        cmp dx, msg_ho_selector
        je .err
        cmp dx, msg_hbig1
        je .err
        cmp dx, msg_nokbc
        je .err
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


do_init:
        push cs
        pop ds
        mov [rm_seg], cs
        mov [cb+CB_DRVSEG], cs
        mov byte [cb+CB_SLOTREQ], DEFSLOTS | 80h  ; default: grows with the partitions found
        les bx, [reqptr]
        mov al, [es:bx+16h]
        mov [cb+CB_FIRSTDRIVE], al
        mov eax, [es:bx+12h]
        mov [cmdline], eax
        mov ah, 30h
        int 21h
        xchg al, ah
        mov [cb+CB_DOSVER], ax
        push es                         ; DOS List of Lists: the core finds the CDS there
        mov ah, 52h
        int 21h
        mov [lol_ptr], bx
        mov [lol_ptr+2], es
        pop es
        movzx eax, word [rm_seg]
        shl eax, 4
        mov [drv_lin], eax
        mov [pm32_base+1], eax          ; mov ebp, imm32 in pm32
        add eax, cb
        mov [cb+CB_CBLIN], eax

        call rdcu_ini_options
        call rdcu_ho_config
        jc init_fail
        mov dx, msg_banner
        call print

        ; CPUID / TSC
        pushfd
        pop eax
        mov ecx, eax
        xor eax, 200000h
        push eax
        popfd
        pushfd
        pop eax
        push ecx
        popfd
        xor eax, ecx
        test eax, 200000h
        jz .notsc                       ; no CPUID: no time stamp counter is used
        mov eax, 1
        cpuid
        test dl, 10h
        jnz .tscok
.notsc: mov byte [have_tsc], 0          ; never refused (record 0002, section 1; D35)
        jmp .tscdone
.tscok:
        mov byte [have_tsc], 1
.tscdone:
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
        call rdcu_xmsver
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
.realmode:
        ; after the XMS driver and, in V86 mode, the VCPI server are known (the check's
        ; copy from above 1 MB, rdcukbc.inc), and before anything is loaded
        call rdcu_kbc_gate              ; no keyboard controller: no USB controller taken
        jc init_fail
%if RDCU_API_V09
        ; The load and page table setup use all of mbrbuf. The ring is unused until the image is started.
        mov si, s14_template
        mov di, s14_owners - SER_RX - SER_TX
        call init_walk_copy
        mov si, s14_code_template
        mov di, s14_code_backup
        call init_code_copy
%endif
        call load_core
        jc init_fail
        call setup_pm
        jc init_fail
%if RDCU_API_V09
        mov si, s14_owners - SER_RX - SER_TX
        mov di, s14_template
        call init_walk_copy
        sub si, S14_TEMPLATE_BYTES
        mov di, si
        xor ax, ax
        mov cx, S14_TEMPLATE_BYTES
        push es
        push cs
        pop es
        rep stosb
        pop es
        mov si, s14_code_backup
        mov di, s14_code_template
        call init_code_copy
.templates_restored:
%endif
        mov byte [core_ok], 1
        call rdcu_indos_init            ; before the boot loop can admit a hardware IRQ
        call rdcu_ini_late
        mov eax, [hole_bits]            ; the image is told what is not there
        or [p_own], eax
        call rdcu_params
        call rdcu_sett_load             ; RDCUSND.VOL read for the image's parser (record 0035, section 5)
        ; core_init(params)
        mov eax, RDCU_E_INIT
        mov ebx, [drv_lin]
        add ebx, params
        call rdcu_timed
        call rdcu_report                ; the self-test entry, the checks, the banner's lines
        jc rdcu_fail
        test byte [ho_switches], RDHO_SW_WIN
        jnz .winonly
        cmp byte [cb+CB_NBIOS], 0       ; hooked wherever the BIOS has a hard disk: a match made
        je .noi13                       ; after INIT (a boot wait longer than the boot loop) is served too
        cmp byte [bh_on], 0             ; hooked already with the hold (record 0051, section 4.1)
        jne .noi13
.hki13: mov al, 13h
        mov di, old13s
        mov dx, int13s
        call hook
.noi13:
        ; DOS-mode USB hooks
        ; the faster poll: from now on with the switch /RTC (design record 0004, stage 2);
        ; else INT 70h hooked and the clock taken while a controller is polled (section 18)
        cmp byte [fp_want], 0
        jne .frtc
        test word [p_own], SW_NORTC | SW_NORTCCHK
        jnz .nortc
        mov al, 70h
        mov di, old70u
        mov dx, int70u
        call hook
        mov byte [usb_rtcwant], 1
        mov byte [fp_auto], 1
        jmp short .nortc
.frtc:
        call rdcu_rtc_found             ; the RTC as found, kept (rdcures.inc; record 0004, section 5.10)
.prtc:  mov al, 70h
        mov di, old70u
        mov dx, int70u
        call hook
        mov byte [usb_rtcwant], 1
        pushf                           ; read again and taken with nothing between: a BIOS wait
        cli                             ; begun since the first reading is seen
        call rtc_snap
        call usb_rtc_on
        popf
        mov byte [st_fp_on], 1
        call rdcu_life_hook             ; the RTC kept for its restart (rdcuinit.inc)
.nortc:
        call rdcu_rst_hook              ; INT 19h (rdcuinit.inc; design record 0019)
        call rdcu_win_hook              ; INT 2Fh: Windows' start and end (rdcuinit.inc; record 0002, section 4.16)
        mov byte [polls_on], 1          ; INT 08h is hooked already (rdcu_params): its polls admitted
%if RDCU_API_V09
        call lap_join                   ; the built-in devices' driver (rdcublt.inc)
%endif
        mov al, 09h
        mov di, old09
        mov dx, int09
        call hook
        mov al, 74h
        mov di, old74
        mov dx, int74
        call hook
        mov al, 15h
        mov di, old15
        mov dx, int15
        call hook
        ; INT 33h (DOS mouse API): provide the USB mouse to INT 33h clients (DOS programs and
        ; the Microsoft Mouse driver of Windows 1.0x / 2.x). A real DOS mouse driver loaded
        ; afterwards hooks INT 33h ahead of this and keeps priority.
%if RDCU_API_V09
        cmp byte [lap_client], 0
        jne .no33
%endif
        mov al, 33h
        mov di, old33
        mov dx, int33
        call hook
        mov byte [m33_on], 1
.no33:  mov al, 13h
        mov di, old13
        mov dx, int13
        call hook
        mov al, 28h
        mov di, old28
        mov dx, int28
        call hook
        mov al, 16h
        mov di, old16
        mov dx, int16
        call hook
        test byte [p_own], SW_NOSER
        jnz init_block
        mov al, 14h
        mov di, old14
        mov dx, int14
        call hook
        jmp short init_block
.winonly:
        call rdcu_rst_hook              ; restore the timer and multiplex vectors at INT 19h
        call rdcu_win_hook
        mov byte [polls_on], 1          ; the offer and empty CDS entries are now ready
%ifdef RDCU_TEST_HO21
        call ho19_input_state
%endif
init_block:
        ; at least one unit, otherwise DOS discards the driver
        cmp byte [cb+CB_NUNITS], 0
        jne .haveunits
        mov byte [cb+CB_NUNITS], 1
        mov byte [cb+CB_UNITS], 2       ; UT_SLOT
        mov dx, msg_nounits
        call print
.haveunits:
        ; BPB pointer array
        movzx cx, byte [cb+CB_NUNITS]
        xor si, si
        mov ax, bpbx
.bpb:   mov [cb+CB_BPBPTR+si], ax
        add ax, 64
        add si, 2
        loop .bpb
        call show_units
        call show_serial
        call wcb_init                   ; the sound bridge's block (rdcuwcb.inc; record 0035, section 14.7)
%if RDCU_API_V09
        call init_code_plan             ; use the resident end after any conventional bridge allocation
%endif
        les bx, [reqptr]
        mov al, [cb+CB_NUNITS]
        mov [es:bx+0Dh], al
        mov [hdr_units], al
init_break:
%if RDCU_API_V09
        call init_limit
%endif
        mov ax, [res_end]               ; keep the serial residency limit separate from the bridge
        cmp word [wcb_low_end], 0
        je .res_size
        mov ax, [wcb_low_end]
.res_size:
        mov [ho_res_bytes], ax
        mov [ho_block + RDHO_BLOCK.resident_bytes], ax
        mov [ho_block + RDHO_BLOCK.resident_segment], cs
        mov [es:bx+0Eh], ax
        mov [es:bx+10h], cs
        mov word [es:bx+12h], cb+CB_BPBPTR
        mov [es:bx+14h], cs
%if RDCU_API_V09
        jmp init_reserve
%else
        jmp init_success
%endif
init_fail:
        call rdcu_emb_free              ; the XMS block unlocked and freed, if one is held (rdcuinit.inc)
        les bx, [reqptr]
        mov byte [es:bx+0Dh], 0
        mov word [es:bx+0Eh], 0
        mov [es:bx+10h], cs
        mov word [es:bx+3], 810Ch
        jmp init_ret

; core_init parameters (struct core_params)
params:
p_pool_lin      dd 0
p_pool_phys     dd 0
p_pool_size     dd 0
p_shell_lin     dd 0            ; the shell's call statistics (rdcures.inc), linear
p_mode          dd 1
p_flags         dd 0
p_text_lin      dd 0            ; the boot summary's buffer (rdcuinit.inc), linear
p_text_size     dd 0
p_pci_last      dd 0FFFFFFFFh   ; the last PCI bus by the PCI BIOS; FFFFFFFFh without one
p_pci_mech      dd 0            ; the PCI BIOS's AL: bit 0, configuration mechanism #1
p_cb_lin        dd 0            ; the block layer's control block (rdcures.inc, cb), linear
p_req_dos_lin   dd 0            ; the request blocks (rdcures.inc), linear
p_req_i13_lin   dd 0
p_i13map_lin    dd 0            ; the INT 13h service's map (rdcui13.inc, i13disk), linear
p_bios_lin      dd 0            ; the BIOS disks' sectors at INIT (rdcuinit.inc, bios_in), linear
p_kq_lin        dd 0            ; the 8042 queue's block (rdcures.inc, kq_head), linear (record 0003)
p_mspeed        dd 0            ; /SPEED:n, half the percentage as WINUSB keeps it; 0: 100 percent (record 0003, section 6.2)
p_opts          dd 0            ; the switches of the table (optab), WINUSB's OPT_ bits (record 0003, section 6.3)
p_opts2         dd 0            ; the switches of the second table (optab2), WINUSB's OPT2_ bits (record 0034, section 6)
p_own           dd SW_IRQ       ; this repository's own switches, SW_ bits (record 0002, section 4.22)
p_api_lin       dd 0            ; the interface's request block and kept answer (rdcucall.inc, api_req), linear (record 0007)
p_hcsw_lin      dd 0            ; the block of the controllers left (rdcuinit.inc, hcsw), linear (record 0008, section 10.5)
p_irq_lin       dd 0            ; stage 4's block (rdcuirqs.inc, irq_blk), linear; read only with SW_IRQ (record 0004, section 14.9)
p_boot_disk     dd 0            ; mode 2's: 0 here (design record 0017, section 10.3)
p_ptr_lin       dd 0            ; record 0049, section 3: reuses the mode 2 boot wait slot
p_hand_lin      dd 0            ; the hand-over's block (rdcuinit.inc, hand), linear (record 0017, section 10.5)
p_params_magic  dd RDCU_PARAMS_MAGIC            ; 'RDP2': the parameters' mark (rdcutest.h, RDCU_PARAMS_MAGIC; record 0035, section 5)
p_set_lin       dd 0            ; RDCUSND.VOL's text in settbuf, linear (filled by rdcu_sett_load)
p_set_len       dd 0            ; its bytes read, at most SETT_MAX (record 0035, section 5)
p_set_path_lin  dd 0            ; its path, zero-terminated, linear
p_ser_area_lin  dd 0            ; serial port blocks and rings, if DOS serves them
p_req_ser_lin   dd 0            ; the INT 14h worker request slot
p_ini_lin       dd 0            ; INIT settings block (rdcuini2.inc)
p_ini_len       dd 0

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

; ---------------------------------------------------------------------------
%if RDCU_API_V09
%include "rdcublt.inc"
%endif
rdcu_driver_path:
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
        ret

rdcu_core_path:
        ; directory part of the path
        mov di, 0
        mov bx, 0
.d:     mov al, [pathbuf+di]
        test al, al
        jz .de
        cmp al, ':'
        je .sep
        cmp al, '\'
        jne .dn
.sep:
        lea bx, [di+1]
.dn:    inc di
        jmp .d
.de:    ; core path in pathbuf, vxd path in CB
        push es
        push cs
        pop es
        mov si, corename
        lea di, [pathbuf+bx]
        push bx
.c1:    lodsb
        stosb
        test al, al
        jnz .c1
        pop bx
        pop es
        ret

ser_first db 1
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
        mov bx, 5733h                   ; WINAUDIO's V86 monitor: a WINDRV driver asks
        int 67h
        mov [vcpi_ver], bx
        test ah, ah
        jnz .no
        clc
        ret
.no:    stc
        ret

; XMS allocation (like function 09h: DX = KB -> AX = 1, DX = handle), placed so that the
; largest free block still starts below 16 MB. Windows 3.0's 386 enhanced mode takes the
; largest free block and uses only its pages below 16 MB: it stops at its logo where that
; block starts above 16 MB. The XMS driver gives the lowest free block that fits.
;  1. At the top of the largest free block: a filler of the rest of it, allocated first and
;     freed after. With one free block, the usual case, that block keeps its start, and
;     our block is above 16 MB where the machine has that much, which leaves the memory
;     below to Windows 3.x standard mode and other 286 DOS extenders.
;  2. Where the largest free block then starts above 16 MB (free memory in pieces): above
;     16 MB behind a filler up to 16 MB, which keeps the low piece whole.
;  3. Where that fares no better, 1 again.
; Sizes are 32-bit where the driver is XMS 3.0 (functions 88h and 89h: 08h and 09h end at
; 64 MB). Where a step fails, the plain allocation is made. A block taken for a moment that
; cannot be unlocked or freed fails the allocation, and every later one: the caller's
; second try, without the transfer pool, would leave another block held.
xah_kb          dw 0
xah_fill        dw 0
xah_hi          dw 0
xah_xms3        db 0
xah_bad         db 0
xms_alloc_high:
        push ebx
        push ecx
        mov [xah_kb], dx
        mov byte [xah_xms3], 0
        cmp byte [xah_bad], 0
        jne .zero
        mov ah, 00h                     ; AX: the XMS version, BCD
        call far [xmsentry]
        cmp ax, 0300h
        jb .v2
        call xah_largest_3
        test bl, bl
        jnz .v2
        mov byte [xah_xms3], 1
.v2:    call xah_top_of_largest
        cmp ax, 1
        jne .ret
        cmp byte [xah_bad], 0           ; no further block after one that stayed held
        jne .ret
        call xah_low
        jnc .ret
        call xah_free
        cmp byte [xah_bad], 0
        jne .zero
        call xah_above_16m
        cmp byte [xah_bad], 0
        jne .ret
        cmp ax, 1
        jne .again
        call xah_low
        jnc .ret
        call xah_free
        cmp byte [xah_bad], 0
        jne .zero
.again: call xah_top_of_largest
.ret:   cmp byte [xah_bad], 0
        je .out
        cmp ax, 1
        jne .zero
        call xah_free
.zero:  xor ax, ax
.out:   pop ecx
        pop ebx
        ret

xah_largest_3:
        xor eax, eax
        mov bl, 0
        mov ah, 88h                     ; EAX: the largest free block, KB
        call far [xmsentry]
        ret

xah_largest:                            ; EAX: the largest free block, KB
        cmp byte [xah_xms3], 0
        jne xah_largest_3
        mov ah, 08h
        call far [xmsentry]
        movzx eax, ax
        ret

xah_get:                                ; EDX KB -> AX = 1, DX = handle
        mov ah, 89h
        cmp byte [xah_xms3], 0
        jne .call
        mov ah, 09h
.call:  call far [xmsentry]
        ret

; The block of handle DX given back, or unlocked: xah_bad set where that fails.
xah_free:
        mov ah, 0Ah
        jmp short xah_back
xah_unlock:
        mov ah, 0Dh
xah_back:
        call far [xmsentry]
        cmp ax, 1
        je .x
        mov byte [xah_bad], 1
.x:     ret

xah_plain:
        mov dx, [xah_kb]
        mov ah, 09h
        call far [xmsentry]
        ret

; Our block behind the filler whose handle is xah_fill, which then goes again.
xah_behind_filler:
        call xah_plain
        push ax
        push dx
        mov dx, [xah_fill]
        call xah_free
        pop dx
        pop ax
        cmp ax, 1
        je .out                         ; else no room beside the filler
        cmp byte [xah_bad], 0           ; not after a filler that stayed held
        jne .out
        jmp xah_plain
.out:   ret

xah_top_of_largest:
        call xah_largest
        movzx ecx, word [xah_kb]
        cmp eax, ecx
        jbe xah_plain                   ; no room beside it: it goes where it fits
        sub eax, ecx
        mov edx, eax
        call xah_get
        cmp ax, 1
        jne xah_plain
        mov [xah_fill], dx
        jmp xah_behind_filler

; The plain place is below 16 MB: a filler from there to 16 MB pushes ours above it.
xah_above_16m:
        call xah_plain
        cmp ax, 1
        jne .ret
        push dx
        mov ah, 0Ch
        call far [xmsentry]             ; DX:BX the physical address
        pop cx                          ; CX = handle
        cmp ax, 1
        jne .keep
        push dx
        push bx
        mov dx, cx
        call xah_unlock
        pop bx
        pop dx
        cmp dx, 0100h
        jae .keep                       ; above 16 MB already
        mov ax, 0100h                   ; KB from there to 16 MB
        sub ax, dx
        shl ax, 6                       ; 64 KB units -> KB
        shr bx, 10
        sub ax, bx
        mov [xah_fill], ax
        mov dx, cx
        call xah_free
        cmp byte [xah_bad], 0
        jne .none
        mov dx, [xah_fill]
        mov ah, 09h
        call far [xmsentry]
        cmp ax, 1
        jne xah_plain
        mov [xah_fill], dx
        jmp xah_behind_filler
.keep:  mov dx, cx
        mov ax, 1
.ret:   ret
.none:  xor ax, ax
        ret

; CF set: the largest free block starts above 16 MB. It is taken for a moment and asked
; its address; clear where that cannot be asked. AX and DX kept.
xah_low:
        push ax
        push dx
        mov word [xah_hi], 0
        call xah_largest
        test eax, eax
        jz .x
        mov edx, eax
        call xah_get
        cmp ax, 1
        jne .x
        push dx
        mov ah, 0Ch
        call far [xmsentry]
        pop cx                          ; CX = handle
        cmp ax, 1
        jne .free
        mov [xah_hi], dx
        mov dx, cx
        call xah_unlock
.free:  mov dx, cx
        call xah_free
.x:     pop dx
        pop ax
        cmp word [xah_hi], 0100h        ; CF set below it
        cmc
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
; UMBs). Then the 4 KB of mbrbuf (inside the image, used only after the core started)
; serve, in pieces of 4 KB.
ibuf            dw initbuf
ichunk          dw 4000h
init_room:
        ; The init buffer's 4000h bytes must end inside the driver's 64K segment: DOS's read
        ; and the XMS moves wrap past offset FFFFh onto the driver's first bytes (the header,
        ; xmsentry) when initbuf is above C000h. Then the 4K buffer inside the image serves.
        mov ax, initbuf
        neg ax                          ; the bytes from initbuf to the end of the segment
        cmp ax, 4000h
        jae .seg
        mov word [ibuf], mbrbuf
        mov word [ichunk], 1000h
        ret
.seg:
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
        jbe .x                          ; not given (DOS 4, DEVLOAD): the memory is there
        sub eax, edx
        cmp eax, 4000h + 16
        jae .x
        mov word [ibuf], mbrbuf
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
        rep stosb
        pop es
        ret

; buffer far pointer for XMS moves
bufptr: mov esi, cs
        shl esi, 16
        mov si, [ibuf]
        ret

CORE_POOL       equ 3840 * 1024             ; the pool's default, from the host model of the allocations; /POOL:n sets it (design record 0037, step 3; record 0002, section 4.26; design record 0042, section 3.3)


; Reserve and lock the core window, with the optional tail in the 0.9 build.
%macro CORE_EMB_ALLOC 0
        ; EMB: tables (16K) + image + pool + the core window's second page table (4K, design
        ; record 0042, section 3.3) + 4K alignment slack
        mov eax, [imgtotal]
        add eax, 4000h + 0FFFh
        and eax, 0FFFFF000h
        mov [coresize], eax             ; the linear span; the block is less by the holes
        sub eax, [holes]
        mov [win_bytes], eax
        add eax, [rdcu_pool]            ; the pool: CORE_POOL, or /POOL:n (rdcuinit.inc)
%if RDCU_API_V09
        ; The base image and pool already passed rdcu_hdr_check.
        mov dword [xfer_reserved], 0
        test word [p_own], SW_NOXFER    ; /NOXFER: no buffers for programs' transfers
        jnz .base_emb
        mov ecx, eax                    ; the window is held to the linear span
        add ecx, [holes]
        add ecx, [rdcu_xferpool]
        cmp ecx, CORE_WINDOW
        jbe .emb_with_tail
        call ini_xfer_default
        jc .base_emb
        mov ecx, eax
        add ecx, [holes]
        add ecx, [rdcu_xferpool]
        cmp ecx, CORE_WINDOW
        ja .base_emb
.emb_with_tail:
        mov ecx, [rdcu_xferpool]
        mov [xfer_reserved], ecx
        add eax, ecx
.base_emb:
%endif
        add eax, 2000h                  ; the second page table, and the alignment's slack
        shr eax, 10
        mov [emb_kb], ax
        mov dx, ax
        call xms_alloc_high
%if RDCU_API_V09
        cmp ax, 1
        je .emb_allocated
        cmp byte [ini_rows+RDCU_INI_DOSXFERPOOLKB_ID*INI_ROW_SIZE+INI_SOURCE], RDCU_INI_FILE
        je .noemb
        cmp byte [ini_rows+RDCU_INI_DOSPOOLKB_ID*INI_ROW_SIZE+INI_SOURCE], RDCU_INI_FILE
        je .noemb
.emb_base_retry:
        mov edx, [xfer_reserved]
        test edx, edx
        jz .noemb
        shr edx, 10
        mov ax, [emb_kb]
        sub ax, dx
        mov [emb_kb], ax
        mov dx, ax
        mov dword [xfer_reserved], 0
        call xms_alloc_high
.emb_allocated:
%endif
        cmp ax, 1
        jne .noemb
        mov [emb_handle], dx
        mov ah, 0Ch
        call far [xmsentry]
        cmp ax, 1
        jne .emb_free
        mov [emb_phys], bx
        mov [emb_phys+2], dx
        mov eax, [emb_phys]
        add eax, 0FFFh
        and eax, 0FFFFF000h
%if RDCU_API_V09
        cmp dword [xfer_reserved], 0
        je .emb_address
        cmp eax, [emb_phys]
        jb .emb_unlock
        mov ecx, eax
        add ecx, [win_bytes]
        jc .emb_unlock
        add ecx, [rdcu_pool]
        jc .emb_unlock
        add ecx, [xfer_reserved]
        jc .emb_unlock
        add ecx, 1000h
        jnc .emb_address
.emb_unlock:
        mov dx, [emb_handle]
        mov ah, 0Dh
        call far [xmsentry]
        cmp ax, 1
        jne .noemb
%endif
.emb_free:
%if RDCU_API_V09
        cmp dword [xfer_reserved], 0
        jne .free_handle
%endif
        ; Keep the ordinary failure cleanup for explicit switches.
        cmp byte [ini_rows+RDCU_INI_DOSPOOLKB_ID*INI_ROW_SIZE+INI_SOURCE], RDCU_INI_FILE
        jne .noemb
.free_handle:
        mov dx, [emb_handle]
        mov ah, 0Ah
        call far [xmsentry]
        cmp ax, 1
        jne .noemb
        mov word [emb_handle], 0
%if RDCU_API_V09
        cmp byte [ini_rows+RDCU_INI_DOSXFERPOOLKB_ID*INI_ROW_SIZE+INI_SOURCE], RDCU_INI_FILE
        je .noemb
        cmp byte [ini_rows+RDCU_INI_DOSPOOLKB_ID*INI_ROW_SIZE+INI_SOURCE], RDCU_INI_FILE
        je .noemb
        cmp dword [xfer_reserved], 0
        jne .emb_base_retry
%endif
        jmp .noemb
.emb_address:
        mov [pd_phys], eax
        sub eax, [emb_phys]
        mov [emb_off], eax
%endmacro

core_emb_alloc:
        CORE_EMB_ALLOC
        clc
        ret
.noemb: stc
        ret

; CF set: page AX from 80000000h lies in a hole (SI is used)
rdcu_in_hole:
        mov si, hole_tab
.l:     cmp si, [hole_end]
        jae .no
        cmp ax, [si]
        jb .no                          ; ascending: none further on holds it
        cmp ax, [si+2]
        jb .x                           ; (CF set)
        add si, 4
        jmp .l
.no:    clc
.x:     ret

; What this load leaves out, from the image's list of ranges (design record
; 0055, sections 6.2 and 6.7): Thunderbolt and USB4 (part 1) where they are
; left out and no PCI Express hot plug is asked for, which that part serves
; too, sound and MIDI (part 2) under /NOSND, the cameras (part 3) under
; /NOCAM, the serial part (part 4) under /NOSER and the NVMe part (part 5)
; without /NVME. DS:ibuf
; holds the header and the list, whose form is the build's check
; (scripts\check-parts.py): whole pages, ascending, above the entry's page and
; below 4 MB, which the second page table counts on; a list that is not so
; leaves nothing out. The table holds every
; entry the list has. Run once: the sums and the table start empty.
rdcu_holes:
        mov word [hole_end], hole_tab
        mov dword [hole_bits], 0
        push ebp
        xor ebp, ebp                    ; the parts to leave out, as p_own's bits
        test byte [p_opts2], OPT2_NVME
        jnz .tb
        mov ebp, SW_NVOUT
.tb:
        mov al, [p_opts2]
        and al, OPT2_NOTB | OPT2_PCIHP
        cmp al, OPT2_NOTB
        jne .ser
        or bp, SW_TBOUT
.ser:   test byte [p_own], SW_NOSER
        jz .snd
        or bp, SW_SEROUT
.snd:   test byte [p_own], SW_NOSND
        jz .cam
        or bp, SW_SNDOUT
.cam:   test byte [p_own], SW_NOCAM
        jz .any
        or bp, SW_CAMOUT
.any:   test ebp, ebp
        jz .x
        mov bx, [ibuf]
        mov di, hole_tab
        mov cx, HOLE_MAX
.e:     mov al, [bx+128+8]              ; the part, 1 to 5; the bits of p_own of
        mov esi, SW_NVOUT               ; parts 1 to 4 follow one another from
        cmp al, 5                       ; SW_TBOUT
        je .bit
        dec al
        cmp al, 3
        ja .n
        push cx
        mov cl, al
        mov esi, SW_TBOUT
        shl esi, cl
        pop cx
.bit:   test ebp, esi
        jz .n
        mov eax, [bx+128]               ; whole pages of 80000000h's window, both
        and eax, 0FF000FFFh
        cmp eax, 80000000h
        jne .bad
        mov eax, [bx+128+4]
        and eax, 0FF000FFFh
        cmp eax, 80000000h
        jne .bad
        mov ax, [bx+128+1]              ; the start's and the end's page from 80000000h
        mov dx, [bx+128+5]
        shr ax, 4
        shr dx, 4
        cmp dx, ax
        je .n                           ; nothing of the part there
        jb .bad
        cmp ax, 4                       ; the entry's page
        jbe .bad
        cmp dx, 400h                    ; 4 MB
        ja .bad
        cmp di, hole_tab
        je .take
        cmp ax, [di-2]                  ; ascending
        jb .bad
.take:  or [hole_bits], esi
        mov [di], ax
        mov [di+2], dx
        add di, 4
        sub dx, ax
        movzx edx, dx
        shl edx, 12
        add [holes], edx
        ; of them the bytes the file holds, by its length: a range of a part's
        ; data may run past the end of the file
        mov eax, [filesize]
        add eax, 80004000h              ; the file's end, linear
        sub eax, [bx+128]
        jbe .n                          ; the range begins past it
        cmp eax, edx
        jbe .in
        mov eax, edx
.in:    add [holes_file], eax
.n:     add bx, 16
        dec cx
        jnz near .e
        mov [hole_end], di
.x:     pop ebp
        ret
.bad:   pop ebp
        xor eax, eax                    ; the table still ends where it began
        mov [hole_bits], eax
        mov [holes], eax
        mov [holes_file], eax
        ret

load_core:
        call init_room
%ifdef RDCU_TEST_TRANSFER
        push si
        mov si, init_4k_log
        cmp word [ichunk], 1000h
        je .room
        mov si, init_16k_log
.room:  call e9_str
        pop si
%endif
        mov dx, pathbuf
        mov ax, 3D00h
        int 21h
        jnc .opened
        call psp_path
        jc .nofile
        mov dx, pathbuf
        mov ax, 3D00h
        int 21h
        jc .nofile
.opened:
        mov [fhandle], ax
        mov bx, ax
        mov ah, 3Fh
        mov cx, 128 + HOLE_LIST         ; the header and the list of ranges after it
        mov dx, [ibuf]
        int 21h
        jc .nofile
        cmp ax, 128 + HOLE_LIST
        jne .bad
        mov bx, [ibuf]
        cmp dword [bx], 49434452h               ; 'RDCI'
        jne .bad
        cmp dword [bx+4], 80004000h
        jne .bad
        mov eax, [bx+8]
        sub eax, 80004000h
        mov [filesize], eax
        mov eax, [bx+12]
        sub eax, 80004000h
        mov [imgtotal], eax
        mov eax, [bx+32]
        mov [img_stack], eax
        cmp dword [bx+36], RDCU_NENT
        jne .bad
        call rdcu_hdr_sane              ; the header's addresses (rdculd.inc; record 0002, section 4.38)
        jc .bad
        call ini_pool_auto              ; a smaller pool where the parts left out allow it
        call rdcu_hdr_check             ; the contract's version, the core window (rdcuinit.inc; record 0002, section 4.14)
        jc rdcu_hdr_bad
        lea si, [bx+16]                 ; +16..+28: the entries
        mov di, img_entry
        mov cx, RDCU_NENT
.cf:    mov eax, [si]
        mov [di], eax
        add si, 4
        add di, 4
        loop .cf
        call rdcu_holes                 ; what this load leaves out, before the block is taken
        call ini_pool_alloc
        jc .noemb
        ; image: rewind and copy the file in 16K chunks to EMB offset 4000h
        mov bx, [fhandle]
        mov ax, 4200h
        xor cx, cx
        xor dx, dx
        int 21h
        mov edi, [emb_off]
        add edi, 4000h
        mov word [ld_page], 4           ; the file begins at the image's page 4
        mov eax, [filesize]             ; each read held to the header's length
        mov [ld_left], eax              ; (rdculd.inc, rdcu_rd_check; record 0002, section 4.38)
.rd:    mov bx, [fhandle]
        mov ah, 3Fh
        mov cx, [ichunk]
        mov dx, [ibuf]
        int 21h
        jc .nofile
        call rdcu_rd_check              ; a file shorter or longer than its header says is refused
        jc .bad                         ; (record 0002, section 4.38)
        test ax, ax
        jz .eof
        mov [ld_n], ax
        mov word [ld_k], 0
        ; a page at a time: the pieces read are whole pages but the last, and the
        ; file's first byte is at a page, so that a page is all in or all out
.pc:    mov ax, [ld_n]
        sub ax, [ld_k]
        jbe .rd
        cmp ax, 1000h
        jbe .pl
        mov ax, 1000h
.pl:    movzx ecx, ax
        mov ax, [ld_page]
        inc word [ld_page]
        call rdcu_in_hole
        jc .ps
        push ecx
        inc cx
        and cl, 0FEh
        push edi
        push ecx
        call bufptr
        add si, [ld_k]
        call xms_to_emb
        pop ecx
        pop edi
        jc .pf
        add edi, ecx
        pop ecx
.ps:    add [ld_k], cx
        jmp .pc
.pf:    pop ecx
        jmp .noemb
.eof:   call close_core
        ; zero bss and stack
        mov bx, [ichunk]
        call clrbuf
        mov edi, [emb_off]
        add edi, 4000h
        add edi, [filesize]
        sub edi, [holes_file]
        and edi, 0FFFFFFFEh
        mov edx, [emb_off]
        add edx, 4000h
        add edx, [imgtotal]
        sub edx, [holes]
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
        add edi, ecx
        jmp .z
.zd:    mov eax, [pd_phys]
        ; pool parameters (core window linear / physical)
        mov eax, [coresize]
        add eax, 80000000h
        mov [p_pool_lin], eax
        mov eax, [pd_phys]
        add eax, [win_bytes]
        mov [p_pool_phys], eax
        mov eax, [rdcu_pool]
        mov [p_pool_size], eax
        clc
        ret
.nofile:
        call close_core
        mov dx, msg_nofile
        call print
        mov si, pathbuf
        call printz
        mov dx, msg_crlf
        call print
        stc
        ret
.bad:   call close_core
        mov dx, msg_badfile
        call print
        stc
        ret
.noemb: call close_core
        mov dx, msg_noemb
        call print
        stc
        ret

; DEVLOAD and other loaders may give the driver name without its directory: look for the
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
; close the core file if it is open (a TSR must not keep handles of its own)
close_core:
        cmp word [fhandle], 0FFFFh
        je .r
        push ax
        push bx
        mov bx, [fhandle]
        mov ah, 3Eh
        int 21h
        mov word [fhandle], 0FFFFh
        pop bx
        pop ax
.r:     ret

; print the zero-terminated string at CS:SI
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
        add edx, [rdcu_pool]
%if RDCU_API_V09
        add edx, [xfer_reserved]
%endif
        shr edx, 12
        cmp edx, 1024
        jbe .wl
        mov edx, 1024
.wl:    mov cx, dx
        ; a page in a hole is not present; every other takes the block's next
        mov ebp, eax
        xor ax, ax
.w:     xor ebx, ebx
        call rdcu_in_hole
        jc .wh
        mov ebx, ebp
        or ebx, 3
        add ebp, 1000h
.wh:    mov [di], ebx
        inc ax
        add di, 4
        loop .w
        mov edi, [emb_off]
        add edi, 2000h
        mov ecx, 4096
        call bufptr
        call xms_to_emb
        jc .fail
        ; the core window's second page table (design record 0042, section 3.3): the pages
        ; past its first 4 MB, from 80400000h, the block's from pd_phys + 400000h on; the
        ; table itself after the pool and any generic reservation, outside the window, so that the image's link address,
        ; the MMIO table at 3000h and every address of the pool stay as they were with one
        ; table; empty where the image and its pool fit the first 4 MB. rdcu_hdr_check has
        ; held them to CORE_WINDOW, 8 MB, so the count is 1,024 at most.
        mov bx, 4096
        call clrbuf
        mov edx, [coresize]
        add edx, [rdcu_pool]
%if RDCU_API_V09
        add edx, [xfer_reserved]
%endif
        shr edx, 12
        sub edx, 1024
        jbe .w2d
        cmp edx, 1024
        jbe .w2l
        mov edx, 1024
.w2l:   mov eax, [pd_phys]
        add eax, 400000h
        sub eax, [holes]                ; the image, holes and all, lies below 4 MB
        mov di, [ibuf]
        mov cx, dx
.w2:    mov ebx, eax
        or ebx, 3
        mov [di], ebx
        add eax, 1000h
        add di, 4
        loop .w2
.w2d:   mov edi, [emb_off]
        add edi, [win_bytes]
        add edi, [rdcu_pool]
%if RDCU_API_V09
        add edi, [xfer_reserved]
%endif
        mov ecx, 4096
        call bufptr
        call xms_to_emb
        jc .fail
        ; MMIO page table: empty
        mov bx, 4096
        call clrbuf
        mov edi, [emb_off]
        add edi, 3000h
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
        mov eax, [pd_phys]              ; 80400000h: the second table, after the pool and reservation
        add eax, [win_bytes]
        add eax, [rdcu_pool]
%if RDCU_API_V09
        add eax, [xfer_reserved]
%endif
        add eax, 3
        mov [bx+513*4], eax
        mov eax, [pd_phys]
        add eax, 3003h
        mov [bx+768*4], eax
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

%include "rdcuinit.inc"
%include "rdcustg.inc"
; The staging tail can cover code near init_break. Finish from
; above the reserved range without returning into that code.
init_success:
        mov word [es:bx+3], 0100h
init_ret:
        jmp wcb_place

%include "rdcublki.inc"
%include "rdcu386.inc"
%define WCB_INIT_PART
%include "rdcuwcb.inc"                  ; the bridge's INIT part and the sound helpers
%define RDCU_KBC_COPY_PART
%include "rdcukbc.inc"                   ; the keyboard controller check's copy from above 1 MB
%undef RDCU_KBC_COPY_PART

        rdcu_indos_code                ; outside the settings workspace, which is full

%ifdef RDCU_TEST_PAD
                times RDCU_TEST_PAD db 0        ; host check only: pushes initbuf above C000h (tests/dos-host/initroom.py)
%endif
        align 16
; Setup uses mbrbuf before the settings read. The image consumes the settings
; before the BIOS disk scan uses mbrbuf again. The templates stay outside the
; shared span, and the CODE backup must survive setup's writes to mbrbuf.
; 1,264: the settings diagnostics in the shared span need 1,249 (rdcuinit.inc, INI_DIAGS_OFF
; and the console text past it), and each byte less is one more for the code of the workspace
SETT_MBR_SHARE  equ 1264
settbuf:
        rdcu_ini_workspace
parse_cmdline:
        ; The switches this routine compares by code, one a line for the settings check
        ; (scripts/check-settings.py, roadmap task 0.5); those of optab are read from the table.
        ; switch: /SPEED:n
        ; switch: /XHCITO:n
        ; switch: /NORTCCHK
        ; switch: /POLL
        ; switch: /NORTC
        ; switch: /MULTITT
        ; switch: /Q
        ; switch: /NOINI
        ; switch: /NOSER
        ; switch: /BOTID:n
        ; switch: /COM:n
        ; switch: /XPALIGN:n
        ; switch: /XDBREAD:n
        ; ES:SI points to option text (without the driver path).
        ; options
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
        mov bx, si                     ; the untruncated option for /XHCITO:n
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
        cmp byte [ini_phase], INI_SCAN
        jne .normal
        cmp word [tok], 'Q'
        jne .scan_noini
        mov byte [quiet], 1
.scan_noini:
        cmp dword [tok], 'NOIN'
        jne .o
        cmp word [tok+4], 'I'
        jne .o
        mov byte [ini_skip], 1
        jmp .o
.normal:
        cmp dword [tok], 'SPEE'         ; /SPEED:n  pointer speed, 25..400 percent
        jne .nspd
        cmp word [tok+4], 'D:'
        jne .nspd
        cmp byte [ini_pass], 2
        jne .o
        push si
        mov si, tok+6
        xor eax, eax                    ; the upper half zero for the mark below
.sd:    movzx dx, byte [si]
        sub dl, '0'
        cmp dl, 9
        ja .se
        imul ax, ax, 10
        add ax, dx
        inc si
        cmp ax, 1000
        jb .sd
.se:    cmp si, tok+6
        je .snone                       ; no number: passed over, as /POOL: is
        cmp ax, RDCU_INI_DOSPOINTERSPEED_MIN
        jae .s1
        mov al, RDCU_INI_DOSPOINTERSPEED_MIN    ; AH is 0 below it
.s1:    cmp ax, RDCU_INI_DOSPOINTERSPEED_MAX
        jbe .s2
        mov ax, RDCU_INI_DOSPOINTERSPEED_MAX
.s2:    shr ax, 1
        mov [p_mspeed], al
        add ax, ax
        ini_mark RDCU_INI_DOSPOINTERSPEED_ID, eax
.snone: pop si
        jmp .o
.nspd:
        cmp dword [tok], 'XHCI'
        jne .nto
        cmp word [tok+4], 'TO'
        jne .nto
        cmp byte [tok+6], ':'
        jne .nto
        cmp byte [ini_pass], 2
        jne .o
        add bx, 7
        cmp bx, si
        je .o
        xor ax, ax
.tod:   movzx dx, byte [es:bx]
        sub dl, '0'
        cmp dl, 9
        ja .o
        cmp ax, RDCU_INI_XHCICOMMANDTIMEOUTMS_MAX / 10 ; keep the multiply and add below 65536
        ja .tohigh
        imul ax, ax, 10
        add ax, dx
        jmp .tonext
.tohigh:
        mov ax, 0FFFFh
.tonext:
        inc bx
        cmp bx, si
        jne .tod
        cmp ax, RDCU_INI_XHCICOMMANDTIMEOUTMS_MIN
        jb .todef
        cmp ax, RDCU_INI_XHCICOMMANDTIMEOUTMS_MAX
        jbe .toset
.todef: mov ax, 0FFFFh                 ; out of range: use the core's default
.toset: mov [p_mspeed+2], ax
        movzx eax, ax
        cmp ax, 0FFFFh
        jne .toeffective
        mov eax, RDCU_INI_XHCICOMMANDTIMEOUTMS_DEFAULT
.toeffective:
        ini_mark RDCU_INI_XHCICOMMANDTIMEOUTMS_ID, eax
        jmp .o
.nto:
        cmp dword [tok], 'NORT'         ; /NORTCCHK: the real-time clock's
        jne .nrcc                       ; cross-check off (record 0002, section 4.22)
        cmp dword [tok+4], 'CCHK'
        jne .nrcc
        cmp byte [tok+8], 0
        jne .nrcc
        cmp byte [ini_pass], 2
        jne .o
        or dword [p_own], SW_NORTCCHK
        ini_mark RDCU_INI_DOSNORTCCHECK_ID
        jmp .o
.nrcc:
        ; /NORTC: no extra polls on the real-time clock. It takes back the file's
        ; /RTC; this line's own /RTC, read after this (rdcu_switches), sets it again
        cmp dword [tok], 'NORT'
        jne .nnr
        cmp word [tok+4], 'C'
        jne .nnr
        cmp byte [ini_pass], 2
        jne .o
        or dword [p_own], SW_NORTC
        cmp byte [ini_phase], INI_REAL
        jne .o
        mov byte [fp_want], 0
        mov byte [rtc_cond], 0
        xor eax, eax
        ini_mark RDCU_INI_DOSRTC_ID, eax
        jmp .o
        ; /POLL: no interrupt is taken. From this line it wins over /IRQ, which
        ; rdcu_switches reads after this; from the file (ini_phase 0) a /IRQ of
        ; the line wins over it
.nnr:   cmp dword [tok], 'POLL'
        jne .npol
        cmp byte [tok+4], 0
        jne .npol
        cmp byte [ini_pass], 2
        jne .o
        and dword [p_own], ~SW_IRQ
        xor eax, eax
        ini_mark RDCU_INI_USEINTERRUPTS_ID, eax
        cmp byte [ini_phase], INI_REAL
        jne .o
        or dword [p_own], SW_POLL
        jmp .o
.npol:
        cmp dword [tok], 'MULT'         ; /MULTITT: RdcUsbHubMultiTt 1, a high-speed
        jne .nmtt                       ; hub with a TT per port in its multiple-TT
        cmp dword [tok+4], 'ITT'        ; setting (record 0002, section 4.33); the
        jne .nmtt                       ; dword holds the token's ending zero
        cmp byte [ini_pass], 2
        jne .o
        or dword [p_own], SW_MULTITT
        ini_mark RDCU_INI_HUBMULTITT_ID
        jmp .o
.nmtt:
        cmp dword [tok], 'BOTI'         ; /BOTID:vvvv:pppp: RdcUsbDosBotDrive,
        jne .nbot                       ; two hex numbers of four digits; any
        cmp word [tok+4], 'D:'          ; other form passes the switch over
        jne .nbot
        cmp byte [ini_pass], 2
        jne .o
        mov di, tok+6
        xor edx, edx
        mov cx, 8
.bdig:  mov al, [di]
        inc di
        sub al, '0'
        cmp al, 9
        jbe .bval
        sub al, 'A' - '0'
        cmp al, 5
        ja .o
        add al, 10
.bval:  shl edx, 4
        movzx eax, al
        or edx, eax
        cmp cx, 5                       ; the colon after the vendor
        jne .bnext
        cmp byte [di], ':'
        jne .o
        inc di
.bnext: loop .bdig
        cmp byte [di], 0
        jne .o
        mov eax, edx
        ini_mark RDCU_INI_DOSBOTDRIVE_ID, eax
        jmp .o
.nbot:
        cmp word [tok], 'Q'             ; /Q: quiet, only errors on the screen
        jne .nq
        cmp byte [ini_pass], 1
        jne .o
        mov byte [quiet], 1
        ini_mark RDCU_INI_DOSQUIET_ID
        jmp .o
.nq:    cmp dword [tok], 'NOSE'
        jne .nos
        cmp word [tok+4], 'R'
        jne .nos
        cmp byte [ini_pass], 1         ; before the block: the serial part is left out of it
        jne .o
        or dword [p_own], SW_NOSER
        ini_mark RDCU_INI_DOSNOSERIAL_ID
        jmp .o
.nos:   cmp dword [tok], 'COM:'
        jne .nxc
        cmp byte [ini_pass], 2
        jne .o
        cmp byte [tok+5], 0
        jne .o
        mov al, [tok+4]
        sub al, '0' + RDCU_INI_DOSCOMBASE_MIN
        cmp al, RDCU_INI_DOSCOMBASE_MAX - RDCU_INI_DOSCOMBASE_MIN
        ja .o
        add al, RDCU_INI_DOSCOMBASE_MIN
        mov [ser_first], al
        movzx eax, al
        ini_mark RDCU_INI_DOSCOMBASE_ID, eax
.xno:   jmp .o
        ; /XPALIGN:n and /XDBREAD:n: rdc-usb-core's RdcUsbXhciPacketAlign and
        ; RdcUsbXhciDoorbellReadback (its record 0121, sections 8 and 9; design record
        ; 0050). The core judges the value, as the usb-windows fill leaves it to: any
        ; decimal value of up to 32 bits goes to it as written, read from the
        ; untruncated option. No digit, another character in the option or a value
        ; past 32 bits passes the switch over; the last one given wins. The file
        ; gives these keys to the image alone (they have no switch text), so only
        ; the real line reaches here. Pass 1's mark is replaced by the image's rows
        ; at pass 2's emit (rdcuini3.c), and pass 2's real line marks them again.
.nxc:   mov eax, [tok]
        mov edx, [tok+4]
        mov di, ini_rows + RDCU_INI_XHCIPACKETALIGN_ID * INI_ROW_SIZE
        cmp eax, 'XPAL'
        jne .nxd
        cmp edx, 'IGN:'
        je .xval
.nxd:   mov di, ini_rows + RDCU_INI_XHCIDOORBELLREADBACK_ID * INI_ROW_SIZE
        cmp eax, 'XDBR'
        jne .tab
        cmp edx, 'EAD:'
        jne .tab
.xval:  add bx, 8
        xor eax, eax
.xvd:   movzx ecx, byte [es:bx]
        sub cl, '0'
        cmp cl, 9
        ja .xno
        push dword 10
        pop edx
        mul edx
        jc .xno
        add eax, ecx
        jc .xno
        inc bx
        cmp bx, si
        jne .xvd
        mov byte [di+INI_SOURCE], RDCU_INI_SWITCH
        mov [di+rdcu_ini_row.value], eax
        ; and in the switch block, for the image when the settings results are
        ; unavailable and the rows are not handed over (rdcuos.c, rdcu_ini_xhci_rules)
        mov [di+XHCI_SW_OFF], eax
        mov byte [di+XHCI_SW_OFF+4], 1
        jmp .xno
.tab:   mov bx, optab
        mov byte [opt2pass], 0
.t:     mov edx, [bx]
        test edx, edx
        jnz .t1
        cmp byte [opt2pass], 1
        ja .o                           ; in no table: the next switch (rdcuinit.inc reads /R:n)
        mov bx, optab2                  ; the second options word (OPT2_; record 0034, section 6)
        jb .tnext
        mov bx, optab3                  ; this repository's own switches (record 0055)
.tnext: inc byte [opt2pass]
        jmp .t
.t1:    push si
        lea si, [bx+4]
        xor di, di
.cmp:   mov al, [si]
        cmp al, [tok+di]
        jne .ne
        test al, al
        jz .eq
        inc si
        inc di
        jmp .cmp
.eq:    pop si
        call ini_mark_token
        jc .o
        cmp byte [opt2pass], 0
        jne .eq2
        or [p_opts], edx
        jmp .o
.eq2:   cmp byte [opt2pass], 1
        jne .eq3
        or [p_opts2], edx
        jmp .o
.eq3:   or [p_own], edx
        jmp .o
.ne:    pop si
        add bx, 4
.sk:    cmp byte [bx], 0
        je .sk2
        inc bx
        jmp .sk
.sk2:   inc bx
        jmp .t
.done:  ret

tok     times 32 db 0
opt2pass db 0
        ini_mark_routines
; Every table entry must have a generated INIT marking or an explicit exception.
%macro ini_flag 2
    %ifndef RDCU_INI_OPTION_%2
        %error flag switch %2 has no INI key
    %endif
        dd %1
        db %str(%2), 0
%endmacro
; option bit, name (second table: bits of the second options word)
optab2:
        ini_flag OPT2_NOTB, NOTB
        ini_flag OPT2_NOTBPCIE, NOTBPCIE
        ini_flag OPT2_NOTBUSB, NOTBUSB
        ini_flag OPT2_PCIHP, PCIHP
        ini_flag OPT2_NVME, NVME
        ; /NOUAS and /UASBIOS (record 0046, section 9.5): the settings rows are
        ; what is read; the bits are kept for the table's sake
        ini_flag OPT2_NOUAS, NOUAS
        ini_flag OPT2_UASBIOS, UASBIOS
        dd 0
; option bit, name (third table: bits of this repository's own word, p_own)
optab3:
        ini_flag SW_NOSND, NOSND
        ini_flag SW_NOCAM, NOCAM
        ini_flag SW_NOXFER, NOXFER
        ini_flag SW_NOBT, NOBT
        dd 0
; the switches that set a bit of the options (p_opts), WINUSB's names (decided: roadmap question 80)
optab:
        ini_flag OPT_NOHID, NOHID
        ini_flag OPT_NOMSC, NOMSC
        ini_flag OPT_NOKBC, NOKBC
        ini_flag OPT_NOXHCI, NOXHCI
        ini_flag OPT_NOEHCI, NOEHCI
        ini_flag OPT_NOOHCI, NOOHCI
        ini_flag OPT_NOUHCI, NOUHCI
        ini_flag OPT_NOROUTE, NOROUTE
        ini_flag OPT_COM1, COM1
        ini_flag OPT_VERBOSE, V
        ini_flag OPT_DEBUG, D
        ini_flag OPT_SCREEN, S
        dd 0

%unmacro ini_flag 2

%ifdef RDCU_TEST_WSPAD
                times RDCU_TEST_WSPAD db 0      ; host check only: the workspace's limit (tests/dos-host/initroom.py)
%endif
ini_workspace_end:
; INIT's early part (record 0002, section 4.54): code and data that are dead before do_init
; saves the CODE template at s14_code_backup, in the part of settbuf the workspace leaves. The
; save overwrites the end of the part, and later the settings file's read as far as DOS returns
; bytes. Only what runs before that save may
; refer to a label from early_begin to early_end (tests/dos-host/earlyroom.py).
early_begin:
        rdcu_ini_emit_tables                ; read by the settings file's first pass alone
        rdcu_ini_list_buffers               ; likewise
        rdcu_ho_early                       ; the hand-over's policy (rdcuinit.inc)
%include "rdcukbc.inc"                   ; INIT: a PC with no keyboard controller
early_end:
%if RDCU_API_V09
        times SETT_MAX - SETT_MBR_SHARE - ($ - settbuf) db 0
s14_code_backup equ mbrbuf - S14_CODE_BYTES
        times -((mbrbuf - ini_workspace_end < S14_CODE_BYTES) & 1) db 0
%else
        times SETT_MAX - SETT_MBR_SHARE - ($ - settbuf) db 0
%endif
; The INI workspace is dead before the BIOS scan.
bd_save         equ settbuf + 512
; Record 0002, section 4.50: the boot summary's buffer, and the proof lines' (rdcuinit.inc,
; rp_text), in settbuf past bd_save: both are written only after the init entry, which
; consumes RDCUSND.VOL's text there, and the BIOS scan uses only bd_save of it
sum_buf         equ settbuf + 1024
        times -((SETT_MAX - SETT_MBR_SHARE < 1024) & 1) db 0
mbrbuf:
                times -((bd_save + 512 > mbrbuf) & 1) db 0
                times -((sum_buf + SUM_MAX > mbrbuf) & 1) db 0
%if RDCU_API_V09
                times SETT_MBR_SHARE - 512 db 0
                times 512 db 0
%include "rdcuscod.inc"
                times -((mbrbuf - settbuf < S14_CODE_BYTES) & 1) db 0
                times -((settbuf + SETT_MAX > s14_code_template) & 1) db 0
                times 8 * 512 - (SER_RX + SER_TX) - ($ - mbrbuf) db 0
%include "rdcuarwa.inc"
%endif
                times 8 * 512 - ($ - mbrbuf) db 0
        align 16
initbuf:
; Keep a floor of 256 bytes below the segment's end at two ports; the four-port variant is not
; held (record 0002, section 4.50).
%if RDCU_API_V09
%ifndef RDCU_TEST_PAD
%ifndef RDCU_WIN_TRACE                  ; a rig's trace build (tests/dos-host/build-ho19.ps1): the segment's end alone
        times -((initbuf - $$ > 65536 - 256) & (SER_N = 2)) db 0
%endif
%endif
%endif
        times -((initbuf - $$ >= 10000h) & 1) db 0 ; INIT must fit the shell segment
