; rdcupopf.inc - popf_if: the flags a PUSHF saved, the interrupt flag with them.
;
; The Windows drivers run where CLI is obeyed and POPF does not set the interrupt
; flag again (protected mode at the applications' privilege level): a CLI closed
; by POPF alone leaves Windows without interrupts. STI where the saved flags had
; interrupts on and CLI where they had them off (the section may have run STI,
; as a call into Windows does), then POPF for the other flags, which also is the
; whole restore in real mode. Registers are kept.
%macro popf_if 0
        push bp
        mov bp, sp
        test byte [bp+3], 2             ; IF, bit 9 of the saved flags
        pop bp
        jz %%off
        sti
        popf
        jmp short %%done
%%off:  cli
        popf
%%done:
%endmacro
