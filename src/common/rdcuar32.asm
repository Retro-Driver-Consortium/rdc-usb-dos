; rdcuar32.asm - the 64-bit arithmetic helpers that Open Watcom 2's wcc386 calls from
; 32-bit flat code, this repository's own, so that no driver or core image links a C
; runtime library (roadmap task 0.14, question 15).
;
; Written new in rdc-usb-dos; its design record is design record 0005, section 3 (the
; new assembly). Not from Open Watcom's library and not from WINUSB: only the names
; and the registers are Open Watcom's, as its code generator calls them (record 0005,
; section 3.1, read from wcc386's output with wdis).
;
; The calls, as wcc386 makes them (a in EDX:EAX, b in ECX:EBX, high half first):
;   __U8M, __I8M    EDX:EAX = a * b, the low 64 bits (the same for both signs)
;   __U8D           EDX:EAX = a / b, ECX:EBX = a % b, unsigned
;   __I8D           the same, signed: the quotient truncated toward zero, the
;                   remainder of the dividend's sign
;   __U8RS, __I8RS  EDX:EAX = a >> n, logical or arithmetic; n in EBX
;   __U8LS, __I8LS  EDX:EAX = a << n; n in EBX
; Every register but the results is kept, beyond what wcc386 asks, so that no caller
; depends on which it may lose. A shift takes its count modulo 64 (C leaves 64 and above
; undefined). A division by zero raises the divide error, as the processor's DIV does;
; the signed quotient of -2^63 by -1 is -2^63 (C leaves it undefined).
;
; RDCU_AR_SEG names the code segment (default _TEXT, class CODE, where the library's
; helpers were placed). RDCU_AR_PREFIX, when defined, is put before each name, so that
; the host test can link these beside the build host's own library.
        bits 32
        cpu 386

%ifndef RDCU_AR_SEG
%define RDCU_AR_SEG _TEXT
%endif
%ifdef RDCU_AR_PREFIX
%define NAME(n) RDCU_AR_PREFIX %+ n
%else
%define NAME(n) n
%endif

segment RDCU_AR_SEG public class=CODE use32 align=4

global NAME(__U8M), NAME(__I8M), NAME(__U8D), NAME(__I8D)
global NAME(__U8RS), NAME(__I8RS), NAME(__U8LS), NAME(__I8LS)

; ---- multiply: (ah:al) * (bh:bl) mod 2^64 = al*bl + ((ah*bl + al*bh) << 32)
NAME(__U8M):
NAME(__I8M):
        push esi
        push edi
        mov esi, edx
        imul esi, ebx           ; ah * bl, low half
        mov edi, ecx
        imul edi, eax           ; bh * al, low half
        add esi, edi
        mul ebx                 ; EDX:EAX = al * bl
        add edx, esi
        pop edi
        pop esi
        ret

; ---- unsigned divide
NAME(__U8D):
        test ecx, ecx
        jnz .wide
        ; a divisor below 2^32: two divisions of 64 by 32 bits, the high half first,
        ; its remainder the high half of the second; ECX, the remainder's high half, is 0
        push esi
        mov esi, eax
        mov eax, edx
        xor edx, edx
        div ebx                 ; EAX = ah / b, EDX = ah % b
        xchg eax, esi           ; ESI = the quotient's high half, EAX = al
        div ebx                 ; EAX = the quotient's low half, EDX = the remainder
        mov ebx, edx
        mov edx, esi
        pop esi
        ret
.wide:
        ; a divisor of 2^32 or more: the quotient fits 32 bits, and the first 32 steps of
        ; a long division would only shift the dividend's high half into the remainder,
        ; so the remainder starts as ah and the 32 steps take al's bits, the quotient's
        ; bits shifted into EAX as al's leave it. The remainder is 65 bits wide during a
        ; step: its carry out means it is above the divisor.
        push esi
        push edi
        push ebp
        mov esi, edx            ; the remainder, EDI:ESI
        xor edi, edi
        mov ebp, 32
.step:
        add eax, eax
        adc esi, esi
        adc edi, edi
        jc .sub
        cmp edi, ecx
        jb .next
        ja .sub
        cmp esi, ebx
        jb .next
.sub:
        sub esi, ebx
        sbb edi, ecx
        inc eax                 ; the quotient bit; bit 0 is 0 after the shift
.next:
        dec ebp
        jnz .step
        xor edx, edx
        mov ebx, esi
        mov ecx, edi
        pop ebp
        pop edi
        pop esi
        ret

; ---- signed divide: by the magnitudes, the signs put back
NAME(__I8D):
        push esi
        push edi
        mov esi, edx            ; bit 31: the dividend's sign, the remainder's
        mov edi, edx
        xor edi, ecx            ; bit 31: the quotient's sign
        test edx, edx
        jns .apos
        neg edx
        neg eax
        sbb edx, 0
.apos:
        test ecx, ecx
        jns .bpos
        neg ecx
        neg ebx
        sbb ecx, 0
.bpos:
        call NAME(__U8D)
        test edi, edi
        jns .qpos
        neg edx
        neg eax
        sbb edx, 0
.qpos:
        test esi, esi
        jns .rpos
        neg ecx
        neg ebx
        sbb ecx, 0
.rpos:
        pop edi
        pop esi
        ret

; ---- shifts: a count of 32 or more moves one half first; SHRD, SHLD and the shifts
; take the count modulo 32
NAME(__U8RS):
        push ecx
        mov ecx, ebx
        test cl, 32
        jz .u
        mov eax, edx
        xor edx, edx
.u:
        shrd eax, edx, cl
        shr edx, cl
        pop ecx
        ret

NAME(__I8RS):
        push ecx
        mov ecx, ebx
        test cl, 32
        jz .s
        mov eax, edx
        sar edx, 31
.s:
        shrd eax, edx, cl
        sar edx, cl
        pop ecx
        ret

NAME(__U8LS):
NAME(__I8LS):
        push ecx
        mov ecx, ebx
        test cl, 32
        jz .l
        mov edx, eax
        xor eax, eax
.l:
        shld edx, eax, cl
        shl eax, cl
        pop ecx
        ret
