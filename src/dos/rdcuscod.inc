; Resident XFER template, relocated by INIT (record 0016, section 14.10).
; The block has its own CS and shell FS. Calls within the block are relative.
s14_code_template:
s14_code_validate
s14_code_commit
%macro s14_code_return 1
s14_far_%1:
        push fs
        push word s14_near_%1
        retf
%endmacro
s14_code_return dos_safe
s14_code_return s14_publish
s14_code_return rdcu_timed
s14_code_return s14_tick
s14_code_return s14_txpurge
s14_code_return s14_rxpurge
s14_code_return s14_reset_pending
s14_code_return s14_mark
s14_code_return s14_end
s14_code_return s14_reset
s14_code_return s14_root
s14_code_return s14_contest
s14_code_return s14_observe
s14_code_end:
S14_CODE_BYTES equ s14_code_end - s14_code_template
S14_CODE_PARAS equ (S14_CODE_BYTES + 15) / 16
