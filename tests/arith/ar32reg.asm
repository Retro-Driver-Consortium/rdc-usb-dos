; ar32reg.asm - the register-level call of the host test of the 64-bit helpers
; (src/common/rdcuar32.asm; design record 0005, section 4): every register set from an
; array, the helper called, every register written back, so that the test sees what a
; helper changes beyond its results.
;
; Written new in rdc-usb-dos; test code, not a driver of this project. Its new
; assembly is design record 0005, section 3.
;
; int __cdecl ar32_call(void (*fn)(void), u32 *r)
;   r[0..6] = EAX, EBX, ECX, EDX, ESI, EDI, EBP, loaded before the call and stored
;   after it; r[7] = the change of ESP across the call, 0 when the helper returns with
;   the stack as it found it. Returns 0.
        bits 32
        cpu 386

segment _TEXT public class=CODE use32 align=4

global _ar32_call
_ar32_call:
        push ebp
        push ebx
        push esi
        push edi
        mov eax, [esp + 20]     ; fn
        mov esi, [esp + 24]     ; r
        push esi                ; [esp + 8] after the next two pushes: r
        push esp                ; [esp + 4]: ESP before this push
        push eax                ; [esp]: fn
        mov eax, [esi]
        mov ebx, [esi + 4]
        mov ecx, [esi + 8]
        mov edx, [esi + 12]
        mov edi, [esi + 20]
        mov ebp, [esi + 24]
        mov esi, [esi + 16]
        call [esp]
        xchg esi, [esp + 8]     ; ESI = r; the slot holds the helper's ESI
        mov [esi], eax
        mov [esi + 4], ebx
        mov [esi + 8], ecx
        mov [esi + 12], edx
        mov [esi + 20], edi
        mov [esi + 24], ebp
        mov eax, [esp + 8]
        mov [esi + 16], eax
        lea eax, [esp + 8]
        sub eax, [esp + 4]
        mov [esi + 28], eax
        add esp, 12
        pop edi
        pop esi
        pop ebx
        pop ebp
        xor eax, eax
        ret
