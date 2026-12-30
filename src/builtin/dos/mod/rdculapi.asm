; SPDX-License-Identifier: GPL-2.0-or-later
bits 32
%include "rdchmod11.inc"

segment _HDR public class=CODE use32 align=4
segment _DATA public class=DATA use32 align=4
segment _END public class=ZZEND use32 align=4

extern rdch_mod_init_, rdch_mod_poll_, rdch_mod_shutdown_, rdch_mod_resume_
extern _rdch_mod_loader_client

segment _HDR
global _rdch_mod_header
_rdch_mod_header:
        db 'RMOD'
        dd 1
        dw 1, PLAT_MOD_IF_MINOR
        dd 0, image_end - MOD_BASE, MOD_BASE
        dd rdch_mod_init_ - MOD_BASE, rdch_mod_poll_ - MOD_BASE, 0
        dd rdch_mod_shutdown_ - MOD_BASE, rdch_mod_resume_ - MOD_BASE
        dd imports - MOD_BASE, (imports_end - imports) / 8
        dd _rdch_mod_loader_client - MOD_BASE
        db 'RDCULAPI'

%macro mod_import 2
segment _HDR
        dd %1, _rdch_mod_%2_import - MOD_BASE
segment _DATA
global _rdch_mod_%2_import
_rdch_mod_%2_import: dd 0
%endmacro

imports:
        mod_import 1, alloc
        mod_import 2, free
        mod_import 3, log
        mod_import 4, delay
        mod_import 5, ms
        mod_import 7, bus
        mod_import 8, pointer
        mod_import 9, key
        mod_import PLAT_SVC_CAPS, caps
        mod_import PLAT_SVC_PEER, peer

segment _HDR
imports_end:

segment _END
%include "rdculapm.inc"            ; the last 512 bytes of the file hold it
        db 0
image_end:
