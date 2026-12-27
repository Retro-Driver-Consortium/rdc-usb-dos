; rdcuptr.inc - offsets in the private versioned resident block.
;
; Private DOS pointer block (record 0049, sections 2, 3 and 5.3; D43 in section 8).
; Block version starts at 1. Zero is the Standalone route and clears the ring.
; Only winhid registers, so one slot suffices. USB and BIOS have held masks.
; Relay serials are three little-endian bytes each. Deadlines are BIOS ticks.
; The INIT cookie is one word as carried in DX (section 9.1). Diagnostics
; use 32-bit counters. The caller address is segment:offset packed in a dword.
; Each ring entry is one wire report. The call copy is separate from the ring.
; Slot and call offsets are relative to their substructures.

RDCU_PTR_RES_VERSION_1                 equ 1
RDCU_PTR_ROUTE_STANDALONE              equ 0
RDCU_PTR_ROUTE_COMBINED_SOFTWARE       equ 1
RDCU_PTR_ROUTE_COMBINED_BIOS_CLAIMED   equ 2
RDCU_PTR_ROUTE_RELAY_LIVE              equ 3
RDCU_PTR_ROUTE_WINDOWS_READER_OWNED    equ 4
RDCU_PTR_ROUTE_RELEASED                equ 5

RDCU_PTR_SLOT_ID                       equ 0
RDCU_PTR_SLOT_LIVE                     equ 1
RDCU_PTR_SLOT_TOKEN                    equ 2
RDCU_PTR_SLOT_DEADLINE                 equ 6
RDCU_PTR_SLOT_FLAGS                    equ 10
RDCU_PTR_SLOT_NAME                     equ 11
RDCU_PTR_SLOT_SIZE                     equ 27

RDCU_PTR_CALL_REQUEST                  equ 0
RDCU_PTR_CALL_CALLER                   equ 32
RDCU_PTR_CALL_PAYLOAD                  equ 36
RDCU_PTR_CALL_SIZE                     equ 52

RDCU_PTR_RES_VERSION                   equ 0
RDCU_PTR_RES_HEAD                      equ 1
RDCU_PTR_RES_TAIL                      equ 2
RDCU_PTR_RES_COUNT                     equ 3
RDCU_PTR_RES_RING_OVERRUN              equ 4
RDCU_PTR_RES_REPORTS                   equ 5
RDCU_PTR_RES_SLOT                      equ 69
RDCU_PTR_RES_TOKEN_COUNTER             equ 96
RDCU_PTR_RES_TOKEN_EXHAUSTED           equ 100
RDCU_PTR_RES_RETIRED_TOKEN             equ 101
RDCU_PTR_RES_USB_HELD                  equ 105
RDCU_PTR_RES_WINHID_HELD               equ 106
RDCU_PTR_RES_BIOS_HELD                 equ 107
RDCU_PTR_RES_ROUTE                     equ 108
RDCU_PTR_RES_RELAY_SERIAL              equ 109
RDCU_PTR_RES_LAST_CLAIMED              equ 112
RDCU_PTR_RES_LAST_CLOSED               equ 115
RDCU_PTR_RES_CLAIM_DEADLINE            equ 118
RDCU_PTR_RES_RELAY_DEADLINE            equ 122
RDCU_PTR_RES_AUX_COMMITTED             equ 126
RDCU_PTR_RES_INIT_COOKIE               equ 127
RDCU_PTR_RES_CALL                      equ 129
RDCU_PTR_RES_REJECTED_SEQUENCE         equ 181
RDCU_PTR_RES_OVERRUNS                  equ 185
RDCU_PTR_RES_GAPS                      equ 189
; The shell bumps the generation and marks the queued prefix on a reader change.
; A pop or an overfill eviction decrements the prefix while it is nonzero.
RDCU_PTR_RES_ROUTE_GENERATION          equ 193
RDCU_PTR_RES_HELD_ONLY                 equ 197
RDCU_PTR_RES_SIZE                      equ 198
