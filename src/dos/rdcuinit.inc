; rdcuinit.inc - RDCUDOS.SYS, the first to third milestones: the shell's own
; init part.
;
; Written new in rdc-usb-dos (design record 0002, sections 4.1, 4.3 and 4.4);
; not from WINUSB. Included by rdcudos.asm after setup_pm, in the part given back
; to DOS at the end of INIT.
;
; What it holds:
;   rdcu_xmsver    the XMS driver's version (XMS function 00h)
;   rdcu_params    the init entry's flags, the linear address of the shell's
;                  statistics and of the boot summary's buffer, and the PCI
;                  BIOS's last bus and mechanism, before the init entry is called;
;                  and INT 08h hooked, so that int08 counts IRQ0s from before the
;                  PIT clock's epoch (record 0002, section 4.4); its polls wait
;                  for polls_on
;   rdcu_report    after the init entry: the self-test entry, the pattern it
;                  wrote read back through the XMS driver's own view of the block
;                  (XMS function 0Bh: record 0002, section 2, asks for this
;                  check), and the lines of what was found; then the boot loop;
;                  CF set on a failure
;   rdcu_usbboot   the boot loop of the second milestone (record 0002, section
;                  4.3) and the summary's lines
;   rdcu_bootdisk  the disk DOS started from not read through the BIOS: INIT fails
;                  before the take-over (record 0002, section 4.12)
;   rdcu_fail      the failure path: the shut down entry, INT 08h put back, the
;                  block kept, allocated and locked, where the entry says a
;                  controller's halt was not proven (record 0002, section 4.13),
;                  else unlocked and freed; INIT failed
;   rdcu_hdr_check the image's header at loading: the core contract's version
;                  and the core window, two page tables since design record
;                  0042, section 3.3 (record 0002, section 4.14); called by
;                  load_core
;   rdcu_switches  the switches read here, before load_core: /RTC, /R:n and
;                  /POOL:n, the pool's size (record 0002, section 2; roadmap
;                  question 31), kept in rdcu_pool for load_core and setup_pm;
;                  and /HC: and /NOHC:, their lists copied as written into hcsw
;                  (design record 0008, section 10.5; question 565)
;   rdcu_hcsw_fill the rest of hcsw, from rdcu_params: with /NOMSC,
;                  each BIOS disk's EDD 3.0 buffer
; Every line printed is a draft: user-visible wording is the maintainers'.

                align 4
; struct rdcu_report_io (rdcutest.h): the facts of the proof's lines, which the image
; words (rp_text; record 0002, section 4.50)
rp_io:
init_ret_v      dd 0                    ; +0  the init entry's result
test_ret_v      dd 0                    ; +4  the self-test entry's
rp_test_lin     dd 0                    ; +8  test_res, linear
xms_ver         dw 0                    ; +12
xms_rev         dw 0                    ; +14
rp_emb_kb       dd 0                    ; +16
rp_emb_phys     dd 0                    ; +20
rp_pd_phys      dd 0                    ; +24
rp_img          dd 0                    ; +28 the image's bytes with BSS and stack
rp_a20          db 0                    ; +32 a20_local
rp_vcpi         db 0                    ; +33 vcpi_ok
vcpi_ver        dw 0                    ; +34
xview_ok        dd 0                    ; +36
rp_seg          dw 0                    ; +40
rp_res          dw 0                    ; +42 the bytes kept resident
rp_text_lin     dd 0                    ; +44 the text: sum_buf, linear
rp_text_size    dd SUM_MAX              ; +48
%if $ - rp_io != 52
%error rp_io differs from struct rdcu_report_io
%endif
%if RDCU_API_V09
rdcu_xferpool   dd RDCU_INI_DOSXFERPOOLKB_DEFAULT * 1024
%endif
rdcu_pool       dd CORE_POOL            ; the pool's bytes: CORE_POOL, or /POOL:n (rdcu_switches)
test_res        times 12 dd 0           ; struct rdcu_test (rdcutest.h)
xchk_buf        times 256 db 0
SUM_MAX         equ 2048
INI_SCAN        equ 1
INI_REAL        equ 2
INI_ROW_SIZE    equ rdcu_ini_row_size
INI_SOURCE      equ rdcu_ini_row.source
INI_WINDOW_SIZE equ 512
INI_KEY_SIZE    equ 18
INI_NAME        equ 0
INI_RECIPE      equ 2
INI_KIND        equ 6
INI_FLAGS       equ 7
INI_MIN         equ 8
INI_MAX         equ 12
INI_LIST        equ 16
INI_LINE_MAX    equ 255
INI_FILE_MAX    equ 65536

; the switch results of the settings file's passes (record 0050, section 15), which kept
; them in the boot summary's buffer until that buffer moved into settbuf (record 0002,
; section 4.50): they live from the first pass, before load_core, past the second
ini_rows        times RDCU_INI_KEY_COUNT * INI_ROW_SIZE db 0

msg_notinst     db DRVNAME, ': not installed', 13, 10, '$'

; one character (AL) to port E9h, and to DOS while the screen is not quiet (record
; 0002, section 4.10): the log has every line whatever the screen shows
rp_chr: push ax
        push dx
        out 0E9h, al
        cmp byte [cs:quiet], 0
        jne .q
        mov dl, al
        mov ah, 02h
        int 21h
.q:     pop dx
        pop ax
        ret

; The first milestone's proof is on the screen with /V only (record 0002, section
; 4.10): the report is quiet from its first line unless /V is set, and the quiet byte
; is put back at its end, unless an error was printed meanwhile, which turns the
; quiet mode off so that what follows it is seen (print, .err).
quiet_was       db 0FFh                 ; the quiet byte kept while the report is quiet; FFh: not kept
rp_quiet_on:
        test dword [p_opts], OPT_VERBOSE
        jnz .x
        push ax
        mov al, [quiet]
        mov [quiet_was], al
        mov byte [quiet], 1
        pop ax
.x:     ret
rp_quiet_back:
        cmp byte [quiet_was], 0FFh
        je .x
        cmp byte [quiet], 0
        je .x
        push ax
        mov al, [quiet_was]
        mov [quiet], al
        pop ax
.x:     ret

; EAX in decimal
rp_dec: pushad
        mov ecx, 10
        xor bx, bx
.d:     xor edx, edx
        div ecx
        push dx
        inc bx
        test eax, eax
        jnz .d
.o:     pop ax
        add al, '0'
        call rp_chr
        dec bx
        jnz .o
        popad
        ret

; EAX in hexadecimal, CX digits
rp_hex: pushad
        mov ebx, eax
        mov dx, cx
        mov cx, 8
        sub cx, dx
        shl cx, 2
        rol ebx, cl                     ; the wanted digits to the top
        mov cx, dx
.l:     rol ebx, 4
        mov al, bl
        and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .p
        add al, 7
.p:     call rp_chr
        loop .l
        popad
        ret

rp_eol: push dx
        mov dx, msg_crlf
        call print
        pop dx
        ret

rdcu_xmsver:
        mov ah, 00h
        call far [xmsentry]
        mov [xms_ver], ax
        mov [xms_rev], bx
        ret

; The shell's request stack and IRQ stack filled with RDCU_STK_FILL (rdcutest.h),
; so that the image can read how deep each has been (design record 0004, section
; 5.12). Called from rdcu_params, before INT 08h is hooked: nothing is on the IRQ
; stack yet. INIT itself runs on the request stack (interrupt, rdcudos.asm), so of
; that one only the dwords below SP are filled; the rest counts as used.
RDCU_STK_FILL   equ 53535353h
rdcu_stk_fill:
        pushf
        cli
        pushad
        push es
        push cs
        pop es
        cld
        mov eax, RDCU_STK_FILL
        mov di, irq_stack
        mov cx, (irq_stack_top - irq_stack) / 4
        rep stosd
        mov cx, (rq_stack_top - rq_stack) / 4
        mov bx, ss
        mov dx, cs
        cmp bx, dx
        jne .rq                         ; not on it: the whole of it
        mov bx, sp
        cmp bx, rq_stack
        jb .rq
        cmp bx, rq_stack_top
        ja .rq
        sub bx, rq_stack
        shr bx, 2
        mov cx, bx                      ; the whole dwords below SP
.rq:    mov di, rq_stack
        rep stosd
        pop es
        popad
        popf
        ret

rdcu_params:
        mov eax, [drv_lin]
        add eax, st_block
        mov [p_shell_lin], eax
        mov eax, [drv_lin]              ; the stack do_poll was entered on, for the RTC's cross-check (record 0002, section 4.22)
        add eax, irq_ss
        mov [st_irqstk], eax
        mov al, [vcpi_ok]               ; resident for the gate (rdcuwin.inc; record 0002, section 4.17)
        mov [gate_vcpi], al
%if RDCU_API_V09
        push es
        xor dx, dx
        mov es, dx
        mov edx, [es:67h*4]
        mov [gate_vcpi_vec], edx
        pop es
%endif
        mov ax, 3305h                   ; the drive DOS started from, for Windows' start (rdcuwin.inc; question 104)
        xor dx, dx
        int 21h
        mov [ho_bootdl], dl
        xor eax, eax
        cmp byte [vcpi_ok], 0
        je .f1
        or al, 1                        ; RDCU_PF_V86
.f1:    cmp byte [have_tsc], 0
        je .f2
        or al, 2                        ; RDCU_PF_TSC
.f2:
%if RDCU_API_V09
        ; Bytes shifted by four give pages in bits 16 and above.
        mov edx, [xfer_reserved]
        shl edx, 4
        or eax, edx
%endif
        mov [p_flags], eax
        ; the second milestone (record 0002, section 4.3): the boot summary's buffer,
        ; and the PCI BIOS's last bus and mechanism (INT 1Ah B101h)
        mov eax, [drv_lin]
        add eax, sum_buf
        mov [p_text_lin], eax
        mov dword [p_text_size], SUM_MAX
        pushad
        push es
%ifdef RDCU_TEST_HO21
        mov si, e9_ho_pci_probe
        call e9_str
%endif
        mov ax, 0B101h
        xor edi, edi
        int 1Ah
        jc .nopci
        test ah, ah
        jnz .nopci
        cmp edx, 20494350h              ; 'PCI '
        jne .nopci
        movzx ecx, cl
        mov [p_pci_last], ecx
        movzx eax, al
        mov [p_pci_mech], eax
.nopci: pop es
        popad
        ; the fourth milestone (record 0002, section 4.5): the control block, the request
        ; blocks, the INT 13h service's map and the BIOS disks' sectors, by linear address
        mov eax, [cb+CB_CBLIN]
        mov [p_cb_lin], eax
        mov eax, [drv_lin]
        add eax, req_dos
        mov [p_req_dos_lin], eax
        mov eax, [drv_lin]
        add eax, req_i13
        mov [p_req_i13_lin], eax
        mov eax, [drv_lin]
        add eax, i13disk
        mov [p_i13map_lin], eax
        mov eax, [drv_lin]
        add eax, bios_in
        mov [p_bios_lin], eax
        mov eax, [drv_lin]              ; the 8042 queue's block (record 0003, section 2)
        add eax, kq_head
        mov [p_kq_lin], eax
%if RDCU_API_V09
        mov eax, [drv_lin]              ; record 0049, section 3: resident pointer block
        add eax, ptr_res
        mov [p_ptr_lin], eax
%endif
        mov eax, [drv_lin]              ; the interface's request block and kept answer (record 0007)
        add eax, api_req
        mov [p_api_lin], eax
        call rdcu_hcsw_fill             ; design record 0008, section 10.5: the block of the controllers left
        mov eax, [drv_lin]
        add eax, hcsw
        mov [p_hcsw_lin], eax
        mov eax, [drv_lin]              ; the hand-over's block (design record 0017, section 10.5)
        add eax, hand
        mov [p_hand_lin], eax
        test byte [p_own], SW_WIN
        jnz .noser
        test byte [p_own], SW_NOSER
        jnz .noser
        mov al, [ser_first]
        mov [ser_area+SA_FIRST], al
        call ser_setup                  ; publish the COM numbers before the image attaches a port
        mov eax, [drv_lin]
        add eax, ser_area
        mov [p_ser_area_lin], eax
        mov eax, [drv_lin]
        add eax, req_ser
        mov [p_req_ser_lin], eax
        jmp short .irq
.noser: mov word [res_end], ser_part
        test byte [p_own], SW_WIN
        jnz .noirq
.irq:   test byte [p_own], SW_IRQ       ; stage 4's part kept resident and its block handed over,
        jz .noirq                       ; with /IRQ only (rdcuirqs.inc; design record 0004, section 14.9)
        mov word [res_end], resident_end
        mov eax, [drv_lin]
        add eax, irq_blk
        mov [p_irq_lin], eax
.noirq:
        call api_bounds
        call rdcu_stk_fill              ; the shell's two stacks, for their high-water marks (record 0004, section 5.12)
        mov eax, [drv_lin]
        add eax, rq_stack
        mov [st_stacks], eax
        ; INT 08h hooked now, before the init entry: its count of IRQ0s is the PIT
        ; clock's N from before the clock's epoch (record 0002, section 4.4)
        mov al, 08h
        mov di, old08
        mov dx, int08
        call hook
        ret

; Use the numbers assigned by ser_setup, even when no adapter has arrived yet.
show_serial:
        cmp dword [p_ser_area_lin], 0
        je .x
        cmp byte [quiet], 0
        jne .x
        mov dx, msg_serial
        call print
        mov si, ser_area+SA_PORTS
.p:     mov dx, msg_serial_com
        call print
        movzx eax, byte [si+SP_COM]
        call rp_dec
        add si, SER_PB
        cmp si, ser_area+SA_PORTS+SER_N*SER_PB
        jb .p
        call rp_eol
.x:     ret
msg_serial      db DRVNAME, ': USB serial ports as$'
msg_serial_com  db ' COM$'

; The mixer settings file (design record 0035, section 5; new assembly, D43): RDCUSND.VOL
; beside RDCUCORE.BIN, read into settbuf (SETT_MAX bytes) in the INIT part while INIT still
; holds it. The buffer is the driver's own, whatever DEVICEHIGH leaves, so a file of up to
; SETT_MAX bytes is read whole and nothing of it is cut short. At most SETT_MAX bytes are
; read; a file absent, or longer than that, is no error. The text and its path are given to
; the image in params, whose init entry is called next; the parser in the image
; (src/common/rdcuini.c) makes the records.
SETT_MAX        equ 8448                ; 8 KB (record 0035, section 5) and 256 bytes for the keys of record 0055
SETT_PATH_MAX   equ 128                 ; RDCU_FN_AUD_VOLS 2 (record 0035, section 13.8)
setname         db 'RDCUSND.VOL', 0
SETT_NAME_LEN   equ $ - setname
setpath         times SETT_PATH_MAX db 0
setrel          times 96 db 0           ; the pathbuf prefix and a name of the same length
; DS:SI names an adjacent file (SETT_NAME_LEN bytes). DS:BP is the
; absolute path buffer. DX names the path to open, CF marks a relative path.
rdcu_side_path:
        push si
        ; Keep the load-time spelling for the read if the absolute path cannot be made.
        mov si, pathbuf
        xor bx, bx
.scan:  lodsb
        test al, al
        jz .dir
        cmp al, ':'
        je .sep
        cmp al, '\'
        jne .scan
.sep:   mov bx, si
        sub bx, pathbuf
        jmp .scan
.dir:   mov si, pathbuf
        mov di, setrel
        mov cx, bx
        rep movsb
        pop si
        mov cx, SETT_NAME_LEN
        rep movsb
        add bx, SETT_NAME_LEN

        mov si, setrel
        mov di, bp
        cmp word [si], 5C5Ch            ; UNC names already have their root
        je .tail
        cmp byte [si+1], ':'
        jne .current
        lodsb
        add si, 1
        sub bx, 2
        jmp .drive
.current:
        mov ah, 19h
        int 21h
        add al, 'A'
.drive: stosb
        mov dl, al
        and dl, 1Fh                    ; DOS function 47h numbers A: as 1
        mov al, ':'
        stosb
        cmp byte [si], '\'
        je .tail
        mov al, '\'
        stosb
        push si
        mov si, di
        mov ah, 47h
        int 21h
        pop si
        jc .relative
        cmp byte [di], 0
        je .tail
.cwd:   inc di
        cmp byte [di], 0
        jne .cwd
        mov al, '\'
        stosb
.tail:  mov ax, di
        sub ax, bp
        add ax, bx
        cmp ax, SETT_PATH_MAX
        ja .relative
        mov cx, bx
        rep movsb
        mov dx, bp
        clc
        ret
.relative:
        mov byte [ds:bp], 0           ; keep the read, give the writers no path
        mov dx, setrel
        stc
        ret

; Pool refusal depends on the image size and XMS at load time.
%macro ini_pool_default 3
        cmp byte [ini_rows + %1 * INI_ROW_SIZE + INI_SOURCE], RDCU_INI_FILE
        jne %%unchanged
        mov word [ini_rows + %1 * INI_ROW_SIZE + INI_SOURCE], RDCU_INI_DROPPED
        mov dword [%2], %3
        clc
        ret
%%unchanged:
        stc
        ret
%endmacro

ini_base_default:                       ; CF set: the pool was not the settings file's
        call ini_base_dropped
        jc .x
        call ini_pool_parts             ; the size an omitted setting has
        clc
.x:     ret
ini_base_dropped:
        ini_pool_default RDCU_INI_DOSPOOLKB_ID, rdcu_pool, CORE_POOL
%if RDCU_API_V09
ini_xfer_default:
        ini_pool_default RDCU_INI_DOSXFERPOOLKB_ID, rdcu_xferpool, RDCU_INI_DOSXFERPOOLKB_DEFAULT * 1024
%endif

; The pool where no /POOL:n and no line of the settings file names one (design
; record 0055, section 5): with sound and cameras both left out, by the number
; of xHCI controllers, one more counted where Thunderbolt is served, since one
; can arrive later: none 1,536 KB, one 2,560 KB. Else the default stands, as it
; does with /PCIHP, which can bring controllers later, and where the PCI BIOS
; does not say how many there are. Run before the header's check, which holds
; the pool to the window.
ini_pool_auto:
        cmp byte [ini_rows + RDCU_INI_DOSPOOLKB_ID * INI_ROW_SIZE + INI_SOURCE], 0
        jne ini_pool_parts.x
ini_pool_parts:
        mov al, [p_own]
        and al, SW_NOSND | SW_NOCAM
        cmp al, SW_NOSND | SW_NOCAM
        jne .x
        test byte [p_opts2], OPT2_PCIHP
        jnz .x
        pushad
        xor si, si                      ; the xHCI controllers found, to two
.find:  mov ax, 0B103h                  ; PCI BIOS: find a device of a class
        mov ecx, 0C0330h
        int 1Ah
        jc .end
        test ah, ah                     ; a BIOS with no PCI answers with AH as it was
        jnz .keep
        inc si
        cmp si, 2
        jb .find
        jmp .count
.end:   cmp ah, 86h                     ; "device not found": the count is whole
        jne .keep
.count: test byte [p_opts2], OPT2_NOTB
        jnz .size
        inc si
.size:  cmp si, 1
        ja .keep
        mov eax, 1536 * 1024
        jb .set
        mov eax, 2560 * 1024
.set:   mov [rdcu_pool], eax
.keep:  popad
.x:     ret

ini_pool_alloc:
        call core_emb_alloc
        jnc .done
        cmp word [emb_handle], 0
        jne .failed                     ; ordinary cleanup owns a block we could not free
%if RDCU_API_V09
        call ini_xfer_default
        jnc .drop_base
%endif
        call ini_base_default
        jnc .retry
.done:  ret
.failed:
        stc
        ret
%if RDCU_API_V09
.drop_base:
        call ini_base_default
%endif
.retry: jmp core_emb_alloc

RDCU_POOL_MIN   equ RDCU_INI_DOSPOOLKB_MIN      ; /POOL:n's least, the default (question 209), and most, in KB (record 0002, section 4.26; design record 0037, step 3; design record 0042, section 3.3)
; Change the pool maximum only in the RdcUsbDosPoolKB row of rdcusb-keys.txt,
; then run scripts/gen-ini-template.py. Never edit RDCU_POOL_MAX here.
RDCU_POOL_MAX   equ RDCU_INI_DOSPOOLKB_MAX      ; under what the 8 MB window leaves the image, with room for later parts (docs/testing/build-checks.md; before it 6720, what the window left to 64 KB (docs/testing/dos-audio-size.md); 6784 for the sound cores, record 0035, question 1028, and 6976 for UAS, design record 0046, section 5, question 1147; before it 7040 for the serial bridges, design record 0016, section 13.8, question 1180; 7104 with rdc-usb-core's src/xhci at contract 0.41, record 0042, section 3.3, question 1081; before it 3136 in the 4 MB window, record 0037, question 998, and 3392, record 0034, questions 928 and 966)
; The mixer read overwrites this workspace once both passes return.
%macro rdcu_ini_workspace 0
rdcu_ini_option_names
ini_phase       db 0
ini_skip        db 0
ini_options     dd 0
ini_handle      dw 0
ini_total       equ ini_io + rdcu_ini_io.bytes
ini_hash        equ ini_io + rdcu_ini_io.hash
ini_lineno      equ ini_io + rdcu_ini_io.line
ini_chars       dw 0
ini_bom_checked db 0
ini_section     db 0                   ; 0 before a header, 1 RdcUsb, 2 other
ini_key_text    dw 0
ini_value_text  dw 0
ini_value       dd 0

ini_path        times SETT_PATH_MAX db 0
ini_pass        db 1
ini_unavailable db 0
ini_unavailable_msg db "settings file diagnostics unavailable", 13, 10, "$"
ini_text        times RDCU_INI_TEXT_SIZE + 10 db 0
ini_io          times rdcu_ini_io_size db 0
ini_window      equ mbrbuf
ini_line        equ ini_window + INI_WINDOW_SIZE
INI_DIAGS_OFF   equ INI_WINDOW_SIZE + INI_LINE_MAX + 2
ini_diags       equ ini_window + INI_DIAGS_OFF
        times -((INI_DIAGS_OFF + RDCU_INI_CONSOLE_SIZE > SETT_MBR_SHARE) & 1) db 0

rdcu_ini_options:
        cld
        les si, [cmdline]
        call rdcu_driver_path
        mov [ini_options], si
        mov [ini_options+2], es
        mov byte [ini_phase], INI_SCAN
        call parse_cmdline
        les si, [ini_options]
        call rdcu_switches              ; only Windows selectors for the refusal check
        push ds
        pop es
        call ini_read
        call ini_win_policy
        mov byte [ho_switches], 0
        mov byte [ho_target], 0
        call ini_emit
        call ini_apply
        jmp rdcu_core_path

ini_apply:
        mov byte [ini_phase], 0
        push ds
        pop es
        mov si, ini_text
        call parse_cmdline
        mov si, ini_text
        call rdcu_switches
        mov byte [ini_phase], INI_REAL
        les si, [ini_options]
        call parse_cmdline
        les si, [ini_options]
        call rdcu_switches
        push ds
        pop es
        ret

rdcu_ini_late:
        mov byte [ini_pass], 2
        mov eax, [drv_lin]
        mov edx, eax
        add edx, ini_rows
        mov [ini_io+rdcu_ini_io.rows], edx
        add eax, ini_text
        mov [ini_io+rdcu_ini_io.output], eax
        mov byte [ini_io+rdcu_ini_io.event], RDCU_INI_STREAM_BEGIN
        call ini_image_call
        jc .fallback
        call ini_read
        cmp byte [ini_unavailable], 0
        jne .fallback
        mov byte [ini_io+rdcu_ini_io.event], RDCU_INI_STREAM_EMIT
        call ini_image_call
        jc .fallback
        ; END needs the real-line overrides. Keep the pre-core state until
        ; the image has accepted the result.
        push dword [p_mspeed]
        push dword [p_opts]
        push dword [p_opts2]
        push dword [p_own]
        push word [ser_first]
        push word [fp_want]
        push word [rtc_cond]
        call ini_apply
        mov byte [ini_io+rdcu_ini_io.event], RDCU_INI_STREAM_END
        call ini_image_call
        jc .restore
        add sp, 22
        mov [p_ini_lin], eax
        mov eax, [ini_io+rdcu_ini_io.size]
        mov [p_ini_len], eax
        jmp .clear
.restore:
        pop word [rtc_cond]
        pop word [fp_want]
        pop word [ser_first]
        pop dword [p_own]
        pop dword [p_opts2]
        pop dword [p_opts]
        pop dword [p_mspeed]
.fallback:
        xor eax, eax
        mov dword [p_ini_lin], RDCU_INI_UNAVAILABLE
        mov [p_ini_len], eax
        mov [ini_io+rdcu_ini_io.size], eax
        mov [ini_text], al
        cmp byte [quiet], 0
        jne .real
        mov dx, ini_unavailable_msg
        call print
.real:  call ini_apply
.clear: mov di, ini_rows
        xor ax, ax
        mov cx, RDCU_INI_KEY_COUNT * INI_ROW_SIZE / 2
        rep stosw
        ret

ini_image_call:
        push ebx
        xor eax, eax
        mov byte [ini_diags], '$'
        cmp byte [quiet], 0
        jne .call
        mov eax, [drv_lin]
        add eax, ini_diags
.call:  mov [ini_io+rdcu_ini_io.console], eax
        mov eax, [drv_lin]
        add eax, ini_io
        mov [p_ini_lin], eax
        mov dword [p_params_magic], RDCU_INI_STREAM_MAGIC
        mov ebx, [drv_lin]
        add ebx, params
        xor eax, eax                    ; RDCU_E_INIT, with the stream parameter mark
        call callcore
        mov dword [p_params_magic], RDCU_PARAMS_MAGIC
        cmp eax, -1
        je .failed
        cmp byte [ini_diags], '$'
        je .done
        pushad
        mov dx, ini_diags
        call print
        popad
.done:  pop ebx
        clc
        ret
.failed:
        mov byte [ini_unavailable], 1
        pop ebx
        stc
        ret

ini_mark_token:
        pushad
        mov si, ini_option_names
.next:  lodsb
        cmp al, RDCU_INI_NO_KEY
        je .reject
        mov bl, al
        lodsb
        mov bh, al
        mov di, tok
.match: lodsb
        cmp al, [di]
        jne .skip
        inc di
        test al, al
        jnz .match
        cmp bh, [ini_pass]
        jne .reject
        cmp byte [ini_phase], INI_REAL
        jne .out
        movzx bx, bl
        imul bx, INI_ROW_SIZE
        cmp bx, RDCU_INI_DISABLECONTROLLERS_ID * INI_ROW_SIZE
        jne .mark
        cmp byte [ini_rows+bx+INI_SOURCE], RDCU_INI_FILE
        jne .mark
        and dword [p_opts], ~(OPT_NOUHCI | OPT_NOOHCI | OPT_NOEHCI | OPT_NOXHCI)
.mark: mov byte [ini_rows+bx+INI_SOURCE], RDCU_INI_SWITCH
        mov eax, 1
        cmp bx, RDCU_INI_DEBUGLEVEL_ID * INI_ROW_SIZE
        jne .mask
        mov eax, 3
.mask:  cmp bx, RDCU_INI_DISABLECONTROLLERS_ID * INI_ROW_SIZE
        jne .store
        mov eax, [p_opts]
        or eax, edx
        ; The INI mask orders controller types from UHCI through xHCI.
        xor edx, edx
        shr eax, 18
        mov cx, 4
.reverse:
        shr eax, 1
        adc edx, edx
        loop .reverse
        mov eax, edx
        and eax, 15
.store: mov [ini_rows+bx+rdcu_ini_row.value], eax
        jmp .out
.skip:  test al, al
        jz .next
        lodsb
        jmp .skip
.out:   popad
        clc
        ret
.reject: popad
        stc
        ret

ini_read:
        mov word [ini_lineno], 1
        mov word [ini_chars], 0
        mov word [ini_bom_checked], 0
        xor eax, eax
        mov [ini_total], eax
        mov [ini_hash], eax
        mov word [ini_io+rdcu_ini_io.status], RDCU_INI_SKIPPED
        mov byte [ini_io+rdcu_ini_io.long_file], 0
        cmp byte [ini_skip], 0
        jne .done
        cmp byte [ini_pass], 2
        je .open
        mov si, ini_name
        mov bp, ini_path
        call rdcu_side_path
        jnc .open
        mov si, dx
        mov di, ini_path
        call ini_copy_zero              ; the later mixer read reuses setrel
.open:  mov dx, ini_path
        movzx eax, dx
        add eax, [drv_lin]
        mov [ini_io+rdcu_ini_io.path], eax
        mov ax, 3D00h
        int 21h
        jc .open_error
        mov [ini_handle], ax
        mov word [ini_io+rdcu_ini_io.status], RDCU_INI_READ
.read:  mov bx, [ini_handle]
        mov dx, ini_window
        mov cx, INI_WINDOW_SIZE
        mov ah, 3Fh
        int 21h
        jc .read_error
        cmp ax, INI_WINDOW_SIZE
        ja .read_error
        test ax, ax
        jz .finish
        mov cx, ax
        mov si, ini_window
.byte:  cmp dword [ini_total], INI_FILE_MAX
        je .too_long
        inc dword [ini_total]
        lodsb
        movzx ebx, al
        rol dword [ini_hash], 5
        add [ini_hash], ebx
        cmp al, 1Ah
        je .finish
        cmp al, 10
        je .line
        mov bx, [ini_chars]
        cmp bx, INI_LINE_MAX + 1
        ja .next
        inc word [ini_chars]
        cmp bx, INI_LINE_MAX + 1
        je .next
        test al, al
        jnz .store_byte
        mov al, 7Fh
.store_byte:
        mov [ini_line+bx], al
        cmp bx, 2
        jne .next
        cmp byte [ini_bom_checked], 0
        jne .next
        mov byte [ini_bom_checked], 1
        cmp word [ini_line], 0BBEFh
        jne .next
        cmp al, 0BFh
        jne .next
        mov word [ini_chars], 0
        jmp .next
.line:  push si
        push cx
        call ini_parse_line
        pop cx
        pop si
        cmp byte [ini_unavailable], 0
        jne .close
        mov byte [ini_bom_checked], 1
        mov word [ini_chars], 0
        cmp word [ini_lineno], 0FFFFh
        je .next
        inc word [ini_lineno]
.next:  dec cx
        jnz .byte
        jmp .read
.too_long:
        mov byte [ini_io+rdcu_ini_io.long_file], 1
        jmp .close
.finish:
        cmp word [ini_chars], 0
        je .close
        call ini_parse_line
        jmp .close
.read_error:
        mov word [ini_io+rdcu_ini_io.status], RDCU_INI_FAILED
.close: mov bx, [ini_handle]
        mov ah, 3Eh
        int 21h
        jc .discard
        cmp word [ini_io+rdcu_ini_io.status], RDCU_INI_FAILED
        jne .done
.discard:
        mov word [ini_io+rdcu_ini_io.status], RDCU_INI_FAILED
.done:  cmp byte [ini_pass], 1
        jne .out
        mov eax, [ini_total]
        mov [ini_io+rdcu_ini_io.first_bytes], eax
        mov eax, [ini_hash]
        mov [ini_io+rdcu_ini_io.first_hash], eax
        mov eax, [ini_io+rdcu_ini_io.status]
        mov [ini_io+rdcu_ini_io.first_status], eax
        cmp ax, RDCU_INI_READ
        je .out
        mov di, ini_rows
        xor ax, ax
        mov cx, RDCU_INI_KEY_COUNT * INI_ROW_SIZE / 2
        rep stosw
.out:   ret
.open_error:
        mov word [ini_io+rdcu_ini_io.status], RDCU_INI_MISSING
        cmp ax, 2
        je .done
        cmp ax, 3
        je .done
        mov word [ini_io+rdcu_ini_io.status], RDCU_INI_FAILED
        jmp .done

ini_parse_line:
        mov bx, [ini_chars]
        test bx, bx
        jz .done
        cmp bx, INI_LINE_MAX + 1
        ja .long
        cmp byte [ini_line+bx-1], 13
        jne .length
        dec bx
.length:
        cmp bx, INI_LINE_MAX
        ja .long
        mov byte [ini_line+bx], 0
        mov si, ini_line
        call ini_blanks
        mov [ini_key_text], si
        mov al, [si]
        test al, al
        jz .done
        cmp al, ';'
        je .done
        cmp al, '#'
        je .done
        mov di, si
        ; Find the end of text, trimming blanks and a separated comment.
        xor dx, dx
.trim:  lodsb
        test al, al
        jz .trimmed
        cmp al, ' '
        je .blank
        cmp al, 9
        je .blank
        test dx, dx
        jz .take
        cmp al, ';'
        je .trimmed
        cmp al, '#'
        je .trimmed
.take:  mov di, si
        xor dx, dx
        jmp .trim
.blank: inc dx
        jmp .trim
.trimmed:
        mov byte [di], 0
        mov si, [ini_key_text]
        cmp byte [si], '['
        jne .setting
        cmp byte [di-1], ']'
        jne .setting
        mov di, ini_section_name
        call ini_equal
        mov al, 2
        jne .set_section
        dec ax
.set_section:
        mov [ini_section], al
.done:  ret
.long:  cmp byte [ini_section], 2
        je .done
        cmp byte [ini_pass], 2
        jne .done
        mov byte [ini_io+rdcu_ini_io.event], RDCU_INI_STREAM_LONG
        jmp ini_image_call
.setting:
        cmp byte [ini_section], 2
        je .done
        cmp byte [ini_pass], 2
        jne .early
        mov byte [ini_io+rdcu_ini_io.event], RDCU_INI_STREAM_LINE
        mov al, [ini_section]
        mov [ini_io+rdcu_ini_io.section], al
        movzx eax, si
        add eax, [drv_lin]
        mov [ini_io+rdcu_ini_io.text], eax
        jmp ini_image_call
.early: cmp byte [ini_section], 1
        jne .done
        mov di, si
.eq:    lodsb
        test al, al
        jz .no_value
        cmp al, '='
        je .value
        cmp al, ' '
        je .eq
        cmp al, 9
        je .eq
        mov di, si
        jmp .eq
.no_value:
        dec si
.value: mov byte [di], 0
        call ini_blanks
        mov [ini_value_text], si
        mov si, [ini_key_text]
        ; every key starts with RdcUsb, the section's name, which the table leaves out
        mov di, ini_section_name + 1
        mov cx, 6
.prefix:
        lodsb
        mov ah, [di]
        inc di
        or ax, 2020h
        cmp al, ah
        jne .unknown
        loop .prefix
        mov bx, rdcu_ini_keys
.key:   mov di, [bx+INI_NAME]
        call ini_equal
        je .found
        add bx, INI_KEY_SIZE
        cmp bx, rdcu_ini_keys_end
        jb .key
.unknown:
        ret
.found: imul di, [bx+4], INI_ROW_SIZE
        add di, ini_rows
        mov word [di+INI_SOURCE], 0
        xor eax, eax
        mov [di+rdcu_ini_row.value], eax
        mov [di+rdcu_ini_row.offered], eax
        mov ax, [ini_lineno]
        mov [di+rdcu_ini_row.line], ax
        mov si, [ini_value_text]
        cmp byte [si], 0
        je .done
        cmp byte [bx+INI_KIND], RDCU_INI_KIND_LIST
        je .list
        call ini_number
        jc .done
        mov [di+rdcu_ini_row.offered], eax
        mov [ini_value], eax
        cmp byte [bx+INI_KIND], RDCU_INI_KIND_ENUM
        je .enum
        cmp eax, [bx+INI_MIN]
        jb .low
        cmp eax, [bx+INI_MAX]
        ja .high
        cmp byte [bx+INI_KIND], RDCU_INI_KIND_FLAG
        jne .accept
        test eax, eax
        jnz .accept
        ret
.low:   mov eax, [bx+INI_MIN]
        jmp .range
.high:  mov eax, [bx+INI_MAX]
.range: test byte [bx+INI_FLAGS], RDCU_INI_CLAMP
        jz .done
        mov [ini_value], eax
        jmp .accept
.enum:  push di
        mov si, [bx+INI_RECIPE]
        call ini_choice
        pop di
        jc .done
        jmp .accept
.list:  call ini_check_list
        jc .done
        push di
        mov di, [bx+INI_LIST]
        mov si, [ini_value_text]
        call ini_copy_zero
        pop di
        xor eax, eax
        jmp .store
.accept:
        mov eax, [ini_value]
.store: mov [di+rdcu_ini_row.value], eax
        mov word [di+INI_SOURCE], RDCU_INI_FILE | (1 << 8)
%if !RDCU_API_V09
        cmp di, ini_rows + RDCU_INI_DOSXFERPOOLKB_ID * INI_ROW_SIZE
        jne .done
        mov word [di+INI_SOURCE], RDCU_INI_UNSUPPORTED
%endif
        ret

ini_section_name db '[RdcUsb]', 0

ini_blanks:
        cmp byte [si], ' '
        je .skip
        cmp byte [si], 9
        jne .done
.skip:  inc si
        jmp ini_blanks
.done:  ret

; Compare two terminated names, preserving their addresses and ZF.
ini_equal:
        push si
        push di
.next:  lodsb
        mov ah, [di]
        inc di
        cmp al, ah
        je .same
        or ax, 2020h
        cmp al, 'a'
        jb .different
        cmp al, 'z'
        ja .different
        cmp al, ah
        jne .different
        jmp .next
.same:  test al, al
        jnz .next
        jmp .done
.different:
        or al, 1
.done:  pop di
        pop si
        ret

ini_digit:
        sub al, '0'
        cmp al, 9
        jbe .ok
        sub al, 'A' - '0'
        and al, 0DFh
        cmp al, 5
        ja .bad
        add al, 10
.ok:    clc
        ret
.bad:   stc
        ret

; Unsigned 32-bit number. A carry out of either arithmetic step is invalid.
ini_number:
        push bx
        push cx
        mov ebx, 10
        cmp byte [si], '0'
        jne .start
        mov al, [si+1]
        or al, 20h
        cmp al, 'x'
        jne .start
        add si, 2
        mov bl, 16
.start: xor ecx, ecx
        cmp byte [si], 0
        je .fail
.next:  lodsb
        test al, al
        jz .done
        call ini_digit
        jc .fail
        cmp al, bl
        jae .fail
        movzx eax, al
        xchg eax, ecx
        mul ebx
        jc .overflow
        add ecx, eax
        jc .overflow
        jmp .next
.done:  mov eax, ecx
        clc
        jmp .out
.fail:  xor eax, eax
        jmp .bad
.overflow:
        mov eax, 1
.bad:   stc
.out:   pop cx
        pop bx
        ret

; The same bb:dd.f fields and separators as rdcu_hc_parse.
ini_check_list:
        pushad
        mov dx, si
        xor cx, cx
.location:
        inc cx
        cmp cx, 16
        ja .bad
        call .pair
        jc .bad
        cmp byte [si], ':'
        jne .bad
        inc si
        call .pair
        jc .bad
        cmp ah, 31
        ja .bad
        cmp byte [si], '.'
        jne .bad
        inc si
        lodsb
        sub al, '0'
        cmp al, 7
        ja .bad
        lodsb
        test al, al
        jz .size
        cmp al, ','
        je .location
.bad:   stc
        jmp .out
.size:  sub si, dx
        dec si
        cmp si, [bx+INI_MAX]
        ja .bad
        clc
.out:   popad
        ret
.pair:  lodsb
        call ini_digit
        jc .return
        mov ah, al
        mov al, [si]
        call ini_digit
        jc .one
        inc si
        shl ah, 4
        or ah, al
.one:   clc
.return: ret
; Return SI at the matching enum recipe (which can be empty).
ini_choice:
.next:  call ini_recipe_number
        cmp eax, [ini_value]
        je .yes
.skip:  lodsb
        cmp al, ','
        je .next
        test al, al
        jnz .skip
        stc
        ret
.yes:   clc
        ret

; The generator supplies only unsigned decimal choice prefixes.
ini_recipe_number:
        xor eax, eax
.next:  movzx edx, byte [si]
        inc si
        cmp dl, '='
        je .done
        sub dl, '0'
        imul eax, eax, 10
        add eax, edx
        jmp .next
.done:  ret

ini_win_policy:
        mov di, ini_rows + RDCU_INI_DOSNOVXD_ID * INI_ROW_SIZE
        mov al, [ho_switches]
        and al, RDHO_SW_WIN | RDHO_SW_NOVXD
        cmp al, RDHO_SW_WIN
        jne .file_win
        call .drop                      ; a file /NOVXD must not defeat a real /WIN
.file_win:
        mov di, ini_rows + RDCU_INI_DOSWIN_ID * INI_ROW_SIZE
        cmp byte [di+rdcu_ini_row.present], 0
        je .done
        test byte [ho_switches], RDHO_SW_NOVXD
        jnz .unsafe
        cmp byte [ini_rows + RDCU_INI_DOSNOVXD_ID * INI_ROW_SIZE + rdcu_ini_row.present], 0
        jne .unsafe
        mov al, [ho_target]
        cmp al, RDHO_WIN31
        ja .unsafe
        test al, al
        jnz .memory
        cmp dword [ini_rows + RDCU_INI_DOSWINVXD_ID * INI_ROW_SIZE + rdcu_ini_row.value], 0
        je .unsafe
.memory:
        call rdcu_ho_memory
        jnc .done
.unsafe:
.drop:  cmp byte [di+rdcu_ini_row.present], 0
        je .done
        mov word [di+INI_SOURCE], RDCU_INI_DROPPED
.done:  ret

ini_emit:
        mov di, ini_text
        mov bx, rdcu_ini_keys
.next:  imul bp, [bx+4], INI_ROW_SIZE
        add bp, ini_rows
        cmp byte [ds:bp+rdcu_ini_row.present], 0
        je .advance
        mov si, [bx+INI_RECIPE]
        cmp byte [si], 0
        je .advance
        mov eax, [ds:bp+rdcu_ini_row.value]
        mov [ini_value], eax
        test byte [bx+INI_FLAGS], RDCU_INI_BITS
        jnz .bits
        cmp byte [bx+INI_KIND], RDCU_INI_KIND_ENUM
        jne .simple
        call ini_choice
        jc .advance
        call .choice
        jmp .advance
.bits:  call ini_recipe_number
        test eax, [ini_value]
        jz .skip_bit
        call .choice
.skip_bit:
        lodsb
        test al, al
        jz .advance
        cmp al, ','
        je .bits
        jmp .skip_bit
.simple:
        mov al, ' '
        stosb
.recipe:
        lodsb
        test al, al
        jz .advance
        cmp al, '{'
        jne .char
        cmp byte [si], 'n'
        jne .list
        mov eax, [ini_value]
        call ini_decimal
        add si, 2
        jmp .recipe
.list:  mov si, [bx+INI_LIST]           ; {list} is the final part of its recipe
        call ini_copy_zero
        dec di
        jmp .advance
.char:  stosb
        jmp .recipe
.choice:
        cmp byte [si], '/'
        jne .end_choice
        mov al, ' '
        stosb
.cc:    lodsb
        test al, al
        jz .back
        cmp al, ','
        je .back
        stosb
        jmp .cc
.back:  dec si
.end_choice:
        ret
.advance:
        add bx, INI_KEY_SIZE
        cmp bx, rdcu_ini_keys_end
        jb .next
        xor al, al
        mov cx, 11
        rep stosb
        ret

ini_copy_zero:
        lodsb
        stosb
        test al, al
        jnz ini_copy_zero
        ret

ini_decimal:
        push bx
        push cx
        mov ebx, 10
        xor cx, cx
.divide:
        xor edx, edx
        div ebx
        push dx
        inc cx
        test eax, eax
        jnz .divide
.digit: pop ax
        add al, '0'
        stosb
        loop .digit
        pop cx
        pop bx
        ret

%endmacro

rdcu_switches:
        ; The switches this routine compares by code, one a line for the settings check
        ; (scripts/check-settings.py, roadmap task 0.5).
        ; switch: /R:n
        ; switch: /RTC
        ; switch: /RTC:C
        ; switch: /POOL:n
        ; switch: /XFERPOOL:n
        ; switch: /HC:list
        ; switch: /NOHC:list
        ; switch: /IRQ
        ; switch: /WIN
        ; switch: /NOVXD
        ; switch: /WINVXD:n
        ; switch: /WINVXD:30
        ; switch: /WINVXD:31
        ; ES:SI points to option text.
.s:     mov al, [es:si]
        cmp al, 0
        je .x
        cmp al, 13
        je .x
        cmp al, 10
        je .x
        inc si
        cmp al, '/'
        jne .s
        mov al, [es:si]
        or al, 20h
        cmp byte [ini_pass], 2
        je .late
        cmp al, 'w'
        je .win
        cmp byte [ini_phase], INI_SCAN
        jne .normal
        cmp al, 'n'
        je .nohc
        jmp .s
.normal:
        cmp al, 'p'
        je .pool
%if RDCU_API_V09
        cmp al, 'x'
        je .xferpool
%endif
        cmp al, 'h'
        je .hc
        cmp al, 'n'
        je .nohc
        cmp al, 'r'
        jne .s
.normal_r:
        ; /RTC: the faster poll from the RTC's periodic interrupt (design record 0004,
        ; stage 2); a draft name, off without it
        mov ax, [es:si+1]
        or ax, 2020h
        cmp ax, 'tc'
        jne .nrtc
        cmp byte [ini_pass], 2
        jne .s
        cmp byte [ini_phase], INI_REAL
        jne .rtc_set
        cmp byte [ini_rows + RDCU_INI_DOSRTC_ID * INI_ROW_SIZE + INI_SOURCE], 1
        jne .rtc_set
        mov byte [rtc_cond], 0
.rtc_set:
        mov byte [fp_want], 1
        ; the BIOS's INT 70h handler chained on every interrupt, as WINUSB (record
        ; 0004, question 9, the maintainers' answer); /RTC:A, the earlier name of
        ; that way, is the same. /RTC:C (a draft name): chained only while it may
        ; have work (rdcures.inc, rdcu_rtc_own), for a BIOS shown not to bear the
        ; other way
        mov ax, [es:si+3]
        or ah, 20h
        cmp ax, ':c'
        jne .rtc_value
        mov byte [rtc_cond], 1
.rtc_value:
        movzx eax, byte [rtc_cond]
        inc eax
        ini_mark RDCU_INI_DOSRTC_ID, eax
        jmp .s
        ; /IRQ: a controller's interrupt on a line the table admits (design record
        ; 0004, stage 4, section 14.9), which is also what the driver does with no
        ; switch; it overrides the file's 0, and /POLL overrides it. The switch
        ; ends at a space, a control byte or the next switch.
.late:  cmp al, 'r'
        je .normal_r
        cmp al, 'i'
        jne .s
.irq:   mov ax, [es:si+1]
        or ax, 2020h
        cmp ax, 'rq'
        jne .s
        mov al, [es:si+3]
        cmp al, ' '
        jbe .irq1
        cmp al, '/'
        jne .s
.irq1:  test dword [p_own], SW_POLL
        jnz .s
        or dword [p_own], SW_IRQ
        ini_mark RDCU_INI_USEINTERRUPTS_ID
        jmp .s
.win:   mov ax, [es:si+1]
        or ax, 2020h
        cmp ax, 'in'
        jne .s
        mov al, [es:si+3]
        cmp al, ' '
        jbe .winflag
        cmp al, '/'
        je .winflag
        mov eax, [es:si+3]
        or eax, 00202020h
        cmp eax, 'vxd:'
        jne .s
        cmp byte [es:si+7], '3'
        jne .winbad
        mov al, [es:si+8]
        cmp al, '0'
        je .windigit
        cmp al, '1'
        jne .winbad
.windigit:
        mov ah, [es:si+9]
        cmp ah, ' '
        jbe .winset
        cmp ah, '/'
        jne .winbad
.winset:
        cmp byte [ho_target], RDHO_WIN31
        ja .s                           ; keep an earlier malformed selector fatal
        sub al, '0' - RDHO_WIN30
        mov [ho_target], al
        movzx eax, al
        add eax, 30 - RDHO_WIN30
        ini_mark RDCU_INI_DOSWINVXD_ID, eax
        jmp .s
.winbad:
        mov byte [ho_target], 255
        jmp .s
.winflag:
        or byte [ho_switches], RDHO_SW_WIN
        ini_mark RDCU_INI_DOSWIN_ID
        jmp .s
.nrtc:
        cmp byte [ini_pass], 1
        jne .s
        cmp byte [es:si+1], ':'
        jne .s
        add si, 2
        xor ax, ax
        mov cx, 2
.d:     mov dl, [es:si]
        sub dl, '0'
        cmp dl, 9
        ja .e
        mov dh, 10
        mul dh
        add al, dl
        inc si
        loop .d
.e:     cmp al, RDCU_INI_DOSRESERVEDRIVES_MIN
        jb .s
        cmp al, RDCU_INI_DOSRESERVEDRIVES_MAX
        jbe .set
        mov al, RDCU_INI_DOSRESERVEDRIVES_MAX
.set:   mov [cb+CB_SLOTREQ], al
        movzx eax, al
        ini_mark RDCU_INI_DOSRESERVEDRIVES_ID, eax
        jmp .s
        ; /POOL:n: the pool's size in KB (record 0002, section 2; roadmap question 31,
        ; the maintainers' answer: a measured default and /POOL:n). A value below
        ; RDCU_POOL_MIN or above RDCU_POOL_MAX is taken as the nearest of the two, as
        ; /SPEED:n's is; the value is then rounded down to whole pages (4 KB). With no
        ; digit after the colon the switch is passed over, as a switch not known.
        ; rdcu_hdr_check still refuses an image that does not fit the window with it.
.pool:  mov eax, [es:si]
        or eax, 20202020h
        cmp eax, 'pool'
        jne .s
        cmp byte [es:si+4], ':'
        jne .s
        add si, 5
        xor eax, eax
        xor cx, cx                      ; the digits read
.pd:    movzx edx, byte [es:si]
        sub dl, '0'
        cmp dl, 9
        ja .pe
        inc cx
        cmp eax, RDCU_POOL_MAX * 10     ; held there once past the most, so that no
        jae .pn                         ; number of digits wraps it
        imul eax, eax, 10
        add eax, edx
.pn:    inc si
        jmp .pd
.pe:    test cx, cx
        jz .s
        cmp eax, RDCU_POOL_MIN
        jae .p1
        mov eax, RDCU_POOL_MIN
.p1:    cmp eax, RDCU_POOL_MAX
        jbe .p2
        mov eax, RDCU_POOL_MAX
.p2:    and eax, 0FFFFFFFCh             ; whole pages
        shl eax, 10
        mov [rdcu_pool], eax
        shr eax, 10
        ini_mark RDCU_INI_DOSPOOLKB_ID, eax
        jmp .s
%if RDCU_API_V09
        ; Record 0045, section 7.1: last complete decimal value wins.
.xferpool:
        mov eax, [es:si]
        or eax, 20202020h
        cmp eax, 'xfer'
        jne .s
        mov eax, [es:si+4]
        or eax, 20202020h
        cmp eax, 'pool'
        jne .s
        cmp byte [es:si+8], ':'
        jne .s
        add si, 9
        xor eax, eax
        mov cx, si
.xpd:   movzx edx, byte [es:si]
        sub dl, '0'
        cmp dl, 9
        ja .xpe
        cmp eax, RDCU_INI_DOSXFERPOOLKB_MAX
        jae .xpn
        imul eax, eax, 10
        add eax, edx
.xpn:   inc si
        jmp .xpd
.xpe:   cmp si, cx
        je .s
        add dl, '0'
        cmp dl, ' '
        ja .s
        cmp eax, RDCU_INI_DOSXFERPOOLKB_MIN
        jae .xph
        mov eax, RDCU_INI_DOSXFERPOOLKB_MIN
.xph:   cmp eax, RDCU_INI_DOSXFERPOOLKB_MAX
        jbe .xp4
        mov eax, RDCU_INI_DOSXFERPOOLKB_MAX
.xp4:   and eax, 0FFFFFFFCh
        shl eax, 10
        mov [rdcu_xferpool], eax
        shr eax, 10
        ini_mark RDCU_INI_DOSXFERPOOLKB_ID, eax
        jmp .s
%endif
        ; /HC:bb:dd.f,... and /NOHC:bb:dd.f,... (design record 0008, sections 2.1 and
        ; 10.5; draft names, question 121): the list after the colon copied as written,
        ; read by the image (rdcuos.c, rdcu_hc_parse; question 565). The switch with no
        ; colon is given with an empty list, which the image cannot read (question 563);
        ; a name that goes on with another letter (/NOHCI) is not this switch.
.hc:    mov al, [es:si+1]
        or al, 20h
        cmp al, 'c'
        jne .s
        add si, 2
        mov di, hw_hc
        mov bl, RDCU_HCSW_HC
        mov bh, RDCU_INI_DOSCONTROLLERS_ID
        jmp .list
.nohc:
        mov eax, [es:si+1]
        or eax, 20202020h
        cmp eax, 'ovxd'
        jne .nohc_list
        mov al, [es:si+5]
        cmp al, ' '
        jbe .novxd
        cmp al, '/'
        jne .s
.novxd:
        or byte [ho_switches], RDHO_SW_NOVXD
        ini_mark RDCU_INI_DOSNOVXD_ID
        jmp .s
.nohc_list:
        cmp byte [ini_phase], INI_SCAN
        je .s
        mov eax, [es:si]
        or eax, 20202020h
        cmp eax, 'nohc'
        jne .s
        add si, 4
        mov di, hw_nohc
        mov bl, RDCU_HCSW_NOHC
        mov bh, RDCU_INI_DOSSKIPCONTROLLERS_ID
.list:  mov al, [es:si]
        cmp al, ':'
        je .colon
        cmp al, ' '
        jbe .lcopy
        cmp al, '/'
        je .lcopy
        jmp .s
.colon: inc si
.lcopy: cmp byte [ini_phase], INI_REAL
        jne .copy
        movzx ax, bh
        imul dx, ax, INI_ROW_SIZE
        push di
        mov di, dx
        cmp byte [ini_rows+di+INI_SOURCE], 1
        jne .mark_list
        mov dh, bl
        not dh
        and [hw_given], dh
.mark_list:
        mov byte [ini_rows+di+INI_SOURCE], 2
        and dword [ini_rows+di+rdcu_ini_row.value], 0
        pop di
.copy:  call hcsw_copy
        jmp .s
.x:     ret

rdcu_hdr_check:
        push eax
        push dx
        mov eax, [bx+44]
        cmp eax, RDCU_CONTRACT
        jne .ver
        mov eax, [bx+52]
        cmp eax, RDCU_PARAMS_MAGIC
        jne .pver
        push si
        push cx
        xor si, si
        mov cx, (core_identity_end - core_identity) / 4
.identity:
        mov eax, [bx+si+56]
        cmp eax, [cs:core_identity+si]
        jne .mismatch
        add si, 4
        loop .identity
        pop cx
        pop si
.size:  mov eax, [bx+12]
        sub eax, 80004000h
        jb .big0
        add eax, 4000h + 0FFFh          ; the tables, as load_core sizes the block
        jc .big0
        and eax, 0FFFFF000h
; the test image, with its diagnostics, holds the pool to a lower most of its own, given
; by its build (docs/testing/build-checks.md)
%ifdef RDCU_TEST_POOL_MOST
        cmp dword [rdcu_pool], RDCU_TEST_POOL_MOST * 1024
        jbe .held
        mov dword [rdcu_pool], RDCU_TEST_POOL_MOST * 1024
.held:
%endif
        add eax, [rdcu_pool]
        jc .big0
        cmp eax, CORE_WINDOW
        jbe .fits
        call ini_base_default
        jnc .size
        jmp .big
.fits:  clc
        jmp .x
.ver:   mov dx, msg_hver1
        call print
        call rp_ver
        mov dx, msg_hver2
        call print
        mov eax, RDCU_CONTRACT
        call rp_ver
        call rp_eol
        stc
        jmp .x
.mismatch:
        pop cx
        pop si
        mov dx, msg_badfile
        jmp .refuse
.pver:  mov dx, msg_pver1
.refuse:
        call print
        stc
        jmp .x
.big0:  mov eax, 0FFFFFFFFh
.big:   mov dx, msg_hbig1
        call print
        add eax, 3FFh
        jnc .kb
        mov eax, 0FFFFFFFFh
.kb:    shr eax, 10
        call rp_dec
        mov dx, msg_hbig2
        call print
        call rp_eol
        stc
.x:     pop dx
        pop eax
        ret

; the version in EAX as major.minor, in decimal
rp_ver: push eax
        shr eax, 16
        call rp_dec
        mov al, '.'
        call rp_chr
        pop eax
        push eax
        movzx eax, ax
        call rp_dec
        pop eax
        ret

rdcu_sett_load:
        pushf
        pushad
        push es
        push ds
        pop es
        cld
        mov si, setname
        mov bp, setpath
        call rdcu_side_path
        mov eax, [drv_lin]
        add eax, setpath
        mov [p_set_path_lin], eax
        mov dword [p_set_lin], 0
        mov dword [p_set_len], 0
        mov ax, 3D00h
        int 21h
        jc .none
        mov bx, ax
        push bx                         ; the handle, kept across the read's error
        mov eax, [drv_lin]
        add eax, settbuf
        mov [p_set_lin], eax
        mov dx, settbuf
        mov cx, SETT_MAX
        mov ah, 3Fh
        int 21h
        jc .close
        movzx eax, ax
        mov [p_set_len], eax
.close: pop bx
        mov ah, 3Eh
        int 21h
.none:  pop es
        popad
        popf
        ret

; The boot loop (record 0002, section 4.3): the timer entry called back to back,
; interrupts enabled between calls, until the image says the boot wait is over or
; USB is not started, or 10 s by the BIOS tick have passed (counted by rdcu_tick_past,
; rdcures.inc, sections 4.45 and 4.46); then the summary the image wrote, through DOS.
; CF set: no USB (the shell then fails INIT).
RDCU_TA_BOOT    equ 1                   ; rdcutest.h
RDCU_TA_BIOS    equ 4
RDCU_TA_SCRATCH equ 20
RDCU_TA_NVSTOP  equ 32                  ; rdcutest.h (design record 0052, section 13, point 3)
RDCU_BS_HIGH    equ 1
RDCU_BS_RECHECK equ 2
RDCU_BS_MAPPING equ 3
RDCU_BS_READ    equ 4
RDCU_TR_BOOTED  equ 4
RDCU_TR_NOUSB   equ 8
RDCU_TR_IRQ_PLAN equ 128
boot_tk         dd 0, 0                 ; the wait's ticks (rdcu_tick_past)
boot_ret        dd 0
boot_calls      dd 0
msg_settle      db DRVNAME, ': USB still settling after 10 s; it goes on in the background$'
rdcu_usbboot:
        mov bx, boot_tk
        call rdcu_tick_start
.l:     mov eax, RDCU_E_TIMER
        mov ebx, RDCU_TA_BOOT
        call rdcu_timed
        inc dword [boot_calls]
        mov [boot_ret], eax
        cmp eax, -1
        je .next
        test eax, RDCU_TR_IRQ_PLAN
        jz .result
        cmp byte [irq_kept], 0
        jne .next
        call rdcu_irq_hook
        mov byte [irq_kept], 1
        jmp .l
.result:
        test eax, RDCU_TR_BOOTED | RDCU_TR_NOUSB
        jnz .done
.next:  sti
        mov cx, 64
.w:     loop .w                         ; interrupts taken here
        mov bx, boot_tk
        call rdcu_tick_past
        cmp eax, 182                    ; about 10 s of BIOS ticks
        jb .l                           ; not yet: fewer ticks than the bound have passed
        cmp byte [ldr_on], 2            ; DOS's own disk waits on it (record 0017, section 10.5):
        jne .settle                     ; 60 s more, by the elapsed ticks, then ldr_check
        jmp ldr_bootmore
.settle:
        mov dx, msg_settle
        call print
        call rp_eol
        ; the units are not made yet (record 0002, section 4.5): DOS gets the number asked,
        ; and the image makes that many when its boot wait ends
        mov al, [cb+CB_SLOTREQ]
        and al, 7Fh
        mov [cb+CB_SLOTREQ], al
        mov [cb+CB_NUNITS], al
        clc
        ret
.done:  mov si, sum_buf
.p:     mov al, [si]
        test al, al
        jz .pe
        call rp_chr
        inc si
        jmp .p
.pe:    test dword [boot_ret], RDCU_TR_NOUSB
        jnz .no
        clc
        ret
.no:    stc
        ret

; EAX: the init entry's result
rdcu_report:
        mov [init_ret_v], eax
        test byte [p_own], SW_WIN
        jnz .noc2
        test dword [p_opts], OPT_NOHID | OPT_NOKBC      ; record 0003, section 6.6: INT 15h C2h
        jnz .noc2                       ; answered by the driver unless a switch leaves the mouse alone
        mov byte [c2_on], 1
.noc2:
        call rp_quiet_on                ; the proof's lines: with /V only
        cmp dword [init_ret_v], 0
        jne .text
        ; the self-test entry
        mov eax, [drv_lin]
        add eax, test_res
        mov ebx, eax
        mov eax, RDCU_E_TEST
        call rdcu_timed
        mov [test_ret_v], eax
        call rdcu_xview
.text:  call rp_text                    ; the lines of what was found, CF where a check failed
        jc .bad
        call rp_quiet_back              ; the controllers, the devices and the drives: unless /Q
        call ldr_ask                    ; RDCUBOOT.BIN serving drive 80h (record 0017, section 10.5)
        test byte [p_own], SW_WIN
        jz .bios
        cmp byte [ldr_on], 0
        jne .winboot
.bios:  call rdcu_biosdisks             ; the fourth: the BIOS disks read before the take-over
        call rdcu_bootdisk              ; section 4.12: the disk DOS started from not read: no take-over
        jc .bad
        test byte [p_own], SW_WIN
        jnz rdcu_usbboot
        call ldr_stop                   ; RDCUBOOT.BIN stopped just before the boot loop (section 10.5)
        jc .bad
        call bh_hold_on                 ; record 0051, section 4.1 (2): the hold, before the first start
        call rdcu_usbboot               ; the second milestone: CF from the boot loop
        jc .bad
        call ldr_check                  ; CF where RDCUBOOT's drive 80h is not served here
        jc .bad
        call bh_match                   ; record 0051, section 4.2: CF where the match failed
        jc .bad
        jmp ldr_done                    ; nothing fails INIT past this: the take-over said
.winboot:
        mov dx, msg_ldrnot
        call ldr_print
.bad:   stc
        ret

; Record 0002, section 4.50: the proof's lines worded by the image, from the facts in rp_io,
; into sum_buf, which the boot loop's summary uses only later; printed here as rp_chr prints
; them. A line the image marks with 01h first is an error: it is on the screen with /Q as
; well and turns the quiet mode off (as print does for this driver's errors). The request is
; the init entry's with its own parameter mark, as ini_image_call's; its answer 0, every
; check as expected; else CF set. callcore, not rdcu_timed, so that the calls' lengths the
; lines give stay the init and self-test entries'.
rp_text:
        mov eax, [drv_lin]
        add eax, test_res
        mov [rp_test_lin], eax
        add eax, sum_buf - test_res
        mov [rp_text_lin], eax
        mov byte [sum_buf], 0
        mov ax, [emb_kb]
        mov [rp_emb_kb], ax
        mov eax, [emb_phys]
        mov [rp_emb_phys], eax
        mov eax, [pd_phys]
        mov [rp_pd_phys], eax
        mov eax, [imgtotal]
        mov [rp_img], eax
        mov al, [a20_local]
        mov ah, [vcpi_ok]
        mov [rp_a20], ax
        mov ax, [rm_seg]
        mov [rp_seg], ax
        mov ax, [res_end]
        mov [rp_res], ax
        push dword [p_ini_lin]
        mov eax, [drv_lin]
        add eax, rp_io
        mov [p_ini_lin], eax
        mov dword [p_params_magic], RDCU_REPORT_MAGIC
        mov ebx, [drv_lin]
        add ebx, params
        xor eax, eax                    ; RDCU_E_INIT, with the report's parameter mark
        call callcore
        mov dword [p_params_magic], RDCU_PARAMS_MAGIC
        pop dword [p_ini_lin]
        mov si, sum_buf
.p:     mov bl, [si]
        inc si
        test bl, bl
        jz .e
        cmp bl, 1
        jne .c
        mov byte [quiet], 0
        jmp .p
.c:     xchg ax, bx
        call rp_chr
        xchg ax, bx
        jmp .p
.e:     cmp eax, 1                      ; 0: CF set by the compare
        cmc
        ret

; ---------------------------------------------------------------------------
; Design record 0017, sections 8 and 10.5 (step 5; questions 787, 788 and 790): the
; hand-over from RDCUBOOT.BIN, which serves drive 80h through INT 13h where DOS was started
; from a USB disk by it. Its call: INT 13h, AH RDCU_HAND_AH, DL 80h, EBX RDCU_HAND_SIG, AL 0
; asks, 1 stops, 2 starts again; it answers EBX RDCU_HAND_ANS (rdcuboot.asm, hand13).
;   ldr_ask    at INIT, before the BIOS disks are read: the loader found serving drive 80h,
;              its block (struct rdcu_hand) kept. Where it is not, nothing changes.
;   ldr_done   after the last step of INIT that can fail: the line that the drive was
;              taken over, where the loader was found
;   ldr_stop   just before the boot loop's first call: the loader's controllers stopped and
;              handed back by its image, and the list of those it left off (its halt not
;              proven) given to this driver's image, which leaves them off (rdcuusb.c,
;              hand_hide); from then on the loader answers drive 80h "not ready" and its
;              numbers of the BIOS's disks stay moved, below this driver's INT 13h. CF set:
;              the loader refused the stop, INIT fails and the loader goes on serving.
;   ldr_check  after the boot loop (given 60 s more while the loader is stopped): drive
;              80h not served by this driver (the disk not matched, or the boot wait not
;              over): CF, so that INIT fails (question 790); first this image's controllers
;              stopped (ldr_drvstop); where its boot wait is not over or its stop not said,
;              the loader is not started again and the XMS block is kept
;   ldr_back   on INIT's failure after the stop (rdcu_fail, after the shut down entry): this
;              driver's list of controllers left off, which its image wrote at the shut
;              down with the loader's own in it, given to the loader, which leaves them off
;              and starts its controllers again, the disk waited for by its identity
;              (question 791); else the terminal line, on the screen with /Q as well.
RDCU_HAND_AH    equ 0F7h
RDCU_HAND_SIG   equ 55434452h           ; 'RDCU'
RDCU_HAND_ANS   equ 544F4F42h           ; 'BOOT'
RDCU_HAND_MAGIC equ 444E4852h           ; 'RHND' (rdcutest.h)
RDCU_HAND_MAX   equ 16
ldr_blk         dd 0                    ; the loader's block, segment:offset
ldr_on          db 0                    ; 1 the loader serves drive 80h; 2 stopped for this driver;
                                        ; 3 not to be started again (ldr_check)
ldr_tb          dd 0                    ; a wait's bound, its last tick count and the ticks
ldr_tl          dd 0                    ; counted (ldr_tstart, ldr_tpast)
ldr_tn          dd 0
ldr_keep        db 0                    ; the XMS block kept: this image's controllers not stopped
; struct rdcu_hand (rdcutest.h), this driver's: in the init part, since the image reads it at
; its worker's start and writes it at the shut down entry, both during INIT only
                align 4
hand            dd RDCU_HAND_MAGIC
hand_nin        dd 0
hand_in         times RDCU_HAND_MAX dw 0
hand_nout       dd 0
hand_out        times RDCU_HAND_MAX dw 0
                dd 0, 0, 0
                dd 0                    ; nbios and bios: mode 2's alone (record 0017, section 10.4.1)
                times 8 db 0
; The loader's messages share the driver's name: ldr_print gives it, then the line.
ldr_print:
        push dx
        mov dx, msg_ldrname
        call print
        pop dx
        jmp print
msg_ldrname     db DRVNAME, ': $'
msg_ldr         db 'drive 80h is served by RDCUBOOT: taken over', 13, 10, '$'
msg_ldrstop     db 'RDCUBOOT did not say that its USB controllers stopped', 13, 10, '$'
msg_ldrref      db 'RDCUBOOT refused to stop', 13, 10, '$'
msg_ldrnot      db 'the USB disk DOS started from is not served by this driver', 13, 10, '$'
msg_ldrback     db 'drive 80h is served by RDCUBOOT again', 13, 10, '$'
msg_ldrlost     db 'the USB disk DOS started from could not be taken back: restart the computer', 13, 10, '$'
%ifdef RDCU_TEST_INITFAIL
msg_tfail       db 'test build: INIT made to fail', 13, 10, '$'
%endif

ldr_ask:
        push es
        pushad
        mov ax, RDCU_HAND_AH << 8
        mov ebx, RDCU_HAND_SIG
        mov dx, 0080h
        xor cx, cx
        xor di, di
        int 13h
        jc .no
        cmp ebx, RDCU_HAND_ANS
        jne .no
        cmp cx, 1                       ; the call's version
        jne .no
        cmp al, 1                       ; serving drive 80h
        jne .no
        mov [ldr_blk], di
        mov [ldr_blk+2], es
        cmp dword [es:di], RDCU_HAND_MAGIC
        jne .no
        mov byte [ldr_on], 1
.no:    popad
        pop es
        ret

ldr_done:                               ; CF clear
        cmp byte [ldr_on], 0
        je .x
        mov dx, msg_ldr
        call ldr_print
.x:     clc
        ret

ldr_stop:
        cmp byte [ldr_on], 1
        jne .x
        push es
        pushad
        mov ax, (RDCU_HAND_AH << 8) | 1
        mov ebx, RDCU_HAND_SIG
        mov dx, 0080h
        int 13h
        jc .ref
        cmp ebx, RDCU_HAND_ANS
        jne .ref
        mov byte [ldr_on], 2
        test al, al
        jz .copy
        mov dx, msg_ldrstop
        call ldr_print
.copy:  les di, [ldr_blk]               ; its out list, this driver's in list
        mov ecx, [es:di+40]
        cmp ecx, RDCU_HAND_MAX
        jbe .n
        mov ecx, RDCU_HAND_MAX
.n:     mov [hand_nin], ecx
        xor bx, bx
        jcxz .done
.c:     mov ax, [es:di+44+bx]
        mov [hand_in+bx], ax
        add bx, 2
        loop .c
.done:  popad
        pop es
.x:     clc
        ret
.ref:   mov byte [quiet], 0             ; an error: on the screen with /Q as well
        mov dx, msg_ldrref
        call ldr_print
        popad
        pop es
        stc
        ret

ldr_check:
        cmp byte [ldr_on], 2
        jne .ok
%ifndef RDCU_TEST_INITFAIL
        cmp byte [i13disk], 0
        jne .ok
%endif
.not:   mov byte [quiet], 0
%ifdef RDCU_TEST_INITFAIL
        ; Exercise the loader's undo after its stop (record 0017, section 10.5).
        mov dx, msg_tfail
        call ldr_print
%endif
        mov dx, msg_ldrnot
        call ldr_print
        ; this image's controllers stopped and handed back before the loader takes them
        ; again: its boot wait over, by its stop said within the bound (ldr_drvstop); else
        ; the loader is not started again and the XMS block is kept (question 790)
        test dword [boot_ret], RDCU_TR_BOOTED
        jz .keep
        call ldr_drvstop
        jnc .no
.keep:  mov byte [ldr_on], 3
        mov byte [ldr_keep], 1
.no:    stc
        ret
.ok:    clc
        ret

; this image's controllers stopped (RDCU_TA_STOP back to back, as rdcures.inc's APM stop),
; within 182 BIOS ticks; CF: not said
ldr_drvstop:
        mov bx, 182 << 8 | RDCU_TA_STOP
; the same loop for timer argument BL within BH BIOS ticks: INIT's rollback makes each NVMe
; controller's ordered stop by it (RDCU_TA_NVSTOP, 66 ticks over the image's own 3 s bound;
; design record 0052, section 13, point 3)
stop_loop:
        mov [stop_arg], bl
        push es
        push word 0
        pop es
        movzx eax, bh
        call ldr_tstart
.l:     mov eax, RDCU_E_TIMER
        movzx ebx, byte [stop_arg]
        call rdcu_timed
        cmp eax, -1
        je .n
        test eax, RDCU_TR_STOPPED | RDCU_TR_NOUSB
        jnz .ok
.n:     sti
        mov cx, 64
.w:     loop .w
        call ldr_tpast
        jb .l
        pop es
        stc
        ret
.ok:    pop es
        clc
        ret

; the boot loop's 60 s more while the loader is stopped: RDCU_TA_BOOT back to back until the
; image's boot wait is over or USB is not started, or 1,092 BIOS ticks have passed; CF clear
; (ldr_check then says whether drive 80h is served)
ldr_bootmore:
        push es
        xor ax, ax
        mov es, ax
        mov eax, 1092
        call ldr_tstart
.l:     mov eax, RDCU_E_TIMER
        mov ebx, RDCU_TA_BOOT
        call rdcu_timed
        inc dword [boot_calls]
        mov [boot_ret], eax
        cmp eax, -1
        je .n
        test eax, RDCU_TR_BOOTED | RDCU_TR_NOUSB
        jnz .x
.n:     sti
        mov cx, 64
.w:     loop .w
        call ldr_tpast
        jb .l
.x:     pop es
        clc
        ret

; the BIOS ticks a wait has taken, counted from the changes of 40:6Ch, so that midnight,
; where the BIOS sets that count back to 0, leaves the wait bounded (as the loader's
; tick_start and tick_past): ldr_tstart with EAX the bound and ES 0; ldr_tpast gives CF while
; fewer than the bound have passed. EAX and EDX changed.
ldr_tstart:
        mov [ldr_tb], eax
        mov eax, [es:46Ch]
        mov [ldr_tl], eax
        mov dword [ldr_tn], 0
        ret
ldr_tpast:
        mov eax, [es:46Ch]
        mov edx, eax
        sub eax, [ldr_tl]
        jae .a
        mov eax, 1                      ; the count set back to 0 at midnight
.a:     mov [ldr_tl], edx
        add [ldr_tn], eax
        mov eax, [ldr_tn]
        cmp eax, [ldr_tb]
        ret

ldr_back:
        cmp byte [ldr_on], 3            ; not to be started again: the terminal line
        jne .y2
.not:   mov byte [ldr_on], 3
        mov byte [quiet], 0
        mov dx, msg_ldrlost
        call ldr_print
        ret
.y2:    cmp byte [ldr_on], 2
        jne .x
        cmp dword [shut_ret_v], -1      ; rdcu_fail's stop refused, or a controller's halt not
        je .not                         ; proved: this image may still drive one, and the loader
        cmp dword [shut_ret_v], RDCU_SR_KEPT    ; is not started on it
        je .not
        push es
        pushad
        les di, [ldr_blk]               ; this driver's out list, the loader's in list
        mov ecx, [hand_nout]
        cmp ecx, RDCU_HAND_MAX
        jbe .n
        mov ecx, RDCU_HAND_MAX
.n:     mov [es:di+4], ecx
        xor bx, bx
        jcxz .ask
.c:     mov ax, [hand_out+bx]
        mov [es:di+8+bx], ax
        add bx, 2
        loop .c
.ask:   mov ax, (RDCU_HAND_AH << 8) | 2
        mov ebx, RDCU_HAND_SIG
        mov dx, 0080h
        int 13h
        jc .lost
        cmp ebx, RDCU_HAND_ANS
        jne .lost
        mov byte [ldr_on], 1
        mov dx, msg_ldrback
        call ldr_print
        jmp .y
.lost:  mov byte [quiet], 0             ; the terminal failure (section 8, step 6)
        mov dx, msg_ldrlost
        call ldr_print
.y:     popad
        pop es
.x:     ret

; the first and the last 256 bytes of the pool through the XMS driver (function
; 0Bh, from the block to conventional memory), against the pattern
rdcu_xview:
        mov byte [xview_ok], 1
        xor esi, esi                    ; the pool's offset in its first piece
        call .piece
        mov esi, [rdcu_pool]
        sub esi, 256
        call .piece
        ret
.piece: mov dword [xm_len], 256
        mov ax, [emb_handle]
        mov [xm_sh], ax
        mov eax, [emb_off]
        add eax, [win_bytes]
        add eax, esi
        mov [xm_so], eax
        mov word [xm_dh], 0
        mov ax, cs
        shl eax, 16
        mov ax, xchk_buf
        mov [xm_do], eax
        push si
        mov si, xmove
        mov ah, 0Bh
        call far [xmsentry]
        pop si
        cmp ax, 1
        jne .no
        xor ebx, ebx
.c:     mov eax, esi
        add eax, ebx
        xor eax, 0A55AC33Ch             ; RDCU_PATTERN (rdcutest.h)
        cmp eax, [xchk_buf+bx]
        jne .no
        add bx, 4
        cmp bx, 256
        jb .c
        ret
.no:    mov byte [xview_ok], 0
        ret

; ---------------------------------------------------------------------------
; Record 0051, section 4 (task 16.2): DOS serving the BIOS's USB boot disk, the INIT half.
; Written new in rdc-usb-dos; not from WINUSB, nor from USBWIN 1.3, which the record reads
; as behaviour only. The resident half (the hold's answer, the ORIG13 entry and its put-back)
; is rdcui13.inc's; which numbers are held (section 4.1 (1)) and the BIOS's own 48h CHS
; fields (section 4.4) the image writes into the INT 13h map from the BIOS's answers the
; shell read (rdcubm.c, rdcu_stor_bios).
;   bh_hold_on  section 4.1 (2): the hold on the vector and at ORIG13 (bh_o13_on), after
;               the BIOS's reads, the image's read, section 4.12's guard and ldr_stop, just
;               before the boot loop's first controller start
;   bh_match    sections 4.1 (4) and 4.2: every number held and not served asked of the
;               BIOS, one it still reads given back to it for the run; and 80h, where DOS
;               started from a hard disk, failed by its match or read by the BIOS no more,
;               fails INIT
;   bh_reads    does the BIOS read a disk's sector 0 now, as it did before the first start?
;   bh_fail     section 4.1 (5), from rdcu_fail after the stop and ldr_back: the hold
;               removed on the loader's success answer or where the BIOS reads 80h again;
;               where a later program hooked it, kept resident passing every call; where
;               recovery is not proved, kept resident holding, for good
;   bh_stay_on  rdcu_fail's resident end for the two kept cases
; Every line printed is a draft (roadmap question 1313).
bh_stay         db 0                    ; rdcu_fail ends resident (bh_fail)
bh_more         db 0                    ; bh_match waited for a late match
bh_rd           dw 0                    ; bit k: the BIOS read disk k's sector 0 before the first start
msg_bhmatch     db DRVNAME, ': a USB disk the BIOS numbered cannot be matched', 13, 10, '$'
msg_bhback      db DRVNAME, ': the USB controllers are handed back to the BIOS', 13, 10, '$'
msg_bhpass      db DRVNAME, ': kept in memory: a later program hooked INT 13h', 13, 10, '$'
e9_o13none      db 'shell: ORIG13: none', 13, 10, 0
e9_o13on        db 'shell: ORIG13: hooked', 13, 10, 0

bh_hold_on:
        cmp byte [cb+CB_NBIOS], 0
        je .x
        pushad
        mov byte [i13hold], 1           ; before the vector points here: no call in between
        mov al, 13h
        mov di, old13s
        mov dx, int13s
        call hook
        mov byte [bh_on], 1
        call bh_o13_on
        popad
.x:     ret

; Section 4.6: INT 2Fh AH=13h, as the interrupt list gives it: DS:DX the handler for DOS's
; disk calls, ES:BX the one DOS restores to INT 13h at a halt or warm boot; it returns the
; previous pair. The first call, with this driver's entry in DS:DX and in ES:BX the INT 13h
; handler the hold found (old13s), learns the old pair; the second puts the old ES:BX back
; at once with the entry in DS:DX. So the halt pointer is as found after the pair, and at
; no moment does it point into this driver's memory, which a restart reuses. Interrupts
; off for the pair. A program on INT 2Fh that calls INT 13h inside the first call can
; reach the entry before the old pointer is known: until then every call that would pass is
; answered AAh by bh_answer. It is not passed to the vector's previous handler, since that
; may be DOS's own, which calls by the pointer just written and so would come back here for
; ever. Where the first call returns its DS:DX unchanged, DOS keeps no such
; pointer and the vector alone serves (said); an ES:BX it changed is put back then.
bh_o13_on:
        pushf
        cli
        pushad
        push ds
        push es
        mov ah, 13h
        push cs
        pop ds
        mov dx, o13ent
        les bx, [old13s]
        mov word [o13_prev], bh_answer
        mov [o13_prev+2], cs
        int 2Fh
        mov ax, ds
        mov cx, es
        mov si, cs
        cmp ax, si
        jne .got
        cmp dx, o13ent
        jne .got
        cmp cx, [old13s+2]
        jne .es
        cmp bx, [old13s]
        je .none
.es:    mov ah, 13h                     ; DS:DX this driver's, ES:BX the pointer returned
        int 2Fh
.none:  push cs
        pop ds
        mov si, e9_o13none
        call e9_str
        jmp .x
.got:   mov [cs:o13_prev], dx
        mov [cs:o13_prev+2], ax
        mov [cs:o13_boot], bx
        mov [cs:o13_boot+2], cx
        mov ah, 13h
        push cs
        pop ds
        mov dx, o13ent                  ; ES:BX: the halt pointer the first call returned
        int 2Fh
        push cs
        pop ds
        mov byte [o13_on], 1
        mov si, e9_o13on
        call e9_str
.x:     pop es
        pop ds
        popad
        popf
        ret

; CF clear where the BIOS reads sector 0 of its disk BX now (bd_read, past the hold for
; this number alone, since a BIOS lets interrupts in and a program's call for another number
; must not reach it then, and past the service, which has no such number). Every register kept.
bh_reads:
        push ax
        mov [bd_k], bl
        and dword [bi_lba], 0
        mov al, 0
        xchg al, [i13held+bx]
        call bd_read
        mov [i13held+bx], al
        pop ax
        cmp word [bi_ok], 1             ; CF set where it was not read
        ret

; CF set where INIT fails; the lines on the screen with /Q as well.
; Every number the hold answers and the image does not serve is asked of the BIOS, once,
; after the controllers are taken, but for one whose device path names a controller taken
; here (i13none): a number with no device path, one the match left as ambiguous too, can be an ATA disk or a USB
; disk whose controller was just taken, and only the BIOS can tell. Its sector 0, which the
; BIOS read before the first start, is read again. Read, the disk is the BIOS's for the run
; and the hold lets it go, whether the image's match is made, is still to come (a boot wait
; longer than the boot loop) or is never made (/NOMSC); a later match leaves it alone. Not
; read, the hold goes on answering it AAh, since the BIOS lost its controller. A number the
; BIOS never read is let go, as before the record.
; 80h alone, and only where DOS started from a hard disk, fails INIT: it is the disk DOS
; runs from. Where its match is still to come it is waited for first, 60 s more, as with
; the loader (record 0017, section 10.5).
bh_match:
        cmp byte [bh_on], 0
        je .ok
.again: xor bx, bx
.k:     cmp bl, [cb+CB_NBIOS]
        jae .end
        cmp byte [i13held+bx], 0
        je .n
        movzx ax, byte [i13none]        ; known lost, by its path or as asked before
        bt ax, bx
        jc .n
        movzx ax, byte [i13amb]         ; no guess made: its map entry is not a service
        bt ax, bx
        jc .ask
        cmp byte [i13disk+bx], 0        ; served
        jne .n
.ask:   bt [bh_rd], bx
        jnc .free
        mov dl, 0                       ; out of the map for the read, which would come back
        xchg dl, [i13disk+bx]           ; to this driver by the vector
        call bh_reads
        jc .gone
.free:  mov byte [i13disk+bx], 0
        mov byte [i13held+bx], 0
        mov cl, bl
        mov al, 0FEh
        rol al, cl
        and [i13amb], al
        jmp short .n
.gone:  mov [i13disk+bx], dl
        mov cl, bl
        mov al, 1
        shl al, cl
        or [i13none], al
.n:     inc bx
        jmp short .k
.end:   cmp byte [ho_bootdl], 3         ; as section 4.12's guard has it (record 0002)
        jb .ok
        test byte [i13none], 1          ; an ambiguous one is let go or marked here by now
        jz .ok
        cmp byte [i13done], 0
        jne .bad
        cmp byte [bh_more], 0
        jne .bad
        inc byte [bh_more]
        call ldr_bootmore
        cmp byte [i13done], 0
        jne .again
.bad:   mov byte [quiet], 0             ; the image's log names each disk and why
        mov dx, msg_bhmatch
        call print
        stc
        ret
.ok:    cmp byte [bh_on], 0             ; section 4.7: is it the BIOS's own USB disk DOS runs from,
        je .q                           ; and not one the loader gave the number to?
        cmp byte [ldr_on], 0
        jne .q
        cmp byte [ho_bootdl], 3
        jb .q
        mov al, [i13held]               ; 80h still held is served here: lost, it failed above
        mov [bh_rst], al
.q:     clc
        ret

; The loader's success answer is ldr_on 1 after ldr_back (it was 2, stopped, when the hold
; was made, or 0 where there is none); 2 or 3 is its failure. With no loader, the proof that
; the firmware has 80h again is its sector 0 read through it; where the driver is loaded
; high the BIOS's reads need the image's buffer (record 0002, section 4.49), which is gone,
; and the shut down entry's 0 is taken for it: every controller halted, released and handed
; back by the core (RDCU_SR_KEPT, or 1 where a hand-back was not made, otherwise). Where
; DOS does not run from 80h, or the BIOS never lost it, the hold goes as it came.
bh_fail:
        cmp byte [bh_on], 0
        je .x
        xor eax, eax                    ; the image is gone: none of its disks is served now
        mov [i13disk], eax
        mov [i13disk+4], eax
        mov [bh_rst], al                ; INT 19h of a shell kept goes on as it always has
        cmp byte [ldr_on], 1
        je .back
        cmp byte [ldr_on], 0
        jne .lost
        cmp byte [ho_bootdl], 3
        jb .back
        cmp byte [i13held], 0
        je .back
        cmp word [bd_seg], 0
        jne .high
        xor bx, bx
        call bh_reads
        jnc .back
        jmp short .lost
.high:  cmp dword [shut_ret_v], 0
        jne .lost
.back:  call bh_unhook
        jc .pass
        cmp byte [ldr_on], 0            ; the loader's own line said it
        jne .x
        mov dx, msg_bhback
        call print
        ret
.pass:  mov byte [i13hold], 0
        mov dx, msg_bhpass
        jmp .stay
.lost:  mov byte [bh_lost], 1
        mov bx, 1                       ; the other numbers held: those the BIOS reads are its own
.o:     cmp bl, [cb+CB_NBIOS]
        jae .oe
        cmp byte [i13held+bx], 0
        je .on
        call bh_reads
        jc .on
        mov byte [i13held+bx], 0
.on:    inc bx
        jmp short .o
.oe:
        mov dx, msg_ldrlost
.stay:  mov byte [bh_stay], 1
        mov byte [quiet], 0
        call print
.x:     ret

; the ORIG13 pointer and the vector put back, each where it is still this driver's; CF set
; where either is a later program's: the shell must stay then. The vector is compared and
; written with interrupts off, after the last call out of the shell
bh_unhook:
        push es
        push eax
        call bh_o13_back
        pushf
        cli
        xor ax, ax
        mov es, ax
        mov ax, cs
        shl eax, 16
        mov ax, int13s
        cmp eax, [es:13h*4]
        jne .left
        cmp byte [o13_left], 0
        jne .left
        mov eax, [old13s]
        mov [es:13h*4], eax
        popf
        mov byte [bh_on], 0
        mov byte [i13hold], 0
        pop eax
        pop es
        clc
        ret
.left:  popf
        pop eax
        pop es
        stc
        ret

; no unit is given to DOS where the driver stays only for the hold; INT 19h hooked for
; record 0019's put-back of the vector and the ORIG13 pointer
bh_stay_on:
        mov byte [cb+CB_NUNITS], 0
        mov byte [quiet], 1             ; what is wrong is on the screen; no drives or ports to tell of
        call rdcu_rst_hook
        jmp init_block

; ---------------------------------------------------------------------------
; the fourth milestone (record 0002, section 4.5)

; /R:n: the units reserved, 1 to 16 (WINUSB's switch, its name proposed); without it
; the default, which grows with the sticks found at boot (CB_SLOTREQ bit 7)
; the RTC's lifecycle (record 0004, section 5.10), with the switch /RTC only.
; Called right after usb_rtc_on, which leaves the CMOS index at 0Ch: rtc_took
; leaves it at 0Dh, as everywhere else (rdcures.inc).
rdcu_life_hook:
        call rtc_took
        ret

; the restart hook, INT 19h, at every loading: the RTC put back where /RTC took it
; (record 0004, section 5.10), and the controllers stopped before the BIOS starts
; again (rdcures.inc, rdcu_int19; design record 0019).
rdcu_rst_hook:
        mov al, 19h
        mov di, old19
        mov dx, rdcu_int19
        call hook
        ret

; Windows' start and end (rdcures.inc, rdcu_int2f): hooked at every loading, for
; the controllers' hand-over (record 0002, section 4.16), and for the RTC's part
; where the switch /RTC is given (record 0004, section 5.10)
rdcu_win_hook:
        call rdcu_mx_find
        mov al, 2Fh
        mov di, old2f
        mov dx, rdcu_int2f
        call hook
        ret

; The driver's interface on INT 2Fh (rdcumx.inc; design record 0006, section 3): its
; multiplex id found before INT 2Fh is hooked, as roadmap question 24 decided. The ids
; C0h to FFh are asked in turn for their installation check (AL 00h), with
; D3h to D5h reserved for compatibility. The first returning AL 00h is taken; the ids after
; it are asked as well, for another copy and for RDCULAP.SYS.
; An id that answers with this interface's own words is another copy of this driver:
; then none is taken. Logged either way; nothing on the screen.
rdcu_mx_find:
        pushad
        push es
        mov bp, RDCU_MX_FIRST
.n:     mov ax, bp
        cmp al, 0D3h
        jb .ask
        cmp al, 0D5h
        jbe .next
.ask:   mov ah, al
        xor al, al
        xor bx, bx
        xor cx, cx
        push bp
        int 2Fh
        pop bp
        test al, al
        jz .free
        cmp al, 0FFh
        jne .next
        cmp bx, RDCU_MX_BX
        jne .next
        cmp cx, RDCU_MX_CX
        je .own
%if RDCU_API_V09
        cmp cx, 'LP'                    ; RDCULAP.SYS (rdcublt.inc)
        jne .next
        mov byte [cs:lap_seen], 1
%endif
        jmp short .next
.own:   mov byte [cs:mx_id], 0
        mov si, e9_mx2
        jmp .say
.free:  cmp byte [cs:mx_id], 0          ; the first free one, every id asked
        jne .next
        mov ax, bp
        mov [cs:mx_id], al
.next:  inc bp
        cmp bp, 100h
        jb .n
        movzx bp, byte [cs:mx_id]
        mov si, e9_mx1
        test bp, bp
        jnz .say
        mov si, e9_mx3
        call e9_str
        jmp .x
.say:   call e9_str
        mov ax, bp
        call e9_hex2
        mov si, e9_mx4
        call e9_str
.x:     pop es
        popad
        ret
e9_mx1          db 'shell: the interface on INT 2Fh: multiplex id ', 0
e9_mx2          db 'shell: the interface on INT 2Fh: another copy of this driver answers, none taken: multiplex id ', 0
e9_mx3          db 'shell: the interface on INT 2Fh: no multiplex id free from C0h to FFh, none taken', 13, 10, 0
e9_mx4          db 'h', 13, 10, 0

; ES:SI the list's first character, DI its text in hcsw (RDCU_HCSW_TEXT bytes), BL its
; RDCU_HCSW_ bit. Copied up to a blank, a control character or the next switch's '/'.
; Given a second time, the second list is joined to the first by a comma (question
; 575); a list too long for its text is made one the image cannot read ('?'), so that
; no controller is taken (question 563). So is a list after whose blank other text
; follows that is not a switch ('/' or '-') or the line's end: a blank written inside
; the list would else end it, and what follows would not be obeyed. ES:SI is left
; after what was copied.
hcsw_copy:
        lea dx, [di+RDCU_HCSW_TEXT-1]   ; the last byte, for the zero
        test [hw_given], bl
        jz .c
.end:   cmp byte [di], 0                ; given before: the end of its list, and a comma
        je .comma
        inc di
        jmp .end
.comma: cmp di, dx
        jae .over
        mov byte [di], ','
        inc di
.c:     mov al, [es:si]
        cmp al, ' '
        jbe .z
        cmp al, '/'
        je .z
        cmp di, dx
        jae .over
        mov [di], al
        inc di
        inc si
        jmp .c
.z:     mov byte [di], 0
        or [hw_given], bl
        push si                         ; past the blanks: the next switch, or the end
.b:     mov al, [es:si]
        cmp al, ' '
        je .bn
        cmp al, 9
        jne .be
.bn:    inc si
        jmp .b
.be:    pop si
        cmp al, '/'
        je .ok
        cmp al, '-'
        je .ok
        cmp al, 13
        je .ok
        cmp al, 10
        je .ok
        test al, al
        jz .ok
.over:  sub dx, RDCU_HCSW_TEXT-1        ; the text's first byte
        mov di, dx
        mov word [di], '?'              ; '?' and its zero
        or [hw_given], bl
.ok:    ret

; The shell's block of design record 0008, section 10 (struct rdcu_hcsw, rdcutest.h,
; field by field), in the part given back to DOS at the end of INIT: the image reads it
; in the init entry only (rdcuusb.c, hcsw_block)
RDCU_HCSW_MAGIC equ 57534352h           ; 'RCSW'
RDCU_HCSW_TEXT  equ 96
RDCU_HCSW_EDD   equ 8
RDCU_HCSW_HC    equ 1
RDCU_HCSW_NOHC  equ 2
RDCU_HCSW_NOMSC equ 4
RDCU_HCSW_BOOT  equ 8
; outside the INI workspace, which has no room for it
ini_name        db 'RDCUSBD.INI', 0
                align 4
hcsw:
hw_magic        dd 0                    ; +0
hw_given        dd 0                    ; +4
hw_xhci         times 32 db 0          ; +8   /XPALIGN:n's value and given byte, /XDBREAD:n's at +20
                                        ;      (12 apart, as their INI rows), then reserved
hw_hc           times RDCU_HCSW_TEXT db 0       ; +40
hw_nohc         times RDCU_HCSW_TEXT db 0       ; +136
hw_edd          times RDCU_HCSW_EDD * 68 db 0   ; +232 INT 13h 48h's buffer of 66 bytes for 80h, 81h, ...
hw_boot         times 68 db 0           ; +776 the disk DOS started from (80h): its EDD 3.0 device path, saved while
                                        ;      the BIOS disks were read (record 0002, section 4.12's option (b))
hcsw_end:
; the row of /XPALIGN:n's key to its value in hw_xhci; /XDBREAD:n's row and slot follow
; both by one row, so the switch parser writes both through its row pointer
XHCI_SW_OFF     equ hw_xhci - (ini_rows + RDCU_INI_XHCIPACKETALIGN_ID * INI_ROW_SIZE)
%if RDCU_INI_XHCIDOORBELLREADBACK_ID != RDCU_INI_XHCIPACKETALIGN_ID + 1
%error "hw_xhci: the two xHCI rule keys must be adjacent rows"
%endif
%if hcsw_end - hcsw != 844
%error "hcsw: not the size of struct rdcu_hcsw (RDCU_HCSW_SIZE, rdcutest.h)"
%endif

; Called by rdcu_params, before the init entry and before any controller is taken.
; With /NOMSC, ask each BIOS disk with the extensions for its EDD path
; (record 0008, section 4.3), as rdcu_biosdisks asks it.
rdcu_hcsw_fill:
        pushad
        push es
        mov dword [hw_magic], RDCU_HCSW_MAGIC
        test dword [p_opts], OPT_NOMSC
        jz .x
        or byte [hw_given], RDCU_HCSW_NOMSC
        mov ah, 08h                     ; the BIOS's hard disks
        mov dl, 80h
        int 13h
        jc .x
        test dl, dl
        jz .x
        cmp dl, RDCU_HCSW_EDD
        jbe .n
        mov dl, RDCU_HCSW_EDD
.n:     movzx cx, dl
        mov dl, 80h
        mov si, hw_edd
.d:     push cx
        push dx
        push si
        mov ah, 41h
        mov bx, 55AAh
        int 13h
        pop si
        pop dx
        push dx
        push si
        jc .nx
        cmp bx, 0AA55h
        jne .nx
        test cx, 1
        jz .nx
        mov word [si], 66
        mov ah, 48h
        int 13h
        jnc .nx
        mov word [si], 0                ; refused: no device path, which the image reads as none
.nx:    pop si
        pop dx
        pop cx
        add si, 68
        inc dl
        loop .d
.x:     pop es
        popad
        ret

; the BIOS disks, before the take-over: their geometry and drives (rdcublki.inc, from
; WINUSB), their sector counts, and the sectors the image names one after the other,
; each handed to it by a timer call it serves without starting the worker
                align 4
bios_in:                                ; struct rdcu_biosin (rdcutest.h)
bi_drive        dd 0
bi_lba          dd 0
bi_buf          dd 0
bi_ok           dd 0
bi_next         dd 0
bi_secs         dd 0, 0
bi_chs          dd 0
bi_edd          times 68 db 0           ; INT 13h 48h with 66 bytes: EDD 3.0's device path (section 4.34)
bi_first        dw 0
bi_ss_slot      dw rq_ss               ; offsets in the DOS shell segment
bi_sp_slot      dw rq_sp
bi_req_slot     dw reqptr
bi_scratch_op   db 0
bi_n08          db 0                    ; INT 13h 08h's count before its clamp (design record 0052, section 4)
bi_n08ok        db 0                    ; 1: that call made and not failed
stop_arg        db 0                    ; stop_loop's timer argument
bd_k            db 0
edd_buf         times 30 db 0

rdcu_biosdisks:
        call read_bds
        call bd_scratch
        mov eax, [drv_lin]
        add eax, mbrbuf
        mov [bi_buf], eax
        mov ah, 08h
        mov dl, 80h
        push es
        int 13h
        pop es
        jc .noq
        mov dh, 1                       ; bi_n08ok after bi_n08
        mov [bi_n08], dx
        cmp dl, 8
        jbe .n
        mov dl, 8
.n:     mov [cb+CB_NBIOS], dl
        movzx cx, dl
        test cx, cx
        jz .noq
        mov byte [bd_k], 0
.disk:  push cx
        movzx eax, byte [bd_k]
        mov [bi_drive], eax
        mov dl, al
        add dl, 80h
        call bios_geom
        call bd_geom_regs               ; cylinders x heads x sectors
        imul eax, esi
        imul eax, ecx
        mov [bi_chs], eax
        mov [i13secs+bx], eax
        xor eax, eax
        mov [i13secshi+bx], eax
        mov [bi_secs], eax
        mov [bi_secs+4], eax
        mov si, bi_edd                  ; section 4.34: the EDD 3.0 buffer cleared for this disk
        mov cx, 17
.eddz:  mov [si], eax
        add si, 4
        loop .eddz
        call bd_drive                  ; the extensions: their sector count
        mov ah, 41h
        mov bx, 55AAh
        push dx
        int 13h
        pop dx
        jc .noedd
        cmp bx, 0AA55h
        jne .noedd
        test cx, 1
        jz .noedd
        mov si, edd_buf
        mov word [si], 30
        mov ah, 48h
        int 13h
        jc .noedd
        mov eax, [edd_buf+16]
        mov edx, [edd_buf+20]
        mov [bi_secs], eax
        mov [bi_secs+4], edx
        movzx bx, byte [bd_k]
        shl bx, 2
        mov [i13secs+bx], eax
        mov [i13secshi+bx], edx
        mov word [bi_edd], 66           ; section 4.34: EDD 3.0's device path, asked apart so
        call bd_drive                  ; that a BIOS refusing 66 bytes keeps the count above
        mov si, bi_edd
        mov ah, 48h
        int 13h
        jnc .noedd
        mov si, edd_buf                 ; refused: no device path, which the image reads as none; the
        mov di, bi_edd                  ; first answer's CHS fields kept (record 0051, section 4.4)
        mov cx, 26
        call init_copy_to_cs
        mov word [bi_edd], 26
.noedd: cmp byte [bd_k], 0              ; record 0002, section 4.12's option (b): disk 80h's
        jne .noboot                     ; device path kept for the image, whose hide plan
        mov si, bi_edd                 ; leaves its controller where it is not read
        mov di, hw_boot
        mov cx, 68
        call init_copy_to_cs
.noboot: and dword [bi_lba], 0          ; the sectors, as the image names them
.sec:   call bd_read
        cmp byte [bd_k], 0              ; section 4.12: sector 0 of disk 80h, read or not
        jne .sec2                       ; (the first sector read of it)
        cmp byte [bd0_state], BD0_NONE
        jne .sec2
        mov byte [bd0_state], BD0_READ
        cmp word [bi_ok], 0
        jne .sec2
        mov byte [bd0_state], BD0_UNREAD
.sec2:  test byte [p_own], SW_WIN
        jz .sector
        jmp .dnext                      ; /WIN has no BIOS disk matching
.sector: mov eax, RDCU_E_TIMER
        mov ebx, RDCU_TA_BIOS
        call rdcu_timed
        cmp word [bi_ok], 0             ; record 0051, section 4.1: the disks the BIOS read before
        je .rd                          ; the first start (bh_match); sector 0 is always the first
        mov cl, [bd_k]
        mov al, 1
        shl al, cl
        or [bh_rd], al
.rd:    mov eax, [bi_next]
        cmp eax, 0FFFFFFFFh
        je .dnext
        mov [bi_lba], eax
        jmp .sec
.dnext: inc byte [bd_k]
        pop cx
        dec cx
        jnz .disk
        ret
.noq:   mov byte [bd0_state], BD0_NOQUERY ; section 4.12: the BIOS named no hard disk
        ret

; Record 0002, section 4.12 (roadmap question 82): DOS started from a hard disk (INT 21h
; 3305h: the boot drive, 3 for C:) and the BIOS did not read sector 0 of its disk 80h
; into this driver's memory. The disk can then not be matched with a USB disk, and to
; take its controller would take the disk DOS runs from: CF set, and INIT fails before
; any controller is touched, the controllers left to the BIOS. The lines are drafts.
; Section 4.12, "Where the BIOS does not say": only a sector 0 read lets the controllers
; be taken; a BIOS that failed INT 13h 08h for 80h or named no hard disk, so that no
; sector was asked for, and a state never reached, leave them to the BIOS as an unread
; sector does.
; Its option (b), with record 0008, section 4.3: where disk 80h's EDD 3.0 device path
; was read and names a USB disk on PCI (bd_bootusb), the image leaves that controller,
; and its group, to the BIOS (RDCU_HCSW_BOOT) and takes the rest; where none was read,
; or one of no USB disk on PCI, every controller is left as above.
BD0_NONE        equ 0                   ; sector 0 of 80h not asked for
BD0_NOQUERY     equ 1                   ; INT 13h 08h failed, or no hard disk named
BD0_UNREAD      equ 2                   ; asked for and not read into this driver's memory
BD0_READ        equ 3                   ; read
; Record 0010, section 19.8: under /WIN, whether the BIOS uses a USB controller (rdcubusb.c).
RDCU_TA_BIOSUSB      equ 29             ; rdcutest.h
RDCU_TR_BIOSUSB_NONE equ 82
bd0_state       db BD0_NONE
msg_bootd0      db DRVNAME, ': the BIOS did not name the disk DOS started from (80h): the USB controllers are left to the BIOS', 13, 10, '$'
msg_bootd1     db DRVNAME, ': the BIOS did not read the disk DOS started from (80h) into the driver', 39, 's memory: the USB controllers are left to the BIOS', 13, 10, '$'
msg_bootd2      db DRVNAME, ': load the driver with DEVICE= in place of DEVICEHIGH= to have it take them', 13, 10, '$'
msg_bootd3      db DRVNAME, ': the BIOS did not read the disk DOS started from (80h) into the driver', 39, 's memory: the BIOS names its controller by EDD 3.0', 13, 10, '$'
rdcu_bootdisk:
        test byte [p_own], SW_WIN
        jz .read
        cmp byte [ho_bootdl], 3
        jb .ok
; Record 0010, section 19.8: under /WIN no controller is started, so no USB disk can be
; matched. A device path names its controller, or says that the disk is not USB; without
; one, a BIOS that uses a USB controller may have DOS on it, and nothing is offered.
        call bd_bootusb
        jc .nousb
        or byte [hw_given], RDCU_HCSW_BOOT
        ret
.nousb: call bd_bootother
        jnc .read
        push eax
        push ebx
        mov eax, RDCU_E_TIMER
        mov ebx, RDCU_TA_BIOSUSB
        call rdcu_timed
        cmp eax, RDCU_TR_BIOSUSB_NONE
        pop ebx
        pop eax
        je .read
        mov byte [quiet], 0
        mov dx, msg_bootd0
        call print
        stc
        ret
.read:  cmp byte [bd0_state], BD0_READ
        je .ok
        mov ax, 3305h
        xor dx, dx
        int 21h
        cmp dl, 3
        jb .ok
        call bd_bootusb                 ; option (b): a device path names the disk's USB controller
        jnc .hide
        mov byte [quiet], 0             ; an error: on the screen with /Q as well
        cmp byte [bd0_state], BD0_UNREAD
        je .unread
        mov dx, msg_bootd0
        call print
        stc
        ret
.unread:
        mov dx, msg_bootd1
        call print
        mov ax, cs
        cmp ax, 0A000h
        jb .low
        mov dx, msg_bootd2
        call print
.low:   stc
        ret
.hide:  or byte [hw_given], RDCU_HCSW_BOOT   ; the image leaves its controller and its group
        mov dx, msg_bootd3
        call print
.ok:    clc
        ret

; CF clear where hw_boot holds the EDD 3.0 device path of a USB disk on PCI, by the
; checks of the image's rdcu_edd_pci_usb (rdcuos.c) short of the names' padding and the
; location's range, which the image makes: the size, the key BEDDh, the path's length
; 24h, the host bus "PCI", the interface "USB" and the path's checksum. A BIOS that
; answers 26 or 30 bytes and no path, as SeaBIOS does for a USB disk, or the path of a
; disk that is not USB, is CF set: section 4.12's lines, as before (question 947).
bd_bootusb:
        call bd_pathok
        jc .no
        cmp word [hw_boot+24h], 'PC'
        jne .no
        cmp byte [hw_boot+26h], 'I'
        jne .no
        cmp word [hw_boot+28h], 'US'
        jne .no
        cmp byte [hw_boot+2Ah], 'B'
        jne .no
        clc
        ret
.no:    stc
        ret

; CF clear where hw_boot holds a whole path that names an interface which is not USB (ATA,
; SCSI, another): the disk is not a USB disk (record 0010, section 19.8).
bd_bootother:
        call bd_pathok
        jc .no
        cmp byte [hw_boot+28h], ' '
        jbe .no
        cmp word [hw_boot+28h], 'US'
        jne .yes
        cmp byte [hw_boot+2Ah], 'B'
        je .no
.yes:   clc
        ret
.no:    stc
        ret

; CF clear where hw_boot holds a whole EDD 3.0 device path: the size, the key BEDDh, the
; length 24h and the checksum.
bd_pathok:
        cmp word [hw_boot], 1Eh
        jb .no
        cmp word [hw_boot+1Eh], 0BEDDh
        jne .no
        cmp byte [hw_boot+20h], 24h
        jne .no
        push si
        push cx
        mov si, hw_boot+1Eh
        mov cx, 24h
        xor al, al
.sum:   add al, [si]
        inc si
        loop .sum
        test al, al
        pop cx
        pop si
        jnz .no
        clc
        ret
.no:    stc
        ret

; sector bi_lba of BIOS disk bd_k, using its CHS geometry; bi_ok tells the image
; whether the BIOS wrote a sector.
bd_read:
        pushad
        push es
        and word [bi_ok], 0
        call bd_geom_regs
        jcxz .x
        test esi, esi
        jz .x
        mov ebp, eax
        mov eax, [bi_lba]
        xor edx, edx
        div ecx
        inc dx
        mov di, dx                      ; the sector, from 1
        xor edx, edx
        div esi                         ; EAX the cylinder, DL the head
        cmp eax, ebp
        jae .x
        mov dh, dl
        mov ch, al
        mov cl, ah
        shl cl, 6
        mov ax, di
        or cl, al
        call bd_drive
        mov [bd_cx], cx
        mov [bd_dx], dx
        mov bx, [bd_seg]
        test bx, bx
        jz .own
        pushf
        cli                            ; no new hook between the scan and BIOS entry
        mov al, RDCU_BS_RECHECK
        call bd_scall
        mov bx, [bd_seg]
        cmp ax, bx
        jne .discard
        call bd_borrow
        jnc .ok
        jnz .restore                   ; BIOS error, keep the candidate
        mov al, RDCU_BS_READ
        call bd_scall
.discard:
        popf
        and word [bd_seg], 0
.own:   push cs
        pop es
        mov bx, mbrbuf
        pushf
        call bd_one
        jc .restore
.ok:    inc word [bi_ok]
.restore:
        popf
.x:     pop es
        popad
        ret

bd_seg          dw 0

; The image selects by the DOS linear view. The BIOS needs the physical view.
bd_scratch:
        mov ax, cs
        cmp ax, 0A000h
        jb .done
        push es
        les si, [lol_ptr]
        mov ax, [es:si-2]
        mov [bi_first], ax
        pop es
        mov al, RDCU_BS_HIGH
        call bd_scall
        cmp ax, 0A000h
        jae .done                       ; the gate can return -1
        mov [bd_seg], ax
        test ax, ax
        jz .done
        cmp byte [vcpi_ok], 0
        je .done
        call bd_page
        jc .unmapped
        add ax, 31
        call bd_page
        jnc .done
.unmapped:
        and word [bd_seg], 0
        mov al, RDCU_BS_MAPPING
        jmp short bd_scall
.done:  ret

bd_scall:
        mov [bi_scratch_op], al
        mov eax, RDCU_E_TIMER
        mov ebx, RDCU_TA_SCRATCH
        jmp rdcu_timed

bd_page:
        pushad
        push ds
        push es
        shr ax, 8
        mov cx, ax
        movzx ebx, ax
        shl ebx, 12
        push ebx
        mov ax, 0DE06h
        int 67h
        pop ebx
        test ah, ah
        jnz .bad
        cmp edx, ebx
        je .done
.bad:   stc
.done:  pop es
        pop ds
        popad
        ret
; The image has consumed the settings text during INIT. Preserve the loader
; bytes in bd_save even when bd_one reports a failed read.
bd_borrow:
        push ds
        pop es
        mov ds, bx
        xor si, si
        mov di, bd_save
        call bd_copy
        push ds
        pop es
        push cs
        pop ds
        xor bx, bx
        call bd_one
        pushf
        push es
        push es
        pop ds
        push cs
        pop es
        xor si, si
        mov di, mbrbuf
        call bd_copy
        pop es
        push cs
        pop ds
        mov si, bd_save
        xor di, di
        call bd_copy
        popf
        ret

bd_copy:
        mov cx, 512
        jmp init_copy_bytes

; ES:BX the buffer: filled with E5h, then the sector read into it by INT 13h 02h with
; bd_cx and bd_dx. CF clear means the sector was read. On failure, ZF distinguishes
; an untouched fill (set) from a BIOS error (clear). An untouched fill can mean
; the BIOS wrote to physical memory that does not back this buffer.
bd_cx           dw 0
bd_dx           dw 0
bd_one:
        pushad
        call bd_fill_regs
        cld
        rep stosw
        mov cx, [cs:bd_cx]
        mov dx, [cs:bd_dx]
        mov ax, 0201h
        push ds
        push es
        push bx
        int 13h
        cli                            ; the BIOS may have enabled interrupts
        pop bx
        pop es
        pop ds
        cld
        jc .error
        call bd_fill_regs
        repe scasw
        je .fail
        popad
        clc
        ret
.error: or ax, 1                       ; clear ZF regardless of BIOS flags
.fail:  popad
        stc
        ret

bd_geom_regs:
        movzx bx, byte [bd_k]
        shl bx, 2
        movzx eax, word [cb+CB_BIOSGEOM+bx]
        movzx esi, byte [cb+CB_BIOSGEOM+bx+2]
        movzx ecx, byte [cb+CB_BIOSGEOM+bx+3]
        test esi, esi                   ; record 0051, section 4.4: 256 heads are kept as 0
        jnz .x                          ; (DH FFh), where there is a geometry, as i13geom reads them
        test ecx, ecx
        jz .x
        mov si, 256
.x:     ret

bd_drive:
        mov dl, [bd_k]
        add dl, 80h
        ret

bd_fill_regs:
        mov di, bx
        mov cx, 256
        mov ax, 0E5E5h
        ret

; The shut down entry's USB_ERR_DMAKEPT (rdc-usb-core's usbnt.h, its record 0015): a
; controller's halt was not proven, and it may still read and write the pool. The block
; is then left allocated and locked, its handle forgotten, for the rest of the run, and
; one line says so (record 0002, section 4.13; a draft line). Any other result frees it.
RDCU_SR_KEPT    equ -10

; The XMS block given back: unlocked (an error where it was not yet locked is of no
; account) and freed, its handle then 0, so that no path frees it twice. Called by
; init_fail on every failed INIT (load_core's failures after the block is allocated,
; setup_pm's) and by rdcu_fail; a block rdcu_fail kept has its handle 0 already
; (record 0002, sections 4.13 and 4.26). Nothing is done where no block is held.
rdcu_emb_free:
        push ax
        push bx
        push dx
        mov dx, [emb_handle]
        test dx, dx
        jz .x
        mov ah, 0Dh
        call far [xmsentry]
        mov dx, [emb_handle]
        mov ah, 0Ah
        call far [xmsentry]
        mov word [emb_handle], 0
.x:     pop dx
        pop bx
        pop ax
        ret
shut_ret_v      dd 0
msg_kept        db DRVNAME, ': the driver', 39, 's XMS block is kept, allocated and locked', 13, 10, '$'

; INIT calls this once, before rdcu_sett_load reuses the workspace.
%macro rdcu_indos_code 0
; A hardware IRQ can ask dos_safe during the boot wait, before polls_on.
rdcu_indos_init:
        push ax
        push es
        push bx
        mov ah, 34h
        int 21h
        mov [indos_ptr], bx
        mov [indos_ptr+2], es
%if RDCU_API_V09
        int 12h                        ; conventional memory, in KiB
        cmp ax, 640
        jbe .ceiling
        mov ax, 640
.ceiling:
        shl ax, 6
        mov [s14_ceiling], ax
        ; Ralf Brown's Interrupt List, INT 21h 5D06h and the DOS SDA.
        ; Qualify its current PSP word against INT 21h AH=62h.
        push si
        push ds
        mov ax, 5D06h
        stc
        int 21h
        jc .no_psp
        add si, 11h                    ; include both bytes of the PSP word
        jc .no_psp
        dec si
        mov ah, 62h
        int 21h
        cmp bx, [si]
        jne .no_psp
        mov [cs:s14_psp], si
        mov [cs:s14_psp+2], ds
.no_psp:
        pop ds
        pop si
%endif
        pop bx
        pop es
        pop ax
        ret
%endmacro

rdcu_fail:
        mov byte [i13done], 0           ; the hold answers again while the controllers are stopped
        mov bx, 66 << 8 | RDCU_TA_NVSTOP ; the NVMe controllers' ordered stops before the shut down entry
        call stop_loop
        mov eax, RDCU_E_SHUT
        xor ebx, ebx
        call rdcu_timed
        mov [shut_ret_v], eax
        call rdcu_mask_screen
        call rdcu_irq_end
        jc .keep_shell
        push ds                         ; INT 08h put back (rdcu_params hooked it)
        lds dx, [old08]
        mov ax, 2508h
        int 21h
        pop ds
        mov byte [core_ok], 0
        call ldr_back                   ; RDCUBOOT.BIN started again (record 0017, section 10.5)
        call bh_fail                    ; record 0051, section 4.1 (5): the hold removed, or kept
        cmp byte [ldr_keep], 0          ; this image's controllers not stopped: kept as below
        jne .kept
        cmp dword [shut_ret_v], RDCU_SR_KEPT
        je .kept
        cmp dword [shut_ret_v], -1      ; the call refused: no stop was made
        jne .free
.kept:
        mov byte [quiet], 0             ; an error: on the screen with /Q as well
        mov dx, msg_kept
        call print
        mov word [emb_handle], 0
        jmp .ni
.free:  call rdcu_emb_free
.ni:    cmp byte [bh_stay], 0
        jne bh_stay_on                  ; resident with the hold, or for a later hook of it
        mov dx, msg_notinst
        call print
        jmp init_fail
.keep_shell:
        call rdcu_rst_hook
        call rdcu_win_hook
        mov byte [quiet], 0
        mov dx, msg_kept
        call print
        call bh_fail                    ; its reads of the BIOS before the polls go on
        mov byte [polls_on], 1
        jmp init_block

; ---------------------------------------------------------------------------
; The image's header checked at loading (record 0002, section 4.14): the version of
; rdc-usb-core's host contract the image was built with, at +44, against the one this
; shell was built with; and the image with its pool within the core window, 8 MB in two
; page tables (roadmap question 33: one table of 4 MB while everything fit; design record
; 0042, section 3.3, question 1081: two since rdc-usb-core's contract 0.38). DS:BX = the header's first 128 bytes, as
; load_core read them. CF set: refused, its line printed (on the screen with /Q too).
%ifndef RDCU_CONTRACT
%error RDCU_CONTRACT (the core contract's version) is not defined: build with scripts\build.ps1
%endif
CORE_WINDOW     equ 800000h                     ; two page tables (setup_pm; design record 0042, section 3.3)
RDCU_PARAMS_MAGIC equ 32504452h                 ; 'RDP2': the init entry's parameters' mark (rdcutest.h)
RDCU_REPORT_MAGIC equ 50524452h                 ; 'RDRP': its mark for rp_text's request (rdcutest.h)
msg_hver1       db DRVNAME, ': ', COREFILE, ' is built for core contract $'
msg_hver2       db '; this ', DRVNAME, '.SYS needs $'
msg_pver1       db DRVNAME, ': ', COREFILE, "'s init parameters are not this ", DRVNAME, '.SYS', 39, 's', 13, 10, '$'
msg_hbig1       db DRVNAME, ': ', COREFILE, ' and its pool need $'
msg_hbig2       db ' KB, more than the core window', 39, 's 8192 KB$'
%include "rdculd.inc"                   ; rdcu_hdr_sane, rdcu_rd_check (record 0002, section 4.38)

; load_core's refusal by rdcu_hdr_check, jumped to from it: the file closed, CF set,
; back to load_core's caller (load_core keeps nothing on the stack there)
rdcu_hdr_bad:
        call close_core
        stc
        ret

; Branch B's INIT policy, before probing any USB controller. BX is the
; length of the directory prefix in pathbuf, as parsed for the DOS image.
; In INIT's early part (rdcudos.asm, early_begin): do_init and the settings file's first pass
; alone call into it.
%macro rdcu_ho_early 0
rdcu_ho_config:
        mov al, [ho_switches]
        cmp al, RDHO_SW_WIN | RDHO_SW_NOVXD
        je .conflict
        cmp byte [ho_target], RDHO_WIN31
        ja .selector
        test al, RDHO_SW_WIN
        jz .selected
        cmp byte [ho_target], 0
        je .selector
.selected:
        mov al, [ho_target]
        test al, al
        jz .ok
        test byte [ho_switches], RDHO_SW_NOVXD
        jnz .ok

        ; Both sides bound the exchange to conventional memory. Keep the
        ; compatibility path when the DOS shell itself loads in a UMB.
        call rdcu_ho_memory
        jc .no_offer
        mov al, [ho_target]
        mov [ho_block + RDHO_HEADER.target], al
        mov [ho_file+2], cs
        mov [ho_reference+2], cs
        push es
        push cs
        pop es
        mov si, pathbuf
        mov di, ho_path
        cld
%ifdef RDCU_TEST_HO20
        ; Select the companion's medium by DOS's current drive at 1605h.
        mov al, '\'
        stosb
        mov al, [ho_target]
%else
        mov cx, bx
        rep movsb
%endif
        mov si, ho_bt31
        mov dx, ho_name31
        cmp al, RDHO_WIN31
        je .bridge
        mov si, ho_bt30
        mov dx, ho_name30
.bridge:
        mov [ho_nameat], di             ; where the image's name begins in ho_path
        ; The image with the bridge (record 0054) where it is installed and the
        ; bridge is not left out; else the plain one, so that an absent file is
        ; never named to Windows.
        test dword [p_own], SW_NOBT
        jnz .plain
        push bx
        push di
        push dx
.bcopy: lodsb
        stosb
        test al, al
        jnz .bcopy
        mov dx, ho_path
        mov ax, 3D00h
        int 21h
        jc .absent
        mov bx, ax
        mov ah, 3Eh
        int 21h
        clc
.absent:
        pop dx
        pop di
        pop bx
        jnc .chosen
.plain: mov si, dx
.copy:  lodsb
        stosb
        test al, al
        jnz .copy
        ; With /WINVXD:30, is the 3.1 image there too, of the same pair (both bridge
        ; names differ from the plain ones at the same places)? rdcu_ho_give asks at
        ; Windows' start.
.chosen:
        cmp byte [ho_target], RDHO_WIN30
        jne .named
        push ax
        push bx
        push dx
        mov di, [ho_nameat]             ; "RDCUW30.386" or "RDCUW30B.386" in ho_path
        mov byte [ho_win30], 1
        mov word [di+4], 'EN'
        mov byte [di+6], 'H'
        mov dx, ho_path
        mov ax, 3D00h
        int 21h
        jc .not31
        mov bx, ax
        mov ah, 3Eh
        int 21h
        mov byte [ho_have31], 1
.not31: mov word [di+4], 'W3'
        mov byte [di+6], '0'
        pop dx
        pop bx
        pop ax
.named: pop es

%ifdef RDCU_TEST_HO19
        test dword [p_opts], OPT_NOXHCI
        jz .test_ready
        or byte [p_own], 10h           ; RDCU_SW_TEST_HO19_HALT in rdcutest.h
.test_ready:
%endif
        ; The timed image snapshot fills the other settings at 1605h.
        mov al, [ho_switches]
        mov [ho_block + RDHO_HEADER.switches], al
        test al, RDHO_SW_WIN
        jz .ok
        or byte [p_own], SW_WIN
.ok:    clc
        ret
.no_offer:
        test byte [ho_switches], RDHO_SW_WIN
        jnz .range
        mov byte [ho_target], 0
        mov si, e9_ho_range
        call e9_str
        jmp .ok
.range:
        mov dx, msg_ho_win_range
        jmp .bad
.conflict:
        mov dx, msg_ho_conflict
        jmp .bad
.selector:
        mov dx, msg_ho_selector
.bad:   call print
        stc
        ret

ho_name30       db 'RDCUW30.386', 0
ho_name31       db 'RDCUENH.386', 0
ho_bt30         db 'RDCUW30B.386', 0
ho_bt31         db 'RDCUENHB.386', 0
msg_ho_conflict db 'RDCUDOS: /WIN and /NOVXD cannot be used together', 13, 10, '$'
msg_ho_win_range db 'RDCUDOS: /WIN requires the hand-over block in conventional memory', 13, 10, '$'
msg_ho_selector db 'RDCUDOS: enhanced mode image selection requires /WINVXD:30 or /WINVXD:31', 13, 10, '$'
e9_ho_range     db 'shell: enhanced mode offer requires the DOS block in conventional memory', 13, 10, 0


; Common conventional-memory bound for the hand-over and the INI /WIN.
rdcu_ho_memory:
        mov eax, [drv_lin]
        add eax, ho_block
        cmp eax, RDHO_LOW
        jb .low
        cmp eax, RDHO_HIGH - RDHO_SIZE + 1
        cmc
        ret
.low:   stc
        ret
%endmacro
; Read by rdcu_params, long after the early part is gone.
%ifdef RDCU_TEST_HO21
e9_ho_pci_probe db 'HO19 PROBE PCI', 13, 10, 0
%endif
