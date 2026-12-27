; cdstest.asm - CDSTEST.COM: the driver's cds_sync (src/dos/rdcucds.inc, design record 0002,
; sections 4.9 and 4.9.1) run on DOS tables made here, in the program's own memory, and its
; writes checked. Test code, not a driver of this project; run in a DOS guest (cacherun.py).
;
; The file is included as the driver includes it, with the control block's offsets of
; rdcures.inc given here. A List of Lists, a CDS array of eight entries (LASTDRIVE H:) and
; three DPBs are made; the driver's units 0 to 2 are E: to G:. A DPB names "this driver"
; with the device header CS:0000, as the driver's header is at offset 0 of its segment. The
; cases: a stick's letter shown; a cache (as MS-DOS 6.22's SMARTDRV does) puts its own
; header into the DPB, and the letter is still hidden when the stick goes and shown when it
; comes back; an entry naming another DPB is left alone and the slot marked taken; a letter
; of another driver left alone; a DPB never seen with this driver's header not touched,
; until it names this driver. Prints the number of checks and of failures; exit code 1 on
; any failure.
;
;   nasm -f bin -I src/dos/ -o CDSTEST.COM tests/dos-host/cdstest.asm

        org 100h
        jmp start

RDCU_MAXU       equ 16
CB_NUNITS       equ 0
CB_FIRSTDRIVE   equ 1
CB_DOSVER       equ 8
CB_UNITS        equ 212
cb:             times CB_UNITS + 64 * RDCU_MAXU db 0

lol_ptr dd 0
%include "rdcucds.inc"

LETTERS equ 8
lol:    times 22h db 0
cds:    times LETTERS * 58h db 0
dpb0:   times 20h db 0
dpb1:   times 20h db 0
dpb2:   times 20h db 0
FOREIGN equ 1234h                       ; a device header's offset that is not this driver's
checks  dw 0
fails   dw 0

; CDS entry of letter n into BX
%macro cdsent 1
        mov bx, cds + (%1) * 58h
%endmacro

start:
        ; the List of Lists: the CDS array at 16h, LASTDRIVE at 21h
        mov word [lol+16h], cds
        mov [lol+18h], cs
        mov byte [lol+21h], LETTERS
        mov word [lol_ptr], lol
        mov [lol_ptr+2], cs
        mov byte [first_ok], 1          ; first_drive not run: the first letter given here
        mov byte [cb+CB_NUNITS], 3
        mov byte [cb+CB_FIRSTDRIVE], 4  ; E:
        mov byte [cb+CB_DOSVER+1], 6
        mov byte [cb+CB_UNITS], 2       ; units 0 to 2: slots (UT_SLOT)
        mov byte [cb+CB_UNITS+64], 2
        mov byte [cb+CB_UNITS+128], 2
        ; the DPBs: drive, unit, device header at 13h
        mov byte [dpb0], 4
        mov byte [dpb0+1], 0
        mov word [dpb0+13h], 0          ; this driver
        mov [dpb0+15h], cs
        mov byte [dpb1], 5
        mov byte [dpb1+1], 1
        mov word [dpb1+13h], FOREIGN    ; another driver's
        mov [dpb1+15h], cs
        mov byte [dpb2], 6
        mov byte [dpb2+1], 2
        mov word [dpb2+13h], FOREIGN    ; a cache's header from the start
        mov [dpb2+15h], cs
        ; the entries: E: (unit 0) empty, F: another driver's letter, G: empty
        cdsent 4
        mov word [bx+43h], 0
        mov word [bx+45h], dpb0
        mov [bx+47h], cs
        cdsent 5
        mov word [bx+43h], 4000h
        mov word [bx+45h], dpb1
        mov [bx+47h], cs
        cdsent 6
        mov word [bx+43h], 0
        mov word [bx+45h], dpb2
        mov [bx+47h], cs

        ; 1. unit 0's stick present: E: shown at its root, its DPB recorded
        or byte [cb+CB_UNITS+1], 1      ; US_PRESENT
        call cds_sync
        cdsent 4
        mov ax, [bx+43h]
        mov dx, 4000h
        call expect                     ; 1: E: valid
        mov ax, [bx]
        mov dx, 'E:'
        call expect                     ; 2: its path E:
        mov ax, [cds_dpb]
        mov dx, dpb0
        call expect                     ; 3: unit 0's DPB recorded
        cdsent 5
        mov ax, [bx+43h]
        mov dx, 4000h
        call expect                     ; 4: F: another driver's, left
        mov al, [cb+CB_UNITS+64+1]
        and ax, 20h
        mov dx, 20h
        call expect                     ; 5: unit 1 marked taken (US_TAKEN)
        cdsent 6
        mov ax, [bx+43h]
        xor dx, dx
        call expect                     ; 6: G: empty, hidden

        ; 2. a cache loaded: its own header and unit numbers put into unit 0's DPB; the stick goes
        mov word [dpb0+13h], FOREIGN + 10h
        mov byte [dpb0+1], 4
        and byte [cb+CB_UNITS+1], ~1
        call cds_sync
        cdsent 4
        mov ax, [bx+43h]
        xor dx, dx
        call expect                     ; 7: E: hidden

        ; 3. the stick back: E: shown again at its root, though the DPB names the cache
        or byte [cb+CB_UNITS+1], 1
        mov word [bx], 'X:'
        mov word [bx+2], 'Y'
        call cds_sync
        cdsent 4
        mov ax, [bx+43h]
        mov dx, 4000h
        call expect                     ; 8: E: valid
        mov ax, [bx]
        mov dx, 'E:'
        call expect                     ; 9: its path E:
        mov ax, [bx+2]
        mov dx, '\'
        call expect                     ; 10: at the root
        mov al, [cb+CB_UNITS+1]
        and ax, 20h
        xor dx, dx
        call expect                     ; 11: unit 0 not taken

        ; 4. E:'s entry made to name another DPB (another driver's, valid): left, unit 0 taken
        mov word [bx+45h], dpb1
        and byte [cb+CB_UNITS+1], ~1
        call cds_sync
        cdsent 4
        mov ax, [bx+43h]
        mov dx, 4000h
        call expect                     ; 12: not hidden
        mov al, [cb+CB_UNITS+1]
        and ax, 20h
        mov dx, 20h
        call expect                     ; 13: unit 0 marked taken
        mov word [bx+45h], dpb0         ; put back
        mov word [bx+43h], 0

        ; 5. G:'s DPB never seen naming this driver: not touched with its stick present
        or byte [cb+CB_UNITS+128+1], 1
        call cds_sync
        cdsent 6
        mov ax, [bx+43h]
        xor dx, dx
        call expect                     ; 14: G: still hidden (the stated limit)
        mov ax, [cds_dpb+8]
        or ax, [cds_dpb+10]
        xor dx, dx
        call expect                     ; 15: nothing recorded for unit 2
        ;    and once it names this driver: shown and recorded
        mov word [dpb2+13h], 0
        call cds_sync
        cdsent 6
        mov ax, [bx+43h]
        mov dx, 4000h
        call expect                     ; 16: G: valid
        mov ax, [cds_dpb+8]
        mov dx, dpb2
        call expect                     ; 17: unit 2's DPB recorded

        ; the result
        mov dx, s_res
        mov ah, 9
        int 21h
        mov ax, [checks]
        call dec5
        mov dx, s_chk
        mov ah, 9
        int 21h
        mov ax, [fails]
        call dec5
        mov dx, s_fail
        mov ah, 9
        int 21h
        mov ax, 4C00h
        cmp word [fails], 0
        je .x
        mov al, 1
.x:     int 21h

; a check: AX the value read, DX the value wanted; a failure printed with its number
expect: inc word [checks]
        cmp ax, dx
        je .ok
        inc word [fails]
        push dx
        push ax
        mov dx, s_bad
        mov ah, 9
        int 21h
        mov ax, [checks]
        call dec5
        mov dx, s_got
        mov ah, 9
        int 21h
        pop ax
        call dec5
        mov dx, s_want
        mov ah, 9
        int 21h
        pop ax
        call dec5
        mov dx, s_crlf
        mov ah, 9
        int 21h
.ok:    ret

; AX printed in decimal
dec5:   push bx
        push cx
        push dx
        mov bx, 10
        xor cx, cx
.d:     xor dx, dx
        div bx
        push dx
        inc cx
        or ax, ax
        jnz .d
.p:     pop dx
        add dl, '0'
        mov ah, 2
        int 21h
        loop .p
        pop dx
        pop cx
        pop bx
        ret

s_res   db "cdstest: $"
s_chk   db " checks, $"
s_fail  db " failures", 13, 10, "$"
s_bad   db "FAIL check $"
s_got   db ": read $"
s_want  db ", wanted $"
s_crlf  db 13, 10, "$"
