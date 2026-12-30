; rdcuwin.inc - RDCUDOS.SYS: the controllers handed over when Windows starts in 386
; enhanced mode, and Windows 95, 98 and ME over MS-DOS 7.x and 8.0 (design record
; 0002, section 4.16; roadmap task 3.8, D13), and the gate before every call into
; the image, which stands aside in V86 mode with no VCPI server (section 4.17;
; roadmap question 94).
;
; Written new in rdc-usb-dos; not from WINUSB. Included by rdcures.inc in the
; resident part. DOS calls here are confined to INT 2Fh 1605h, for the boot
; refusal message and to resolve a drive-relative companion image.
;
;   vm_adopt       INT 2Fh D404h: a V86 monitor's VCPI interface taken over
;   rdcu_gate      asked by rdcu_timed before every call and by rdcu_req_run before
;                  a request is handed over; carry set: the call is not made
;   rdcu_req_aside a request the gate refused, answered "not ready" at once
;   rdcu_ho_give   INT 2Fh 1605h: companion media checked, DOS units captured, the gate
;                  closed, the APM hook's stop made
;                  (rdcures.inc, apm_stop_body), PCI dispositions written; the units'
;                  letters given up (cds_sync) only where Windows gets no offer
;   rdcu_ho_take   INT 2Fh 1606h: the APM hook's start, the gate open again
;   rdcu_ho_letters cds_sync at a timer tick, but while an offered letter waits for Windows
;   rdcu_ho_refuse INT 2Fh 1605h: Windows' start refused where DOS started from a
;                  BIOS disk this driver serves (roadmap question 104)

; INT 2Fh AX D404h, from rdcu_int2f: WINAUDIO's V86 monitor starts (or starts again
; after Windows) above this driver, which was loaded in real mode, and hands over its
; VCPI interface: ES:DI the three descriptors, EBX the protected-mode entry. They go
; where DE01h would have put them, so that the next call made in V86 mode switches
; through the monitor. Taken only by the driver that answers D400h. Adapted from
; WINUSB 1.2's src/dos/winstor.asm, its function AL 04h (docs/legal-provenance.md).
; Where another program answers D400h, it is passed on after being taken.
vm_adopt:
        pushf                           ; the flags as the chain is to have them
        push cx
        push si
        push di
        push ds
        push es
        push es
        pop ds
        mov si, di
        push cs
        pop es
        mov di, gdt + SEL_VCPI
        mov cx, 24
        cld
        rep movsb
        pop es
        pop ds
        pop di
        pop si
        pop cx
        mov [cs:vcpi_pmentry], ebx
        push es
        push eax
        xor ax, ax
        mov es, ax
        mov eax, [es:67h*4]
        mov [cs:vm_vec0], eax
        pop eax
        pop es
        mov byte [cs:gate_vcpi], 1
        mov byte [cs:vm_mon], 1
        mov byte [cs:v86_st], 0         ; ask the server again at the next call
        cmp byte [cs:wcb_st], 1
        jne .down
        popf
        xor ax, ax
        iret
.down:  popf
        jmp far [cs:old2f]

ho_on           db 0                    ; Windows has the controllers: 1605h handed them over, until 1606h
ho_pass         db 0                    ; the hand-over's own calls
gate_vcpi       db 0                    ; the VCPI switch is set up: by INIT under a VCPI server, or by a monitor's hand-over
vm_mon          db 0                    ; a V86 monitor handed its VCPI interface over (vm_adopt): 1, then 2
                                        ; once its INT 67h vector was found in V86 mode
vm_vec0         dd 0                    ; INT 67h's vector at the hand-over
aside_owed      db 0                    ; the screen has not said that the driver stands aside
v86_st          db 0                    ; 0 the last call in real mode; 1 V86 mode, VCPI answered; 2 standing aside
%if RDCU_API_V09
v86_owed        db 0                    ; stop native ownership before serving again
gate_vcpi_vec   dd 0                    ; VCPI vector used at INIT
%endif
                align 4
v86_i67         dd 0                    ; INT 67h's vector when v86_st was last set in V86 mode
v86_tick        dw 0                    ; the BIOS tick count's low word then
aside_n         dd 0                    ; calls refused while standing aside
ho_n            dd 0                    ; calls refused while Windows has the controllers
%ifdef RDCU_WB_LINK
wb_gate         db 0                    ; record 0051, section 5.1: 1 the boot gate, 2 the boot group taken (rdcuwbsh.inc)
WB_TA_HOOK      equ 0                   ; rdcutest.h's RDCU_TA_HOOK and RDCU_TA_I13
WB_TA_I13       equ 3
WB_TA_BACK      equ 24                  ; RDCU_TA_WB_BACK, with RDCU_TA_NEWSTOP above it or not

; Record 0051, section 5.1: the boot gate, asked by rdcu_gate while Windows has the
; controllers and the hand-over's own calls are not being made. CF clear admits the
; call: while the boot group is offered (wb_gate 1), the timer's polls and an INT 13h
; transfer in real mode, the resident service of the matched disks; once the VxD took the
; group, and while it is taken back (2), the take-back's own calls alone, so that no tick
; polls a controller before the image has read whose it is; nothing where Windows has the controllers by the hand-over (0).
; Every register kept.
wb_admit:
        cmp eax, RDCU_E_TIMER
        jne .no
        cmp byte [cs:wb_gate], 2
        je .taken
        cmp byte [cs:wb_gate], 1
        jne .no
        cmp ebx, WB_TA_HOOK
        je .yes
        cmp ebx, WB_TA_I13
        jne .no
        push ax
        smsw ax
        test al, 1
        pop ax
        jnz .no
.yes:   clc
        ret
.taken: cmp bl, WB_TA_BACK
        je .yes
.no:    stc
        ret
%endif

; CF set: no call into the image now. Preserves every register.
rdcu_gate:
        cmp byte [cs:rst_on], 0         ; stopped for a restart (rdcures.inc, rdcu_rst_stop)
        je .ho
        cmp byte [cs:ho_pass], 0
        jne .ho
        call rdcu_rst_gate
        jnc .ho
        ret
.ho:    cmp byte [cs:ho_on], 0
        je .mode
        cmp byte [cs:ho_pass], 0
        jne .mode
%ifdef RDCU_WB_LINK
        call wb_admit                   ; record 0051, section 5.1: the boot gate
        jnc .mode
%endif
        inc dword [cs:ho_n]
        stc
        ret
.mode:  push ax
        smsw ax
        test al, 1
        pop ax
        jnz .v86
        cmp byte [cs:v86_st], 2
        jne .real
        push si
        mov si, e9_g3
        call e9_str
        push eax
        mov eax, [cs:aside_n]
        call e9_dec
        pop eax
        mov si, e9_g4
        call e9_str
        pop si
.real:  mov byte [cs:v86_st], 0
        mov byte [cs:aside_owed], 0
        clc
        ret
.v86:   push eax
        push es
        xor ax, ax
        mov es, ax
        mov ax, [es:46Ch]
        cmp ax, [cs:v86_tick]
        mov [cs:v86_tick], ax
        mov eax, [es:67h*4]
        pop es
        jne .ask                        ; once a BIOS tick at most: VCPI turned off or on meanwhile
        cmp byte [cs:v86_st], 0
        je .ask
        cmp eax, [cs:v86_i67]
        jne .ask
        pop eax
        cmp byte [cs:v86_st], 1
        je .yes
        inc dword [cs:aside_n]
        stc
        ret
.yes:   clc
        ret
        ; asked again: at the first call in V86 mode since one in real mode, INT 67h's
        ; vector changed since it was last asked, or the BIOS tick count moved
.ask:   mov [cs:v86_i67], eax
        push si
        mov si, e9_g2
        cmp byte [cs:gate_vcpi], 0      ; the VCPI switch was not set up at INIT: real mode then
        je .none
        cmp byte [cs:vm_mon], 0
        je .mine
        ; A monitor may clear the vector while Windows' start is broadcast and serve VCPI
        ; until Windows takes the processor (WINAUDIO's does): the hand-over's stop is made
        ; then. Only a monitor seen serving (state 2) is asked through a cleared vector
        test eax, eax
        jz .bare
        cmp eax, [cs:vm_vec0]
        je .monitor
        push eax                        ; the monitor's own handlers lie within 64 KB of its entry
        push edx
        movzx edx, ax
        shr eax, 16
        shl eax, 4
        add eax, edx
        sub eax, [cs:vcpi_pmentry]
        add eax, 10000h
        cmp eax, 20000h
        pop edx
        pop eax
        jb .monitor
        cmp byte [cs:vm_mon], 2
        je .mine                        ; hooked on top of the monitor, which never goes: as under
                                        ; any server
        mov byte [cs:vm_mon], 0         ; the monitor never ran: this server is another
        mov byte [cs:gate_vcpi], 0
        jmp .none
.bare:  cmp byte [cs:vm_mon], 2
        jne .none                       ; a hand-over never seen serving stays pending
        mov si, e9_g1
        mov eax, 0FFFF0000h             ; asked as though the vector named a server
        jmp .probe
.monitor:
%if RDCU_API_V09
        mov [cs:gate_vcpi_vec], eax     ; the monitor moves INT 67h itself
%endif
.mine:  mov si, e9_g1
%if RDCU_API_V09
        cmp eax, [cs:gate_vcpi_vec]
        je .probe
        mov byte [cs:v86_owed], 1      ; legacy calls still use the DE00h answer
%endif
.probe: shr eax, 16
        test ax, ax
        jz .none
        push bx
        mov ax, 0DE00h
        mov bx, 5733h                   ; WINAUDIO's V86 monitor answers a WINDRV driver's question only
        int 67h
        pop bx
        test ah, ah
        jnz .none
        mov al, [cs:vm_mon]             ; the monitor has answered: a hand-over (1) is now seen
        inc al                          ; serving (2); 0 and 2 stay as they are
        and al, 2
        mov [cs:vm_mon], al
        cmp byte [cs:v86_st], 2
        jne .y1
        mov si, e9_g3                   ; served again
        call e9_str
        mov eax, [cs:aside_n]
        call e9_dec
        mov si, e9_g4
        call e9_str
.y1:    mov byte [cs:v86_st], 1
        mov byte [cs:aside_owed], 0
        pop si
        pop eax
        clc
        ret
.none:  cmp byte [cs:v86_st], 2
        je .n1
        call e9_str                     ; once, as it starts to stand aside
        mov byte [cs:v86_st], 2
        mov byte [cs:aside_owed], 1
%if RDCU_API_V09
        mov byte [cs:v86_owed], 1
%endif
.n1:    inc dword [cs:aside_n]
        pop si
        pop eax
        stc
        ret
; Said on the screen from DOS's idle call alone (int28), after its poll has asked the
; gate: DOS waits for input there and programs may use DOS and the BIOS, so no video call
; of a program is running under this one, and the interrupt handler that began to stand
; aside prints nothing itself. In a graphics mode, while Windows has the controllers, or
; while DOS never idles, the message stays owed. Every register and flag is kept, since
; BIOSes and video hooks do not all keep theirs.
rdcu_aside_say:
        pushf
        cmp byte [cs:aside_owed], 0
        je .done
        cmp byte [cs:ho_on], 0
        jne .done
        pushad
        push ds
        push es
        push fs
        push gs
        smsw ax
        test al, 1
        jz .x                           ; real mode again: served, whether the gate was asked or not
        xor ax, ax
        mov ds, ax
        mov al, [449h]                  ; the BIOS's video mode
        and al, 7Fh
        cmp al, 3                       ; 0 to 3 and 7 are text
        jbe .text
        cmp al, 7
        jne .x
.text:  mov byte [cs:aside_owed], 0
        mov bh, [462h]                  ; the page shown
        mov si, aside_text
        cld
.next:  mov al, [cs:si]
        test al, al
        jz .x
        inc si
        push si
        push bx
        mov ah, 0Eh
        mov bl, 7
        int 10h
        pop bx
        pop si
        jmp .next
.x:     pop gs
        pop fs
        pop es
        pop ds
        popad
.done:  popf
        ret

; The words, in this one place
aside_text      db 13, 10, 'RDCUDOS: USB stopped. Restart the PC.', 13, 10, 0

e9_g1           db 'shell: V86 mode and no VCPI server answers: the driver stands aside, serving nothing', 13, 10, 0
e9_g2           db 'shell: V86 mode under a VCPI server the driver was not loaded under: the driver stands aside, serving nothing', 13, 10, 0
e9_g3           db 'shell: real mode, or the VCPI server, again: the driver serves again (', 0
e9_g4           db ' calls refused)', 13, 10, 0

; A request the gate refused before it was handed to the image (rdcu_req_run,
; ECX its kind), answered at once: a device request "error, done, drive not
; ready" with nothing moved, as interrupt's .nready answers; an INT 13h call
; AH=AAh, nothing moved, as int13s reads the block (rdcui13.inc); the interface's
; call RDCU_E_AWAY, nothing written (design record 0007, section 3.3).
rdcu_req_aside:
        cmp ecx, RDCU_TA_DOS
        jne .i13
        push es
        push bx
        les bx, [cs:reqptr]
        call rdcu_req_nready            ; rdcudos.asm: the count of a block transfer only
        pop bx
        pop es
        ret
.i13:   cmp ecx, RDCU_TA_I13
        jne .api
        mov word [cs:i13req+2], 00AAh
        mov dword [cs:i13req+20], 0
        ret
.api:   cmp ecx, RDCU_TA_API            ; the interface's call (rdcucall.inc): RDCU_E_AWAY
%if RDCU_API_V09
        je .away
        cmp ecx, RDCU_TA_API_LARGE
%endif
        jne .x
.away:  mov word [cs:api_blk+RDCU_REQ_STATUS], RDCU_E_AWAY
        mov dword [cs:api_blk+RDCU_REQ_RETLEN], 0
.x:     ret

; INT 2Fh 1605h in 386 enhanced mode, after the chain, none refusing (rdcu_int2f).
; The stop is the APM hook's (rdcures.inc, apm_stop_body, run by apm_run on the
; request stack): one stop and one fresh start for both (record 0002, section
; 4.16). ho_pass is held through it, so that the polls the timer makes between
; its calls pass the gate as they do for APM. Every register is kept. Carry
; means Windows is refused and the shell must not publish an offer.
RDCU_TA_HO_SNAPSHOT equ 13                 ; rdcutest.h
RDCU_TR_HO_SNAPSHOT equ 64
RDCU_TR_HO_BIOS_COUNT equ 65
RDCU_TR_HO_BIOS_CAPACITY equ 68
RDCU_TA_HO_CLASSIFY equ 14
RDCU_TR_HO_CLASSIFIED equ 69
RDCU_TA_HO_MEDIA equ 15
RDCU_TR_HO_MEDIA_CLEAR equ 70
RDCU_TR_HO_MEDIA_SERVED equ 71
RDCU_TA_HO_DMA equ 25
RDCU_TR_HO_DMA_PROVED equ 80
RDCU_TA_HO_NOTICE equ 26
RDCU_TR_HO_WAIT equ 256
RDCU_TA_HO_DECLINED equ 27
RDCU_TA_HO_MEMORY equ 28
RDCU_TR_HO_MEMORY_OK equ 81

rdcu_ho_give:
        cmp byte [cs:polls_on], 0       ; INIT has not ended
        je .x0
        cmp byte [cs:core_ok], 1
        jne .x0
        cmp byte [cs:ho_on], 0
        jne .x0
        cmp byte [cs:ho_dma_busy], 0
        jne .x0
        push si
        ; The Windows 3.0 image is marked for Windows 3.0's second area. That of Windows
        ; 3.1 is small, and its start would fail with it: a /WINVXD:30 left from 3.0
        ; offers the 3.1 image there where it lies beside the 3.0 one, else none
        ; (record 0010, section 22.7). Decided anew at each start, before the memory
        ; and the files are looked at for it.
        cmp byte [cs:ho_win30], 0
        jne .choose
        ; Without /WINVXD:30 Windows 3.0 is offered nothing: the 3.1 image is larger than
        ; its first area takes, and its start would fail with it.
        push ax
        mov al, [cs:ho_target]
        cmp byte [cs:ho_kept], 0
        jne .keep
        mov [cs:ho_kept], al            ; what INIT chose, for a later start of a later Windows
.keep:  mov al, [cs:ho_kept]
        cmp word [cs:ho_winver], 030Ah
        jae .image
        mov al, 0
        jmp short .image
.choose:
        push ax
        mov si, [cs:ho_nameat]          ; "RDCUW30.386" in ho_path
        mov word [cs:si+4], 'W3'
        mov byte [cs:si+6], '0'
        mov al, RDHO_WIN30
        cmp word [cs:ho_winver], 030Ah
        jae .later
        jmp short .image
.later: cmp byte [cs:ho_have31], 0
        jne .use31
        mov si, e9_ho_no31
        call e9_str
        mov al, 0
        jmp short .image
.use31: mov word [cs:si+4], 'EN'
        mov byte [cs:si+6], 'H'
        mov al, RDHO_WIN31
        mov si, e9_ho_use31
        call e9_str
.image: mov [cs:ho_target], al
        mov [cs:ho_block + RDHO_HEADER.target], al
        pop ax
.image_set:
        cmp byte [cs:ho_target], 0
        jne .reserve
        ; Windows 3.0 is offered nothing here (record 0010, section 22.7): it must still
        ; not be read from a disk that is about to stop serving.
        cmp word [cs:ho_winver], 030Ah
        jae .stop
        push eax
        push ebx
        mov byte [cs:ho_dma_declined], 1        ; the loader's drive alone is asked about
        call rdcu_ho_media
        mov byte [cs:ho_dma_declined], 0
        pop ebx
        pop eax
        jnc .stop
        pop si
        stc
        ret
.reserve:
        call rdcu_ho_extent_ok
        jc .stop
        call rdcu_ho_dma_reserve        ; with /NOVXD the memory is looked at alone
        test byte [cs:ho_switches], RDHO_SW_NOVXD
        jnz .stop
        push eax
        push ebx
        call rdcu_ho_media
        jc .snap_late
        cmp byte [cs:ho_dma_declined], 0
        jne .captured                   ; no memory to offer: no snapshot either
        mov al, RDCU_TA_HO_SNAPSHOT
        call rdcu_ho_core
        cmp eax, RDCU_TR_HO_SNAPSHOT
        je .captured
        ; Use the shell's E9h path after the timed call has returned.
        sub eax, RDCU_TR_HO_BIOS_COUNT
        cmp eax, RDCU_TR_HO_BIOS_CAPACITY - RDCU_TR_HO_BIOS_COUNT
        ja .snap_late
        mov bx, ax
        add bx, bx
        mov si, [cs:e9_hbios + bx]
        call e9_str
.snap_late:
        pop ebx
        pop eax
        jmp .late
.captured:
        pop ebx
        pop eax
.stop:  mov byte [cs:ho_on], 1          ; the gate closed: from now on only the stop's calls
%if RDCU_API_V09
        call ptr_stop                   ; record 0049 section 4: retire at gate closure
%endif
        mov byte [cs:ho_pass], 1
        test byte [cs:ho_switches], RDHO_SW_WIN
        jnz .offer
        mov byte [cs:apm_stoparg], RDCU_TA_STOPWIN      ; rdcuback.c
        mov si, apm_stop_body
        call apm_run                    ; returns with interrupts off
        mov byte [cs:apm_stoparg], RDCU_TA_STOP
        cmp byte [cs:apm_late], 0
        jne .stop_late                  ; the stop may still be in progress
.offer: test byte [cs:ho_switches], RDHO_SW_NOVXD
        jnz .no_offer
        cmp byte [cs:ho_target], 0
        je .no_offer
        call rdcu_ho_extent_ok
        jc .no_offer
        cmp byte [cs:ho_dma_declined], 0
        jne .declined
        cmp byte [cs:ho_owed], 0        ; rdcu_timed must not make an owed start here
        jne .owed
        push eax
        push ebx
        inc dword [cs:ho_sequence]
        jnz .seq
        inc dword [cs:ho_sequence]
.seq:   mov eax, [cs:ho_sequence]       ; the image's tables get this offer's generation
        mov [cs:ho_block + RDHO_HEADER.generation], eax
        mov al, RDCU_TA_HO_CLASSIFY
        call rdcu_ho_core
        cmp eax, RDCU_TR_HO_CLASSIFIED
        pop ebx
        pop eax
        jne .class_late
        mov si, e9_h1
        jmp short .finish               ; the letters stay for the disks Windows serves again
.declined:                              ; no memory to offer: what DOS says after Windows is kept all the same
                                        ; a start owed: the core is not told; the log line is its own
        cmp byte [cs:ho_owed], 0
        jne .declined_say
        pushad
        mov al, RDCU_TA_HO_DECLINED
        call rdcu_ho_core
        popad
.declined_say:
        call cds_sync                   ; as below
        mov si, e9_hdecl
        jmp short .finish
.no_offer:
        call cds_sync                   ; the units hold no disk: their letters invalid before Windows reads them
        mov si, e9_h1
        test byte [cs:ho_switches], RDHO_SW_WIN
        jz .finish
        mov si, e9_hno_offer
.finish:                                ; ho_pass is held until the offer is published (rdcu_int2f)
        call e9_str
        pop si
        clc
        ret
.owed:  mov si, e9_howed
        jmp short .reopen
.class_late:
        mov si, e9_hclass
.reopen:
        ; Only the DOS ownership path stopped a running controller.
        test byte [cs:ho_switches], RDHO_SW_WIN
        jnz .open
        mov byte [cs:ho_owed], 1
.open:
        mov byte [cs:ho_on], 0
        call e9_str
        jmp short .late
.stop_late:
        mov si, e9_hstop
        jmp short .reopen
.late:  mov byte [cs:ho_pass], 0
        call rdcu_ho_dma_release
        jnc .released
        mov byte [cs:ho_dma_pending], 1
.released:
        pop si
.x0:    stc
        ret

; The DOS core's action AL on the offer. Changes EBX; the answer in EAX.
rdcu_ho_core:
        mov ebx, [cs:drv_lin]
        add ebx, ho_block
        shl ebx, 8
        mov bl, al
        mov eax, RDCU_E_TIMER
        jmp rdcu_timed

; AX, BX and SI are scratch here. Leave interrupts off on success through
; snapshot and gate closure, and restore the caller's flags before DOS prints.
rdcu_ho_media:
        pushf
        cmp byte [cs:ho_dma_declined], 0
        je .image
        call rdcu_ho_loader_drive       ; without an offer Windows reads no companion image
        mov bh, al
        cli
        jmp short .loader
.image:
        mov al, [cs:ho_path]
        cmp byte [cs:ho_path+1], ':'
        je .explicit
        cmp word [cs:ho_path], 5C5Ch    ; a UNC path does not name a DOS drive
        je .unknown
        pushad
        push ds
        push es
        mov ah, 19h                    ; relative companion path: current drive
        int 21h
        pop es
        pop ds
        mov [cs:ho_drive], al
        popad
        mov al, [cs:ho_drive]
        jmp short .drives
.explicit:
        and al, 0DFh
        sub al, 'A'
.drives:
        cmp al, 26
        jae .unknown
        push ax
        call rdcu_ho_loader_drive
        mov ah, al
        pop bx
        mov al, bl
        cli
        push ax
        call .classify
        pop bx
        cmp eax, RDCU_TR_HO_MEDIA_SERVED
        je .companion
        cmp eax, RDCU_TR_HO_MEDIA_CLEAR
        jne .unknown
.loader:
        mov al, bh
        cmp al, 26
        jae .ok
        call .classify
        cmp eax, RDCU_TR_HO_MEDIA_SERVED
        jne .ok
        mov si, e9_hloader
        mov bx, msg_hloader
        jmp short .refuse
.companion:
        mov si, e9_hmedia
        mov bx, msg_hmedia
        jmp short .refuse
.unknown:
        mov si, e9_hmedia_unknown
        mov bx, msg_hmedia_unknown
.refuse:
        popf
        call e9_str
        pushad
        push ds
        push es
        push cs
        pop ds
        mov dx, bx
        mov ah, 09h
        int 21h
        pop es
        pop ds
        popad
        stc
        ret
.ok:    pop ax                          ; discard saved flags, leaving IF clear
        clc
        ret
.classify:
        movzx ebx, al
        shl ebx, 8
        or ebx, RDCU_TA_HO_MEDIA
        mov eax, RDCU_E_TIMER
        jmp rdcu_timed

; DOS 3+ puts the current program's full path after its environment strings
; and count word. Return AL=FFh if the conventional-memory block or path is
; unusable. Limit every read to the allocated block and the 16-bit offset.
rdcu_ho_loader_drive:
        pushf
        pushad
        push ds
        push es
        mov ah, 62h
        int 21h
        cmp bx, 50h
        jb .missing
        cmp bx, 9FFDh
        ja .missing
        mov es, bx
        mov ax, [es:2Ch]
        cmp ax, 51h
        jb .missing
        cmp ax, 0A000h
        jae .missing
        dec ax
        mov es, ax
        mov dl, [es:0]
        cmp dl, 'M'
        je .mcb
        cmp dl, 'Z'
        jne .missing
.mcb:   cmp word [es:1], 0             ; a free MCB does not describe an environment
        je .missing
        mov cx, [es:3]
        cmp cx, 0FFFh
        ja .missing
        inc ax
        mov dx, ax
        add dx, cx
        cmp dx, 0A000h
        ja .missing
        shl cx, 4
        jcxz .missing
        mov es, ax
        xor di, di
        xor al, al
        cld
.string:
        repne scasb
        jcxz .missing
        cmp byte [es:di], 0
        jne .string
        cmp cx, 8                      ; second NUL, count, X:\, name and final NUL
        jb .missing
        cmp word [es:di+1], 0
        je .missing
        cmp word [es:di+4], 5C3Ah      ; canonical drive and root separator
        jne .missing
        mov bl, [es:di+3]
        and bl, 0DFh
        sub bl, 'A'
        cmp bl, 26
        jae .missing
        add di, 6
        sub cx, 6
        cmp byte [es:di], 0
        je .missing
        repne scasb
        je .done
.missing:
        mov bl, 0FFh
.done:  mov [cs:ho_drive], bl
        pop es
        pop ds
        popad
        mov al, [cs:ho_drive]
        popf
        ret

ho_drive        db 0                    ; drive returned across register restore
e9_hmedia       db 'shell: Windows not started: companion image is on a drive served by RDCUDOS', 13, 10, 0
e9_hmedia_unknown db 'shell: Windows not started: companion image drive could not be checked', 13, 10, 0
e9_hloader      db 'shell: Windows not started: loader is on a drive served by RDCUDOS', 13, 10, 0
msg_hmedia      db 'RDCUDOS: Windows not started: companion image is on a drive served by RDCUDOS', 13, 10, '$'
msg_hmedia_unknown db 'RDCUDOS: Windows not started: companion image drive could not be checked', 13, 10, '$'
msg_hloader     db 'RDCUDOS: Windows not started: loader is on a drive served by RDCUDOS', 13, 10, '$'
e9_hbios        dw e9_hcount, e9_hgeom, e9_hheads, e9_hcapacity ; rdcutest.h order
e9_hcount       db 'shell: Windows not started: BIOS disk table too large', 13, 10, 0
e9_hgeom        db 'shell: Windows not started: BIOS disk geometry out of range', 13, 10, 0
e9_hheads       db 'shell: Windows not started: BIOS disk geometry has zero heads', 13, 10, 0
e9_hcapacity    db 'shell: Windows not started: served BIOS disk has zero capacity', 13, 10, 0
e9_hstop        db 'shell: Windows not started: APM stop did not complete', 13, 10, 0
e9_howed        db 'shell: Windows not started: a DOS start is owed', 13, 10, 0
e9_hclass       db 'shell: Windows not started: PCI classification failed', 13, 10, 0

; INT 2Fh 1606h in 386 enhanced mode, after the chain (rdcu_int2f): APM's start,
; then the gate open. A start the image could not be called for is owed, and
; rdcu_timed makes it before the first call it lets through.
rdcu_ho_take:
        cmp byte [cs:ho_on], 0
        je .x0
        cmp word [cs:res_end], ser_area_end
        jb .noser
        and byte [cs:ser_area+SA_FLAGS], 0FFh ^ SAF_WIN
.noser: push si
        mov byte [cs:ho_owed], 0
        test byte [cs:ho_switches], RDHO_SW_WIN
        jnz .winonly
        mov byte [cs:ho_pass], 1
%ifdef RDCU_TEST_TRANSFER
        mov si, ho_dma_restart_log
        call e9_str
%endif
        mov si, apm_start_body          ; sets ho_owed where every call was refused
        call apm_run
        mov byte [cs:ho_pass], 0
        mov si, e9_h5
        cmp byte [cs:ho_owed], 0
        je .ok
        mov si, e9_h6
.ok:    mov byte [cs:ho_on], 0          ; the gate open again
        call e9_str
        mov si, rdcu_ho_back            ; rdcuback.inc: the disks found again
        call apm_run
        call cds_sync                   ; their letters before DOS goes on
        pop si
.x0:    ret
.winonly:
        mov byte [cs:ho_on], 0
%ifdef RDCU_TEST_HO21
        call ho19_input_state
%endif
        pop si
        ret

; INT 2Fh 1606h, the last thing done for the controllers. CF set: USB stays off until a
; restart of the PC. The DOS core chooses what there is to say, which is nothing for a
; Windows that ended as it should, and puts it in the log. Windows sets the screen again
; after this broadcast, so the words are written at DOS's next idle point. Every register
; is kept.
rdcu_ho_notice:
        pushad
        sbb ebx, ebx
        and ebx, 0100h
        mov bl, RDCU_TA_HO_NOTICE
.next:  call rdcu_ho_words
        cmp eax, RDCU_TR_HO_WAIT
        je .next                        ; the core waits for the start it makes
        ja .x                           ; refused
        mov [cs:ho_note], al            ; 1: the words wait
.x:     popad
        ret

; One call of the DOS core for the words, past a gate that stays closed (section 22.3),
; the core reading its own memory and touching no controller.
rdcu_ho_words:
        sti
        nop
        cli
        mov byte [cs:ho_pass], 1        ; past a gate that stays closed, for this call alone
        mov eax, RDCU_E_TIMER
        call rdcu_timed
        mov byte [cs:ho_pass], 0
        ret

; INT 28h, DOS waiting for console input: the words that wait, once, on a new line, through
; the BIOS (DOS's character functions are not to be called here). Not in a DOS box of a
; later Windows. A call refused before the first character is made again at the next idle.
rdcu_ho_idle:
        cmp byte [cs:ho_note], 0
        je .r
        cmp byte [cs:win_on], 0
        jne .r
        pushf
        pushad
        mov ebx, 10000h + RDCU_TA_HO_NOTICE     ; the character asked for, from 1
.next:  call rdcu_ho_words
        cmp eax, RDCU_TR_HO_WAIT
        jae .x
        test al, al
        jz .said
        cmp byte [cs:ho_note], 2
        je .put
        mov byte [cs:ho_note], 2        ; begun
        push ax
        mov al, 13
        call .tty
        mov al, 10
        call .tty
        pop ax
.put:   call .tty
        add ebx, 10000h
        jmp .next
.said:  mov byte [cs:ho_note], 0
.x:     popad
        popf
.r:     ret
.tty:   push ebx
        mov bx, 7
        mov ah, 0Eh
        int 10h
        pop ebx
        ret

%ifdef RDCU_TEST_HO21
; The saved vectors and enable bytes show whether the shell installed input hooks.
ho19_input_state:
        pushf
        push eax
        push si
        mov eax, [cs:old09]
        or eax, [cs:old74]
        or eax, [cs:old15]
        or eax, [cs:old16]
        or eax, [cs:old33]
        or al, [cs:m33_on]
        or al, [cs:c2_on]
        mov si, ho19_input_on
        jnz .log
        mov si, ho19_input_off
.log:   call e9_str
        pop si
        pop eax
        popf
        ret

ho19_input_on  db 'HO19 INPUT ON', 13, 10, 0
ho19_input_off db 'HO19 INPUT OFF', 13, 10, 0
%endif

; INT 2Fh 1605h in 386 enhanced mode, after the chain, none refusing: CF set where
; the start is to be refused (record 0002, section 4.16; roadmap question 104).
; DOS started from a hard disk (INT 21h 3305h at INIT: C: or later), which is BIOS
; disk 80h, the BIOS's first hard disk, as section 4.12 has it; and this driver
; serves 80h through INT 13h. Handed over, that disk would answer "not ready" to the
; Windows starting from it. The line goes to the screen by DOS (INT 21h 09h, which
; a handler of the broadcast may call: Windows has not started) and to port E9h.
rdcu_ho_refuse:
        call rdcu_ho_served
        jnc .no
        push ax
        push dx
        push ds
        push si
        push cs
        pop ds
        mov dx, msg_hor
        mov ah, 09h
        int 21h
        mov si, e9_h7
        call e9_str
        pop si
        pop ds
        pop dx
        pop ax
        stc
        ret
.no:    clc
        ret

; CF set: DOS started from BIOS disk 80h, which this driver serves, the case of the
; refusal above and of the link of record 0051, section 6 (rdcuwbsh.inc). Every register kept.
rdcu_ho_served:
        cmp byte [cs:polls_on], 0
        je .no
        cmp byte [cs:core_ok], 1
        jne .no
        cmp byte [cs:ho_bootdl], 3
        jb .no
        cmp byte [cs:i13disk], 0
        je .no
        stc
        ret
.no:    clc
        ret

ho_owed         db 0                    ; the start after Windows not yet made: rdcu_timed makes it
ho_note         db 0                    ; the words after Windows: 1 they wait for an idle point, 2 begun
ho_bootdl       db 0                    ; INT 21h 3305h's DL at INIT: the drive DOS started from, 3 for C:
msg_hor         db 'RDCUDOS: Windows is not started: it would start from the USB disk this driver serves, which it hands over to Windows', 13, 10, '$'
e9_hno_offer    db 'shell: Windows starts in 386 enhanced mode: no USB controllers started or handed over', 13, 10, 0
e9_h1           db 'shell: Windows starts in 386 enhanced mode: the USB controllers handed over', 13, 10, 0
e9_hdecl        db 'shell: Windows starts in 386 enhanced mode: no memory to hand over USB', 13, 10, 0
e9_h5           db 'shell: Windows ended: the USB controllers started afresh', 13, 10, 0
e9_h6           db 'shell: Windows ended: the start owed, made before the first call admitted', 13, 10, 0
e9_h7           db 'shell: Windows not started (CX set): DOS started from BIOS disk 80h, which this driver serves', 13, 10, 0

; Private offer and startup record (design record 0010, section 19.8).
ho_switches     db 0
ho_target       db 0
ho_win30        db 0                    ; /WINVXD:30 was given: ho_target is set at each start
ho_kept         db 0                    ; without it: ho_target as INIT left it
ho_winver       dw 0                    ; 1605h's DI
ho_nameat       dw 0                    ; /WINVXD:30: the image's name in ho_path
ho_have31       db 0                    ; and RDCUENH.386 was beside it at loading
e9_ho_use31     db 'shell: /WINVXD:30: 3.1 image', 13, 10, 0
e9_ho_no31      db 'shell: /WINVXD:30: no 3.1 image', 13, 10, 0
ho_sequence     dd 0
align 4, db 0
ho_active       dd 0                    ; the generation Windows was offered, 0 none
ho_route        dw 0                    ; the block route: zero is the DOS path (section 21.1)
RDCU_ROUTE_DOS  equ 0                   ; any other value forwards to Windows, or answers "not ready"
ho_sis          db 3, 0
ho_next         dw 0, 0
ho_file         dw ho_path, 0
ho_reference    dw ho_block, 0
                dw 0, 0                 ; no instance data
ho_path         times 96 db 0

                align 4
ho_block:
        istruc RDHO_BLOCK
        at RDHO_BLOCK.header + RDHO_HEADER.signature, dd RDHO_SIGNATURE
        at RDHO_BLOCK.header + RDHO_HEADER.size, dw RDHO_SIZE
        at RDHO_BLOCK.header + RDHO_HEADER.version, dw RDHO_VERSION
        at RDHO_BLOCK.header + RDHO_HEADER.contract, dd RDCU_CONTRACT
        at RDHO_BLOCK.header + RDHO_HEADER.package, db RDCU_PACKAGE_BYTES
        iend
ho_result       equ ho_block + RDHO_BLOCK.result
ho_res_bytes    dw 0
ho_move         times 20 db 0           ; the XMS move of the memory's proof, and its four bytes
ho_dma_busy     db 0
ho_dma_declined db 0
ho_dma_handle   dw 0
ho_dma_locked   db 0
ho_dma_pending  db 0                    ; safe to retry XMS cleanup
%ifdef RDCU_TEST_TRANSFER
ho_dma_lock_log db 'RDXMS LOCK ', 0
ho_dma_free_log db 'RDXMS FREE ', 0
ho_dma_restart_log db 'RDXMS RESTART 1606h', 13, 10, 0
win_refused_log db 'RDCUWIN: drive request refused', 13, 10, 0
init_4k_log     db 'RDCUINIT: 4K buffer', 13, 10, 0
init_16k_log    db 'RDCUINIT: 16K buffer', 13, 10, 0
%endif
; The controllers' memory in Windows, from XMS, in real mode and under a VCPI server alike.
; XMS 2.0 functions 09h/0Ch return a handle in DX and a lock address in DX:BX. A memory
; manager may give an address that is not the physical one, so it is proved before use: each
; page gets a mark through the handle, and the DOS core finds it by its own page tables.
; Nothing is written by the address.
rdcu_ho_dma_reserve:
        mov byte [cs:ho_dma_declined], 0
        mov byte [cs:ho_dma_busy], 1
        pushad
        push ds
        push es
        cmp dword [cs:xmsentry], 0
        je .decline
        cmp word [cs:ho_dma_handle], 0
        jne .decline
        mov ah, 08h                     ; the free memory: AX the largest block, DX all, in KB
        call rdcu_ho_dma_xms
        mov [cs:ho_block + RDHO_BLOCK.tables_phys], ax
        mov [cs:ho_block + RDHO_BLOCK.tables_phys + 2], dx
        ; 1 MB, which the DOS core may raise to 2 MB for a dock
        mov dword [cs:ho_block + RDHO_BLOCK.dma_bytes], RDHO_DMA_KB * 1024
        mov al, RDCU_TA_HO_MEMORY       ; the DOS core weighs it before anything is reserved
        call rdcu_ho_core
        cmp eax, RDCU_TR_HO_MEMORY_OK
        jne .decline
        test byte [cs:ho_switches], RDHO_SW_NOVXD
        jnz .decline
        mov ah, 09h
        mov edx, [cs:ho_block + RDHO_BLOCK.dma_bytes]
        shr edx, 10
        add dx, 4
        call rdcu_ho_dma_xms
        cmp ax, 1
        jne .decline
        mov [cs:ho_dma_handle], dx
        mov ah, 0Ch
        call rdcu_ho_dma_xms
        cmp ax, 1
        jne .unwind
        mov byte [cs:ho_dma_locked], 1
        movzx eax, dx
        shl eax, 16
        mov ax, bx
        mov ecx, eax
%ifdef RDCU_TEST_TRANSFER
        push eax
        mov si, ho_dma_lock_log
        call e9_str
        call e9_dec
        mov al, ' '
        call e9_chr
        mov eax, [cs:ho_block + RDHO_BLOCK.dma_bytes]
        add eax, 4096
        call e9_dec
        mov al, ' '
        call e9_chr
        movzx eax, word [cs:ho_dma_handle]
        call e9_dec
        mov si, e9_crlf
        call e9_str
        pop eax
%endif
        add eax, 4095
        jc .unwind
        and eax, 0FFFFF000h
        jz .unwind
        mov edx, eax
        add edx, [cs:ho_block + RDHO_BLOCK.dma_bytes]
        jc .unwind
        mov [cs:ho_block + RDHO_BLOCK.dma_phys], eax
        ; The XMS move and the mark, the page's address and, below it, the BIOS tick count's
        ; low 12 bits, have their own bytes: the offer's result area is the VxD's, and a
        ; refused start publishes nothing that would clear it.
        push cs
        pop ds
        xor ebx, ebx
        mov es, bx
        mov bx, [es:46Ch]
        and bh, 0Fh
        sub ecx, eax
        neg ecx                         ; the page's place in the block
        add eax, ebx
        mov [ho_block + RDHO_BLOCK.tables_phys], eax   ; the core's first mark
        mov si, ho_move
        mov dword [si], 4
        mov word [si+4], 0
        mov word [si+6], ho_move + 16
        mov [si+8], cs
        mov dx, [ho_dma_handle]
        mov [si+10], dx
        mov [si+12], ecx
        mov [si+16], eax
.again: mov ecx, [ho_block + RDHO_BLOCK.dma_bytes]
        shr ecx, 12
.mark:  mov ah, 0Bh
        call rdcu_ho_dma_xms
        dec ax
        jnz .unwind
        add dword [si+12], 4096
        add dword [si+16], 4096
        loop .mark
        mov al, RDCU_TA_HO_DMA
        call rdcu_ho_core
        cmp eax, RDCU_TR_HO_DMA_PROVED
        jne .unwind
        ; Once more with the low bit turned: marks an earlier start left in memory that is
        ; not this block's can answer one pass, never both.
        inc byte [ho_dma_busy]
        cmp byte [ho_dma_busy], 3
        je .done
        xor byte [ho_block + RDHO_BLOCK.tables_phys], 1
        mov eax, [ho_block + RDHO_BLOCK.tables_phys]
        mov si, ho_move
        mov [si+16], eax
        mov eax, [ho_block + RDHO_BLOCK.dma_bytes]
        sub [si+12], eax
        jmp .again
.unwind:
        call rdcu_ho_dma_release_inner
.decline:
        mov dword [cs:ho_block + RDHO_BLOCK.dma_bytes], 0
        mov byte [cs:ho_dma_declined], 1
.done:  pop es
        pop ds
        popad
        mov byte [cs:ho_dma_busy], 0
        ret

; Called before publication or after consuming a safe return proof, never while Windows runs.
; A failed unlock or free leaves the handle recorded and blocks a new reserve.
rdcu_ho_dma_release:
        pushad
        mov byte [cs:ho_dma_busy], 1
        push ds
        push es
        call rdcu_ho_dma_release_inner
        jc .done
        mov byte [cs:ho_dma_pending], 0
.done:  pop es
        pop ds
        mov byte [cs:ho_dma_busy], 0
        popad
        ret

; Only the Windows start and exit broadcasts may retry.
; XMS can reenter INT 2Fh during release.
; While Windows runs the exit handler owns the cleanup: it clears win_on, resets
; the BIOS request count and revokes before it frees and restarts DOS.
rdcu_ho_dma_retry:
        pushf
        cmp byte [cs:ho_dma_pending], 0
        je .out
        cmp byte [cs:win_on], 0
        jne .out
        cmp byte [cs:ho_dma_busy], 0
        jne .out
        call rdcu_ho_dma_release
        jc .out
        call rdcu_ho_take
.out:   popf
        ret

rdcu_ho_dma_release_inner:
        mov dword [cs:ho_block + RDHO_BLOCK.dma_phys], 0
        mov dword [cs:ho_block + RDHO_BLOCK.dma_bytes], 0
        cmp word [cs:ho_dma_handle], 0
        je .ok
        cmp byte [cs:ho_dma_locked], 0
        je .free
        mov dx, [cs:ho_dma_handle]
        mov ah, 0Dh
        call rdcu_ho_dma_xms
        cmp ax, 1
        jne .failed
        mov byte [cs:ho_dma_locked], 0
.free:  mov dx, [cs:ho_dma_handle]
        mov ah, 0Ah
        call rdcu_ho_dma_xms
        cmp ax, 1
        jne .failed
%ifdef RDCU_TEST_TRANSFER
        movzx eax, word [cs:ho_dma_handle]
        mov si, ho_dma_free_log
        call e9_str
        call e9_dec
        mov si, e9_crlf
        call e9_str
%endif
        mov word [cs:ho_dma_handle], 0
.ok:    clc
        ret
.failed:
        stc
        ret

; Block interrupt-time XMS reentry while HIMEM owns the call.
rdcu_ho_dma_xms:
        push word [cs:apm_noxms]
        mov byte [cs:apm_noxms], 1
        call far [cs:xmsentry]
        push ax
        push bp
        mov bp, sp
        mov al, [bp+4]
        mov [cs:apm_noxms], al
        pop bp
        pop ax
        add sp, 2
        ret

; Check the INIT cutoff and the segment that owns this offer.
rdcu_ho_extent_ok:
        push eax
        mov ax, cs
        cmp [cs:ho_block + RDHO_BLOCK.resident_segment], ax
        jne .bad
        movzx eax, ax
        shl eax, 4
        cmp eax, RDHO_LOW
        jb .bad
        cmp eax, [cs:drv_lin]
        jne .bad
        movzx eax, word [cs:ho_block + RDHO_BLOCK.resident_bytes]
        cmp ax, [cs:ho_res_bytes]
        jne .bad
        cmp ax, ho_res_bytes + 2
        jb .bad
        add eax, [cs:drv_lin]
        cmp eax, RDHO_HIGH
        ja .bad
        pop eax
        clc
        ret
.bad:   pop eax
        stc
        ret

; cds_sync at a timer tick. The stop takes the disks away, and Windows' driver finds them
; again under their letters (record 0010, section 9): from the stop on, a letter is left as
; it is until the driver there has said which units have their disk, or has declined.
rdcu_ho_letters:
        cmp byte [cs:ho_pass], 0
        jne .keep
        cmp dword [cs:ho_active], 0
        je .sync
        cmp word [cs:ho_result + RDHO_RESULT.v86_entry + 2], 0
        jne .sync
        cmp byte [cs:ho_result + RDHO_RESULT.phase], RDHO_DECLINED
        je .sync
.keep:  ret
.sync:  jmp cds_sync

; ZF clear where a driver in Windows is to be called: an offer is published and not yet
; taken back, its VxD has given an entry, and Windows has not ended (1606h, before the
; chain: a handler there may use a disk). Any one alone is no reason to jump.
ho_gone         db 0                    ; 1606h seen: until the next offer is published
rdcu_vxd_here:
        cmp byte [cs:ho_gone], 1
        je .x
        cmp dword [cs:ho_active], 0
        je .x
        cmp word [cs:ho_result + RDHO_RESULT.v86_entry + 2], 0
.x:     ret

; Called after a successful stop or read-only /WIN classification. Keep the
; previous ES:BX in the chain and publish the state after initializing the result.
rdcu_ho_publish:
        cmp byte [cs:ho_dma_declined], 0        ; so it is with /NOVXD too
        jne .done
        cmp byte [cs:ho_target], 0
        je .done
        call rdcu_ho_extent_ok
        jc .done
        mov [cs:ho_next], bx
        mov [cs:ho_next+2], es
        mov word [cs:ho_block + RDHO_HEADER.mouse + RDHO_FAR.offset], mq_flags
        mov word [cs:ho_block + RDHO_HEADER.mouse + RDHO_FAR.segment], cs
        mov word [cs:ho_block + RDHO_HEADER.mouse_size], RDHO_MOUSE_SIZE
        push eax
        ; The serial area's offset for Windows' driver, 0 where DOS serves no serial
        ; port; the driver says in the area's flags that it serves them.
        xor ax, ax
        cmp word [cs:res_end], ser_area_end
        jb .noser
        and byte [cs:ser_area+SA_FLAGS], 0FFh ^ SAF_WIN
        test byte [cs:ser_area+SA_FLAGS], SAF_NOSER
        jnz .noser
        mov ax, ser_area
.noser: mov [cs:ho_block + RDHO_BLOCK.reserved], ax
        push cx
        push di
        push cs
        pop es
        mov di, ho_result
        xor eax, eax
        mov cx, RDHO_RESULT_size / 4
        cld
        rep stosd
        mov eax, [cs:ho_block + RDHO_HEADER.generation]
        mov [cs:ho_active], eax
        mov [cs:ho_result + RDHO_RESULT.generation], eax
        mov byte [cs:ho_gone], 0
        mov byte [cs:ho_block + RDHO_HEADER.state], RDHO_OFFERED
        mov bx, ho_sis
        pop di
        pop cx
        pop eax
.done:  mov byte [cs:ho_pass], 0
        ret

; Terminal takeback requires proof for every eligible controller. A
; verified fence must be installed in the image's restart filter first.
rdcu_ho_revoke:
        push eax
        mov word [cs:ho_route], RDCU_ROUTE_DOS
        mov eax, [cs:ho_active]
        test eax, eax
        jz .absent
        cmp eax, [cs:ho_block + RDHO_HEADER.generation]
        jne .stop
        cmp byte [cs:ho_block + RDHO_HEADER.state], RDHO_OFFERED
        jne .stop
        cmp eax, [cs:ho_result + RDHO_RESULT.generation]
        jne .stop
        cmp byte [cs:ho_result + RDHO_RESULT.phase], RDHO_EXIT
        je .terminal
        cmp byte [cs:ho_result + RDHO_RESULT.phase], RDHO_RUNNING
        jae .stop
        ; Before Running the VxD touches no controller (rdcuvrun.c) and leaves the payload
        ; untouched. Pending: Windows ended its start before the VxD came to its own.
        push bx
        mov bx, RDHO_RESULT.phase + 1
.untouched:
        cmp byte [cs:ho_result + bx], 0
        jne .changed
        inc bx
        cmp bx, RDHO_RESULT_size
        jb .untouched
        pop bx
.queue_cleanup:
        mov byte [cs:ho_dma_pending], 1
        jmp .ok
.changed:
        pop bx
        jmp .stop
.terminal:
        call rdcu_ho_terminal_exit
        jc .stop
        jmp .queue_cleanup
.absent:
        ; A reservation that was never published needs no VxD result.
        cmp word [cs:ho_dma_handle], 0
        jne .queue_cleanup
.ok:
        clc
        jmp .clear
.stop:  stc
.clear: mov byte [cs:ho_block + RDHO_HEADER.state], RDHO_REVOKED
        pushf
        xor eax, eax
        mov [cs:ho_block + RDHO_HEADER.generation], eax
        mov [cs:ho_block + RDHO_HEADER.mouse], eax
        mov [cs:ho_block + RDHO_HEADER.mouse_size], ax
        mov [cs:ho_active], eax
        mov [cs:ho_result + RDHO_RESULT.generation], eax
        mov [cs:ho_result + RDHO_RESULT.v86_entry], eax
        popf
        pop eax
        jc .done
        call rdcu_ho_dma_release
.done:
        ret

; Record 0010, section 22.5. The VxD answers SAFE only when every controller it could start
; is clean, and each of those rows says so here. A row it could not start says nothing.
rdcu_ho_terminal_exit:
        push eax
        push ebx
        push cx
        cmp word [cs:ho_dma_handle], 0
        je .bad
        cmp byte [cs:ho_dma_locked], 1
        jne .bad
        cmp dword [cs:ho_block + RDHO_BLOCK.dma_bytes], RDHO_DMA_KB * 1024
        je .sized
        cmp dword [cs:ho_block + RDHO_BLOCK.dma_bytes], RDHO_DMA_DOCK_KB * 1024
        jne .bad
.sized:
        cmp byte [cs:ho_result + RDHO_RESULT.terminal], RDHO_EXIT_SAFE
        jne .bad
        cmp word [cs:ho_result + RDHO_RESULT.reserved0], 0
        jne .bad
        cmp dword [cs:ho_result + RDHO_RESULT.v86_entry], 0
        jne .bad
        cmp dword [cs:ho_result + RDHO_RESULT.reason], 0
        jne .bad
        mov cx, [cs:ho_block + RDHO_BLOCK.eligible]
        mov bx, ho_result + RDHO_RESULT.pci
.row:   xor eax, eax                    ; RDHO_UNTOUCHED
        shr cx, 1
        jnc .want
        mov ax, RDHO_CLEAN | RDHO_IRQ_PROVED
.want:  cmp [cs:bx], eax
        jne .bad
        add bx, 4
        cmp bx, ho_result + RDHO_RESULT_size
        jb .row
        clc
        jmp short .out
.bad:   stc
.out:   pop cx
        pop ebx
        pop eax
        ret

%ifdef RDCU_WIN_TRACE
; Diagnostic SYS only. Use CS strings and 16-bit registers on the DOS stack.
; The first two entries print the caller's CX and far pointer without changing them.
win_trace_stop:
        pushf
        push ax
        push dx
        cmp bx, ho_sis
        jne .log
        mov ax, es
        mov dx, cs
        cmp ax, dx
        jne .log
        ; A returned SIS also implies that the DOS stop succeeded.
        call win_trace_regs
        mov si, win_trace_sis
.log:   pop dx
        pop ax
        popf
win_trace_regs:
        pushf
        push ax
        call e9_str
        mov si, win_trace_cx
        call e9_str
        mov ax, cx
        call win_trace_word
        mov si, win_trace_esbx
        call e9_str
        mov ax, es
        call win_trace_word
        mov al, ':'
        call e9_chr
        mov ax, bx
        call win_trace_word
        jmp win_trace_line

; The way of the driver's requests as this broadcast comes, before anything is done for it.
win_trace_way:
        pushf
        push ax
        call e9_str
        mov ax, [cs:ho_route]
        call win_trace_word
        jmp win_trace_line

; The version Windows gave at 1605h, in DI.
win_trace_di:
        pushf
        push ax
        call e9_str
        mov ax, [cs:ho_winver]
        call win_trace_word
        jmp win_trace_line

win_trace_end:
        pushf
        push ax
        call e9_str
        mov ax, [cs:ho_block + RDHO_HEADER.generation + 2]
        call win_trace_word
        mov ax, [cs:ho_block + RDHO_HEADER.generation]
        call win_trace_word
        mov si, win_trace_phase
        call e9_str
        mov al, [cs:ho_result + RDHO_RESULT.phase]
        call win_trace_byte
        mov si, win_trace_target
        call e9_str
        mov al, [cs:ho_block + RDHO_HEADER.target]
        call win_trace_byte
win_trace_line:
        mov si, e9_crlf
        call e9_str
        pop ax
        popf
        ret

win_trace_word:
        push ax
        mov al, ah
        call win_trace_byte
        pop ax
win_trace_byte:
        push ax
        shr al, 1
        shr al, 1
        shr al, 1
        shr al, 1
        call .digit
        pop ax
.digit: and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .out
        add al, 7
.out:   jmp e9_chr

win_trace_enter   db 'RDCUWIN: 1605h entry', 0
win_trace_route   db 'RDCUWIN: route at 1605h ', 0
win_trace_dimsg   db 'RDCUWIN: 1605h DI=', 0
%ifdef RDCU_TEST_HO20
win_trace_prior   db 'RDCUWIN: 1605h prior', 0
%endif
win_trace_chained db 'RDCUWIN: 1605h return chained', 0
win_trace_refused db 'RDCUWIN: 1605h return refused', 0
win_trace_stopped db 'RDCUWIN: 1605h return stopped', 0
win_trace_sis     db 'RDCUWIN: 1605h return SIS returned', 0
win_trace_ending  db 'RDCUWIN: 1606h entry generation=', 0
win_trace_cx      db ' CX=', 0
win_trace_esbx    db ' ES:BX=', 0
win_trace_phase   db ' phase=', 0
win_trace_target  db ' target=', 0
%endif
