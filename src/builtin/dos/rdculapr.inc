; SPDX-License-Identifier: GPL-2.0-or-later
; struct rdch_plat_link in core/rdchring.h.
RL_STATE        equ 0
RL_VERSION      equ 2
RL_CAPS         equ 4
RL_REFUSED_OPTS2         equ 8
RL_SEQ          equ 10
RL_LINEAR       equ 12
RL_SEG          equ 16
RL_OFF          equ 18
RL_SIZE         equ 20

AUX_ROUTE_UNVERIFIED equ 2      ; aq_routes result, separate from the ring link

RL_ATTACHED     equ 1
RL_REFUSED      equ 2

; Checked with rdchmod11.h by the peer layout fixture.
RDCH_MOD_CLIENT_FREE_VERSION equ 0123h
RDCH_MOD_CLIENT_FREE_MASK equ 80000013h
RDCH_MOD_CLIENT_FREE_WORD equ 80000002h
RDCH_MOD_PEER_FUNCTION equ 0Bh

; Checked against winapi.h by the DOS build.
WIN_RING_MIN_VERSION equ 0x0121
PLAT_CB_SIZE    equ 2048
PLAT_CB_OPTS2   equ 2046

; AL=09h extension layout, platform record 0006 section 4.1.
PE_SIGNATURE    equ 0
PE_VERSION      equ 4
PE_SIZE         equ 6
PLAT_EXT_VERSION equ 1
PLAT_EXT_SIZE   equ 32
