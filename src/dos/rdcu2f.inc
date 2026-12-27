; rdcu2f.inc - RDCUDOS.SYS: INT 2Fh hooked again where a program put back the vector the
; driver found (design record 0007, section 3.1; roadmap questions 119, 372 and 373).
;
; Adapted from WINUSB 1.2's src/dos/winstor.asm, lines 1446-1488 (chk2f;
; https://github.com/ages2001/WINUSB, commit
; 931b07fed072d1234be0c9c70c0760d43a746722), which carries no notice of its own; arrived
; on the author's grant as docs/legal-provenance.md records it (D3, D23). Held to WINUSB's
; lines by scripts/arrival/dos-ranges.json. Included by rdcudos.asm, resident.
;
; Edits: the driver is hooked again only where INT 2Fh is old2f, the vector it chains to,
; and old2f stays as it is: the chain below the driver is then the one it has had since
; it was loaded, so hooking again makes no loop that was not there. WINUSB asks through
; the chain whether the driver still answers, and chains to whatever it finds: a program
; that keeps that answer to itself and passes other calls to the driver is then chained
; to by the driver and chains to it, and a call no one answers never ends; no call made
; through the chain can show that it does not reach the driver. Where the vector is any
; other, nothing is done (the interface may be lost). The check is made at the first safe
; tick after 64 ticks that pass, by the shell's 32-bit count, not at every 64th safe one;
; and the interrupt flag is left as the caller had it (do_poll needs interrupts off).
; The INT 2Fh hook (the API of the driver) must stay reachable. A program that took the
; vector before the driver hooked it (the command shell, when the driver came later with
; DEVLOAD) may put its old value back. Every 64 ticks, when the vector is not this
; driver's: hooked again where it is the one the driver found (the head of this file).
chk2f_last      dd 0                    ; st_irq0 at the last check
chk2f:
        cmp byte [cs:ho_on], 0
        jne .r
        push eax
        mov eax, [cs:st_irq0]
        sub eax, [cs:chk2f_last]
        cmp eax, 64
        pop eax
        jb .r
        push eax
        mov eax, [cs:st_irq0]
        mov [cs:chk2f_last], eax
        pop eax
        push ds
        push es
        pusha
        pushf
        cli
        xor ax, ax
        mov ds, ax
        mov ax, cs
        cmp word [2Fh*4], rdcu_int2f
        jne .probe
        cmp [2Fh*4+2], ax
        je .ok
.probe: mov ax, [2Fh*4]                 ; the vector the driver found and chains to?
        cmp ax, [cs:old2f]
        jne .ok
        mov ax, [2Fh*4+2]
        cmp ax, [cs:old2f+2]
        jne .ok
        mov word [2Fh*4], rdcu_int2f
        mov [2Fh*4+2], cs
.ok:    popf
        popa
        pop es
        pop ds
.r:     ret

