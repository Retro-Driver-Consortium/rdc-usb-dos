; rdcuback.inc - RDCUDOS.SYS: after Windows' end, the image asked until each unit that had a
; disk at Windows' start holds one again (rdcuback.c, which notes the units in the stop's
; first call, RDCU_TA_STOPWIN, and holds the bound; design record 0002, section 4.16).
; Called by apm_run from rdcu_ho_take, on the request stack; interrupts on between calls. A
; refused call (-1) ends the wait, as every other answer than 1 does. Included by
; rdcures.inc in the resident part.
rdcu_ho_back:
        sti
        mov eax, RDCU_E_TIMER
        mov ebx, RDCU_TA_BACK
        call rdcu_timed
        cmp eax, 1
        je rdcu_ho_back
        ret
