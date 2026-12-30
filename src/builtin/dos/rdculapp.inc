; SPDX-License-Identifier: GPL-2.0-or-later
%ifndef RDCH_PEERBLOCK_INC
%define RDCH_PEERBLOCK_INC

; Byte offsets, except that the three header references encode paragraphs.
; Keep these equates in step with rdchpeer.h.
RDCH_PEER_SIGNATURE               equ 0x42484452
RDCH_PEER_VERSION                 equ 1
RDCH_PEER_MAX_SIZE                equ 4096
RDCH_PEER_OFFSET_UNIT             equ 16
RDCH_PEER_SIG_OFF                 equ 0
RDCH_PEER_VERSION_OFF             equ 4
RDCH_PEER_SIZE_OFF                equ 6
RDCH_PEER_SETTINGS_REF_OFF        equ 8
RDCH_PEER_CALIB_REF_OFF           equ 9
RDCH_PEER_LOCK_REF_OFF            equ 10
RDCH_PEER_RESERVED_OFF            equ 11
RDCH_PEER_SETTINGS_SIZE_OFF       equ 12
RDCH_PEER_CALIB_SIZE_OFF          equ 14
RDCH_PEER_HEADER_SIZE             equ 16
RDCH_PEER_SETTINGS_OFF            equ 16
RDCH_PEER_SETTINGS_SEQ_OFF        equ 16
RDCH_PEER_SETTINGS_DATA_OFF       equ 18
RDCH_PEER_SETTINGS_SIZE           equ 512
RDCH_PEER_CALIB_OFF               equ 528
RDCH_PEER_CALIB_SIZE              equ 256
RDCH_PEER_CALIB_COUNT             equ 4
RDCH_PEER_CALIB_SLOT_SIZE         equ 64
RDCH_PEER_LOCK_OFF                equ 784
RDCH_PEER_LOCK_SEQ_OFF            equ 784
RDCH_PEER_LOCK_FLAGS_OFF          equ 786
RDCH_PEER_LOCK_SOURCE_OFF         equ 787
RDCH_PEER_LOCK_RESERVED_OFF       equ 788
RDCH_PEER_LOCK_SIZE               equ 8
RDCH_PEER_EVIDENCE_OFF            equ 792
RDCH_PEER_EVIDENCE_SEQ_OFF        equ 792
RDCH_PEER_EVIDENCE_COUNT_OFF      equ 794
RDCH_PEER_SNAPSHOT_SIZE_OFF       equ 796
RDCH_PEER_EVIDENCE_RECORDS_OFF    equ 798
RDCH_PEER_EVIDENCE_COUNT          equ 16
RDCH_PEER_EVIDENCE_RECORD_SIZE    equ 32
RDCH_PEER_SNAPSHOT_OFF            equ 1310
RDCH_PEER_SNAPSHOT_MAX_SIZE       equ 1024
RDCH_PEER_BLOCK_SIZE              equ 2334

%endif
